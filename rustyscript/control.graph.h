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
#endif
