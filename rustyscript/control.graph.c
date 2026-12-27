// SPDX-License-Identifier: MIT
#include "control.graph.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
/* Canonical external pin names are stable even when a gate changes shape.
 * The graph still stores zero-based pin indices, preserving old profiles. */
bool rr_control_graph_port_name(bool output, unsigned index, char *buf, size_t size) {
   if (!buf || !size || index >= (output ? 1u : 32u)) {
      return false;
   }
   int count;
   if (output) {
      count = snprintf(buf, size, "out_a");
   } else if (index < 26) {
      count = snprintf(buf, size, "in_%c", 'a' + index);
   } else {
      count = snprintf(buf, size, "in_a%c", 'a' + index - 26);
   }
   return count > 0 && (size_t)count < size;
}
bool rr_control_graph_port_index(const char *name, bool *output, unsigned *index) {
   if (!name || !output || !index) {
      return false;
   }
   if (!strcmp(name, "out_a")) {
      *output = true;
      *index = 0;
      return true;
   }
   if (strncmp(name, "in_", 3)) {
      return false;
   }
   size_t len = strlen(name);
   unsigned i;
   if (len == 4 && name[3] >= 'a' && name[3] <= 'z') {
      i = (unsigned)(name[3] - 'a');
   } else if (len == 5 && name[3] == 'a' && name[4] >= 'a' && name[4] <= 'f') {
      i = 26u + (unsigned)(name[4] - 'a');
   } else {
      return false;
   }
   *output = false;
   *index = i;
   return true;
}
typedef struct {
   char name[RR_CONTROL_NAME_LEN];
   bool gate, valid, math;
   double volts;
   rr_voltage_clock_t clock;
   rr_voltage_math_t operation;
   rr_gate_kind_t kind;
   unsigned inputs;
} control_node_t;
typedef struct {
   unsigned src, dst, pin;
} control_wire_t;
struct rr_control_graph {
   control_node_t nodes[RR_CONTROL_MAX_GATES + RR_CONTROL_MAX_SOURCES];
   control_wire_t wires[RR_CONTROL_MAX_WIRES];
   unsigned n_nodes, n_wires, n_gates, n_sources;
   rr_control_gate_processor_t gate_processor;
   void *gate_processor_user; /* borrowed; host owns generation lease */
};
void rr_control_graph_set_gate_processor(rr_control_graph_t *g,
                                          rr_control_gate_processor_t processor,
                                          void *user) {
   if(!g)return;
   /* Call only while the graph is quiescent. Copied graphs inherit the
    * borrowed provider; host must keep its lease until all copies drain. */
   g->gate_processor=processor;
   g->gate_processor_user=processor ? user : NULL;
}
static int lookup(const rr_control_graph_t *g, const char *name) {
   if (!g || !name) {
      return -1;
   }
   for (unsigned i = 0; i < g->n_nodes; i++) {
      if (!strcmp(g->nodes[i].name, name)) {
         return (int)i;
      }
   }
   return -1;
}
static bool valid_name(const char *name) {
   return name && *name && strlen(name) < RR_CONTROL_NAME_LEN && !strchr(name, '\n') && !strchr(name, '\t');
}
static bool kind_inputs(rr_gate_kind_t kind, unsigned inputs) {
   return (unsigned)kind <= RR_GATE_XNOR && (kind == RR_GATE_NOT ? inputs == 1 : inputs >= 2 && inputs <= 32);
}
rr_control_graph_t *rr_control_graph_new(void) {
   return calloc(1, sizeof(rr_control_graph_t));
}
rr_control_graph_t *rr_control_graph_copy(const rr_control_graph_t *source) {
   if (!source) {
      return NULL;
   }
   rr_control_graph_t *copy = malloc(sizeof(*copy));
   if (copy) {
      memcpy(copy, source, sizeof(*copy));
   }
   return copy;
}
void rr_control_graph_free(rr_control_graph_t *g) {
   free(g);
}
bool rr_control_graph_source_add(rr_control_graph_t *g, const char *name) {
   if (!g || !valid_name(name) || lookup(g, name) >= 0 || g->n_sources == RR_CONTROL_MAX_SOURCES) {
      return false;
   }
   control_node_t *n = &g->nodes[g->n_nodes++];
   *n = (control_node_t){0};
   strcpy(n->name, name);
   g->n_sources++;
   return true;
}
bool rr_control_graph_source_set_voltage(rr_control_graph_t *g, const char *name, bool valid, double volts) {
   int i = lookup(g, name);
   if (i < 0 || g->nodes[i].gate || g->nodes[i].clock.rate_hz) {
      return false;
   }
   g->nodes[i].valid = valid && isfinite(volts);
   g->nodes[i].volts = g->nodes[i].valid ? volts : RR_VOLTAGE_LOW;
   return true;
}
bool rr_control_graph_source_set(rr_control_graph_t *g, const char *name, bool valid, bool high) {
   return rr_control_graph_source_set_voltage(g, name, valid, high ? RR_VOLTAGE_HIGH : RR_VOLTAGE_LOW);
}
bool rr_control_graph_gate_add(rr_control_graph_t *g, const char *name, rr_gate_kind_t kind, unsigned inputs) {
   if (!g || !valid_name(name) || lookup(g, name) >= 0 || g->n_gates == RR_CONTROL_MAX_GATES || !kind_inputs(kind, inputs)) {
      return false;
   }
   control_node_t *n = &g->nodes[g->n_nodes++];
   *n = (control_node_t){0};
   strcpy(n->name, name);
   n->gate = true;
   n->kind = kind;
   n->inputs = inputs;
   g->n_gates++;
   return true;
}
bool rr_control_graph_gate_configure(rr_control_graph_t *g, const char *name, rr_gate_kind_t kind, unsigned inputs) {
   int i = lookup(g, name);
   if (i < 0 || !g->nodes[i].gate || g->nodes[i].math || !kind_inputs(kind, inputs)) {
      return false;
   }
   /* A lower input count may not silently drop existing wires. */
   for (unsigned w = 0; w < g->n_wires; w++) {
      if (g->wires[w].dst == (unsigned)i && g->wires[w].pin >= inputs) {
         return false;
      }
   }
   g->nodes[i].kind = kind;
   g->nodes[i].inputs = inputs;
   g->nodes[i].valid = false;
   g->nodes[i].volts = RR_VOLTAGE_LOW;
   return true;
}
static bool reaches_visit(const rr_control_graph_t *g, unsigned at, unsigned target, bool visited[RR_CONTROL_MAX_GATES + RR_CONTROL_MAX_SOURCES]) {
   if (at == target) {
      return true;
   }
   if (visited[at]) {
      return false;
   }
   visited[at] = true;
   for (unsigned i = 0; i < g->n_wires; i++) {
      if (g->wires[i].src == at && reaches_visit(g, g->wires[i].dst, target, visited)) {
         return true;
      }
   }
   return false;
}
static bool reaches(const rr_control_graph_t *g, unsigned at, unsigned target) {
   bool seen[RR_CONTROL_MAX_GATES + RR_CONTROL_MAX_SOURCES] = {0};
   return reaches_visit(g, at, target, seen);
}
/* Stable topological schedule plus negotiated clock propagation. Every
 * connected input contributes its clock even if its payload is invalid.
 * Independent subgraphs may run on different scheduler domains. */
