/* SPDX-License-Identifier: MIT */
#include "patchbay.h"
#include "signal.gate.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
/* Face local coordinates are shared with the trunk/IC renderer. */
#define RR_PATCH_FACE_WIDTH 240.
#define RR_PATCH_FACE_MAX_Y 2048.
struct rrs_patch_graph {
   size_t nodes, links;
   size_t page_count;
   uint32_t next_page_id;
   rrs_patch_page_t pages[RRS_PATCH_MAX_PAGES];
   uint64_t revision;
   uint64_t next_wire_id;
   rrs_patch_node_t node[RRS_PATCH_MAX_NODES];
   char peer[RRS_PATCH_MAX_NODES][RRS_PATCH_NAME_MAX];
   rrs_patch_link_t link[RRS_PATCH_MAX_LINKS];
};
static bool name_ok(const char *s) {
   if (!s || !*s) {
      return false;
   }
   size_t i = 0;
   while (s[i] && i < RRS_PATCH_NAME_MAX) {
      unsigned char ch = (unsigned char)s[i++];
      if (ch < 33 || ch == 127) {
         return false;
      }
   }
   return i < RRS_PATCH_NAME_MAX;
}
static size_t node_index(const rrs_patch_graph_t *g, const char *id) {
   if (!g || !id) {
      return SIZE_MAX;
   }
   for (size_t i = 0; i < g->nodes; i++) {
      if (!strcmp(g->node[i].id, id)) {
         return i;
      }
   }
   return SIZE_MAX;
}
static size_t port_index(const rrs_patch_node_t *n, const char *id) {
   if (!n || !id) {
      return SIZE_MAX;
   }
   for (size_t i = 0; i < n->port_count; i++) {
      if (!strcmp(n->ports[i].id, id)) {
         return i;
      }
   }
   return SIZE_MAX;
}
rrs_patch_graph_t *rrs_patch_graph_new(void) {
   rrs_patch_graph_t *g = calloc(1, sizeof(rrs_patch_graph_t));
   if (g) {
      g->page_count = 1;
      g->pages[0].id = 1;
      g->next_page_id = 2;
      g->next_wire_id = 1;
   }
   return g;
}
void rrs_patch_graph_free(rrs_patch_graph_t *g) {
   free(g);
}
rrs_patch_graph_t *rrs_patch_graph_copy(const rrs_patch_graph_t *g) {
   if (!g) {
      return NULL;
   }
   rrs_patch_graph_t *copy = malloc(sizeof(*copy));
   if (copy) {
      memcpy(copy, g, sizeof(*copy));
   }
   return copy;
}
bool rrs_patch_graph_restore(rrs_patch_graph_t *destination, const rrs_patch_graph_t *snapshot) {
   if (!destination || !snapshot || destination == snapshot) {
      return false;
   }
   uint64_t next = destination->revision + 1;
   memcpy(destination, snapshot, sizeof(*destination));
   destination->revision = next;
   return true;
}
uint64_t rrs_patch_revision(const rrs_patch_graph_t *g) {
   return g ? g->revision : 0;
}
size_t rrs_patch_node_count(const rrs_patch_graph_t *g) {
   return g ? g->nodes : 0;
}
size_t rrs_patch_link_count(const rrs_patch_graph_t *g) {
   return g ? g->links : 0;
}
const rrs_patch_node_t *rrs_patch_node_at(const rrs_patch_graph_t *g, size_t i) {
   return g && i < g->nodes ? &g->node[i] : NULL;
}
const rrs_patch_link_t *rrs_patch_link_at(const rrs_patch_graph_t *g, size_t i) {
   return g && i < g->links ? &g->link[i] : NULL;
}
const rrs_patch_node_t *rrs_patch_node_find(const rrs_patch_graph_t *g, const char *id) {
   size_t i = node_index(g, id);
   return i != SIZE_MAX ? &g->node[i] : NULL;
}
bool rrs_patch_node_add(rrs_patch_graph_t *g, const char *id, double x, double y) {
   if (!g || !name_ok(id) || !isfinite(x) || !isfinite(y) || g->nodes == RRS_PATCH_MAX_NODES || node_index(g, id) != SIZE_MAX) {
      return false;
   }
   rrs_patch_node_t *n = &g->node[g->nodes++];
   *n = (rrs_patch_node_t){.x = x, .y = y, .page_id = 1};
   g->peer[g->nodes - 1][0] = '\0';
   strcpy(n->id, id);
   g->revision++;
   return true;
}
static size_t peer_index(const rrs_patch_graph_t *g, size_t i) {
   return i < g->nodes && g->peer[i][0] ? node_index(g, g->peer[i]) : SIZE_MAX;
}
const char *rrs_patch_trunk_peer(const rrs_patch_graph_t *g, const char *id) {
   size_t i = node_index(g, id);
   return i != SIZE_MAX && g->peer[i][0] ? g->peer[i] : NULL;
}
bool rrs_patch_trunk_is_a(const rrs_patch_graph_t *g, const char *id) {
   size_t i = node_index(g, id);
   return i != SIZE_MAX && peer_index(g, i) != SIZE_MAX && i < peer_index(g, i);
}
/* Pair metadata lives in both endpoint snapshots, never on the physical
 * inter-page cable; editing either end updates both and bumps revision. */
