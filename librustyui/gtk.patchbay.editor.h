/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCH_EDITOR_H
#define RRUI_GTK_PATCH_EDITOR_H
/*
 * Embeddable GTK3 patchbay controller. Applications provide a graph adapter,
 * not another canvas implementation. The reusable RustyUI core owns viewport,
 * selection, pointer actions and context-menu construction.
 *
 * This GTK adapter is header-only so the base librustyui ABI stays GTK-free.
 * Clients may embed the returned GtkWidget in any container. A native GTK
 * module can replace these inline methods without changing host callbacks.
 */
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>
#include <librustyui/patchbay.h>
#include <librustyui/patchbay.group.h>
#include <librustyui/gtk.patchbay.page.h>
#include <librustyui/gtk.patchbay.controls.h>
#include <librustyui/gtk.patchbay.view.h>

typedef struct rrui_gtk_patch_editor rrui_gtk_patch_editor_t;
typedef enum {
   RRUI_GTK_PATCH_ADD = 1,
   RRUI_GTK_PATCH_PAGE_PROPERTIES,
   RRUI_GTK_PATCH_REFRESH,
   RRUI_GTK_PATCH_BLOCK_PROPERTIES,
   RRUI_GTK_PATCH_CONNECT,
   RRUI_GTK_PATCH_DISCONNECT,
   RRUI_GTK_PATCH_DUPLICATE
} rrui_gtk_patch_command_t;

typedef struct {
   /* Borrowed nodes, refreshed on redraw or after a host graph change.
    * Coordinates are in unscaled graph units; socket callbacks optional. */
   size_t (*nodes)(void *user, const rrui_patch_block_t **blocks);
   void (*draw)(cairo_t *cr, const rrui_patch_view_t *view, void *user);
   /* Optional custom hit test returns an ID and precise target type. */
   rrui_patch_target_t (*hit)(double x, double y, const char **id, void *user);
   /* Host validates ownership, PTT and graph edits. */
   bool (*command)(rrui_gtk_patch_command_t command, const char *id,
                   double x, double y, void *user);
   /* Read-only graph attributes; connections and failed states are host facts. */
   bool (*connected)(const char *id, void *user);
   bool (*inactive)(const char *id, void *user);
   /* Called only for an actual selected-block move. Host persists location. */
   bool (*move)(const char *id, double x, double y, void *user);
   /* Optional: script runtime owned by host; this canvas never executes VM
    * callbacks or allows audio/PCM/IQ into scripts. */
   void (*instance_signal)(const char *instance_id, const char *pin, void *user);
   /* Validate and persist the ENTIRE selected move as one transaction.
    * The host may reject the batch; no partial graph edits are permitted. */
   bool (*move_group)(const rrui_patch_block_t *blocks, size_t count, void *user);
   /* View-specific persistence/geometry are host-owned. Schematic moves
    * must update only its presentation layout. Return false to reject
    * a view change before any editor state is modified. */
   bool (*view_changed)(rrui_gtk_patch_view_kind_t kind,void *user);
   void (*grid_changed)(rrui_gtk_patch_view_kind_t kind,bool visible,void *user);
   /* Optional layout transaction boundary, for presentation-only viewers.
    * Pointer motion may preview positions, but persistence/history should
    * happen once per completed gesture. */
   void (*layout_begin)(void *user);
   void (*layout_end)(bool moved,void *user);
   /* Optional layout history actions, never graph-configuration history. */
   bool (*layout_undo)(void *user);
   bool (*layout_redo)(void *user);
} rrui_gtk_patch_backend_t;

struct rrui_gtk_patch_editor {
   GtkWidget *canvas;
   rrui_patch_view_t view;
   rrui_gtk_patch_view_kind_t kind;
   rrui_patch_view_t saved_views[RRUI_VIEW_COUNT];
   bool grid_visible[RRUI_VIEW_COUNT];
   rrui_patch_drag_t drag;
   rrui_patch_selection_t selection;
   rrui_gtk_patch_backend_t backend;
   void *user;
   char *drag_id;
   double drag_origin_x, drag_origin_y;
   gboolean suppress_click;
   GArray *drag_blocks;       /* frozen rrui_patch_block_t, with owned stable IDs */
   rrui_patch_group_t *group;
   rrui_patch_group_policy_t move_policy; /* host may customize before drag */
   rrui_patch_selection_t marquee_base;
   gboolean marquee_active;
   double marquee_x0, marquee_y0, marquee_x1, marquee_y1;
};

