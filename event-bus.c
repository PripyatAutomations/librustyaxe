//
// librustyaxe/event-bus.c: Here we implement a way to hook various events by name
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
//
// A module will register its interest in an event by calling event_on().
//
// The listener registry is thread-safe. Synchronous callbacks execute in
// the emitter's thread. Dispatched callbacks are handed to a caller-supplied
// dispatcher, allowing things such as GTK to marshal callbacks onto their
// own event-loop thread without making librustyaxe depend on GLib.
//
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include <librustyaxe/core.h>
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

#define EVENT_NOMATCH "NOMATCH"

typedef struct event_entry {
   event_listener_t *listeners;
   size_t listener_count;

   event_binary_listener_t *binary_listeners;
   size_t binary_listener_count;

   /* Bumped on every add/remove so tokens can detect stale slots. */
   uint64_t generation;

#ifdef USE_PROFILING
   uint64_t emit_count;
   uint64_t payload_bytes;
   uint64_t inline_calls, inline_us, inline_max_us;
   uint64_t queued, completed, deferred_us, deferred_max_us, queue_wait_us, queue_wait_max_us;
#endif
} event_entry_t;

static dict *event_store = NULL;
static pthread_mutex_t event_lock = PTHREAD_MUTEX_INITIALIZER;
static event_entry_t *event_lookup_locked(const char *event);

#ifdef USE_PROFILING
typedef struct {
   char *event;
   uint64_t count, bytes;
   uint64_t inline_calls, inline_us, inline_max_us;
   uint64_t queued, completed, deferred_us, deferred_max_us, queue_wait_us, queue_wait_max_us;
} event_profile_row_t;

/* Called outside the registry lock, including from a GTK dispatcher thread. Only a pair of monotonic clock reads per callback in profiling builds. */
static uint64_t event_profile_clock_us(void) {
   struct timespec now;
   clock_gettime(CLOCK_MONOTONIC, &now);

   return (uint64_t)now.tv_sec * 1000000ull + (uint64_t)now.tv_nsec / 1000ull;
}

typedef struct {
   uint64_t inline_calls, inline_us, inline_max_us, queued;
} event_profile_work_t;

/* No lock is held while dispatching callbacks, which may re-enter the bus. */
static void event_profile_note_inline(const char *name, size_t bytes, const event_profile_work_t *work) {
   pthread_mutex_lock(&event_lock);
   event_entry_t *entry = event_lookup_locked(name);

   if (entry) {
      entry->payload_bytes += bytes;
      entry->inline_calls += work->inline_calls;
      entry->inline_us += work->inline_us;

      if (work->inline_max_us > entry->inline_max_us) {
         entry->inline_max_us = work->inline_max_us;
      }
      entry->queued += work->queued;
   }
   pthread_mutex_unlock(&event_lock);
}

static void event_profile_note_deferred(const char *name, uint64_t waited_us, uint64_t handled_us) {
   pthread_mutex_lock(&event_lock);
   event_entry_t *entry = event_lookup_locked(name);

   if (entry) {
      entry->completed++;
      entry->queue_wait_us += waited_us;
      entry->deferred_us += handled_us;

      if (waited_us > entry->queue_wait_max_us) {
         entry->queue_wait_max_us = waited_us;
      }

      if (handled_us > entry->deferred_max_us) {
         entry->deferred_max_us = handled_us;
      }
   }
   pthread_mutex_unlock(&event_lock);
}

bool event_profile_summary(event_profile_summary_t *summary) {
   if (!summary) {
      return false;
   }
   memset(summary, 0, sizeof(*summary));
   pthread_mutex_lock(&event_lock);
   int position = 0;
   const char *key = NULL;
   dict_value_t value;
   val_type_t type;
   while (event_store && (position = dict_enumerate_typed(event_store, position, &key, &value, &type)) >= 0) {
      if (type != VAL_PTR || !value.p) {
         continue;
      }
      const event_entry_t *entry = value.p;
      summary->emits += entry->emit_count;
      summary->payload_bytes += entry->payload_bytes;
      summary->inline_calls += entry->inline_calls;
      summary->inline_us += entry->inline_us;
      summary->queued += entry->queued;
      summary->completed += entry->completed;
      summary->deferred_us += entry->deferred_us;
      summary->queue_wait_us += entry->queue_wait_us;

      if (entry->inline_max_us > summary->max_inline_us) {
         summary->max_inline_us = entry->inline_max_us;
         snprintf(summary->slowest_event, sizeof(summary->slowest_event), "%s", key);
      }

      if (entry->deferred_max_us > summary->max_deferred_us) {
         summary->max_deferred_us = entry->deferred_max_us;
      }
   }
   pthread_mutex_unlock(&event_lock);

   return true;
}

static time_t event_profile_last_dump;
static long long event_profile_started_ms;

static int event_profile_compare(const void *a, const void *b) {
   const event_profile_row_t *left = a;
   const event_profile_row_t *right = b;

   if (left->count < right->count) {
      return 1;
   }

   if (left->count > right->count) {
      return -1;
   }

   return strcmp(left->event, right->event);
}

#else
bool event_profile_summary(event_profile_summary_t *summary) {
   if (summary) {
      memset(summary, 0, sizeof(*summary));
   }

   return false;
}

#endif

/* Dynamically grow profiling reports so one Log() call owns each dump. */
static bool profile_report_append(char **text, size_t *used, size_t *capacity, const char *format, ...) {
   va_list args, measure;
   va_start(args, format);
   va_copy(measure, args);
   int needed = vsnprintf(NULL, 0, format, measure);
   va_end(measure);

   if (needed < 0 || (size_t)needed > SIZE_MAX - *used - 1) {
      va_end(args);

      return false;
   }
   size_t required = *used + (size_t)needed + 1;

   if (required > *capacity) {
      size_t grown = *capacity ? *capacity : 512;
      while (grown < required) {
         if (grown > SIZE_MAX / 2) {
            grown = required;
            break;
         }
         grown *= 2;
      }
      char *replacement = realloc(*text, grown);

      if (!replacement) {
         va_end(args);

         return false;
      }
      *text = replacement;
      *capacity = grown;
   }
   vsnprintf(*text + *used, *capacity - *used, format, args);
   *used += (size_t)needed;
   va_end(args);

   return true;
}

