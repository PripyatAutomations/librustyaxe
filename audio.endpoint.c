// SPDX-License-Identifier: MIT
/* Native, bounded PCM device boundary. No GStreamer or application routing
 * dependencies; the owning application drains capture on its core context. */
#include <librustyaxe/audio.host.h>
#include <librustyaxe/logger.h>
#include <glib.h>
#include <string.h>

extern bool rr_audio_host_endpoint_hold(const char *name);
extern void rr_audio_host_endpoint_release(const char *name);
#define RR_ENDPOINT_QUEUE_LIMIT 6
#define RR_ENDPOINT_MAX_CHANNELS 8
typedef struct {
   size_t frames;
   int16_t pcm[];
} rr_endpoint_packet_t;
struct rr_audio_host_endpoint {
   char backend[24], device[256], client_name[80];
   rr_audio_host_direction_t direction;
   rr_audio_host_pcm_format_t format;
   GAsyncQueue *queue;
   GThread *thread;
   /* Protect active stream publication against concurrent close(). */
   GMutex stream_lock;
   rr_audio_host_stream_t *active_stream;
   volatile gint stopping, ready, failed;
   unsigned open_failures;
   volatile gint received_blocks, drained_blocks, dropped_blocks, received_since_open;
};
static void endpoint_clear_queue(rr_audio_host_endpoint_t *ep) {
   gpointer packet;
   while ((packet = g_async_queue_try_pop(ep->queue))) {
      g_free(packet);
   }
}
static void endpoint_enqueue(rr_audio_host_endpoint_t *ep, rr_endpoint_packet_t *packet) {
   /* Bound latency and memory. Prefer the most recent audio to stale audio
    * after a device stalls or the core temporarily falls behind. */
   while (g_async_queue_length(ep->queue) >= RR_ENDPOINT_QUEUE_LIMIT) {
      gpointer old = g_async_queue_try_pop(ep->queue);
      if (!old) {
         break;
      }
      g_free(old);
      if (ep->direction == RR_AUDIO_HOST_CAPTURE) {
         g_atomic_int_inc(&ep->dropped_blocks);
      }
   }
   g_async_queue_push(ep->queue, packet);
}
static gpointer endpoint_worker(gpointer userdata) {
   rr_audio_host_endpoint_t *ep = userdata;
   /* Only client-managed mic blocks have an explicit graph Enable
    * recovery command. Server capture retains its configured policy. */
   const bool capture_one_shot =
      ep->direction == RR_AUDIO_HOST_CAPTURE &&
      g_str_has_prefix(ep->client_name, "rrclient-");
   unsigned frames = ep->format.sample_rate / 50u;
   if (!frames) {
      frames = 1;
   }
   const size_t samples = (size_t)frames * ep->format.channels;
   int16_t *silence = g_new0(int16_t, samples);
   rr_audio_host_stream_client_name_set(ep->client_name);
   while (!g_atomic_int_get(&ep->stopping)) {
      rr_audio_host_stream_t *stream = rr_audio_host_open(ep->backend, ep->device, ep->direction, &ep->format);
      if (stream) {
         Log(LOG_INFO, "audio.device", "Native %s %s device '%s' opened at %u Hz / %u channels (client=%s, previous failures=%u)",
             ep->backend, ep->direction == RR_AUDIO_HOST_CAPTURE ? "capture" : "playback",
             *ep->device ? ep->device : "default", ep->format.sample_rate, ep->format.channels,
             *ep->client_name ? ep->client_name : "unspecified", ep->open_failures);
         ep->open_failures = 0;
         g_atomic_int_set(&ep->failed, 0);
         g_mutex_lock(&ep->stream_lock);
         ep->active_stream = stream;
         if (g_atomic_int_get(&ep->stopping)) {
            rr_audio_host_interrupt(stream);
         }
         g_mutex_unlock(&ep->stream_lock);
         g_atomic_int_set(&ep->received_since_open, 0);
         g_mutex_lock(&ep->stream_lock);
         endpoint_clear_queue(ep);
         g_atomic_int_set(&ep->ready, 1);
         g_mutex_unlock(&ep->stream_lock);
         while (!g_atomic_int_get(&ep->stopping)) {
            if (ep->direction == RR_AUDIO_HOST_CAPTURE) {
               rr_endpoint_packet_t *packet = g_malloc(sizeof(*packet) + samples * sizeof(int16_t));
               long n = rr_audio_host_transfer(stream, packet->pcm, frames);
               if (n < 0) {
                  /* Closing an active capture intentionally interrupts the
                   * blocking transfer. It is not a recoverable device loss. */
                  if (!g_atomic_int_get(&ep->stopping)) {
                     g_atomic_int_set(&ep->failed, 1);
                     Log(LOG_WARN, "audio.device", "Native %s capture '%s' transfer failed; disabled until explicitly enabled",
                         ep->backend, *ep->device ? ep->device : "default");
                  }
                  g_free(packet);
                  break;
               }
               if (!n) {
                  g_free(packet);
                  g_usleep(2000);
                  continue;
               }
               if ((size_t)n > frames) {
                  g_free(packet);
                  g_atomic_int_set(&ep->failed, 1);
                  Log(LOG_WARN, "audio.device", "Native capture '%s' returned invalid frame count; %s",
                       ep->device,
                       capture_one_shot ? "disabled until explicitly enabled" : "reopening");
                  break;
               }
               packet->frames = (size_t)n;
               g_atomic_int_inc(&ep->received_blocks);
               g_atomic_int_set(&ep->received_since_open, 1);
               endpoint_enqueue(ep, packet);
            } else {
               rr_endpoint_packet_t *packet = g_async_queue_timeout_pop(ep->queue, 20000);
               const int16_t *pcm = packet ? packet->pcm : silence;
               const size_t count = packet ? packet->frames : frames;
               size_t written = 0;
               bool failed = false;
               while (written < count && !g_atomic_int_get(&ep->stopping)) {
                  long n = rr_audio_host_transfer(stream, (void *)(pcm + written * ep->format.channels), count - written);
                  if (n < 0) {
                     failed = true;
                     break;
                  }
                  if (!n) {
                     g_usleep(2000);
                     continue;
                  }
                  written += (size_t)n;
               }
               g_free(packet);
               if (failed) {
                  if (!g_atomic_int_get(&ep->stopping)) {
                     g_atomic_int_set(&ep->failed, 1);
                     Log(LOG_WARN, "audio.device", "Native %s playback '%s' transfer failed; reopening",
                         ep->backend, *ep->device ? ep->device : "default");
                  }
                  break;
               }
            }
         }
         /* Serialize disconnect and queue retirement with playback submit. */
         g_mutex_lock(&ep->stream_lock);
         g_atomic_int_set(&ep->ready, 0);
         endpoint_clear_queue(ep);
         ep->active_stream = NULL;
         g_mutex_unlock(&ep->stream_lock);
         rr_audio_host_close(stream);
         if (!g_atomic_int_get(&ep->stopping)) {
            g_atomic_int_set(&ep->failed, 1);
            Log(LOG_WARN, "audio.device",
                "Native %s %s device '%s' disconnected; %s",
                ep->backend,
                ep->direction == RR_AUDIO_HOST_CAPTURE ? "capture" : "playback",
                *ep->device ? ep->device : "default",
                capture_one_shot ?
                   "disabled until explicitly enabled" : "reconnect queued");
         }
      } else if (!g_atomic_int_get(&ep->stopping)) {
         /* Retry at 2s intervals: first failure, then about once/minute. */
         ep->open_failures++;
         g_atomic_int_set(&ep->failed, 1);
         if (ep->open_failures == 1 || ep->open_failures % 30 == 0)
            Log(LOG_WARN, "audio.device", "Native %s %s device '%s' open failed (attempt %u, %u Hz / %u channels, client=%s); %s",
                ep->backend, ep->direction == RR_AUDIO_HOST_CAPTURE ? "capture" : "playback",
                *ep->device ? ep->device : "default", ep->open_failures, ep->format.sample_rate,
                ep->format.channels, *ep->client_name ? ep->client_name : "unspecified",
                capture_one_shot ?
                   "disabled until explicitly enabled" : "retrying");
      }
      endpoint_clear_queue(ep);
      /* Client capture opens once. Its graph Enable action recreates the
       * endpoint; server capture and playback retain their own retry policy. */
      if (capture_one_shot && !g_atomic_int_get(&ep->stopping)) {
         g_atomic_int_set(&ep->failed, 1);
         break;
      }
      /* A missing/unplugged device must not destroy patchbay connections.
       * Retry without blocking the owning core or busy-spinning the worker. */
      for (unsigned i = 0; i < 100 && !g_atomic_int_get(&ep->stopping); i++) {
         g_usleep(20000);
      }
   }
   rr_audio_host_stream_client_name_set(NULL);
   g_free(silence);
   return NULL;
}
rr_audio_host_endpoint_t *rr_audio_host_endpoint_new_named(const char *backend, const char *device, rr_audio_host_direction_t direction,
                                                           const rr_audio_host_pcm_format_t *format, const char *client_name) {
   if (!backend || !*backend || !format || !format->sample_rate || format->sample_rate > 192000 || !format->channels ||
       format->channels > RR_ENDPOINT_MAX_CHANNELS || (direction != RR_AUDIO_HOST_CAPTURE && direction != RR_AUDIO_HOST_PLAYBACK) || strlen(backend) >= 24 ||
       (device && strlen(device) >= 256) || (client_name && strlen(client_name) >= 80)) {
      return NULL;
   }
   if (!rr_audio_host_endpoint_hold(backend)) {
      return NULL;
   }
   rr_audio_host_endpoint_t *ep = g_new0(rr_audio_host_endpoint_t, 1);
   g_strlcpy(ep->backend, backend, sizeof(ep->backend));
   if (device) {
      g_strlcpy(ep->device, device, sizeof(ep->device));
   }
   if (client_name) {
      g_strlcpy(ep->client_name, client_name, sizeof(ep->client_name));
   }
   ep->direction = direction;
   ep->format = *format;
   ep->queue = g_async_queue_new();
   g_mutex_init(&ep->stream_lock);
   ep->thread = g_thread_new("rr-host-pcm", endpoint_worker, ep);
   return ep;
}
rr_audio_host_endpoint_t *rr_audio_host_endpoint_new(const char *backend, const char *device, rr_audio_host_direction_t direction,
                                                     const rr_audio_host_pcm_format_t *format) {
   return rr_audio_host_endpoint_new_named(backend, device, direction, format, NULL);
}
bool rr_audio_host_endpoint_ready(const rr_audio_host_endpoint_t *endpoint) {
   return endpoint && g_atomic_int_get(&endpoint->ready) != 0;
}
bool rr_audio_host_endpoint_failed(const rr_audio_host_endpoint_t *endpoint) {
   return endpoint && g_atomic_int_get(&endpoint->failed) != 0;
}
bool rr_audio_host_endpoint_capture_stats(rr_audio_host_endpoint_t *ep, rr_audio_host_capture_stats_t *out) {
   if (!ep || !out || ep->direction != RR_AUDIO_HOST_CAPTURE) {
      return false;
   }
   *out = (rr_audio_host_capture_stats_t){
      .received_blocks = (unsigned)g_atomic_int_get(&ep->received_blocks),
      .drained_blocks = (unsigned)g_atomic_int_get(&ep->drained_blocks),
      .dropped_blocks = (unsigned)g_atomic_int_get(&ep->dropped_blocks),
      .queued_blocks = (unsigned)MAX(0, g_async_queue_length(ep->queue)),
      .received_since_open = g_atomic_int_get(&ep->received_since_open) != 0
   };
   return true;
}
bool rr_audio_host_endpoint_submit(rr_audio_host_endpoint_t *ep, const int16_t *pcm, size_t frames) {
   if (!ep || ep->direction != RR_AUDIO_HOST_PLAYBACK || !pcm || !frames || frames > 4096 || g_atomic_int_get(&ep->stopping)) {
      return false;
   }
   const size_t bytes = frames * ep->format.channels * sizeof(*pcm);
   rr_endpoint_packet_t *packet = g_malloc(sizeof(*packet) + bytes);
   packet->frames = frames;
   memcpy(packet->pcm, pcm, bytes);
   g_mutex_lock(&ep->stream_lock);
   bool ready = g_atomic_int_get(&ep->ready) && !g_atomic_int_get(&ep->failed) &&
                !g_atomic_int_get(&ep->stopping);
   if (ready) endpoint_enqueue(ep, packet);
   else g_free(packet);
   g_mutex_unlock(&ep->stream_lock);
   return ready;
}
size_t rr_audio_host_endpoint_drain(rr_audio_host_endpoint_t *ep, rr_audio_host_pcm_visit_fn callback, void *user, size_t max_blocks) {
   if (!ep || ep->direction != RR_AUDIO_HOST_CAPTURE || !callback || !g_atomic_int_get(&ep->ready) || g_atomic_int_get(&ep->failed)) {
      return 0;
   }
   size_t done = 0;
   for (; done < max_blocks; done++) {
      rr_endpoint_packet_t *packet = g_async_queue_try_pop(ep->queue);
      if (!packet) {
         break;
      }
      g_atomic_int_inc(&ep->drained_blocks);
      callback(packet->pcm, packet->frames, user);
      g_free(packet);
   }
   return done;
}
void rr_audio_host_endpoint_close(rr_audio_host_endpoint_t *ep) {
   if (!ep) {
      return;
   }
   g_atomic_int_set(&ep->stopping, 1);
   g_mutex_lock(&ep->stream_lock);
   if (ep->active_stream) {
      rr_audio_host_interrupt(ep->active_stream);
   }
   g_mutex_unlock(&ep->stream_lock);
   if (ep->thread) {
      g_thread_join(ep->thread);
   }
   g_mutex_clear(&ep->stream_lock);
   endpoint_clear_queue(ep);
   g_async_queue_unref(ep->queue);
   rr_audio_host_endpoint_release(ep->backend);
   g_free(ep);
}