static inline void rrui_gtk_patch_editor_redraw(rrui_gtk_patch_editor_t *editor) {
   if (editor && GTK_IS_WIDGET(editor->canvas))
      gtk_widget_queue_draw(editor->canvas);
}
static inline void rrui_gtk_patch_editor_resize(rrui_gtk_patch_editor_t *e,
                                                double width,double height) {
   if(!e)return;
   rrui_patch_view_resize(&e->view,width,height,
      gtk_widget_get_allocated_width(e->canvas),
      gtk_widget_get_allocated_height(e->canvas));
   rrui_gtk_patch_editor_redraw(e);
}
static inline gboolean rrui_gtk_patch_editor_draw(GtkWidget *canvas,cairo_t *cr,
                                                  gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_patch_view_resize(&e->view,e->view.width,e->view.height,
      gtk_widget_get_allocated_width(canvas),gtk_widget_get_allocated_height(canvas));
   cairo_save(cr);
   cairo_translate(cr,-e->view.x,-e->view.y);
   cairo_scale(cr,e->view.zoom,e->view.zoom);
   if (e->kind!=RRUI_VIEW_RACKBAY && e->grid_visible[e->kind])
      rrui_gtk_patch_grid_draw(cr,e->view.grid,e->view.zoom,e->kind==RRUI_VIEW_SCHEMATIC);
   if(e->backend.draw)e->backend.draw(cr,&e->view,e->user);
   if(e->marquee_active) {
      double x=fmin(e->marquee_x0,e->marquee_x1);
      double y=fmin(e->marquee_y0,e->marquee_y1);
      cairo_save(cr);
      cairo_rectangle(cr,x,y,fabs(e->marquee_x1-e->marquee_x0),
                     fabs(e->marquee_y1-e->marquee_y0));
      cairo_set_source_rgba(cr,.20,.66,.96,.18);
      cairo_fill_preserve(cr);
      cairo_set_source_rgba(cr,.33,.78,1.,.95);
      cairo_set_line_width(cr,1.4/fmax(.1,e->view.zoom));
      cairo_stroke(cr);
      cairo_restore(cr);
   }
   cairo_restore(cr);
   return FALSE;
}
static inline gboolean rrui_gtk_patch_editor_scroll(GtkWidget *canvas,GdkEventScroll *event,
                                                     gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   double delta=event->direction==GDK_SCROLL_UP?-1.:
                event->direction==GDK_SCROLL_DOWN?1.:
                event->direction==GDK_SCROLL_LEFT?-1.:
                event->direction==GDK_SCROLL_RIGHT?1.:event->delta_y;
   if(event->state & GDK_CONTROL_MASK)
      rrui_patch_zoom_at(&e->view,pow(1.12,-delta),event->x,event->y);
   else rrui_patch_scroll(&e->view,
      event->direction==GDK_SCROLL_SMOOTH?event->delta_x*48.:0.,
      delta*48.);
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}
static inline void rrui_gtk_patch_editor_select(rrui_gtk_patch_editor_t *e,unsigned mode) {
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || count>65536)return;
   rrui_patch_selection_t next={0};
   for(size_t i=0;i<count;i++){
      if(!nodes[i].id)continue;
      rrui_patch_select_item_t item={
         .visible=true,
         .selected=rrui_patch_selection_has(&e->selection,nodes[i].id),
         .connected=e->backend.connected?e->backend.connected(nodes[i].id,e->user):false,
         .inactive=e->backend.inactive?e->backend.inactive(nodes[i].id,e->user):false
      };
      if(rrui_patch_select_match((rrui_patch_select_mode_t)mode,item))
         rrui_patch_selection_set(&next,nodes[i].id,true);
   }
   e->selection=next;
   rrui_gtk_patch_editor_redraw(e);
}
static inline void rrui_gtk_patch_editor_zoom_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   unsigned pct=GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action"));
   if(pct) {
      rrui_patch_zoom_at(&e->view,((double)pct/100.)/e->view.zoom,
                        gtk_widget_get_allocated_width(e->canvas)/2.,
                        gtk_widget_get_allocated_height(e->canvas)/2.);
      rrui_gtk_patch_editor_redraw(e);
   }
}
static inline void rrui_gtk_patch_editor_select_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_gtk_patch_editor_select(e,
      GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action")));
}
static inline void rrui_gtk_patch_editor_page_action(GtkMenuItem *item,gpointer data) {
   (void)item;
   rrui_gtk_patch_editor_t *e=data;
   if(e->kind!=RRUI_VIEW_SCHEMATIC && e->backend.command)e->backend.command(RRUI_GTK_PATCH_PAGE_PROPERTIES,NULL,0,0,e->user);
}
static inline void rrui_gtk_patch_editor_menu_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_gtk_patch_command_t cmd=
      (rrui_gtk_patch_command_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action"));
   if(e->kind!=RRUI_VIEW_SCHEMATIC && e->backend.command)e->backend.command(cmd,NULL,e->drag.start_x,e->drag.start_y,e->user);
}
static inline void rrui_gtk_patch_editor_menu(rrui_gtk_patch_editor_t *e,double sx,double sy,
                                               GdkEvent *event) {
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,sx,sy,&gx,&gy);
   e->drag.start_x=gx; e->drag.start_y=gy;
   GtkWidget *menu=gtk_menu_new();
   if (e->kind!=RRUI_VIEW_SCHEMATIC)
      rrui_gtk_patch_menu_item(menu,"Add",RRUI_GTK_PATCH_ADD,
         G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   rrui_gtk_patch_view_menu(menu,
       G_CALLBACK(rrui_gtk_patch_editor_zoom_action),
       G_CALLBACK(rrui_gtk_patch_editor_select_action),
       e->kind==RRUI_VIEW_SCHEMATIC?NULL:G_CALLBACK(rrui_gtk_patch_editor_page_action),e);
   rrui_gtk_patch_menu_item(menu,"Refresh",RRUI_GTK_PATCH_REFRESH,
       G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   gtk_widget_show_all(menu);
   gtk_menu_popup_at_pointer(GTK_MENU(menu),event);
   g_signal_connect_swapped(menu,"selection-done",G_CALLBACK(gtk_widget_destroy),menu);
}
/* The group is captured by stable identity; the host can rebuild its graph
 * between mouse events without invalidating the drag's starting positions. */
static inline void rrui_gtk_patch_editor_drag_clear(rrui_gtk_patch_editor_t *e) {
   g_clear_pointer(&e->group,rrui_patch_group_free);
   if(!e->drag_blocks)return;
   for(guint i=0;i<e->drag_blocks->len;i++){
      rrui_patch_block_t *b=&g_array_index(e->drag_blocks,rrui_patch_block_t,i);
      g_free((gpointer)b->id);
   }
   g_array_free(e->drag_blocks,TRUE);
   e->drag_blocks=NULL;
}
static inline void rrui_gtk_patch_editor_drag_capture(rrui_gtk_patch_editor_t *e,
                                                         const char *anchor,
                                                         double pointer_x,double pointer_y) {
   rrui_gtk_patch_editor_drag_clear(e);
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || !count || count>4096 || !anchor)return;
   e->drag_blocks=g_array_new(FALSE,FALSE,sizeof(rrui_patch_block_t));
   rrui_patch_box_t *boxes=g_new0(rrui_patch_box_t,count);
   size_t anchor_index=count;
   for(size_t i=0;i<count;i++){
      rrui_patch_block_t block=nodes[i];
      block.id=g_strdup(nodes[i].id);
      g_array_append_val(e->drag_blocks,block);
      boxes[i]=(rrui_patch_box_t){.x=nodes[i].x,.y=nodes[i].y,
         .w=nodes[i].width,.h=nodes[i].height,
         .selected=nodes[i].id &&
            rrui_patch_selection_has(&e->selection,nodes[i].id)};
      if(nodes[i].id&&!strcmp(nodes[i].id,anchor))anchor_index=i;
   }
   if(anchor_index<count)
      e->group=rrui_patch_group_begin(boxes,count,anchor_index,pointer_x,pointer_y);
   g_free(boxes);
   if(!e->group) {
      rrui_gtk_patch_editor_drag_clear(e);
   } else if (e->backend.layout_begin) {
      e->backend.layout_begin(e->user);
   }
}
static inline void rrui_gtk_patch_editor_marquee_update(rrui_gtk_patch_editor_t *e) {
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || count>65536)return;
   e->selection=e->marquee_base;
   for(size_t i=0;i<count;i++){
      if(nodes[i].id && rrui_patch_marquee_contains(
             e->marquee_x0,e->marquee_y0,e->marquee_x1,e->marquee_y1,
             nodes[i].x,nodes[i].y,nodes[i].width,nodes[i].height))
         rrui_patch_selection_set(&e->selection,nodes[i].id,true);
   }
}
static inline gboolean rrui_gtk_patch_editor_key(GtkWidget *canvas,
                                                  GdkEventKey *event,gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   switch(rrui_gtk_patch_key_action(event)) {
      case RRUI_GTK_PATCH_KEY_CANCEL:
         e->marquee_active=FALSE;
         /* Movement previews are already applied to the host's layout.
          * Finish the transaction before discarding the drag controller,
          * including when Escape is used rather than button release. */
         if (e->group && e->backend.layout_end)
            e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
         rrui_patch_cancel(&e->drag);
         rrui_gtk_patch_editor_drag_clear(e);
         rrui_patch_selection_clear(&e->selection);
         break;
      case RRUI_GTK_PATCH_KEY_SELECT_ALL:
         rrui_gtk_patch_editor_select(e,RRUI_PATCH_SELECT_ALL);
         break;
      case RRUI_GTK_PATCH_KEY_UNDO:
         if (!e->backend.layout_undo || !e->backend.layout_undo(e->user)) return FALSE;
         break;
      case RRUI_GTK_PATCH_KEY_REDO:
         if (!e->backend.layout_redo || !e->backend.layout_redo(e->user)) return FALSE;
         break;
      default: return FALSE;
   }
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}
static inline gboolean rrui_gtk_patch_editor_press(GtkWidget *canvas,GdkEventButton *event,
                                                    gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(event->type==GDK_2BUTTON_PRESS && event->button==GDK_BUTTON_PRIMARY){
      if (e->kind==RRUI_VIEW_SCHEMATIC) return TRUE;
      double x=0.,y=0.;const char *id=NULL;
      rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
      if(e->backend.hit && e->backend.hit(x,y,&id,e->user)==RRUI_PATCH_BLOCK &&
         id && e->backend.command)
         return e->backend.command(RRUI_GTK_PATCH_BLOCK_PROPERTIES,id,x,y,e->user);
      return FALSE;
   }
   if(event->type!=GDK_BUTTON_PRESS)return FALSE;
   gtk_widget_grab_focus(canvas);
   if(event->button==GDK_BUTTON_SECONDARY){
      rrui_gtk_patch_editor_menu(e,event->x,event->y,(GdkEvent *)event);
      return TRUE;
   }
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,event->x,event->y,&gx,&gy);
   const char *id=NULL;
   rrui_patch_target_t target=e->backend.hit?e->backend.hit(gx,gy,&id,e->user):RRUI_PATCH_EMPTY;
   if (e->kind==RRUI_VIEW_SCHEMATIC && target!=RRUI_PATCH_BLOCK)
      target=RRUI_PATCH_EMPTY;
   g_clear_pointer(&e->drag_id,g_free);
   rrui_gtk_patch_editor_drag_clear(e);
   if(target==RRUI_PATCH_BLOCK && id && *id){
      rrui_patch_selection_click(&e->selection,id,
          (event->state&GDK_SHIFT_MASK)!=0,(event->state&GDK_CONTROL_MASK)!=0);
      e->drag_id=g_strdup(id);
      if(!(event->state&(GDK_SHIFT_MASK|GDK_CONTROL_MASK))) {
         const rrui_patch_block_t *nodes=NULL;
         size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
         for(size_t i=0;nodes&&i<count;i++)
            if(nodes[i].id&&!strcmp(nodes[i].id,id)){
               e->drag_origin_x=nodes[i].x;e->drag_origin_y=nodes[i].y;
               break;
            }
         rrui_gtk_patch_editor_drag_capture(e,id,gx,gy);
      }
   } else if(target==RRUI_PATCH_EMPTY) {
      if(event->button==GDK_BUTTON_PRIMARY && (event->state&GDK_SHIFT_MASK)){
         e->marquee_active=TRUE;
         e->marquee_base=e->selection;
         if(!(event->state&GDK_CONTROL_MASK))
            rrui_patch_selection_clear(&e->marquee_base);
         e->marquee_x0=e->marquee_x1=gx;
         e->marquee_y0=e->marquee_y1=gy;
      } else if(!(event->state&(GDK_SHIFT_MASK|GDK_CONTROL_MASK)))
         rrui_patch_selection_clear(&e->selection);
   }
   rrui_patch_pointer_down(&e->drag,&e->view,event->button,
        (event->state&GDK_MOD1_MASK)!=0,
        (event->state&GDK_SHIFT_MASK)!=0,target,event->x,event->y);
   if(e->marquee_active) e->drag.action=RRUI_PATCH_MARQUEE;
   rrui_gtk_patch_editor_redraw(e);
   return target!=RRUI_PATCH_EMPTY || e->drag.action!=RRUI_PATCH_IDLE;
}
static inline gboolean rrui_gtk_patch_editor_motion(GtkWidget *canvas,GdkEventMotion *event,
                                                     gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   double dx=0.,dy=0.;
   if(!rrui_patch_pointer_move(&e->drag,&e->view,event->x,event->y,&dx,&dy))
      return FALSE;
   if(e->marquee_active) {
      rrui_patch_to_graph(&e->view,event->x,event->y,
                          &e->marquee_x1,&e->marquee_y1);
      rrui_gtk_patch_editor_marquee_update(e);
   } else if(e->drag.action==RRUI_PATCH_MOVE && e->group &&
             e->drag_blocks && e->drag_blocks->len) {
      double x=0.,y=0.;
      rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
      rrui_patch_group_policy_t policy=e->move_policy;
      policy.zoom=e->view.zoom;
      policy.snap=e->view.snap;
      policy.grid=e->view.grid;
      if(policy.limit_x<=0.) policy.limit_x=fmax(e->view.width,1.);
      if(policy.limit_y<=0.) policy.limit_y=fmax(e->view.height,1.);
      if(rrui_patch_group_motion(e->group,x,y,
             (event->state&GDK_SHIFT_MASK)!=0,g_get_monotonic_time(),&policy)) {
         guint n=e->drag_blocks->len;
         rrui_patch_block_t *changed=g_new(rrui_patch_block_t,n);
         size_t count=0;
         for(guint i=0;i<n;i++){
            double nx=0.,ny=0.;
            bool moved=false;
            if(!rrui_patch_group_position(e->group,i,&nx,&ny,&moved) || !moved)
               continue;
            const rrui_patch_block_t *b=
               &g_array_index(e->drag_blocks,rrui_patch_block_t,i);
            changed[count]=*b;
            changed[count].x=nx;changed[count].y=ny;
            count++;
         }
         if(count && e->backend.move_group)
            e->backend.move_group(changed,count,e->user);
         else if(count==1 && e->backend.move)
            e->backend.move(changed[0].id,changed[0].x,
                            changed[0].y,e->user);
         g_free(changed);
      }
   }
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}
static inline gboolean rrui_gtk_patch_editor_release(GtkWidget *canvas,GdkEventButton *event,
                                                      gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(e->marquee_active && event->button==GDK_BUTTON_PRIMARY){
      e->marquee_active=FALSE;
      rrui_gtk_patch_editor_marquee_update(e);
      rrui_patch_cancel(&e->drag);
      rrui_gtk_patch_editor_redraw(e);
      return TRUE;
   }
   gboolean handled=rrui_patch_pointer_up(&e->drag,event->button);
   if(handled){
      if (e->group && e->backend.layout_end)
         e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
      rrui_gtk_patch_editor_drag_clear(e);
      g_clear_pointer(&e->drag_id,g_free);
      rrui_gtk_patch_editor_redraw(e);
   }
   return handled;
}
static inline void rrui_gtk_patch_editor_long_press(GtkGestureLongPress *gesture,
                                                    gdouble x,gdouble y,gpointer data) {
   (void)gesture;
   rrui_gtk_patch_editor_t *e=data;
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_patch_cancel(&e->drag);
   e->marquee_active=FALSE;
   rrui_gtk_patch_editor_drag_clear(e);
   rrui_gtk_patch_editor_menu(e,x,y,NULL);
}
static inline void rrui_gtk_patch_editor_destroy(GtkWidget *canvas,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   g_object_set_data(G_OBJECT(canvas),"rrui-patch-editor",NULL);
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_gtk_patch_editor_drag_clear(e);
   g_free(e->drag_id);
   g_free(e);
}
/* Switch view without sharing viewport state or retaining stale drag IDs.
 * Hosts must opt in to schematic mode and supply separate presentation
 * positions. No executable graph command is dispatched here. */