void event_profile_dump(void) {
#ifdef USE_PROFILING
   const time_t current = time(NULL);

   pthread_mutex_lock(&event_lock);

   if (event_profile_last_dump && current - event_profile_last_dump < 900) {
      pthread_mutex_unlock(&event_lock);

      return;
   }
   event_profile_last_dump = current;
   const time_t elapsed = (mono_ms() - event_profile_started_ms) / 1000;

   size_t capacity = event_store ? event_store->used : 0;
   event_profile_row_t *rows = capacity ? xcalloc(capacity, sizeof(*rows)) : NULL;
   size_t used = 0;
   int rank = 0;
   const char *key = NULL;
   dict_value_t value;
   val_type_t type;

   while (event_store && rows && (rank = dict_enumerate_typed(event_store, rank, &key, &value, &type)) >= 0) {
      if (type == VAL_PTR && value.p) {
         event_entry_t *entry = value.p;

         if (entry->emit_count) {
            rows[used].event = xstrdup(key);
            rows[used].count = entry->emit_count;
            rows[used].bytes = entry->payload_bytes;
            rows[used].inline_calls = entry->inline_calls;
            rows[used].inline_us = entry->inline_us;
            rows[used].inline_max_us = entry->inline_max_us;
            rows[used].queued = entry->queued;
            rows[used].completed = entry->completed;
            rows[used].deferred_us = entry->deferred_us;
            rows[used].deferred_max_us = entry->deferred_max_us;
            rows[used].queue_wait_us = entry->queue_wait_us;
            rows[used].queue_wait_max_us = entry->queue_wait_max_us;
            used++;
         }
      }
   }
   pthread_mutex_unlock(&event_lock);

   // Log callbacks can emit events or unregister listeners. Own the names
   // and release the registry lock before calling any of those callbacks.
   if (used > 1) {
      qsort(rows, used, sizeof(*rows), event_profile_compare);
   }
   char *uptime = time_t2dhms(elapsed);
   char *report = NULL;
   size_t report_len = 0, report_capacity = 0;
   bool report_ok =
      profile_report_append(&report, &report_len, &report_capacity, "Event dispatch counts (cumulative, uptime=%s):", uptime ? uptime : "unknown");
   free(uptime);
   size_t limit = used < 32 ? used : 32;

   for (size_t i = 0; i < limit; i++) {
      report_ok = report_ok &&
                  profile_report_append(&report, &report_len, &report_capacity,
                                        "\n%s n=%llu bytes=%llu in=%llu avg=%.3fms max=%.3fms def=%llu/%llu avg=%.3fms max=%.3fms wait=%.3f/%.3fms",
                                        rows[i].event, (unsigned long long)rows[i].count, (unsigned long long)rows[i].bytes,
                                        (unsigned long long)rows[i].inline_calls, rows[i].inline_calls ? (double)rows[i].inline_us / rows[i].inline_calls / 1000.0 : 0.0,
                                        (double)rows[i].inline_max_us / 1000.0, (unsigned long long)rows[i].completed, (unsigned long long)rows[i].queued,
                                        rows[i].completed ? (double)rows[i].deferred_us / rows[i].completed / 1000.0 : 0.0, (double)rows[i].deferred_max_us / 1000.0,
                                        rows[i].completed ? (double)rows[i].queue_wait_us / rows[i].completed / 1000.0 : 0.0, (double)rows[i].queue_wait_max_us / 1000.0);
   }

   if (report_ok) {
      Log(LOG_DEBUG, "profile", "%s", report ? report : "");
   }
   free(report);

   for (size_t i = 0; i < used; i++) {
      free(rows[i].event);
   }

   free(rows);
#endif
}

typedef struct queued_event {
   event_cb_t cb;
   void *user;

   char *event;
   char *data;

   rrconn_t *cptr;
#ifdef USE_PROFILING
   uint64_t queued_us;
#endif
} queued_event_t;

typedef struct queued_binary_event {
   event_binary_cb_t cb;
   void *user;

   char *event;
   void *data;
   size_t len;

   rrconn_t *cptr;
#ifdef USE_PROFILING
   uint64_t queued_us;
#endif
} queued_binary_event_t;

/*
 * Opaque registration token records.
 *
 * A token identifies exactly one listener: the owning event, the callback, the user pointer, and a generation stamped by the entry. Registration order alone is
 * not enough because listeners may be removed by wildcards out from under a token; the generation counter lets event_off_token() verify the indexed slot still
 * holds the listener it was issued for.
 */
struct rr_event_token {
   char *event;
   bool binary;
   event_cb_t cb;
   event_binary_cb_t binary_cb;
   void *user;
   uint64_t generation;
   bool active;
   bool message;
   unsigned executing;
   struct rr_event_token *next;
};

static struct rr_event_token *event_tokens = NULL;
static pthread_cond_t event_idle_cond = PTHREAD_COND_INITIALIZER;

typedef struct owned_message_listener {
   rr_event_token_t token;
   char *domain;
   rr_event_message_cb_t cb;
   void *user;
   event_dispatch_t dispatch;
   void *dispatch_user;
   struct owned_message_listener *next;
} owned_message_listener_t;

static owned_message_listener_t *message_listeners;

