// librustyaxe/logger.c: a reusable logging system
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
//
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>
#ifndef _WIN32
#include <fnmatch.h>
#define rr_logger_pattern_match(pattern, name) (fnmatch((pattern), (name), 0) == 0)
#else
/* Native UCRT64 has no fnmatch; GLib supplies the * and ? glob syntax
 * used by RustyRig's subsystem log filters. */
#define rr_logger_pattern_match(pattern, name) g_pattern_match_simple((pattern), (name))
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <librustyaxe/log-queue.h>
#include "log-syslog.h"
#include <librustyaxe/time.compat.h>
#include <librustyaxe/core.h>
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

#define DEFAULT_LOG_LEVEL LOG_DEBUG

// These are in main
extern char latest_timestamp[64];
extern time_t now; // you must provide a >= 1hz refresh rate
static time_t last_ts_update;
bool log_stdout = true;
static bool tui_mode_enabled = false;
static _Atomic bool security_info_floor;

void logger_set_security_floor(bool enabled) {
   atomic_store(&security_info_floor, enabled);
}

/* Match complete namespace components, including rrproto.auth and auth itself. */
static bool logger_security_info(const char *name, logpriority_t level) {
   if (level > LOG_INFO || level < LOG_CRIT) {
      return false;
   }
   for (const char *p = name; p && *p;) {
      const char *end = p;
      while (*end && *end != '.' && *end != '_' && *end != '-') {
         end++;
      }
      size_t n = (size_t)(end - p);
      if ((n == 4 && !g_ascii_strncasecmp(p, "auth", n)) ||
          (n == 5 && !g_ascii_strncasecmp(p, "audit", n)) ||
          (n == 14 && !g_ascii_strncasecmp(p, "authentication", n))) {
         return true;
      }
      p = *end ? end + 1 : end;
   }
   return false;
}

// Do we need to show a timestamp in log messages?
static bool cfg_log_show_ts = false;
static bool cfg_log_microseconds = false;
char latest_timestamp[64]; // Current printed timestamp

static struct log_callback *log_callbacks = NULL;
/* The queue allocation is intentionally retained until process exit. Workers can race logger_end() without ever touching freed storage. */
static ra_log_queue_t *worker_log_queue;
static _Atomic bool worker_logging_enabled;
static pthread_t logger_owner;
static _Atomic bool logger_owner_valid;
static gboolean logger_drain_tick(gpointer unused);
static GSource *logger_drain_source_ref;
/* Call from the logger owner thread when switching the GLib delivery loop. */
void logger_set_drain_context(GMainContext *context) {
   if (logger_drain_source_ref) {
      g_source_destroy(logger_drain_source_ref);
      g_source_unref(logger_drain_source_ref);
      logger_drain_source_ref = NULL;
   }

   if (atomic_load_explicit(&worker_logging_enabled, memory_order_acquire)) {
      GSource *source = g_timeout_source_new(10);
      g_source_set_callback(source, logger_drain_tick, NULL, NULL);
      g_source_attach(source, context);
      logger_drain_source_ref = source;
   }
}

static uint64_t logger_drops_reported;
static gboolean logger_drain_tick(gpointer unused) {
   (void)unused;

   if (!atomic_load_explicit(&worker_logging_enabled, memory_order_acquire)) {
      return G_SOURCE_REMOVE;
   }
   gint64 started = g_get_monotonic_time();
   size_t backlog = ra_log_queue_depth(worker_log_queue);
   size_t processed = ra_log_queue_drain(worker_log_queue, 512);
   gint64 drain_us = g_get_monotonic_time() - started;

   if (drain_us > 40000) {
      Log(LOG_WARN, "logger", "Slow worker log drain: %zu records in %lldus; backlog-before=%zu backlog-after=%zu", processed, (long long)drain_us, backlog,
          ra_log_queue_depth(worker_log_queue));
   }
   uint64_t dropped = ra_log_queue_dropped(worker_log_queue);

   if (dropped != logger_drops_reported) {
      char full_source[64];
      ra_log_queue_full_source(worker_log_queue, full_source, sizeof(full_source));
      uint64_t delta = dropped - logger_drops_reported;
      logger_drops_reported = dropped;
      Log(LOG_WARN, "logger", "Worker log queue dropped %llu records (total %llu; contention=%llu full=%llu; first-full-source=%s)", (unsigned long long)delta,
          (unsigned long long)dropped, (unsigned long long)ra_log_queue_contention_dropped(worker_log_queue),
          (unsigned long long)ra_log_queue_full_dropped(worker_log_queue), full_source[0] ? full_source : "unknown");
   }

   return G_SOURCE_CONTINUE;
}

/* String constants we use more than a few times */
const char s_prio_none[] = " NONE";