static inline bool rrui_gtk_patch_editor_set_view(rrui_gtk_patch_editor_t *e,rrui_gtk_patch_view_kind_t kind) {
   if (!e || (unsigned)kind>=RRUI_VIEW_COUNT) return false;
   if (kind==e->kind) return true;
   if (!e->backend.view_changed || !e->backend.view_changed(kind,e->user)) return false;
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_patch_cancel(&e->drag);
   rrui_gtk_patch_editor_drag_clear(e);
   g_clear_pointer(&e->drag_id,g_free);
   e->marquee_active=FALSE;
   rrui_patch_selection_clear(&e->selection);
   e->saved_views[e->kind]=e->view;
   e->kind=kind;
   e->view=e->saved_views[kind];
   rrui_gtk_patch_editor_redraw(e);
   return true;
}
static inline void rrui_gtk_patch_editor_set_grid(rrui_gtk_patch_editor_t *e,bool visible) {
   if (!e || e->kind==RRUI_VIEW_RACKBAY || e->grid_visible[e->kind]==visible) return;
   e->grid_visible[e->kind]=visible;
   if (e->backend.grid_changed) e->backend.grid_changed(e->kind,visible,e->user);
   rrui_gtk_patch_editor_redraw(e);
}
static inline GtkWidget *rrui_gtk_patch_editor_new(const rrui_gtk_patch_backend_t *backend,
                                                   void *user) {
   if(!backend || !backend->draw)return NULL;
   rrui_gtk_patch_editor_t *e=g_new0(rrui_gtk_patch_editor_t,1);
   e->backend=*backend;e->user=user;
   rrui_patch_view_init(&e->view);
   e->view.grid=20.;
   for (unsigned i=0;i<RRUI_VIEW_COUNT;i++) e->saved_views[i]=e->view;
   e->grid_visible[RRUI_VIEW_SCHEMATIC]=true;
   e->move_policy=(rrui_patch_group_policy_t){
      .grid=16.,.zoom=1.,.snap=true,.max_step_px=24.,
      .push_threshold=28.,.obstacles=RRUI_PATCH_HYBRID,
      .hybrid_delay_us=500000
   };
   e->canvas=gtk_drawing_area_new();
   g_object_set_data(G_OBJECT(e->canvas),"rrui-patch-editor",e);
   gtk_widget_set_can_focus(e->canvas,TRUE);
   gtk_widget_add_events(e->canvas,GDK_BUTTON_PRESS_MASK|GDK_BUTTON_RELEASE_MASK|
      GDK_POINTER_MOTION_MASK|GDK_SCROLL_MASK|GDK_SMOOTH_SCROLL_MASK);
   g_signal_connect(e->canvas,"draw",G_CALLBACK(rrui_gtk_patch_editor_draw),e);
   g_signal_connect(e->canvas,"button-press-event",G_CALLBACK(rrui_gtk_patch_editor_press),e);
   g_signal_connect(e->canvas,"button-release-event",G_CALLBACK(rrui_gtk_patch_editor_release),e);
   g_signal_connect(e->canvas,"motion-notify-event",G_CALLBACK(rrui_gtk_patch_editor_motion),e);
   g_signal_connect(e->canvas,"scroll-event",G_CALLBACK(rrui_gtk_patch_editor_scroll),e);
   g_signal_connect(e->canvas,"key-press-event",G_CALLBACK(rrui_gtk_patch_editor_key),e);
   GtkGesture *long_press=gtk_gesture_long_press_new(e->canvas);
   gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(long_press),FALSE);
   g_signal_connect(long_press,"pressed",G_CALLBACK(rrui_gtk_patch_editor_long_press),e);
   g_object_set_data_full(G_OBJECT(e->canvas),"rrui-long-press",long_press,g_object_unref);
   g_signal_connect(e->canvas,"destroy",G_CALLBACK(rrui_gtk_patch_editor_destroy),e);
   return e->canvas;
}
static inline rrui_gtk_patch_editor_t *rrui_gtk_patch_editor_get(GtkWidget *canvas) {
   /* Use g_object_set_data on the widget rather than assuming a GTK subclass. */
   return canvas?g_object_get_data(G_OBJECT(canvas),"rrui-patch-editor"):NULL;
}
#endif
