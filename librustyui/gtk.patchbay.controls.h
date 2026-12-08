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
static inline rrui_gtk_patch_scroll_t
rrui_gtk_patch_scroll_parse(const GdkEventScroll *event) {
   rrui_gtk_patch_scroll_t s = {0};
   if (!event) return s;
   switch (event->direction) {
      case GDK_SCROLL_UP: s.dy = -1.; break;
      case GDK_SCROLL_DOWN: s.dy = 1.; break;
      case GDK_SCROLL_LEFT: s.dx = -1.; break;
      case GDK_SCROLL_RIGHT: s.dx = 1.; break;
      case GDK_SCROLL_SMOOTH:
         s.dx = event->delta_x; s.dy = event->delta_y; break;
      default: return s;
   }
   if (!isfinite(s.dx) || !isfinite(s.dy)) {
      s.dx = s.dy = 0.;
      return s;
   }
   if (!(event->state & GDK_CONTROL_MASK) &&
       (event->direction == GDK_SCROLL_SMOOTH ||
        (event->state & GDK_SHIFT_MASK) || s.dx != 0.)) {
      s.mode = RRUI_GTK_PATCH_SCROLL_PAN;
      if (event->state & GDK_SHIFT_MASK) {
         s.dx += s.dy;
         s.dy = 0.;
      }
   } else {
      double step = s.dy ? -s.dy : -s.dx;
      if (step) {
         s.mode = RRUI_GTK_PATCH_SCROLL_ZOOM;
         s.factor = pow(1.12, step);
      }
   }
   return s;
}
static inline double rrui_gtk_patch_zoom_clamp(double value) {
   return isfinite(value) ? fmax(.10, fmin(6., value)) : 1.;
}
static inline double rrui_gtk_patch_zoom_step(double current, int direction) {
   return rrui_gtk_patch_zoom_clamp(current *
      (direction > 0 ? 1.25 : direction < 0 ? 1. / 1.25 : 1.));
}

/* One menu hierarchy, captions and action IDs for both graph authorities.
 * The action callback receives "rr-arrange-action" as an enum integer. */
static inline void rrui_gtk_patch_arrange_menu(GtkWidget *menu,
                                                GCallback action, gpointer user) {
   static const struct {
      const char *label;
      rrui_patch_arrange_action_t value;
   } entries[] = {
      {"Left",RRUI_PATCH_ALIGN_LEFT},
      {"Right",RRUI_PATCH_ALIGN_RIGHT},
      {"Top",RRUI_PATCH_ALIGN_TOP},
      {"Bottom",RRUI_PATCH_ALIGN_BOTTOM},
      {"Horizontal Centers",RRUI_PATCH_ALIGN_HCENTER},
      {"Vertical Centers",RRUI_PATCH_ALIGN_VCENTER},
      {"Horizontally",RRUI_PATCH_DISTRIBUTE_HORIZONTAL},
      {"Vertically",RRUI_PATCH_DISTRIBUTE_VERTICAL},
      {"Compact Horizontally",RRUI_PATCH_PACK_HORIZONTAL},
      {"Compact Vertically",RRUI_PATCH_PACK_VERTICAL}
   };
   static const char *sections[] = {"Align","Distribute","Arrange"};
   static const guint cutoffs[] = {0,6,8,10};
   for (guint section = 0; section < G_N_ELEMENTS(sections); section++) {
      GtkWidget *parent = gtk_menu_item_new_with_label(sections[section]);
      GtkWidget *sub = gtk_menu_new();
      gtk_menu_item_set_submenu(GTK_MENU_ITEM(parent),sub);
      for (guint i = cutoffs[section]; i < cutoffs[section+1]; i++) {
         GtkWidget *entry = gtk_menu_item_new_with_label(entries[i].label);
         g_object_set_data(G_OBJECT(entry),"rr-arrange-action",
                           GINT_TO_POINTER(entries[i].value));
         if (action) g_signal_connect(entry,"activate",action,user);
         gtk_menu_shell_append(GTK_MENU_SHELL(sub),entry);
      }
      gtk_menu_shell_append(GTK_MENU_SHELL(menu),parent);
   }
}

/* One Send to Page submenu. Stable selections remain GTK-owned until the
 * menu closes, even if either host refreshes its graph while it is open. */
