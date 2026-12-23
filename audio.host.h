/* SPDX-License-Identifier: MIT
 * Host-audio backend ABI, implemented by separately installed runtime modules.
 * No Pulse/ALSA headers or SDK dependencies are exposed to consumers.
 * A backend's callbacks remain valid until all of its streams are closed.
 */
#ifndef LIBRUSTYAXE_AUDIO_HOST_H
#define LIBRUSTYAXE_AUDIO_HOST_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define RR_AUDIO_HOST_ABI 5u
typedef struct {
   char backend[24];
   char direction[16]; /* capture, playback or card */
   char name[256];
   char description[256];
   char state[32];
   char card[256]; /* Optional stable physical card name, not numeric PA index. */
} rr_audio_host_device_t;
typedef void (*rr_audio_host_visit_fn)(const rr_audio_host_device_t *, void *);
typedef struct {
   char card[256], name[128], description[256];
   bool active;
} rr_audio_host_profile_t;
typedef void (*rr_audio_host_profile_visit_fn)(const rr_audio_host_profile_t *, void *);
typedef struct {
   unsigned sample_rate;
   unsigned channels;
   /* S16LE interleaved PCM; sample count arguments are FRAMES. */
} rr_audio_host_pcm_format_t;
typedef enum { RR_AUDIO_HOST_CAPTURE = 1, RR_AUDIO_HOST_PLAYBACK = 2 } rr_audio_host_direction_t;
typedef struct rr_audio_host_stream rr_audio_host_stream_t;
typedef struct {
   uint32_t abi_version;
   const char *name;
   void (*enumerate)(rr_audio_host_visit_fn visit, void *user);
   void (*profiles)(const char *card, rr_audio_host_profile_visit_fn visit, void *user);
   bool (*set_profile)(const char *card, const char *profile);
   void *(*open)(const char *device, rr_audio_host_direction_t direction, const rr_audio_host_pcm_format_t *format);
   /* Return frames processed, or -1 on error. Limit blocking per call. */
   long (*transfer)(void *stream, void *pcm, size_t frames, bool capture);
   void (*close)(void *stream);
   /* Optional virtual audio device operations (Pulse remap/null-sink). */
   bool (*load_virtual)(const char *module, const char *arguments, uint32_t *index);
   bool (*unload_virtual)(uint32_t index);
   /* Thread-safe wakeup, callable while transfer() blocks. Do not destroy
    * the stream: its owning worker still calls close() after returning. */
   void (*interrupt)(void *stream);
} rr_audio_host_backend_t;
bool rr_audio_host_register(const rr_audio_host_backend_t *backend);
void rr_audio_host_unregister(const rr_audio_host_backend_t *backend);
bool rr_audio_host_available(const char *name);
void rr_audio_host_enumerate(rr_audio_host_visit_fn visit, void *user);
/* Shared, nonblocking device inventory. Request starts one bounded worker;
 * poll completes on the caller's main loop and reports real changes.
 * foreach reads the last complete snapshot without contacting the host.
 * All three are called on the same host main thread. */
bool rr_audio_host_inventory_request(void);
bool rr_audio_host_inventory_poll(void);
/* Increments on every completed scan, even when no devices changed. */
uint64_t rr_audio_host_inventory_revision(void);
void rr_audio_host_inventory_foreach(rr_audio_host_visit_fn visit, void *user);
/* Cached card profiles from the same inventory generation. */
void rr_audio_host_inventory_profiles(rr_audio_host_profile_visit_fn visit, void *user);
void rr_audio_host_inventory_shutdown(void);
void rr_audio_host_profiles(const char *backend, const char *card, rr_audio_host_profile_visit_fn visit, void *user);
bool rr_audio_host_set_profile(const char *backend, const char *card, const char *profile);
rr_audio_host_stream_t *rr_audio_host_open(const char *backend, const char *device, rr_audio_host_direction_t direction,
                                           const rr_audio_host_pcm_format_t *format);
long rr_audio_host_transfer(rr_audio_host_stream_t *stream, void *pcm, size_t frames);
void rr_audio_host_close(rr_audio_host_stream_t *stream);
void rr_audio_host_interrupt(rr_audio_host_stream_t *stream);

/* Bounded native hardware endpoint. All host PCM open/read/write/close runs
 * on a dedicated worker, never the GTK/server control or mixer thread.
 * Capture is drained explicitly on the owner core context; no radio/PTT
 * operations run on the device thread. PCM frames are interleaved S16LE.
 * Keep the endpoint alive for retries until the owner closes it. */
typedef struct rr_audio_host_endpoint rr_audio_host_endpoint_t;
typedef void (*rr_audio_host_pcm_visit_fn)(const int16_t *pcm, size_t frames, void *user);
rr_audio_host_endpoint_t *rr_audio_host_endpoint_new(const char *backend, const char *device, rr_audio_host_direction_t direction,
                                                     const rr_audio_host_pcm_format_t *format);
/* Optional human-readable DSP identity for Pulse/PipeWire stream listings.
 * This is per endpoint/worker; existing callers keep the old API. */
rr_audio_host_endpoint_t *rr_audio_host_endpoint_new_named(const char *backend, const char *device, rr_audio_host_direction_t direction,
                                                           const rr_audio_host_pcm_format_t *format, const char *client_name);
/* Thread-local identity read by an optional audio module during open().
 * The host owns its storage; modules must not keep the returned pointer. */
void rr_audio_host_stream_client_name_set(const char *name);
const char *rr_audio_host_stream_client_name_get(void);
bool rr_audio_host_endpoint_ready(const rr_audio_host_endpoint_t *endpoint);
/* True after a physical open or transfer failure, until the worker recovers. */
bool rr_audio_host_endpoint_failed(const rr_audio_host_endpoint_t *endpoint);
/* Capture counters are cumulative for the endpoint lifetime, modulo 2^32.
 * Ready means the backend opened, not that PCM has been received. */
typedef struct {
   unsigned received_blocks, drained_blocks, dropped_blocks, queued_blocks;
   bool received_since_open;
} rr_audio_host_capture_stats_t;
bool rr_audio_host_endpoint_capture_stats(rr_audio_host_endpoint_t *endpoint, rr_audio_host_capture_stats_t *out);
bool rr_audio_host_endpoint_submit(rr_audio_host_endpoint_t *endpoint, const int16_t *pcm, size_t frames);
size_t rr_audio_host_endpoint_drain(rr_audio_host_endpoint_t *endpoint, rr_audio_host_pcm_visit_fn callback, void *user, size_t max_blocks);
void rr_audio_host_endpoint_close(rr_audio_host_endpoint_t *endpoint);

bool rr_audio_host_can_unload(const char *name);
bool rr_audio_host_load_virtual(const char *backend, const char *module, const char *arguments, uint32_t *index);
bool rr_audio_host_unload_virtual(const char *backend, uint32_t index);
#endif
