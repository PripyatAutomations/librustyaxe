// SPDX-License-Identifier: MIT
/* A blocked host transfer must be interruptible before g_thread_join().
 * No real sound hardware or Pulse server is needed for this regression. */
#include <librustyaxe/audio.host.h>
#include <glib.h>
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
   GMutex mutex;
   GCond cond;
   gboolean cancelled;
} mock_stream_t;
static volatile gint entered, interrupted;
static void mock_enumerate(rr_audio_host_visit_fn fn, void *data) {
   (void)fn;
   (void)data;
}
static void *mock_open(const char *device, rr_audio_host_direction_t direction, const rr_audio_host_pcm_format_t *fmt) {
   (void)device;
   (void)direction;
   (void)fmt;
   mock_stream_t *s = g_new0(mock_stream_t, 1);
   g_mutex_init(&s->mutex);
   g_cond_init(&s->cond);
   return s;
}
static long mock_transfer(void *opaque, void *pcm, size_t frames, bool capture) {
   (void)pcm;
   (void)frames;
   (void)capture;
   mock_stream_t *s = opaque;
   g_mutex_lock(&s->mutex);
   g_atomic_int_set(&entered, 1);
   while (!s->cancelled) {
      g_cond_wait(&s->cond, &s->mutex);
   }
   g_mutex_unlock(&s->mutex);
   return -1;
}
static void mock_interrupt(void *opaque) {
   mock_stream_t *s = opaque;
   g_mutex_lock(&s->mutex);
   s->cancelled = TRUE;
   g_atomic_int_inc(&interrupted);
   g_cond_signal(&s->cond);
   g_mutex_unlock(&s->mutex);
}
static void mock_close(void *opaque) {
   mock_stream_t *s = opaque;
   g_mutex_clear(&s->mutex);
   g_cond_clear(&s->cond);
   g_free(s);
}
static const rr_audio_host_backend_t backend = {.abi_version = RR_AUDIO_HOST_ABI,
                                                .name = "mock-blocking",
                                                .enumerate = mock_enumerate,
                                                .open = mock_open,
                                                .transfer = mock_transfer,
                                                .close = mock_close,
                                                .interrupt = mock_interrupt};
static void test_direction(rr_audio_host_direction_t direction) {
   rr_audio_host_pcm_format_t fmt = {.sample_rate = 16000, .channels = 1};
   g_atomic_int_set(&entered, 0);
   rr_audio_host_endpoint_t *ep = rr_audio_host_endpoint_new("mock-blocking", "test", direction, &fmt);
   assert(ep);
   for (unsigned i = 0; i < 200 && !g_atomic_int_get(&entered); i++) {
      if (direction == RR_AUDIO_HOST_PLAYBACK) {
         int16_t pcm[320] = {0};
         rr_audio_host_endpoint_submit(ep, pcm, 320);
      }
      g_usleep(10000);
   }
   assert(g_atomic_int_get(&entered));
   if (direction == RR_AUDIO_HOST_CAPTURE) {
      rr_audio_host_capture_stats_t stats = {0};
      assert(rr_audio_host_endpoint_ready(ep));
      assert(rr_audio_host_endpoint_capture_stats(ep, &stats));
      assert(!stats.received_since_open);
      assert(!stats.received_blocks && !stats.drained_blocks && !stats.queued_blocks);
   }
   gint64 start = g_get_monotonic_time();
   rr_audio_host_endpoint_close(ep);
   assert(g_get_monotonic_time() - start < 2000000);
}
int main(void) {
   alarm(8); /* A regression must fail CI instead of hanging forever. */
   assert(rr_audio_host_register(&backend));
   test_direction(RR_AUDIO_HOST_CAPTURE);
   test_direction(RR_AUDIO_HOST_PLAYBACK);
   assert(g_atomic_int_get(&interrupted) == 2);
   assert(rr_audio_host_can_unload("mock-blocking"));
   rr_audio_host_unregister(&backend);
   puts("PASS: capture and playback shutdown interrupt blocked transfer");
   return 0;
}
