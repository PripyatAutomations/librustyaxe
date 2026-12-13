/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_CONTROLS_H
#define RRUI_GTK_PATCHBAY_CONTROLS_H
/* Shared patchbay GTK3 controls. Routing defines the interaction policy;
 * an embedding program supplies callbacks for its graph authority. */
#include <gtk/gtk.h>
#include <math.h>
#include <librustyui/patchbay.arrange.h>
#include <librustyui/patchbay.menu.h>
#include <librustyui/gtk.patchbay.page.h>


/* Shared per-view visual grid controls, independent of snapping and graph data.
 * Hosts own preferences; the same widgets serve local and server routing. */
typedef bool (*rrui_gtk_grid_visible_read_fn)(unsigned view,void *user);
typedef double (*rrui_gtk_grid_size_read_fn)(unsigned view,void *user);
typedef void (*rrui_gtk_grid_visible_write_fn)(unsigned view,bool visible,void *user);
typedef void (*rrui_gtk_grid_size_write_fn)(unsigned view,double size,void *user);
typedef struct {
   unsigned view;
   void *user;
   rrui_gtk_grid_visible_write_fn show;
   rrui_gtk_grid_size_write_fn size;
} rrui_gtk_grid_entry_t;
static inline void rrui_gtk_grid_entry_show(GtkToggleButton *button,gpointer data) {
   rrui_gtk_grid_entry_t *entry=data;
   if (entry->show) entry->show(entry->view,gtk_toggle_button_get_active(button),entry->user);
}
static inline void rrui_gtk_grid_entry_size(GtkSpinButton *spin,gpointer data) {
   rrui_gtk_grid_entry_t *entry=data;
   if (entry->size) entry->size(entry->view,gtk_spin_button_get_value(spin),entry->user);
}
static inline GtkWidget *rrui_gtk_patch_grid_preferences(
      rrui_gtk_grid_visible_read_fn get_show,rrui_gtk_grid_size_read_fn get_size,
      rrui_gtk_grid_visible_write_fn set_show,rrui_gtk_grid_size_write_fn set_size,
      void *user) {
   GtkWidget *button=gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(button),"Grid ▸");
   GtkWidget *popover=gtk_popover_new(button);
   GtkWidget *table=gtk_grid_new();
   gtk_container_set_border_width(GTK_CONTAINER(table),8);
   gtk_grid_set_row_spacing(GTK_GRID(table),5);
   gtk_grid_set_column_spacing(GTK_GRID(table),8);
   const char *names[]={"Patchbay","Rackbay","Schematic"};
   for (unsigned i=0;i<G_N_ELEMENTS(names);i++) {
      GtkWidget *label=gtk_label_new(names[i]);
      gtk_label_set_xalign(GTK_LABEL(label),0.);
      GtkWidget *visible=gtk_check_button_new_with_label("Show grid");
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(visible),
                                    get_show?get_show(i,user):true);
      GtkWidget *size=gtk_spin_button_new_with_range(8.,128.,4.);
      gtk_spin_button_set_value(GTK_SPIN_BUTTON(size),
                                 get_size?get_size(i,user):20.);
      gtk_widget_set_tooltip_text(size,"Grid spacing in canvas units");
      rrui_gtk_grid_entry_t *show_data=g_new0(rrui_gtk_grid_entry_t,1);
      *show_data=(rrui_gtk_grid_entry_t){i,user,set_show,set_size};
      rrui_gtk_grid_entry_t *size_data=g_new0(rrui_gtk_grid_entry_t,1);
      *size_data=*show_data;
      g_signal_connect(visible,"toggled",G_CALLBACK(rrui_gtk_grid_entry_show),show_data);
      g_signal_connect(size,"value-changed",G_CALLBACK(rrui_gtk_grid_entry_size),size_data);
      g_object_set_data_full(G_OBJECT(visible),"rrui-grid-entry",show_data,g_free);
      g_object_set_data_full(G_OBJECT(size),"rrui-grid-entry",size_data,g_free);
      gtk_grid_attach(GTK_GRID(table),label,0,i,1,1);
      gtk_grid_attach(GTK_GRID(table),visible,1,i,1,1);
      gtk_grid_attach(GTK_GRID(table),size,2,i,1,1);
   }
   gtk_container_add(GTK_CONTAINER(popover),table);
   gtk_widget_show_all(table);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(button),popover);
   return button;
}

/* Discrete wheel zooms (as in Routing); smooth wheel pans. Shift pans
 * horizontally, and Ctrl explicitly zooms for either input device. */
typedef enum {
   RRUI_GTK_PATCH_SCROLL_IGNORE = 0,
   RRUI_GTK_PATCH_SCROLL_PAN,
   RRUI_GTK_PATCH_SCROLL_ZOOM
} rrui_gtk_patch_scroll_mode_t;
typedef struct {
   rrui_gtk_patch_scroll_mode_t mode;
   double dx, dy, factor;
} rrui_gtk_patch_scroll_t;
rrui_gtk_patch_scroll_t
rrui_gtk_patch_scroll_parse(const GdkEventScroll *event);
double rrui_gtk_patch_zoom_clamp(double value);
double rrui_gtk_patch_zoom_step(double current, int direction);

/* One menu hierarchy, captions and action IDs for both graph authorities.
 * The action callback receives "rr-arrange-action" as an enum integer. */
void rrui_gtk_patch_arrange_menu(GtkWidget *menu,
                                                GCallback action, gpointer user);

/* One Send to Page submenu. Stable selections remain GTK-owned until the
 * menu closes, even if either host refreshes its graph while it is open. */
GtkWidget *rrui_gtk_patch_send_to_page_menu(
      GtkWidget *menu, const rrui_gtk_patch_page_item_t *pages,
      size_t count, unsigned current_page, const char *target_id,
      GPtrArray *selected_ids, GCallback activate, gpointer user);