static inline GtkWidget *rrui_gtk_patch_send_to_page_menu(
      GtkWidget *menu, const rrui_gtk_patch_page_item_t *pages,
      size_t count, unsigned current_page, const char *target_id,
      GPtrArray *selected_ids, GCallback activate, gpointer user) {
   if (!GTK_IS_MENU_SHELL(menu)) return NULL;
   GtkWidget *root = gtk_menu_item_new_with_label("Send to Page");
   GtkWidget *sub = gtk_menu_new();
   gtk_menu_item_set_submenu(GTK_MENU_ITEM(root),sub);
   gboolean has_target = (target_id && *target_id) ||
                         (selected_ids && selected_ids->len);
   gtk_widget_set_sensitive(root,has_target && count > 1);
   for (size_t i = 0; pages && i < count; i++) {
      if (!pages[i].id) continue;
      char *label = pages[i].name && *pages[i].name ?
         g_strdup_printf("Page %u: %s",pages[i].id,pages[i].name) :
         g_strdup_printf("Page %u",pages[i].id);
      GtkWidget *option = gtk_menu_item_new_with_label(label);
      g_free(label);
      gtk_widget_set_sensitive(option,has_target && pages[i].id != current_page);
      if (pages[i].description && *pages[i].description)
         gtk_widget_set_tooltip_text(option,pages[i].description);
      g_object_set_data(G_OBJECT(option),"rrui-page",
                        GUINT_TO_POINTER(pages[i].id));
      if (target_id && *target_id)
         g_object_set_data_full(G_OBJECT(option),"rrui-page-target",
                                g_strdup(target_id),g_free);
      if (selected_ids)
         g_object_set_data_full(G_OBJECT(option),"rrui-page-selection",
               g_ptr_array_ref(selected_ids),(GDestroyNotify)g_ptr_array_unref);
      if (activate) g_signal_connect(option,"activate",activate,user);
      gtk_menu_shell_append(GTK_MENU_SHELL(sub),option);
   }
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),root);
   return root;
}

/* Common wire-menu UI: the graph adapter supplies selected IDs, authority
 * and callbacks. The returned items are borrowed GTK children; adapters can
 * attach stable-ID arrays to the relevant items with g_object_set_data_full. */
typedef struct {
   GtkWidget *disconnect, *highlight, *duplicate;
} rrui_gtk_patch_wire_items_t;
static inline rrui_gtk_patch_wire_items_t rrui_gtk_patch_wires_menu(
      GtkWidget *menu, rrui_patch_menu_state_t policy,
      gboolean can_disconnect, gboolean all_highlighted,
      GCallback on_disconnect, GCallback on_highlight,
      GCallback on_duplicate, gpointer user) {
   rrui_gtk_patch_wire_items_t out = {0};
   GtkWidget *head = gtk_menu_item_new_with_label("Wires");
   GtkWidget *sub = gtk_menu_new();
   gtk_menu_item_set_submenu(GTK_MENU_ITEM(head),sub);
   GtkWidget *automatic = gtk_menu_item_new_with_label("Auto-Connect");
   gtk_widget_set_sensitive(automatic,
      rrui_patch_menu_enabled(RRUI_PATCH_WIRE_AUTOCONNECT,policy));
   gtk_widget_set_tooltip_text(automatic,
      "Disabled until a type-safe auto-router is available.");
   gtk_menu_shell_append(GTK_MENU_SHELL(sub),automatic);

   out.disconnect = gtk_menu_item_new_with_label("Disconnect All");
   gtk_widget_set_sensitive(out.disconnect,can_disconnect &&
      rrui_patch_menu_enabled(RRUI_PATCH_WIRE_DISCONNECT_ALL,policy));
   gtk_widget_set_tooltip_text(out.disconnect,
      "Disconnect supported links to these blocks; other links remain unchanged.");
   if (on_disconnect)
      g_signal_connect(out.disconnect,"activate",on_disconnect,user);
   gtk_menu_shell_append(GTK_MENU_SHELL(sub),out.disconnect);

   out.highlight = gtk_check_menu_item_new_with_label("Highlight");
   gtk_widget_set_sensitive(out.highlight,
      rrui_patch_menu_enabled(RRUI_PATCH_WIRE_HIGHLIGHT,policy));
   gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(out.highlight),
                                  all_highlighted);
   if (on_highlight)
      g_signal_connect(out.highlight,"toggled",on_highlight,user);
   gtk_menu_shell_append(GTK_MENU_SHELL(sub),out.highlight);
   gtk_widget_set_sensitive(head,policy.selected_blocks>0);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),head);

   out.duplicate = gtk_menu_item_new_with_label(
      policy.selected_blocks==1 ? "Duplicate Block" : "Duplicate Selected Blocks");
   const gboolean clonable =
      rrui_patch_menu_enabled(RRUI_PATCH_DUPLICATE_BLOCK,policy);
   gtk_widget_set_sensitive(out.duplicate,clonable);
   if (!clonable)
      gtk_widget_set_tooltip_text(out.duplicate,
         "This block has no safe independent-instance factory.");
   if (on_duplicate)
      g_signal_connect(out.duplicate,"activate",on_duplicate,user);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),out.duplicate);
   return out;
}