typedef struct event_domain {
   char *name;
   event_dispatch_t dispatch;
   void *user;
   struct event_domain *next;
} event_domain_t;
static event_domain_t *event_domains;

bool event_domain_register(const char *name, event_dispatch_t dispatch, void *user) {
   if (!name || !*name || !dispatch) {
      return false;
   }
   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return false;
   }

   for (event_domain_t *d = event_domains; d; d = d->next) {
      if (!strcmp(d->name, name)) {
         pthread_mutex_unlock(&event_lock);

         return false;
      }
   }

   event_domain_t *d = xcalloc(1, sizeof(*d));
   d->name = xstrdup(name);
   d->dispatch = dispatch;
   d->user = user;
   d->next = event_domains;
   event_domains = d;
   pthread_mutex_unlock(&event_lock);

   return true;
}

bool event_domain_unregister(const char *name) {
   if (!name) {
      return false;
   }
   pthread_mutex_lock(&event_lock);
   event_domain_t **cursor = &event_domains;
   while (*cursor && strcmp((*cursor)->name, name)) {
      cursor = &(*cursor)->next;
   }

   if (!*cursor) {
      pthread_mutex_unlock(&event_lock);

      return false;
   }
   event_domain_t *d = *cursor;

   /* Every listener snapshots the dispatcher, so the domain cannot disappear while either message or ordinary event listeners still use it. */
   for (owned_message_listener_t *l = message_listeners; l; l = l->next) {
      if (l->domain && !strcmp(l->domain, d->name)) {
         pthread_mutex_unlock(&event_lock);

         return false;
      }
   }

   int position = 0;
   const char *event = NULL;
   dict_value_t value;
   val_type_t type;
   while (event_store && (position = dict_enumerate_typed(event_store, position, &event, &value, &type)) >= 0) {
      if (type != VAL_PTR || !value.p) {
         continue;
      }
      event_entry_t *entry = value.p;

      for (size_t i = 0; i < entry->listener_count; ++i) {
         event_listener_t *listener = &entry->listeners[i];

         if (listener->dispatch == d->dispatch && listener->dispatch_user == d->user) {
            pthread_mutex_unlock(&event_lock);

            return false;
         }
      }

      for (size_t i = 0; i < entry->binary_listener_count; ++i) {
         event_binary_listener_t *listener = &entry->binary_listeners[i];

         if (listener->dispatch == d->dispatch && listener->dispatch_user == d->user) {
            pthread_mutex_unlock(&event_lock);

            return false;
         }
      }
   }
   *cursor = d->next;
   free(d->name);
   free(d);
   pthread_mutex_unlock(&event_lock);

   return true;
}

static event_entry_t *event_get_or_create_locked(const char *event);

rr_event_token_t event_on_domain_token(const char *event, event_cb_t cb, void *user, const char *domain) {
   if (!event || !cb || !domain) {
      return NULL;
   }
   event_dispatch_t dispatcher = NULL;
   void *dispatcher_user = NULL;
   pthread_mutex_lock(&event_lock);

   for (event_domain_t *d = event_domains; d; d = d->next) {
      if (!strcmp(d->name, domain)) {
         dispatcher = d->dispatch;
         dispatcher_user = d->user;
         break;
      }
   }

   pthread_mutex_unlock(&event_lock);

   if (!dispatcher) {
      return NULL;
   }
   rr_event_token_t token = event_on_token_dispatch(event, cb, user, dispatcher, dispatcher_user);

   if (!token) {
      return NULL;
   }
   /* Mark exactly this registered listener as a cross-domain delivery. */
   pthread_mutex_lock(&event_lock);
   event_entry_t *entry = event_get_or_create_locked(event);

   if (entry) {
      for (size_t i = 0; i < entry->listener_count; ++i) {
         event_listener_t *l = &entry->listeners[i];

         if (l->cb == cb && l->user == user && l->dispatch == dispatcher && l->dispatch_user == dispatcher_user) {
            l->domain_delivery = true;
         }
      }
   }
   pthread_mutex_unlock(&event_lock);

   return token;
}

rr_event_token_t event_on_binary_domain_token(const char *event, event_binary_cb_t cb, void *user, const char *domain) {
   if (!event || !cb || !domain) {
      return NULL;
   }
   event_dispatch_t dispatch = NULL;
   void *dispatch_user = NULL;
   pthread_mutex_lock(&event_lock);

   for (event_domain_t *d = event_domains; d; d = d->next) {
      if (!strcmp(d->name, domain)) {
         dispatch = d->dispatch;
         dispatch_user = d->user;
         break;
      }
   }

   pthread_mutex_unlock(&event_lock);

   return dispatch ? event_on_binary_token_dispatch(event, cb, user, dispatch, dispatch_user) : NULL;
}

rr_event_token_t event_on_message_domain_token(const char *name, rr_event_message_cb_t cb, void *user, const char *domain) {
   if (!name || !cb || !domain) {
      return NULL;
   }
   pthread_mutex_lock(&event_lock);
   event_domain_t *d = event_domains;
   while (d && strcmp(d->name, domain)) {
      d = d->next;
   }

   if (!d || !event_store) {
      pthread_mutex_unlock(&event_lock);

      return NULL;
   }
   struct rr_event_token *token = xcalloc(1, sizeof(*token));
   token->event = xstrdup(name);
   token->active = true;
   token->message = true;
   token->user = user;
   token->next = event_tokens;
   event_tokens = token;
   owned_message_listener_t *listener = xcalloc(1, sizeof(*listener));
   *listener = (owned_message_listener_t){token, xstrdup(domain), cb, user, d->dispatch, d->user, message_listeners};
   message_listeners = listener;
   pthread_mutex_unlock(&event_lock);

   return token;
}

typedef struct {
   rr_event_message_cb_t cb;
   rr_event_token_t token;
   void *user;
   char *name, *sender;
   unsigned char *payload;
   size_t length;
   unsigned flags;
} pending_message_t;

