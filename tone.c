/* SPDX-License-Identifier: MIT */
#include "tone.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define RR_TONE_MAX_SECONDS 60u
#define RR_TONE_PI 3.14159265358979323846
static int fail(char *err, size_t n, const char *why) {
   if (err && n) {
      snprintf(err, n, "%s", why);
   }
   return -1;
}
static int rate_ok(unsigned rate) {
   return rate == 16000 || rate == 44100 || rate == 48000;
}
static double shape(double phase, rr_tone_wave_t wave) {
   switch (wave) {
      case RR_TONE_SQUARE:
         return phase < 0.5 ? 1.0 : -1.0;
      case RR_TONE_TRIANGLE:
         return 1.0 - 4.0 * fabs(phase - 0.5);
      case RR_TONE_SAW:
         return 2.0 * phase - 1.0;
      default:
         return sin(2.0 * RR_TONE_PI * phase);
   }
}
static void synth(int16_t *dst, size_t frames, unsigned rate, double hz, rr_tone_wave_t wave, float gain) {
   if (hz <= 0.0) {
      return;
   }
   double phase = 0.0, step = hz / (double)rate;
   size_t fade = (size_t)rate / 200; /* 5 ms attack/release */
   if (fade > frames / 2) {
      fade = frames / 2;
   }
   for (size_t i = 0; i < frames; i++) {
      double env = 1.0;
      if (fade && i < fade) {
         env = (double)i / fade;
      }
      if (fade && frames - 1 - i < fade) {
         double release = (double)(frames - 1 - i) / fade;
         if (release < env) {
            env = release;
         }
      }
      double sample = shape(phase, wave) * env * (double)gain * 32760.0;
      dst[i] = (int16_t)lrint(sample);
      phase += step;
      phase -= floor(phase);
   }
}
static int args(unsigned rate, rr_tone_wave_t wave, float gain, int16_t **samples, size_t *frames, char *err, size_t n) {
   if (!samples || !frames) {
      return fail(err, n, "missing destination");
   }
   *samples = NULL;
   *frames = 0;
   if (!rate_ok(rate)) {
      return fail(err, n, "rate must be 16000, 44100 or 48000");
   }
   if (wave < RR_TONE_SINE || wave > RR_TONE_SAW || !isfinite(gain) || gain < 0.0f || gain > 1.0f) {
      return fail(err, n, "invalid waveform or gain");
   }
   return 0;
}
int rr_tone_beep(double hz, unsigned duration_ms, unsigned rate, rr_tone_wave_t wave, float gain, int16_t **samples, size_t *frames, char *err, size_t n) {
   if (args(rate, wave, gain, samples, frames, err, n)) {
      return -1;
   }
   if (!isfinite(hz) || hz < 20.0 || hz > (double)rate * 0.45) {
      return fail(err, n, "frequency out of range");
   }
   if (!duration_ms || duration_ms > RR_TONE_MAX_SECONDS * 1000) {
      return fail(err, n, "duration out of range");
   }
   size_t count = (size_t)((uint64_t)rate * duration_ms / 1000);
   int16_t *pcm = calloc(count, sizeof(*pcm));
   if (!pcm) {
      return fail(err, n, "out of memory");
   }
   synth(pcm, count, rate, hz, wave, gain);
   *samples = pcm;
   *frames = count;
   return 0;
}
static void spaces(const char **p) {
   while (**p && isspace((unsigned char)**p)) {
      ++*p;
   }
}
static int number(const char **p, int *out) {
   int n = 0, seen = 0;
   while (isdigit((unsigned char)**p)) {
      seen = 1;
      n = n * 10 + (**p - '0');
      if (n > 10000) {
         return -1;
      }
      ++*p;
   }
   if (!seen) {
      return -1;
   }
   *out = n;
   return 0;
}
static int note_semitone(char c) {
   switch ((char)tolower((unsigned char)c)) {
      case 'c':
         return 0;
      case 'd':
         return 2;
      case 'e':
         return 4;
      case 'f':
         return 5;
      case 'g':
         return 7;
      case 'a':
         return 9;
      case 'b':
         return 11;
      case 'p':
         return -1;
      default:
         return -2;
   }
}
typedef struct {
   double hz;
   size_t frames;
} tone_note;
int rr_tone_rtttl(const char *melody, unsigned rate, rr_tone_wave_t wave, float gain, int16_t **samples, size_t *frames, char *err, size_t n) {
   if (args(rate, wave, gain, samples, frames, err, n)) {
      return -1;
   }
   if (!melody || strlen(melody) > 8192) {
      return fail(err, n, "invalid RTTTL length");
   }
   const char *p = strchr(melody, ':');
   if (!p || p == melody) {
      return fail(err, n, "RTTTL requires name:defaults:notes");
   }
   ++p;
   int d = 4, o = 5, b = 63;
   /* Parse comma-delimited defaults, accepting an empty section. */
   while (*p && *p != ':') {
      spaces(&p);
      if (*p == ':') {
         break;
      }
      char key = (char)tolower((unsigned char)*p++);
      spaces(&p);
      if (*p++ != '=') {
         return fail(err, n, "invalid RTTTL default");
      }
      spaces(&p);
      int value = 0;
      if (number(&p, &value)) {
         return fail(err, n, "invalid RTTTL value");
      }
      if (key == 'd') {
         d = value;
      } else if (key == 'o') {
         o = value;
      } else if (key == 'b') {
         b = value;
      } else {
         return fail(err, n, "unknown RTTTL default");
      }
      spaces(&p);
      if (*p == ',') {
         ++p;
      } else if (*p != ':') {
         return fail(err, n, "invalid RTTTL separator");
      }
   }
   if (*p++ != ':') {
      return fail(err, n, "RTTTL notes missing");
   }
   if ((d != 1 && d != 2 && d != 4 && d != 8 && d != 16 && d != 32 && d != 64) || o < 4 || o > 7 || b < 25 || b > 900) {
      return fail(err, n, "invalid RTTTL defaults");
   }
   tone_note notes[512];
   size_t count = 0, total = 0;
   while (*p) {
      spaces(&p);
      if (!*p) {
         break;
      }
      if (count == 512) {
         return fail(err, n, "too many notes");
      }
      int len = d, oct = o, dotted = 0;
      if (isdigit((unsigned char)*p) && number(&p, &len)) {
         return fail(err, n, "invalid note length");
      }
      if (len != 1 && len != 2 && len != 4 && len != 8 && len != 16 && len != 32 && len != 64) {
         return fail(err, n, "invalid note duration");
      }
      int semi = note_semitone(*p++);
      if (semi == -2) {
         return fail(err, n, "invalid note");
      }
      if (*p == '#') {
         if (semi < 0) {
            return fail(err, n, "sharp rest");
         }
         ++semi;
         ++p;
      }
      if (*p == '.') {
         dotted = 1;
         ++p;
      }
      if (isdigit((unsigned char)*p)) {
         oct = *p++ - '0';
         if (oct < 4 || oct > 7) {
            return fail(err, n, "invalid octave");
         }
      }
      if (*p == '.') {
         dotted = 1;
         ++p;
      }
      spaces(&p);
      if (*p == ',') {
         ++p;
      } else if (*p) {
         return fail(err, n, "invalid note separator");
      }
      double ms = 240000.0 / (double)b / (double)len * (dotted ? 1.5 : 1.0);
      size_t nf = (size_t)llround(ms * (double)rate / 1000.0);
      if (!nf || nf > rate * RR_TONE_MAX_SECONDS || total > rate * RR_TONE_MAX_SECONDS - nf) {
         return fail(err, n, "RTTTL exceeds 60 seconds");
      }
      notes[count].frames = nf;
      notes[count].hz = semi < 0 ? 0.0 : 440.0 * pow(2.0, ((double)((oct + 1) * 12 + semi) - 69.0) / 12.0);
      if (notes[count].hz > (double)rate * 0.45) {
         return fail(err, n, "RTTTL note exceeds Nyquist guard");
      }
      total += nf;
      ++count;
   }
   if (!count) {
      return fail(err, n, "RTTTL has no notes");
   }
   int16_t *pcm = calloc(total, sizeof(*pcm));
   if (!pcm) {
      return fail(err, n, "out of memory");
   }
   size_t pos = 0;
   for (size_t i = 0; i < count; i++) {
      synth(pcm + pos, notes[i].frames, rate, notes[i].hz, wave, gain);
      pos += notes[i].frames;
   }
   *samples = pcm;
   *frames = total;
   return 0;
}
