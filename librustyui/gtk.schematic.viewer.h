/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_SCHEMATIC_VIEWER_H
#define RRUI_GTK_SCHEMATIC_VIEWER_H
#include <librustyui/gtk.schematic.h>
#include <librustyui/gtk.patchbay.editor.h>
#include <librustyui/gtk.patchbay.render.h>
#include <string.h>
/* A documentation snapshot, deliberately independent of the live editor.
 * The host provides stable node keys and persistence callbacks. */
typedef bool (*rrui_schematic_load_fn)(const char *scope,const char *id,double *x,double *y,void *user);
typedef void (*rrui_schematic_save_fn)(const char *scope,const char *id,double x,double y,void *user);
typedef struct {
   char *scope;
   rrui_schematic_node_t *nodes;
   rrui_schematic_spec_t *specs;
   rrui_schematic_edge_t *edges;
   rrui_patch_block_t *blocks;
   size_t count,edge_count;
   rrui_schematic_save_fn save;
   void *user;
   GtkWidget *canvas;
} rrui_schematic_viewer_t;
static inline void rrui_schematic_viewer_free(gpointer data) {
   rrui_schematic_viewer_t *v=data;
   for (size_t i=0;i<v->count;i++) {
      rrui_schematic_node_t *n=&v->nodes[i];
      g_free((gpointer)n->id);
      g_free((gpointer)n->label);
      for (size_t j=0;j<n->socket_count;j++)
         g_free((gpointer)n->sockets[j].label);
      g_free((gpointer)n->sockets);
   }
   g_free(v->nodes);g_free(v->specs);g_free(v->edges);g_free(v->blocks);
   g_free(v->scope);g_free(v);
}
static inline const char *rrui_schematic_viewer_symbol(rr_gtk_graph_shape_t shape) {
   switch (shape) {
      case RR_GTK_GRAPH_SHAPE_AND: return "builtin:and";
      case RR_GTK_GRAPH_SHAPE_NAND: return "builtin:nand";
      case RR_GTK_GRAPH_SHAPE_OR: return "builtin:or";
      case RR_GTK_GRAPH_SHAPE_NOR: return "builtin:nor";
      case RR_GTK_GRAPH_SHAPE_XOR: return "builtin:xor";
      case RR_GTK_GRAPH_SHAPE_XNOR: return "builtin:xnor";
      case RR_GTK_GRAPH_SHAPE_NOT: return "builtin:not";
      default: return "builtin:box";
   }
}
static inline size_t rrui_schematic_viewer_nodes(void *user,const rrui_patch_block_t **out) {
   rrui_schematic_viewer_t *v=user;
   *out=v->blocks;
   return v->count;
}
static inline void rrui_schematic_viewer_draw(cairo_t *cr,const rrui_patch_view_t *view,void *user) {
   (void)view;
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   for (size_t i=0;i<v->count;i++)
      v->nodes[i].selected=e && rrui_patch_selection_has(&e->selection,v->nodes[i].id);
   rrui_gtk_schematic_draw(cr,v->nodes,v->count,v->edges,v->edge_count,true);
}
static inline rrui_patch_target_t rrui_schematic_viewer_hit(double x,double y,const char **id,void *user) {
   rrui_schematic_viewer_t *v=user;
   for (size_t i=v->count;i>0;i--) {
      const rrui_patch_block_t *b=&v->blocks[i-1];
      if (x>=b->x && x<=b->x+b->width && y>=b->y && y<=b->y+b->height) {
         *id=b->id;
         return RRUI_PATCH_BLOCK;
      }
   }
   return RRUI_PATCH_EMPTY;
}
static inline bool rrui_schematic_viewer_move_group(const rrui_patch_block_t *blocks,size_t count,void *user) {
   rrui_schematic_viewer_t *v=user;
   for (size_t i=0;i<count;i++) {
      if (!blocks[i].id || !isfinite(blocks[i].x) || !isfinite(blocks[i].y)) return false;
      bool found=false;
      for (size_t j=0;j<v->count;j++) {
         if (!strcmp(blocks[i].id,v->blocks[j].id)) {
            found=true;
            break;
         }
      }
      if (!found) return false;
   }
   for (size_t i=0;i<count;i++) {
      for (size_t j=0;j<v->count;j++) {
         if (strcmp(blocks[i].id,v->blocks[j].id)) continue;
         v->blocks[j].x=v->nodes[j].bounds.x=blocks[i].x;
         v->blocks[j].y=v->nodes[j].bounds.y=blocks[i].y;
         if (v->save) v->save(v->scope,blocks[i].id,blocks[i].x,blocks[i].y,v->user);
         break;
      }
   }
   return true;
}
static inline bool rrui_schematic_viewer_mode(rrui_gtk_patch_view_kind_t kind,void *user) {
   (void)user;
   return kind==RRUI_VIEW_SCHEMATIC;
}
static inline void rrui_schematic_viewer_grid(GtkToggleButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_set_grid(rrui_gtk_patch_editor_get(v->canvas),gtk_toggle_button_get_active(button));
}
static inline void rrui_schematic_viewer_snap(GtkToggleButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (e) e->view.snap=gtk_toggle_button_get_active(button);
}
/* Translate exact socket indices or legacy typed lane ordinals, never captions. */
static inline unsigned rrui_schematic_viewer_port(const rr_gtk_graph_node_t *n,
   const rr_gtk_graph_edge_t *e,bool output) {
   bool exact=e->exact_ports || (output?e->exact_from:e->exact_to);
   if (exact) {
      unsigned i=output?e->from_port:e->to_port;
      return n->ports && i<n->port_count && n->ports[i].output==output ? i+1 : 0;
   }
   rr_gtk_graph_signal_t signal=e->kind==RR_GTK_GRAPH_NUMBER?RR_GTK_GRAPH_SIGNAL_NUMBER:
      (e->kind==RR_GTK_GRAPH_CONTROL||e->kind==RR_GTK_GRAPH_COS)?RR_GTK_GRAPH_SIGNAL_BOOLEAN:RR_GTK_GRAPH_SIGNAL_AUDIO;
   unsigned ordinal=e->kind==RR_GTK_GRAPH_NUMBER&&!output?e->control_pin:
      (output?e->src_pin:e->dst_pin)==RR_GTK_GRAPH_PIN_RIGHT;
   if (!n->ports || !n->port_count) {
      if (signal!=RR_GTK_GRAPH_SIGNAL_AUDIO) return 0;
      return (output?3u:1u)+ordinal;
   }
   const rr_gtk_graph_port_t *p=rr_gtk_graph_find_port(n->ports,n->port_count,output,signal,ordinal);
   if (!p) p=rr_gtk_graph_find_port(n->ports,n->port_count,output,signal,0);
   return p?(unsigned)(p-n->ports)+1:0;
}
static inline void rrui_gtk_schematic_viewer_open(GtkWindow *parent,const char *scope,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,bool snap,
    rrui_schematic_load_fn load,rrui_schematic_save_fn save,void *user) {
   if (!nodes || !ids || !count || count>512 || (edge_count&&!edges)) return;
   rrui_schematic_viewer_t *v=g_new0(rrui_schematic_viewer_t,1);
   v->scope=g_strdup(scope);v->save=save;v->user=user;
   v->nodes=g_new0(rrui_schematic_node_t,count);
   v->specs=g_new0(rrui_schematic_spec_t,count);
   v->blocks=g_new0(rrui_patch_block_t,count);
   v->edges=g_new0(rrui_schematic_edge_t,edge_count);
   size_t *map=g_new(size_t,count);
   for (size_t i=0;i<count;i++) {
      map[i]=SIZE_MAX;
      const rr_gtk_graph_node_t *n=&nodes[i];
      if (n->hidden || n->ports_only || !ids[i] || !*ids[i]) continue;
      size_t k=v->count++;
      map[i]=k;
      rrui_schematic_node_t *d=&v->nodes[k];
      d->id=g_strdup(ids[i]);d->label=g_strdup(n->title?n->title:ids[i]);
      v->specs[k].symbol_ref=rrui_schematic_viewer_symbol(n->shape);
      d->spec=&v->specs[k];
      d->socket_count=n->ports&&n->port_count?n->port_count:4;
      rrui_schematic_socket_t *ports=g_new0(rrui_schematic_socket_t,d->socket_count);
      d->sockets=ports;
      for (size_t j=0;j<d->socket_count;j++) {
         ports[j].socket_id=j+1;
         ports[j].direction=n->ports&&n->port_count?(n->ports[j].output?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT):
            (j>=2?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT);
         ports[j].signal_type=n->ports&&n->port_count?n->ports[j].signal+1:RR_GTK_GRAPH_SIGNAL_AUDIO+1;
         ports[j].label=g_strdup(n->ports&&n->port_count?n->ports[j].name:((j%2)?"R":"L"));
      }
      double x=MAX(20.,n->x),y=MAX(20.,n->y);
      if (load) load(scope,ids[i],&x,&y,user);
      double height=MAX(80.,20.+10.*d->socket_count);
      d->bounds=(rrui_shape_bounds_t){x,y,140.,height};
      v->blocks[k]=(rrui_patch_block_t){d->id,x,y,140.,height};
   }
   unsigned omitted=0;
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (e->trunk_pair || e->from>=count || e->to>=count) continue;
      if (map[e->from]==SIZE_MAX || map[e->to]==SIZE_MAX) continue;
      unsigned a=rrui_schematic_viewer_port(&nodes[e->from],e,true);
      unsigned b=rrui_schematic_viewer_port(&nodes[e->to],e,false);
      if (!a || !b) {
         omitted++;
         continue;
      }
      v->edges[v->edge_count++]=(rrui_schematic_edge_t){map[e->from],map[e->to],a,b,
         e->pending||nodes[e->from].stale||nodes[e->to].stale||nodes[e->from].failed||nodes[e->to].failed};
   }
   g_free(map);
   GtkWidget *window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(window),"Schematic — read-only snapshot");
   gtk_window_set_default_size(GTK_WINDOW(window),960,650);
   if (parent) {
      gtk_window_set_transient_for(GTK_WINDOW(window),parent);
      gtk_window_set_destroy_with_parent(GTK_WINDOW(window),TRUE);
   }
   GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
   gtk_container_add(GTK_CONTAINER(window),box);
   GtkWidget *bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
   gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,4);
   GtkWidget *grid=rrui_gtk_patch_grid_toggle(true,G_CALLBACK(rrui_schematic_viewer_grid),v);
   gtk_box_pack_start(GTK_BOX(bar),grid,FALSE,FALSE,4);
   GtkWidget *snap_toggle=gtk_check_button_new_with_label("Snap to grid");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(snap_toggle),snap);
   g_signal_connect(snap_toggle,"toggled",G_CALLBACK(rrui_schematic_viewer_snap),v);
   gtk_box_pack_start(GTK_BOX(bar),snap_toggle,FALSE,FALSE,4);
   char *note=g_strdup_printf("Documentation snapshot · layout only · %u unresolved connections omitted",omitted);
   gtk_box_pack_start(GTK_BOX(bar),gtk_label_new(note),FALSE,FALSE,4);
   g_free(note);
   rrui_gtk_patch_backend_t api={.nodes=rrui_schematic_viewer_nodes,.draw=rrui_schematic_viewer_draw,
      .hit=rrui_schematic_viewer_hit,.move_group=rrui_schematic_viewer_move_group,.view_changed=rrui_schematic_viewer_mode};
   v->canvas=rrui_gtk_patch_editor_new(&api,v);
   rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(v->canvas);
   rrui_gtk_patch_editor_set_view(editor,RRUI_VIEW_SCHEMATIC);
   editor->view.snap=snap;
   editor->view.grid=20.;
   double w=1000.,h=700.;
   for (size_t i=0;i<v->count;i++) {
      w=MAX(w,v->blocks[i].x+v->blocks[i].width+240.);
      h=MAX(h,v->blocks[i].y+v->blocks[i].height+240.);
   }
   rrui_gtk_patch_editor_resize(editor,w,h);
   gtk_box_pack_start(GTK_BOX(box),v->canvas,TRUE,TRUE,0);
   GtkCssProvider *css=gtk_css_provider_new();
   gtk_css_provider_load_from_data(css,"drawingarea { background-color: #f5f4ec; }",-1,NULL);
   gtk_style_context_add_provider(gtk_widget_get_style_context(v->canvas),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
   g_object_unref(css);
   g_object_set_data_full(G_OBJECT(window),"rrui-schematic-viewer",v,rrui_schematic_viewer_free);
   gtk_widget_show_all(window);
}
#endif
