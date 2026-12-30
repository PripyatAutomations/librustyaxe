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

   /* MIDI event streams are not raw serial payloads and cannot be
    * silently connected to an untyped serial socket. */
   const rr_signal_pin_t midi={RR_SIGNAL_MIDI,RR_SIGNAL_ROLE_GENERIC};
   const rr_signal_pin_t serial={RR_SIGNAL_SERIAL,RR_SIGNAL_ROLE_GENERIC};
   const rr_signal_pin_t numeric={RR_SIGNAL_NUMBER,RR_SIGNAL_ROLE_GENERIC};
   assert(rr_signal_pin_compatible(midi,midi));
   assert(!rr_signal_pin_compatible(midi,serial));
   assert(!rr_signal_pin_compatible(midi,numeric));
   /* A true ANY socket resolves independently for each cable. Neither
    * the connection nor its payload remains ANY after negotiation. */
   const rr_signal_port_t polymorphic={
      .id="event-out",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
      .direction=RR_SIGNAL_OUTPUT};
   const rr_signal_port_t midi_sink={
      .id="midi-in",.pin={RR_SIGNAL_MIDI,RR_SIGNAL_ROLE_GENERIC},
      .direction=RR_SIGNAL_INPUT};
   const rr_signal_port_t pcm_sink={
      .id="pcm-in",.pin={RR_SIGNAL_PCM,RR_SIGNAL_ROLE_GENERIC},
      .direction=RR_SIGNAL_INPUT};
   const rr_signal_port_t another_any={
      .id="any-in",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
      .direction=RR_SIGNAL_INPUT};
   rr_signal_pin_t resolved={0};
   assert(rr_signal_patch_resolve(&polymorphic,&midi_sink,&resolved) &&
          resolved.type==RR_SIGNAL_MIDI);
   assert(rr_signal_patch_resolve(&polymorphic,&pcm_sink,&resolved) &&
          resolved.type==RR_SIGNAL_PCM);
   assert(!rr_signal_patch_resolve(&polymorphic,&another_any,&resolved));
   assert(!rr_signal_patch_resolve(&pcm_sink,&polymorphic,&resolved));
   /* The GTK/TUI/server-facing contract restricts ANY to advertised
    * types; ambiguous intersections require a selected type. */
   const rr_signal_port_contract_t poly={
      .port={.id="poly",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_OUTPUT},
      .accepted_types=RR_SIGNAL_TYPE_BIT(RR_SIGNAL_PCM) |
                      RR_SIGNAL_TYPE_BIT(RR_SIGNAL_MIDI)
   };
   const rr_signal_port_contract_t poly_sink={
      .port={.id="poly-in",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_INPUT},
      .accepted_types=RR_SIGNAL_TYPE_BIT(RR_SIGNAL_PCM) |
                      RR_SIGNAL_TYPE_BIT(RR_SIGNAL_MIDI)
   };
   rr_signal_pin_t contract_wire={0};
   assert(!rr_signal_contract_resolve(&poly,&poly_sink,RR_SIGNAL_ANY,&contract_wire));
   assert(rr_signal_contract_resolve(&poly,&poly_sink,RR_SIGNAL_MIDI,&contract_wire) &&
          contract_wire.type==RR_SIGNAL_MIDI);
   assert(rr_signal_contract_resolve(&poly,&poly_sink,RR_SIGNAL_PCM,&contract_wire) &&
          contract_wire.type==RR_SIGNAL_PCM);
   assert(!rr_signal_contract_resolve(&poly,&poly_sink,RR_SIGNAL_BOOL,&contract_wire));
   const rr_signal_port_contract_t fixed_pcm={
      .port={.id="pcm",.pin={RR_SIGNAL_PCM,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_INPUT}
   };
   assert(rr_signal_contract_resolve(&poly,&fixed_pcm,RR_SIGNAL_ANY,&contract_wire) &&
          contract_wire.type==RR_SIGNAL_PCM);
   const rr_signal_port_contract_t undeclared={
      .port={.id="wildcard",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_OUTPUT}
   };
   assert(!rr_signal_contract_types(&undeclared));
   const rr_signal_port_contract_t deceptive={
      .port={.id="fixed",.pin={RR_SIGNAL_PCM,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_OUTPUT},
      .accepted_types=RR_SIGNAL_TYPE_BIT(RR_SIGNAL_BOOL) |
                      RR_SIGNAL_TYPE_BIT(RR_SIGNAL_PCM)
   };
   assert(!rr_signal_contract_types(&deceptive));
   const rr_signal_port_contract_t cos_source={
      .port={.id="cos",.pin={RR_SIGNAL_BOOL,RR_SIGNAL_ROLE_COS},
             .direction=RR_SIGNAL_OUTPUT}
   };
   const rr_signal_port_contract_t ptt_sink={
      .port={.id="ptt",.pin={RR_SIGNAL_BOOL,RR_SIGNAL_ROLE_PTT},
             .direction=RR_SIGNAL_INPUT}
   };
   assert(!rr_signal_contract_resolve(&cos_source,&ptt_sink,RR_SIGNAL_ANY,&contract_wire));
   assert(!rr_signal_contract_resolve(&fixed_pcm,&poly,RR_SIGNAL_PCM,&contract_wire));
   uint8_t note_on[]={0x90,60,100};
   rr_signal_value_t event={.pin=midi,.valid=true,
                            .data=note_on,.bytes=sizeof(note_on)};
   assert(rr_signal_gate(event,true,true).valid);
   assert(!rr_signal_gate(event,true,false).valid);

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
