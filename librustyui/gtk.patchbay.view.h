/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_VIEW_H
#define RRUI_GTK_PATCHBAY_VIEW_H
#include <gtk/gtk.h>
#include <math.h>
#include <stdbool.h>
typedef enum {
   RRUI_VIEW_PATCHBAY, RRUI_VIEW_RACKBAY, RRUI_VIEW_SCHEMATIC, RRUI_VIEW_COUNT
} rrui_gtk_patch_view_kind_t;
const char *rrui_gtk_patch_view_name(rrui_gtk_patch_view_kind_t kind);
/* Draw in graph coordinates after applying the viewport transform.
 * A visual grid never changes the snap policy. Respect the Cairo clip
 * so huge or zoomed-out layouts don't cause unbounded paint work. */
void rrui_gtk_patch_grid_draw(cairo_t *cr,double step,double zoom,bool light);
GtkWidget *rrui_gtk_patch_view_selector(rrui_gtk_patch_view_kind_t kind,GCallback changed,gpointer user);
GtkWidget *rrui_gtk_patch_grid_toggle(bool active,GCallback changed,gpointer user);
/* Host-neutral preference adapter. The host owns its configuration store.
 * Read returns the effective preference (including its default). */
typedef bool (*rrui_gtk_grid_read_fn)(void *user);
typedef void (*rrui_gtk_grid_write_fn)(bool visible,void *user);
typedef struct {
   rrui_gtk_grid_read_fn read;
   rrui_gtk_grid_write_fn write;
   void *user;
} rrui_gtk_grid_adapter_t;
void rrui_gtk_grid_adapter_changed(GtkToggleButton *button,gpointer data);
void rrui_gtk_grid_adapter_map(GtkWidget *widget,gpointer data);
GtkWidget *rrui_gtk_patch_grid_control(rrui_gtk_grid_read_fn read,
   rrui_gtk_grid_write_fn write,void *user);
#endif

