/* SPDX-License-Identifier: MIT
 * Dependency-free PCM tones and RTTTL melodies for routing sources. */
#ifndef RUSTYAXE_TONE_H
#define RUSTYAXE_TONE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    RR_TONE_SINE=0, RR_TONE_SQUARE, RR_TONE_TRIANGLE, RR_TONE_SAW
} rr_tone_wave_t;
/* Allocate mono signed 16-bit PCM. The caller frees *samples with free().
 * Maximum output is 60 seconds. Returns 0 on success, -1 on error.
 * On error, *samples=NULL and *frames=0; err contains a short explanation. */
int rr_tone_beep(double hz, unsigned duration_ms, unsigned rate,
                 rr_tone_wave_t wave, float gain,
                 int16_t **samples, size_t *frames,
                 char *err, size_t errlen);
int rr_tone_rtttl(const char *melody, unsigned rate, rr_tone_wave_t wave,
                  float gain, int16_t **samples, size_t *frames,
                  char *err, size_t errlen);
#ifdef __cplusplus
}
#endif
#endif
