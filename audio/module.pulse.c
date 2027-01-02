// SPDX-License-Identifier: MIT
/* Optional PulseAudio/PipeWire-Pulse backend: bounded read-only inventory.
 * A system/service account must never autospawn a private audio daemon. */
#include <librustyaxe/audio.host.h>
#include <pulse/pulseaudio.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fnmatch.h>
#include <ctype.h>
#include <time.h>
#include <unistd.h>
typedef struct {
   rr_audio_host_visit_fn visit;
   void *user;
   unsigned pending, emitted, card_count;
   struct {
      uint32_t index;
      char name[256];
   } cards[128];
} scan_t;
static void emit_device(scan_t *scan, const char *direction, const char *name, const char *description, const char *state, uint32_t card_index) {
   if (!scan->visit || !name || !*name || scan->emitted >= 512) {
      return;
   }
   rr_audio_host_device_t device = {0};
   snprintf(device.backend, sizeof(device.backend), "pulse");
   snprintf(device.direction, sizeof(device.direction), "%s", direction);
   snprintf(device.name, sizeof(device.name), "%s", name);
   snprintf(device.description, sizeof(device.description), "%s", description ? description : name);
   snprintf(device.state, sizeof(device.state), "%s", state);
   for (unsigned i = 0; i < scan->card_count; i++) {
      if (scan->cards[i].index == card_index) {
         snprintf(device.card, sizeof(device.card), "%s", scan->cards[i].name);
      }
   }
   scan->visit(&device, scan->user);
   scan->emitted++;
}
static void on_source(pa_context *ctx, const pa_source_info *info, int eol, void *user) {
   (void)ctx;
   scan_t *scan = user;
   if (eol) {
      if (scan->pending) {
         scan->pending--;
      }
      return;
   }
   if (!info || info->monitor_of_sink != PA_INVALID_INDEX) {
      return;
   }
   emit_device(scan, "capture", info->name, info->description,
               info->state == PA_SOURCE_RUNNING     ? "running"
               : info->state == PA_SOURCE_SUSPENDED ? "suspended"
                                                    : "idle",
               info->card);
}
static void on_sink(pa_context *ctx, const pa_sink_info *info, int eol, void *user) {
   (void)ctx;
   scan_t *scan = user;
   if (eol) {
      if (scan->pending) {
         scan->pending--;
      }
      return;
   }
   if (!info) {
      return;
   }
   emit_device(scan, "playback", info->name, info->description,
               info->state == PA_SINK_RUNNING     ? "running"
               : info->state == PA_SINK_SUSPENDED ? "suspended"
                                                  : "idle",
               info->card);
}
static void on_card(pa_context *ctx, const pa_card_info *info, int eol, void *user) {
   (void)ctx;
   scan_t *scan = user;
   if (eol) {
      if (scan->pending) {
         scan->pending--;
      }
      return;
   }
   if (!info) {
      return;
   }
   const char *description = info->proplist ? pa_proplist_gets(info->proplist, PA_PROP_DEVICE_DESCRIPTION) : NULL;
   if (scan->card_count < 128 && info->name) {
      unsigned index = scan->card_count++;
      scan->cards[index].index = info->index;
      snprintf(scan->cards[index].name, sizeof(scan->cards[index].name), "%s", info->name);
   }
   emit_device(scan, "card", info->name, description, info->active_profile ? info->active_profile->name : "available", info->index);
}
static long long milliseconds(void) {
   struct timespec t = {0};
   clock_gettime(CLOCK_MONOTONIC, &t);
   return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void enumerate_pulse(rr_audio_host_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyAxe audio device discovery");
   if (!ctx) {
      pa_mainloop_free(loop);
      return;
   }
   if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0) {
      long long deadline = milliseconds() + 800;
      while (milliseconds() < deadline) {
         if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
            break;
         }
         pa_context_state_t s = pa_context_get_state(ctx);
         if (s == PA_CONTEXT_READY) {
            scan_t scan = {.visit = visit, .user = user};
            /* Fetch cards first so source/sink rows have stable names,
             * rather than transient Pulse card indexes. */
            pa_operation *op = pa_context_get_card_info_list(ctx, on_card, &scan);
            if (op) {
               scan.pending++;
               pa_operation_unref(op);
            }
            deadline = milliseconds() + 1200;
            while (scan.pending && milliseconds() < deadline) {
               if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
                  break;
               }
               if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
                  break;
               }
               usleep(10000);
            }
            /* Card discovery is enrichment, not a prerequisite for PCM
             * source/sink discovery. PipeWire-Pulse may leave the card
             * operation pending (or reject it) while sources are ready.
             * Still request both endpoint lists and keep all callbacks
             * confined to this scan's lifetime. */
            pa_operation *ops[2] = {pa_context_get_source_info_list(ctx, on_source, &scan), pa_context_get_sink_info_list(ctx, on_sink, &scan)};
            for (unsigned i = 0; i < 2; i++) {
               if (ops[i]) {
                  scan.pending++;
                  pa_operation_unref(ops[i]);
               }
            }
            deadline = milliseconds() + 1200;
            while (scan.pending && milliseconds() < deadline) {
               if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
                  break;
               }
               if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
                  break;
               }
               usleep(10000);
            }
            /* Disconnect before scan's stack storage is released. */
            break;
         }
         if (s == PA_CONTEXT_FAILED || s == PA_CONTEXT_TERMINATED) {
            break;
         }
         usleep(10000);
      }
   }
   pa_context_disconnect(ctx);
   pa_context_unref(ctx);
   pa_mainloop_free(loop);
}
/* Card profile requests are performed on the same bounded, no-autospawn
 * protocol connection as inventory. No Pulse SDK is linked into RustyAxe. */