// Here we define our logo priorities to be used everywhere else
static struct log_priority log_priorities[] = {
   {.prio = LOG_AUDIT, .msg = "audit"},      // Auditing events
   {.prio = LOG_CRIT, .msg = "crit"},        // Critical issues
   {.prio = LOG_WARN, .msg = "warn"},        // Warnings
   {.prio = LOG_INFO, .msg = "info"},        // Normal operational info
   {.prio = LOG_DEBUG, .msg = "debug"},      // Debugging information
   {.prio = LOG_CRAZY, .msg = "crazy"},      // Extreme debugging
   {.prio = LOG_BLITZKREIG, .msg = "blitz"}, // Don't use this
   {.prio = LOG_NONE, .msg = s_prio_none} // Invalid
};

FILE *logfp = NULL;
static GMutex log_file_lock;
static char *log_file_path;
static guint64 log_file_bytes, log_file_limit;
static unsigned log_file_keep;
static gint64 log_file_retry_us;

/* Rotation is owner-thread work, serialized with the optional synchronous
 * logging path. Do not rotate device files, pipes or symlinks. */
static void logger_file_measure_locked(void) {
   GStatBuf st;
   log_file_bytes = 0;
   if (log_file_path && g_lstat(log_file_path, &st) == 0 && S_ISREG(st.st_mode)) {
      log_file_bytes = (guint64)st.st_size;
   } else {
      log_file_limit = 0;
   }
}
static bool logger_file_rotate_locked(void) {
   if (!log_file_path || !log_file_limit || !logfp ||
       logfp == stdout || logfp == stderr) {
      return false;
   }
   gint64 now_us = g_get_monotonic_time();
   if (now_us < log_file_retry_us) {
      return false;
   }
   fclose(logfp);
   logfp = NULL;
   bool ok = true;
   if (log_file_keep) {
      for (unsigned i = log_file_keep; i > 1; i--) {
         char *from = g_strdup_printf("%s.%u", log_file_path, i - 1);
         char *to = g_strdup_printf("%s.%u", log_file_path, i);
         if (g_rename(from, to) != 0 && errno != ENOENT) {
            ok = false;
         }
         g_free(from);
         g_free(to);
         if (!ok) {
            break;
         }
      }
      if (ok) {
         char *archive = g_strdup_printf("%s.1", log_file_path);
         ok = g_rename(log_file_path, archive) == 0;
         g_free(archive);
      }
   }
   logfp = g_fopen(log_file_path, ok && !log_file_keep ? "wb" : "ab");
   if (!logfp) {
      ok = false;
   }
   if (!ok) {
      fprintf(stderr, "logger: cannot rotate/open %s: %s; bounded file output paused at limit\n",
              log_file_path, strerror(errno));
      log_file_retry_us = now_us + 30 * G_USEC_PER_SEC;
   } else {
      log_file_retry_us = 0;
   }
   if (logfp) {
      logger_file_measure_locked();
   }
   return ok;
}

enum LogPriority log_priority_from_str(const char *priority) {
   int log_levels = (sizeof(log_priorities) / sizeof(struct log_priority));

   for (int i = 0; i < log_levels; i++) {
      if (strcasecmp(log_priorities[i].msg, priority) == 0) {
         return log_priorities[i].prio;
      }
   }

   return LOG_NONE;
}

const char *log_priority_to_str(logpriority_t priority) {
   int log_levels = (sizeof(log_priorities) / sizeof(struct log_priority));

   for (int i = 0; i < log_levels; i++) {
      if (log_priorities[i].prio == priority) {
         return log_priorities[i].msg;
      }
   }

   return s_prio_none;
}

struct log_filter {
   char *pattern;       // subsystem name or wildcard, e.g. "www.*"
   logpriority_t level; // max log level to show
   unsigned rate_count;
   unsigned rate_seconds;
   struct log_filter *next;
};

static struct log_filter *log_filters = NULL;
/* Producers inspect severity filters; rehash/configuration may replace them. */
static pthread_rwlock_t log_filters_lock = PTHREAD_RWLOCK_INITIALIZER;
/* Temporary, nonpersistent diagnostics are independent from administrator
 * configured filters. They can only RAISE visibility for vetted namespaces. */
#define RR_DIAG_MAX_RULES 24
struct rr_diag_rule { char pattern[64]; logpriority_t level; };
static struct rr_diag_rule rr_diag_rules[RR_DIAG_MAX_RULES];
static unsigned rr_diag_count;
static gint64 rr_diag_deadline_us;
/* A broad diagnostic namespace (e.g. media.*) must not accidentally
 * expose nested authentication or security events at DEBUG. This guard
 * applies to the *emitted* subsystem, not just the requested glob. */
