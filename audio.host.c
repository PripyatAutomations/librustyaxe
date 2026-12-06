// SPDX-License-Identifier: MIT
#include <librustyaxe/audio.host.h>
#include <librustyaxe/logger.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#define RR_AUDIO_MAX_BACKENDS 8
struct rr_audio_host_stream {
   const rr_audio_host_backend_t *backend;
   void *driver_stream;
   bool capture;
};
static const rr_audio_host_backend_t *backends[RR_AUDIO_MAX_BACKENDS];
static unsigned live_streams[RR_AUDIO_MAX_BACKENDS];
static unsigned live_endpoints[RR_AUDIO_MAX_BACKENDS];
static GMutex audio_host_lock;
/* A PCM endpoint's label is handed to optional backends on its own worker
 * thread, so concurrent server/client streams cannot overwrite one another.
 * No change to RR_AUDIO_HOST_ABI or to backend.open(). */
static GPrivate audio_stream_client_name = G_PRIVATE_INIT(g_free);
void rr_audio_host_stream_client_name_set(const char *name) {
   g_private_replace(&audio_stream_client_name, name && *name ? g_strdup(name) : NULL);
}
const char *rr_audio_host_stream_client_name_get(void) {
   return g_private_get(&audio_stream_client_name);
}

static unsigned live_virtuals[RR_AUDIO_MAX_BACKENDS];
/* One inventory for every RustyAxe consumer. Backends perform their
 * bounded enumeration on a worker; the application never probes Pulse or
 * ALSA directly from its main loop. */