typedef struct {
   rr_audio_host_profile_visit_fn visit;
   void *user;
   unsigned pending;
   bool result;
} profile_scan_t;
static void profile_card(pa_context *ctx, const pa_card_info *info, int eol, void *user) {
   (void)ctx;
   profile_scan_t *s = user;
   if (eol) {
      if (s->pending) {
         s->pending--;
      }
      return;
   }
   if (!info) {
      return;
   }
   for (uint32_t i = 0; i < info->n_profiles; i++) {
      rr_audio_host_profile_t profile = {0};
      snprintf(profile.card, sizeof(profile.card), "%s", info->name);
      snprintf(profile.name, sizeof(profile.name), "%s", info->profiles[i].name);
      snprintf(profile.description, sizeof(profile.description), "%s", info->profiles[i].description ? info->profiles[i].description : "");
      profile.active = info->active_profile && !strcmp(info->profiles[i].name, info->active_profile->name);
      s->visit(&profile, s->user);
   }
}
static void set_profile_done(pa_context *ctx, int success, void *user) {
   (void)ctx;
   profile_scan_t *s = user;
   s->result = success != 0;
   if (s->pending) {
      s->pending--;
   }
}
static bool pulse_connected(pa_mainloop *loop, pa_context *ctx) {
   if (pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0) {
      return false;
   }
   long long until = milliseconds() + 800;
   while (milliseconds() < until) {
      if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
         break;
      }
      pa_context_state_t state = pa_context_get_state(ctx);
      if (state == PA_CONTEXT_READY) {
         return true;
      }
      if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
         break;
      }
      usleep(10000);
   }
   return false;
}
static void pulse_profiles(const char *card, rr_audio_host_profile_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyAxe card profiles");
   if (ctx && pulse_connected(loop, ctx)) {
      profile_scan_t scan = {.visit = visit, .user = user, .pending = 1};
      pa_operation *op =
         card && *card ? pa_context_get_card_info_by_name(ctx, card, profile_card, &scan) : pa_context_get_card_info_list(ctx, profile_card, &scan);
      if (op) {
         pa_operation_unref(op);
         long long until = milliseconds() + 1200;
         while (scan.pending && milliseconds() < until) {
            if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
               break;
            }
            if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
               break;
            }
            usleep(10000);
         }
      }
   }
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
}
static bool pulse_set_profile(const char *card, const char *profile) {
   if (!card || !*card || !profile || !*profile) {
      return false;
   }
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return false;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyAxe card profile selection");
   bool success = false;
   if (ctx && pulse_connected(loop, ctx)) {
      profile_scan_t scan = {.pending = 1};
      pa_operation *op = pa_context_set_card_profile_by_name(ctx, card, profile, set_profile_done, &scan);
      if (op) {
         pa_operation_unref(op);
         long long until = milliseconds() + 1500;
         while (scan.pending && milliseconds() < until) {
            if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
               break;
            }
            if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
               break;
            }
            usleep(10000);
         }
         success = !scan.pending && scan.result;
      }
   }
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
   return success;
}
/* Numeric Pulse selectors refer to sink/source indexes, not ALSA card
 * indexes. Resolve them to stable names immediately before stream creation.
 * A missing index is an error: never silently fall back to the default. */