static bool clock_plan(const rr_control_graph_t *g, unsigned *order, rr_voltage_clock_t *clocks) {
   if (!g || g->n_nodes > RR_CONTROL_MAX_NODES || g->n_wires > RR_CONTROL_MAX_WIRES) {
      return false;
   }
   unsigned pending[RR_CONTROL_MAX_NODES] = {0};
   unsigned queued = 0;
   memset(clocks, 0, RR_CONTROL_MAX_NODES * sizeof(*clocks));
   for (unsigned i = 0; i < g->n_nodes; i++) {
      clocks[i] = g->nodes[i].clock;
   }
   for (unsigned i = 0; i < g->n_wires; i++) {
      const control_wire_t *w = &g->wires[i];
      if (w->src >= g->n_nodes || w->dst >= g->n_nodes) {
         return false;
      }
      pending[w->dst]++;
   }
   for (unsigned i = 0; i < g->n_nodes; i++) {
      if (!pending[i]) {
         order[queued++] = i;
      }
   }
   for (unsigned i = 0; i < queued; i++) {
      const unsigned at = order[i];
      for (unsigned j = 0; j < g->n_wires; j++) {
         const control_wire_t *w = &g->wires[j];
         if (w->src != at) {
            continue;
         }
         if (!rr_voltage_clock_merge(&clocks[w->dst], clocks[at])) {
            return false;
         }
         if (!--pending[w->dst]) {
            order[queued++] = w->dst;
         }
      }
   }
   return queued == g->n_nodes;
}
bool rr_control_graph_source_clock(rr_control_graph_t *g, const char *name, uint32_t rate_hz, uint64_t clock_id) {
   const int index = lookup(g, name);
   if (index < 0 || g->nodes[index].gate || (rate_hz == 0) != (clock_id == 0) ||
       (rate_hz && (rate_hz < 8000 || rate_hz > 192000))) {
      return false;
   }
   control_node_t *node = &g->nodes[index];
   if (node->clock.rate_hz == rate_hz && node->clock.clock_id == clock_id) {
      return true;
   }
   const rr_voltage_clock_t old = node->clock;
   node->clock = (rr_voltage_clock_t){.rate_hz = rate_hz, .clock_id = clock_id};
   unsigned order[RR_CONTROL_MAX_NODES];
   rr_voltage_clock_t clocks[RR_CONTROL_MAX_NODES];
   if (!clock_plan(g, order, clocks)) {
      node->clock = old;
      return false;
   }
   node->valid = false;
   node->volts = 0.;
   return true;
}
bool rr_control_graph_clock(const rr_control_graph_t *g, const char *name, rr_voltage_clock_t *clock) {
   if (!clock) {
      return false;
   }
   *clock = (rr_voltage_clock_t){0};
   const int index = lookup(g, name);
   unsigned order[RR_CONTROL_MAX_NODES];
   rr_voltage_clock_t clocks[RR_CONTROL_MAX_NODES];
   if (index < 0 || !clock_plan(g, order, clocks)) {
      return false;
   }
   *clock = clocks[index];
   return true;
}
bool rr_control_graph_math_add(rr_control_graph_t *g, const char *name, rr_voltage_math_t operation) {
   if ((unsigned)operation > RR_VOLTAGE_MULTIPLY || !rr_control_graph_gate_add(g, name, RR_GATE_AND, 2)) {
      return false;
   }
   control_node_t *node = &g->nodes[g->n_nodes - 1];
   node->math = true;
   node->operation = operation;
   return true;
}
bool rr_control_graph_connect(rr_control_graph_t *g, const char *from, const char *to, unsigned pin) {
   int a = lookup(g, from), b = lookup(g, to);
   if (a < 0 || b < 0 || a == b || !g->nodes[b].gate || pin >= g->nodes[b].inputs || g->n_wires == RR_CONTROL_MAX_WIRES ||
       reaches(g, (unsigned)b, (unsigned)a)) {
      return false;
   }
   for (unsigned i = 0; i < g->n_wires; i++) {
      if (g->wires[i].dst == (unsigned)b && g->wires[i].pin == pin &&
          (g->nodes[b].math || g->wires[i].src == (unsigned)a)) {
         return false;
      }
   }
   g->wires[g->n_wires++] = (control_wire_t){(unsigned)a, (unsigned)b, pin};
   unsigned order[RR_CONTROL_MAX_NODES];
   rr_voltage_clock_t clocks[RR_CONTROL_MAX_NODES];
   if (!clock_plan(g, order, clocks)) {
      g->n_wires--;
      return false;
   }
   return true;
}
bool rr_control_graph_disconnect(rr_control_graph_t *g, const char *from, const char *to, unsigned pin) {
   int a = lookup(g, from), b = lookup(g, to);
   if (a < 0 || b < 0) {
      return false;
   }
   for (unsigned w = 0; w < g->n_wires; w++) {
      if (g->wires[w].src == (unsigned)a && g->wires[w].dst == (unsigned)b && g->wires[w].pin == pin) {
         memmove(&g->wires[w], &g->wires[w + 1], (g->n_wires - w - 1) * sizeof(g->wires[0]));
         g->n_wires--;
         return true;
      }
   }
   return false;
}
bool rr_control_graph_connect_ports(rr_control_graph_t *g, const char *from, const char *out_port, const char *to, const char *in_port) {
   bool out = false, in = false;
   unsigned src = 0, dst = 0;
   return rr_control_graph_port_index(out_port, &out, &src) && out && src == 0 && rr_control_graph_port_index(in_port, &in, &dst) && !in &&
          rr_control_graph_connect(g, from, to, dst);
}
bool rr_control_graph_disconnect_ports(rr_control_graph_t *g, const char *from, const char *out_port, const char *to, const char *in_port) {
   bool out = false, in = false;
   unsigned src = 0, dst = 0;
   return rr_control_graph_port_index(out_port, &out, &src) && out && src == 0 && rr_control_graph_port_index(in_port, &in, &dst) && !in &&
          rr_control_graph_disconnect(g, from, to, dst);
}
static bool remove_node(rr_control_graph_t *g, unsigned at) {
   unsigned keep = 0;
   for (unsigned i = 0; i < g->n_wires; i++) {
      control_wire_t w = g->wires[i];
      if (w.src == at || w.dst == at) {
         continue;
      }
      if (w.src > at) {
         w.src--;
      }
      if (w.dst > at) {
         w.dst--;
      }
      g->wires[keep++] = w;
   }
   g->n_wires = keep;
   memmove(&g->nodes[at], &g->nodes[at + 1], (g->n_nodes - at - 1) * sizeof(g->nodes[0]));
   g->n_nodes--;
   return true;
}
bool rr_control_graph_source_remove(rr_control_graph_t *g, const char *name) {
   int at = lookup(g, name);
   if (at < 0 || g->nodes[at].gate) {
      return false;
   }
   remove_node(g, (unsigned)at);
   g->n_sources--;
   return true;
}
bool rr_control_graph_gate_remove(rr_control_graph_t *g, const char *name) {
   int at = lookup(g, name);
   if (at < 0 || !g->nodes[at].gate) {
      return false;
   }
   remove_node(g, (unsigned)at);
   g->n_gates--;
   return true;
}
bool rr_control_graph_process(const rr_control_graph_t *g, rr_voltage_clock_t clock,
                              size_t frames, const rr_control_stream_input_t *inputs,
                              size_t input_count, float *scratch, size_t scratch_samples,
                              rr_control_frame_t *out) {
   if (!out) {
      return false;
   }
   out->count = 0;
   if (!g || !frames || frames > SIZE_MAX / sizeof(float) ||
       (clock.rate_hz == 0) != (clock.clock_id == 0) ||
       (input_count && !inputs) || input_count > RR_CONTROL_MAX_SOURCES) {
      return false;
   }
   unsigned order[RR_CONTROL_MAX_NODES];
   rr_voltage_clock_t clocks[RR_CONTROL_MAX_NODES];
   if (!clock_plan(g, order, clocks)) {
      return false;
   }
   /* Associate source blocks once; a duplicated source is an ambiguous
    * input window, never permission to choose whichever arrives last. */
   const rr_voltage_stream_t *source[RR_CONTROL_MAX_NODES] = {0};
   for (size_t i = 0; i < input_count; i++) {
      int at = lookup(g, inputs[i].name);
      if (at < 0 || g->nodes[at].gate || !clocks[at].rate_hz || source[at]) {
         return false;
      }
      source[at] = &inputs[i].stream;
   }
   size_t used = 0;
   for (unsigned k = 0; k < g->n_nodes; k++) {
      const unsigned at = order[k];
      const control_node_t *node = &g->nodes[at];
      rr_voltage_stream_t *result = &out->values[at];
      strcpy(out->names[at], node->name);
      *result = (rr_voltage_stream_t){.clock = clocks[at], .signal = rr_voltage_constant(false, 0.)};
      const bool sampled = clocks[at].rate_hz != 0;
      if (sampled) {
         /* A graph can describe multiple independent audio clocks. This
          * invocation evaluates only the caller's current clock domain. */
         if (clocks[at].rate_hz != clock.rate_hz || clocks[at].clock_id != clock.clock_id) {
            continue;
         }
         result->clock.first_frame = clock.first_frame;
      }
      if (!node->gate) {
         if (!sampled) {
            result->signal = rr_voltage_constant(node->valid, node->volts);
         } else if (source[at] &&
                    source[at]->clock.rate_hz == clock.rate_hz &&
                    source[at]->clock.clock_id == clock.clock_id &&
                    source[at]->clock.first_frame == clock.first_frame &&
                    rr_voltage_stream_has_data(source[at], frames)) {
            result->signal = source[at]->signal;
         }
         continue;
      }
      float *buffer = NULL;
      if (sampled) {
         if (!scratch || used > scratch_samples || frames > scratch_samples - used) {
            out->count = 0;
            return false;
         }
         buffer = scratch + used;
         used += frames;
      }
      rr_voltage_wire_t wires[RR_CONTROL_MAX_WIRES];
      const rr_voltage_stream_t *operands[2] = {0};
      size_t count = 0;
      for (unsigned i = 0; i < g->n_wires; i++) {
         const control_wire_t *w = &g->wires[i];
         if (w->dst != at) {
            continue;
         }
         const rr_voltage_stream_t *v = &out->values[w->src];
         wires[count++] = (rr_voltage_wire_t){.pin = w->pin, .signal = v->signal};
         if (node->math && w->pin < 2) {
            operands[w->pin] = v;
         }
      }
      if (node->math) {
         if (operands[0] && operands[1]) {
            rr_voltage_stream_t computed;
            if (rr_voltage_stream_math(node->operation, operands[0], operands[1], frames, buffer, &computed)) {
               result->signal = computed.signal;
            }
         }
      } else {
         rr_voltage_signal_t signal;
         /* One provider per graph makes hot replacement transactional:
          * a host swaps this pointer only after the graph and callbacks
          * are drained. No module pointers are stored in saved profiles. */
         const bool ok=g->gate_processor ?
            g->gate_processor(g->gate_processor_user,node->kind,node->inputs,
                              wires,count,RR_VOLTAGE_LOGIC_THRESHOLD,
                              frames,buffer,&signal) :
            rr_gate_evaluate_voltage_block(node->kind,node->inputs,wires,count,
                                           RR_VOLTAGE_LOGIC_THRESHOLD,
                                           frames,buffer,&signal);
         if (ok) result->signal=signal;
      }
      if (sampled && !result->signal.valid) {
         for (size_t i = 0; i < frames; i++) {
            buffer[i] = 0.f;
         }
      }
   }
   out->count = g->n_nodes;
   return true;
}
bool rr_control_frame_output(const rr_control_frame_t *frame, const char *name, rr_voltage_stream_t *out) {
   if (!out) {
      return false;
   }
   *out = (rr_voltage_stream_t){.signal = rr_voltage_constant(false, 0.)};
   if (!frame || !name || frame->count > RR_CONTROL_MAX_NODES) {
      return false;
   }
   for (unsigned i = 0; i < frame->count; i++) {
      if (!strcmp(frame->names[i], name)) {
         *out = frame->values[i];
         return true;
      }
   }
   return false;
}
bool rr_control_graph_output_voltage(rr_control_graph_t *g, const char *name, bool *valid, double *volts) {
   if (!valid || !volts) {
      return false;
   }
   *volts = RR_VOLTAGE_LOW;
   *valid = false;
   rr_control_frame_t frame;
   rr_voltage_stream_t stream;
   if (!rr_control_graph_process(g, (rr_voltage_clock_t){0}, 1, NULL, 0, NULL, 0, &frame) ||
       !rr_control_frame_output(&frame, name, &stream)) {
      return false;
   }
   /* Never collapse a sampled logic waveform into an authorized scalar
    * PTT request. Hardware sinks must receive an explicit scalar event. */
   if (!stream.clock.rate_hz) {
      *valid = rr_voltage_read(&stream.signal, 0, volts);
   }
   return true;
}
bool rr_control_graph_output(rr_control_graph_t *g, const char *name, bool *valid, bool *high) {
   if (!valid || !high) {
      return false;
   }
   *high = false;
   double volts;
   if (!rr_control_graph_output_voltage(g, name, valid, &volts)) {
      return false;
   }
   *valid = rr_voltage_logic(volts, *valid, RR_VOLTAGE_LOGIC_THRESHOLD, RR_VOLTAGE_LOGIC_THRESHOLD, high);
   return true;
}
size_t rr_control_graph_wire_count(const rr_control_graph_t *g) {
   return g ? g->n_wires : 0;
}