const char *rrs_patch_trunk_label(const rrs_patch_graph_t *g, const char *id) {
   size_t i = node_index(g, id);
   return i != SIZE_MAX && peer_index(g, i) != SIZE_MAX ? g->node[i].trunk_label : NULL;
}
bool rrs_patch_trunk_set_label(rrs_patch_graph_t *g, const char *id, const char *label) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || !label) return false;
   size_t j = peer_index(g, i);
   if (j == SIZE_MAX) return false;
   size_t len = strlen(label);
   if (len >= RRS_PATCH_TRUNK_LABEL_MAX) return false;
   for (size_t k = 0; k < len; k++)
      if ((unsigned char)label[k] < 32 || (unsigned char)label[k] == 127) return false;
   if (!strcmp(g->node[i].trunk_label, label) && !strcmp(g->node[j].trunk_label, label)) return true;
   strcpy(g->node[i].trunk_label, label);
   strcpy(g->node[j].trunk_label, label);
   g->revision++;
   return true;
}
bool rrs_patch_trunk_pin_label(const rrs_patch_graph_t *g, const char *id, const char *pin, char label[6]) {
   size_t i = node_index(g, id);
   if (!label || i == SIZE_MAX || !pin || peer_index(g, i) == SIZE_MAX) {
      return false;
   }
   size_t p = port_index(&g->node[i], pin);
   if (p == SIZE_MAX) {
      return false;
   }
   rrs_patch_direction_t dir = g->node[i].ports[p].direction;
   if (dir == RRS_PATCH_UNBOUND) {
      strcpy(label, "SPARE");
      return true;
   }
   /* Trunk A is the first created endpoint; B is its paired successor. */
   bool local_a = i < peer_index(g, i);
   strcpy(label, (dir == RRS_PATCH_INPUT) == local_a ? "A>B" : "B>A");
   return true;
}
static void trunk_append(rrs_patch_node_t *a, rrs_patch_node_t *b) {
   rrs_patch_port_t p = {.direction = RRS_PATCH_UNBOUND};
   for (unsigned i = 1; i <= RRS_PATCH_MAX_PORTS; i++) {
      snprintf(p.id, sizeof(p.id), "P%u", i);
      if (port_index(a, p.id) == SIZE_MAX) {
         break;
      }
   }
   a->ports[a->port_count++] = p;
   b->ports[b->port_count++] = p;
}
bool rrs_patch_trunk_add(rrs_patch_graph_t *g, const char *a, double ax, double ay, const char *b, double bx, double by) {
   if (!g || !name_ok(a) || !name_ok(b) || !strcmp(a, b) || !isfinite(ax) || !isfinite(ay) || !isfinite(bx) || !isfinite(by) ||
       g->nodes > RRS_PATCH_MAX_NODES - 2 || node_index(g, a) != SIZE_MAX || node_index(g, b) != SIZE_MAX) {
      return false;
   }
   uint64_t revision = g->revision;
   size_t ai = g->nodes, bi = ai + 1;
   /* All failure conditions of node_add have been checked above. */
   rrs_patch_node_add(g, a, ax, ay);
   rrs_patch_node_add(g, b, bx, by);
   strcpy(g->peer[ai], b);
   strcpy(g->peer[bi], a);
   trunk_append(&g->node[ai], &g->node[bi]);
   g->revision = revision + 1;
   return true;
}
static bool port_connected(const rrs_patch_graph_t *g, const char *id, const char *port) {
   for (size_t i = 0; i < g->links; i++) {
      const rrs_patch_link_t *w = &g->link[i];
      if ((!strcmp(w->from, id) && !strcmp(w->out, port)) || (!strcmp(w->to, id) && !strcmp(w->in, port))) {
         return true;
      }
   }
   return false;
}
/* Preserve active circuit IDs and retain exactly one wholly unused pair. */
static void trunk_refresh(rrs_patch_graph_t *g) {
   for (size_t i = 0; i < g->nodes; i++) {
      size_t j = peer_index(g, i);
      if (j == SIZE_MAX || j < i) {
         continue;
      }
      rrs_patch_node_t *a = &g->node[i], *b = &g->node[j];
      bool spare = false;
      for (size_t p = 0; p < a->port_count;) {
         if (port_connected(g, a->id, a->ports[p].id) || port_connected(g, b->id, b->ports[p].id)) {
            p++;
            continue;
         }
         if (!spare) {
            a->ports[p].type = b->ports[p].type = 0;
            a->ports[p].role = b->ports[p].role = 0;
            a->ports[p].direction = b->ports[p].direction = RRS_PATCH_UNBOUND;
            spare = true;
            p++;
            continue;
         }
         memmove(&a->ports[p], &a->ports[p + 1], (a->port_count - p - 1) * sizeof(a->ports[0]));
         memmove(&b->ports[p], &b->ports[p + 1], (b->port_count - p - 1) * sizeof(b->ports[0]));
         a->port_count--;
         b->port_count--;
      }
      if (!spare && a->port_count < RRS_PATCH_MAX_PORTS) {
         trunk_append(a, b);
      }
   }
}
/* Stable pages are part of the graph snapshot and travel with undo/redo.
 * A trunk pair is a semantic link, not a drawn physical cable. */
static size_t page_index(const rrs_patch_graph_t *g, uint32_t id) {
   if (!g) {
      return SIZE_MAX;
   }
   for (size_t i = 0; i < g->page_count; i++) {
      if (g->pages[i].id == id) {
         return i;
      }
   }
   return SIZE_MAX;
}
static bool page_text_ok(const char *s, size_t capacity) {
   if (!s || strlen(s) >= capacity) {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
      if (*p < 32 || *p == 127) {
         return false;
      }
   }
   return true;
}
size_t rrs_patch_page_count(const rrs_patch_graph_t *g) {
   return g ? g->page_count : 0;
}
const rrs_patch_page_t *rrs_patch_page_at(const rrs_patch_graph_t *g, size_t i) {
   return g && i < g->page_count ? &g->pages[i] : NULL;
}
const rrs_patch_page_t *rrs_patch_page_find(const rrs_patch_graph_t *g,uint32_t id) {
   size_t i=page_index(g,id);
   return i==SIZE_MAX?NULL:&g->pages[i];
}
/* A logical compound preserves its original child page and every existing
 * block/port/wire. Only a paired trunk's presentation is specialized. */
