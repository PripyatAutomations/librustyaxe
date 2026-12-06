/* SPDX-License-Identifier: MIT */
#include "../tone.h"
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
   int16_t *pcm = (int16_t *)0x1;
   size_t frames = 42;
   char err[128] = {0};
   assert(rr_tone_beep(440, 100, 16000, RR_TONE_SINE, 0.5, &pcm, &frames, err, sizeof(err)) == 0);
   assert(frames == 1600 && pcm);
   assert(pcm[0] == 0);
   int heard = 0;
   for (size_t i = 0; i < frames; i++) {
      if (pcm[i]) {
         heard = 1;
         break;
      }
   }
   assert(heard);
   free(pcm);
   assert(rr_tone_rtttl("ok:d=8,o=5,b=120:c,e,g,p,c6", 16000, RR_TONE_SQUARE, 0.3, &pcm, &frames, err, sizeof(err)) == 0);
   assert(frames > 16000 && frames < 40000);
   free(pcm);
   assert(rr_tone_rtttl("bad:d=0,o=5,b=120:c", 16000, RR_TONE_SINE, 0.2, &pcm, &frames, err, sizeof(err)) < 0);
   assert(pcm == NULL && frames == 0);
   assert(rr_tone_beep(1e100, 200, 16000, RR_TONE_SINE, 0.5, &pcm, &frames, err, sizeof(err)) < 0);
   assert(pcm == NULL && frames == 0);
   assert(rr_tone_rtttl("x:d=4,o=5,b=120:c#5.,p,16g6", 48000, RR_TONE_TRIANGLE, 0.8, &pcm, &frames, err, sizeof(err)) == 0);
   free(pcm);
   puts("PASS: native RTTTL and tone PCM renderer");
   return 0;
}