static bool rr_diag_security_name(const char *name) {
   static const char *const protected[] = {
      "auth", "audit", "security", "tls", "cert", "crypto", "key",
      "secret", "token", "credential", "password", "login", "trust",
      "enroll", "revocation", "identity", "permission", "access", NULL
   };
   for (const char *p = name; p && *p;) {
      const char *end = p;
      while (*end && *end != '.' && *end != '_' && *end != '-')
         end++;
      size_t n = (size_t)(end - p);
      for (unsigned i = 0; protected[i]; ++i)
         if (strlen(protected[i]) == n && !g_ascii_strncasecmp(p, protected[i], n))
            return true;
      p = *end ? end + 1 : end;
   }
   return false;
}
static bool rr_diag_name_allowed(const char *name) {
   static const char *const prefixes[] = {
      "audio", "routing", "media", "fwdsp", "backend", "rig",
      "pcm", "receiver", "sdr", "profiling", "profile",
      "local.bridge", "core.scheduler", "core.thread", "core.event",
      "ws.media", "rrproto.admin", NULL
   };
   if (!name || !*name || strlen(name) >= sizeof(rr_diag_rules[0].pattern) ||
       rr_diag_security_name(name))
      return false;
   for (const unsigned char *p = (const unsigned char *)name; *p; p++)
      if (!isalnum(*p) && *p != '.' && *p != '_' && *p != '-' && *p != '*')
         return false;
   /* Wildcards are permitted only as a terminal .* on vetted subtrees. */
   const char *star = strchr(name, '*');
   if (star && (star == name || strcmp(star - 1, ".*"))) return false;
   for (unsigned i = 0; prefixes[i]; ++i) {
      size_t n = strlen(prefixes[i]);
      if (!strncmp(name, prefixes[i], n) &&
          (!name[n] || name[n] == '.')) return true;
   }
   return false;
}
bool logger_diagnostic_override_set(const char *spec, unsigned seconds) {
   if (!spec || !*spec || !seconds) {
      pthread_rwlock_wrlock(&log_filters_lock);
      rr_diag_count = 0;
      rr_diag_deadline_us = 0;
      pthread_rwlock_unlock(&log_filters_lock);
      return true;
   }
   /* G_MAXUINT is a session-only override: valid until this process
    * shuts down, never persisted and never an expiry of zero seconds. */
   if ((seconds != 300 && seconds != 900 && seconds != 1800 &&
        seconds != 3600 && seconds != G_MAXUINT) ||
       strlen(spec) > 2048) {
      return false;
   }
   struct rr_diag_rule proposed[RR_DIAG_MAX_RULES] = {{0}};
   unsigned count = 0;
   gchar **rules = g_strsplit(spec, ",", -1);
   bool valid = true;
   for (unsigned i = 0; rules && rules[i]; ++i) {
      char *entry = g_strstrip(rules[i]);
      char *colon = strchr(entry, ':');
      if (!colon || count == RR_DIAG_MAX_RULES) { valid = false; break; }
      *colon++ = 0;
      char *name = g_strstrip(entry), *level = g_strstrip(colon);
      if (!rr_diag_name_allowed(name) ||
          (strcmp(level, "debug") && strcmp(level, "info"))) {
         valid = false; break;
      }
      g_strlcpy(proposed[count].pattern, name, sizeof(proposed[count].pattern));
      proposed[count].level = !strcmp(level, "debug") ? LOG_DEBUG : LOG_INFO;
      count++;
   }
   g_strfreev(rules);
   if (!valid || !count) return false;
   pthread_rwlock_wrlock(&log_filters_lock);
   memcpy(rr_diag_rules, proposed, sizeof(proposed));
   rr_diag_count = count;
   rr_diag_deadline_us = seconds == G_MAXUINT ? G_MAXINT64 :
      g_get_monotonic_time() + (gint64)seconds * G_USEC_PER_SEC;
   pthread_rwlock_unlock(&log_filters_lock);
   return true;
}
unsigned logger_diagnostic_override_remaining(void) {
   pthread_rwlock_rdlock(&log_filters_lock);
   const gint64 remaining = rr_diag_deadline_us == G_MAXINT64 ?
      G_MAXINT64 : rr_diag_deadline_us - g_get_monotonic_time();
   unsigned seconds = rr_diag_count && rr_diag_deadline_us == G_MAXINT64 ?
      G_MAXUINT : rr_diag_count && remaining > 0 ?
      (unsigned)((remaining + G_USEC_PER_SEC - 1) / G_USEC_PER_SEC) : 0;
   pthread_rwlock_unlock(&log_filters_lock);
   return seconds;
}

static _Atomic unsigned log_raw_subscribers;
#define LOG_RATE_SLOTS 256
struct log_rate_slot {
   char subsys[128];
   logpriority_t priority;
   unsigned emitted, suppressed;
   time_t window_start;
   bool used;
};
static struct log_rate_slot log_rate_slots[LOG_RATE_SLOTS];

