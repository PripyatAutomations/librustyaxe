/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.trunk.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

bool rrui_trunk_label_valid(const char *label) {
   if (!label) return false;
   size_t n = strlen(label);
   if (n >= RRS_PATCH_TRUNK_LABEL_MAX) return false;
   for (size_t i = 0; i < n; i++)
      if ((unsigned char)label[i] < 32 || (unsigned char)label[i] == 127) return false;
   return true;
}
static bool page_exists(const rrs_patch_graph_t *g, uint32_t page) {
   for (size_t i = 0; i < rrs_patch_page_count(g); i++) {
      const rrs_patch_page_t *p = rrs_patch_page_at(g, i);
      if (p && p->id == page) {
         return true;
      }
   }
   return false;
}
bool rrui_trunk_create(rrs_patch_graph_t *g, uint32_t page, double x, double y, char a[RRS_PATCH_NAME_MAX], char b[RRS_PATCH_NAME_MAX]) {
   if (!g || !a || !b || !isfinite(x) || !isfinite(y) || !page_exists(g, page)) {
      return false;
   }
   char left[RRS_PATCH_NAME_MAX], right[RRS_PATCH_NAME_MAX];
   unsigned number;
   for (number = 1; number < 1000000; number++) {
      snprintf(left, sizeof(left), "trunk.%u.A", number);
      snprintf(right, sizeof(right), "trunk.%u.B", number);
      if (!rrs_patch_node_find(g, left) && !rrs_patch_node_find(g, right)) {
         break;
      }
   }
   if (number == 1000000 || !rrs_patch_trunk_add(g, left, x, y, right, x + RRUI_TRUNK_BLOCK_WIDTH + 24., y)) {
      return false;
   }
   /* A and B start on Page 1 in the graph core. Moves to the selected
    * current page cannot fail here: both are fresh and unwired. */
   if (page != 1) {
      if (!rrs_patch_node_set_page(g, left, page) || !rrs_patch_node_set_page(g, right, page)) {
         (void)rrs_patch_node_remove(g, left);
         return false;
      }
   }
   strcpy(a, left);
   strcpy(b, right);
   return true;
}
bool rrui_trunk_compound_page(rrs_patch_graph_t *g,
   uint32_t child,uint32_t parent,double ax,double ay,double bx,double by,
   char outer[RRS_PATCH_NAME_MAX]) {
   if(!g || !outer || child==1 || child==parent ||
      !isfinite(ax)||!isfinite(ay)||!isfinite(bx)||!isfinite(by))
      return false;
   const rrs_patch_page_t *page=rrs_patch_page_find(g,child);
   if(!page || page->compound_parent_page || !rrs_patch_page_find(g,parent))
      return false;
   /* Stage the new paired interface in a full graph copy. Creation and
    * page conversion constitute ONE history operation on success. */
   rrs_patch_graph_t *candidate=rrs_patch_graph_copy(g);
   if(!candidate) return false;
   char a[RRS_PATCH_NAME_MAX],b[RRS_PATCH_NAME_MAX];
   bool ok=rrui_trunk_create(candidate,parent,ax,ay,a,b) &&
           rrs_patch_node_move(candidate,b,bx,by) &&
           rrs_patch_node_set_page(candidate,b,child) &&
           rrs_patch_page_set_compound(candidate,child,parent,a) &&
           rrs_patch_graph_restore(g,candidate);
   if(ok) strcpy(outer,a);
   rrs_patch_graph_free(candidate);
   return ok;
}
bool rrui_trunk_send_to_page(rrs_patch_graph_t *g, const char *id, uint32_t destination) {
   return g && id && rrs_patch_trunk_peer(g, id) && rrs_patch_node_set_page(g, id, destination);
}
bool rrui_trunk_attach_terminal(rrs_patch_graph_t *g, const char *trunk_id, const char *trunk_pin, const char *terminal_id, const char *terminal_pin,
                                uint32_t signal, uint32_t role, bool terminal_is_output, uint32_t terminal_page) {
   if (!g || !trunk_id || !trunk_pin || !terminal_id || !terminal_pin || !signal || !page_exists(g, terminal_page) || !rrs_patch_trunk_peer(g, trunk_id) ||
       rrs_patch_trunk_peer(g, terminal_id)) {
      return false;
   }
   const rrs_patch_node_t *trunk = rrs_patch_node_find(g, trunk_id);
   if (!trunk || trunk->page_id != terminal_page) {
      return false;
   }
   rrs_patch_graph_t *candidate = rrs_patch_graph_copy(g);
   if (!candidate) {
      return false;
   }
   bool ok = true;
   const rrs_patch_node_t *terminal = rrs_patch_node_find(candidate, terminal_id);
   if (!terminal) {
      ok = rrs_patch_node_add(candidate, terminal_id, 0., 0.);
      if (ok && terminal_page != 1) {
         ok = rrs_patch_node_set_page(candidate, terminal_id, terminal_page);
      }
   } else if (terminal->page_id != terminal_page) {
      ok = false;
   }
   if (ok) {
      terminal = rrs_patch_node_find(candidate, terminal_id);
      const rrs_patch_port_t *existing = NULL;
      for (size_t i = 0; terminal && i < terminal->port_count; i++) {
         if (!strcmp(terminal->ports[i].id, terminal_pin)) {
            existing = &terminal->ports[i];
            break;
         }
      }
      if (existing) {
         ok = existing->type == signal && existing->direction == (terminal_is_output ? RRS_PATCH_OUTPUT : RRS_PATCH_INPUT) &&
              (!existing->role || !role || existing->role == role);
      } else {
         ok = rrs_patch_port_add(candidate, terminal_id, terminal_pin, signal, terminal_is_output ? RRS_PATCH_OUTPUT : RRS_PATCH_INPUT);
      }
   }
   if (ok && role) {
      ok = rrs_patch_port_metadata(candidate, terminal_id, terminal_pin, role, "", false, 0., 0.);
   }
   if (ok) {
      ok = terminal_is_output ? rrs_patch_connect(candidate, terminal_id, terminal_pin, trunk_id, trunk_pin)
                              : rrs_patch_connect(candidate, trunk_id, trunk_pin, terminal_id, terminal_pin);
   }
   if (ok) {
      ok = rrs_patch_graph_restore(g, candidate);
   }
   rrs_patch_graph_free(candidate);
   return ok;
}
bool rrui_trunk_detach_terminal(rrs_patch_graph_t *g, const char *trunk_id, const char *trunk_pin, const char *terminal_id, const char *terminal_pin,
                                bool terminal_is_output) {
   if (!g || !rrs_patch_trunk_peer(g, trunk_id)) {
      return false;
   }
   if (terminal_is_output) {
      return rrs_patch_disconnect(g, terminal_id, terminal_pin, trunk_id, trunk_pin);
   }
   return rrs_patch_disconnect(g, trunk_id, trunk_pin, terminal_id, terminal_pin);
}
bool rrui_trunk_block(const rrs_patch_graph_t *g, const char *id, rrui_trunk_block_t *out) {
   if (!g || !id || !out) {
      return false;
   }
   const rrs_patch_node_t *n = rrs_patch_node_find(g, id);
   const char *peer = rrs_patch_trunk_peer(g, id);
   if (!n || !peer || n->port_count > RRS_PATCH_MAX_PORTS) {
      return false;
   }
   const rrs_patch_node_t *other = rrs_patch_node_find(g, peer);
   if (!other || other->port_count != n->port_count) {
      return false;
   }
   rrui_trunk_block_t v = {0};
   strcpy(v.id, id);
   strcpy(v.peer, peer);
   const char *label = rrs_patch_trunk_label(g, id);
   if (label) strcpy(v.label, label);
   v.is_a = rrs_patch_trunk_is_a(g, id);
   v.page_id = n->page_id;
   v.peer_page_id = other->page_id;
   for(size_t i=0;i<rrs_patch_page_count(g);i++) {
      const rrs_patch_page_t *page=rrs_patch_page_at(g,i);
      if(!page || !page->compound_parent_page ||
         strcmp(page->compound_trunk_a,v.is_a?id:peer)) continue;
      v.compound=true;
      v.outside=v.is_a;
      v.compound_page_id=page->id;
      if(*page->title)
         strcpy(v.compound_title,page->title);
      else
         snprintf(v.compound_title,sizeof(v.compound_title),"Page %u",page->id);
      break;
   }
   v.x = n->x;
   v.y = n->y;
   v.width = RRUI_TRUNK_BLOCK_WIDTH;
   v.count = n->port_count;
   /* The final port is the dynamic spare pair. Only the child-side
    * interface may advertise it. Parent pins are all published pins. */
   if (v.compound && v.outside && v.count &&
       n->ports[v.count-1].direction==RRS_PATCH_UNBOUND)
      v.count--;
   size_t visual_rows=v.count?v.count:1;
   v.height=RRUI_TRUNK_HEADER_HEIGHT +
            visual_rows*RRUI_TRUNK_ROW_HEIGHT+RRUI_TRUNK_FOOTER_HEIGHT;
   for (size_t i = 0; i < v.count; i++) {
      const rrs_patch_port_t *p = &n->ports[i];
      rrui_trunk_pin_t *dst = &v.pins[i];
      strcpy(dst->id, p->id);
      if (!rrs_patch_trunk_pin_label(g, id, p->id, dst->label)) {
         return false;
      }
      /* Look up the external sender on the input end of the pair.
       * The circuit's stable ID remains separate from its caption. */
      if (p->direction != RRS_PATCH_UNBOUND) {
         const char *input_end = p->direction == RRS_PATCH_INPUT ? id : peer;
         for (size_t j = 0; j < rrs_patch_link_count(g); j++) {
            const rrs_patch_link_t *link = rrs_patch_link_at(g, j);
            if (!link || strcmp(link->to, input_end) || strcmp(link->in, p->id)) {
               continue;
            }
            const rrs_patch_node_t *sender = rrs_patch_node_find(g, link->from);
            for (size_t k = 0; sender && k < sender->port_count; k++) {
               const rrs_patch_port_t *source = &sender->ports[k];
               if (!strcmp(source->id, link->out)) {
                  char direction[6];
                  memcpy(direction, dst->label, sizeof(direction));
                  snprintf(dst->label, sizeof(dst->label), "%s  %s",
                           source->label[0] ? source->label : source->id, direction);
                  break;
               }
            }
            break;
         }
      }
      dst->type = p->type;
      dst->role = p->role;
      dst->direction = p->direction;
      dst->spare = p->direction == RRS_PATCH_UNBOUND;
      /* Every socket, including the unassigned spare, has an edge
       * endpoint. Pair A parks its spare on the left, B on the right.
       * No connection or hit target should float in the face center. */
      dst->x = p->direction == RRS_PATCH_OUTPUT ? v.width :
               p->direction == RRS_PATCH_INPUT ? 0. : v.is_a ? 0. : v.width;
      dst->y = RRUI_TRUNK_HEADER_HEIGHT + RRUI_TRUNK_ROW_HEIGHT * (i + .5);
   }
   *out = v;
   return true;
}