/* Routing's pin-color legend is the canonical one, including COS/serial.
 * Never imply a COS detection is a transmit/PTT assertion. */
static inline gboolean rrui_gtk_patch_legend_sample(GtkWidget *sample,
                                                      cairo_t *cr, gpointer user) {
   const guint index = GPOINTER_TO_UINT(user);
   static const char *colors[] = {
      "#57c7ed","#bb7aff","#f53333","#f5a645",
      "#3dd661","#101214","#ffdf21"
   };
   if (index >= G_N_ELEMENTS(colors)) return FALSE;
   double w = gtk_widget_get_allocated_width(sample);
   double h = gtk_widget_get_allocated_height(sample);
   GtkStyleContext *style = gtk_widget_get_style_context(sample);
   gtk_render_background(style,cr,0,0,w,h);
   GdkRGBA tint = {0};
   if (!gdk_rgba_parse(&tint,colors[index])) return TRUE;
   cairo_set_source_rgba(cr,tint.red,tint.green,tint.blue,1.);
   if (index == 5) {
      GdkRGBA ink = {0};
      gtk_style_context_get_color(style,GTK_STATE_FLAG_NORMAL,&ink);
      cairo_set_source_rgba(cr,ink.red,ink.green,ink.blue,.65);
      cairo_set_line_width(cr,4.);
      cairo_move_to(cr,7,h/2.); cairo_line_to(cr,w-7,h/2.);
      cairo_stroke(cr);
      cairo_set_source_rgba(cr,tint.red,tint.green,tint.blue,1.);
   }
   cairo_set_line_width(cr,3.);
   cairo_move_to(cr,7,h/2.); cairo_line_to(cr,w-7,h/2.);
   cairo_stroke(cr);
   return TRUE;
}
static inline GtkWidget *rrui_gtk_patch_legend_new(void) {
   static const char *names[] = {
      "Blue · mono / left-channel PCM",
      "Purple · right-channel PCM",
      "Red · PTT control signal",
      "Orange dashed · bypass / fallback",
      "Green · effect / parameter control",
      "Black dashed · local CAT / GPS serial binding",
      "Yellow · COS (carrier or sync detected)"
   };
   GtkWidget *grid = gtk_grid_new();
   gtk_container_set_border_width(GTK_CONTAINER(grid),14);
   gtk_grid_set_row_spacing(GTK_GRID(grid),9);
   gtk_grid_set_column_spacing(GTK_GRID(grid),12);
   for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
      GtkWidget *sample = gtk_drawing_area_new();
      gtk_widget_set_size_request(sample,46,22);
      g_signal_connect(sample,"draw",
                       G_CALLBACK(rrui_gtk_patch_legend_sample),GUINT_TO_POINTER(i));
      gtk_widget_set_halign(sample,GTK_ALIGN_START);
      GtkWidget *label = gtk_label_new(names[i]);
      gtk_label_set_xalign(GTK_LABEL(label),0.);
      gtk_grid_attach(GTK_GRID(grid),sample,0,i,1,1);
      gtk_grid_attach(GTK_GRID(grid),label,1,i,1,1);
   }
   GtkWidget *hint = gtk_label_new(
      "Chevron arrows show signal direction: inputs point into blocks, outputs point out.\n"
      "COS is a logical receive detector, not PTT or TX state.\n"
      "AM/FM and synchronized modes expose COS only when detection is available.");
   gtk_label_set_xalign(GTK_LABEL(hint),0.);
   gtk_label_set_line_wrap(GTK_LABEL(hint),TRUE);
   gtk_grid_attach(GTK_GRID(grid),hint,0,G_N_ELEMENTS(names),2,1);
   return grid;
}

