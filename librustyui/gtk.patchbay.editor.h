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
#include <librustyui/gtk.patchbay.page.h>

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
} rrui_gtk_patch_backend_t;

struct rrui_gtk_patch_editor {
   GtkWidget *canvas;
   rrui_patch_view_t view;
   rrui_patch_drag_t drag;
   rrui_patch_selection_t selection;
   rrui_gtk_patch_backend_t backend;
   void *user;
   char *drag_id;
   double drag_origin_x, drag_origin_y;
   gboolean suppress_click;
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
   if(e->backend.draw)e->backend.draw(cr,&e->view,e->user);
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
   if(e->backend.command)e->backend.command(RRUI_GTK_PATCH_PAGE_PROPERTIES,NULL,0,0,e->user);
}
static inline void rrui_gtk_patch_editor_menu_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_gtk_patch_command_t cmd=
      (rrui_gtk_patch_command_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action"));
   if(e->backend.command)e->backend.command(cmd,NULL,e->drag.start_x,e->drag.start_y,e->user);
}
static inline void rrui_gtk_patch_editor_menu(rrui_gtk_patch_editor_t *e,double sx,double sy,
                                               GdkEvent *event) {
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,sx,sy,&gx,&gy);
   e->drag.start_x=gx; e->drag.start_y=gy;
   GtkWidget *menu=gtk_menu_new();
   rrui_gtk_patch_menu_item(menu,"Add",RRUI_GTK_PATCH_ADD,
       G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   rrui_gtk_patch_view_menu(menu,
       G_CALLBACK(rrui_gtk_patch_editor_zoom_action),
       G_CALLBACK(rrui_gtk_patch_editor_select_action),
       G_CALLBACK(rrui_gtk_patch_editor_page_action),e);
   rrui_gtk_patch_menu_item(menu,"Refresh",RRUI_GTK_PATCH_REFRESH,
       G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   gtk_widget_show_all(menu);
   gtk_menu_popup_at_pointer(GTK_MENU(menu),event);
   g_signal_connect_swapped(menu,"selection-done",G_CALLBACK(gtk_widget_destroy),menu);
}
static inline gboolean rrui_gtk_patch_editor_press(GtkWidget *canvas,GdkEventButton *event,
                                                    gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(event->type!=GDK_BUTTON_PRESS)return FALSE;
   if(event->button==GDK_BUTTON_SECONDARY){
      rrui_gtk_patch_editor_menu(e,event->x,event->y,(GdkEvent *)event);
      return TRUE;
   }
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,event->x,event->y,&gx,&gy);
   const char *id=NULL;
   rrui_patch_target_t target=e->backend.hit?e->backend.hit(gx,gy,&id,e->user):RRUI_PATCH_EMPTY;
   g_clear_pointer(&e->drag_id,g_free);
   if(target==RRUI_PATCH_BLOCK && id && *id){
      rrui_patch_selection_click(&e->selection,id,
          (event->state&GDK_SHIFT_MASK)!=0,(event->state&GDK_CONTROL_MASK)!=0);
      e->drag_id=g_strdup(id);
      const rrui_patch_block_t *nodes=NULL;
      size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
      for(size_t i=0;nodes&&i<count;i++)
         if(nodes[i].id&&!strcmp(nodes[i].id,id)){
            e->drag_origin_x=nodes[i].x;e->drag_origin_y=nodes[i].y;
            break;
         }
   }else if(target==RRUI_PATCH_EMPTY && !(event->state&(GDK_SHIFT_MASK|GDK_CONTROL_MASK)))
      rrui_patch_selection_clear(&e->selection);
   rrui_patch_pointer_down(&e->drag,&e->view,event->button,
        (event->state&GDK_MOD1_MASK)!=0,
        (event->state&GDK_SHIFT_MASK)!=0,target,event->x,event->y);
   rrui_gtk_patch_editor_redraw(e);
   return target!=RRUI_PATCH_EMPTY || e->drag.action!=RRUI_PATCH_IDLE;
}
static inline gboolean rrui_gtk_patch_editor_motion(GtkWidget *canvas,GdkEventMotion *event,
                                                     gpointer data){
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   double dx=0,dy=0;
   if(!rrui_patch_pointer_move(&e->drag,&e->view,event->x,event->y,&dx,&dy))
      return FALSE;
   if(e->drag.action==RRUI_PATCH_MOVE&&e->drag_id&&e->backend.move){
      double sx=0,sy=0;
      rrui_patch_to_graph(&e->view,event->x,event->y,&sx,&sy);
      double ox=0,oy=0;
      rrui_patch_to_graph(&e->view,e->drag.start_x,e->drag.start_y,&ox,&oy);
      e->backend.move(e->drag_id,e->drag_origin_x+sx-ox,e->drag_origin_y+sy-oy,e->user);
   }
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}
static inline gboolean rrui_gtk_patch_editor_release(GtkWidget *canvas,GdkEventButton *event,
                                                      gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   gboolean handled=rrui_patch_pointer_up(&e->drag,event->button);
   if(handled){g_clear_pointer(&e->drag_id,g_free);rrui_gtk_patch_editor_redraw(e);}
   return handled;
}
static inline void rrui_gtk_patch_editor_long_press(GtkGestureLongPress *gesture,
                                                    gdouble x,gdouble y,gpointer data) {
   (void)gesture;
   rrui_gtk_patch_editor_t *e=data;
   rrui_patch_cancel(&e->drag);
   rrui_gtk_patch_editor_menu(e,x,y,NULL);
}
static inline void rrui_gtk_patch_editor_destroy(GtkWidget *canvas,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   g_object_set_data(G_OBJECT(canvas),"rrui-patch-editor",NULL);
   g_free(e->drag_id);
   g_free(e);
}
static inline GtkWidget *rrui_gtk_patch_editor_new(const rrui_gtk_patch_backend_t *backend,
                                                   void *user) {
   if(!backend || !backend->draw)return NULL;
   rrui_gtk_patch_editor_t *e=g_new0(rrui_gtk_patch_editor_t,1);
   e->backend=*backend;e->user=user;
   rrui_patch_view_init(&e->view);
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