bool rrs_patch_page_set_compound(rrs_patch_graph_t *g,
   uint32_t child,uint32_t parent,const char *trunk_a) {
   size_t ci=page_index(g,child);
   if (ci==SIZE_MAX || child==1) return false;
   if (!parent) {
      if (trunk_a && *trunk_a) return false;
      if (!g->pages[ci].compound_parent_page) return true;
      g->pages[ci].compound_parent_page=0;
      g->pages[ci].compound_trunk_a[0]=0;
      /* The IC faceplate is no longer part of a normal page. Do not
       * resurrect hidden knobs/labels if this page is converted again. */
      g->pages[ci].compound_shape=0;
      memset(g->pages[ci].compound_controls,0,
         sizeof(g->pages[ci].compound_controls));
      g->pages[ci].compound_control_count=0;
      g->revision++;
      return true;
   }
   if(parent==child || page_index(g,parent)==SIZE_MAX ||
      !trunk_a || !*trunk_a || strlen(trunk_a)>=RRS_PATCH_NAME_MAX) return false;
   size_t ai=node_index(g,trunk_a);
   size_t bi=ai==SIZE_MAX?SIZE_MAX:peer_index(g,ai);
   if(ai==SIZE_MAX || bi==SIZE_MAX || ai>=bi ||
      g->node[ai].page_id!=parent || g->node[bi].page_id!=child)
      return false;
   /* The child cannot become an ancestor of itself, even when nested. */
   uint32_t ancestor=parent;
   for(size_t depth=0;ancestor && depth<g->page_count;depth++) {
      if(ancestor==child) return false;
      const rrs_patch_page_t *p=rrs_patch_page_find(g,ancestor);
      if(!p) return false;
      ancestor=p->compound_parent_page;
   }
   if(ancestor) return false;
   for(size_t i=0;i<g->page_count;i++)
      if(i!=ci && g->pages[i].compound_parent_page &&
         !strcmp(g->pages[i].compound_trunk_a,trunk_a)) return false;
   rrs_patch_page_t *p=&g->pages[ci];
   if(p->compound_parent_page==parent && !strcmp(p->compound_trunk_a,trunk_a))
      return true;
   p->compound_parent_page=parent;
   strcpy(p->compound_trunk_a,trunk_a);
   g->revision++;
   return true;
}
bool rrs_patch_page_compound_shape_set(rrs_patch_graph_t *g,
   uint32_t id,uint32_t shape) {
   size_t i=page_index(g,id);
   /* Shape catalog matches the shared silhouette renderer, not GTK types. */
   if(i==SIZE_MAX || !g->pages[i].compound_parent_page || shape>11u)
      return false;
   if(g->pages[i].compound_shape==shape) return true;
   g->pages[i].compound_shape=shape;
   g->revision++;
   return true;
}
bool rrs_patch_page_compound_control_put(rrs_patch_graph_t *g,
   uint32_t id,const rrs_patch_compound_face_control_t *v) {
   size_t i=page_index(g,id);
   if(i==SIZE_MAX || !g->pages[i].compound_parent_page || !v ||
      !name_ok(v->id) || !page_text_ok(v->label,sizeof(v->label)) ||
      v->kind>RRS_PATCH_FACE_TEXT || !isfinite(v->x) || !isfinite(v->y) ||
      v->x<20. || v->x>RR_PATCH_FACE_WIDTH-20. ||
      v->y<90. || v->y>RR_PATCH_FACE_MAX_Y) return false;
   rrs_patch_page_t *page=&g->pages[i];
   unsigned index=0;
   while(index<page->compound_control_count &&
         strcmp(page->compound_controls[index].id,v->id)) index++;
   if(index==page->compound_control_count) {
      if(index>=RRS_PATCH_COMPOUND_MAX_CONTROLS) return false;
      page->compound_control_count++;
   }
   if(!memcmp(&page->compound_controls[index],v,sizeof(*v))) return true;
   page->compound_controls[index]=*v;
   g->revision++;
   return true;
}
bool rrs_patch_page_compound_control_remove(rrs_patch_graph_t *g,
   uint32_t id,const char *control_id) {
   size_t i=page_index(g,id);
   if(i==SIZE_MAX || !control_id) return false;
   rrs_patch_page_t *page=&g->pages[i];
   unsigned k=0;
   while(k<page->compound_control_count &&
         strcmp(page->compound_controls[k].id,control_id)) k++;
   if(k==page->compound_control_count) return false;
   memmove(&page->compound_controls[k],&page->compound_controls[k+1],
      (page->compound_control_count-k-1)*sizeof(page->compound_controls[0]));
   memset(&page->compound_controls[--page->compound_control_count],0,
      sizeof(page->compound_controls[0]));
   g->revision++;
   return true;
}
bool rrs_patch_page_ensure_id(rrs_patch_graph_t *g,uint32_t id,
   const char *title,const char *description) {
   if(!g || !id || id==UINT32_MAX ||
      !page_text_ok(title,RRS_PATCH_PAGE_TITLE_MAX) ||
      !page_text_ok(description,RRS_PATCH_PAGE_DESCRIPTION_MAX))
      return false;
   size_t existing=page_index(g,id);
   if(existing!=SIZE_MAX) {
      rrs_patch_page_t *p=&g->pages[existing];
      if(!strcmp(p->title,title) && !strcmp(p->description,description))
         return true;
      strcpy(p->title,title);
      strcpy(p->description,description);
   } else {
      if(g->page_count>=RRS_PATCH_MAX_PAGES) return false;
      rrs_patch_page_t *p=&g->pages[g->page_count++];
      *p=(rrs_patch_page_t){.id=id};
      strcpy(p->title,title);
      strcpy(p->description,description);
   }
   if(g->next_page_id<=id) g->next_page_id=id+1;
   g->revision++;
   return true;
}
bool rrs_patch_page_add(rrs_patch_graph_t *g, const char *title, const char *description, uint32_t *id) {
   if (!g || g->page_count >= RRS_PATCH_MAX_PAGES || !g->next_page_id || !page_text_ok(title, RRS_PATCH_PAGE_TITLE_MAX) ||
       !page_text_ok(description, RRS_PATCH_PAGE_DESCRIPTION_MAX)) {
      return false;
   }
   rrs_patch_page_t *page = &g->pages[g->page_count++];
   *page = (rrs_patch_page_t){.id = g->next_page_id++};
   strcpy(page->title, title);
   strcpy(page->description, description);
   if (id) {
      *id = page->id;
   }
   g->revision++;
   return true;
}
bool rrs_patch_page_update(rrs_patch_graph_t *g, uint32_t id, const char *title, const char *description) {
   size_t i = page_index(g, id);
   if (i == SIZE_MAX || !page_text_ok(title, RRS_PATCH_PAGE_TITLE_MAX) || !page_text_ok(description, RRS_PATCH_PAGE_DESCRIPTION_MAX)) {
      return false;
   }
   strcpy(g->pages[i].title, title);
   strcpy(g->pages[i].description, description);
   g->revision++;
   return true;
}
bool rrs_patch_nodes_set_page_many(rrs_patch_graph_t *g, const char *const *ids, size_t count, uint32_t page, const char **blocking_node) {
   if (blocking_node) {
      *blocking_node = NULL;
   }
   if (!g || !ids || !count || count > RRS_PATCH_MAX_NODES || page_index(g, page) == SIZE_MAX) {
      return false;
   }
   bool moving[RRS_PATCH_MAX_NODES] = {0};
   for (size_t k = 0; k < count; k++) {
      size_t n = node_index(g, ids[k]);
      if (n == SIZE_MAX || moving[n]) {
         return false;
      }
      moving[n] = true;
   }
   /* An inside B interface is fixed to its child page. Moving a nested
    * parent A is legal only if its child can be reparented atomically and
    * no cycle is introduced. */
   for(size_t j=0;j<g->page_count;j++) {
      const rrs_patch_page_t *compound=&g->pages[j];
      if(!compound->compound_parent_page) continue;
      size_t a=node_index(g,compound->compound_trunk_a);
      size_t b=peer_index(g,a);
      if(a==SIZE_MAX || b==SIZE_MAX || moving[b]) return false;
      if(!moving[a]) continue;
      uint32_t ancestor=page;
      for(size_t depth=0;ancestor && depth<g->page_count;depth++) {
         if(ancestor==compound->id) return false;
         size_t p=page_index(g,ancestor);
         if(p==SIZE_MAX) return false;
         ancestor=g->pages[p].compound_parent_page;
      }
      if(ancestor) return false;
   }
   for (size_t k = 0; k < g->links; k++) {
      const rrs_patch_link_t *w = &g->link[k];
      size_t a = node_index(g, w->from), b = node_index(g, w->to);
      if (a == SIZE_MAX || b == SIZE_MAX) {
         return false;
      }
      uint32_t pa = moving[a] ? page : g->node[a].page_id;
      uint32_t pb = moving[b] ? page : g->node[b].page_id;
      if (pa != pb) {
         if (blocking_node) {
            *blocking_node = moving[a] ? g->node[b].id : g->node[a].id;
         }
         return false;
      }
   }
   bool changed = false;
   for (size_t i = 0; i < g->nodes; i++) {
      if (moving[i] && g->node[i].page_id != page) {
         g->node[i].page_id = page;
         changed = true;
      }
   }
   for(size_t j=0;j<g->page_count;j++) {
      rrs_patch_page_t *compound=&g->pages[j];
      if(!compound->compound_parent_page) continue;
      size_t a=node_index(g,compound->compound_trunk_a);
      if(a!=SIZE_MAX && moving[a] && compound->compound_parent_page!=page) {
         compound->compound_parent_page=page;
         changed=true;
      }
   }
   if (changed) {
      g->revision++;
   }
   return true;
}
bool rrs_patch_node_set_page(rrs_patch_graph_t *g, const char *id, uint32_t page) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || page_index(g, page) == SIZE_MAX) {
      return false;
   }
   if (g->node[i].page_id == page) {
      return true;
   }
   /* A compound interface is part of its page contract. Move it only
    * after explicitly converting the page back to an ordinary page. */
   for(size_t k=0;k<g->page_count;k++) {
      const rrs_patch_page_t *p=&g->pages[k];
      if(p->compound_parent_page &&
         (!strcmp(p->compound_trunk_a,id) ||
          !strcmp(g->peer[i],p->compound_trunk_a)))
         return false;
   }
   /* A connected endpoint cannot be moved away from its wired peer.
    * Moving a trunk end is legal when its local cables are disconnected. */
   for (size_t j = 0; j < g->links; j++) {
      rrs_patch_link_t *w = &g->link[j];
      if (!strcmp(w->from, id)) {
         size_t other = node_index(g, w->to);
         if (other == SIZE_MAX || g->node[other].page_id != page) {
            return false;
         }
      }
      if (!strcmp(w->to, id)) {
         size_t other = node_index(g, w->from);
         if (other == SIZE_MAX || g->node[other].page_id != page) {
            return false;
         }
      }
   }
   g->node[i].page_id = page;
   g->revision++;
   return true;
}
bool rrs_patch_page_remove(rrs_patch_graph_t *g, uint32_t id) {
   size_t p = page_index(g, id);
   if (p == SIZE_MAX || id == 1) {
      return false;
   }
   /* Never orphan child compounds or an active page interface. */
   if(g->pages[p].compound_parent_page) return false;
   for(size_t j=0;j<g->page_count;j++)
      if(g->pages[j].compound_parent_page==id) return false;
   /* Verify ALL projected cables before changing a single node/page. */
   for (size_t j = 0; j < g->links; j++) {
      const rrs_patch_link_t *w = &g->link[j];
      size_t a = node_index(g, w->from), b = node_index(g, w->to);
      if (a == SIZE_MAX || b == SIZE_MAX) {
         return false;
      }
      uint32_t pa = g->node[a].page_id == id ? 1 : g->node[a].page_id;
      uint32_t pb = g->node[b].page_id == id ? 1 : g->node[b].page_id;
      if (pa != pb) {
         return false;
      }
   }
   for (size_t i = 0; i < g->nodes; i++) {
      if (g->node[i].page_id == id) {
         g->node[i].page_id = 1;
      }
   }
   memmove(&g->pages[p], &g->pages[p + 1], (g->page_count - p - 1) * sizeof(g->pages[0]));
   g->page_count--;
   g->revision++;
   return true;
}
bool rrs_patch_node_move(rrs_patch_graph_t *g, const char *id, double x, double y) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || !isfinite(x) || !isfinite(y)) {
      return false;
   }
   g->node[i].x = x;
   g->node[i].y = y;
   g->revision++;
   return true;
}
const rrs_patch_link_t *rrs_patch_link_find_id(const rrs_patch_graph_t *g, uint64_t wire_id) {
   if (!g || !wire_id) return NULL;
   for (size_t i = 0; i < g->links; i++)
      if (g->link[i].wire_id == wire_id)
         return &g->link[i];
   return NULL;
}
bool rrs_patch_link_disconnect_id(rrs_patch_graph_t *g, uint64_t wire_id) {
   if (!g || !wire_id) return false;
   for (size_t i = 0; i < g->links; i++) {
      if (g->link[i].wire_id != wire_id) continue;
      memmove(&g->link[i], &g->link[i + 1], (g->links - i - 1) * sizeof(g->link[0]));
      g->links--;
      trunk_refresh(g);
      g->revision++;
      return true;
   }
   return false;
}
bool rrs_patch_link_set_muted_id(rrs_patch_graph_t *g, uint64_t wire_id, bool muted) {
   if (!g || !wire_id) return false;
   for (size_t i = 0; i < g->links; i++) {
      rrs_patch_link_t *wire = &g->link[i];
      if (wire->wire_id != wire_id) continue;
      if (wire->muted != muted) {
         wire->muted = muted;
         g->revision++;
      }
      return true;
   }
   return false;
}
static bool link_has(const rrs_patch_link_t *w, const char *from, const char *out, const char *to, const char *in) {
   return !strcmp(w->from, from) && !strcmp(w->out, out) && !strcmp(w->to, to) && !strcmp(w->in, in);
}
bool rrs_patch_disconnect(rrs_patch_graph_t *g, const char *from, const char *out, const char *to, const char *in) {
   if (!g || !from || !out || !to || !in) {
      return false;
   }
   for (size_t i = 0; i < g->links; i++) {
      if (!link_has(&g->link[i], from, out, to, in)) {
         continue;
      }
      memmove(&g->link[i], &g->link[i + 1], (g->links - i - 1) * sizeof(g->link[0]));
      g->links--;
      trunk_refresh(g);
      g->revision++;
      return true;
   }
   return false;
}
bool rrs_patch_link_set_muted(rrs_patch_graph_t *g, const char *from, const char *out, const char *to, const char *in, bool muted) {
   if (!g || !from || !out || !to || !in) {
      return false;
   }
   for (size_t i = 0; i < g->links; i++) {
      rrs_patch_link_t *w = &g->link[i];
      if (!strcmp(w->from, from) && !strcmp(w->out, out) && !strcmp(w->to, to) && !strcmp(w->in, in)) {
         if (w->muted != muted) {
            w->muted = muted;
            g->revision++;
         }
         return true;
      }
   }
   return false;
}
static void node_remove_at(rrs_patch_graph_t *g, size_t i) {
   const char *id = g->node[i].id;
   size_t keep = 0;
   for (size_t j = 0; j < g->links; j++) {
      if (strcmp(g->link[j].from, id) && strcmp(g->link[j].to, id)) {
         g->link[keep++] = g->link[j];
      }
   }
   g->links = keep;
   memmove(&g->node[i], &g->node[i + 1], (g->nodes - i - 1) * sizeof(g->node[0]));
   memmove(&g->peer[i], &g->peer[i + 1], (g->nodes - i - 1) * sizeof(g->peer[0]));
   g->nodes--;
}
bool rrs_patch_node_remove(rrs_patch_graph_t *g, const char *id) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX) {
      return false;
   }
   size_t j = peer_index(g, i);
   /* Preserve an active compound's only public interface. Users must
    * unconvert the page first, never silently orphan its pins. */
   for(size_t k=0;k<g->page_count;k++) {
      const rrs_patch_page_t *p=&g->pages[k];
      if(p->compound_parent_page &&
         (!strcmp(p->compound_trunk_a,g->node[i].id) ||
          (j!=SIZE_MAX && !strcmp(p->compound_trunk_a,g->node[j].id))))
         return false;
   }
   if (j != SIZE_MAX) {
      /* Remove the higher index first so the lower remains valid. */
      if (i > j) {
         size_t swap = i;
         i = j;
         j = swap;
      }
      node_remove_at(g, j);
   }
   node_remove_at(g, i);
   trunk_refresh(g);
   g->revision++;
   return true;
}
bool rrs_patch_port_add(rrs_patch_graph_t *g, const char *id, const char *port, uint32_t type, rrs_patch_direction_t direction) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || g->peer[i][0] || !name_ok(port) || !type || (direction != RRS_PATCH_INPUT && direction != RRS_PATCH_OUTPUT)) {
      return false;
   }
   rrs_patch_node_t *n = &g->node[i];
   if (n->port_count == RRS_PATCH_MAX_PORTS || port_index(n, port) != SIZE_MAX) {
      return false;
   }
   rrs_patch_port_t *p = &n->ports[n->port_count++];
   *p = (rrs_patch_port_t){.type = type, .direction = direction};
   strcpy(p->id, port);
   strcpy(p->label, port);
   g->revision++;
   return true;
}
/* Numeric module-local socket identity is encoded only for the legacy
 * graph storage adapter. Neither labels nor semantic roles are identities. */
