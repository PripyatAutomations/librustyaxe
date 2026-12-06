// SPDX-License-Identifier: MIT
#include "../signal.gate.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
   int16_t a = 100, b = 200;
   bool pick = false;
   double level = 0.5;
   rr_signal_value_t source_a = {.pin = {RR_SIGNAL_PCM, RR_SIGNAL_ROLE_GENERIC}, .valid = true, .data = &a, .bytes = sizeof(a)};
   rr_signal_value_t source_b = source_a;
   source_b.data = &b;
   rr_signal_value_t selector = {.pin = {RR_SIGNAL_BOOL, RR_SIGNAL_ROLE_GENERIC}, .valid = true, .data = &pick, .bytes = sizeof(pick)};
   rr_signal_ab_state_t state = rr_signal_ab_default();
   rr_signal_value_t result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(result.valid && result.data == &a && !state.select_b);
   pick = true;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(result.valid && result.data == &b && state.select_b);
   selector.pin.type = RR_SIGNAL_NUMBER;
   selector.data = &level;
   selector.bytes = sizeof(level);
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(result.valid && result.data == &b); /* Hysteresis holds B */
   level = 0.1;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(result.valid && result.data == &a && !state.select_b);
   level = 0.9;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(result.valid && result.data == &b && state.select_b);
   source_b.valid = false;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(!result.valid && !result.data);
   source_b.valid = true;
   selector.valid = false;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(!result.valid && !result.data);
   selector.valid = true;
   level = NAN;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(!result.valid);
   level = 0.5;
   state.on_threshold = 0.0;
   state.off_threshold = 0.9;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(!result.valid);
   state = rr_signal_ab_default();
   source_b.pin.type = RR_SIGNAL_SERIAL;
   result = rr_signal_ab_select(&state, source_a, source_b, selector);
   assert(!result.valid);

   rr_noise_gate_state_t gate = rr_noise_gate_default();
   int16_t low[] = {100, 200, -300};
   int16_t high[] = {100, 4000, -500};
   int16_t between[] = {1200, -1300, 1100};
   int16_t out[3] = {1, 1, 1};
   assert(rr_noise_gate_pcm16(&gate, low, out, 3) && !gate.open);
   assert(out[0] == 0 && out[1] == 0 && out[2] == 0);
   assert(rr_noise_gate_pcm16(&gate, high, out, 3) && gate.open);
   assert(!memcmp(out, high, sizeof(high)));
   assert(rr_noise_gate_pcm16(&gate, between, out, 3) && gate.open);
   assert(!memcmp(out, between, sizeof(between)));
   assert(rr_noise_gate_pcm16(&gate, low, out, 3) && !gate.open);
   assert(out[0] == 0 && out[1] == 0 && out[2] == 0);
   gate.open_level = -1;
   assert(!rr_noise_gate_pcm16(&gate, high, out, 3) && !gate.open);
   assert(out[0] == 0 && out[1] == 0 && out[2] == 0);
   puts("A/B selector and PCM16 noise gate passed");
   return 0;
}