static void deliver_message(void *opaque) {
   pending_message_t *p = opaque;
   const rr_event_message_t m = {p->name, p->sender, p->payload, p->length, p->flags};
   /* A queued event may outlive its subscription. Verify under the registry lock before invoking module code; draining the target loop is still required before
    * unloading callbacks already executing. */
   pthread_mutex_lock(&event_lock);
   bool active = p->token && p->token->active;

   if (active) {
      p->token->executing++;
   }
   pthread_mutex_unlock(&event_lock);

   if (active) {
      p->cb(&m, p->user);
      pthread_mutex_lock(&event_lock);

      if (--p->token->executing == 0) {
         pthread_cond_broadcast(&event_idle_cond);
      }
      pthread_mutex_unlock(&event_lock);
   }
   free(p->name);
   free(p->sender);
   free(p->payload);
   free(p);
}

rr_event_token_t event_on_message_token(const char *name, rr_event_message_cb_t cb, void *user, event_dispatch_t dispatch, void *dispatch_user) {
   if (!name || !cb) {
      return NULL;
   }
   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return NULL;
   }
   struct rr_event_token *token = xcalloc(1, sizeof(*token));
   token->event = xstrdup(name);
   token->active = true;
   token->message = true;
   token->user = user;
   token->next = event_tokens;
   event_tokens = token;
   owned_message_listener_t *listener = xcalloc(1, sizeof(*listener));
   *listener = (owned_message_listener_t){token, NULL, cb, user, dispatch, dispatch_user, message_listeners};
   message_listeners = listener;
   pthread_mutex_unlock(&event_lock);

   return token;
}

void event_emit_message(const rr_event_message_t *message) {
   if (!message || !message->name || (!message->payload && message->length)) {
      return;
   }
   typedef struct {
      rr_event_message_cb_t cb;
      void *user;
      event_dispatch_t dispatch;
      void *dispatch_user;
      rr_event_token_t token;
   } target_t;
   target_t *targets = NULL;
   size_t count = 0;
   pthread_mutex_lock(&event_lock);

   for (owned_message_listener_t *l = message_listeners; l; l = l->next) {
      if (!strcmp(l->token->event, message->name)) {
         targets = xrealloc(targets, (count + 1) * sizeof(*targets));
         targets[count++] = (target_t){l->cb, l->user, l->dispatch, l->dispatch_user, l->token};
      }
   }

   pthread_mutex_unlock(&event_lock);

   for (size_t i = 0; i < count; i++) {
      pending_message_t *p = xcalloc(1, sizeof(*p));
      p->cb = targets[i].cb;
      p->token = targets[i].token;
      p->user = targets[i].user;
      p->name = xstrdup(message->name);
      p->sender = xstrdup(message->sender ? message->sender : "");
      p->length = message->length;
      p->flags = message->flags;

      if (p->length) {
         p->payload = xmalloc(p->length);
         memcpy(p->payload, message->payload, p->length);
      }

      if (targets[i].dispatch) {
         targets[i].dispatch(deliver_message, p, targets[i].dispatch_user);
      } else {
         deliver_message(p);
      }
   }

   free(targets);
}

/*
 * Look up an event entry.
 *
 * Caller must hold event_lock.
 */
static event_entry_t *event_lookup_locked(const char *event) {
   if (!event_store || !event) {
      return NULL;
   }

   return dict_get_ptr(event_store, event, NULL);
}

/*
 * Look up or create an event entry.
 *
 * Caller must hold event_lock.
 */
static event_entry_t *event_get_or_create_locked(const char *event) {
   event_entry_t *entry;

   entry = event_lookup_locked(event);

   if (entry) {
      return entry;
   }

   entry = xcalloc(1, sizeof(*entry));

   if (dict_add_ptr(event_store, event, entry) != 0) {
      free(entry);

      return NULL;
   }

   return entry;
}

/*
 * Free an event entry and its listener arrays.
 *
 * Listener structures are stored directly in the arrays, so there are no individual listener allocations to release.
 */
static void event_entry_free(event_entry_t *entry) {
   if (!entry) {
      return;
   }

   free(entry->listeners);
   free(entry->binary_listeners);
   free(entry);
}

/*
 * Remove an empty event entry.
 *
 * Caller must hold event_lock.
 */
static void event_remove_if_empty_locked(const char *event, event_entry_t *entry) {
   if (!event || !entry) {
      return;
   }

   if (entry->listener_count != 0 || entry->binary_listener_count != 0) {
      return;
   }

   /*
    * dict_del() frees the dictionary key but VAL_PTR does not free the pointed-to object, so free the entry ourselves.
    */
   dict_del(event_store, event);
   event_entry_free(entry);
}

/*
 * Run a queued text callback in the destination dispatcher/thread.
 */
static void event_dispatch_run(void *arg) {
   queued_event_t *queued = arg;

   if (!queued) {
      return;
   }
#ifdef USE_PROFILING
   const uint64_t started = event_profile_clock_us();
#endif
   queued->cb(queued->event, queued->data, queued->cptr, queued->user);
#ifdef USE_PROFILING
   const uint64_t finished = event_profile_clock_us();
   event_profile_note_deferred(queued->event, started - queued->queued_us, finished - started);
#endif

   free(queued->event);
   free(queued->data);
   free(queued);
}

/*
 * Run a queued binary callback in the destination dispatcher/thread.
 */
static void event_dispatch_binary_run(void *arg) {
   queued_binary_event_t *queued = arg;

   if (!queued) {
      return;
   }
#ifdef USE_PROFILING
   const uint64_t started = event_profile_clock_us();
#endif
   queued->cb(queued->event, queued->data, queued->len, queued->cptr, queued->user);
#ifdef USE_PROFILING
   const uint64_t finished = event_profile_clock_us();
   event_profile_note_deferred(queued->event, started - queued->queued_us, finished - started);
#endif

   free(queued->event);
   free(queued->data);
   free(queued);
}