typedef struct {
   char name[256];
   unsigned pending;
} pulse_index_result_t;
static void pulse_index_sink(pa_context *ctx, const pa_sink_info *info, int eol, void *user) {
   (void)ctx;
   pulse_index_result_t *r = user;
   if (eol) {
      r->pending = 0;
      return;
   }
   if (info && info->name) {
      snprintf(r->name, sizeof(r->name), "%s", info->name);
   }
}
static void pulse_index_source(pa_context *ctx, const pa_source_info *info, int eol, void *user) {
   (void)ctx;
   pulse_index_result_t *r = user;
   if (eol) {
      r->pending = 0;
      return;
   }
   if (info && info->name) {
      snprintf(r->name, sizeof(r->name), "%s", info->name);
   }
}
static bool pulse_parse_index(const char *device, uint32_t *index) {
   if (!device || !*device || !index) {
      return false;
   }
   uint32_t n = 0;
   for (const unsigned char *p = (const unsigned char *)device; *p; p++) {
      if (*p < '0' || *p > '9') {
         return false;
      }
      unsigned digit = *p - '0';
      if (n > (UINT32_MAX - digit) / 10) {
         return false;
      }
      n = n * 10 + digit;
   }
   *index = n;
   return true;
}
static bool pulse_resolve_index(uint32_t index, rr_audio_host_direction_t direction, char *name, size_t size) {
   if (!name || !size) {
      return false;
   }
   name[0] = 0;
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return false;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyAxe Pulse endpoint lookup");
   bool found = false;
   if (ctx && pa_context_connect(ctx, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0) {
      long long deadline = milliseconds() + 800;
      while (milliseconds() < deadline) {
         if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
            break;
         }
         pa_context_state_t state = pa_context_get_state(ctx);
         if (state == PA_CONTEXT_READY) {
            pulse_index_result_t result = {.pending = 1};
            pa_operation *op = direction == RR_AUDIO_HOST_CAPTURE ? pa_context_get_source_info_by_index(ctx, index, pulse_index_source, &result)
                                                                  : pa_context_get_sink_info_by_index(ctx, index, pulse_index_sink, &result);
            if (op) {
               pa_operation_unref(op);
               deadline = milliseconds() + 1200;
               while (result.pending && milliseconds() < deadline) {
                  if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
                     break;
                  }
                  if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
                     break;
                  }
                  usleep(10000);
               }
               if (!result.pending && result.name[0] && strlen(result.name) < size) {
                  strcpy(name, result.name);
                  found = true;
               }
            }
            break;
         }
         if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
            break;
         }
         usleep(10000);
      }
   }
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
   return found;
}
/* dev=<glob> searches endpoint names AND descriptions. Unlike a numeric
 * selector, glob lookup must see the complete source/sink list so that an
 * ambiguous match cannot silently connect to an arbitrary device. */
