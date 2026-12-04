/* SPDX-License-Identifier: MIT
 * ABI-stable host audio enumeration shared by rrclient and rrserver.
 * Backend packages may be installed/removed independently; restart host
 * for changes. No Pulse/ALSA headers leak through this interface. */
#ifndef LIBRUSTYAXE_AUDIO_HOST_H
#define LIBRUSTYAXE_AUDIO_HOST_H
#include <stdbool.h>
#include <stdint.h>
#define RR_AUDIO_HOST_ABI 1u
typedef struct {
   char backend[24];
   char direction[16]; /* capture, playback or card */
   char name[256];
   char description[256];
   char state[32];
} rr_audio_host_device_t;
typedef void (*rr_audio_host_visit_fn)(const rr_audio_host_device_t *device,
                                       void *user);
typedef struct {
   uint32_t abi_version;
   const char *name;
   /* Enumerate a bounded snapshot, never autospawn the audio server. */
   void (*enumerate)(rr_audio_host_visit_fn visit, void *user);
} rr_audio_host_backend_t;
bool rr_audio_host_register(const rr_audio_host_backend_t *backend);
void rr_audio_host_unregister(const rr_audio_host_backend_t *backend);
bool rr_audio_host_available(const char *name);
void rr_audio_host_enumerate(rr_audio_host_visit_fn visit, void *user);
#endif
