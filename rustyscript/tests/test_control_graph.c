// SPDX-License-Identifier: MIT
#include "../control.graph.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
/* The client registers more than 32 fixed sources before user constants. */
static void test_source_capacity(void) {
   rr_control_graph_t *g = rr_control_graph_new();
   assert(g);
   for (unsigned i = 0; i < RR_CONTROL_MAX_SOURCES; ++i) {
      char name[32];
      snprintf(name, sizeof(name), "source.%u", i);
      assert(rr_control_graph_source_add(g, name));
   }
   assert(!rr_control_graph_source_add(g, "source.overflow"));
   rr_control_graph_free(g);
}
static void test_named_ports(void) {
   char name[16] = {0};
   bool output = false;
   unsigned index = 999;
   for (unsigned i = 0; i < 32; i++) {
      assert(rr_control_graph_port_name(false, i, name, sizeof(name)));
      assert(rr_control_graph_port_index(name, &output, &index));
      assert(!output && index == i);
   }
   assert(!rr_control_graph_port_name(false, 32, name, sizeof(name)));
   assert(!rr_control_graph_port_name(true, 1, name, sizeof(name)));
   assert(rr_control_graph_port_name(true, 0, name, sizeof(name)));
   assert(!strcmp(name, "out_a"));
   assert(rr_control_graph_port_index("out_a", &output, &index));
   assert(output && !index);
   assert(!rr_control_graph_port_index("in_", &output, &index));
   assert(!rr_control_graph_port_index("in_zz", &output, &index));
   assert(!rr_control_graph_port_index("in_ag", &output, &index));
   assert(!rr_control_graph_port_index("out_b", &output, &index));
   assert(!rr_control_graph_port_index("in_A", &output, &index));
   assert(!rr_control_graph_port_name(false, 0, name, 2));

   rr_control_graph_t *g = rr_control_graph_new();
   assert(g);
   assert(rr_control_graph_source_add(g, "constant.true"));
   assert(rr_control_graph_source_set(g, "constant.true", true, true));
   assert(rr_control_graph_gate_add(g, "gate.test", RR_GATE_AND, 2));
   assert(rr_control_graph_connect_ports(g, "constant.true", "out_a", "gate.test", "in_a"));
   assert(rr_control_graph_connect_ports(g, "constant.true", "out_a", "gate.test", "in_b"));
   assert(!rr_control_graph_connect_ports(g, "constant.true", "in_a", "gate.test", "in_b"));
   assert(!rr_control_graph_connect_ports(g, "constant.true", "out_a", "gate.test", "out_a"));
   assert(!rr_control_graph_connect_ports(g, "constant.true", "out_a", "gate.test", "in_c"));
   bool valid = false, high = false;
   assert(rr_control_graph_output(g, "gate.test", &valid, &high) && valid && high);
   assert(rr_control_graph_disconnect_ports(g, "constant.true", "out_a", "gate.test", "in_a"));
   assert(!rr_control_graph_disconnect_ports(g, "constant.true", "out_a", "gate.test", "in_a"));
   assert(rr_control_graph_output(g, "gate.test", &valid, &high) && !valid && !high);
   rr_control_graph_free(g);
}

