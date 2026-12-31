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
/* Every ordinary cable crossing the selection becomes one A/B circuit.
 * No DSP is copied, no port is detached without an equivalent replacement,
 * and restoring the candidate advances the source graph by one revision. */
static bool rrui_trunk_compound_selection_common(rrs_patch_graph_t *g,
   uint32_t source_page,uint32_t destination,const char *title,
   const char *const *ids,size_t count,
   double ax,double ay,uint32_t *page_id,char outer[RRS_PATCH_NAME_MAX],
   char *error,size_t capacity) {
   if(error && capacity) *error=0;
   if(!g || (!destination && (!title || !*title)) ||
      (count && !ids) || count>RRS_PATCH_MAX_NODES || !outer ||
      !isfinite(ax) || !isfinite(ay) || !rrs_patch_page_find(g,source_page) ||
      (destination && (destination==source_page || !rrs_patch_page_find(g,destination))))
      return false;
   /* All selected graph identities must be distinct and belong to one page.
    * Selecting existing compound boundary ends is a separate reparenting
    * operation and must never orphan a nested child definition. */
   for(size_t i=0;i<count;i++) {
      const rrs_patch_node_t *n=rrs_patch_node_find(g,ids[i]);
      if(!n || n->page_id!=source_page) goto bad;
      for(size_t j=0;j<i;j++) if(!strcmp(ids[i],ids[j])) goto bad;
      for(size_t j=0;j<rrs_patch_page_count(g);j++) {
         const rrs_patch_page_t *p=rrs_patch_page_at(g,j);
         if(!p || !p->compound_parent_page) continue;
         const char *other=rrs_patch_trunk_peer(g,p->compound_trunk_a);
         /* Moving a nested compound's A end reparents that child. The
          * B end is the current page's own interface and stays in place. */
         if(other && !strcmp(ids[i],other)) goto bad;
         if(!strcmp(ids[i],p->compound_trunk_a) &&
            p->compound_parent_page!=source_page) goto bad;
      }
   }
   size_t n_cross=0;
   rrs_patch_link_t crossing[RRS_PATCH_MAX_LINKS>0?RRS_PATCH_MAX_LINKS:1];
   for(size_t i=0;i<rrs_patch_link_count(g);i++) {
      const rrs_patch_link_t *w=rrs_patch_link_at(g,i);
      if(!w) goto bad;
      bool from=false,to=false;
      for(size_t k=0;k<count;k++) {
         if(!strcmp(ids[k],w->from)) from=true;
         if(!strcmp(ids[k],w->to)) to=true;
      }
      if(from!=to) {
         if(n_cross>=RRS_PATCH_MAX_PORTS-1) goto bad;
         crossing[n_cross++]=*w;
      }
   }
   rrs_patch_graph_t *staged=rrs_patch_graph_copy(g);
   if(!staged) goto bad;
   uint32_t child=destination;
   char a[RRS_PATCH_NAME_MAX],b[RRS_PATCH_NAME_MAX];
   bool ok=(destination!=0 || rrs_patch_page_add(staged,title,"",&child)) &&
           rrui_trunk_create(staged,source_page,ax,ay,a,b);
   for(size_t i=0;ok && i<n_cross;i++) {
      const rrs_patch_link_t *w=&crossing[i];
      ok=rrs_patch_disconnect(staged,w->from,w->out,w->to,w->in);
   }
   const char *blocking=NULL;
   if(ok && count) ok=rrs_patch_nodes_set_page_many(staged,ids,count,child,&blocking);
   if(ok) ok=rrs_patch_node_set_page(staged,b,child);
   /* Reparent nested compound instances whose outer A symbol was moved.
    * Their existing child pages, B interfaces and wires stay untouched. */
   for(size_t i=0;ok && i<rrs_patch_page_count(staged);i++) {
      const rrs_patch_page_t *p=rrs_patch_page_at(staged,i);
      if(!p || !p->compound_parent_page || p->compound_parent_page!=source_page)
         continue;
      const rrs_patch_node_t *a_node=rrs_patch_node_find(staged,p->compound_trunk_a);
      if(a_node && a_node->page_id==child)
         ok=rrs_patch_page_set_compound(staged,p->id,child,p->compound_trunk_a);
   }
   for(size_t i=0;ok && i<n_cross;i++) {
      const rrs_patch_link_t *w=&crossing[i];
      bool inside_sender=false;
      for(size_t j=0;j<count;j++)
         if(!strcmp(ids[j],w->from)) {inside_sender=true;break;}
      char pin[RRS_PATCH_NAME_MAX];
      snprintf(pin,sizeof(pin),"P%zu",i+1);
      const char *send_trunk=inside_sender?b:a;
      const char *recv_trunk=inside_sender?a:b;
      ok=rrs_patch_connect(staged,w->from,w->out,send_trunk,pin) &&
         rrs_patch_connect(staged,recv_trunk,pin,w->to,w->in);
      if(ok && w->muted)
         ok=rrs_patch_link_set_muted(staged,w->from,w->out,send_trunk,pin,true) &&
            rrs_patch_link_set_muted(staged,recv_trunk,pin,w->to,w->in,true);
   }
   if(ok) ok=rrs_patch_page_set_compound(staged,child,source_page,a);
   if(ok) ok=rrs_patch_graph_restore(g,staged);
   rrs_patch_graph_free(staged);
   if(!ok) goto bad;
   if(page_id) *page_id=child;
   strcpy(outer,a);
   return true;
bad:
   if(error && capacity)
      snprintf(error,capacity,"compound: invalid selection, interface or capacity");
   return false;
}
bool rrui_trunk_compound_selection(rrs_patch_graph_t *g,
   uint32_t source,const char *title,const char *const *selected,size_t count,
   double x,double y,uint32_t *new_page,char outer[RRS_PATCH_NAME_MAX],
   char *error,size_t capacity) {
   return rrui_trunk_compound_selection_common(g,source,0,title,selected,count,
                   x,y,new_page,outer,error,capacity);
}
bool rrui_trunk_compound_into_page(rrs_patch_graph_t *g,
   uint32_t source,uint32_t child,const char *const *selected,size_t count,
   double x,double y,char outer[RRS_PATCH_NAME_MAX],
   char *error,size_t capacity) {
   return rrui_trunk_compound_selection_common(g,source,child,NULL,selected,count,
                   x,y,NULL,outer,error,capacity);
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
bool rrui_trunk_uncompound_page(rrs_patch_graph_t *g,
   uint32_t child,char *error,size_t capacity) {
   if(error && capacity) *error=0;
   const rrs_patch_page_t *page=g?rrs_patch_page_find(g,child):NULL;
   if(!page || !page->compound_parent_page) return false;
   char a[RRS_PATCH_NAME_MAX],b[RRS_PATCH_NAME_MAX];
   snprintf(a,sizeof(a),"%s",page->compound_trunk_a);
   const char *peer=rrs_patch_trunk_peer(g,a);
   if(!peer) return false;
   snprintf(b,sizeof(b),"%s",peer);
   /* No implicit disconnection. Wired ports must first be managed by the
    * host using its user-reviewed dependency inventory. */
   for(size_t i=0;i<rrs_patch_link_count(g);i++) {
      const rrs_patch_link_t *wire=rrs_patch_link_at(g,i);
      if(wire && (!strcmp(wire->from,a) || !strcmp(wire->to,a) ||
                  !strcmp(wire->from,b) || !strcmp(wire->to,b))) {
         if(error && capacity)
            snprintf(error,capacity,"IC interface has connected wires");
         return false;
      }
   }
   rrs_patch_graph_t *draft=rrs_patch_graph_copy(g);
   if(!draft) return false;
   bool ok=rrs_patch_page_set_compound(draft,child,0,NULL) &&
      rrs_patch_node_remove(draft,a) &&
      rrs_patch_graph_restore(g,draft);
   if(!ok && error && capacity)
      snprintf(error,capacity,"IC interface could not be removed safely");
   rrs_patch_graph_free(draft);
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
   /* IC public pins are instantiated from INSIDE only. An already
    * assigned outside socket may be connected normally. */
   rrui_trunk_block_t face={0};
   if(rrui_trunk_block(g,trunk_id,&face) && face.compound && face.outside)
      for(size_t i=0;i<trunk->port_count;i++)
         if(!strcmp(trunk->ports[i].id,trunk_pin) &&
            trunk->ports[i].direction==RRS_PATCH_UNBOUND)
            return false;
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
      v.compound_shape=page->compound_shape;
      if(v.outside) {
         v.face_control_count=page->compound_control_count;
         memcpy(v.face_controls,page->compound_controls,
                v.face_control_count*sizeof(v.face_controls[0]));
      }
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
   if(v.compound && v.outside)
      for(size_t i=0;i<v.face_control_count;i++) {
         double bottom=v.face_controls[i].y+25.;
         if(bottom>v.height) v.height=bottom;
      }
   for (size_t i = 0; i < v.count; i++) {
      const rrs_patch_port_t *p = &n->ports[i];
      rrui_trunk_pin_t *dst = &v.pins[i];
      strcpy(dst->id, p->id);
      if (!rrs_patch_trunk_pin_label(g, id, p->id, dst->label)) {
         return false;
      }
      /* Each trunk row represents a distinct stable circuit Pn.
       * Display its terminal at the OTHER face of the pair, never just
       * the repeated local O0/I0 ordinal. For a fanout, multiple rows
       * can legitimately name the same source pin; Pn remains the
       * distinct circuit identity and the destination face shows its
       * independently selected L/R input. */
      if (!v.compound && p->direction != RRS_PATCH_UNBOUND) {
         const bool far_is_input = p->direction == RRS_PATCH_OUTPUT;
         const char *far_node = peer;
         for (size_t j = 0; j < rrs_patch_link_count(g); j++) {
            const rrs_patch_link_t *link = rrs_patch_link_at(g, j);
            if (!link) continue;
            const bool matches = far_is_input ?
               !strcmp(link->to, far_node) && !strcmp(link->in, p->id) :
               !strcmp(link->from, far_node) && !strcmp(link->out, p->id);
            if (!matches) continue;
            const char *terminal = far_is_input ? link->from : link->to;
            const char *socket = far_is_input ? link->out : link->in;
            /* A fully qualified endpoint is sufficient to follow the
             * wire across pages without inventing any graph connection. */
            if (*terminal && *socket) {
               /* The endpoint caption is intentionally smaller than the
                * two stable graph identifiers combined. Preserve the
                * socket name, then use the remaining space for the node
                * identifier; dynamic precisions keep -Wformat-truncation
                * useful instead of hiding it with a cast or larger buffer. */
               const size_t label_payload = sizeof(dst->label) - 2;
               size_t socket_len = strlen(socket);
               if (socket_len > label_payload) socket_len = label_payload;
               const size_t terminal_len = label_payload - socket_len;
               snprintf(dst->label, sizeof(dst->label), "%.*s:%.*s",
                        (int)terminal_len, terminal,
                        (int)socket_len, socket);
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
