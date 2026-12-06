// SPDX-License-Identifier: MIT
/* Regression: Pulse and ALSA are individually optional at runtime.
 * Installing a second package later must not require a host rebuild. */
#include <librustyaxe/core.h>
#include <librustyaxe/audio.host.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
time_t now;
int main(int argc, char **argv) {
   assert(argc == 3);
   cfg = dict_new();
   assert(cfg);
   assert(dict_add(cfg, "path.audio-modules", argv[1]) == 0);
   /* A missing optional backend doesn't block an otherwise functional host. */
   assert(!rr_autoload_optional_module("librustyaxe-alsa"));
   assert(!rr_audio_host_available("alsa"));
   /* The Pulse backend can exist without installing ALSA. */
   assert(rr_autoload_optional_module("librustyaxe-pulse"));
   assert(rr_audio_host_available("pulse"));
   assert(rr_unload_module("librustyaxe-pulse"));
   assert(!rr_audio_host_available("pulse"));
   /* Explicit noload suppresses a physically installed module. */
   assert(dict_add(cfg, "module:librustyaxe-pulse.options", "noload") == 0);
   assert(!rr_autoload_optional_module("librustyaxe-pulse"));
   assert(!rr_audio_host_available("pulse"));
   dict_free(cfg);
   cfg = dict_new();
   assert(dict_add(cfg, "path.audio-modules", argv[1]) == 0);
   /* Caller installs ALSA package later. Recheck disk, don't cache absence. */
   char alsa_path[1024];
   assert(snprintf(alsa_path, sizeof(alsa_path), "%s/librustyaxe-alsa.so", argv[1]) > 0);
   assert(symlink(argv[2], alsa_path) == 0);
   assert(rr_autoload_optional_module("librustyaxe-alsa"));
   assert(rr_audio_host_available("alsa"));
   assert(rr_autoload_optional_module("librustyaxe-pulse"));
   assert(rr_audio_host_available("pulse"));
   assert(rr_unload_module("librustyaxe-pulse"));
   assert(rr_audio_host_available("alsa"));
   assert(rr_unload_module("librustyaxe-alsa"));
   assert(!rr_audio_host_available("alsa"));
   dict_free(cfg);
   cfg = NULL;
   puts("PASS: independent Pulse/ALSA installation, later discovery, noload and unload");
   return 0;
}