static void socket_key(uint32_t id, char key[RRS_PATCH_NAME_MAX]) {
   snprintf(key, RRS_PATCH_NAME_MAX, "socket:%u", (unsigned)id);
}
const rrs_patch_port_t *rrs_patch_socket_find(const rrs_patch_graph_t *g, const char *node, uint32_t id) {
   const rrs_patch_node_t *n = rrs_patch_node_find(g, node);
   if (!n || !id) {
      return NULL;
   }
   for (size_t i = 0; i < n->port_count; i++) {
      if (n->ports[i].socket_id == id) {
         return &n->ports[i];
      }
   }
   return NULL;
}
bool rrs_patch_socket_add(rrs_patch_graph_t *g, const char *node, uint32_t id, uint32_t type,
                          rrs_patch_direction_t direction, const char *label) {
   if (!id || !page_text_ok(label, RRS_PATCH_NAME_MAX) || rrs_patch_socket_find(g, node, id)) {
      return false;
   }
   char key[RRS_PATCH_NAME_MAX];
   socket_key(id, key);
   if (!rrs_patch_port_add(g, node, key, type, direction)) {
      return false;
   }
   size_t i = node_index(g, node);
   rrs_patch_port_t *p = &g->node[i].ports[g->node[i].port_count - 1];
   p->socket_id = id;
   strcpy(p->label, label);
   return true;
}
bool rrs_patch_socket_set_label(rrs_patch_graph_t *g, const char *node, uint32_t id, const char *label) {
   size_t i = node_index(g, node);
   if (i == SIZE_MAX || !id || !page_text_ok(label, RRS_PATCH_NAME_MAX)) {
      return false;
   }
   for (size_t p = 0; p < g->node[i].port_count; p++) {
      rrs_patch_port_t *port = &g->node[i].ports[p];
      if (port->socket_id == id) {
         if (strcmp(port->label, label)) {
            strcpy(port->label, label);
            g->revision++;
         }
         return true;
      }
   }
   return false;
}
bool rrs_patch_socket_connect(rrs_patch_graph_t *g, const char *from, uint32_t output, const char *to, uint32_t input) {
   const rrs_patch_port_t *a = rrs_patch_socket_find(g, from, output);
   const rrs_patch_port_t *b = rrs_patch_socket_find(g, to, input);
   if (!a || !b) {
      return false;
   }
   /* Copy keys: trunk_refresh may relocate the port array during edits. */
   char out[RRS_PATCH_NAME_MAX], in[RRS_PATCH_NAME_MAX];
   strcpy(out, a->id);
   strcpy(in, b->id);
   return rrs_patch_connect(g, from, out, to, in);
}
bool rrs_patch_socket_disconnect(rrs_patch_graph_t *g, const char *from, uint32_t output, const char *to, uint32_t input) {
   const rrs_patch_port_t *a = rrs_patch_socket_find(g, from, output);
   const rrs_patch_port_t *b = rrs_patch_socket_find(g, to, input);
   if (!a || !b) {
      return false;
   }
   char out[RRS_PATCH_NAME_MAX], in[RRS_PATCH_NAME_MAX];
   strcpy(out, a->id);
   strcpy(in, b->id);
   return rrs_patch_disconnect(g, from, out, to, in);
}
/* Pin schemas are shared by GTK, TUI and script clients: consumers should
 * create these blocks through the same topology API, not private UI rows. */
