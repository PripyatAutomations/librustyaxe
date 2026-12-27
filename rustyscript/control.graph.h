// SPDX-License-Identifier: MIT
#ifndef RRCLIENT_CONTROL_GRAPH_H
#define RRCLIENT_CONTROL_GRAPH_H
#include "audio.logic.h"
#include <stdbool.h>
#include <stddef.h>
#define RR_CONTROL_MAX_GATES 32
/* Baseline controls alone use 33 sources; leave room for user and plugin pins. */
#define RR_CONTROL_MAX_SOURCES 128
#define RR_CONTROL_MAX_WIRES 256
#define RR_CONTROL_NAME_LEN 64
/* Canonical public port suffixes: in_a..in_z, in_aa..in_af, out_a.
 * Index-based stored graph wires remain unchanged for compatibility. */
bool rr_control_graph_port_name(bool output, unsigned index, char *buf, size_t size);
bool rr_control_graph_port_index(const char *name, bool *output, unsigned *index);
typedef struct rr_control_graph rr_control_graph_t;
/* An executable module may replace the legacy gate evaluator without
 * taking ownership of the graph, pins or wires. The host must pin the
 * module generation for every live graph/copy and suspend graph workers
 * before replacing/removing this provider. Missing or invalid inputs must
 * fail closed. No runtime allocation/IO or graph mutation in this callback. */
typedef bool (*rr_control_gate_processor_t)(
   void *user, rr_gate_kind_t kind, unsigned pin_count,
   const rr_voltage_wire_t *wires, size_t wire_count,
   double threshold, size_t frames, float *scratch,
   rr_voltage_signal_t *result);
/* Compatibility with the main-branch callback typedef spelling. */
typedef rr_control_gate_processor_t rr_control_gate_processor_fn;
void rr_control_graph_set_gate_processor(rr_control_graph_t *graph,
                                          rr_control_gate_processor_t processor,
                                          void *user);
/* A source can stand for PTT, COS or any other boolean value; type is
 * intentionally not encoded in its name. No sink can key the transmitter
 * without the independent, existing TX authorization/interlock checks. */
/* Validate a versioned, untrusted graph snapshot against the same bounded
 * topology evaluator on client and server. No physical outputs are applied. */
bool rr_control_graph_text_validate(const char *snapshot, char **error);
rr_control_graph_t *rr_control_graph_new(void);
/* Deep copy: graph owns fixed-size node and wire storage, no borrowed pointers. */
rr_control_graph_t *rr_control_graph_copy(const rr_control_graph_t *source);
void rr_control_graph_free(rr_control_graph_t *g);
bool rr_control_graph_source_add(rr_control_graph_t *g, const char *name);
/* Explicit voltage producers opt in here; never reinterpret a raw number
 * carrying Hz/dB or infer permission from a voltage. Legacy Boolean sources
 * use the same backing voltage (0/10 V). */
bool rr_control_graph_source_set_voltage(rr_control_graph_t *g, const char *name, bool valid, double volts);
bool rr_control_graph_source_set(rr_control_graph_t *g, const char *name, bool valid, bool high);
/* A sampled source declares its scheduler domain at patch time; missing
 * buffers never demote it to scalar. rate=clock_id=0 returns to scalar.
 * Changes and connections reject incompatible downstream clock domains. */
bool rr_control_graph_source_clock(rr_control_graph_t *g, const char *name, uint32_t rate_hz, uint64_t clock_id);
bool rr_control_graph_clock(const rr_control_graph_t *g, const char *name, rr_voltage_clock_t *clock);
bool rr_control_graph_math_add(rr_control_graph_t *g, const char *name, rr_voltage_math_t operation);
bool rr_control_graph_source_remove(rr_control_graph_t *g, const char *name);
bool rr_control_graph_gate_add(rr_control_graph_t *g, const char *name, rr_gate_kind_t kind, unsigned inputs);
bool rr_control_graph_gate_configure(rr_control_graph_t *g, const char *name, rr_gate_kind_t kind, unsigned inputs);
bool rr_control_graph_gate_remove(rr_control_graph_t *g, const char *name);
bool rr_control_graph_connect(rr_control_graph_t *g, const char *from, const char *to, unsigned pin);
bool rr_control_graph_disconnect(rr_control_graph_t *g, const char *from, const char *to, unsigned pin);
/* Named-port APIs for scripts and dialogs; fail on invalid direction/name. */
bool rr_control_graph_connect_ports(rr_control_graph_t *g, const char *from, const char *out_port, const char *to, const char *in_port);
bool rr_control_graph_disconnect_ports(rr_control_graph_t *g, const char *from, const char *out_port, const char *to, const char *in_port);
bool rr_control_graph_output(rr_control_graph_t *g, const char *name, bool *valid, bool *high);
/* Return the exact voltage for a source and 0/10 V for a logic gate.
 * Unknown/stale inputs are invalid, with 0 V returned for safety. */
bool rr_control_graph_output_voltage(rr_control_graph_t *g, const char *name, bool *valid, double *volts);
size_t rr_control_graph_wire_count(const rr_control_graph_t *g);

/* Same topology as the scalar control graph, evaluated once per scheduler
 * interval. Each input is a named borrowed block from this exact clock
 * and frame origin; scalar sources use saved voltage values. All sampled
 * node outputs borrow caller scratch until the next invocation. There
 * is no allocation, IO, stale-buffer reuse or hidden sample-rate conversion.
 * A scalar-only invocation uses clock={0}, frames=1, no scratch. */
#define RR_CONTROL_MAX_NODES (RR_CONTROL_MAX_GATES + RR_CONTROL_MAX_SOURCES)
typedef struct {
   const char *name;
   rr_voltage_stream_t stream;
} rr_control_stream_input_t;
typedef struct {
   unsigned count;
   char names[RR_CONTROL_MAX_NODES][RR_CONTROL_NAME_LEN];
   rr_voltage_stream_t values[RR_CONTROL_MAX_NODES];
} rr_control_frame_t;
bool rr_control_graph_process(const rr_control_graph_t *g, rr_voltage_clock_t clock,
                              size_t frames, const rr_control_stream_input_t *inputs,
                              size_t input_count, float *scratch, size_t scratch_samples,
                              rr_control_frame_t *out);
bool rr_control_frame_output(const rr_control_frame_t *frame, const char *name, rr_voltage_stream_t *out);
#endif
