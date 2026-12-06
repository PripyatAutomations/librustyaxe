// SPDX-License-Identifier: MIT
#include <librustyaxe/core.h>
#include <librustyaxe/audio.host.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
static unsigned found;
static void visit(const rr_audio_host_device_t *d, void *unused) {
   (void)unused;
   assert(d->backend[0] && d->direction[0] && d->name[0]);
   found++;
}
int main(int argc, char **argv) {
   assert(argc == 2);
   cfg = dict_new();
   assert(cfg);
   assert(dict_add(cfg, "path.audio-modules", argv[1]) == 0);
   assert(rr_autoload_optional_module("librustyaxe-alsa"));
   assert(rr_audio_host_available("alsa"));
   rr_audio_host_enumerate(visit, NULL);
   uint64_t original = rr_audio_host_inventory_revision();
   assert(rr_audio_host_inventory_request());
   for (unsigned retries = 0; rr_audio_host_inventory_revision() == original && retries < 1000; retries++) {
      (void)rr_audio_host_inventory_poll();
      usleep(10000);
   }
   assert(rr_audio_host_inventory_revision() > original);
   unsigned direct = found;
   found = 0;
   rr_audio_host_inventory_foreach(visit, NULL);
   assert(found == direct);
   rr_audio_host_inventory_shutdown();
   rr_audio_host_pcm_format_t fmt = {.sample_rate = 48000, .channels = 2};
   rr_audio_host_stream_t *s = rr_audio_host_open("alsa", "null", RR_AUDIO_HOST_PLAYBACK, &fmt);
   assert(s);
   assert(!rr_audio_host_can_unload("alsa"));
   assert(!rr_unload_module("librustyaxe-alsa"));
   int16_t silence[480 * 2] = {0};
   long n = rr_audio_host_transfer(s, silence, 480);
   assert(n == 480);
   rr_audio_host_close(s);
   rr_audio_host_stream_client_name_set("rrserver-dsp2");
   assert(!strcmp(rr_audio_host_stream_client_name_get(), "rrserver-dsp2"));
   rr_audio_host_stream_client_name_set(NULL);
   assert(!rr_audio_host_stream_client_name_get());
   rr_audio_host_endpoint_t *endpoint = rr_audio_host_endpoint_new_named("alsa", "null", RR_AUDIO_HOST_PLAYBACK, &fmt, "rrserver-dsp2");
   assert(endpoint);
   /* A module must remain pinned even if the PCM worker is between opens. */
   assert(!rr_audio_host_can_unload("alsa"));
   for (unsigned tries = 0; !rr_audio_host_endpoint_ready(endpoint) && tries < 250; tries++) {
      usleep(10000);
   }
   assert(rr_audio_host_endpoint_ready(endpoint));
   assert(rr_audio_host_endpoint_submit(endpoint, silence, 480));
   rr_audio_host_endpoint_close(endpoint);
   assert(rr_audio_host_can_unload("alsa"));
   assert(rr_unload_module("librustyaxe-alsa"));
   assert(!rr_audio_host_available("alsa"));
   dict_free(cfg);
   cfg = NULL;
   printf("PASS: ALSA backend PCM playback, safe unload, %u discovered devices\n", found);
   return 0;
}