bool rrs_patch_ab_switch_add(rrs_patch_graph_t *g, const char *id, double x, double y, uint32_t payload_type, uint32_t selector_type) {
   if (payload_type < RR_SIGNAL_BOOL || payload_type > RR_SIGNAL_STRING || (selector_type != RR_SIGNAL_BOOL && selector_type != RR_SIGNAL_NUMBER) ||
       !rrs_patch_node_add(g, id, x, y)) {
      return false;
   }
   bool ok = rrs_patch_port_add(g, id, "A", payload_type, RRS_PATCH_INPUT) && rrs_patch_port_add(g, id, "B", payload_type, RRS_PATCH_INPUT) &&
             rrs_patch_port_add(g, id, "SELECT", selector_type, RRS_PATCH_INPUT) &&
             rrs_patch_port_add(g, id, "OUT", payload_type, RRS_PATCH_OUTPUT) &&
             rrs_patch_port_add(g, id, "A_ACTIVE", RR_SIGNAL_BOOL, RRS_PATCH_OUTPUT) &&
             rrs_patch_port_add(g, id, "B_ACTIVE", RR_SIGNAL_BOOL, RRS_PATCH_OUTPUT);
   if (!ok) {
      rrs_patch_node_remove(g, id);
   }
   return ok;
}
bool rrs_patch_noise_gate_add(rrs_patch_graph_t *g, const char *id, double x, double y) {
   if (!rrs_patch_node_add(g, id, x, y)) {
      return false;
   }
   bool ok = rrs_patch_port_add(g, id, "IN", RR_SIGNAL_PCM, RRS_PATCH_INPUT) && rrs_patch_port_add(g, id, "THRESHOLD", RR_SIGNAL_NUMBER, RRS_PATCH_INPUT) &&
             rrs_patch_port_add(g, id, "OUT", RR_SIGNAL_PCM, RRS_PATCH_OUTPUT);
   if (!ok) {
      rrs_patch_node_remove(g, id);
   }
   return ok;
}
bool rrs_patch_port_metadata(rrs_patch_graph_t *g, const char *id, const char *port, uint32_t role, const char *unit, bool has_range, double minimum,
                             double maximum) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || !unit || strlen(unit) >= 16 || (has_range && (!isfinite(minimum) || !isfinite(maximum) || minimum > maximum)) || role > 2) {
      return false;
   }
   size_t p = port_index(&g->node[i], port);
   if (p == SIZE_MAX) {
      return false;
   }
   rrs_patch_port_t *pin = &g->node[i].ports[p];
   if (role && pin->type && pin->type != RR_SIGNAL_BOOL) {
      return false;
   }
   /* Roles are presentation metadata, not cable compatibility. */
   size_t peer = peer_index(g, i);
   pin->role = role;
   strcpy(pin->unit, unit);
   pin->has_range = has_range;
   pin->minimum = minimum;
   pin->maximum = maximum;
   if (peer != SIZE_MAX) {
      g->node[peer].ports[p].role = role;
      strcpy(g->node[peer].ports[p].unit, unit);
      g->node[peer].ports[p].has_range = has_range;
      g->node[peer].ports[p].minimum = minimum;
      g->node[peer].ports[p].maximum = maximum;
   }
   g->revision++;
   return true;
}
bool rrs_patch_port_inspect(const rrs_patch_graph_t *g, const char *id, const char *port, rrs_patch_port_info_t *out) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || !out) {
      return false;
   }
   size_t p = port_index(&g->node[i], port);
   if (p == SIZE_MAX) {
      return false;
   }
   *out = (rrs_patch_port_info_t){.port = g->node[i].ports[p], .muted = true};
   if (g->peer[i][0]) {
      strcpy(out->peer, g->peer[i]);
   }
   for (size_t j = 0; j < g->links; j++) {
      const rrs_patch_link_t *w = &g->link[j];
      if ((!strcmp(w->from, id) && !strcmp(w->out, port)) || (!strcmp(w->to, id) && !strcmp(w->in, port))) {
         out->cables++;
         if (!w->muted) {
            out->muted = false;
         }
      }
   }
   out->connected = out->cables > 0;
   if (!out->connected) {
      out->muted = false;
   }
   return true;
}
bool rrs_patch_port_remove(rrs_patch_graph_t *g, const char *id, const char *port) {
   size_t i = node_index(g, id);
   if (i == SIZE_MAX || g->peer[i][0]) {
      return false;
   }
   rrs_patch_node_t *n = &g->node[i];
   size_t p = port_index(n, port);
   if (p == SIZE_MAX) {
      return false;
   }
   size_t keep = 0;
   for (size_t j = 0; j < g->links; j++) {
      if ((strcmp(g->link[j].from, id) || strcmp(g->link[j].out, port)) && (strcmp(g->link[j].to, id) || strcmp(g->link[j].in, port))) {
         g->link[keep++] = g->link[j];
      }
   }
   g->links = keep;
   memmove(&n->ports[p], &n->ports[p + 1], (n->port_count - p - 1) * sizeof(n->ports[0]));
   n->port_count--;
   trunk_refresh(g);
   g->revision++;
   return true;
}
/* Ordinary processors may route any input to any output. Trunk circuits
 * are independent; follow only the matching output of the opposite end. */