typedef struct {
   const char *pattern;
   unsigned matches;
   bool done;
   char name[256];
} pulse_glob_result_t;
static void pulse_glob_consider(pulse_glob_result_t *r, const char *name, const char *description) {
   if (!name || !*name) {
      return;
   }
   /* Pulse descriptions are human-facing labels: match them without
    * requiring users to know the device manufacturer's capitalization. */
   char *pattern = strdup(r->pattern);
   char *lower_name = strdup(name);
   char *lower_desc = description ? strdup(description) : NULL;
   if (!pattern || !lower_name || (description && !lower_desc)) {
      free(pattern);
      free(lower_name);
      free(lower_desc);
      return;
   }
   for (char *p = pattern; *p; p++) {
      *p = (char)tolower((unsigned char)*p);
   }
   for (char *p = lower_name; *p; p++) {
      *p = (char)tolower((unsigned char)*p);
   }
   for (char *p = lower_desc; p && *p; p++) {
      *p = (char)tolower((unsigned char)*p);
   }
   bool matched = !fnmatch(pattern, lower_name, 0) || (lower_desc && !fnmatch(pattern, lower_desc, 0));
   free(pattern);
   free(lower_name);
   free(lower_desc);
   if (!matched) {
      return;
   }
   r->matches++;
   if (r->matches == 1) {
      snprintf(r->name, sizeof(r->name), "%s", name);
   }
}
static void pulse_glob_sink(pa_context *ctx, const pa_sink_info *info, int eol, void *user) {
   (void)ctx;
   pulse_glob_result_t *r = user;
   if (eol) {
      r->done = eol > 0;
      return;
   }
   if (info) {
      pulse_glob_consider(r, info->name, info->description);
   }
}
static void pulse_glob_source(pa_context *ctx, const pa_source_info *info, int eol, void *user) {
   (void)ctx;
   pulse_glob_result_t *r = user;
   if (eol) {
      r->done = eol > 0;
      return;
   }
   if (info && info->monitor_of_sink == PA_INVALID_INDEX) {
      pulse_glob_consider(r, info->name, info->description);
   }
}
static bool pulse_resolve_glob(const char *pattern, rr_audio_host_direction_t direction, char *name, size_t size) {
   if (!pattern || !*pattern || !name || !size) {
      return false;
   }
   name[0] = 0;
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return false;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyAxe Pulse device wildcard lookup");
   bool found = false;
   if (ctx && pulse_connected(loop, ctx)) {
      pulse_glob_result_t result = {.pattern = pattern};
      pa_operation *op = direction == RR_AUDIO_HOST_CAPTURE ? pa_context_get_source_info_list(ctx, pulse_glob_source, &result)
                                                            : pa_context_get_sink_info_list(ctx, pulse_glob_sink, &result);
      if (op) {
         pa_operation_unref(op);
         long long deadline = milliseconds() + 1200;
         while (!result.done && milliseconds() < deadline) {
            if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
               break;
            }
            if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
               break;
            }
            usleep(10000);
         }
         if (result.done && result.matches == 1 && strlen(result.name) < size) {
            strcpy(name, result.name);
            found = true;
         }
         /* 0 matches, multiple matches, or incomplete enumeration all
          * fail instead of selecting Pulse's system default. */
      }
   }
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
   return found;
}
/* PCM uses Pulse's asynchronous stream with an explicitly wakeable wait.
 * pa_simple_read()/write() cannot be interrupted by our shutdown flag and
 * would deadlock g_thread_join() if the audio server stopped delivering data.
 * All PA object access is serialized under this stream's threaded mainloop. */
typedef struct {
   pa_threaded_mainloop *mainloop;
   pa_context *context;
   pa_stream *stream;
   unsigned channels;
   rr_audio_host_direction_t direction;
   bool stopping;
   char requested_device[256];
   const void *peek;
   size_t peek_size, peek_offset;
} pulse_pcm_t;
/* All calls run under the threaded mainloop lock. A named stream must
 * never accept samples from/to a different device. */
