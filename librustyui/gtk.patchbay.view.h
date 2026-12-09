/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_VIEW_H
#define RRUI_GTK_PATCHBAY_VIEW_H
#include <gtk/gtk.h>
#include <math.h>
#include <stdbool.h>
typedef enum {
   RRUI_VIEW_PATCHBAY, RRUI_VIEW_RACKBAY, RRUI_VIEW_SCHEMATIC, RRUI_VIEW_COUNT
} rrui_gtk_patch_view_kind_t;
static inline const char *rrui_gtk_patch_view_name(rrui_gtk_patch_view_kind_t kind) {
   static const char *const names[]={"patchbay","rackbay","schematic"};
   return (unsigned)kind<RRUI_VIEW_COUNT?names[kind]:names[0];
}
/* Draw in graph coordinates after applying the viewport transform.
 * A visual grid never changes the snap policy. Respect the Cairo clip
 * so huge or zoomed-out layouts don't cause unbounded paint work. */
static inline void rrui_gtk_patch_grid_draw(cairo_t *cr,double step,double zoom,bool light) {
   if (!cr || !isfinite(step) || step<=0. || !isfinite(zoom) || zoom<=0.) {
      return;
   }
   double x0,y0,x1,y1;
   cairo_clip_extents(cr,&x0,&y0,&x1,&y1);
   if (!isfinite(x0)||!isfinite(y0)||!isfinite(x1)||!isfinite(y1)) {
      return;
   }
   while (step*zoom<8. || (x1-x0)/step+(y1-y0)/step>2000.) {
      step*=2.;
      if (!isfinite(step)) return;
   }
   cairo_save(cr);
   cairo_set_source_rgba(cr,light?.22:.85,light?.28:.88,light?.25:.92,light?.16:.12);
   cairo_set_line_width(cr,1./zoom);
   for (double x=ceil(x0/step)*step;x<=x1;x+=step) {
      cairo_move_to(cr,x,y0);
      cairo_line_to(cr,x,y1);
      if (x+step<=x) break;
   }
   for (double y=ceil(y0/step)*step;y<=y1;y+=step) {
      cairo_move_to(cr,x0,y);
      cairo_line_to(cr,x1,y);
      if (y+step<=y) break;
   }
   cairo_stroke(cr);
   cairo_restore(cr);
}
static inline GtkWidget *rrui_gtk_patch_view_selector(rrui_gtk_patch_view_kind_t kind,GCallback changed,gpointer user) {
   GtkWidget *combo=gtk_combo_box_text_new();
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo),"patchbay","Patchbay");
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo),"rackbay","Rackbay");
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(combo),"schematic","Schematic");
   gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo),rrui_gtk_patch_view_name(kind));
   if (changed) g_signal_connect(combo,"changed",changed,user);
   return combo;
}
static inline GtkWidget *rrui_gtk_patch_grid_toggle(bool active,GCallback changed,gpointer user) {
   GtkWidget *check=gtk_check_button_new_with_label("Show grid");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check),active);
   gtk_widget_set_tooltip_text(check,"Visual alignment grid; independent of Snap to grid");
   if (changed) g_signal_connect(check,"toggled",changed,user);
   return check;
}
/* Host-neutral preference adapter. The host owns its configuration store.
 * Read returns the effective preference (including its default). */
typedef bool (*rrui_gtk_grid_read_fn)(void *user);
typedef void (*rrui_gtk_grid_write_fn)(bool visible,void *user);
typedef struct {
   rrui_gtk_grid_read_fn read;
   rrui_gtk_grid_write_fn write;
   void *user;
} rrui_gtk_grid_adapter_t;
static inline void rrui_gtk_grid_adapter_changed(GtkToggleButton *button,gpointer data) {
   rrui_gtk_grid_adapter_t *a=data;
   if (a->write) a->write(gtk_toggle_button_get_active(button),a->user);
}
static inline void rrui_gtk_grid_adapter_map(GtkWidget *widget,gpointer data) {
   rrui_gtk_grid_adapter_t *a=data;
   if (!a->read) return;
   g_signal_handlers_block_by_func(widget,G_CALLBACK(rrui_gtk_grid_adapter_changed),a);
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget),a->read(a->user));
   g_signal_handlers_unblock_by_func(widget,G_CALLBACK(rrui_gtk_grid_adapter_changed),a);
}
static inline GtkWidget *rrui_gtk_patch_grid_control(rrui_gtk_grid_read_fn read,
   rrui_gtk_grid_write_fn write,void *user) {
   rrui_gtk_grid_adapter_t *a=g_new(rrui_gtk_grid_adapter_t,1);
   *a=(rrui_gtk_grid_adapter_t){read,write,user};
   GtkWidget *w=rrui_gtk_patch_grid_toggle(read?read(user):false,NULL,NULL);
   g_object_set_data_full(G_OBJECT(w),"rrui-grid-adapter",a,g_free);
   g_signal_connect(w,"toggled",G_CALLBACK(rrui_gtk_grid_adapter_changed),a);
   g_signal_connect(w,"map",G_CALLBACK(rrui_gtk_grid_adapter_map),a);
   return w;
}
#endif

