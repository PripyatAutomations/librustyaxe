/* SPDX-License-Identifier: MIT */
#include "../patchbay.h"
#include "../signal.gate.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef struct {
   unsigned count;
   int value;
} delivery_t;
static bool receive_value(const rrs_patch_link_t *link, rrs_patch_value_t v, void *userdata) {
   delivery_t *d = userdata;
   assert(link && d && v.type == 1 && v.valid && v.bytes == sizeof(int));
   assert(v.data);
   d->value = *(const int *)v.data;
   d->count++;
   return true;
}
static void test_inspect_undo_mute(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "PTT", 0, 0));
   assert(rrs_patch_node_add(g, "radio", 20, 0));
   assert(rrs_patch_port_add(g, "PTT", "out", RR_SIGNAL_BOOL, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "radio", "in", RR_SIGNAL_BOOL, RRS_PATCH_INPUT));
   assert(rrs_patch_port_metadata(g, "PTT", "out", RR_SIGNAL_ROLE_PTT, "state", false, 0, 0));
   assert(!rrs_patch_port_metadata(g, "PTT", "out", 0, "x", true, 2, 1));
   assert(rrs_patch_port_metadata(g, "radio", "in", RR_SIGNAL_ROLE_COS, "state", false, 0, 0));
   assert(rrs_patch_connect(g, "PTT", "out", "radio", "in"));
   assert(rrs_patch_port_metadata(g, "radio", "in", RR_SIGNAL_ROLE_PTT, "state", false, 0, 0));
   rrs_patch_port_info_t pin = {0};
   assert(rrs_patch_port_inspect(g, "PTT", "out", &pin));
   assert(pin.cables == 1 && pin.connected && !pin.muted);
   assert(pin.port.role == RR_SIGNAL_ROLE_PTT && !strcmp(pin.port.unit, "state"));
   rrs_patch_graph_t *snapshot = rrs_patch_graph_copy(g);
   assert(snapshot);
   assert(rrs_patch_link_set_muted(g, "PTT", "out", "radio", "in", true));
   assert(rrs_patch_port_inspect(g, "PTT", "out", &pin) && pin.muted);
   assert(rrs_patch_disconnect(g, "PTT", "out", "radio", "in"));
   assert(rrs_patch_link_count(g) == 0);
   uint64_t before = rrs_patch_revision(g);
   assert(rrs_patch_graph_restore(g, snapshot));
   assert(rrs_patch_revision(g) > before);
   assert(rrs_patch_link_count(g) == 1);
   assert(!rrs_patch_link_at(g, 0)->muted);
   rrs_patch_graph_free(snapshot);
   rrs_patch_graph_free(g);
}
static void test_trunk(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "src", 0, 0));
   assert(rrs_patch_port_add(g, "src", "out", 1, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "src", "return", 2, RRS_PATCH_INPUT));
   assert(rrs_patch_node_add(g, "dst", 0, 0));
   assert(rrs_patch_port_add(g, "dst", "in", 1, RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g, "dst", "out", 2, RRS_PATCH_OUTPUT));
   assert(rrs_patch_node_add(g, "monitor", 0, 0));
   assert(rrs_patch_port_add(g, "monitor", "in", 1, RRS_PATCH_INPUT));
   assert(rrs_patch_trunk_add(g, "A", 0, 0, "B", 10, 10));
   assert(!strcmp(rrs_patch_trunk_peer(g, "A"), "B"));
   assert(!strcmp(rrs_patch_trunk_peer(g, "B"), "A"));
   assert(rrs_patch_node_find(g, "A")->port_count == 1);
   assert(rrs_patch_node_find(g, "B")->ports[0].direction == RRS_PATCH_UNBOUND);
   char pin_label[6];
   assert(rrs_patch_trunk_pin_label(g, "A", "P1", pin_label));
   assert(!strcmp(pin_label, "SPARE"));
   assert(rrs_patch_connect(g, "src", "out", "A", "P1"));
   assert(rrs_patch_node_find(g, "A")->port_count == 2);
   assert(rrs_patch_node_find(g, "B")->ports[0].type == 1);
   assert(rrs_patch_node_find(g, "B")->ports[0].direction == RRS_PATCH_OUTPUT);
   assert(rrs_patch_trunk_pin_label(g, "A", "P1", pin_label));
   assert(!strcmp(pin_label, "A>B"));
   assert(rrs_patch_trunk_pin_label(g, "B", "P1", pin_label));
   assert(!strcmp(pin_label, "A>B"));
   assert(rrs_patch_connect(g, "B", "P1", "dst", "in"));
   assert(rrs_patch_connect(g, "B", "P1", "monitor", "in"));
   /* Start a different circuit from the destination side. */
   assert(rrs_patch_connect(g, "A", "P2", "src", "return"));
   assert(rrs_patch_node_find(g, "A")->port_count == 3);
   assert(rrs_patch_node_find(g, "B")->ports[1].direction == RRS_PATCH_INPUT);
   assert(rrs_patch_trunk_pin_label(g, "B", "P2", pin_label));
   assert(!strcmp(pin_label, "B>A"));
   /* A return path through two ordinary processors is a real cycle. */
   assert(!rrs_patch_connect(g, "dst", "out", "B", "P2"));
   assert(rrs_patch_node_find(g, "B")->ports[1].type == 2);
   assert(!rrs_patch_connect(g, "B", "P1", "src", "return"));
   int sample = 17;
   delivery_t d = {0};
   rrs_patch_value_t value = {.type = 1, .valid = true, .data = &sample, .bytes = sizeof(sample)};
   assert(rrs_patch_emit(g, "src", "out", value, receive_value, &d) == 2);
   assert(d.count == 2 && d.value == 17);
   assert(rrs_patch_disconnect(g, "B", "P1", "monitor", "in"));
   assert(rrs_patch_emit(g, "src", "out", value, receive_value, &d) == 1);
   assert(rrs_patch_disconnect(g, "src", "out", "A", "P1"));
   assert(rrs_patch_node_find(g, "A")->ports[0].type == 1);
   assert(rrs_patch_disconnect(g, "B", "P1", "dst", "in"));
   assert(rrs_patch_node_find(g, "A")->port_count == 2);
   assert(rrs_patch_node_find(g, "B")->ports[0].type == 0);
   assert(!strcmp(rrs_patch_node_find(g, "A")->ports[1].id, "P2"));
   assert(rrs_patch_node_remove(g, "B"));
   assert(!rrs_patch_node_find(g, "A") && !rrs_patch_node_find(g, "B"));
   assert(rrs_patch_link_count(g) == 0);
   rrs_patch_graph_free(g);
}
static void test_atomic_page_move(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   uint32_t page = 0;
   assert(rrs_patch_page_add(g, "Next", "", &page));
   assert(rrs_patch_node_add(g, "src", 0, 0));
   assert(rrs_patch_node_add(g, "fx", 10, 0));
   assert(rrs_patch_node_add(g, "sink", 20, 0));
   assert(rrs_patch_port_add(g, "src", "out", RR_SIGNAL_PCM, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "fx", "in", RR_SIGNAL_PCM, RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g, "fx", "out", RR_SIGNAL_PCM, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "sink", "in", RR_SIGNAL_PCM, RRS_PATCH_INPUT));
   assert(rrs_patch_connect(g, "src", "out", "fx", "in"));
   assert(rrs_patch_connect(g, "fx", "out", "sink", "in"));
   const char *blocked = NULL;
   const char *partial[] = {"src", "fx"};
   uint64_t revision = rrs_patch_revision(g);
   assert(!rrs_patch_nodes_set_page_many(g, partial, 2, page, &blocked));
   assert(blocked && !strcmp(blocked, "sink"));
   assert(rrs_patch_revision(g) == revision);
   assert(rrs_patch_node_find(g, "src")->page_id == 1);
   assert(rrs_patch_node_find(g, "fx")->page_id == 1);
   const char *complete[] = {"src", "fx", "sink"};
   assert(rrs_patch_nodes_set_page_many(g, complete, 3, page, &blocked));
   assert(rrs_patch_revision(g) == revision + 1);
   assert(rrs_patch_link_count(g) == 2);
   assert(rrs_patch_node_find(g, "src")->page_id == page);
   assert(rrs_patch_node_find(g, "fx")->page_id == page);
   assert(rrs_patch_node_find(g, "sink")->page_id == page);
   /* Coordinates and ordinary dragging remain independent of page moves. */
   assert(rrs_patch_node_move(g, "fx", 210, 99));
   assert(rrs_patch_node_find(g, "fx")->x == 210);
   /* The B end can stay on the old page even when the A end joins
    * the moved component, because its internal peer is not a wire. */
   assert(rrs_patch_trunk_add(g, "A", 0, 0, "B", 10, 0));
   assert(rrs_patch_connect(g, "sink", "in", "A", "P1") == false);
   assert(rrs_patch_node_set_page(g, "A", page));
   assert(rrs_patch_node_find(g, "B")->page_id == 1);
   assert(!rrs_patch_nodes_set_page_many(g, complete, 3, 999, &blocked));
   assert(rrs_patch_nodes_set_page_many(g, complete, 3, page, &blocked));
   rrs_patch_graph_free(g);
}
static void test_trunk_b_first_move(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   uint32_t other = 0;
   assert(rrs_patch_page_add(g, "Other", "", &other));
   assert(rrs_patch_trunk_add(g, "trunk.A", 0, 0, "trunk.B", 50, 0));
   /* Both endpoints originate on the current (default) page. */
   assert(rrs_patch_node_find(g, "trunk.A")->page_id == 1);
   assert(rrs_patch_node_find(g, "trunk.B")->page_id == 1);
   assert(rrs_patch_node_set_page(g, "trunk.B", other));
   assert(rrs_patch_node_find(g, "trunk.A")->page_id == 1);
   assert(rrs_patch_node_find(g, "trunk.B")->page_id == other);
   assert(rrs_patch_node_add(g, "source", 100, 0));
   assert(rrs_patch_port_add(g, "source", "out", 7, RRS_PATCH_OUTPUT));
   assert(rrs_patch_node_set_page(g, "source", other));
   assert(rrs_patch_connect(g, "source", "out", "trunk.B", "P1"));
   char label[6];
   assert(rrs_patch_trunk_pin_label(g, "trunk.A", "P1", label));
   assert(!strcmp(label, "B>A"));
   assert(rrs_patch_trunk_pin_label(g, "trunk.B", "P1", label));
   assert(!strcmp(label, "B>A"));
   assert(rrs_patch_node_find(g, "trunk.A")->ports[0].direction == RRS_PATCH_OUTPUT);
   assert(rrs_patch_node_find(g, "trunk.A")->ports[1].direction == RRS_PATCH_UNBOUND);
   assert(rrs_patch_node_find(g, "trunk.B")->ports[1].direction == RRS_PATCH_UNBOUND);
   rrs_patch_graph_free(g);
}
static void test_trunk_ptt_role(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "ptt", 0, 0));
   assert(rrs_patch_port_add(g, "ptt", "out", RR_SIGNAL_BOOL, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_metadata(g, "ptt", "out", RR_SIGNAL_ROLE_PTT, "state", false, 0, 0));
   assert(rrs_patch_node_add(g, "cos", 0, 0));
   assert(rrs_patch_port_add(g, "cos", "in", RR_SIGNAL_BOOL, RRS_PATCH_INPUT));
   assert(rrs_patch_port_metadata(g, "cos", "in", RR_SIGNAL_ROLE_COS, "state", false, 0, 0));
   assert(rrs_patch_node_add(g, "rig", 0, 0));
   assert(rrs_patch_port_add(g, "rig", "in", RR_SIGNAL_BOOL, RRS_PATCH_INPUT));
   assert(rrs_patch_port_metadata(g, "rig", "in", RR_SIGNAL_ROLE_PTT, "state", false, 0, 0));
   assert(rrs_patch_trunk_add(g, "A", 0, 0, "B", 1, 1));
   assert(rrs_patch_connect(g, "ptt", "out", "A", "P1"));
   rrs_patch_port_info_t pin;
   assert(rrs_patch_port_inspect(g, "B", "P1", &pin));
   assert(pin.port.role == RR_SIGNAL_ROLE_PTT);
   assert(rrs_patch_connect(g, "B", "P1", "cos", "in"));
   assert(rrs_patch_disconnect(g, "B", "P1", "cos", "in"));
   assert(rrs_patch_connect(g, "B", "P1", "rig", "in"));
   assert(rrs_patch_disconnect(g, "ptt", "out", "A", "P1"));
   assert(rrs_patch_port_inspect(g, "B", "P1", &pin));
   assert(pin.port.role == RR_SIGNAL_ROLE_PTT);
   assert(rrs_patch_disconnect(g, "B", "P1", "rig", "in"));
   assert(rrs_patch_port_inspect(g, "B", "P1", &pin));
   assert(pin.port.role == RR_SIGNAL_ROLE_GENERIC);
   rrs_patch_graph_free(g);
}
static void test_trunk_capacity(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "source", 0, 0));
   assert(rrs_patch_port_add(g, "source", "out", 1, RRS_PATCH_OUTPUT));
   assert(rrs_patch_trunk_add(g, "A", 0, 0, "B", 1, 1));
   char pin[RRS_PATCH_NAME_MAX];
   for (unsigned i = 1; i < RRS_PATCH_MAX_PORTS; i++) {
      snprintf(pin, sizeof(pin), "P%u", i);
      assert(rrs_patch_connect(g, "source", "out", "A", pin));
      assert(rrs_patch_node_find(g, "A")->port_count == i + 1);
      assert(rrs_patch_node_find(g, "B")->port_count == i + 1);
   }
   /* The final slot is reserved for the next cable: no silent loss of
    * the spare invariant at the hard port limit. */
   assert(rrs_patch_node_find(g, "B")->ports[RRS_PATCH_MAX_PORTS - 1].type == 0);
   assert(!rrs_patch_connect(g, "source", "out", "A", "P32"));
   assert(rrs_patch_disconnect(g, "source", "out", "A", "P1"));
   assert(rrs_patch_node_find(g, "A")->port_count == RRS_PATCH_MAX_PORTS - 1);
   assert(rrs_patch_node_find(g, "A")->ports[0].direction == RRS_PATCH_UNBOUND);
   assert(rrs_patch_node_find(g, "B")->ports[0].type == 0);
   assert(rrs_patch_connect(g, "source", "out", "A", "P1"));
   assert(rrs_patch_node_find(g, "A")->port_count == RRS_PATCH_MAX_PORTS);
   assert(rrs_patch_node_find(g, "B")->ports[0].type == 1);
   rrs_patch_graph_free(g);
}
static void test_interpage_trunks(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g && rrs_patch_page_count(g) == 1);
   uint32_t page = 0;
   assert(rrs_patch_page_add(g, "Digital modes", "Modems and trigger logic", &page));
   assert(page == 2 && rrs_patch_page_count(g) == 2);
   assert(!strcmp(rrs_patch_page_at(g, 1)->description, "Modems and trigger logic"));
   assert(rrs_patch_node_add(g, "source", 0, 0));
   assert(rrs_patch_node_add(g, "sink", 10, 0));
   assert(rrs_patch_port_add(g, "source", "out", RR_SIGNAL_BOOL, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "sink", "in", RR_SIGNAL_BOOL, RRS_PATCH_INPUT));
   assert(rrs_patch_node_set_page(g, "source", page));
   assert(rrs_patch_node_find(g, "source")->page_id == page);
   assert(!rrs_patch_connect(g, "source", "out", "sink", "in"));
   assert(rrs_patch_trunk_add(g, "trunk.A", 30, 0, "trunk.B", 50, 0));
   assert(rrs_patch_node_set_page(g, "trunk.A", page));
   assert(!rrs_patch_node_set_page(g, "trunk.B", 999));
   assert(rrs_patch_connect(g, "source", "out", "trunk.A", "P1"));
   assert(!rrs_patch_node_set_page(g, "trunk.A", 1));
   assert(rrs_patch_connect(g, "trunk.B", "P1", "sink", "in"));
   int sample = 17;
   delivery_t received = {0};
   rrs_patch_value_t v = {.type = RR_SIGNAL_BOOL, .valid = true, .data = &sample, .bytes = sizeof(sample)};
   assert(rrs_patch_emit(g, "source", "out", v, receive_value, &received) == 1);
   assert(received.count == 1 && received.value == 17);
   rrs_patch_graph_t *copy = rrs_patch_graph_copy(g);
   assert(copy && rrs_patch_node_find(copy, "trunk.A")->page_id == page);
   assert(!rrs_patch_node_set_page(g, "source", 1));
   assert(rrs_patch_graph_restore(g, copy));
   assert(rrs_patch_page_remove(g, page));
   assert(rrs_patch_page_count(g) == 1);
   assert(rrs_patch_node_find(g, "source")->page_id == 1);
   assert(rrs_patch_node_find(g, "trunk.A")->page_id == 1);
   assert(!rrs_patch_page_remove(g, 1));
   rrs_patch_graph_free(copy);
   rrs_patch_graph_free(g);
}
static void test_numeric_sockets(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "plugin.source", 0, 0));
   assert(rrs_patch_node_add(g, "plugin.sink", 10, 0));
   assert(rrs_patch_socket_add(g, "plugin.source", 45, RR_SIGNAL_NUMBER, RRS_PATCH_OUTPUT, "Voltage"));
   assert(rrs_patch_socket_add(g, "plugin.sink", 19, RR_SIGNAL_NUMBER, RRS_PATCH_INPUT, "Frequency"));
   assert(rrs_patch_socket_add(g, "plugin.sink", 20, RR_SIGNAL_PCM, RRS_PATCH_INPUT, "Frequency"));
   assert(!rrs_patch_socket_add(g, "plugin.sink", 19, RR_SIGNAL_BOOL, RRS_PATCH_INPUT, "Duplicate ID"));
   assert(!rrs_patch_socket_connect(g, "plugin.source", 45, "plugin.sink", 20));
   assert(!rrs_patch_socket_connect(g, "plugin.sink", 19, "plugin.source", 45));
   assert(rrs_patch_socket_connect(g, "plugin.source", 45, "plugin.sink", 19));
   const rrs_patch_link_t *first = rrs_patch_link_at(g, 0);
   assert(first && first->wire_id && first->source_socket == 45 &&
          first->destination_socket == 19 && first->signal_type == RR_SIGNAL_NUMBER);
   uint64_t id = first->wire_id;
   assert(rrs_patch_socket_set_label(g, "plugin.sink", 19, "Renamed input"));
   assert(!strcmp(rrs_patch_socket_find(g, "plugin.sink", 19)->label, "Renamed input"));
   assert(rrs_patch_link_find_id(g, id) != NULL);
   assert(rrs_patch_link_set_muted_id(g, id, true));
   assert(rrs_patch_link_find_id(g, id)->muted);
   assert(rrs_patch_link_set_muted_id(g, id, false));
   assert(!rrs_patch_link_set_muted_id(g, id + 1000, false));
   assert(rrs_patch_link_count(g) == 1);
   rrs_patch_graph_t *snapshot = rrs_patch_graph_copy(g);
   assert(snapshot && rrs_patch_link_disconnect_id(g, id));
   assert(!rrs_patch_link_find_id(g, id));
   assert(rrs_patch_graph_restore(g, snapshot));
   assert(rrs_patch_link_find_id(g, id));
   assert(rrs_patch_link_disconnect_id(g, id));
   assert(!rrs_patch_link_disconnect_id(g, id));
   assert(rrs_patch_socket_connect(g, "plugin.source", 45, "plugin.sink", 19));
   assert(rrs_patch_link_at(g, 0)->wire_id != id);
   assert(rrs_patch_socket_disconnect(g, "plugin.source", 45, "plugin.sink", 19));
   rrs_patch_graph_free(snapshot);
   rrs_patch_graph_free(g);
}
int main(void) {
   test_numeric_sockets();
   test_interpage_trunks();
   test_inspect_undo_mute();
   test_trunk();
   test_atomic_page_move();
   test_trunk_b_first_move();
   test_trunk_ptt_role();
   test_trunk_capacity();
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g, "source", 10, 20));
   assert(rrs_patch_node_add(g, "gate", 30, 40));
   assert(rrs_patch_node_add(g, "sink", 50, 60));
   assert(!rrs_patch_node_add(g, "source", 1, 2));
   assert(!rrs_patch_node_move(g, "gate", NAN, 4));
   assert(rrs_patch_port_add(g, "source", "out", 1, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "gate", "in", 1, RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g, "gate", "out", 1, RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g, "sink", "in", 1, RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g, "sink", "other", 2, RRS_PATCH_INPUT));
   assert(!rrs_patch_connect(g, "source", "out", "sink", "other"));
   assert(!rrs_patch_connect(g, "source", "out", "gate", "out"));
   assert(rrs_patch_connect(g, "source", "out", "gate", "in"));
   assert(rrs_patch_connect(g, "gate", "out", "sink", "in"));
   assert(rrs_patch_revision(g) > 0);
   uint64_t revision = rrs_patch_revision(g);
   int sample = 17;
   delivery_t delivery = {0};
   rrs_patch_value_t v = {.type = 1, .valid = true, .data = &sample, .bytes = sizeof(sample)};
   assert(rrs_patch_emit(g, "gate", "out", v, receive_value, &delivery) == 1);
   assert(delivery.count == 1 && delivery.value == 17);
   assert(rrs_patch_emit(g, "gate", "in", v, receive_value, &delivery) == 0);
   assert(rrs_patch_emit(g, "gate", "out", (rrs_patch_value_t){.type = 2, .valid = true, .data = &sample, .bytes = sizeof(sample)}, receive_value, &delivery) ==
          0);
   assert(rrs_patch_revision(g) == revision);
   assert(!rrs_patch_connect(g, "gate", "out", "sink", "in"));
   assert(rrs_patch_revision(g) == revision);
   assert(!rrs_patch_connect(g, "sink", "in", "gate", "in"));
   assert(!rrs_patch_connect(g, "gate", "out", "gate", "in"));
   assert(rrs_patch_node_move(g, "gate", 333, 444));
   assert(rrs_patch_node_find(g, "gate")->x == 333);
   assert(rrs_patch_link_count(g) == 2);
   assert(!strcmp(rrs_patch_link_at(g, 0)->from, "source"));
   assert(rrs_patch_port_remove(g, "gate", "in"));
   assert(rrs_patch_link_count(g) == 1);
   assert(rrs_patch_node_remove(g, "gate"));
   assert(rrs_patch_link_count(g) == 0);
   assert(rrs_patch_node_count(g) == 2);
   assert(!rrs_patch_node_find(g, "gate"));
   assert(rrs_patch_ab_switch_add(g, "ab", 80, 40, RR_SIGNAL_PCM, RR_SIGNAL_BOOL));
   assert(rrs_patch_noise_gate_add(g, "noise", 100, 40));
   const rrs_patch_node_t *ab = rrs_patch_node_find(g, "ab");
   const rrs_patch_node_t *noise = rrs_patch_node_find(g, "noise");
   assert(ab && ab->port_count == 6);
   assert(noise && noise->port_count == 3);
   assert(!strcmp(ab->ports[0].id, "A") && ab->ports[0].type == RR_SIGNAL_PCM);
   assert(!strcmp(ab->ports[2].id, "SELECT") && ab->ports[2].type == RR_SIGNAL_BOOL);
   assert(!strcmp(ab->ports[4].id, "A_ACTIVE") && ab->ports[4].type == RR_SIGNAL_BOOL && ab->ports[4].direction == RRS_PATCH_OUTPUT);
   assert(!strcmp(ab->ports[5].id, "B_ACTIVE") && ab->ports[5].type == RR_SIGNAL_BOOL && ab->ports[5].direction == RRS_PATCH_OUTPUT);
   assert(!strcmp(noise->ports[1].id, "THRESHOLD") && noise->ports[1].type == RR_SIGNAL_NUMBER);
   assert(rrs_patch_connect(g, "ab", "OUT", "noise", "IN"));
   assert(!rrs_patch_connect(g, "noise", "OUT", "ab", "A")); /* cycle */
   assert(!rrs_patch_ab_switch_add(g, "bad", 0, 0, RR_SIGNAL_ANY, RR_SIGNAL_BOOL));
   assert(!rrs_patch_node_find(g, "bad"));
   assert(rrs_patch_node_remove(g, "ab"));
   assert(rrs_patch_link_count(g) == 0);
   rrs_patch_graph_free(g);
   puts("PASS: reusable C patchbay topology");
   return 0;
}
