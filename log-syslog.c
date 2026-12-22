/* SPDX-License-Identifier: MIT */
/* RFC 5424 forwarding. All DNS, TLS and socket I/O belong to this worker,
 * not the logger owner, network loop or realtime PCM callbacks. */
#include "log-syslog.h"
#include <gio/gio.h>
#include <string.h>
#include <stdio.h>

#define SYSLOG_NORMAL_LIMIT 768
#define SYSLOG_PROTECTED_LIMIT 256
#define SYSLOG_MESSAGE_LIMIT 2048
#define SYSLOG_UDP_LIMIT 1024
#define SYSLOG_RETRY_US (5 * G_USEC_PER_SEC)

typedef struct {
   logpriority_t priority;
   struct timespec submitted;
   char subsystem[33];
   char message[SYSLOG_MESSAGE_LIMIT + 1];
} syslog_record_t;
static GMutex queue_lock;
static GCond queue_changed;
static GQueue normal_queue = G_QUEUE_INIT, protected_queue = G_QUEUE_INIT;
static GThread *worker;
static GCancellable *cancel;
static char *host;
static char hostname[256], application[49];
static guint16 port;
static gboolean tls, udp;
static volatile gint enabled, dropped;
static gboolean stopping;

bool ra_syslog_enabled(void) {
   return g_atomic_int_get(&enabled) != 0;
}
static void header_copy(char *out, size_t capacity, const char *in) {
   size_t n = 0;
   for (; in && *in && n + 1 < capacity; in++) {
      unsigned char c = (unsigned char)*in;
      out[n++] = c >= 33 && c <= 126 ? (char)c : '_';
   }
   if (!n) {
      out[n++] = '-';
   }
   out[n] = 0;
}
static void message_copy(char *out, size_t capacity, const char *in) {
   size_t n = 0;
   for (; in && *in && n + 1 < capacity; in++) {
      unsigned char c = (unsigned char)*in;
      out[n++] = c < 32 || c == 127 ? ' ' : (char)c;
   }
   out[n] = 0;
   /* Truncation must not leave a partial UTF-8 code point. */
   if (!g_utf8_validate(out, -1, NULL)) {
      char *safe = g_utf8_make_valid(out, -1);
      g_strlcpy(out, safe, capacity);
      g_free(safe);
      const char *invalid = NULL;
      if (!g_utf8_validate(out, -1, &invalid)) {
         out[invalid - out] = 0;
      }
   }
}
void ra_syslog_submit(logpriority_t priority, const char *subsystem, const char *message,
                      const struct timespec *submitted, bool protected) {
   if (!ra_syslog_enabled() || priority < LOG_CRIT || priority > LOG_DEBUG ||
       !subsystem || !message) {
      return;
   }
   /* Protected messages reserve their own capacity. Neither queue can
    * grow during a collector outage. The lock never covers network I/O. */
   if (protected) {
      g_mutex_lock(&queue_lock);
   } else if (!g_mutex_trylock(&queue_lock)) {
      g_atomic_int_inc(&dropped);
      return;
   }
   if (stopping || !ra_syslog_enabled()) {
      g_mutex_unlock(&queue_lock);
      return;
   }
   GQueue *queue = protected ? &protected_queue : &normal_queue;
   if (queue->length >= (protected ? SYSLOG_PROTECTED_LIMIT : SYSLOG_NORMAL_LIMIT)) {
      g_atomic_int_inc(&dropped);
   } else {
      syslog_record_t *r = g_new0(syslog_record_t, 1);
      r->priority = priority;
      if (submitted) {
         r->submitted = *submitted;
      } else {
         gint64 now = g_get_real_time();
         r->submitted.tv_sec = now / G_USEC_PER_SEC;
         r->submitted.tv_nsec = (now % G_USEC_PER_SEC) * 1000;
      }
      header_copy(r->subsystem, sizeof(r->subsystem), subsystem);
      message_copy(r->message, sizeof(r->message), message);
      g_queue_push_tail(queue, r);
      g_cond_signal(&queue_changed);
   }
   g_mutex_unlock(&queue_lock);
}
void logger_syslog_audit(const char *subsystem, const char *message) {
   ra_syslog_submit(LOG_AUDIT, subsystem, message, NULL, true);
}
static unsigned severity(logpriority_t level) {
   switch (level) {
      case LOG_CRIT: return 2;
      case LOG_AUDIT: return 5; /* notice */
      case LOG_WARN: return 4;
      case LOG_INFO: return 6;
      default: return 7;
   }
}
static char *record_format(const syslog_record_t *r) {
   GDateTime *date = g_date_time_new_from_unix_utc(r->submitted.tv_sec);
   char *date_text = date ? g_date_time_format(date, "%Y-%m-%dT%H:%M:%S") : NULL;
   char *timestamp = date_text ? g_strdup_printf("%s.%03ldZ", date_text,
      (long)(r->submitted.tv_nsec / 1000000)) : g_strdup("-");
   /* local0 facility, original subsystem in MSGID, RFC5424 NILVALUE
    * for unconfigured PROCID/structured data. Preserve AUDIT distinction. */
   char *message = g_strdup_printf("<%u>1 %s %s %s - %s - [%s] %s",
      16 * 8 + severity(r->priority), timestamp, hostname, application,
      r->subsystem, log_priority_to_str(r->priority), r->message);
   g_free(timestamp);
   g_free(date_text);
   if (date) {
      g_date_time_unref(date);
   }
   if (udp && strlen(message) > SYSLOG_UDP_LIMIT) {
      message[SYSLOG_UDP_LIMIT] = 0;
      const char *invalid = NULL;
      if (!g_utf8_validate(message, -1, &invalid)) {
         message[invalid - message] = 0;
      }
   }
   return message;
}
static GSocketConnection *connect_collector(GError **error) {
   GSocketClient *client = g_socket_client_new();
   g_socket_client_set_enable_proxy(client, FALSE);
   g_socket_client_set_timeout(client, 3);
   if (udp) {
      g_socket_client_set_socket_type(client, G_SOCKET_TYPE_DATAGRAM);
      g_socket_client_set_protocol(client, G_SOCKET_PROTOCOL_UDP);
   } else {
      /* GIO validates the peer certificate and hostname using the system
       * trust store. Never install an accept-certificate bypass. */
      g_socket_client_set_tls(client, tls);
   }
   GSocketConnectable *address = g_network_address_new(host, port);
   GSocketConnection *connection = g_socket_client_connect(client, address, cancel, error);
   g_object_unref(address);
   g_object_unref(client);
   return connection;
}
static gboolean send_record(GSocketConnection *connection, const syslog_record_t *r, GError **error) {
   char *message = record_format(r);
   size_t length = strlen(message);
   gboolean ok;
   if (udp) {
      ok = g_socket_send(g_socket_connection_get_socket(connection), message, length,
                         cancel, error) == (gssize)length;
   } else {
      /* RFC 6587/RFC 5425 octet-counted framing, including TLS. */
      char *frame = g_strdup_printf("%zu %s", length, message);
      gsize written = 0;
      ok = g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(connection)),
                                     frame, strlen(frame), &written, cancel, error);
      g_free(frame);
   }
   g_free(message);
   return ok;
}
static gpointer syslog_worker(gpointer unused) {
   (void)unused;
   GSocketConnection *connection = NULL;
   syslog_record_t *pending = NULL;
   gint64 retry_at = 0, report_at = 0;
   for (;;) {
      g_mutex_lock(&queue_lock);
      while (!stopping) {
         gint64 now = g_get_monotonic_time();
         if (retry_at > now) {
            g_cond_wait_until(&queue_changed, &queue_lock, retry_at);
         } else if (pending || !g_queue_is_empty(&protected_queue) || !g_queue_is_empty(&normal_queue)) {
            break;
         } else {
            /* Periodic wake reports overflow even when no new record arrives. */
            if (!g_cond_wait_until(&queue_changed, &queue_lock, now + 5 * G_USEC_PER_SEC)) {
               break;
            }
         }
      }
      if (stopping) {
         g_mutex_unlock(&queue_lock);
         break;
      }
      if (!pending) {
         pending = g_queue_pop_head(&protected_queue);
         if (!pending) {
            pending = g_queue_pop_head(&normal_queue);
         }
      }
      g_mutex_unlock(&queue_lock);
      gint64 now = g_get_monotonic_time();
      if (now >= report_at && g_atomic_int_get(&dropped)) {
         gint count = g_atomic_int_exchange(&dropped, 0);
         fprintf(stderr, "logger.syslog: dropped %d forwarded records (bounded queue); local logging unaffected\n", count);
         report_at = now + 30 * G_USEC_PER_SEC;
      }
      if (!pending) {
         continue;
      }
      GError *error = NULL;
      if (!connection) {
         connection = connect_collector(&error);
      }
      if (connection && send_record(connection, pending, &error)) {
         g_clear_pointer(&pending, g_free);
         retry_at = 0;
      } else {
         if (!g_cancellable_is_cancelled(cancel)) {
            fprintf(stderr, "logger.syslog: collector unavailable: %s; retrying in 5 seconds\n",
                    error ? error->message : "send failed");
         }
         g_clear_object(&connection);
         /* A partial TCP frame is discarded with its connection. Retry
          * on a fresh connection; delivery can be duplicated, not guaranteed. */
         retry_at = g_get_monotonic_time() + SYSLOG_RETRY_US;
      }
      g_clear_error(&error);
   }
   g_clear_object(&connection);
   g_free(pending);
   return NULL;
}
void ra_syslog_stop(void) {
   g_atomic_int_set(&enabled, 0);
   if (!worker) {
      return;
   }
   g_mutex_lock(&queue_lock);
   stopping = TRUE;
   g_cond_broadcast(&queue_changed);
   g_mutex_unlock(&queue_lock);
   g_cancellable_cancel(cancel);
   g_thread_join(worker);
   worker = NULL;
   unsigned remaining = normal_queue.length + protected_queue.length;
   gint lost = g_atomic_int_exchange(&dropped, 0);
   if (remaining || lost) {
      fprintf(stderr, "logger.syslog: shutdown with %u queued and %d dropped records; local logging unaffected\n", remaining, lost);
   }
   g_queue_clear_full(&normal_queue, g_free);
   g_queue_clear_full(&protected_queue, g_free);
   g_clear_object(&cancel);
   g_clear_pointer(&host, g_free);
}
void ra_syslog_start(const char *uri, const char *configured_host, const char *configured_app) {
   ra_syslog_stop();
   if (!uri || !*uri) {
      return;
   }
   GError *error = NULL;
   GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, &error);
   const char *scheme = parsed ? g_uri_get_scheme(parsed) : NULL;
   const char *address = parsed ? g_uri_get_host(parsed) : NULL;
   const char *path = parsed ? g_uri_get_path(parsed) : NULL;
   int specified_port = parsed ? g_uri_get_port(parsed) : -1;
   tls = scheme && !strcmp(scheme, "syslogs");
   udp = scheme && !strcmp(scheme, "udpsyslog");
   if (!parsed || !scheme || (!tls && !udp && strcmp(scheme, "syslog")) ||
       !address || !*address || g_uri_get_userinfo(parsed) ||
       (path && *path && strcmp(path, "/")) || g_uri_get_query(parsed) || g_uri_get_fragment(parsed) ||
       specified_port == 0 || specified_port > 65535) {
      fprintf(stderr, "logger.syslog: invalid destination; expected syslog://host[:port], syslogs://host[:port] or udpsyslog://host[:port]\n");
      if (parsed) {
         g_uri_unref(parsed);
      }
      g_clear_error(&error);
      return;
   }
   host = g_strdup(address);
   port = specified_port > 0 ? specified_port : tls ? 6514 : 514;
   g_uri_unref(parsed);
   header_copy(hostname, sizeof(hostname), configured_host && *configured_host ? configured_host : g_get_host_name());
   header_copy(application, sizeof(application), configured_app && *configured_app ? configured_app : g_get_prgname());
   cancel = g_cancellable_new();
   stopping = FALSE;
   worker = g_thread_try_new("syslog", syslog_worker, NULL, &error);
   if (!worker) {
      fprintf(stderr, "logger.syslog: cannot start forwarding worker: %s\n", error ? error->message : "unknown error");
      g_clear_error(&error);
      g_clear_object(&cancel);
      g_clear_pointer(&host, g_free);
      return;
   }
   g_atomic_int_set(&enabled, 1);
}