static void test_voltage_graph(void) {
   rr_control_graph_t *g = rr_control_graph_new();
   assert(g && rr_control_graph_source_add(g, "cv"));
   assert(rr_control_graph_source_add(g, "constant"));
   assert(rr_control_graph_gate_add(g, "gate", RR_GATE_AND, 2));
   assert(rr_control_graph_connect(g, "cv", "gate", 0));
   assert(rr_control_graph_connect(g, "constant", "gate", 1));
   assert(rr_control_graph_source_set(g, "constant", true, true));
   assert(rr_control_graph_source_set_voltage(g, "cv", true, 4.99));
   bool valid, high;
   double voltage;
   assert(rr_control_graph_output_voltage(g, "constant", &valid, &voltage) && valid && voltage == 10.);
   assert(rr_control_graph_output_voltage(g, "cv", &valid, &voltage) && valid && voltage == 4.99);
   assert(rr_control_graph_output(g, "gate", &valid, &high) && valid && !high);
   assert(rr_control_graph_source_set_voltage(g, "cv", true, 5.));
   assert(rr_control_graph_output_voltage(g, "gate", &valid, &voltage) && valid && voltage == 10.);
   assert(rr_control_graph_source_set_voltage(g, "cv", true, NAN));
   assert(rr_control_graph_output_voltage(g, "gate", &valid, &voltage) && !valid && voltage == 0.);
   assert(rr_control_graph_output_voltage(g, "cv", &valid, &voltage) && !valid && voltage == 0.);

   assert(rr_control_graph_source_add(g, "bool"));
   assert(rr_control_graph_gate_add(g, "inverter", RR_GATE_NOT, 1));
   assert(rr_control_graph_connect(g, "bool", "inverter", 0));
   assert(rr_control_graph_source_set(g, "bool", true, true));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 0.);
   assert(rr_control_graph_source_set(g, "bool", true, false));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 10.);
   assert(rr_control_graph_source_set_voltage(g, "bool", true, 5.));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 5.);
   assert(rr_control_graph_source_set_voltage(g, "bool", true, 2.5));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 7.5);
   assert(rr_control_graph_source_set_voltage(g, "bool", true, -1.));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 10.);
   assert(rr_control_graph_source_set_voltage(g, "bool", true, 11.));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && valid && voltage == 0.);
   assert(rr_control_graph_source_set(g, "bool", false, false));
   assert(rr_control_graph_output_voltage(g, "inverter", &valid, &voltage) && !valid && voltage == 0.);
   rr_control_graph_free(g);

   const float samples[] = {0.f, 2.5f, 5.f, 10.f};
   float scratch[4];
   rr_voltage_wire_t wire = {.pin = 0, .signal = rr_voltage_samples(samples, 4, 1.)};
   rr_voltage_signal_t result;
   assert(rr_gate_evaluate_voltage_block(RR_GATE_NOT, 1, &wire, 1, 5., 4, scratch, &result));
   assert(result.valid && result.samples[0] == 10.f && result.samples[1] == 7.5f &&
          result.samples[2] == 5.f && result.samples[3] == 0.f);
   wire.signal.valid = false;
   assert(!rr_gate_evaluate_voltage_block(RR_GATE_NOT, 1, &wire, 1, 5., 4, scratch, &result));
   assert(!result.valid && scratch[0] == 0.f && scratch[3] == 0.f);
}
static void test_sampled_control_graph(void) {
   rr_control_graph_t *g = rr_control_graph_new();
   assert(g && rr_control_graph_source_add(g, "a") && rr_control_graph_source_add(g, "b"));
   assert(rr_control_graph_source_add(g, "enable"));
   assert(rr_control_graph_source_set(g, "enable", true, true));
   assert(rr_control_graph_source_clock(g, "a", 48000, 1));
   assert(rr_control_graph_source_clock(g, "b", 48000, 1));
   assert(rr_control_graph_math_add(g, "multiply", RR_VOLTAGE_MULTIPLY));
   assert(rr_control_graph_gate_add(g, "gate", RR_GATE_AND, 2));
   assert(rr_control_graph_connect(g, "a", "multiply", 0));
   assert(rr_control_graph_connect(g, "b", "multiply", 1));
   assert(rr_control_graph_connect(g, "multiply", "gate", 0));
   assert(rr_control_graph_connect(g, "enable", "gate", 1));
   assert(!rr_control_graph_connect(g, "enable", "multiply", 0));
   assert(!rr_control_graph_source_clock(g, "b", 16000, 2));
   assert(!rr_control_graph_source_set(g, "b", true, true));
   rr_voltage_clock_t clock;
   assert(rr_control_graph_clock(g, "gate", &clock) && clock.rate_hz == 48000 && clock.clock_id == 1);
   bool valid, high;
   assert(rr_control_graph_output(g, "gate", &valid, &high) && !valid && !high);
   clock.first_frame = 960;
   const float a[] = {1.f, -1.f, .5f, -.5f}, b[] = {-1.f, -1.f, .5f, -1.f};
   rr_control_stream_input_t inputs[] = {{"a", {clock, rr_voltage_pcm(a, 4)}}, {"b", {clock, rr_voltage_pcm(b, 4)}}};
   float scratch[8];
   rr_control_frame_t frame;
   rr_voltage_stream_t output;
   assert(rr_control_graph_process(g, clock, 4, inputs, 2, scratch, 8, &frame));
   assert(rr_control_frame_output(&frame, "multiply", &output) && output.signal.valid && output.clock.first_frame == 960);
   assert(output.signal.samples[0] == -10.f && output.signal.samples[1] == 10.f &&
          output.signal.samples[2] == 2.5f && output.signal.samples[3] == 5.f);
   assert(rr_control_frame_output(&frame, "gate", &output) && output.signal.valid);
   assert(output.signal.samples[0] == 0.f && output.signal.samples[1] == 10.f &&
          output.signal.samples[2] == 0.f && output.signal.samples[3] == 10.f);
   inputs[1].stream.clock.first_frame++;
   assert(rr_control_graph_process(g, clock, 4, inputs, 2, scratch, 8, &frame));
   assert(rr_control_frame_output(&frame, "gate", &output) && !output.signal.valid && output.clock.rate_hz == 48000);
   assert(rr_control_graph_process(g, clock, 4, inputs, 1, scratch, 8, &frame));
   assert(rr_control_frame_output(&frame, "multiply", &output) && !output.signal.valid && output.clock.rate_hz == 48000);
   assert(!rr_control_graph_process(g, clock, 4, inputs, 2, scratch, 7, &frame) && !frame.count);
   assert(rr_control_graph_disconnect(g, "b", "multiply", 1));
   assert(rr_control_graph_source_clock(g, "b", 0, 0));
   assert(rr_control_graph_source_set_voltage(g, "b", true, -5.));
   assert(rr_control_graph_connect(g, "b", "multiply", 1));
   assert(rr_control_graph_process(g, clock, 4, inputs, 1, scratch, 8, &frame));
   assert(rr_control_frame_output(&frame, "multiply", &output) && output.signal.samples[0] == -5.f);
   assert(rr_control_graph_source_clock(g, "a", 0, 0));
   assert(rr_control_graph_source_set_voltage(g, "a", true, 4.));
   double volts;
   assert(rr_control_graph_output_voltage(g, "multiply", &valid, &volts) && valid && volts == -2.);
   rr_control_graph_free(g);
}
/* A module-backed evaluator is authoritative, including its failure mode:
 * never fall through to the built-in algorithm and accidentally key PTT. */