static bool pulse_pcm_device_matches(pulse_pcm_t *s) {
   if (!*s->requested_device) return true;
   const char *actual = pa_stream_get_device_name(s->stream);
   return actual && !strcmp(actual, s->requested_device);
}
static void pulse_pcm_moved(pa_stream *stream, void *opaque) {
   pulse_pcm_t *s = opaque;
   if (!s->stopping && pa_stream_get_state(stream) == PA_STREAM_READY &&
       !pulse_pcm_device_matches(s)) {
      fprintf(stderr, "Pulse audio endpoint moved: requested '%s', actual '%s'; disconnecting\n",
              s->requested_device, pa_stream_get_device_name(stream) ? pa_stream_get_device_name(stream) : "(unknown)");
      s->stopping = true;
      pa_stream_disconnect(stream);
   }
   pa_threaded_mainloop_signal(s->mainloop, 0);
}
static void pulse_pcm_signal_context(pa_context *ctx, void *opaque) {
   (void)ctx;
   pulse_pcm_t *s = opaque;
   pa_threaded_mainloop_signal(s->mainloop, 0);
}
static void pulse_pcm_signal_stream(pa_stream *stream, void *opaque) {
   (void)stream;
   pulse_pcm_t *s = opaque;
   pa_threaded_mainloop_signal(s->mainloop, 0);
}
static void pulse_pcm_signal_read(pa_stream *stream, size_t n, void *opaque) {
   (void)stream;
   (void)n;
   pulse_pcm_t *s = opaque;
   pa_threaded_mainloop_signal(s->mainloop, 0);
}
static void pulse_pcm_signal_write(pa_stream *stream, size_t n, void *opaque) {
   (void)stream;
   (void)n;
   pulse_pcm_t *s = opaque;
   pa_threaded_mainloop_signal(s->mainloop, 0);
}
static bool pulse_pcm_context_ready(pulse_pcm_t *s) {
   return !s->stopping && s->context && pa_context_get_state(s->context) == PA_CONTEXT_READY;
}
static void pulse_interrupt(void *opaque) {
   pulse_pcm_t *s = opaque;
   if (!s || !s->mainloop) {
      return;
   }
   pa_threaded_mainloop_lock(s->mainloop);
   s->stopping = true;
   pa_threaded_mainloop_signal(s->mainloop, 0);
   pa_threaded_mainloop_unlock(s->mainloop);
}
static void pulse_close(void *opaque) {
   pulse_pcm_t *s = opaque;
   if (!s) {
      return;
   }
   if (s->mainloop) {
      pa_threaded_mainloop_lock(s->mainloop);
      s->stopping = true;
      pa_threaded_mainloop_signal(s->mainloop, 0);
      if (s->stream) {
         pa_stream_disconnect(s->stream);
         pa_stream_unref(s->stream);
         s->stream = NULL;
      }
      if (s->context) {
         pa_context_disconnect(s->context);
         pa_context_unref(s->context);
         s->context = NULL;
      }
      pa_threaded_mainloop_unlock(s->mainloop);
      pa_threaded_mainloop_stop(s->mainloop);
      pa_threaded_mainloop_free(s->mainloop);
   }
   free(s);
}
static void *pulse_open(const char *device, rr_audio_host_direction_t direction, const rr_audio_host_pcm_format_t *fmt) {
   if (!fmt || !fmt->sample_rate || fmt->channels < 1 || fmt->channels > 8) {
      return NULL;
   }
   /* Never autospawn a private server from a service/session account. */
   const char *identity = rr_audio_host_stream_client_name_get();
   char fallback[32] = "rustyaxe-dsp0";
#ifdef __linux__
   if (!identity || !*identity) {
      char binary[256] = {0};
      ssize_t n = readlink("/proc/self/exe", binary, sizeof(binary) - 1);
      if (n > 0) {
         binary[n] = 0;
         const char *base = strrchr(binary, '/');
         base = base ? base + 1 : binary;
         if (!strcmp(base, "rrclient")) {
            strcpy(fallback, "rrclient-dsp0");
         } else if (!strcmp(base, "rrserver")) {
            strcpy(fallback, "rrserver-dsp0");
         }
      }
   }
#endif
   const char *client_name = identity && *identity ? identity : fallback;
   uint32_t index = 0;
   char resolved_name[256];
   if (device && !strncmp(device, "dev=", 4)) {
      if (!pulse_resolve_glob(device + 4, direction, resolved_name, sizeof(resolved_name))) {
         return NULL;
      }
      device = resolved_name;
   } else if (pulse_parse_index(device, &index)) {
      if (!pulse_resolve_index(index, direction, resolved_name, sizeof(resolved_name))) {
         return NULL;
      }
      device = resolved_name;
   }
   pulse_pcm_t *s = calloc(1, sizeof(*s));
   if (!s) {
      return NULL;
   }
   if (device && strlen(device) >= sizeof(s->requested_device)) {
      free(s);
      return NULL;
   }
   if (device) strcpy(s->requested_device, device);
   s->direction = direction;
   s->channels = fmt->channels;
   s->mainloop = pa_threaded_mainloop_new();
   if (!s->mainloop) {
      free(s);
      return NULL;
   }
   if (pa_threaded_mainloop_start(s->mainloop) < 0) {
      pa_threaded_mainloop_free(s->mainloop);
      free(s);
      return NULL;
   }
   pa_threaded_mainloop_lock(s->mainloop);
   s->context = pa_context_new(pa_threaded_mainloop_get_api(s->mainloop), client_name);
   bool ok = s->context != NULL;
   if (ok) {
      pa_context_set_state_callback(s->context, pulse_pcm_signal_context, s);
      ok = pa_context_connect(s->context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0;
   }
   /* Opening uses short bounded polls instead of an unbounded PA wait.
    * The worker is the only opener; main/UI threads never do this work. */
   long long deadline = milliseconds() + 2500;
   while (ok && pa_context_get_state(s->context) != PA_CONTEXT_READY && milliseconds() < deadline) {
      pa_context_state_t state = pa_context_get_state(s->context);
      if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
         ok = false;
         break;
      }
      pa_threaded_mainloop_unlock(s->mainloop);
      usleep(10000);
      pa_threaded_mainloop_lock(s->mainloop);
   }
   if (ok) {
      ok = pulse_pcm_context_ready(s);
   }
   pa_sample_spec spec = {.format = PA_SAMPLE_S16LE, .rate = fmt->sample_rate, .channels = fmt->channels};
   if (ok) {
      s->stream = pa_stream_new(s->context, direction == RR_AUDIO_HOST_CAPTURE ? "Capture" : "Playback", &spec, NULL);
      ok = s->stream != NULL;
   }
   if (ok) {
      pa_stream_set_state_callback(s->stream, pulse_pcm_signal_stream, s);
      pa_stream_set_moved_callback(s->stream, pulse_pcm_moved, s);
      if (direction == RR_AUDIO_HOST_CAPTURE) {
         pa_stream_set_read_callback(s->stream, pulse_pcm_signal_read, s);
      } else {
         pa_stream_set_write_callback(s->stream, pulse_pcm_signal_write, s);
      }
      /* Explicit low-latency record fragments; the server may negotiate
       * a larger size. Do not leave capture at its bulk-recording default. */
      const pa_buffer_attr record_attr = {
         .maxlength = (uint32_t)-1, .tlength = (uint32_t)-1,
         .prebuf = (uint32_t)-1, .minreq = (uint32_t)-1,
         .fragsize = (uint32_t)pa_usec_to_bytes(20000, &spec)
      };
      const pa_stream_flags_t pin = *s->requested_device ? PA_STREAM_DONT_MOVE : PA_STREAM_NOFLAGS;
      const int rc = direction == RR_AUDIO_HOST_CAPTURE
                        ? pa_stream_connect_record(s->stream, device && *device ? device : NULL, &record_attr, pin | PA_STREAM_ADJUST_LATENCY)
                        : pa_stream_connect_playback(s->stream, device && *device ? device : NULL, NULL, pin, NULL, NULL);
      ok = rc >= 0;
   }
   deadline = milliseconds() + 2500;
   while (ok && pa_stream_get_state(s->stream) != PA_STREAM_READY && milliseconds() < deadline) {
      pa_stream_state_t state = pa_stream_get_state(s->stream);
      if (state == PA_STREAM_FAILED || state == PA_STREAM_TERMINATED || !pulse_pcm_context_ready(s)) {
         ok = false;
         break;
      }
      pa_threaded_mainloop_unlock(s->mainloop);
      usleep(10000);
      pa_threaded_mainloop_lock(s->mainloop);
   }
   if (ok) {
      ok = !s->stopping && pa_stream_get_state(s->stream) == PA_STREAM_READY;
      if (ok && !pulse_pcm_device_matches(s)) {
         pulse_pcm_moved(s->stream, s);
         ok = false;
      }
   }
   pa_threaded_mainloop_unlock(s->mainloop);
   if (!ok) {
      pulse_close(s);
      return NULL;
   }
   return s;
}
static long pulse_transfer(void *opaque, void *samples, size_t frames, bool capture) {
   pulse_pcm_t *s = opaque;
   if (!s || !samples || !frames || (capture != (s->direction == RR_AUDIO_HOST_CAPTURE))) {
      return -1;
   }
   /* No blocking operation can outlive interrupt(): both directions wait
    * on a condition that pulse_interrupt() explicitly signals. */
   const size_t frame_bytes = s->channels * sizeof(int16_t);
   const size_t requested = MIN(frames, (size_t)2048) * frame_bytes;
   pa_threaded_mainloop_lock(s->mainloop);
   long result = -1;
   const long long capture_deadline = milliseconds() + 3000;
   while (!s->stopping && pulse_pcm_context_ready(s) && pa_stream_get_state(s->stream) == PA_STREAM_READY) {
      if (!pulse_pcm_device_matches(s)) {
         pulse_pcm_moved(s->stream, s);
         break;
      }
      if (capture) {
         if (s->peek_offset >= s->peek_size && s->peek_size) {
            if (pa_stream_drop(s->stream) < 0) {
               break;
            }
            s->peek = NULL;
            s->peek_size = s->peek_offset = 0;
         }
         if (!s->peek_size) {
            size_t available = pa_stream_readable_size(s->stream);
            if (available == (size_t)-1) {
               break;
            }
            if (available) {
               if (pa_stream_peek(s->stream, &s->peek, &s->peek_size) < 0) {
                  break;
               }
               s->peek_offset = 0;
            }
         }
         if (s->peek_size > s->peek_offset) {
            size_t bytes = MIN(requested, s->peek_size - s->peek_offset);
            bytes -= bytes % frame_bytes;
            if (bytes) {
               if (s->peek) {
                  memcpy(samples, (const char *)s->peek + s->peek_offset, bytes);
               } else {
                  memset(samples, 0, bytes); /* Pulse hole = silence. */
               }
               s->peek_offset += bytes;
               result = (long)(bytes / frame_bytes);
               break;
            }
            /* Malformed partial frame: reject instead of busy spinning. */
            break;
         }
      } else {
         size_t writable = pa_stream_writable_size(s->stream);
         if (writable == (size_t)-1) {
            break;
         }
         size_t bytes = MIN(requested, writable);
         bytes -= bytes % frame_bytes;
         if (bytes) {
            if (pa_stream_write(s->stream, samples, bytes, NULL, 0, PA_SEEK_RELATIVE) < 0) {
               break;
            }
            result = (long)(bytes / frame_bytes);
            break;
         }
      }
      if (capture) {
         /* READY can persist when the source supplies no fragments.
          * Bound the wait so the endpoint can report failure and reopen.
          * Release the PA lock while sleeping to permit read callbacks and
          * interruption; never block the application's core thread. */
         if (milliseconds() >= capture_deadline) {
            break;
         }
         pa_threaded_mainloop_unlock(s->mainloop);
         usleep(5000);
         pa_threaded_mainloop_lock(s->mainloop);
      } else {
         pa_threaded_mainloop_wait(s->mainloop);
      }
   }
   pa_threaded_mainloop_unlock(s->mainloop);
   return result;
}
typedef struct {
   unsigned pending;
   uint32_t index;
   bool success;
} virtual_result_t;
static void virtual_loaded(pa_context *ctx, uint32_t index, void *user) {
   (void)ctx;
   virtual_result_t *r = user;
   r->index = index;
   r->success = index != PA_INVALID_INDEX;
   r->pending = 0;
}
static void virtual_unloaded(pa_context *ctx, int success, void *user) {
   (void)ctx;
   virtual_result_t *r = user;
   r->success = success != 0;
   r->pending = 0;
}
static bool pulse_virtual_request(const char *module, const char *arguments, uint32_t *index, bool unload) {
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) {
      return false;
   }
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyRig virtual host audio");
   bool success = false;
   if (ctx && pulse_connected(loop, ctx)) {
      virtual_result_t result = {.pending = 1, .index = PA_INVALID_INDEX};
      pa_operation *op =
         unload ? pa_context_unload_module(ctx, *index, virtual_unloaded, &result) : pa_context_load_module(ctx, module, arguments, virtual_loaded, &result);
      if (op) {
         pa_operation_unref(op);
         long long until = milliseconds() + 2000;
         while (result.pending && milliseconds() < until) {
            if (pa_mainloop_iterate(loop, 0, NULL) < 0) {
               break;
            }
            if (pa_context_get_state(ctx) != PA_CONTEXT_READY) {
               break;
            }
            usleep(10000);
         }
         success = !result.pending && result.success;
         if (success && !unload) {
            *index = result.index;
         }
      }
   }
   /* Disconnect while callbacks still reference stack-owned result. */
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
   return success;
}
/* Reconcile named RustyRig endpoints left behind by a previous instance.
 * Pulse modules outlive their creating process, so an in-process module ID
 * cache alone cannot prevent repeated vrig/dsp exports after a crash.
 * Only consider exact RustyRig endpoint names, never unrelated modules. */