/* Fixed monotonic windows, keyed by subsystem and severity. No per-call allocation. */
static bool log_rate_allowed(const char *subsys, logpriority_t level, unsigned count, unsigned seconds, unsigned *skipped) {
   *skipped = 0;

   if (!count || level <= LOG_AUDIT) {
      return true;
   }
   struct timespec ts;

   if (clock_gettime(CLOCK_MONOTONIC, &ts)) {
      return true;
   }
   struct log_rate_slot *slot = NULL;

   for (unsigned i = 0; i < LOG_RATE_SLOTS; ++i) {
      if (log_rate_slots[i].used && log_rate_slots[i].priority == level && !strcmp(log_rate_slots[i].subsys, subsys)) {
         slot = &log_rate_slots[i];
         break;
      }
   }

   if (!slot) {
      for (unsigned i = 0; i < LOG_RATE_SLOTS; ++i) {
         if (!log_rate_slots[i].used) {
            slot = &log_rate_slots[i];
            break;
         }
      }

      if (!slot) {
         return true; /* capacity exhausted: fail open */
      }
      memset(slot, 0, sizeof(*slot));
      slot->used = true;
      slot->priority = level;
      snprintf(slot->subsys, sizeof(slot->subsys), "%s", subsys);
      slot->window_start = ts.tv_sec;
   }

   if (ts.tv_sec - slot->window_start >= (time_t)seconds || ts.tv_sec < slot->window_start) {
      *skipped = slot->suppressed;
      slot->emitted = slot->suppressed = 0;
      slot->window_start = ts.tv_sec;
   }

   if (slot->emitted >= count) {
      if (slot->suppressed < UINT32_MAX) {
         ++slot->suppressed;
      }

      return false;
   }
   ++slot->emitted;

   return true;
}

static bool log_rate_parse(const char *str, unsigned *count, unsigned *seconds) {
   if (!str || !*str) {
      return false;
   }
   char *end;
   errno = 0;
   unsigned long n = strtoul(str, &end, 10);

   if (errno || !n || n > 1000000 || *end != '/') {
      return false;
   }
   str = end + 1;
   unsigned long duration = 1;

   if (*str >= '0' && *str <= '9') {
      duration = strtoul(str, &end, 10);
      str = end;
   }
   unsigned long factor = !strcmp(str, "s") ? 1 : !strcmp(str, "m") ? 60 : !strcmp(str, "h") ? 3600 : 0;

   if (!factor || !duration || duration > 86400 / factor) {
      return false;
   }
   *count = (unsigned)n;
   *seconds = (unsigned)(duration * factor);

   return true;
}

static bool log_add_filter_rate(const char *pattern, logpriority_t level, unsigned count, unsigned seconds) {
   struct log_filter *f = malloc(sizeof(*f));

   if (f == NULL) {
      fprintf(stderr, "OOM in log_add_filter\n");

      return false;
   }

   if ((f->pattern = strdup(pattern)) == NULL) {
      free(f);

      return false;
   }
   f->level = level;
   f->rate_count = count;
   f->rate_seconds = seconds;
   pthread_rwlock_wrlock(&log_filters_lock);
   f->next = log_filters;
   log_filters = f;
   pthread_rwlock_unlock(&log_filters_lock);

   return true;
}

bool log_add_filter(const char *pattern, logpriority_t level) {
   return log_add_filter_rate(pattern, level, 0, 0);
}

void log_clear_filters(void) {
   pthread_rwlock_wrlock(&log_filters_lock);
   struct log_filter *f = log_filters;
   while (f) {
      struct log_filter *next = f->next;
      free(f->pattern);
      free(f);
      f = next;
   }
   log_filters = NULL;
   memset(log_rate_slots, 0, sizeof(log_rate_slots));
   pthread_rwlock_unlock(&log_filters_lock);
}

void load_log_filters_from_config(void) {
   const char *cfg = cfg_get_exp("log.level");

   if (!cfg) {
      return;
   }

   char *copy = strdup(cfg);
   free((void *)cfg);

   if (!copy) {
      abort();
   }

   char *tok = copy;

   while (*tok) {
      while (*tok && (isspace((unsigned char)*tok) || *tok == ',')) {
         tok++;
      }

      if (!*tok) {
         break;
      }

      char *end = tok;
      while (*end && !isspace((unsigned char)*end) && *end != ',') {
         end++;
      }

      if (*end) {
         *end++ = '\0';
      }

      char *sep = strchr(tok, ':');

      if (sep) {
         *sep = '\0';

         const char *subsys = tok;
         char *level_str = sep + 1;
         char *rate = strchr(level_str, '@');
         unsigned count = 0, seconds = 0;

         if (rate) {
            *rate++ = '\0';

            if (!log_rate_parse(rate, &count, &seconds)) {
               fprintf(stderr, "Invalid log rate for %s: %s\n", subsys, rate);
               tok = end;
               continue;
            }
         }
         logpriority_t level = log_priority_from_str(level_str);

         if (level == LOG_NONE) {
            tok = end;
            continue;
         }

         size_t len = strlen(subsys);

         if (len >= 2 && strcmp(subsys + len - 2, ".*") == 0) {
            char *plain = strndup(subsys, len - 2);

            if (!plain) {
               free(copy);
               abort();
            }

            log_add_filter_rate(plain, level, count, seconds);
            free(plain);
         }

         log_add_filter_rate(subsys, level, count, seconds);
      }

      tok = end;
   }
   free(copy);
}