/* The dispatcher trampoline has the same function pointer for *every*
 * subscriber of a given event kind. Hash the actual callback representation
 * so a slow GTK/core event can be traced to its owning consumer, without an
 * ISO C-invalid function->object-pointer cast or an ASLR-sensitive address. */
static unsigned event_diagnostic_hash(const unsigned char *bytes, size_t count) {
   unsigned hash = 2166136261u;
   for (size_t i = 0; i < count; i++) {
      hash = (hash ^ bytes[i]) * 16777619u;
   }
   return hash;
}
bool event_delivery_diagnostic(event_dispatch_fn_t fn, const void *arg, char *event_name, size_t event_name_size, unsigned *subscriber_id) {
   if (event_name && event_name_size) {
      event_name[0] = '\0';
   }
   if (subscriber_id) {
      *subscriber_id = 0;
   }
   if (!arg || !event_name || !event_name_size) {
      return false;
   }
   const char *event = NULL;
   if (fn == deliver_message) {
      const pending_message_t *p = arg;
      event = p->name;
      if (subscriber_id) {
         *subscriber_id = event_diagnostic_hash((const unsigned char *)&p->cb, sizeof(p->cb));
      }
   } else if (fn == event_dispatch_run) {
      const queued_event_t *p = arg;
      event = p->event;
      if (subscriber_id) {
         *subscriber_id = event_diagnostic_hash((const unsigned char *)&p->cb, sizeof(p->cb));
      }
   } else if (fn == event_dispatch_binary_run) {
      const queued_binary_event_t *p = arg;
      event = p->event;
      if (subscriber_id) {
         *subscriber_id = event_diagnostic_hash((const unsigned char *)&p->cb, sizeof(p->cb));
      }
   } else {
      return false;
   }
   if (!event) {
      return false;
   }
   size_t index = 0;
   for (const unsigned char *p = (const unsigned char *)event; *p && index < event_name_size - 1; p++) {
      unsigned char c = *p;
      event_name[index++] =
         (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == '/' || c == ':' ? c : '_';
   }
   event_name[index] = '\0';
   return true;
}

/*
 * Deliver one text event to one listener.
 */
static void event_fire_listener(const event_listener_t *listener, const char *event, rrconn_t *cptr, const char *data) {
   if (!listener || !listener->cb) {
      return;
   }

   if (!listener->dispatch) {
      Log(LOG_CRAZY, "event", "Firing event %s from cptr:<%p> with data:<%p> user:<%p>", event, cptr, data, listener->user);
      // Fire the callback
      listener->cb(event, data, cptr, listener->user);

      return;
   }

   queued_event_t *queued = xcalloc(1, sizeof(*queued));

   queued->cb = listener->cb;
   queued->user = listener->user;
   queued->event = xstrdup(event);
   queued->data = data ? xstrdup(data) : NULL;
   queued->cptr = listener->domain_delivery ? NULL : cptr;
#ifdef USE_PROFILING
   queued->queued_us = event_profile_clock_us();
#endif

   Log(LOG_CRAZY, "event", "Dispatching event %s from cptr:<%p> user:<%p>", event, cptr, listener->user);
   listener->dispatch(event_dispatch_run, queued, listener->dispatch_user);
}

/*
 * Deliver one binary event to one listener.
 */
static void event_fire_binary_listener(const event_binary_listener_t *listener, const char *event, rrconn_t *cptr, const void *data, size_t len) {
   if (!listener || !listener->cb) {
      return;
   }

   if (!listener->dispatch) {
      Log(LOG_CRAZY, "event",
          "Firing binary event %s from cptr:<%p> with data:<%p> "
          "len %zu user:<%p>",
          event, cptr, data, len, listener->user);

      listener->cb(event, data, len, cptr, listener->user);

      return;
   }

   queued_binary_event_t *queued = xcalloc(1, sizeof(*queued));
   queued->cb = listener->cb;
   queued->user = listener->user;
   queued->event = xstrdup(event);
   queued->len = len;
   queued->cptr = cptr;
#ifdef USE_PROFILING
   queued->queued_us = event_profile_clock_us();
#endif

   if (data && len) {
      queued->data = xmalloc(len);
      memcpy(queued->data, data, len);
   }

   Log(LOG_CRAZY, "event",
       "Dispatching binary event %s from cptr:<%p> "
       "len %zu user:<%p>",
       event, cptr, len, listener->user);

   listener->dispatch(event_dispatch_binary_run, queued, listener->dispatch_user);
}

/*
 * Snapshot the text listener array.
 *
 * This is what allows event_off() or event_on() to safely execute while callbacks are running. The snapshot contains listener structures by value, not pointers
 * into the live registry.
 *
 * Caller must hold event_lock.
 */
static event_listener_t *event_snapshot_locked(event_entry_t *entry, size_t *count) {
   event_listener_t *snapshot;
   *count = 0;

   if (!entry || !entry->listener_count) {
      return NULL;
   }

   snapshot = xmalloc(sizeof(*snapshot) * entry->listener_count);
   memcpy(snapshot, entry->listeners, sizeof(*snapshot) * entry->listener_count);
   *count = entry->listener_count;

   return snapshot;
}

/*
 * Snapshot the binary listener array.
 *
 * Caller must hold event_lock.
 */
static event_binary_listener_t *event_binary_snapshot_locked(event_entry_t *entry, size_t *count) {
   event_binary_listener_t *snapshot;

   *count = 0;

   if (!entry || !entry->binary_listener_count) {
      return NULL;
   }

   snapshot = xmalloc(sizeof(*snapshot) * entry->binary_listener_count);
   memcpy(snapshot, entry->binary_listeners, sizeof(*snapshot) * entry->binary_listener_count);
   *count = entry->binary_listener_count;

   return snapshot;
}

void event_init(void) {
   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      event_store = dict_new();
#ifdef USE_PROFILING
      event_profile_started_ms = mono_ms();
      event_profile_last_dump = 0;
#endif
   }

   pthread_mutex_unlock(&event_lock);
}

