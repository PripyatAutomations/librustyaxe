// SPDX-License-Identifier: MIT
/* Optional native ALSA catalog backend; no ALSA dependency in libaxe core. */
#include <librustyaxe/audio.host.h>
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <string.h>
static void enumerate_alsa(rr_audio_host_visit_fn visit, void *user) {
   if (!visit) {
      return;
   }
   void **hints = NULL;
   if (snd_device_name_hint(-1, "pcm", &hints) < 0 || !hints) {
      return;
   }
   unsigned total = 0;
   for (void **it = hints; *it && total < 512; it++) {
      char *name = snd_device_name_get_hint(*it, "NAME");
      char *description = snd_device_name_get_hint(*it, "DESC");
      char *direction = snd_device_name_get_hint(*it, "IOID");
      if (name && *name) {
         rr_audio_host_device_t device = {0};
         snprintf(device.backend, sizeof(device.backend), "alsa");
         snprintf(device.name, sizeof(device.name), "%s", name);
         snprintf(device.description, sizeof(device.description), "%s", description ? description : name);
         snprintf(device.state, sizeof(device.state), "available");
         if (!direction || !strcmp(direction, "Input")) {
            snprintf(device.direction, sizeof(device.direction), "capture");
            visit(&device, user);
            total++;
         }
         if ((!direction || !strcmp(direction, "Output")) && total < 512) {
            snprintf(device.direction, sizeof(device.direction), "playback");
            visit(&device, user);
            total++;
         }
      }
      free(name);
      free(description);
      free(direction);
   }
   snd_device_name_free_hint(hints);
}
typedef struct {
   snd_pcm_t *pcm;
   rr_audio_host_direction_t direction;
} alsa_pcm_t;
static void *alsa_open(const char *device, rr_audio_host_direction_t direction, const rr_audio_host_pcm_format_t *fmt) {
   if (!fmt || !fmt->sample_rate || fmt->channels < 1 || fmt->channels > 8) {
      return NULL;
   }
   snd_pcm_t *pcm = NULL;
   const char *name = device && *device ? device : "default";
   /* strict-hw: is an application selector, never an ALSA plugin. It
    * opens only the underlying hw: PCM at the exact native rate. */
   const bool strict = !strncmp(name, "strict-hw:", 10);
   if (strict) {
      name += 7; /* strict-hw:CARD=... -> hw:CARD=... */
      if (!name[3]) {
         return NULL;
      }
   }
   if (snd_pcm_open(&pcm, name, direction == RR_AUDIO_HOST_CAPTURE ? SND_PCM_STREAM_CAPTURE : SND_PCM_STREAM_PLAYBACK, 0) < 0) {
      return NULL;
   }
   int configured = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, fmt->channels, fmt->sample_rate, strict ? 0 : 1, 200000);
   /* Bare hw: devices frequently reject 16 kHz mono. Use ALSA's native
    * plug layer for format/rate conversion instead of requiring fwdsp.
    * Preserve the stable enumerated hw: device ID in the application. */
   if (!strict && configured < 0 && !strncmp(name, "hw:", 3)) {
      snd_pcm_close(pcm);
      pcm = NULL;
      char plug[300];
      snprintf(plug, sizeof(plug), "plughw:%s", name + 3);
      if (snd_pcm_open(&pcm, plug, direction == RR_AUDIO_HOST_CAPTURE ? SND_PCM_STREAM_CAPTURE : SND_PCM_STREAM_PLAYBACK, 0) >= 0) {
         configured = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, fmt->channels, fmt->sample_rate, 1, 200000);
      }
   }
   if (strict && configured >= 0) {
      snd_pcm_hw_params_t *actual;
      snd_pcm_hw_params_alloca(&actual);
      unsigned rate = 0;
      int direction_flag = 0;
      if (snd_pcm_hw_params_current(pcm, actual) < 0 ||
          snd_pcm_hw_params_get_rate(actual, &rate, &direction_flag) < 0 ||
          rate != fmt->sample_rate || direction_flag != 0) {
         configured = -1;
      }
   }
   if (configured < 0 || !pcm) {
      if (pcm) {
         snd_pcm_close(pcm);
      }
      return NULL;
   }
   alsa_pcm_t *stream = calloc(1, sizeof(*stream));
   if (!stream) {
      snd_pcm_close(pcm);
      return NULL;
   }
   stream->pcm = pcm;
   stream->direction = direction;
   return stream;
}
static long alsa_transfer(void *opaque, void *samples, size_t frames, bool capture) {
   alsa_pcm_t *s = opaque;
   if (!s || !samples || !frames || (capture != (s->direction == RR_AUDIO_HOST_CAPTURE))) {
      return -1;
   }
   /* Bounded read/write: no unsplittable multi-second blocking from callers. */
   snd_pcm_sframes_t count = frames > 8192 ? 8192 : (snd_pcm_sframes_t)frames;
   snd_pcm_sframes_t n = capture ? snd_pcm_readi(s->pcm, samples, (snd_pcm_uframes_t)count) : snd_pcm_writei(s->pcm, samples, (snd_pcm_uframes_t)count);
   if (n < 0) {
      if (snd_pcm_recover(s->pcm, (int)n, 1) < 0) {
         return -1;
      }
      return 0;
   }
   return (long)n;
}
static void alsa_close(void *opaque) {
   alsa_pcm_t *s = opaque;
   if (!s) {
      return;
   }
   if (s->direction == RR_AUDIO_HOST_PLAYBACK) {
      snd_pcm_drop(s->pcm);
   }
   snd_pcm_close(s->pcm);
   free(s);
}
static const rr_audio_host_backend_t backend = {
   .abi_version = RR_AUDIO_HOST_ABI, .name = "alsa", .enumerate = enumerate_alsa, .open = alsa_open, .transfer = alsa_transfer, .close = alsa_close};
bool rr_module_init(void) {
   return rr_audio_host_register(&backend);
}
void rr_module_shutdown(void) {
   rr_audio_host_unregister(&backend);
}

bool rr_module_can_unload(void) {
   return rr_audio_host_can_unload("alsa");
}