static const struct log_filter *log_matching_filter(const char *subsys) {
   const struct log_filter *best = NULL;

   for (const struct log_filter *f = log_filters; f; f = f->next) {
      if (rr_logger_pattern_match(f->pattern, subsys) && (!best || strlen(f->pattern) > strlen(best->pattern))) {
         best = f;
      }
   }

   return best;
}

bool debug_filter(const char *subsys, logpriority_t msg_level) {
   /* AUDIT and CRIT must survive even an accidentally restrictive local
    * wildcard filter; diagnostics must never alter their delivery. */
   if (msg_level <= LOG_AUDIT ||
       (atomic_load(&security_info_floor) && logger_security_info(subsys, msg_level))) {
      return false;
   }
   pthread_rwlock_rdlock(&log_filters_lock);
   const char *name = subsys ? subsys : "";
   const struct log_filter *best = log_matching_filter(name);
   logpriority_t threshold = best ? best->level : DEFAULT_LOG_LEVEL;
   if (rr_diag_count && rr_diag_deadline_us > g_get_monotonic_time() &&
       !rr_diag_security_name(name)) {
      const struct rr_diag_rule *override = NULL;
      for (unsigned i = 0; i < rr_diag_count; ++i)
         if (rr_logger_pattern_match(rr_diag_rules[i].pattern, name) &&
             (!override || strlen(rr_diag_rules[i].pattern) >= strlen(override->pattern)))
            override = &rr_diag_rules[i];
      if (override && override->level > threshold)
         threshold = override->level;
   }
   bool filtered = msg_level > threshold;
   pthread_rwlock_unlock(&log_filters_lock);
   return filtered;
}

/* Ingress must enforce limits before messages enter the worker queue. Otherwise a filtered or rate-limited producer can still overflow it. The default
 * per-subsystem cap protects the owner thread from runaway informational/trace logging; warnings, critical messages and audits are never capped by this
 * default. Explicit configured rates take precedence. */
static bool logger_worker_ingress_allowed(const char *subsys, logpriority_t level, unsigned *skipped) {
   *skipped = 0;
   if (level <= LOG_AUDIT ||
       ((atomic_load(&security_info_floor) || ra_syslog_enabled()) && logger_security_info(subsys, level))) {
      return true;
   }
   pthread_rwlock_wrlock(&log_filters_lock);
   const struct log_filter *f = log_matching_filter(subsys);
   unsigned count = f ? f->rate_count : 0;
   unsigned seconds = f ? f->rate_seconds : 0;

   if (!count && level >= LOG_INFO) {
      count = 250;
      seconds = 1;
   }
   bool allow = !count || log_rate_allowed(subsys, level, count, seconds, skipped);
   pthread_rwlock_unlock(&log_filters_lock);

   return allow;
}

// Dump all log_filters
void log_dump_log_filters(void) {
   fprintf(stderr, "---------------------\n");
   printf("---- Log Filters ----\n");
   struct log_filter *f = log_filters;
   while (f) {
      fprintf(stderr, "  '%s' = %d (%s)\n", f->pattern, f->level, log_priority_to_str(f->level));
      f = f->next;
   }
   printf("---------------------\n");
}

