/* SPDX-License-Identifier: MIT */
#include <librustyui/action.patchbay.h>
#include <rustyscript/patchbay.h>
#include <string.h>

typedef enum {
   ADD_NODE, REMOVE_NODE, MOVE_NODE, ADD_SOCKET, REMOVE_SOCKET,
   LABEL_SOCKET, CONNECT, DISCONNECT, MUTE
} op_t;
typedef struct {
   rrs_patch_graph_t *graph;
   uint64_t revision;
   guint refs;
} context_t;
typedef struct {
   context_t *ctx;
   op_t op;
} binding_t;
static gboolean rejected(GError **error, const char *text) {
   g_set_error_literal(error, g_quark_from_static_string("rrui-patch-actions"), 1, text);
   return FALSE;
}
static void binding_free(gpointer user) {
   binding_t *binding = user;
   if (--binding->ctx->refs == 0) {
      g_free(binding->ctx);
   }
   g_free(binding);
}
static const rrs_patch_link_t *find_link(const rrs_patch_graph_t *graph, const char *from, guint out, const char *to, guint in) {
   const rrs_patch_port_t *a = rrs_patch_socket_find(graph, from, out);
   const rrs_patch_port_t *b = rrs_patch_socket_find(graph, to, in);
   if (!a || !b) {
      return NULL;
   }
   for (size_t i = 0; i < rrs_patch_link_count(graph); ++i) {
      const rrs_patch_link_t *link = rrs_patch_link_at(graph, i);
      if (!strcmp(link->from, from) && !strcmp(link->to, to) && !strcmp(link->out, a->id) && !strcmp(link->in, b->id)) {
         return link;
      }
   }
   return NULL;
}
static gboolean apply(GVariant *args, char **inverse_id, GVariant **inverse_args, GError **error, void *user) {
   binding_t *binding = user;
   context_t *ctx = binding->ctx;
   rrs_patch_graph_t *g = ctx->graph;
   if (rrs_patch_revision(g) != ctx->revision) {
      return rejected(error, "Graph changed outside the action registry; resynchronize before editing");
   }
   const char *id = NULL, *other = NULL, *label = NULL;
   const char *undo = NULL;
   double x, y;
   guint socket, type, target;
   gboolean output, muted, ok = FALSE;
   GVariant *inverse = NULL;
   const rrs_patch_node_t *node;
   const rrs_patch_port_t *port;
   const rrs_patch_link_t *link;
   rrs_patch_port_info_t info;
   switch (binding->op) {
      case ADD_NODE:
         g_variant_get(args, "(&sdd)", &id, &x, &y);
         inverse = g_variant_new("(s)", id);
         undo = "graph.node.remove_empty";
         ok = rrs_patch_node_add(g, id, x, y);
         break;
      case REMOVE_NODE:
         g_variant_get(args, "(&s)", &id);
         node = rrs_patch_node_find(g, id);
         if (!node || node->port_count || node->page_id != 1 || rrs_patch_trunk_peer(g, id) ||
             node != rrs_patch_node_at(g, rrs_patch_node_count(g) - 1)) {
            return rejected(error, "Only the last empty ordinary node on page 1 is removable by this action");
         }
         inverse = g_variant_new("(sdd)", id, node->x, node->y);
         undo = "graph.node.add";
         ok = rrs_patch_node_remove(g, id);
         break;
      case MOVE_NODE:
         g_variant_get(args, "(&sdd)", &id, &x, &y);
         node = rrs_patch_node_find(g, id);
         if (!node) {
            return rejected(error, "Unknown graph node");
         }
         inverse = g_variant_new("(sdd)", id, node->x, node->y);
         undo = "graph.node.move";
         ok = rrs_patch_node_move(g, id, x, y);
         break;
      case ADD_SOCKET:
         g_variant_get(args, "(&suub&s)", &id, &socket, &type, &output, &label);
         inverse = g_variant_new("(su)", id, socket);
         undo = "graph.socket.remove_unused";
         ok = rrs_patch_socket_add(g, id, socket, type, output ? RRS_PATCH_OUTPUT : RRS_PATCH_INPUT, label);
         break;
      case REMOVE_SOCKET:
         g_variant_get(args, "(&su)", &id, &socket);
         node = rrs_patch_node_find(g, id);
         port = rrs_patch_socket_find(g, id, socket);
         if (!node || !port || !node->port_count || rrs_patch_trunk_peer(g, id) ||
             port != &node->ports[node->port_count - 1] || port->role || *port->unit || port->has_range ||
             !rrs_patch_port_inspect(g, id, port->id, &info) || info.cables) {
            return rejected(error, "Only the last unused ordinary socket without custom metadata is removable by this action");
         }
         inverse = g_variant_new("(suubs)", id, socket, port->type, port->direction == RRS_PATCH_OUTPUT, port->label);
         undo = "graph.socket.add";
         ok = rrs_patch_port_remove(g, id, port->id);
         break;
      case LABEL_SOCKET:
         g_variant_get(args, "(&su&s)", &id, &socket, &label);
         port = rrs_patch_socket_find(g, id, socket);
         if (!port || rrs_patch_trunk_peer(g, id)) {
            return rejected(error, "Unknown ordinary graph socket");
         }
         inverse = g_variant_new("(sus)", id, socket, port->label);
         undo = "graph.socket.label";
         ok = rrs_patch_socket_set_label(g, id, socket, label);
         break;
      case CONNECT:
      case DISCONNECT:
         g_variant_get(args, "(&su&su)", &id, &socket, &other, &target);
         if (rrs_patch_trunk_peer(g, id) || rrs_patch_trunk_peer(g, other)) {
            return rejected(error, "Trunk edits require a complete graph transaction");
         }
         if (binding->op == DISCONNECT) {
            link = find_link(g, id, socket, other, target);
            if (!link || link->muted || link != rrs_patch_link_at(g, rrs_patch_link_count(g) - 1)) {
               return rejected(error, "Only the last unmuted ordinary cable is removable by this action");
            }
         }
         inverse = g_variant_ref(args);
         undo = binding->op == CONNECT ? "graph.disconnect" : "graph.connect";
         ok = binding->op == CONNECT ? rrs_patch_socket_connect(g, id, socket, other, target) :
            rrs_patch_socket_disconnect(g, id, socket, other, target);
         break;
      case MUTE:
         g_variant_get(args, "(&su&sub)", &id, &socket, &other, &target, &muted);
         link = find_link(g, id, socket, other, target);
         if (!link) {
            return rejected(error, "Unknown graph cable");
         }
         inverse = g_variant_new("(susub)", id, socket, other, target, link->muted);
         undo = "graph.link.mute";
         ok = rrs_patch_link_set_muted(g, id, link->out, other, link->in, muted);
         break;
   }
   if (!ok) {
      if (inverse) {
         g_variant_unref(inverse);
      }
      return rejected(error, "Graph rejected the edit");
   }
   ctx->revision = rrs_patch_revision(g);
   *inverse_id = g_strdup(undo);
   *inverse_args = inverse;
   return TRUE;
}
static const struct {
   const char *id, *description, *signature;
   op_t op;
} specs[] = {
   {"graph.node.add", "Create an empty graph node", "(sdd)", ADD_NODE},
   {"graph.node.remove_empty", "Remove last empty graph node", "(s)", REMOVE_NODE},
   {"graph.node.move", "Move graph node", "(sdd)", MOVE_NODE},
   {"graph.socket.add", "Create numeric typed socket", "(suubs)", ADD_SOCKET},
   {"graph.socket.remove_unused", "Remove last unused socket", "(su)", REMOVE_SOCKET},
   {"graph.socket.label", "Rename socket display label", "(sus)", LABEL_SOCKET},
   {"graph.connect", "Connect typed numeric sockets", "(susu)", CONNECT},
   {"graph.disconnect", "Disconnect last unmuted ordinary cable", "(susu)", DISCONNECT},
   {"graph.link.mute", "Set cable mute state", "(susub)", MUTE}
};
gboolean rrui_patch_actions_register(rrui_actions_t *actions, rrs_patch_graph_t *graph, GError **error) {
   if (!actions || !graph) {
      return rejected(error, "Missing graph or action registry");
   }
   for (guint i = 0; i < G_N_ELEMENTS(specs); ++i) {
      if (rrui_actions_find(actions, specs[i].id)) {
         return rejected(error, "Graph action ID already registered");
      }
   }
   context_t *ctx = g_new0(context_t, 1);
   ctx->graph = graph;
   ctx->revision = rrs_patch_revision(graph);
   ctx->refs = 1;
   for (guint i = 0; i < G_N_ELEMENTS(specs); ++i) {
      binding_t *b = g_new(binding_t, 1);
      b->ctx = ctx;
      b->op = specs[i].op;
      ++ctx->refs;
      rrui_action_desc_t d = {specs[i].id, specs[i].description, specs[i].signature,
         RRUI_ACTION_RECORD | RRUI_ACTION_REVERSIBLE, apply, b, binding_free};
      if (!rrui_actions_register(actions, &d, error)) {
         binding_free(b);
         for (guint j = 0; j < i; ++j) {
            rrui_actions_unregister(actions, specs[j].id);
         }
         if (--ctx->refs == 0) {
            g_free(ctx);
         }
         return FALSE;
      }
   }
   --ctx->refs;
   return TRUE;
}
gboolean rrui_patch_actions_resync(rrui_actions_t *actions) {
   const rrui_action_desc_t *desc = rrui_actions_find(actions, specs[0].id);
   if (!desc || desc->apply != apply) {
      return FALSE;
   }
   binding_t *b = desc->user;
   b->ctx->revision = rrs_patch_revision(b->ctx->graph);
   rrui_actions_invalidate_history(actions);
   return TRUE;
}