typedef struct {
   const char *module;
   const char *arguments;
   char endpoint[128];
   uint32_t ids[128];
   bool compatible[128];
   unsigned count;
   bool done;
   bool failed;
} virtual_scan_t;
static bool virtual_arg_value(const char *args, const char *key, char *out, size_t length) {
   size_t keylen = strlen(key);
   if (!args) return false;
   const char *p = args;
   while (*p) {
      while (*p == ' ' || *p == '\t') p++;
      if (!strncmp(p, key, keylen) && p[keylen] == '=') {
         p += keylen + 1;
         size_t n = strcspn(p, " \t");
         if (!n || n >= length) return false;
         memcpy(out, p, n);
         out[n] = 0;
         return true;
      }
      p += strcspn(p, " \t");
   }
   return false;
}
static void virtual_scan_cb(pa_context *ctx, const pa_module_info *info, int eol, void *user) {
   (void)ctx;
   virtual_scan_t *s = user;
   if (eol) {
      s->done = true;
      s->failed = eol < 0;
      return;
   }
   if (!info || !info->name || strcmp(info->name, s->module) || s->count == 128) return;
   char name[128];
   const char *key = !strcmp(s->module, "module-remap-source") ? "source_name" : "sink_name";
   if (!virtual_arg_value(info->argument, key, name, sizeof(name)) || strcmp(name, s->endpoint)) return;
   s->ids[s->count] = info->index;
   s->compatible[s->count] = info->argument && !strcmp(info->argument, s->arguments);
   s->count++;
}
static bool pulse_reconcile_virtual(const char *module, const char *args, uint32_t *index, bool *found) {
   const char *key = !strcmp(module, "module-remap-source") ? "source_name" : "sink_name";
   virtual_scan_t scan = {.module = module, .arguments = args};
   *found = false;
   if (!virtual_arg_value(args, key, scan.endpoint, sizeof(scan.endpoint))) return false;
   if (strncmp(scan.endpoint, "rrclient-vrig", 13) &&
       strncmp(scan.endpoint, "rrserver-dsp", 12)) return true;
   pa_mainloop *loop = pa_mainloop_new();
   if (!loop) return false;
   pa_context *ctx = pa_context_new(pa_mainloop_get_api(loop), "RustyRig virtual endpoint reconciliation");
   bool ok = false;
   if (ctx && pulse_connected(loop, ctx)) {
      pa_operation *op = pa_context_get_module_info_list(ctx, virtual_scan_cb, &scan);
      if (op) {
         pa_operation_unref(op);
         long long until = milliseconds() + 2000;
         while (!scan.done && milliseconds() < until) {
            if (pa_mainloop_iterate(loop, 0, NULL) < 0 ||
                pa_context_get_state(ctx) != PA_CONTEXT_READY) break;
            usleep(10000);
         }
         ok = scan.done && !scan.failed;
      }
   }
   if (ctx) {
      pa_context_disconnect(ctx);
      pa_context_unref(ctx);
   }
   pa_mainloop_free(loop);
   if (!ok || scan.count == 128) return false;
   int keep = -1;
   for (unsigned i = 0; i < scan.count; i++)
      if (scan.compatible[i]) { keep = (int)i; break; }
   /* Reuse one matching endpoint and retire all other exact-name copies.
    * If the format changed, retire every old module before recreating it. */
   for (unsigned i = 0; i < scan.count; i++) {
      if ((int)i == keep) continue;
      uint32_t old = scan.ids[i];
      if (!pulse_virtual_request(NULL, NULL, &old, true)) return false;
   }
   if (keep >= 0) {
      *index = scan.ids[keep];
      *found = true;
   }
   return true;
}
static bool pulse_load_virtual(const char *module, const char *args, uint32_t *index) {
   if (!module || !*module || !index) {
      return false;
   }
   /* Only the two virtual devices RustyRig already creates are allowed. */
   if (strcmp(module, "module-null-sink") && strcmp(module, "module-remap-source")) {
      return false;
   }
   *index = PA_INVALID_INDEX;
   bool found = false;
   if (!pulse_reconcile_virtual(module, args, index, &found)) return false;
   return found || pulse_virtual_request(module, args, index, false);
}
static bool pulse_unload_virtual(uint32_t index) {
   if (index == PA_INVALID_INDEX) {
      return false;
   }
   return pulse_virtual_request(NULL, NULL, &index, true);
}
static const rr_audio_host_backend_t backend = {.abi_version = RR_AUDIO_HOST_ABI,
                                                .name = "pulse",
                                                .enumerate = enumerate_pulse,
                                                .profiles = pulse_profiles,
                                                .set_profile = pulse_set_profile,
                                                .open = pulse_open,
                                                .transfer = pulse_transfer,
                                                .close = pulse_close,
                                                .interrupt = pulse_interrupt,
                                                .load_virtual = pulse_load_virtual,
                                                .unload_virtual = pulse_unload_virtual};
bool rr_module_init(void) {
   return rr_audio_host_register(&backend);
}
void rr_module_shutdown(void) {
   rr_audio_host_unregister(&backend);
}

bool rr_module_can_unload(void) {
   return rr_audio_host_can_unload("pulse");
}