static bool reaches_input(const rrs_patch_graph_t *g, size_t n, size_t p, size_t target, size_t target_port,
                          bool seen[RRS_PATCH_MAX_NODES][RRS_PATCH_MAX_PORTS]);
static bool reaches_output(const rrs_patch_graph_t *g, size_t n, size_t p, size_t target, size_t target_port,
                           bool seen[RRS_PATCH_MAX_NODES][RRS_PATCH_MAX_PORTS]) {
   if (n == target && p == target_port) {
      return true;
   }
   if (seen[n][p]) {
      return false;
   }
   seen[n][p] = true;
   for (size_t i = 0; i < g->links; i++) {
      const rrs_patch_link_t *w = &g->link[i];
      if (strcmp(w->from, g->node[n].id) || strcmp(w->out, g->node[n].ports[p].id)) {
         continue;
      }
      size_t next = node_index(g, w->to);
      size_t pin = next != SIZE_MAX ? port_index(&g->node[next], w->in) : SIZE_MAX;
      if (pin != SIZE_MAX && reaches_input(g, next, pin, target, target_port, seen)) {
         return true;
      }
   }
   return false;
}
static bool reaches_input(const rrs_patch_graph_t *g, size_t n, size_t p, size_t target, size_t target_port,
                          bool seen[RRS_PATCH_MAX_NODES][RRS_PATCH_MAX_PORTS]) {
   size_t peer = peer_index(g, n);
   if (peer != SIZE_MAX) {
      return reaches_output(g, peer, p, target, target_port, seen);
   }
   for (size_t i = 0; i < g->node[n].port_count; i++) {
      if (g->node[n].ports[i].direction == RRS_PATCH_OUTPUT && reaches_output(g, n, i, target, target_port, seen)) {
         return true;
      }
   }
   return false;
}
static void trunk_bind(rrs_patch_graph_t *g, size_t n, size_t p, uint32_t type, uint32_t role, rrs_patch_direction_t direction) {
   size_t peer = peer_index(g, n);
   g->node[n].ports[p].type = g->node[peer].ports[p].type = type;
   g->node[n].ports[p].role = g->node[peer].ports[p].role = role;
   g->node[n].ports[p].direction = direction;
   g->node[peer].ports[p].direction = direction == RRS_PATCH_UNBOUND ? direction : direction == RRS_PATCH_INPUT ? RRS_PATCH_OUTPUT : RRS_PATCH_INPUT;
}
bool rrs_patch_connect(rrs_patch_graph_t *g, const char *from, const char *out, const char *to, const char *in) {
   size_t a = node_index(g, from), b = node_index(g, to);
   if (a == SIZE_MAX || b == SIZE_MAX || a == b || !out || !in || g->links == RRS_PATCH_MAX_LINKS || g->node[a].page_id != g->node[b].page_id) {
      return false;
   }
   size_t p = port_index(&g->node[a], out), q = port_index(&g->node[b], in);
   if (p == SIZE_MAX || q == SIZE_MAX) {
      return false;
   }
   const rrs_patch_port_t *src = &g->node[a].ports[p], *dst = &g->node[b].ports[q];
   bool bind_src = src->direction == RRS_PATCH_UNBOUND;
   bool bind_dst = dst->direction == RRS_PATCH_UNBOUND;
   if (bind_src && bind_dst) {
      return false;
   }
   /* A bound circuit must never consume the final unassigned pair.
    * Reserve one spare on BOTH ends, even at maximum trunk capacity. */
   if (bind_src && g->node[a].port_count >= RRS_PATCH_MAX_PORTS) {
      return false;
   }
   if (bind_dst && g->node[b].port_count >= RRS_PATCH_MAX_PORTS) {
      return false;
   }
   if ((!bind_src && src->direction != RRS_PATCH_OUTPUT) || (!bind_dst && dst->direction != RRS_PATCH_INPUT) ||
       (!bind_src && !bind_dst && src->type != dst->type)) {
      return false;
   }
   for (size_t i = 0; i < g->links; i++) {
      if (link_has(&g->link[i], from, out, to, in)) {
         return false;
      }
   }
   if (!g->next_wire_id || g->next_wire_id == UINT64_MAX)
      return false;
   if (bind_src) {
      trunk_bind(g, a, p, dst->type, dst->role, RRS_PATCH_OUTPUT);
   }
   if (bind_dst) {
      trunk_bind(g, b, q, src->type, src->role, RRS_PATCH_INPUT);
   }
   bool seen[RRS_PATCH_MAX_NODES][RRS_PATCH_MAX_PORTS] = {0};
   if (reaches_input(g, b, q, a, p, seen)) {
      if (bind_src) {
         trunk_bind(g, a, p, 0, 0, RRS_PATCH_UNBOUND);
      }
      if (bind_dst) {
         trunk_bind(g, b, q, 0, 0, RRS_PATCH_UNBOUND);
      }
      return false;
   }
   /* Preserve a useful display role on a trunk. It does not restrict cables. */
   size_t source_peer = peer_index(g, a), sink_peer = peer_index(g, b);
   if (source_peer != SIZE_MAX && !g->node[a].ports[p].role && dst->role) {
      g->node[a].ports[p].role = g->node[source_peer].ports[p].role = dst->role;
   }
   if (sink_peer != SIZE_MAX && !g->node[b].ports[q].role && src->role) {
      g->node[b].ports[q].role = g->node[sink_peer].ports[q].role = src->role;
   }
   /* Explicit cable identity survives port ordering and mutation. */
   rrs_patch_link_t *w = &g->link[g->links++];
   *w = (rrs_patch_link_t){.wire_id = g->next_wire_id++,
                           .source_socket = src->socket_id,
                           .destination_socket = dst->socket_id,
                           .signal_type = src->type};
   strcpy(w->from, from);
   strcpy(w->out, out);
   strcpy(w->to, to);
   strcpy(w->in, in);
   trunk_refresh(g);
   g->revision++;
   return true;
}