//////////////////////////////
// Actual log handling code //
//////////////////////////////
void logger_init(const char *logfile, bool tui_mode) {
   const char *ll = NULL;
#if defined(USE_EEPROM)
   ll = eeprom_get_str("debug/loglevel");
   cfg_log_show_ts = eeprom_get_bool("debug/show-ts");
#endif
   ll = "crazy";
   cfg_log_show_ts = cfg_get_bool("log.show-ts", true);
   cfg_log_microseconds = cfg_get_bool("log.timestamp.microseconds", false);
   log_stdout = cfg_get_bool("log.stdout", true);

   // Save terminal policy before selecting the output destination.
   tui_mode_enabled = tui_mode;
   if (tui_mode_enabled && logfp == stdout) {
      logfp = NULL;
   }

   if (!logfile || !*logfile || (logfile[0] == '-' && logfile[1] == '\0')) {
      g_mutex_lock(&log_file_lock);
      FILE *old = logfp;
      logfp = tui_mode_enabled ? NULL : stdout;
      if (old && old != stdout && old != stderr) {
         fclose(old);
      }
      g_clear_pointer(&log_file_path, g_free);
      log_file_limit = log_file_bytes = 0;
      g_mutex_unlock(&log_file_lock);
   } else if (!logger_reopen(logfile)) {
      /* The previous file stays active when possible; never silently
       * discard a usable destination or write into a curses screen. */
      fprintf(stderr, "Couldn't open log file %s: %s\n", logfile, strerror(errno));
      if (!logfp) {
         logfp = tui_mode_enabled ? NULL : stdout;
      }
   }

   /* Default to asynchronous worker logging. A queue is deliberately retained across logger_end/reinitialization to avoid worker UAF. */
   if (cfg_get_bool("log.async-workers", true)) {
      if (!worker_log_queue) {
         worker_log_queue = ra_log_queue_new(8192);
      }

      if (worker_log_queue && !atomic_load(&worker_logging_enabled)) {
         logger_owner = pthread_self();
         logger_owner_valid = true;
         logger_drops_reported = ra_log_queue_dropped(worker_log_queue);
         atomic_store_explicit(&worker_logging_enabled, true, memory_order_release);
         logger_set_drain_context(NULL);
      }
   }
   // Load fine-grained log_filters from config
   load_log_filters_from_config();
   ra_syslog_start(cfg_get("log.syslog"), cfg_get("log.syslog.hostname"), cfg_get("log.syslog.app"));
   /* Log filters remain available for explicit diagnostics only. */
#ifdef LOGGER_TRACE_FILTERS
   log_dump_log_filters();
#endif
}

/* Reopen without resetting filters, callbacks or the asynchronous worker queue.
 * Called on the logger owner/core thread. Open first so errors preserve the
 * previous destination. File paths must already be expanded by cfg_get_path. */
bool logger_reopen(const char *path) {
   if (!path || !*path || (path[0] == '-' && !path[1])) {
      return false;
   }
   FILE *next = g_fopen(path, "ab");
   if (!next) {
      return false;
   }
   char *new_path = g_strdup(path);
   g_mutex_lock(&log_file_lock);
   FILE *old = logfp;
   logfp = next;
   if (old && old != stdout && old != stderr) {
      fclose(old);
   }
   g_free(log_file_path);
   log_file_path = new_path;
   log_file_limit = (guint64)cfg_get_uint("log.file.max-mib", 8) * 1024 * 1024;
   log_file_keep = MIN(cfg_get_uint("log.file.keep", 2), 16u);
   log_file_retry_us = 0;
   logger_file_measure_locked();
   g_mutex_unlock(&log_file_lock);
   return true;
}

void logger_set_tui_mode(bool tui_mode) {
   tui_mode_enabled = tui_mode;
   if (tui_mode && logfp == stdout) {
      logfp = NULL;
   }
}

void logger_set_show_timestamp(bool enabled) {
   cfg_log_show_ts = enabled;
}

void logger_end(void) {
   if (worker_log_queue) {
      atomic_store_explicit(&worker_logging_enabled, false, memory_order_release);

      if (logger_drain_source_ref) {
         g_source_destroy(logger_drain_source_ref);
         g_source_unref(logger_drain_source_ref);
         logger_drain_source_ref = NULL;
      }
      ra_log_queue_drain(worker_log_queue, SIZE_MAX);
      /* A late producer could have observed the enabled flag. Preserve the allocated queue until process exit, avoiding a use-after-free. */
   }

   ra_syslog_stop();
   g_mutex_lock(&log_file_lock);
   if (logfp && (logfp != stdout && logfp != stderr)) {
      fclose(logfp);
   }
   logfp = NULL;
   g_clear_pointer(&log_file_path, g_free);
   log_file_limit = log_file_bytes = 0;
   g_mutex_unlock(&log_file_lock);

   // free all registered callbacks
   struct log_callback *lp = log_callbacks;
   while (lp) {
      struct log_callback *next = lp->next;
      free(lp);
      lp = next;
   }
   log_callbacks = NULL;
   atomic_store_explicit(&log_raw_subscribers, 0, memory_order_release);

   // free all log_filters
   log_clear_filters();
}

int update_timestamp(void) {
   struct tm local_tm;

   // If we've already updated this second or have gone back in time, return
   // success, to save CPU
   if (last_ts_update >= now) {
      return 0;
   }
   last_ts_update = now;
   memset(latest_timestamp, 0, sizeof(latest_timestamp));

   if (rr_localtime_r(&now, &local_tm)) {
      if (strftime(latest_timestamp, sizeof(latest_timestamp), "%Y/%m/%d %H:%M:%S", &local_tm) == 0) {
         memset(latest_timestamp, 0, sizeof(latest_timestamp));
         snprintf(latest_timestamp, sizeof(latest_timestamp), "<%lu>", (unsigned long)now);
      }
   } else {
      return 1;
   }

   return 0;
}