/* Common wire-menu UI: the graph adapter supplies selected IDs, authority
 * and callbacks. The returned items are borrowed GTK children; adapters can
 * attach stable-ID arrays to the relevant items with g_object_set_data_full. */
typedef struct {
   GtkWidget *disconnect, *highlight, *duplicate;
} rrui_gtk_patch_wire_items_t;
rrui_gtk_patch_wire_items_t rrui_gtk_patch_wires_menu(
      GtkWidget *menu, rrui_patch_menu_state_t policy,
      gboolean can_disconnect, gboolean all_highlighted,
      GCallback on_disconnect, GCallback on_highlight,
      GCallback on_duplicate, gpointer user);

/* Routing's pin-color legend is the canonical one, including COS/serial.
 * Never imply a COS detection is a transmit/PTT assertion. */
gboolean rrui_gtk_patch_legend_sample(GtkWidget *sample,
                                                      cairo_t *cr, gpointer user);
GtkWidget *rrui_gtk_patch_legend_new(void);

/* Uniform keyboard gesture decoding. The host applies the command to
 * its own graph or annotation history; RustyUI decides the shortcut. */
typedef enum {
   RRUI_GTK_PATCH_KEY_NONE = 0,
   RRUI_GTK_PATCH_KEY_SELECT_ALL,
   RRUI_GTK_PATCH_KEY_CANCEL,
   RRUI_GTK_PATCH_KEY_UNDO,
   RRUI_GTK_PATCH_KEY_REDO
} rrui_gtk_patch_key_action_t;
rrui_gtk_patch_key_action_t
rrui_gtk_patch_key_action(const GdkEventKey *event);

/* Keyboard navigation stays presentation-only: each host chooses whether
 * to pan its viewport or move selected blocks. Numpad diagonals work with
 * NumLock on (KP_1..9) and off (KP_Home, KP_Prior, etc). */
typedef struct {
   gint dx, dy;
   gboolean toggle_move;
} rrui_gtk_patch_navigation_t;
static inline rrui_gtk_patch_navigation_t
rrui_gtk_patch_navigation(const GdkEventKey *event) {
   rrui_gtk_patch_navigation_t nav = {0};
   if (!event || (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK)))
      return nav;
   switch (event->keyval) {
      case GDK_KEY_Return: case GDK_KEY_KP_Enter:
         nav.toggle_move = TRUE; break;
      case GDK_KEY_Left: case GDK_KEY_KP_Left: case GDK_KEY_KP_4:
         nav.dx = -1; break;
      case GDK_KEY_Right: case GDK_KEY_KP_Right: case GDK_KEY_KP_6:
         nav.dx = 1; break;
      case GDK_KEY_Up: case GDK_KEY_KP_Up: case GDK_KEY_KP_8:
         nav.dy = -1; break;
      case GDK_KEY_Down: case GDK_KEY_KP_Down: case GDK_KEY_KP_2:
         nav.dy = 1; break;
      case GDK_KEY_KP_7: case GDK_KEY_KP_Home:
         nav.dx = -1; nav.dy = -1; break;
      case GDK_KEY_KP_9: case GDK_KEY_KP_Prior:
         nav.dx = 1; nav.dy = -1; break;
      case GDK_KEY_KP_1: case GDK_KEY_KP_End:
         nav.dx = -1; nav.dy = 1; break;
      case GDK_KEY_KP_3: case GDK_KEY_KP_Next:
         nav.dx = 1; nav.dy = 1; break;
      default: break;
   }
   return nav;
}

/* Shared Block Movement preferences. Local/remote adapters read and persist
 * settings; this widget only owns the common form and input callbacks. */
typedef struct {
   GtkWidget *button, *snap, *obstacles, *pressure;
} rrui_gtk_patch_movement_controls_t;
rrui_gtk_patch_movement_controls_t
rrui_gtk_patch_movement_settings(GtkWidget *parent, gboolean snap_enabled,
                                 unsigned obstacle_mode, double push_threshold,
                                 GCallback on_snap, GCallback on_obstacle,
                                 GCallback on_push, gpointer user);

typedef struct {
   GtkWidget *enabled, *capture, *release, *speed;
} rrui_gtk_patch_docking_controls_t;
/* Shared layout-only magnetic docking configuration controls. */
rrui_gtk_patch_docking_controls_t rrui_gtk_patch_docking_settings(
   GtkWidget *parent, gboolean enabled, double capture_px,
   double release_px, double speed_px_s, GCallback changed, gpointer user);

/* Same compact footer for both hosts. The parent chooses placement, but
 * all widget creation and event wiring stays in RustyUI. */
typedef struct {
   GtkWidget *bar, *slider, *colors, *zoom_out, *zoom_in, *zoom_popup, *zoom_reset;
} rrui_gtk_patch_zoom_bar_t;
rrui_gtk_patch_zoom_bar_t rrui_gtk_patch_zoom_bar_new(
      double initial_zoom, GCallback step, GCallback reset,
      GCallback changed, gpointer user);
/* Reusable local/server Routing Wire Settings popover. Only UI lives
 * here: the embedding host persists values and applies them to a renderer.
 * Defaults and bounds match rr_gtk_graph_set_shadows(). */
typedef struct {
   GtkWidget *button, *sag, *knob, *shadows_enabled;
   GtkWidget *block_size, *block_offset, *wire_size, *wire_offset;
} rrui_gtk_patch_wire_settings_t;
rrui_gtk_patch_wire_settings_t rrui_gtk_patch_wire_settings(
      GtkWidget *parent, double sag, gboolean knob_visible,
      double block_size, double block_offset, double wire_size, double wire_offset,
      gboolean shadows_enabled);
#endif