/* Follow the trunk without interpreting its payload. The host still owns
 * scheduling, DSP and permission checks. Stop the whole fanout on failure. */
static bool emit_output(const rrs_patch_graph_t *g, const char *from, const char *out, rrs_patch_value_t value, rrs_patch_receive_fn receive, void *user,
                        size_t *delivered) {
   for (size_t i = 0; i < g->links; i++) {
      const rrs_patch_link_t *link = &g->link[i];
      if (link->muted || strcmp(link->from, from) || strcmp(link->out, out)) {
         continue;
      }
      size_t n = node_index(g, link->to), peer = peer_index(g, n);
      if (peer != SIZE_MAX) {
         if (!emit_output(g, g->node[peer].id, link->in, value, receive, user, delivered)) {
            return false;
         }
      } else {
         if (!receive(link, value, user)) {
            return false;
         }
         (*delivered)++;
      }
   }
   return true;
}

size_t rrs_patch_emit(const rrs_patch_graph_t *g, const char *from, const char *out, rrs_patch_value_t value, rrs_patch_receive_fn receive, void *user) {
   if (!receive || !g || !out || !from) {
      return 0;
   }
   size_t node = node_index(g, from);
   if (node == SIZE_MAX) {
      return 0;
   }
   size_t port = port_index(&g->node[node], out);
   if (port == SIZE_MAX || g->node[node].ports[port].direction != RRS_PATCH_OUTPUT || g->node[node].ports[port].type != value.type ||
       (value.valid && (!value.data || !value.bytes))) {
      return 0;
   }
   size_t delivered = 0;
   emit_output(g, from, out, value, receive, user, &delivered);
   return delivered;
}