void Log(logpriority_t priority, const char *subsys, const char *fmt, ...) {
   va_list ap;

   if (!subsys || !fmt) {
      fprintf(stderr, "Invalid Log request: No subsys/fmt\n");

      return;
   }
   va_start(ap, fmt);
   struct timespec submitted_time;
   bool delivering = ra_log_queue_delivery_time(&submitted_time);

   /* Only worker threads enqueue. The logger owner must deliver synchronously:
    * startup failure paths can exit before GLib has ever serviced the drain source, and the main thread must not lose their diagnostics. Queue deliveries
    * already bypass this branch via the delivery guard. */
   if (!delivering && atomic_load_explicit(&worker_logging_enabled, memory_order_acquire) && atomic_load_explicit(&logger_owner_valid, memory_order_acquire) &&
       !pthread_equal(pthread_self(), logger_owner)) {
      /* LOG_CRAZY never reaches callbacks, including RAW subscribers. Do not let a raw subscriber force filtered trace traffic into the queue. */
      bool visible = !debug_filter(subsys, priority);
      bool raw_delivery = priority != LOG_CRAZY && atomic_load_explicit(&log_raw_subscribers, memory_order_acquire) != 0;

      const bool security_forward = ra_syslog_enabled() && logger_security_info(subsys, priority);
      if (atomic_load_explicit(&worker_logging_enabled, memory_order_acquire) && (visible || raw_delivery || security_forward)) {
         unsigned skipped = 0;

         if (logger_worker_ingress_allowed(subsys, priority, &skipped)) {
            char message[1024];
            vsnprintf(message, sizeof(message), fmt, ap);

            if (skipped) {
               size_t n = strlen(message);
               snprintf(message + n, sizeof(message) - n, " [rate limit: %u earlier messages suppressed]", skipped);
            }
            ra_log_queue_push(worker_log_queue, priority, subsys, message);
         }
      }
      va_end(ap);

      return;
   }
   bool allowed = !debug_filter(subsys, priority);
   unsigned suppressed = 0;

   const bool security = logger_security_info(subsys, priority);
   if (allowed && !delivering && priority > LOG_AUDIT &&
       !(atomic_load(&security_info_floor) && security)) {
      pthread_rwlock_wrlock(&log_filters_lock);
      const struct log_filter *filter = log_matching_filter(subsys);

      if (filter && !log_rate_allowed(subsys, priority, filter->rate_count, filter->rate_seconds, &suppressed)) {
         allowed = false;
      }
      pthread_rwlock_unlock(&log_filters_lock);
   }

   /* LOG_CRAZY is file/console-only: do not invoke any registered callbacks, including RAW listeners, for high-volume trace traffic. */
   if (priority != LOG_CRAZY) {
      for (struct log_callback *cb = log_callbacks; cb; cb = cb->next) {
         if (cb->callback && (cb->policy == LOG_CALLBACK_RAW || allowed)) {
            va_list args;
            va_copy(args, ap);
            cb->callback(priority, subsys, fmt, args);
            va_end(args);
         }
      }
   }

   /* Syslog never exports CRAZY/BLITZ, even when locally selected. Its
    * security floor is independent of local filters. */
   const bool forward = ra_syslog_enabled() && priority >= LOG_CRIT && priority <= LOG_DEBUG &&
      (allowed || security) && strcmp(subsys, "logger.syslog");
   if (!allowed && !forward) {
      va_end(ap);
      return;
   }

   char queued_timestamp[64] = "";

   if (cfg_log_show_ts || forward) {
      if (!delivering) {
         const gint64 us = g_get_real_time();
         submitted_time.tv_sec = (time_t)(us / G_USEC_PER_SEC);
         submitted_time.tv_nsec = (long)((us % G_USEC_PER_SEC) * 1000);
      }
      if (cfg_log_show_ts) {
         struct tm tm;
         if (rr_localtime_r(&submitted_time.tv_sec, &tm)) {
            size_t used = strftime(queued_timestamp, sizeof(queued_timestamp),
                                   "%Y/%m/%d %H:%M:%S", &tm);
            if (used && cfg_log_microseconds) {
               snprintf(queued_timestamp + used, sizeof(queued_timestamp) - used,
                        ".%06ld", submitted_time.tv_nsec / 1000L);
            }
         }
      }
   }

   /* Format exactly once without a fixed buffer ceiling. Do not consume the original arguments while determining the required allocation. */
   va_list sizing;
   va_copy(sizing, ap);
   int length = vsnprintf(NULL, 0, fmt, sizing);
   va_end(sizing);

   if (length < 0 || (size_t)length == SIZE_MAX) {
      va_end(ap);

      return;
   }
   char *message = malloc((size_t)length + 1);

   if (!message) {
      fprintf(stderr, "Log: out of memory formatting %s message\n", subsys);
      va_end(ap);

      return;
   }
   vsnprintf(message, (size_t)length + 1, fmt, ap);
   va_end(ap);
   if (forward) {
      ra_syslog_submit(priority, subsys, message, &submitted_time, security || priority <= LOG_AUDIT);
   }
   if (!allowed) {
      free(message);
      return;
   }

   /* Output the prefix, message and suppression summary separately. This avoids allocating another copy or truncating at the output stage. */
   const char *level = log_priority_to_str(priority);
   g_mutex_lock(&log_file_lock);
   /* A conservative per-line allowance covers timestamps, prefixes and
    * the truncation/rate-limit markers. Binary append avoids CRLF expansion. */
   guint64 overhead = (guint64)strlen(subsys) + strlen(level) + 128;
   guint64 file_message_length = (guint64)length;
   bool file_allowed = true;
   if (log_file_path && log_file_limit) {
      if (!logfp && g_get_monotonic_time() >= log_file_retry_us) {
         logfp = g_fopen(log_file_path, "ab");
         if (logfp) {
            logger_file_measure_locked();
         } else {
            log_file_retry_us = g_get_monotonic_time() + 30 * G_USEC_PER_SEC;
         }
      }
      if (log_file_limit) {
         if (overhead >= log_file_limit) {
            file_allowed = false;
         } else {
            file_message_length = MIN(file_message_length, log_file_limit - overhead);
            const guint64 required = overhead + file_message_length;
            if (logfp && log_file_bytes > log_file_limit - required) {
               file_allowed = logger_file_rotate_locked();
            }
            if (!logfp || log_file_bytes > log_file_limit - required) {
               file_allowed = false;
            }
         }
      }
   }
   FILE *destinations[2] = {file_allowed ? logfp : NULL, NULL};

   if (!tui_mode_enabled && (!logfp || log_stdout) && logfp != stdout) {
      destinations[1] = stdout;
   }

   for (unsigned i = 0; i < 2; i++) {
      FILE *stream = destinations[i];

      if (!stream) {
         continue;
      }

      if (cfg_log_show_ts) {
         fprintf(stream, "[%s] ", queued_timestamp);
      }
      fprintf(stream, "<%s@%s> ", subsys, level);
      if (i == 0 && log_file_limit && file_message_length < (guint64)length) {
         fwrite(message, 1, (size_t)file_message_length, stream);
         fputs(" [truncated at file size limit]", stream);
      } else {
         fputs(message, stream);
      }

      if (suppressed) {
         fprintf(stream, " [rate limit: %u earlier messages suppressed]", suppressed);
      }
      fputc('\n', stream);
      if (fflush(stream) != 0 || ferror(stream)) {
         if (g_get_monotonic_time() >= log_file_retry_us) {
            fprintf(stderr, "logger: log write failed: %s\n", strerror(errno));
            log_file_retry_us = g_get_monotonic_time() + 30 * G_USEC_PER_SEC;
         }
         clearerr(stream);
      }
      if (i == 0 && log_file_limit) {
         log_file_bytes += overhead + file_message_length;
      }
   }
   g_mutex_unlock(&log_file_lock);

   free(message);
}

