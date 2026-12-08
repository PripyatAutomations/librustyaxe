/* SPDX-License-Identifier: MIT */
#include <librustyui/action.patchbay.h>
#include <rustyscript/patchbay.h>
#include <runtime.h>
#include <assert.h>
#include <string.h>

static gboolean call(rrui_actions_t *a, const char *id, GVariant *args) {
   args = g_variant_ref_sink(args);
   gboolean ok = rrui_actions_invoke(a, id, args, NULL);
   g_variant_unref(args);
   return ok;
}
static bool receive(const rrs_patch_link_t *link, rrs_patch_value_t value, void *user) {
   unsigned *calls = user;
   assert(!strcmp(link->to, "sink"));
   assert(value.valid && value.type == 9001 && value.bytes == sizeof(double));
   ++*calls;
   return true;
}
int main(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   rrui_actions_t *a = rrui_actions_new(32);
   assert(g && rrui_patch_actions_register(a, g, NULL));
   assert(!rrui_patch_actions_register(a, g, NULL));
   assert(rrui_actions_record_start(a, NULL));
   assert(call(a, "graph.node.add", g_variant_new("(sdd)", "source", 0., 0.)));
   assert(call(a, "graph.node.add", g_variant_new("(sdd)", "sink", 200., 0.)));
   assert(call(a, "graph.socket.add", g_variant_new("(suubs)", "source", 1u, 9001u, TRUE, "OUT")));
   assert(call(a, "graph.socket.add", g_variant_new("(suubs)", "sink", 5u, 9001u, FALSE, "IN")));
   assert(call(a, "graph.socket.add", g_variant_new("(suubs)", "sink", 6u, 9002u, FALSE, "Wrong type")));
   assert(!call(a, "graph.connect", g_variant_new("(susu)", "source", 1u, "sink", 6u)));
   assert(call(a, "graph.connect", g_variant_new("(susu)", "source", 1u, "sink", 5u)));
   assert(call(a, "graph.socket.label", g_variant_new("(sus)", "source", 1u, "Renamed output")));
   assert(call(a, "graph.node.move", g_variant_new("(sdd)", "source", 10., 20.)));
   assert(rrui_actions_step(a, FALSE, NULL));
   assert(rrs_patch_node_find(g, "source")->x == 0.);
   assert(rrui_actions_step(a, TRUE, NULL));
   assert(rrs_patch_node_find(g, "source")->x == 10.);
   char *source = rrui_actions_record_stop(a, NULL);
   assert(source);
   rrs_patch_graph_t *copy = rrs_patch_graph_new();
   rrui_actions_t *other = rrui_actions_new(32);
   assert(copy && rrui_patch_actions_register(other, copy, NULL));
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm && rrui_actions_bind(other, vm));
   assert(rrs_vm_load(vm, source));
   g_free(source);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/recorded-macro", NULL));
   assert(rrs_patch_node_count(copy) == 2 && rrs_patch_link_count(copy) == 1);
   assert(rrs_patch_node_find(copy, "source")->x == 10.);
   const rrs_patch_port_t *port = rrs_patch_socket_find(copy, "source", 1u);
   assert(port && !strcmp(port->label, "Renamed output"));
   double payload = .25;
   unsigned calls = 0;
   rrs_patch_value_t value = {.type = 9001, .valid = true, .data = &payload, .bytes = sizeof(payload)};
   assert(rrs_patch_emit(copy, "source", port->id, value, receive, &calls) == 1 && calls == 1);
   /* Undo every recorded construction edit, including explicit replayed
    * moves, then redo it. All operations use stable IDs, not label text. */
   while (rrui_actions_step(a, FALSE, NULL)) {}
   assert(rrs_patch_node_count(g) == 0 && rrs_patch_link_count(g) == 0);
   while (rrui_actions_step(a, TRUE, NULL)) {}
   assert(rrs_patch_node_count(g) == 2 && rrs_patch_link_count(g) == 1);
   assert(rrs_patch_node_move(g, "source", 50., 50.));
   assert(!rrui_actions_step(a, FALSE, NULL));
   assert(rrui_patch_actions_resync(a));
   assert(!rrui_actions_step(a, FALSE, NULL));
   rrs_vm_free(vm);
   rrui_actions_free(other);
   rrs_patch_graph_free(copy);
   rrui_actions_free(a);
   rrs_patch_graph_free(g);
   return 0;
}