static GThread *inventory_thread;
static GAsyncQueue *inventory_completed;
static GPtrArray *inventory_snapshot;
static GPtrArray *inventory_profiles;
static gboolean inventory_busy;
static gboolean inventory_refresh_pending;
static uint64_t inventory_revision;
typedef struct {
   GPtrArray *rows, *profiles;
} rr_audio_inventory_scan_t;
static void inventory_record(const rr_audio_host_device_t *device, void *opaque) {
   rr_audio_inventory_scan_t *scan = opaque;
   if (!device || !device->backend[0] || !device->name[0] || !device->direction[0] || scan->rows->len >= 1024) {
      return;
   }
   for (guint i = 0; i < scan->rows->len; i++) {
      rr_audio_host_device_t *prev = g_ptr_array_index(scan->rows, i);
      if (!strcmp(prev->backend, device->backend) && !strcmp(prev->direction, device->direction) && !strcmp(prev->name, device->name)) {
         *prev = *device;
         return;
      }
   }
   rr_audio_host_device_t *copy = g_new(rr_audio_host_device_t, 1);
   *copy = *device;
   g_ptr_array_add(scan->rows, copy);
}
static void inventory_profile_record(const rr_audio_host_profile_t *profile, void *opaque) {
   rr_audio_inventory_scan_t *scan = opaque;
   if (!profile || !profile->card[0] || !profile->name[0] || scan->profiles->len >= 1024) {
      return;
   }
   rr_audio_host_profile_t *copy = g_new(rr_audio_host_profile_t, 1);
   *copy = *profile;
   g_ptr_array_add(scan->profiles, copy);
}
typedef struct {
   GPtrArray *rows, *profiles;
} rr_audio_inventory_result_t;
static gpointer inventory_worker(gpointer unused) {
   (void)unused;
   rr_audio_inventory_scan_t scan = {.rows = g_ptr_array_new_with_free_func(g_free), .profiles = g_ptr_array_new_with_free_func(g_free)};
   rr_audio_host_enumerate(inventory_record, &scan);
   rr_audio_host_profiles("pulse", NULL, inventory_profile_record, &scan);
   rr_audio_inventory_result_t *result = g_new0(rr_audio_inventory_result_t, 1);
   result->rows = scan.rows;
   result->profiles = scan.profiles;
   g_async_queue_push(inventory_completed, result);
   return NULL;
}
bool rr_audio_host_inventory_request(void) {
   if (inventory_busy) {
      inventory_refresh_pending = TRUE;
      return true;
   }
   if (!inventory_completed) {
      inventory_completed = g_async_queue_new();
   }
   inventory_busy = TRUE;
   inventory_thread = g_thread_new("rr-audio-inventory", inventory_worker, NULL);
   if (!inventory_thread) {
      inventory_busy = FALSE;
      return false;
   }
   return true;
}
bool rr_audio_host_inventory_poll(void) {
   if (!inventory_completed || !inventory_busy) {
      return false;
   }
   rr_audio_inventory_result_t *result = g_async_queue_try_pop(inventory_completed);
   if (!result) {
      return false;
   }
   GPtrArray *next = result->rows;
   g_thread_join(inventory_thread);
   inventory_thread = NULL;
   inventory_busy = FALSE;
   gboolean changed = !inventory_snapshot || inventory_snapshot->len != next->len;
   if (!changed) {
      for (guint i = 0; i < next->len; i++) {
         const rr_audio_host_device_t *want = g_ptr_array_index(next, i);
         gboolean found = FALSE;
         for (guint j = 0; j < inventory_snapshot->len; j++) {
            const rr_audio_host_device_t *old = g_ptr_array_index(inventory_snapshot, j);
            if (!memcmp(old, want, sizeof(*want))) {
               found = TRUE;
               break;
            }
         }
         if (!found) {
            changed = TRUE;
            break;
         }
      }
   }
   if (inventory_snapshot) {
      g_ptr_array_unref(inventory_snapshot);
   }
   inventory_snapshot = next;
   g_clear_pointer(&inventory_profiles, g_ptr_array_unref);
   inventory_profiles = result->profiles;
   g_free(result);
   inventory_revision++;
   if (inventory_refresh_pending) {
      inventory_refresh_pending = FALSE;
      rr_audio_host_inventory_request();
   }
   return changed;
}
uint64_t rr_audio_host_inventory_revision(void) {
   return inventory_revision;
}
void rr_audio_host_inventory_foreach(rr_audio_host_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   for (guint i = 0; inventory_snapshot && i < inventory_snapshot->len; i++) {
      visit(g_ptr_array_index(inventory_snapshot, i), user);
   }
}
void rr_audio_host_inventory_profiles(rr_audio_host_profile_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   for (guint i = 0; inventory_profiles && i < inventory_profiles->len; i++) {
      visit(g_ptr_array_index(inventory_profiles, i), user);
   }
}
void rr_audio_host_inventory_shutdown(void) {
   if (inventory_thread) {
      g_thread_join(inventory_thread);
      inventory_thread = NULL;
   }
   if (inventory_completed) {
      gpointer next;
      while ((next = g_async_queue_try_pop(inventory_completed))) {
         rr_audio_inventory_result_t *result = next;
         g_ptr_array_unref(result->rows);
         g_ptr_array_unref(result->profiles);
         g_free(result);
      }
      g_async_queue_unref(inventory_completed);
      inventory_completed = NULL;
   }
   g_clear_pointer(&inventory_snapshot, g_ptr_array_unref);
   g_clear_pointer(&inventory_profiles, g_ptr_array_unref);
   inventory_busy = FALSE;
   inventory_refresh_pending = FALSE;
}
static int backend_index(const char *name) {
   if (!name) {
      return -1;
   }
   for (unsigned i = 0; i < RR_AUDIO_MAX_BACKENDS; i++) {
      if (backends[i] && !strcmp(backends[i]->name, name)) {
         return (int)i;
      }
   }
   return -1;
}
bool rr_audio_host_register(const rr_audio_host_backend_t *backend) {
   if (!backend || !backend->name || !*backend->name || !backend->enumerate || !backend->open ||
       !backend->transfer || !backend->close) {
      Log(LOG_WARN, "audio.host", "Audio backend registration refused: missing required provider fields");
      return false;
   }
   if (backend->abi_version != RR_AUDIO_HOST_ABI) {
      Log(LOG_WARN, "audio.host", "Audio backend %s ABI mismatch: module=%u host=%u; reinstall matching librustyaxe1 and audio backend packages",
          backend->name, backend->abi_version, RR_AUDIO_HOST_ABI);
      return false;
   }
   bool ok = false;
   const char *reason = "backend table full";
   g_mutex_lock(&audio_host_lock);
   if (backend_index(backend->name) >= 0) {
      reason = "backend already registered";
   } else if (inventory_busy) {
      reason = "inventory scan in progress";
   } else {
      for (unsigned i = 0; i < RR_AUDIO_MAX_BACKENDS; i++) {
         if (!backends[i]) {
            backends[i] = backend;
            live_streams[i] = live_virtuals[i] = live_endpoints[i] = 0;
            ok = true;
            break;
         }
      }
   }
   g_mutex_unlock(&audio_host_lock);
   if (!ok)
      Log(LOG_WARN, "audio.host", "Audio backend %s registration refused: %s", backend->name, reason);
   return ok;
}
void rr_audio_host_unregister(const rr_audio_host_backend_t *backend) {
   g_mutex_lock(&audio_host_lock);
   for (unsigned i = 0; i < RR_AUDIO_MAX_BACKENDS; i++) {
      if (backends[i] == backend && !live_streams[i] && !live_virtuals[i] && !live_endpoints[i] && !inventory_busy) {
         backends[i] = NULL;
         g_clear_pointer(&inventory_snapshot, g_ptr_array_unref);
         g_clear_pointer(&inventory_profiles, g_ptr_array_unref);
      }
   }
   g_mutex_unlock(&audio_host_lock);
}
bool rr_audio_host_available(const char *name) {
   g_mutex_lock(&audio_host_lock);
   bool found = backend_index(name) >= 0;
   g_mutex_unlock(&audio_host_lock);
   return found;
}
bool rr_audio_host_can_unload(const char *name) {
   g_mutex_lock(&audio_host_lock);
   int i = backend_index(name);
   bool safe = i < 0 || (!live_streams[i] && !live_virtuals[i] && !live_endpoints[i] && !inventory_busy);
   g_mutex_unlock(&audio_host_lock);
   return safe;
}
/* Internal lifetime pin used by audio.endpoint.c. Retains the module while
 * the worker sleeps between reconnection attempts. */