bool log_remove_callback(struct log_callback *log_callback) {
   struct log_callback *prev = NULL, *i = log_callbacks;
   while (i) {
      if (i == log_callback) {
         if (prev) {
            prev->next = i->next;
         } else {
            log_callbacks = i->next;
         }

         if (i->policy == LOG_CALLBACK_RAW) {
            atomic_fetch_sub_explicit(&log_raw_subscribers, 1, memory_order_release);
         }
         free(i);

         return true; // signal success
      }
      prev = i;
      i = i->next;
   }
   return false; // callback not found
}

struct log_callback *log_add_callback_token(bool (*log_va_cb)(logpriority_t, const char *, const char *, va_list), enum log_callback_policy policy) {
   if (policy != LOG_CALLBACK_RAW && policy != LOG_CALLBACK_FILTERED) {
      return NULL;
   }
   struct log_callback *newcb = malloc(sizeof(struct log_callback));

   if (!newcb) {
      fprintf(stderr, "OOM in log_set_callback!\n");

      return NULL;
   }
   memset(newcb, 0, sizeof(struct log_callback));
   newcb->callback = log_va_cb;
   newcb->policy = policy;

   if (log_callbacks) {
      // find the end
      struct log_callback *prev = NULL;
      struct log_callback *i = log_callbacks;

      while (i) {
         // continue the loop
         prev = i;
         i = i->next;
      }

      if (prev) {
         prev->next = newcb;
      }
   } else {
      // first entry, pop it at the top of the list
      log_callbacks = newcb;
   }

   if (policy == LOG_CALLBACK_RAW) {
      atomic_fetch_add_explicit(&log_raw_subscribers, 1, memory_order_release);
   }

   return newcb;
}

bool log_add_callback(bool (*callback)(logpriority_t, const char *, const char *, va_list), enum log_callback_policy policy) {
   return log_add_callback_token(callback, policy) != NULL;
}