/*
 * Subscribe to a synchronous text event.
 */
void event_on(const char *event, event_cb_t cb, void *user) {
   event_on_dispatch(event, cb, user, NULL, NULL);
}

/*
 * Subscribe to a text event using a dispatcher.
 */
void event_on_dispatch(const char *event, event_cb_t cb, void *user, event_dispatch_t dispatch, void *dispatch_user) {
   event_entry_t *entry;

   if (!event || !cb) {
      return;
   }

   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry = event_get_or_create_locked(event);

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry->listeners = xrealloc(entry->listeners, sizeof(*entry->listeners) * (entry->listener_count + 1));

   event_listener_t *listener = &entry->listeners[entry->listener_count++];
   memset(listener, 0, sizeof(*listener));

   listener->cb = cb;
   listener->user = user;
   listener->dispatch = dispatch;
   listener->dispatch_user = dispatch_user;
   entry->generation++;

   pthread_mutex_unlock(&event_lock);
}

/*
 * Register a listener and return an opaque token owning it.
 *
 * Tokens are allocated here and recorded on a module-agnostic list so shutdown paths can audit outstanding registrations.
 */

rr_event_token_t event_on_token(const char *event, event_cb_t cb, void *user) {
   return event_on_token_dispatch(event, cb, user, NULL, NULL);
}

rr_event_token_t event_on_binary_token(const char *event, event_binary_cb_t cb, void *user) {
   return event_on_binary_token_dispatch(event, cb, user, NULL, NULL);
}

rr_event_token_t event_on_token_dispatch(const char *event, event_cb_t cb, void *user, event_dispatch_t dispatch, void *dispatch_user) {
   if (!event || !cb) {
      return NULL;
   }

   event_entry_t *entry = NULL;

   pthread_mutex_lock(&event_lock);

   if (event_store) {
      entry = event_get_or_create_locked(event);
   }

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return NULL;
   }

   entry->listeners = xrealloc(entry->listeners, sizeof(*entry->listeners) * (entry->listener_count + 1));
   event_listener_t *listener = &entry->listeners[entry->listener_count++];
   memset(listener, 0, sizeof(*listener));
   listener->cb = cb;
   listener->user = user;
   listener->dispatch = dispatch;
   listener->dispatch_user = dispatch_user;
   entry->generation++;

   /* The token is issued after the listener exists, using the current generation; a later wildcard removal bumps it and invalidates the slot match. */
   struct rr_event_token *token = xcalloc(1, sizeof(*token));
   token->event = xstrdup(event);
   token->binary = false;
   token->cb = cb;
   token->user = user;
   token->generation = entry->generation;
   token->active = true;
   token->next = event_tokens;
   event_tokens = token;
   pthread_mutex_unlock(&event_lock);

   return token;
}

rr_event_token_t event_on_binary_token_dispatch(const char *event, event_binary_cb_t cb, void *user, event_dispatch_t dispatch, void *dispatch_user) {
   if (!event || !cb) {
      return NULL;
   }

   event_entry_t *entry = NULL;
   pthread_mutex_lock(&event_lock);

   if (event_store) {
      entry = event_get_or_create_locked(event);
   }

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return NULL;
   }

   entry->binary_listeners = xrealloc(entry->binary_listeners, sizeof(*entry->binary_listeners) * (entry->binary_listener_count + 1));
   event_binary_listener_t *listener = &entry->binary_listeners[entry->binary_listener_count++];
   memset(listener, 0, sizeof(*listener));

   listener->cb = cb;
   listener->user = user;
   listener->dispatch = dispatch;
   listener->dispatch_user = dispatch_user;
   entry->generation++;

   struct rr_event_token *token = xcalloc(1, sizeof(*token));
   token->event = xstrdup(event);
   token->binary = true;
   token->binary_cb = cb;
   token->user = user;
   token->generation = entry->generation;
   token->active = true;
   token->next = event_tokens;
   event_tokens = token;
   pthread_mutex_unlock(&event_lock);

   return token;
}

/*
 * Unregister the listener a token owns.
 *
 * The token identifies its listener by event + callback + user; the generation check detects when that listener was already removed (e.g. by a wildcard
 * event_off()) so the wrong listener is never dropped when several share a callback. Already-unregistered tokens are a no-op.
 */
void event_off_token(rr_event_token_t token_handle) {
   struct rr_event_token *token = token_handle;

   if (!token || !token->active) {
      return;
   }

   pthread_mutex_lock(&event_lock);

   if (token->message) {
      owned_message_listener_t **cursor = &message_listeners;
      while (*cursor) {
         if ((*cursor)->token == token) {
            owned_message_listener_t *old = *cursor;
            *cursor = old->next;
            free(old->domain);
            free(old);
            break;
         }
         cursor = &(*cursor)->next;
      }
      token->active = false;
      pthread_mutex_unlock(&event_lock);

      return;
   }

   if (event_store) {
      event_entry_t *entry = event_lookup_locked(token->event);

      if (entry) {
         if (token->binary) {
            for (size_t i = 0; i < entry->binary_listener_count; i++) {
               event_binary_listener_t *l = &entry->binary_listeners[i];

               if (l->cb == token->binary_cb && l->user == token->user) {
                  memmove(&entry->binary_listeners[i], &entry->binary_listeners[i + 1],
                          (entry->binary_listener_count - i - 1) * sizeof(*entry->binary_listeners));
                  entry->binary_listener_count--;
                  entry->generation++;
                  break;
               }
            }

            if (!entry->binary_listener_count) {
               free(entry->binary_listeners);
               entry->binary_listeners = NULL;
            }
         } else {
            for (size_t i = 0; i < entry->listener_count; i++) {
               event_listener_t *l = &entry->listeners[i];

               if (l->cb == token->cb && l->user == token->user) {
                  memmove(&entry->listeners[i], &entry->listeners[i + 1], (entry->listener_count - i - 1) * sizeof(*entry->listeners));
                  entry->listener_count--;
                  entry->generation++;
                  break;
               }
            }

            if (!entry->listener_count) {
               free(entry->listeners);
               entry->listeners = NULL;
            }
         }

         event_remove_if_empty_locked(token->event, entry);
      }
   }
   token->active = false;
   pthread_mutex_unlock(&event_lock);
}