static bool test_module_gate(void *user, rr_gate_kind_t kind, unsigned pins,
                             const rr_voltage_wire_t *wires, size_t wire_count,
                             double threshold, size_t frames, float *scratch,
                             rr_voltage_signal_t *out) {
   unsigned *calls = user;
   (*calls)++;
   (void)kind; (void)pins; (void)wires; (void)wire_count;
   (void)threshold; (void)frames; (void)scratch;
   *out = rr_voltage_constant(false, 0.);
   return false;
}
static void test_module_gate_dispatch(void) {
   rr_control_graph_t *graph = rr_control_graph_new();
   assert(graph);
   assert(rr_control_graph_source_add(graph, "source"));
   assert(rr_control_graph_source_set(graph, "source", true, true));
   assert(rr_control_graph_gate_add(graph, "gate", RR_GATE_AND, 2));
   assert(rr_control_graph_connect(graph, "source", "gate", 0));
   assert(rr_control_graph_connect(graph, "source", "gate", 1));
   bool valid = false, high = false;
   assert(rr_control_graph_output(graph, "gate", &valid, &high) && valid && high);
   unsigned calls = 0;
   rr_control_graph_set_gate_processor(graph, test_module_gate, &calls);
   assert(rr_control_graph_output(graph, "gate", &valid, &high));
   assert(calls == 1 && !valid && !high);
   rr_control_graph_t *copy = rr_control_graph_copy(graph);
   assert(copy);
   assert(rr_control_graph_output(copy, "gate", &valid, &high));
   assert(calls == 2 && !valid && !high);
   rr_control_graph_set_gate_processor(copy, NULL, NULL);
   assert(rr_control_graph_output(copy, "gate", &valid, &high) && valid && high);
   rr_control_graph_free(copy);
   rr_control_graph_free(graph);
}
static unsigned module_calls;
static bool module_gate_test(void *user,rr_gate_kind_t kind,unsigned pins,
   const rr_voltage_wire_t *wires,size_t count,double threshold,
   size_t frames,float *scratch,rr_voltage_signal_t *out) {
   unsigned *calls=user;
   ++*calls;
   return rr_gate_evaluate_voltage_block(kind,pins,wires,count,threshold,
                                          frames,scratch,out);
}
static void test_module_processor(void) {
   rr_control_graph_t *g=rr_control_graph_new();
   assert(g);
   assert(rr_control_graph_source_add(g,"a"));
   assert(rr_control_graph_source_add(g,"b"));
   assert(rr_control_graph_gate_add(g,"mod",RR_GATE_AND,2));
   assert(rr_control_graph_connect(g,"a","mod",0));
   assert(rr_control_graph_connect(g,"b","mod",1));
   assert(rr_control_graph_source_set(g,"a",true,true));
   assert(rr_control_graph_source_set(g,"b",true,true));
   rr_control_graph_set_gate_processor(g,module_gate_test,&module_calls);
   rr_control_graph_t *copy=rr_control_graph_copy(g);
   assert(copy);
   bool valid=false,high=false;
   assert(rr_control_graph_output(copy,"mod",&valid,&high));
   assert(valid && high && module_calls==1);
   assert(rr_control_graph_source_set(copy,"b",false,false));
   assert(rr_control_graph_output(copy,"mod",&valid,&high));
   assert(!valid && !high && module_calls==2);
   rr_control_graph_set_gate_processor(copy,NULL,NULL);
   assert(rr_control_graph_source_set(copy,"b",true,true));
   assert(rr_control_graph_output(copy,"mod",&valid,&high));
   assert(valid && high && module_calls==2);
   rr_control_graph_free(copy);
   rr_control_graph_free(g);
}
int main(void) {
   test_module_gate_dispatch();
   test_module_processor();
   test_sampled_control_graph();
   test_voltage_graph();
   test_named_ports();
   test_source_capacity();
   rr_control_graph_t *g = rr_control_graph_new();
   assert(g);
   assert(rr_control_graph_source_add(g, "local.ptt"));
   assert(rr_control_graph_source_add(g, "modem.ptt"));
   assert(rr_control_graph_source_add(g, "tx.enable"));
   assert(rr_control_graph_gate_add(g, "any", RR_GATE_AND, 2));
   assert(rr_control_graph_gate_add(g, "interlocked", RR_GATE_AND, 2));
   assert(rr_control_graph_gate_add(g, "compare", RR_GATE_XNOR, 2));
   assert(rr_control_graph_connect(g, "local.ptt", "any", 0));
   assert(rr_control_graph_connect(g, "modem.ptt", "any", 0));
   assert(rr_control_graph_connect(g, "tx.enable", "any", 1));
   assert(rr_control_graph_connect(g, "any", "interlocked", 0));
   assert(rr_control_graph_connect(g, "tx.enable", "interlocked", 1));
   assert(!rr_control_graph_connect(g, "interlocked", "any", 1));
   assert(!rr_control_graph_connect(g, "any", "any", 1));
   assert(!rr_control_graph_connect(g, "modem.ptt", "any", 0));
   assert(rr_control_graph_wire_count(g) == 5);
   bool valid, high;
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && !valid && !high);
   assert(rr_control_graph_source_set(g, "local.ptt", true, true));
   assert(rr_control_graph_source_set(g, "modem.ptt", true, false));
   assert(rr_control_graph_source_set(g, "tx.enable", true, true));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && valid && high);
   assert(rr_control_graph_source_set(g, "tx.enable", true, false));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && valid && !high);
   assert(rr_control_graph_source_set(g, "tx.enable", false, true));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && !valid && !high);
   assert(rr_control_graph_source_set(g, "tx.enable", true, true));
   assert(rr_control_graph_disconnect(g, "local.ptt", "any", 0));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && valid && !high);
   assert(rr_control_graph_source_set(g, "modem.ptt", true, true));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && valid && high);
   assert(!rr_control_graph_gate_configure(g, "any", RR_GATE_NOT, 1));
   assert(rr_control_graph_disconnect(g, "tx.enable", "any", 1));
   assert(rr_control_graph_gate_configure(g, "any", RR_GATE_NOT, 1));
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && valid && !high);
   assert(rr_control_graph_gate_remove(g, "any"));
   assert(rr_control_graph_wire_count(g) == 1);
   assert(rr_control_graph_output(g, "interlocked", &valid, &high) && !valid && !high);
   assert(rr_control_graph_gate_add(g, "any", RR_GATE_NOR, 2));
   assert(rr_control_graph_connect(g, "local.ptt", "any", 0));
   assert(rr_control_graph_connect(g, "modem.ptt", "any", 1));
   assert(rr_control_graph_output(g, "any", &valid, &high) && valid && !high);
   /* TRUE/FALSE constants are normal source nodes. Fanout works, and
    * removing a constant invalidates any dependent gate (fail-low). */
   assert(rr_control_graph_source_add(g, "constant.true"));
   assert(rr_control_graph_source_set(g, "constant.true", true, true));
   assert(rr_control_graph_source_add(g, "constant.false"));
   assert(rr_control_graph_source_set(g, "constant.false", true, false));
   assert(rr_control_graph_gate_add(g, "constant.xnor", RR_GATE_XNOR, 2));
   assert(rr_control_graph_connect(g, "constant.true", "constant.xnor", 0));
   assert(rr_control_graph_connect(g, "constant.true", "constant.xnor", 1));
   assert(rr_control_graph_output(g, "constant.xnor", &valid, &high) && valid && high);
   assert(rr_control_graph_disconnect(g, "constant.true", "constant.xnor", 1));
   assert(rr_control_graph_connect(g, "constant.false", "constant.xnor", 1));
   assert(rr_control_graph_output(g, "constant.xnor", &valid, &high) && valid && !high);
   assert(rr_control_graph_source_remove(g, "constant.false"));
   assert(rr_control_graph_output(g, "constant.xnor", &valid, &high) && !valid && !high);
   assert(rr_control_graph_source_add(g, "replacement"));
   assert(rr_control_graph_output(g, "replacement", &valid, &high) && !valid && !high);
   assert(rr_control_graph_source_set(g, "replacement", true, true));
   assert(rr_control_graph_output(g, "replacement", &valid, &high) && valid && high);
   /* A transaction clone must not share mutable nodes or wires. */
   rr_control_graph_t *copy = rr_control_graph_copy(g);
   assert(copy && copy != g);
   assert(rr_control_graph_wire_count(copy) == rr_control_graph_wire_count(g));
   assert(rr_control_graph_output(copy, "replacement", &valid, &high) && valid && high);
   assert(rr_control_graph_source_set(copy, "replacement", true, false));
   assert(rr_control_graph_output(copy, "replacement", &valid, &high) && valid && !high);
   assert(rr_control_graph_output(g, "replacement", &valid, &high) && valid && high);
   assert(rr_control_graph_copy(NULL) == NULL);
   rr_control_graph_free(copy);
   rr_control_graph_free(g);
   puts("boolean control graph wired-OR, XNOR, constants, cycles and fail-low passed");
   return 0;
}
