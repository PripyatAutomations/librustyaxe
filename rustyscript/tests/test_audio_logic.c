// SPDX-License-Identifier: MIT
#include "../audio.logic.h"
#include <assert.h>
#include <stdio.h>
#include <math.h>
static void test_voltage(void) {
   rr_voltage_signal_t high = rr_voltage_boolean(true, true);
   rr_voltage_signal_t low = rr_voltage_boolean(true, false);
   rr_voltage_signal_t invalid = rr_voltage_boolean(false, true);
   double voltage = -1.;
   assert(rr_voltage_read(&high, 200, &voltage) && voltage == 10.);
   assert(rr_voltage_read(&low, 0, &voltage) && voltage == 0.);
   assert(!rr_voltage_read(&invalid, 0, &voltage) && voltage == 0.);
   bool logic = false;
   assert(rr_voltage_logic(6., true, 4., 6., &logic) && logic);
   assert(rr_voltage_logic(5., true, 4., 6., &logic) && logic);
   assert(rr_voltage_logic(4., true, 4., 6., &logic) && !logic);
   assert(rr_voltage_logic(5., true, 4., 6., &logic) && !logic);
   assert(!rr_voltage_logic(NAN, true, 4., 6., &logic) && !logic);

   const float wave[] = {-1.f, .49f, .5f, 1.f};
   float scratch[4] = {0};
   rr_voltage_wire_t wires[] = {{0, high}, {1, low}};
   rr_voltage_signal_t result;
   rr_voltage_wire_t inverter[] = {{0, high}};
   assert(rr_gate_evaluate_voltage_block(RR_GATE_NOT, 1, inverter, 1, RR_VOLTAGE_LOGIC_THRESHOLD, 1, NULL, &result));
   assert(result.valid && result.constant == RR_VOLTAGE_LOW);
   inverter[0].signal = low;
   assert(rr_gate_evaluate_voltage_block(RR_GATE_NOT, 1, inverter, 1, RR_VOLTAGE_LOGIC_THRESHOLD, 1, NULL, &result));
   assert(result.valid && result.constant == RR_VOLTAGE_HIGH);
   assert(rr_gate_evaluate_voltage_block(RR_GATE_XOR, 2, wires, 2, 5., 4, NULL, &result));
   assert(!result.samples && result.constant == 10.);
   wires[1].signal = rr_voltage_pcm(wave, 4);
   assert(rr_gate_evaluate_voltage_block(RR_GATE_AND, 2, wires, 2, 5., 4, scratch, &result));
   assert(result.samples == scratch && scratch[0] == 0 && scratch[1] == 0 && scratch[2] == 10 && scratch[3] == 10);
   float pcm[] = {1.f, -1.f, .5f, -.5f, .25f, -.25f, .75f, -.75f};
   float out[8];
   assert(rr_voltage_vca(&result, pcm, out, 4, 2));
   assert(out[0] == 0 && out[1] == 0 && out[2] == 0 && out[3] == 0);
   assert(out[4] == pcm[4] && out[5] == pcm[5] && out[6] == pcm[6] && out[7] == pcm[7]);
   assert(rr_gate_evaluate_voltage_block(RR_GATE_XOR, 2, wires, 2, 5., 4, scratch, &result));
   assert(scratch[0] == 10 && scratch[1] == 10 && scratch[2] == 0 && scratch[3] == 0);
   assert(!rr_gate_evaluate_voltage_block(RR_GATE_NOT, 1, NULL, 0, 5., 4, scratch, &result));
   assert(!result.valid && scratch[0] == 0 && scratch[3] == 0);
   float bad[] = {1.f, 1.f, NAN, 1.f};
   wires[1].signal = rr_voltage_pcm(bad, 4);
   assert(!rr_gate_evaluate_voltage_block(RR_GATE_NAND, 2, wires, 2, 5., 4, scratch, &result));
   assert(!result.valid && scratch[0] == 0 && scratch[3] == 0);
   assert(!rr_voltage_vca(&result, pcm, out, 4, 2));
   for (unsigned i = 0; i < 8; i++) {
      assert(out[i] == 0);
   }
   wires[1].signal = rr_voltage_pcm(wave, 3);
   assert(!rr_gate_evaluate_voltage_block(RR_GATE_OR, 2, wires, 2, 5., 4, scratch, &result));
   wires[1].signal = rr_voltage_constant(true, 2.5);
   assert(rr_voltage_vca(&wires[1].signal, pcm, out, 4, 2));
   assert(out[0] == .25f && out[1] == -.25f);
}
static void test_ringmod(void) {
   const float carrier[] = {1.f, -.5f, .5f, -.5f, .25f, -.25f, -.75f, .75f};
   const float mod[] = {-1.f, -.5f, 0.f, 1.f};
   rr_voltage_signal_t m = rr_voltage_pcm(mod, 4);
   float out[8];
   assert(rr_voltage_ringmod(&m, carrier, out, 4, 2));
   const float expected[] = {-1.f, .5f, -.25f, .25f, 0.f, 0.f, -.75f, .75f};
   for (unsigned i = 0; i < 8; i++) {
      assert(out[i] == expected[i]);
   }
   /* True ring modulation, not an envelope follower: a negative carrier
    * times a negative modulator yields positive PCM. */
   m = rr_voltage_constant(true, -20.);
   assert(rr_voltage_ringmod(&m, carrier, out, 4, 2));
   assert(out[0] == -1.f && out[1] == .5f);
   assert(rr_voltage_vca(&m, carrier, out, 4, 2));
   for (unsigned i = 0; i < 8; i++) {
      assert(out[i] == 0.f);
   }
   const float invalid[] = {1.f, NAN, 1.f, 1.f};
   m = rr_voltage_pcm(invalid, 4);
   assert(!rr_voltage_ringmod(&m, carrier, out, 4, 2));
   for (unsigned i = 0; i < 8; i++) {
      assert(out[i] == 0.f);
   }
   m = rr_voltage_pcm(mod, 3);
   assert(!rr_voltage_ringmod(&m, carrier, out, 4, 2));
   m = rr_voltage_pcm(mod, 4);
   assert(rr_voltage_render_pcm(&m, out, 4, 1., 0.));
   for (unsigned i = 0; i < 4; i++) {
      assert(out[i] == mod[i]);
   }
   const float gate[] = {0.f, 10.f, 10.f, 0.f};
   m = rr_voltage_samples(gate, 4, 1.);
   assert(rr_voltage_render_pcm(&m, out, 4, 2., -1.));
   assert(out[0] == -1.f && out[1] == 1.f && out[2] == 1.f && out[3] == -1.f);
   m = rr_voltage_boolean(false, false);
   assert(!rr_voltage_render_pcm(&m, out, 4, 2., -1.));
   for (unsigned i = 0; i < 4; i++) {
      assert(out[i] == 0.f);
   }
}
static void test_stream_promotion(void) {
   const float audio[] = {-1.f, .25f, .5f, 1.f};
   const rr_voltage_clock_t clock = {48000, 1, 960};
   rr_voltage_stream_t a = {.signal = rr_voltage_boolean(true, true)};
   rr_voltage_stream_t b = {.signal = rr_voltage_constant(true, 2.5)};
   rr_voltage_stream_t out;
   float scratch[4];
   assert(rr_voltage_stream_math(RR_VOLTAGE_MULTIPLY, &a, &b, 4, NULL, &out));
   assert(!out.clock.rate_hz && !out.signal.samples && out.signal.constant == 2.5);
   a.clock = clock;
   a.signal = rr_voltage_pcm(audio, 4);
   assert(rr_voltage_stream_math(RR_VOLTAGE_MULTIPLY, &a, &b, 4, scratch, &out));
   assert(out.clock.rate_hz == 48000 && out.clock.first_frame == 960 && out.signal.samples == scratch);
   assert(scratch[0] == -2.5f && scratch[3] == 2.5f);
   rr_voltage_stream_wire_t wires[] = {{0, a}, {1, b}};
   assert(rr_voltage_stream_gate(RR_GATE_OR, 2, wires, 2, 5., 4, scratch, &out));
   assert(out.clock.rate_hz == 48000 && scratch[0] == 0 && scratch[1] == 0 && scratch[2] == 10 && scratch[3] == 10);
   b.signal = rr_voltage_boolean(true, true);
   wires[1].stream = b;
   assert(rr_voltage_stream_gate(RR_GATE_OR, 2, wires, 2, 5., 4, scratch, &out));
   assert(out.signal.samples == scratch && scratch[0] == 10 && scratch[3] == 10);
   wires[0].stream.signal = rr_voltage_constant(false, 0.);
   assert(!rr_voltage_stream_gate(RR_GATE_OR, 2, wires, 2, 5., 4, scratch, &out));
   assert(out.clock.rate_hz == 48000 && !out.signal.valid && scratch[0] == 0 && scratch[3] == 0);
   b.clock = clock;
   b.signal = rr_voltage_pcm(audio, 4);
   assert(rr_voltage_stream_math(RR_VOLTAGE_MULTIPLY, &a, &b, 4, scratch, &out));
   assert(scratch[0] == 10 && scratch[2] == 2.5f && scratch[3] == 10);
   b.clock.first_frame++;
   assert(!rr_voltage_stream_math(RR_VOLTAGE_MULTIPLY, &a, &b, 4, scratch, &out));
   assert(!out.signal.valid && scratch[0] == 0 && scratch[3] == 0);
   b.clock = clock;
   b.clock.clock_id++;
   assert(!rr_voltage_stream_math(RR_VOLTAGE_ADD, &a, &b, 4, scratch, &out));
   b.clock = clock;
   b.clock.rate_hz = 44100;
   assert(!rr_voltage_stream_math(RR_VOLTAGE_ADD, &a, &b, 4, scratch, &out));
}
int main(void) {
   test_voltage();
   test_ringmod();
   test_stream_promotion();
   const bool expected[7][4] = {{0, 0, 0, 1}, {0, 1, 1, 1}, {0, 1, 1, 0}, {1, 0, 0, 0}, {1, 1, 1, 0}, {1, 0, 0, 0}, {1, 0, 0, 1}};
   for (int k = 0; k < 7; k++) {
      rr_gate_kind_t parsed;
      assert(rr_gate_kind_parse(rr_gate_kind_name((rr_gate_kind_t)k), &parsed));
      assert(parsed == (rr_gate_kind_t)k);
      for (unsigned state = 0; state < (k == RR_GATE_NOT ? 2u : 4u); state++) {
         rr_gate_state_t g = {(rr_gate_kind_t)k, k == RR_GATE_NOT ? 1u : 2u, 3u, state};
         if (k == RR_GATE_NOT) {
            g.present = 1u;
         }
         bool out = true;
         assert(rr_gate_evaluate(&g, &out));
         assert(out == expected[k][state]);
         g.present = 0;
         assert(!rr_gate_evaluate(&g, &out) && !out);
      }
   }
   rr_gate_state_t invalid = {RR_GATE_AND, 0, 0, 0};
   bool out = true;
   assert(!rr_gate_evaluate(&invalid, &out) && !out);
   /* Multiple wires on one pin reduce by OR, then the configured gate
    * combines the pin states. PTT and other booleans use identical rules. */
   rr_gate_wire_t wires[] = {{.pin = 0, .valid = true, .high = false}, {.pin = 0, .valid = true, .high = true}, {.pin = 1, .valid = true, .high = true}};
   assert(rr_gate_evaluate_wires(RR_GATE_AND, 2, wires, 3, &out) && out);
   assert(rr_gate_evaluate_wires(RR_GATE_OR, 2, wires, 3, &out) && out);
   assert(rr_gate_evaluate_wires(RR_GATE_XOR, 2, wires, 3, &out) && !out);
   assert(rr_gate_evaluate_wires(RR_GATE_NAND, 2, wires, 3, &out) && !out);
   assert(rr_gate_evaluate_wires(RR_GATE_NOR, 2, wires, 3, &out) && !out);
   assert(rr_gate_evaluate_wires(RR_GATE_XNOR, 2, wires, 3, &out) && out);
   wires[2].high = false;
   assert(rr_gate_evaluate_wires(RR_GATE_AND, 2, wires, 3, &out) && !out);
   assert(rr_gate_evaluate_wires(RR_GATE_OR, 2, wires, 3, &out) && out);
   assert(rr_gate_evaluate_wires(RR_GATE_XOR, 2, wires, 3, &out) && out);
   assert(rr_gate_evaluate_wires(RR_GATE_NAND, 2, wires, 3, &out) && out);
   assert(rr_gate_evaluate_wires(RR_GATE_NOR, 2, wires, 3, &out) && !out);
   assert(rr_gate_evaluate_wires(RR_GATE_XNOR, 2, wires, 3, &out) && !out);
   /* Multiple wires to NOT also form one logical input. */
   assert(rr_gate_evaluate_wires(RR_GATE_NOT, 1, wires, 2, &out) && !out);
   wires[1].high = false;
   assert(rr_gate_evaluate_wires(RR_GATE_NOT, 1, wires, 2, &out) && out);
   /* No connected wire is not a logical FALSE. */
   assert(!rr_gate_evaluate_wires(RR_GATE_NOT, 1, NULL, 0, &out) && !out);
   assert(!rr_gate_evaluate_wires(RR_GATE_AND, 2, wires, 2, &out) && !out);
   wires[2].valid = false;
   assert(!rr_gate_evaluate_wires(RR_GATE_NAND, 2, wires, 3, &out) && !out);
   wires[2].valid = true;
   wires[2].pin = 3;
   assert(!rr_gate_evaluate_wires(RR_GATE_AND, 2, wires, 3, &out) && !out);
   wires[2].pin = 1;
   wires[0].valid = false;
   wires[1].high = true;
   assert(!rr_gate_evaluate_wires(RR_GATE_OR, 2, wires, 3, &out) && !out);
   assert(!rr_gate_evaluate_wires(RR_GATE_AND, 2, NULL, 3, &out) && !out);
   assert(!rr_gate_evaluate_wires(RR_GATE_AND, 33, wires, 3, &out) && !out);
   rr_threshold_state_t t = rr_threshold_default();
   t.value = 5.;
   t.value_valid = true;
   assert(rr_threshold_evaluate(&t, &out) && out); /* default 0..+inf */
   t.max = 10.;
   assert(rr_threshold_evaluate(&t, &out) && out);
   t.value = 0.;
   assert(rr_threshold_evaluate(&t, &out) && out); /* inclusive min */
   t.value = 10.;
   assert(rr_threshold_evaluate(&t, &out) && out); /* inclusive max */
   t.value = 10.01;
   assert(rr_threshold_evaluate(&t, &out) && !out);
   t.invert = true;
   assert(rr_threshold_evaluate(&t, &out) && out);
   t.invert = false;
   /* Wire this block's constant TRUE output to its INVERT input. */
   assert(rr_logic_constant(true));
   assert(!rr_logic_constant(false));
   t.invert_connected = true;
   t.invert_valid = true;
   t.invert_high = rr_logic_constant(true);
   assert(rr_threshold_evaluate(&t, &out) && out); /* outside range */
   t.invert_high = rr_logic_constant(false);
   assert(rr_threshold_evaluate(&t, &out) && !out);
   t.invert = true;
   t.invert_high = true;
   assert(rr_threshold_evaluate(&t, &out) && !out); /* property XOR pin */
   t.invert = false;
   t.invert_high = true;
   t.invert_valid = false;
   assert(!rr_threshold_evaluate(&t, &out) && !out); /* stale invert fails low */
   t.invert_connected = false;
   t.invert_valid = false;
   t.value = -1.;
   assert(rr_threshold_evaluate(&t, &out) && !out);
   t.value = 5.;
   t.max = INFINITY;
   assert(rr_threshold_evaluate(&t, &out) && out); /* unbounded max */
   t.max_connected = true;
   t.max_valid = false;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   t.max_valid = true;
   t.max = 10.;
   t.min_connected = true;
   t.min_valid = false;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   t.min_valid = true;
   t.min = 6.;
   assert(rr_threshold_evaluate(&t, &out) && !out);
   t.min = 0.;
   t.signal_connected = true;
   t.signal_valid = true;
   t.signal_high = false;
   assert(rr_threshold_evaluate(&t, &out) && !out);
   t.signal_high = true;
   assert(rr_threshold_evaluate(&t, &out) && out);
   t.signal_valid = false;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   t.signal_connected = false;
   t.signal_valid = false;
   t.value_valid = false;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   t.value_valid = true;
   t.value = NAN;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   t.value = 5.;
   t.min = 11.;
   assert(!rr_threshold_evaluate(&t, &out) && !out);
   puts("boolean gates and numeric thresholds passed");
   return 0;
}