/* Wait for a cancelled message listener's callbacks already running. Never call from inside that listener: it would deadlock. */
void event_message_token_drain(rr_event_token_t token) {
   if (!token) {
      return;
   }
   pthread_mutex_lock(&event_lock);

   if (token->message) {
      while (token->executing) {
         pthread_cond_wait(&event_idle_cond, &event_lock);
      }
   }
   pthread_mutex_unlock(&event_lock);
}

void event_on_binary(const char *event, event_binary_cb_t cb, void *user) {
   event_on_binary_dispatch(event, cb, user, NULL, NULL);
}

/*
 * Compatibility alias.
 */
void event_register_binary(const char *event, event_binary_cb_t cb, void *user) {
   event_on_binary(event, cb, user);
}

/*
 * Subscribe to a binary event using a dispatcher.
 */
void event_on_binary_dispatch(const char *event, event_binary_cb_t cb, void *user, event_dispatch_t dispatch, void *dispatch_user) {
   event_entry_t *entry;

   if (!event || !cb) {
      return;
   }

   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry = event_get_or_create_locked(event);

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry->binary_listeners = xrealloc(entry->binary_listeners, sizeof(*entry->binary_listeners) * (entry->binary_listener_count + 1));

   event_binary_listener_t *listener = &entry->binary_listeners[entry->binary_listener_count++];
   memset(listener, 0, sizeof(*listener));

   listener->cb = cb;
   listener->user = user;
   listener->dispatch = dispatch;
   listener->dispatch_user = dispatch_user;

   pthread_mutex_unlock(&event_lock);
}

void event_emit(const char *event, rrconn_t *cptr, const char *data) {
   event_listener_t *snapshot = NULL;
   size_t count = 0;
#ifdef USE_PROFILING
   bool profile = false;
#endif

   if (!event) {
      return;
   }

   Log(LOG_CRAZY, "event", "send event %s (%zu bytes)", event, data ? strlen(data) : 0);

   pthread_mutex_lock(&event_lock);

   if (event_store) {
      event_entry_t *entry = event_lookup_locked(event);

#ifdef USE_PROFILING

      if (entry) {
         entry->emit_count++;
         profile = true;
      }
#endif
      snapshot = event_snapshot_locked(entry, &count);
   }

   pthread_mutex_unlock(&event_lock);

#ifdef USE_PROFILING

   if (profile) {
      event_profile_dump();
   }
#endif

   if (count) {
#ifdef USE_PROFILING
      event_profile_work_t work = {0};
#endif

      for (size_t i = 0; i < count; i++) {
#ifdef USE_PROFILING
         const uint64_t started = event_profile_clock_us();
#endif
         event_fire_listener(&snapshot[i], event, cptr, data);
#ifdef USE_PROFILING

         if (snapshot[i].dispatch) {
            work.queued++;
         } else {
            const uint64_t elapsed = event_profile_clock_us() - started;
            work.inline_calls++;
            work.inline_us += elapsed;

            if (elapsed > work.inline_max_us) {
               work.inline_max_us = elapsed;
            }
         }
#endif
      }

#ifdef USE_PROFILING
      event_profile_note_inline(event, data ? strlen(data) : 0, &work);
#endif

      Log(LOG_CRAZY, "event.match", "Event %s from cptr:<%p> hit %zu times", event, cptr, count);
      free(snapshot);

      return;
   }

   free(snapshot);

   /*
    * No normal listener matched. Snapshot NOMATCH separately.
    */
   pthread_mutex_lock(&event_lock);

   if (event_store) {
      event_entry_t *nomatch = event_lookup_locked(EVENT_NOMATCH);
      snapshot = event_snapshot_locked(nomatch, &count);
   }

   pthread_mutex_unlock(&event_lock);

   if (count) {
#ifdef USE_PROFILING
      event_profile_work_t work = {0};
#endif
#if defined(DEBUG_EVENTS)

      if (cptr && cptr->chatname) {
         Log(LOG_CRAZY, "event.nomatch", "Event %s from cptr:<%p> didn't match; firing NOMATCH", event, cptr);
      } else {
         Log(LOG_CRAZY, "event.nomatch", "Event %s didn't match; firing NOMATCH", event);
      }
#endif // DEBUG_EVENTS

      for (size_t i = 0; i < count; i++) {
#ifdef USE_PROFILING
         const uint64_t started = event_profile_clock_us();
#endif
         event_fire_listener(&snapshot[i], event, cptr, data);
#ifdef USE_PROFILING

         if (snapshot[i].dispatch) {
            work.queued++;
         } else {
            const uint64_t elapsed = event_profile_clock_us() - started;
            work.inline_calls++;
            work.inline_us += elapsed;

            if (elapsed > work.inline_max_us) {
               work.inline_max_us = elapsed;
            }
         }
#endif
      }

#ifdef USE_PROFILING
      event_profile_note_inline(event, data ? strlen(data) : 0, &work);
#endif
   } else {
      Log(LOG_CRAZY, "event.nomatch",
          "Event %s from cptr:<%p> didn't match anything. "
          "data: |%s|",
          event, cptr, data ? data : "(null)");
   }

   free(snapshot);
}