/* Uniform keyboard gesture decoding. The host applies the command to
 * its own graph or annotation history; RustyUI decides the shortcut. */
typedef enum {
   RRUI_GTK_PATCH_KEY_NONE = 0,
   RRUI_GTK_PATCH_KEY_SELECT_ALL,
   RRUI_GTK_PATCH_KEY_CANCEL,
   RRUI_GTK_PATCH_KEY_UNDO,
   RRUI_GTK_PATCH_KEY_REDO
} rrui_gtk_patch_key_action_t;
static inline rrui_gtk_patch_key_action_t
rrui_gtk_patch_key_action(const GdkEventKey *event) {
   if (!event) return RRUI_GTK_PATCH_KEY_NONE;
   if (event->keyval == GDK_KEY_Escape) return RRUI_GTK_PATCH_KEY_CANCEL;
   if (!(event->state & GDK_CONTROL_MASK)) return RRUI_GTK_PATCH_KEY_NONE;
   if ((event->state & GDK_SHIFT_MASK) &&
       (event->keyval == GDK_KEY_a || event->keyval == GDK_KEY_A))
      return RRUI_GTK_PATCH_KEY_SELECT_ALL;
   if (event->keyval == GDK_KEY_y || event->keyval == GDK_KEY_Y)
      return RRUI_GTK_PATCH_KEY_REDO;
   if (event->keyval == GDK_KEY_z || event->keyval == GDK_KEY_Z)
      return event->state & GDK_SHIFT_MASK ?
         RRUI_GTK_PATCH_KEY_REDO : RRUI_GTK_PATCH_KEY_UNDO;
   return RRUI_GTK_PATCH_KEY_NONE;
}

/* Shared Block Movement preferences. Local/remote adapters read and persist
 * settings; this widget only owns the common form and input callbacks. */
typedef struct {
   GtkWidget *button, *snap, *obstacles, *pressure;
} rrui_gtk_patch_movement_controls_t;
static inline rrui_gtk_patch_movement_controls_t
rrui_gtk_patch_movement_settings(GtkWidget *parent, gboolean snap_enabled,
                                 unsigned obstacle_mode, double push_threshold,
                                 GCallback on_snap, GCallback on_obstacle,
                                 GCallback on_push, gpointer user) {
   rrui_gtk_patch_movement_controls_t c = {0};
   c.button = gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(c.button),"Block Movement ▸");
   gtk_widget_set_tooltip_text(c.button,
      "Snap to grid, obstacle avoidance, shove mode and push resistance");
   GtkWidget *popover = gtk_popover_new(c.button);
   GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
   gtk_container_set_border_width(GTK_CONTAINER(box),8);
   c.snap = gtk_check_button_new_with_label("Snap to grid");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c.snap),snap_enabled);
   gtk_widget_set_tooltip_text(c.snap,
      "20px grid; hold Shift while dragging for precise placement");
   if (on_snap) g_signal_connect(c.snap,"toggled",on_snap,user);
   gtk_box_pack_start(GTK_BOX(box),c.snap,FALSE,FALSE,0);
   GtkWidget *obstacle_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
   GtkWidget *obstacle_label = gtk_label_new("Block obstacles");
   c.obstacles = gtk_combo_box_text_new();
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(c.obstacles),
      "glide","Glide past (gravity)");
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(c.obstacles),
      "shove","Shove neighbors");
   gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(c.obstacles),
      "hybrid","Avoid, then shove (default)");
   gtk_combo_box_set_active_id(GTK_COMBO_BOX(c.obstacles),
      obstacle_mode == 0 ? "glide" : obstacle_mode == 1 ? "shove" : "hybrid");
   if (on_obstacle) g_signal_connect(c.obstacles,"changed",on_obstacle,user);
   gtk_box_pack_start(GTK_BOX(obstacle_row),obstacle_label,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(obstacle_row),c.obstacles,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),obstacle_row,FALSE,FALSE,3);
   GtkWidget *pressure_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
   GtkWidget *pressure_label = gtk_label_new("Push resistance (px)");
   c.pressure = gtk_spin_button_new_with_range(8.,96.,4.);
   gtk_spin_button_set_value(GTK_SPIN_BUTTON(c.pressure),push_threshold);
   if (on_push) g_signal_connect(c.pressure,"value-changed",on_push,user);
   gtk_box_pack_start(GTK_BOX(pressure_row),pressure_label,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(pressure_row),c.pressure,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),pressure_row,FALSE,FALSE,3);
   GtkWidget *help = gtk_label_new(
      "Hybrid glides around obstacles before shoving under pressure.\n"
      "Avoid never moves neighbors; Shove pushes after brief resistance.\n"
      "Edge scrolling is controlled in View Navigation.");
   gtk_label_set_xalign(GTK_LABEL(help),0.);
   gtk_box_pack_start(GTK_BOX(box),help,FALSE,FALSE,3);
   gtk_container_add(GTK_CONTAINER(popover),box);
   gtk_widget_show_all(box);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(c.button),popover);
   gtk_box_pack_start(GTK_BOX(parent),c.button,FALSE,FALSE,0);
   return c;
}