bool rr_audio_host_endpoint_hold(const char *name) {
   g_mutex_lock(&audio_host_lock);
   int i = backend_index(name);
   if (i >= 0) {
      live_endpoints[i]++;
   }
   g_mutex_unlock(&audio_host_lock);
   return i >= 0;
}
void rr_audio_host_endpoint_release(const char *name) {
   g_mutex_lock(&audio_host_lock);
   int i = backend_index(name);
   if (i >= 0 && live_endpoints[i]) {
      live_endpoints[i]--;
   }
   g_mutex_unlock(&audio_host_lock);
}
void rr_audio_host_enumerate(rr_audio_host_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   for (unsigned i = 0; i < RR_AUDIO_MAX_BACKENDS; i++) {
      if (backends[i]) {
         backends[i]->enumerate(visit, user);
      }
   }
}
void rr_audio_host_profiles(const char *name, const char *card, rr_audio_host_profile_visit_fn visit, void *user) {
   int i = backend_index(name);
   if (i >= 0 && backends[i]->profiles && visit) {
      backends[i]->profiles(card, visit, user);
   }
}
bool rr_audio_host_set_profile(const char *name, const char *card, const char *profile) {
   int i = backend_index(name);
   return i >= 0 && card && *card && profile && *profile && backends[i]->set_profile && backends[i]->set_profile(card, profile);
}
rr_audio_host_stream_t *rr_audio_host_open(const char *name, const char *device, rr_audio_host_direction_t direction,
                                           const rr_audio_host_pcm_format_t *format) {
   if (!format || !format->sample_rate || !format->channels || format->channels > 8 ||
       (direction != RR_AUDIO_HOST_CAPTURE && direction != RR_AUDIO_HOST_PLAYBACK)) {
      return NULL;
   }
   g_mutex_lock(&audio_host_lock);
   int i = backend_index(name);
   const rr_audio_host_backend_t *backend = i >= 0 ? backends[i] : NULL;
   if (i >= 0) {
      live_streams[i]++; /* Pin before the blocking backend open. */
   }
   g_mutex_unlock(&audio_host_lock);
   if (!backend) {
      return NULL;
   }
   void *driver = backend->open(device, direction, format);
   if (!driver) {
      g_mutex_lock(&audio_host_lock);
      if (i >= 0 && live_streams[i]) {
         live_streams[i]--;
      }
      g_mutex_unlock(&audio_host_lock);
      return NULL;
   }
   rr_audio_host_stream_t *s = calloc(1, sizeof(*s));
   if (!s) {
      backend->close(driver);
      g_mutex_lock(&audio_host_lock);
      if (i >= 0 && live_streams[i]) {
         live_streams[i]--;
      }
      g_mutex_unlock(&audio_host_lock);
      return NULL;
   }
   s->driver_stream = driver;
   s->backend = backend;
   s->capture = direction == RR_AUDIO_HOST_CAPTURE;
   return s;
}

long rr_audio_host_transfer(rr_audio_host_stream_t *s, void *pcm, size_t frames) {
   if (!s || !pcm || !frames) {
      return -1;
   }
   return s->backend->transfer(s->driver_stream, pcm, frames, s->capture);
}
void rr_audio_host_interrupt(rr_audio_host_stream_t *s) {
   if (s && s->backend->interrupt) {
      s->backend->interrupt(s->driver_stream);
   }
}
void rr_audio_host_close(rr_audio_host_stream_t *s) {
   if (!s) {
      return;
   }
   s->backend->close(s->driver_stream);
   g_mutex_lock(&audio_host_lock);
   int i = backend_index(s->backend->name);
   if (i >= 0 && live_streams[i]) {
      live_streams[i]--;
   }
   g_mutex_unlock(&audio_host_lock);
   free(s);
}

bool rr_audio_host_load_virtual(const char *name, const char *module, const char *arguments, uint32_t *index) {
   int i = backend_index(name);
   if (index) {
      *index = UINT32_MAX;
   }
   if (i < 0 || !module || !*module || !index || !backends[i]->load_virtual) {
      return false;
   }
   if (!backends[i]->load_virtual(module, arguments ? arguments : "", index)) {
      return false;
   }
   if (*index == UINT32_MAX) {
      return false;
   }
   live_virtuals[i]++;
   return true;
}
bool rr_audio_host_unload_virtual(const char *name, uint32_t index) {
   int i = backend_index(name);
   if (i < 0 || index == UINT32_MAX || !backends[i]->unload_virtual || !live_virtuals[i]) {
      return false;
   }
   if (!backends[i]->unload_virtual(index)) {
      return false;
   }
   live_virtuals[i]--;
   return true;
}