void event_emit_binary(const char *event, rrconn_t *cptr, const void *data, size_t len) {
   event_binary_listener_t *snapshot = NULL;
   size_t count = 0;
#ifdef USE_PROFILING
   bool profile = false;
#endif

   if (!event) {
      return;
   }

   Log(LOG_CRAZY, "event", "send binary event %s: %zu bytes", event, len);
   pthread_mutex_lock(&event_lock);

   if (event_store) {
      event_entry_t *entry = event_lookup_locked(event);

#ifdef USE_PROFILING

      if (entry) {
         entry->emit_count++;
         profile = true;
      }
#endif

      snapshot = event_binary_snapshot_locked(entry, &count);
   }

   pthread_mutex_unlock(&event_lock);

#ifdef USE_PROFILING

   if (profile) {
      event_profile_dump();
   }
#endif

#ifdef USE_PROFILING
   event_profile_work_t work = {0};
#endif

   for (size_t i = 0; i < count; i++) {
#ifdef USE_PROFILING
      const uint64_t started = event_profile_clock_us();
#endif
      event_fire_binary_listener(&snapshot[i], event, cptr, data, len);
#ifdef USE_PROFILING

      if (snapshot[i].dispatch) {
         work.queued++;
      } else {
         const uint64_t elapsed = event_profile_clock_us() - started;
         work.inline_calls++;
         work.inline_us += elapsed;

         if (elapsed > work.inline_max_us) {
            work.inline_max_us = elapsed;
         }
      }
#endif
   }

#ifdef USE_PROFILING
   event_profile_note_inline(event, len, &work);
#endif

   free(snapshot);

   if (!count) {
      Log(LOG_CRAZY, "event.nomatch", "Binary event %s from cptr:<%p> didn't match anything (%zu bytes)", event, cptr, len);
   } else {
      Log(LOG_CRAZY, "event.match", "Binary event %s from cptr:<%p> hit %zu times", event, cptr, count);
   }
}

void event_emit_dict(const char *event, rrconn_t *cptr, dict *data) {
   const char *jp = NULL;

   if (data) {
      jp = dict2json(data);
   }

   if (jp) {
      event_emit(event, cptr, jp);
      free((void *)jp);
   }
}

/*
 * Remove matching text listeners.
 *
 * As with the old implementation:
 *
 *    cb == NULL    matches any callback user == NULL  matches any user pointer
 */
void event_off(const char *event, event_cb_t cb, void *user) {
   event_entry_t *entry;

   if (!event) {
      return;
   }

   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry = event_lookup_locked(event);

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   for (size_t i = 0; i < entry->listener_count;) {
      event_listener_t *listener = &entry->listeners[i];

      if ((!cb || listener->cb == cb) && (!user || listener->user == user)) {
         memmove(&entry->listeners[i], &entry->listeners[i + 1], (entry->listener_count - i - 1) * sizeof(*entry->listeners));

         entry->listener_count--;
         continue;
      }

      i++;
   }

   if (!entry->listener_count) {
      free(entry->listeners);
      entry->listeners = NULL;
   }
   event_remove_if_empty_locked(event, entry);
   pthread_mutex_unlock(&event_lock);
}

/*
 * Remove matching binary listeners.
 */
void event_off_binary(const char *event, event_binary_cb_t cb, void *user) {
   event_entry_t *entry;

   if (!event) {
      return;
   }

   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   entry = event_lookup_locked(event);

   if (!entry) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   for (size_t i = 0; i < entry->binary_listener_count;) {
      event_binary_listener_t *listener = &entry->binary_listeners[i];

      if ((!cb || listener->cb == cb) && (!user || listener->user == user)) {
         memmove(&entry->binary_listeners[i], &entry->binary_listeners[i + 1], (entry->binary_listener_count - i - 1) * sizeof(*entry->binary_listeners));

         entry->binary_listener_count--;
         continue;
      }

      i++;
   }

   if (!entry->binary_listener_count) {
      free(entry->binary_listeners);
      entry->binary_listeners = NULL;
   }

   event_remove_if_empty_locked(event, entry);
   pthread_mutex_unlock(&event_lock);
}

/*
 * Optional cleanup.
 *
 * event_store contains VAL_PTR values, so dict_free() deliberately does not free the event_entry_t objects. Enumerate and release them first.
 *
 * Do not call event_shutdown() while dispatched callbacks remain queued if their user/dispatch_user objects are being destroyed at the same time. The queued
 * callback itself owns its copied event payload, but user pointers remain borrowed.
 */
void event_shutdown(void) {
   pthread_mutex_lock(&event_lock);

   if (!event_store) {
      pthread_mutex_unlock(&event_lock);

      return;
   }

   const char *key;
   dict_value_t val;
   val_type_t type;
   int rank = 0;

   while ((rank = dict_enumerate_typed(event_store, rank, &key, &val, &type)) >= 0) {
      if (type == VAL_PTR) {
         event_entry_free(val.p);
      }
   }
   while (event_domains) {
      event_domain_t *next = event_domains->next;
      free(event_domains->name);
      free(event_domains);
      event_domains = next;
   }
   while (message_listeners) {
      owned_message_listener_t *next = message_listeners->next;
      message_listeners->token->active = false;
      free(message_listeners->domain);
      free(message_listeners);
      message_listeners = next;
   }
   dict_free(event_store);
   event_store = NULL;
   pthread_mutex_unlock(&event_lock);
}