/* Same compact footer for both hosts. The parent chooses placement, but
 * all widget creation and event wiring stays in RustyUI. */
typedef struct {
   GtkWidget *bar, *slider, *colors, *zoom_out, *zoom_in, *zoom_popup, *zoom_reset;
} rrui_gtk_patch_zoom_bar_t;
static inline rrui_gtk_patch_zoom_bar_t rrui_gtk_patch_zoom_bar_new(
      double initial_zoom, GCallback step, GCallback reset,
      GCallback changed, gpointer user) {
   rrui_gtk_patch_zoom_bar_t z = {0};
   z.bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL,3);
   gtk_widget_set_halign(z.bar,GTK_ALIGN_END);
   z.colors = gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(z.colors),"Pin colors");
   gtk_widget_set_tooltip_text(z.colors,
      "Patchbay pin and wire color legend, including COS");
   GtkWidget *colors_popover = gtk_popover_new(z.colors);
   GtkWidget *legend = rrui_gtk_patch_legend_new();
   gtk_container_add(GTK_CONTAINER(colors_popover),legend);
   gtk_widget_show_all(legend);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(z.colors),colors_popover);
   gtk_widget_set_size_request(z.colors,80,30);
   gtk_box_pack_start(GTK_BOX(z.bar),z.colors,FALSE,FALSE,0);

   z.zoom_out = gtk_button_new_from_icon_name("zoom-out-symbolic",GTK_ICON_SIZE_BUTTON);
   z.zoom_in = gtk_button_new_from_icon_name("zoom-in-symbolic",GTK_ICON_SIZE_BUTTON);
   z.zoom_popup = gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(z.zoom_popup),"Zoom");
   z.zoom_reset = gtk_button_new_with_label("100%");
   GtkWidget *zoom_popover = gtk_popover_new(z.zoom_popup);
   GtkWidget *pop_box = gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
   gtk_container_set_border_width(GTK_CONTAINER(pop_box),12);
   z.slider = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL,.10,6.,.05);
   gtk_widget_set_size_request(z.slider,230,44);
   gtk_scale_set_draw_value(GTK_SCALE(z.slider),TRUE);
   gtk_range_set_value(GTK_RANGE(z.slider),
                       rrui_gtk_patch_zoom_clamp(initial_zoom));
   gtk_box_pack_start(GTK_BOX(pop_box),z.slider,FALSE,FALSE,0);
   gtk_container_add(GTK_CONTAINER(zoom_popover),pop_box);
   gtk_widget_show_all(pop_box);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(z.zoom_popup),zoom_popover);

   GtkWidget *buttons[] = {z.zoom_out,z.zoom_popup,z.zoom_in,z.zoom_reset};
   for (guint i = 0; i < G_N_ELEMENTS(buttons); i++) {
      gtk_widget_set_size_request(buttons[i],40,30);
      gtk_box_pack_start(GTK_BOX(z.bar),buttons[i],FALSE,FALSE,0);
   }
   if (step) {
      g_signal_connect(z.zoom_out,"clicked",step,GINT_TO_POINTER(-1));
      g_signal_connect(z.zoom_in,"clicked",step,GINT_TO_POINTER(1));
   }
   if (reset) g_signal_connect(z.zoom_reset,"clicked",reset,user);
   if (changed) g_signal_connect(z.slider,"value-changed",changed,user);
   gtk_widget_set_tooltip_text(z.zoom_reset,"Reset zoom without moving blocks");
   return z;
}
/* Reusable local/server Routing Wire Settings popover. Only UI lives
 * here: the embedding host persists values and applies them to a renderer.
 * Defaults and bounds match rr_gtk_graph_set_shadows(). */
typedef struct {
   GtkWidget *button, *sag, *knob, *shadows_enabled;
   GtkWidget *block_size, *block_offset, *wire_size, *wire_offset;
} rrui_gtk_patch_wire_settings_t;
static inline rrui_gtk_patch_wire_settings_t rrui_gtk_patch_wire_settings(
      GtkWidget *parent, double sag, gboolean knob_visible,
      double block_size, double block_offset, double wire_size, double wire_offset,
      gboolean shadows_enabled) {
   rrui_gtk_patch_wire_settings_t c = {0};
   c.button = gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(c.button), "Wire Settings ▸");
   gtk_widget_set_tooltip_text(c.button, "Wire sag and canvas-ground block/wire shadows");
   GtkWidget *popover = gtk_popover_new(c.button);
   GtkWidget *grid = gtk_grid_new();
   gtk_container_set_border_width(GTK_CONTAINER(grid), 8);
   gtk_grid_set_row_spacing(GTK_GRID(grid), 5);
   gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
   c.shadows_enabled = gtk_check_button_new_with_label("Shadows enabled");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c.shadows_enabled), shadows_enabled);
   gtk_widget_set_tooltip_text(c.shadows_enabled,
      "Turn all block and cable shadows on or off in every Patchbay and Rackbay; saved dimensions are kept");
   gtk_grid_attach(GTK_GRID(grid), c.shadows_enabled, 0, 0, 2, 1);
   static const char *labels[] = {
      "Wire sag (px)", "Block shadow size (×)", "Block shadow offset (px)",
      "Wire shadow size (×)", "Wire shadow offset (px)"
   };
   GtkWidget **spins[] = {&c.sag, &c.block_size, &c.block_offset, &c.wire_size, &c.wire_offset};
   const double values[] = {sag, block_size, block_offset, wire_size, wire_offset};
   const double minimum[] = {0., 0., 0., 0., 0.};
   const double maximum[] = {240., 3., 48., 3., 48.};
   const double step[] = {10., .1, 1., .1, 1.};
   for (guint i = 0; i < G_N_ELEMENTS(labels); i++) {
      GtkWidget *label = gtk_label_new(labels[i]);
      gtk_label_set_xalign(GTK_LABEL(label), 0.);
      gtk_grid_attach(GTK_GRID(grid), label, 0, i + 1, 1, 1);
      *spins[i] = gtk_spin_button_new_with_range(minimum[i], maximum[i], step[i]);
      gtk_spin_button_set_digits(GTK_SPIN_BUTTON(*spins[i]), i == 1 || i == 3 ? 1 : 0);
      gtk_spin_button_set_value(GTK_SPIN_BUTTON(*spins[i]), values[i]);
      gtk_widget_set_hexpand(*spins[i], TRUE);
      gtk_grid_attach(GTK_GRID(grid), *spins[i], 1, i + 1, 1, 1);
   }
   gtk_widget_set_tooltip_text(c.block_size, "0 disables the block shadow; size scales its soft halo from the block dimensions");
   gtk_widget_set_tooltip_text(c.block_offset, "Shift the block shadow right and down by this many logical pixels");
   gtk_widget_set_tooltip_text(c.wire_size, "0 disables cable shadows; size multiplies the parent cable stroke");
   gtk_widget_set_tooltip_text(c.wire_offset, "Shift cable shadows right and down by this many logical pixels");
   gtk_widget_set_tooltip_text(c.sag, "0 is a traditional patch cord; increase for drooping cables");
   c.knob = gtk_check_button_new_with_label("Floating Wire Sag knob");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c.knob), knob_visible);
   gtk_grid_attach(GTK_GRID(grid), c.knob, 0, 6, 2, 1);
   GtkWidget *note = gtk_label_new("Shadows are drawn below all cables and blocks.\nValues are shared by Routing and SrvRouting, including Rackbay.");
   gtk_label_set_xalign(GTK_LABEL(note), 0.);
   gtk_grid_attach(GTK_GRID(grid), note, 0, 7, 2, 1);
   gtk_container_add(GTK_CONTAINER(popover), grid);
   gtk_widget_show_all(grid);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(c.button), popover);
   gtk_box_pack_start(GTK_BOX(parent), c.button, FALSE, FALSE, 0);
   return c;
}
#endif
