/* SPDX-License-Identifier: MIT */
/* RustyUI GTK3 patchbay renderer implementation. Include from EXACTLY ONE
 * translation unit per binary; declarations are in gtk.patchbay.render.h.
 *
 * This implementation deliberately does not depend on rrclient, rrserver,
 * a global cfg database or any audio/SDR backend. The renderer is reusable
 * with any application's own rr_gtk_graph_node_t / edge snapshots.
 */
#ifndef RRUI_GTK_PATCHBAY_RENDER_IMPL_H
#define RRUI_GTK_PATCHBAY_RENDER_IMPL_H
#include <librustyui/gtk.patchbay.render.h>
#include <librustyui/gtk.patchbay.page.h>
#include <librustyui/patchbay.wire.h>
#include <librustyui/patchbay.style.h>
#include <librustyui/shape.h>
#include <librustyui/patchbay.group.h>
#include <pango/pangocairo.h>
#include <math.h>
#include <string.h>

/* Pango resolves the ordered family list against the installed fonts. No
 * hard dependency on an application-bundled font or a particular OS. */
#define GRAPH_UI_FAMILY "Inter, Noto Sans, Sans"
/* Technical captions prefer Iosevka, but font family fallback lists do
 * not reliably select the next family when a missing face is substituted.
 * Resolve the available face explicitly; use Pango's generic Monospace
 * whenever Iosevka is absent or missing basic telemetry glyphs. */
static const char *graph_data_font_family(PangoContext *context) {
   PangoFontFamily **families = NULL;
   int count = 0;
   gboolean available = FALSE;
   pango_context_list_families(context, &families, &count);
   for (int i = 0; i < count; i++) {
      if (g_ascii_strcasecmp(pango_font_family_get_name(families[i]), "Iosevka") == 0) {
         available = TRUE;
         break;
      }
   }
   g_free(families);
   if (!available) return "Monospace";
   PangoFontDescription *desc = pango_font_description_from_string("Iosevka 10");
   PangoFont *font = pango_context_load_font(context, desc);
   pango_font_description_free(desc);
   if (!font) return "Monospace";
   const char *required = "QDU0123456789:/-";
   for (const char *p = required; *p; p++) {
      if (!pango_font_has_char(font, (gunichar)(guchar)*p)) {
         g_object_unref(font);
         return "Monospace";
      }
   }
   g_object_unref(font);
   return "Iosevka";
}
/* UI-only text scale. The embedding host persists this independently of graph state. */
/* GTK's application appearance can change while the patchbay is open.
 * Query on each paint rather than caching a palette until restart. */
static gboolean graph_light_blocks(void) {
   GtkSettings *settings=gtk_settings_get_default();
   if(!settings)return FALSE;
   gboolean prefer_dark=FALSE;
   gchar *theme=NULL;
   g_object_get(settings,"gtk-application-prefer-dark-theme",&prefer_dark,
                        "gtk-theme-name",&theme,NULL);
   gboolean dark_name=theme && g_str_has_suffix(theme,"-dark");
   g_free(theme);
   return !prefer_dark && !dark_name;
}
static double graph_text_scale = 1.;
void rr_gtk_graph_set_text_scale(double scale) {
   if (isfinite(scale)) {
      graph_text_scale = CLAMP(round(scale * 20.) / 20., .75, 1.5);
   }
}
double rr_gtk_graph_text_scale(void) {
   return graph_text_scale;
}
static void graph_cairo_font_size(cairo_t *cr, double size) {
   cairo_set_font_size(cr, size * graph_text_scale);
}
static void graph_scale_pango_font(PangoFontDescription *font) {
   int size = pango_font_description_get_size(font);
   if (size <= 0) {
      return;
   }
   if (pango_font_description_get_size_is_absolute(font)) {
      pango_font_description_set_absolute_size(font, size * graph_text_scale);
   } else {
      pango_font_description_set_size(font, (int)round(size * graph_text_scale));
   }
}

/* Align text to physical pixels without moving sockets or block geometry.
 * Surface scale matters on GTK HiDPI displays. Keep the existing CTM
 * for shaping and only adjust the final drawing origin. */
static void graph_text_move_to(cairo_t *cr, double x, double y) {
   double sx = 1., sy = 1.;
   cairo_surface_get_device_scale(cairo_get_target(cr), &sx, &sy);
   cairo_user_to_device(cr, &x, &y);
   if (sx > 0. && sy > 0.) {
      x = round(x * sx) / sx;
      y = round(y * sy) / sy;
   }
   cairo_device_to_user(cr, &x, &y);
   cairo_move_to(cr, x, y);
}


GtkWidget *rr_gtk_graph_toolbar_new(void) {
   GtkWidget *tools = gtk_flow_box_new();
   gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(tools), GTK_SELECTION_NONE);
   /* Wrapping toolbars must size each action to its own content, not
    * stretch the last few children to the full row width. */
   gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(tools), FALSE);
   gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(tools), 1);
   gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(tools), 30);
   gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(tools), 1);
   gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(tools), 2);
   gtk_widget_set_hexpand(tools, TRUE);
   return tools;
}
void rr_gtk_graph_annotation_toolbar(GtkFlowBox *flow, const GdkRGBA *color, double width, GCallback tool_changed, GCallback color_changed,
                                     GCallback width_changed, GPtrArray *children) {
   static const char *labels[] = {"↖ Select", "✎ Pencil", "─ Divider", "□ Box", "T Note", "▣ Section", "⌫ Eraser"};
   static const char *names[] = {"Select", "Pencil", "Divider", "Box", "Note", "Section", "Eraser"};
   GSList *group = NULL;
   for (guint i = 0; i < G_N_ELEMENTS(labels); i++) {
      GtkWidget *button = gtk_radio_button_new_with_label(group, labels[i]);
      group = gtk_radio_button_get_group(GTK_RADIO_BUTTON(button));
      gtk_widget_set_tooltip_text(button, names[i]);
      gtk_widget_set_size_request(button, -1, 28);
      g_object_set_data(G_OBJECT(button), "mark-tool", GINT_TO_POINTER(i));
      if (tool_changed) {
         g_signal_connect(button, "toggled", tool_changed, NULL);
      }
      gtk_flow_box_insert(flow, button, -1);
      if (children) {
         g_ptr_array_add(children, gtk_widget_get_parent(button));
      }
      if (!i) {
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), TRUE);
      }
   }
   GtkWidget *paint = gtk_color_button_new_with_rgba(color);
   gtk_widget_set_tooltip_text(paint, "Color for new or selected shapes");
   if (color_changed) {
      g_signal_connect(paint, "color-set", color_changed, NULL);
   }
   gtk_flow_box_insert(flow, paint, -1);
   if (children) {
      g_ptr_array_add(children, gtk_widget_get_parent(paint));
   }
   GtkWidget *stroke = gtk_spin_button_new_with_range(.5, 30., .5);
   gtk_spin_button_set_value(GTK_SPIN_BUTTON(stroke), width);
   gtk_widget_set_tooltip_text(stroke, "Stroke width for new or selected shapes");
   if (width_changed) {
      g_signal_connect(stroke, "value-changed", width_changed, NULL);
   }
   gtk_flow_box_insert(flow, stroke, -1);
   if (children) {
      g_ptr_array_add(children, gtk_widget_get_parent(stroke));
   }
}
GtkWidget *rr_gtk_graph_annotations_menu(GtkWidget *parent, GCallback activate, gpointer user) {
   GtkWidget *menu = rr_gtk_graph_menu_category(parent, "Annotations");
   static const char *labels[] = {"Select / Move", "Pencil", "Divider", "Box", "Text Note", "Section", "Eraser", "Color…", "Stroke Width…"};
   for (guint i = 0; i < G_N_ELEMENTS(labels); i++) {
      if (i == 7) {
         gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
      }
      GtkWidget *item = rr_gtk_graph_menu_item(menu, labels[i], activate, user);
      g_object_set_data(G_OBJECT(item), "mark-tool-action", GINT_TO_POINTER(i + 1));
   }
   return menu;
}
GtkWidget *rr_gtk_graph_menu_category(GtkWidget *parent, const char *label) {
   GtkWidget *item = gtk_menu_item_new_with_label(label);
   GtkWidget *submenu = gtk_menu_new();
   gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), submenu);
   gtk_menu_shell_append(GTK_MENU_SHELL(parent), item);
   return submenu;
}
GtkWidget *rr_gtk_graph_menu_item(GtkWidget *parent, const char *label, GCallback callback, gpointer user) {
   GtkWidget *item = gtk_menu_item_new_with_label(label);
   if (callback) {
      g_signal_connect(item, "activate", callback, user);
   }
   gtk_menu_shell_append(GTK_MENU_SHELL(parent), item);
   return item;
}
static double graph_wire_sag;
static rrui_wire_style_t graph_wire_styles[2] = {RRUI_WIRE_AUTO, RRUI_WIRE_CURVED};
void rr_gtk_graph_set_wire_style(gboolean rackbay, rrui_wire_style_t style) {
   if (style >= RRUI_WIRE_AUTO && style <= RRUI_WIRE_ROUTED)
      graph_wire_styles[!!rackbay] = style;
}
rrui_wire_style_t rr_gtk_graph_wire_style(gboolean rackbay) {
   return graph_wire_styles[!!rackbay];
}
static double graph_block_shadow_size = 1., graph_block_shadow_offset = 4.;
static double graph_wire_shadow_size = 1., graph_wire_shadow_offset = 3.;
static gboolean graph_shadows_enabled = TRUE;
void rr_gtk_graph_set_shadows_enabled(gboolean enabled) {
   graph_shadows_enabled = !!enabled;
}
gboolean rr_gtk_graph_shadows_enabled(void) {
   return graph_shadows_enabled;
}
static gboolean graph_shadow_paint;
void rr_gtk_graph_set_shadows(double block_size, double block_offset,
                              double wire_size, double wire_offset) {
   graph_block_shadow_size = isfinite(block_size) ? CLAMP(block_size, 0., 24.) : 1.;
   graph_block_shadow_offset = isfinite(block_offset) ? CLAMP(block_offset, 0., 48.) : 4.;
   graph_wire_shadow_size = isfinite(wire_size) ? CLAMP(wire_size, 0., 24.) : 1.;
   graph_wire_shadow_offset = isfinite(wire_offset) ? CLAMP(wire_offset, 0., 48.) : 3.;
}
void rr_gtk_graph_get_shadows(double *block_size, double *block_offset,
                              double *wire_size, double *wire_offset) {
   if (block_size) *block_size = graph_block_shadow_size;
   if (block_offset) *block_offset = graph_block_shadow_offset;
   if (wire_size) *wire_size = graph_wire_shadow_size;
   if (wire_offset) *wire_offset = graph_wire_shadow_offset;
}
static gboolean graph_rackbay_enabled;
/* Hosts supply appearance preferences; rendering is independent of any
 * application's configuration database or global singleton. */
static gboolean graph_use_hybrid = TRUE;
static double graph_decoration = 1.;
void rr_gtk_graph_set_appearance(const char *style, const char *level) {
   graph_use_hybrid = !style || g_strcmp0(style, "classic") != 0;
   graph_decoration = level && !g_strcmp0(level, "none") ? 0. :
                      level && !g_strcmp0(level, "subtle") ? .45 :
                      level && !g_strcmp0(level, "high") ? 1.5 : 1.;
}
static gboolean graph_hybrid_enabled(void) {
   return graph_use_hybrid;
}
static double graph_decoration_strength(void) {
   return graph_decoration;
}
static char *graph_rackbay_label_font;
static GdkRGBA graph_rackbay_tape = {.red = .94, .green = .92, .blue = .80, .alpha = 1.};
static GdkRGBA graph_rackbay_ink = {.red = .09, .green = .13, .blue = .17, .alpha = 1.};
void rr_gtk_graph_set_rackbay_label_theme(const char *font, const char *tape_hex, const char *ink_hex) {
   if (!font || !*font || strlen(font) > 160 || !g_utf8_validate(font, -1, NULL)) {
      font = "Sans Bold 9";
   }
   if (g_strcmp0(font, graph_rackbay_label_font)) {
      g_free(graph_rackbay_label_font);
      graph_rackbay_label_font = g_strdup(font);
   }
   GdkRGBA rgba;
   if (tape_hex && gdk_rgba_parse(&rgba, tape_hex)) {
      graph_rackbay_tape = rgba;
   }
   if (ink_hex && gdk_rgba_parse(&rgba, ink_hex)) {
      graph_rackbay_ink = rgba;
   }
}
void rr_gtk_graph_set_rackbay_style(gboolean enabled) {
   graph_rackbay_enabled = !!enabled;
}
gboolean rr_gtk_graph_rackbay_style(void) {
   return graph_rackbay_enabled;
}
void rr_gtk_graph_rack_rails(cairo_t *cr, double width, double height,
                              double first_row_y) {
   if (!cr || width <= 0. || height <= 0.) return;
   double x1, y1, x2, y2;
   cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
   const double face_h = 5. * RRUI_GTK_RACK_UNIT_H;
   const double pitch = RRUI_GTK_RACK_ROW_H;
   cairo_save(cr);
   for (double y = first_row_y; y < height && y < 100000.; y += pitch) {
      if (y + pitch < y1 || y - 20. > y2) continue;
      cairo_set_source_rgba(cr, .055, .070, .085, .62);
      cairo_rectangle(cr, 12., y - 5., MAX(0., width - 24.), face_h + 16.);
      cairo_fill(cr);
      for (guint bar = 0; bar < 2; bar++) {
         const double rail = y + (bar ? face_h + 6. : -17.);
         cairo_pattern_t *metal = cairo_pattern_create_linear(0., rail, 0., rail + 12.);
         cairo_pattern_add_color_stop_rgb(metal, 0., .075, .10, .13);
         cairo_pattern_add_color_stop_rgb(metal, .35, .23, .28, .33);
         cairo_pattern_add_color_stop_rgb(metal, 1., .07, .10, .13);
         cairo_set_source(cr, metal);
         cairo_rectangle(cr, 12., rail, MAX(0., width - 24.), 12.);
         cairo_fill(cr);
         cairo_pattern_destroy(metal);
         cairo_set_source_rgba(cr, .75, .81, .84, .22);
         cairo_rectangle(cr, 12., rail, MAX(0., width - 24.), 1.);
         cairo_fill(cr);
         for (double x = 23.; x < width - 10.; x += RR_GTK_GRAPH_NODE_W + 42.) {
            if (x < x1 - 10. || x > x2 + 10.) continue;
            cairo_arc(cr, x, rail + 6., 2.3, 0., 2. * G_PI);
            cairo_set_source_rgba(cr, .86, .89, .9, .5);
            cairo_fill(cr);
         }
      }
   }
   cairo_restore(cr);
}
/* Decorative equipment rails and screw heads. Never move or cover sockets:
 * the wire/port hit geometry is unchanged in Rackbay view. */
/* Hardware-like faceplate.  Draw only: socket coordinates are owned by
 * the graph and must not move with paint or cosmetic cable routing. */
/* RackBay module titles are printed as compact label-maker strips. Pango
 * handles UTF-8, font fallback and Emoji better than cairo_show_text. */
static void graph_rackbay_title(cairo_t *cr, double x, double y, const char *title) {
   cairo_save(cr);
   const double left = x + 19., top = y + 10., width = RR_GTK_GRAPH_NODE_W - 38.;
   cairo_set_source_rgba(cr, graph_rackbay_tape.red, graph_rackbay_tape.green, graph_rackbay_tape.blue, graph_rackbay_tape.alpha);
   cairo_rectangle(cr, left, top, width, 25.);
   cairo_fill(cr);
   cairo_set_source_rgba(cr, .02, .03, .05, .22);
   cairo_rectangle(cr, left + 1., top + 24., width - 2., 2.);
   cairo_fill(cr);
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_from_string(graph_rackbay_label_font ? graph_rackbay_label_font : "Sans Bold 9");
   graph_scale_pango_font(font);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_width(layout, (int)((width - 10.) * PANGO_SCALE));
   pango_layout_set_height(layout, (int)(23. * PANGO_SCALE));
   pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
   pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
   pango_layout_set_text(layout, title ? title : "Module", -1);
   cairo_set_source_rgba(cr, graph_rackbay_ink.red, graph_rackbay_ink.green, graph_rackbay_ink.blue, graph_rackbay_ink.alpha);
   cairo_move_to(cr, left + 5., top + 3.);
   pango_cairo_show_layout(cr, layout);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_restore(cr);
}
/* The tall six-notch face has a sloped crown. Its long two-line
 * description cannot fit on the regular y+10 tape: the silhouette clips
 * the top and the second line. Use a compact, single-line label below
 * the crown and above the first socket strip. */
/* Paired trunks use one conspicuous, writable label-maker strip on both
 * endpoints. Rendering never invents or stores a per-side label. */
static void graph_trunk_tape(cairo_t *cr, const rr_gtk_graph_node_t *n) {
   const double left = n->x + 12., top = n->y + 47.;
   const double width = RR_GTK_GRAPH_NODE_W - 24., height = 24.;
   cairo_save(cr);
   cairo_set_source_rgba(cr, .0, .0, .0, .22);
   cairo_rectangle(cr, left + 1.5, top + 2., width, height);
   cairo_fill(cr);
   cairo_set_source_rgba(cr, graph_rackbay_tape.red, graph_rackbay_tape.green,
                         graph_rackbay_tape.blue, .96);
   cairo_rectangle(cr, left, top, width, height);
   cairo_fill(cr);
   cairo_set_source_rgba(cr, .4, .36, .29, .18);
   cairo_move_to(cr, left + 3., top);
   cairo_line_to(cr, left + 3., top + height);
   cairo_move_to(cr, left + width - 3., top);
   cairo_line_to(cr, left + width - 3., top + height);
   cairo_stroke(cr);
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_from_string("Sans Bold 10");
   graph_scale_pango_font(font);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_width(layout, (int)((width - 18.) * PANGO_SCALE));
   pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
   pango_layout_set_single_paragraph_mode(layout, TRUE);
   pango_layout_set_text(layout, n->detail && *n->detail ?
                             n->detail : "Double-click to label", -1);
   cairo_set_source_rgba(cr, graph_rackbay_ink.red, graph_rackbay_ink.green,
                         graph_rackbay_ink.blue, n->detail && *n->detail ? 1. : .65);
   cairo_move_to(cr, left + 9., top + 3.);
   pango_cairo_show_layout(cr, layout);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_restore(cr);
}
/* Reuse the trunk label-maker palette and typography without changing
 * the real block headline or its script-visible stable ID. Place ordinary
 * labels below the signal sockets, leaving the source's port rows clear. */
static void graph_block_user_tape(cairo_t *cr, const rr_gtk_graph_node_t *node) {
   if (!node || !node->label_tape || !*node->label_tape || node->trunk_rows)
      return;
   rr_gtk_graph_node_t tape = *node;
   tape.detail = node->label_tape;
   tape.y += MAX(0., rr_gtk_graph_node_height(node) - 77.);
   graph_trunk_tape(cr, &tape);
}
static void graph_rackbay_notch_title(cairo_t *cr, double x, double y) {
   cairo_save(cr);
   /* Fit entirely within the flat center of the sloped top, not its angled shoulders. */
   const double left = x + 43., top = y + 29., width = RR_GTK_GRAPH_NODE_W - 86.;
   cairo_rectangle(cr, left, top, width, 19.);
   cairo_set_source_rgba(cr, graph_rackbay_tape.red, graph_rackbay_tape.green, graph_rackbay_tape.blue, graph_rackbay_tape.alpha);
   cairo_fill(cr);
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_from_string("Sans Bold 8");
   graph_scale_pango_font(font);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_single_paragraph_mode(layout, TRUE);
   pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
   pango_layout_set_width(layout, (int)((width - 8.) * PANGO_SCALE));
   pango_layout_set_text(layout, "Beep Buster", -1);
   cairo_set_source_rgba(cr, graph_rackbay_ink.red, graph_rackbay_ink.green, graph_rackbay_ink.blue, graph_rackbay_ink.alpha);
   cairo_move_to(cr, left + 4., top + 2.);
   pango_cairo_show_layout(cr, layout);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_restore(cr);
}
static void graph_rackbay_hardware(cairo_t *cr, double x, double y, double width, double height) {
   cairo_save(cr);
   /* Engraved inset panel / mounting lip. */
   cairo_set_source_rgba(cr, .01, .015, .02, .32);
   cairo_rectangle(cr, x + 3., y + 4., width - 6., height - 8.);
   cairo_set_line_width(cr, 1.);
   cairo_stroke(cr);
   cairo_set_source_rgba(cr, .95, .97, .98, .18);
   cairo_move_to(cr, x + 5., y + 5.);
   cairo_line_to(cr, x + width - 5., y + 5.);
   cairo_stroke(cr);
   for (guint i = 0; i < 4; i++) {
      double sx = x + (i & 1 ? width - 9. : 9.);
      double sy = y + (i & 2 ? height - 9. : 9.);
      cairo_new_path(cr);
      cairo_arc(cr, sx, sy, 3.8, 0, 2. * G_PI);
      cairo_set_source_rgb(cr, .09, .11, .13);
      cairo_fill_preserve(cr);
      cairo_set_source_rgba(cr, .80, .83, .85, .91);
      cairo_set_line_width(cr, 1.2);
      cairo_stroke(cr);
      cairo_move_to(cr, sx - 2., sy - 1.);
      cairo_line_to(cr, sx + 2., sy + 1.);
      cairo_set_source_rgba(cr, .12, .13, .15, .9);
      cairo_set_line_width(cr, 1.1);
      cairo_stroke(cr);
   }
   /* VCV-style narrow top title band, lower instrument/control surface. */
   cairo_set_source_rgba(cr, .02, .025, .035, .20);
   cairo_rectangle(cr, x + 15., y + 8., width - 30., 31.);
   cairo_fill(cr);
   cairo_set_source_rgba(cr, .11, .12, .14, .33);
   cairo_rectangle(cr, x + 17., y + 42., width - 34., height - 57.);
   cairo_fill(cr);
   cairo_set_source_rgba(cr, .92, .93, .94, .35);
   cairo_rectangle(cr, x + 17., y + 40., width - 34., 1.);
   cairo_fill(cr);
   cairo_restore(cr);
}

void rr_gtk_graph_set_wire_sag(double sag) {
   graph_wire_sag = isfinite(sag) ? CLAMP(sag, 0., 240.) : 0.;
}
double rr_gtk_graph_wire_sag(void) {
   return graph_wire_sag;
}

/* Forward declaration: the shared filled/hollow pin primitive is below. */
static void pin(cairo_t *cr, double x, double y, gboolean bypass, gboolean input);

/* Geometry lives in RustyUI; Cairo is only a path consumer. */
static rrui_shape_t shared_shape(rr_gtk_graph_shape_t shape) {
   switch (shape) {
      case RR_GTK_GRAPH_SHAPE_AND:
         return RRUI_SHAPE_AND;
      case RR_GTK_GRAPH_SHAPE_NAND:
         return RRUI_SHAPE_NAND;
      case RR_GTK_GRAPH_SHAPE_OR:
         return RRUI_SHAPE_OR;
      case RR_GTK_GRAPH_SHAPE_NOR:
         return RRUI_SHAPE_NOR;
      case RR_GTK_GRAPH_SHAPE_XOR:
         return RRUI_SHAPE_XOR;
      case RR_GTK_GRAPH_SHAPE_XNOR:
         return RRUI_SHAPE_XNOR;
      case RR_GTK_GRAPH_SHAPE_NOT:
         return RRUI_SHAPE_NOT;
      case RR_GTK_GRAPH_SHAPE_THRESHOLD:
         return RRUI_SHAPE_THRESHOLD;
      case RR_GTK_GRAPH_SHAPE_UTILITY:
         return RRUI_SHAPE_UTILITY;
      case RR_GTK_GRAPH_SHAPE_CAPSULE:
         return RRUI_SHAPE_CAPSULE;
      case RR_GTK_GRAPH_SHAPE_MODEM:
         return RRUI_SHAPE_MODEM;
      default:
         return RRUI_SHAPE_RECT;
   }
}
static void cairo_path_command(const rrui_path_command_t *p, void *user) {
   cairo_t *cr = user;
   switch (p->kind) {
      case RRUI_PATH_MOVE:
         cairo_move_to(cr, p->x1, p->y1);
         break;
      case RRUI_PATH_LINE:
         cairo_line_to(cr, p->x1, p->y1);
         break;
      case RRUI_PATH_CUBIC:
         cairo_curve_to(cr, p->x1, p->y1, p->x2, p->y2, p->x3, p->y3);
         break;
      case RRUI_PATH_ARC:
         cairo_save(cr);
         cairo_translate(cr, p->x1, p->y1);
         cairo_scale(cr, p->x2, p->y2);
         cairo_arc(cr, 0, 0, 1, p->x3, p->y3);
         cairo_restore(cr);
         break;
      case RRUI_PATH_CLOSE:
         cairo_close_path(cr);
         break;
   }
}
void rr_gtk_graph_shape_path(cairo_t *cr, rr_gtk_graph_shape_t shape, double x, double y, double width, double height) {
   if (!cr) {
      return;
   }
   cairo_new_path(cr);
   rrui_shape_path(shared_shape(shape), (rrui_shape_bounds_t){x, y, width, height}, false, cairo_path_command, cr);
}
static void graph_shape_decoration(cairo_t *cr, rr_gtk_graph_shape_t shape, double x, double y, double w, double h) {
   cairo_new_path(cr);
   if (rrui_shape_path(shared_shape(shape), (rrui_shape_bounds_t){x, y, w, h}, true, cairo_path_command, cr)) {
      cairo_stroke(cr);
   }
}

gboolean rr_gtk_graph_shape_contains(rr_gtk_graph_shape_t shape, double local_x, double local_y) {
   if (local_x < 0 || local_y < 0 || local_x > RR_GTK_GRAPH_NODE_W || local_y > RR_GTK_GRAPH_NODE_H) {
      return FALSE;
   }
   cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
   cairo_t *cr = cairo_create(surface);
   rr_gtk_graph_shape_path(cr, shape, 0, 0, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_NODE_H);
   gboolean hit = cairo_in_fill(cr, local_x, local_y);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return hit;
}

const rr_gtk_graph_port_t *rr_gtk_graph_threshold_ports(guint *count) {
   static const rr_gtk_graph_port_t ports[] = {{"VALUE", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, 0, RR_GTK_GRAPH_PORT_Y(20), FALSE},
                                               {"MIN", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, 0, RR_GTK_GRAPH_PORT_Y(38), FALSE},
                                               {"MAX", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, 0, RR_GTK_GRAPH_PORT_Y(56), FALSE},
                                               {"SIGNAL", RR_GTK_GRAPH_SIGNAL_BOOLEAN, FALSE, 0, RR_GTK_GRAPH_PORT_Y(74), FALSE},
                                               {"INVERT", RR_GTK_GRAPH_SIGNAL_BOOLEAN, FALSE, 0, RR_GTK_GRAPH_PORT_Y(92), FALSE},
                                               {"OUT", RR_GTK_GRAPH_SIGNAL_BOOLEAN, TRUE, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_PORT_Y(42), FALSE},
                                               {"TRUE", RR_GTK_GRAPH_SIGNAL_BOOLEAN, TRUE, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_PORT_Y(80), FALSE}};
   if (count) {
      *count = G_N_ELEMENTS(ports);
   }
   return ports;
}

const rr_gtk_graph_port_t *rr_gtk_graph_soundboard_ports(guint *count) {
   /* Utility silhouette has a vertical wall at 9%..91% of width
    * between 23%..77% of height. Match sockets to that real wall,
    * not the outer rectangular bounds (which made pins float). */
   static const rr_gtk_graph_port_t ports[] = {{"SELECT", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), RR_GTK_GRAPH_PORT_Y(54.), FALSE},
                                               {"TRIGGER", RR_GTK_GRAPH_SIGNAL_BOOLEAN, FALSE, (RR_GTK_GRAPH_NODE_W * .09), RR_GTK_GRAPH_PORT_Y(77.), FALSE},
                                               {"L", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), RR_GTK_GRAPH_PORT_Y(54.), FALSE},
                                               {"R", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), RR_GTK_GRAPH_PORT_Y(77.), FALSE}};
   if (count) {
      *count = G_N_ELEMENTS(ports);
   }
   return ports;
}

/* One typed socket catalog for paint, drag, snapping and wire picking.
 * Utility silhouettes have their vertical walls inset by 9 percent. */
const rr_gtk_graph_port_t *rr_gtk_graph_utility_ports(char kind, guint *count) {
   static const rr_gtk_graph_port_t basic[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                               {"CTRL", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                               {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE}},
                                    speech[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                                {"THRESHOLD", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                                {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE},
                                                {"COS", RR_GTK_GRAPH_SIGNAL_BOOLEAN, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 104., FALSE}},
                                    filter[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                                {"FREQ", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 82., FALSE},
                                                {"Q", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                                {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE}},
                                    /* Reserve two clear header lines for detector state and frequency.
                                     * Socket rows begin below both readouts. */
                                    tone[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 74., FALSE},
                                              {"FREQ", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 95., FALSE},
                                              {"THRESH", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 116., FALSE},
                                              {"TOL", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 137., FALSE},
                                              {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 74., FALSE},
                                              {"DETECT", RR_GTK_GRAPH_SIGNAL_BOOLEAN, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 137., FALSE}},
                                    /* Beep Buster has a rectangular face, unlike the
                                     * sloped utility modules. Its socket centers must
                                     * sit on the outer walls (also used by hit tests
                                     * and cable endpoints). Move the upper row down
                                     * to reserve three readable header lines. */
                                    autonotch[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, 0., 75., FALSE},
                                                   {"REDUCE dB", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, 0., 110., FALSE},
                                                   {"SENSITIVITY", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, 0., 150., FALSE},
                                                   {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, RR_GTK_GRAPH_NODE_W, 75., FALSE},
                                                   {"NOTCH ACTIVE", RR_GTK_GRAPH_SIGNAL_BOOLEAN, TRUE, RR_GTK_GRAPH_NODE_W, 110., FALSE}},
                                    simple[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                                {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE}},
                                    noise[] = {{"ENABLE", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                               {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE}},
                                    mux[] = {{"A", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 50., FALSE},
                                             {"B", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 77., FALSE},
                                             {"SELECT", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                             {"OUT", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE}},
                                    mixer[] = {{"L", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                               {"R", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                               {"L", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE},
                                               {"R", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 104., FALSE}},
                                    listener[] = {{"L", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                                  {"R", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                                  {"L", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE},
                                                  {"R", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 104., FALSE}},
                                    demux[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 60., FALSE},
                                               {"SELECT", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE, (RR_GTK_GRAPH_NODE_W * .09), 104., FALSE},
                                               {"A", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 60., FALSE},
                                               {"B", RR_GTK_GRAPH_SIGNAL_AUDIO, TRUE, (RR_GTK_GRAPH_NODE_W * .91), 104., FALSE}},
                                    /* Multiway switch output sockets are separate child
                                     * nodes. Do not invent the generic OUT port here.
                                     * The selector face occupies y=52..80; reserve
                                     * distinct rows for its input and SELECT CV. */
                                    multiway[] = {{"IN", RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE,
                                                    (RR_GTK_GRAPH_NODE_W * .09), 115., FALSE},
                                                  {"SELECT", RR_GTK_GRAPH_SIGNAL_NUMBER, FALSE,
                                                    (RR_GTK_GRAPH_NODE_W * .09), 153., FALSE}};
   const rr_gtk_graph_port_t *p = basic;
   guint n = G_N_ELEMENTS(basic);
   switch (kind) {
      case 'F':
         p = autonotch;
         n = G_N_ELEMENTS(autonotch);
         break;
      case 'l':
      case 'b':
      case 'h':
         p = filter;
         n = G_N_ELEMENTS(filter);
         break;
      case 'Y':
         p = tone;
         n = G_N_ELEMENTS(tone);
         break;
      case 'V':
         p = speech;
         n = G_N_ELEMENTS(speech);
         break;
      case 'L':
         p = simple;
         n = G_N_ELEMENTS(simple);
         break;
      case 'N':
         p = noise;
         n = G_N_ELEMENTS(noise);
         break;
      case 'M':
         p = simple;
         n = G_N_ELEMENTS(simple);
         break;
      case 'R':
         p = simple;
         n = G_N_ELEMENTS(simple);
         break;
      case 'T':
         p = mixer;
         n = G_N_ELEMENTS(mixer);
         break;
      case 'E':
         p = listener;
         n = G_N_ELEMENTS(listener);
         break;
      case 'P':
         p = simple;
         n = G_N_ELEMENTS(simple);
         break;
      case 'W':
         p = mux;
         n = G_N_ELEMENTS(mux);
         break;
      case 'D':
         p = demux;
         n = G_N_ELEMENTS(demux);
         break;
      case 'Z':
         p = multiway;
         n = G_N_ELEMENTS(multiway);
         break;
      default:
         break;
   }
   if (count) {
      *count = n;
   }
   return p;
}
gboolean rr_gtk_graph_ports_compatible(const rr_gtk_graph_port_t *source,
                                       const rr_gtk_graph_port_t *target) {
   if (!source || !target || (source->disabled && !source->allow_inactive_patch) ||
       (target->disabled && !target->allow_inactive_patch) ||
       !source->output || target->output || source->signal != target->signal)
      return FALSE;
   /* Role permissions are evaluated separately by the executor. This
    * UI predicate must not cause a generic boolean to become a PTT line. */
   const guint source_role = rr_gtk_graph_port_role(source);
   const guint target_role = rr_gtk_graph_port_role(target);
   if ((source_role == RRUI_GTK_PORT_ROLE_PTT ||
        target_role == RRUI_GTK_PORT_ROLE_PTT) &&
       source_role != target_role)
      return FALSE;
   return TRUE;
}
/* Legacy PCM blocks do not expose a named-port catalog, but still
 * have real L/R or mono connectors. Synthesizing a view-only descriptor
 * avoids hiding the very common mixer/speaker destinations. A non-NULL
 * empty catalog, in contrast, deliberately means NO compatible sockets. */
static gboolean graph_suggestion_port(const rr_gtk_graph_node_t *n,
                                       gboolean output, guint ordinal,
                                       rr_gtk_graph_port_t *resolved) {
   if (!n || n->hidden || !resolved) {
      return FALSE;
   }
   gboolean has_ptt = FALSE;
   if (n->ports) {
      for (guint i = 0; i < n->port_count; i++) {
         const rr_gtk_graph_port_t *p = &n->ports[i];
         if (p->output != output) {
            continue;
         }
         const guint role = rr_gtk_graph_port_role(p);
         has_ptt |= role == RRUI_GTK_PORT_ROLE_PTT;
         if (!ordinal) {
            *resolved = *p;
            resolved->role = role;
            return !p->unbound && (!p->disabled || p->allow_inactive_patch);
         }
         ordinal--;
      }
      if (!n->port_count) {
         return FALSE;
      }
   } else if (n->title && g_str_has_prefix(n->title, "control.")) {
      if (!output || ordinal) {
         return FALSE;
      }
      *resolved = (rr_gtk_graph_port_t){
         .name = "VALUE", .signal = RR_GTK_GRAPH_SIGNAL_NUMBER, .output = TRUE,
         .x = RR_GTK_GRAPH_NODE_W, .y = RR_GTK_GRAPH_PIN_MONO_Y
      };
      return TRUE;
   } else {
      const gboolean oscillator = n->title && g_str_has_prefix(n->title, "osc.");
      if (oscillator && !output) {
         static const char *const names[] = {"FREQ", "LEVEL", "WAVE"};
         if (ordinal >= G_N_ELEMENTS(names)) {
            return FALSE;
         }
         *resolved = (rr_gtk_graph_port_t){
            .name = names[ordinal], .signal = RR_GTK_GRAPH_SIGNAL_NUMBER,
            .x = 0., .y = 55. + 19. * ordinal
         };
         return TRUE;
      }
      const gboolean pcm = output ? n->io != RR_GTK_GRAPH_IO_SINK :
                                     n->io != RR_GTK_GRAPH_IO_SOURCE;
      const guint count = pcm ? (n->stereo_pins ? 2u : 1u) : 0u;
      if (ordinal < count) {
         *resolved = (rr_gtk_graph_port_t){
            .name = ordinal ? "R" : "L", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO,
            .output = output, .x = output ? RR_GTK_GRAPH_NODE_W : 0.,
            .y = n->stereo_pins ?
                 (ordinal ? RR_GTK_GRAPH_PIN_R_Y : RR_GTK_GRAPH_PIN_L_Y) :
                 RR_GTK_GRAPH_PIN_MONO_Y
         };
         return TRUE;
      }
      ordinal -= count;
   }
   if (!has_ptt && (output ? n->ptt_pin : n->ptt_input)) {
      if (!ordinal) {
         *resolved = (rr_gtk_graph_port_t){
            .name = "PTT", .signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN,
            .role = RRUI_GTK_PORT_ROLE_PTT, .output = output,
            .x = output ? RR_GTK_GRAPH_NODE_W : 0.,
            .y = rr_gtk_graph_node_height(n) - 16.
         };
         return TRUE;
      }
      ordinal--;
   }
   if (!ordinal && (output ? n->cos_pin : n->cos_input)) {
      *resolved = (rr_gtk_graph_port_t){
         .name = "COS", .signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN,
         .role = RRUI_GTK_PORT_ROLE_COS, .output = output,
         .x = output ? RR_GTK_GRAPH_NODE_W : 0., .y = 14.
      };
      return TRUE;
   }
   return FALSE;
}

void rr_gtk_graph_draw_pin_suggestions(cairo_t *cr,
                                      const rr_gtk_graph_node_t *nodes,
                                      guint node_count,
                                      guint origin_index,
                                      gboolean origin_output,
                                      guint origin_ordinal,
                                      guint mode) {
   if (!cr || !nodes || !(mode & 3u) || origin_index >= node_count) {
      return;
   }
   const rr_gtk_graph_node_t *origin = &nodes[origin_index];
   rr_gtk_graph_port_t start = {0};
   if (!graph_suggestion_port(origin, origin_output, origin_ordinal, &start)) {
      return;
   }
   const double ax = origin->x + start.x, ay = origin->y + start.y;
   if (!isfinite(ax) || !isfinite(ay)) {
      return;
   }

   /* Ghosts use only four nearby plausible endpoints. The remaining
    * type-compatible sockets receive a stationary ring if requested.
    * This runs only during an active drag: no timers, graph mutations,
    * allocation, route searches or decoder work. */
   enum { GHOST_LIMIT = 4 };
   struct {
      double x, y, distance;
   } ghosts[GHOST_LIMIT] = {{0}};
   guint ghost_count = 0;
   cairo_save(cr);
   /* Cairo save/restore does not preserve or reset the current path.
    * The preceding face painter may leave a text baseline current point;
    * cairo_arc would join it to the first suggested pin by a straight line. */
   cairo_new_path(cr);
   for (guint i = 0; i < node_count; i++) {
      const rr_gtk_graph_node_t *node = &nodes[i];
      if (i == origin_index || node->hidden || !isfinite(node->x) ||
          !isfinite(node->y)) {
         continue;
      }
      const gboolean other_output = !origin_output;
      const guint count = node->ports ? MIN(node->port_count, 128u) + 2u : 5u;
      for (guint ordinal = 0; ordinal < count; ordinal++) {
         rr_gtk_graph_port_t other = {0};
         if (!graph_suggestion_port(node, other_output, ordinal, &other)) {
            continue;
         }
         if (!(origin_output ?
               rr_gtk_graph_ports_compatible(&start, &other) :
               rr_gtk_graph_ports_compatible(&other, &start))) {
            continue;
         }
         const double x = node->x + other.x, y = node->y + other.y;
         if (!isfinite(x) || !isfinite(y)) {
            continue;
         }
         if (mode & 1u) {
            /* Pale dual ring is visible over either rackbay metal jacks
             * or colored patchbay tabs, without covering pin labels. */
            cairo_set_dash(cr, NULL, 0, 0.);
            cairo_set_source_rgba(cr, .66, .89, 1., .34);
            cairo_set_line_width(cr, 6.);
            cairo_new_sub_path(cr);
            cairo_arc(cr, x, y, 11.5, 0., 2. * G_PI);
            cairo_stroke(cr);
            cairo_set_source_rgba(cr, .87, .96, 1., .90);
            cairo_set_line_width(cr, 1.8);
            cairo_new_sub_path(cr);
            cairo_arc(cr, x, y, 11.5, 0., 2. * G_PI);
            cairo_stroke(cr);
         }
         if (!(mode & 2u)) {
            continue;
         }
         const double distance = (x - ax) * (x - ax) +
                                 (y - ay) * (y - ay);
         /* Don't make long diagonals across an entire multi-page editor. */
         if (distance > 700. * 700.) {
            continue;
         }
         guint pos = 0;
         while (pos < ghost_count && ghosts[pos].distance <= distance) {
            pos++;
         }
         if (pos >= GHOST_LIMIT) {
            continue;
         }
         if (ghost_count < GHOST_LIMIT) {
            ghost_count++;
         }
         for (guint j = ghost_count - 1; j > pos; j--) {
            ghosts[j] = ghosts[j - 1];
         }
         ghosts[pos].x = x;
         ghosts[pos].y = y;
         ghosts[pos].distance = distance;
      }
   }
   if (mode & 2u) {
      const double dash[] = {3.5, 7.};
      cairo_set_dash(cr, dash, 2, 0.);
      cairo_set_line_width(cr, 1.7);
      for (guint i = 0; i < ghost_count; i++) {
         const double bx = ghosts[i].x, by = ghosts[i].y;
         const double dx = bx - ax;
         const double bend = CLAMP(fabs(dx) * .28, 32., 100.);
         /* Distinct from solid real cables: low-alpha dotted curve, no
          * endpoint arrowhead or network/activity status implication. */
         cairo_set_source_rgba(cr, .75, .88, 1., .31);
         cairo_new_path(cr);
         cairo_move_to(cr, ax, ay);
         cairo_curve_to(cr, ax + (origin_output ? bend : -bend), ay,
                        bx + (origin_output ? -bend : bend), by, bx, by);
         cairo_stroke(cr);
      }
      cairo_set_dash(cr, NULL, 0, 0.);
      for (guint i = 0; i < ghost_count; i++) {
         cairo_set_source_rgba(cr, .83, .94, 1., .65);
         cairo_set_line_width(cr, 1.4);
         cairo_new_sub_path(cr);
         cairo_arc(cr, ghosts[i].x, ghosts[i].y, 5., 0., 2. * G_PI);
         cairo_stroke(cr);
      }
   }
   cairo_new_path(cr);
   cairo_restore(cr);
}
const rr_gtk_graph_port_t *rr_gtk_graph_find_port(const rr_gtk_graph_port_t *ports, guint count, gboolean output, rr_gtk_graph_signal_t signal,
                                                  unsigned ordinal) {
   if (!ports) {
      return NULL;
   }
   for (guint i = 0; i < count; i++) {
      if ((!ports[i].disabled || ports[i].allow_inactive_patch) &&
          ports[i].output == output && ports[i].signal == signal) {
         if (!ordinal) {
            return &ports[i];
         }
         ordinal--;
      }
   }
   return NULL;
}
/* One adapter for trunk presentation in local and server graph views.
 * No local GTK route state: both views consume the same RustyUI snapshot. */
gboolean rr_gtk_graph_trunk_node(const rrui_trunk_block_t *trunk, rr_gtk_graph_node_t *node, rr_gtk_graph_port_t *ports, guint capacity) {
   if (!trunk || !node || !ports ||
       (!trunk->count && !(trunk->compound && trunk->outside)) ||
       trunk->count > capacity || trunk->count > RRS_PATCH_MAX_PORTS) {
      return FALSE;
   }
   *node = (rr_gtk_graph_node_t){0};
   node->x = trunk->x;
   node->y = trunk->y;
   node->title = trunk->compound && *trunk->compound_title ?
                    trunk->compound_title : trunk->is_a ? "Trunk A" : "Trunk B";
   node->subtitle = trunk->compound ?
                    (trunk->outside ? "Open page schematic" : "Compound interface (inside)") :
                    trunk->peer;
   node->detail = trunk->compound ? trunk->compound_title : trunk->label;
   node->compound_symbol = trunk->compound && trunk->outside;
   node->shape = trunk->compound && trunk->outside &&
      trunk->compound_shape<=RR_GTK_GRAPH_SHAPE_MODEM ?
      (rr_gtk_graph_shape_t)trunk->compound_shape : RR_GTK_GRAPH_SHAPE_RECT;
   node->compound_height=trunk->height;
   node->face_controls=trunk->compound && trunk->outside?trunk->face_controls:NULL;
   node->face_control_count=trunk->compound && trunk->outside ?
      (guint)MIN(trunk->face_control_count,(size_t)RRS_PATCH_COMPOUND_MAX_CONTROLS):0;
   node->ports = ports;
   node->port_count = (guint)trunk->count;
   node->trunk_rows = (guint)MAX(trunk->count, (size_t)1);
   for (guint i = 0; i < trunk->count; i++) {
      const rrui_trunk_pin_t *p = &trunk->pins[i];
      rr_gtk_graph_signal_t signal = RR_GTK_GRAPH_SIGNAL_NUMBER;
      switch (p->type) {
         case RRUI_GTK_SIGNAL_PCM:
            signal = RR_GTK_GRAPH_SIGNAL_AUDIO;
            break;
         case RRUI_GTK_SIGNAL_BOOL:
            signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN;
            break;
         case RRUI_GTK_SIGNAL_NUMBER:
            signal = RR_GTK_GRAPH_SIGNAL_NUMBER;
            break;
         case RRUI_GTK_SIGNAL_SERIAL:
            signal = RR_GTK_GRAPH_SIGNAL_SERIAL;
            break;
         case RRUI_GTK_SIGNAL_SPECTRUM:
            signal = RR_GTK_GRAPH_SIGNAL_SPECTRUM;
            break;
         case RRUI_GTK_SIGNAL_STRING:
            signal = RR_GTK_GRAPH_SIGNAL_TEXT;
            break;
         case RRUI_GTK_SIGNAL_IQ:
            signal = RR_GTK_GRAPH_SIGNAL_IQ;
            break;
         case RRUI_GTK_SIGNAL_REAL:
            signal = RR_GTK_GRAPH_SIGNAL_REAL;
            break;
         case RRUI_GTK_SIGNAL_MESSAGE:
            signal = RR_GTK_GRAPH_SIGNAL_MESSAGE;
            break;
         case RRUI_GTK_SIGNAL_MIDI:
            signal = RR_GTK_GRAPH_SIGNAL_SERIAL; /* distinct type, conservative drawing */
            break;
         default:
            break;
      }
      ports[i] = (rr_gtk_graph_port_t){
         .name = p->label, .signal = signal, .output = p->direction == RRS_PATCH_OUTPUT, .x = p->x, .y = p->y, .unbound = p->spare, .role = p->role,
         .color_variant = rr_gtk_graph_port_color_variant(signal, p->label)};
   }
   return TRUE;
}
gboolean rr_gtk_graph_trunk_label_edit(GtkWindow *parent, const char *label,
                                       char output[RRS_PATCH_TRUNK_LABEL_MAX]) {
   if (!output) return FALSE;
   GtkWidget *dialog = gtk_dialog_new_with_buttons("Trunk properties", parent, GTK_DIALOG_MODAL,
                                    "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, NULL);
   GtkWidget *area = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
   GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 7);
   gtk_container_set_border_width(GTK_CONTAINER(box), 12);
   gtk_box_pack_start(GTK_BOX(area), box, TRUE, TRUE, 0);
   GtkWidget *heading = gtk_label_new("Label / description (shared by both ends):");
   gtk_label_set_xalign(GTK_LABEL(heading), 0.);
   gtk_box_pack_start(GTK_BOX(box), heading, FALSE, FALSE, 0);
   GtkWidget *entry = gtk_entry_new();
   gtk_entry_set_text(GTK_ENTRY(entry), label ? label : "");
   gtk_entry_set_max_length(GTK_ENTRY(entry), RRS_PATCH_TRUNK_LABEL_MAX - 1);
   gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
   gtk_widget_set_size_request(entry, 330, -1);
   gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);
   GtkWidget *note = gtk_label_new("The label appears on Trunk A and Trunk B and is available to scripts.");
   gtk_label_set_xalign(GTK_LABEL(note), 0.);
   gtk_box_pack_start(GTK_BOX(box), note, FALSE, FALSE, 0);
   GtkWidget *error = gtk_label_new("");
   gtk_label_set_xalign(GTK_LABEL(error), 0.);
   gtk_box_pack_start(GTK_BOX(box), error, FALSE, FALSE, 0);
   gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
   gtk_widget_show_all(gtk_dialog_get_content_area(GTK_DIALOG(dialog)));
   gboolean changed = FALSE;
   while (rrui_gtk_patch_dialog_run(GTK_DIALOG(dialog), GTK_WIDGET(parent)) == GTK_RESPONSE_ACCEPT) {
      const char *value = gtk_entry_get_text(GTK_ENTRY(entry));
      /* Keep the standalone GTK painter linkable without the patchbay
       * core library: this dialog only validates text, while each host's
       * graph setter performs its own authoritative validation. */
      const size_t len = strlen(value);
      gboolean valid = g_utf8_validate(value, -1, NULL) && len < RRS_PATCH_TRUNK_LABEL_MAX;
      for (size_t i = 0; valid && i < len; i++)
         if ((unsigned char)value[i] < 32 || (unsigned char)value[i] == 127) valid = FALSE;
      if (!valid) {
         gtk_label_set_text(GTK_LABEL(error), "Use a single-line label under 96 bytes.");
         continue;
      }
      g_strlcpy(output, value, RRS_PATCH_TRUNK_LABEL_MAX);
      changed = TRUE;
      break;
   }
   gtk_widget_destroy(dialog);
   return changed;
}
void rr_gtk_graph_typed_port_draw(cairo_t *cr, double x, double y, rr_gtk_graph_signal_t signal, gboolean output) {
   if (!cr) {
      return;
   }
   cairo_save(cr);
   const rr_gtk_graph_port_t port = {.signal = signal, .output = output};
   const rrui_patch_rgb_t rgb = rrui_patch_signal_rgb(rr_gtk_graph_port_style(&port));
   cairo_set_source_rgb(cr, rgb.r, rgb.g, rgb.b);
   pin(cr, x, y, FALSE, !output);
   cairo_restore(cr);
}

static void graph_node_body_path(cairo_t *cr, const rr_gtk_graph_node_t *n);
/* Toolkit-neutral geometry lives in librustyui; this is the only
 * Cairo adapter for the triple chevron glyph. Called by named and gain
 * ports, including the foreground socket redraw. */
static void graph_connector_chevrons(cairo_t *cr, double x, double y, gboolean output, gboolean right_edge, double opacity) {
   cairo_save(cr);
   cairo_set_source_rgba(cr, .98, .99, 1., opacity);
   cairo_set_line_width(cr, 1.35);
   cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
   cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
   for (unsigned i = 0; i < 3; i++) {
      double pts[6];
      rrui_patch_connector_chevron_points(x, y, output, right_edge, i, pts);
      cairo_move_to(cr, pts[0], pts[1]);
      cairo_line_to(cr, pts[2], pts[3]);
      cairo_line_to(cr, pts[4], pts[5]);
   }
   cairo_stroke(cr);
   cairo_restore(cr);
}
/* RustyRig socket tabs: the actual connection point stays at the original
 * coordinates, but the legible label belongs to the port, not the cable.
 * Color is inherited from the existing signal classes. */
/* Multiple accepted types are a HEADLESS pin contract projected into this
 * view. An amber rim is not the concrete wire color and never authorizes
 * a cast or changes the hit target. Unassigned paired-trunk spares use
 * their existing separate double-ring renderer. */
static void graph_port_multitype_rim(cairo_t *cr, const rr_gtk_graph_port_t *p,
                                    double ox, double oy) {
   if (!p || p->unbound || p->disabled ||
       !p->accepted_types ||
       !(p->accepted_types & (p->accepted_types - 1u))) return;
   cairo_save(cr);
   cairo_new_sub_path(cr);
   cairo_arc(cr,ox+p->x,oy+p->y,10.,0.,2.*G_PI);
   cairo_set_source_rgb(cr,1.,.58,.11);
   cairo_set_line_width(cr,2.);
   cairo_stroke(cr);
   cairo_restore(cr);
}
static void graph_port_tab_ex(cairo_t *cr, const rr_gtk_graph_port_t *p, double ox, double oy, gboolean full_height, const rr_gtk_graph_node_t *face) {
   if (!p || !p->name) {
      return;
   }
   /* Keep the stable socket identifier "NOTCH ACTIVE" for scripts and
    * hit-testing, but shorten its display caption inside the 72px inset
    * utility tab. The full name remains in the port catalog and tooltip. */
   /* AUDIO is a signal type, never a stereo cable. Preserve the actual
    * descriptor name (L IN/R IN, PCM RX, etc.) for scripting and tooltips;
    * each visible cable carries exactly one mono channel. */
   /* AUDIO describes the signal class, but it does not identify a socket:
    * the two stereo output lanes and an independent monitor/tone tap are
    * different jacks. Preserve their explicit human-facing labels while
    * keeping stable named socket IDs unchanged. */
   const char *caption = p->name;
   if (!g_strcmp0(p->name, "CV / GATE")) {
      /* Keep the familiar control name readable in its fixed-width tab. */
      caption = "CV/GATE";
   }
   if (p->signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
      /* A mono PCM cable uses the LEFT (blue) signal class. Never replace
       * named L/R, physical card, or other typed socket identities with
       * generic AUDIO IN/OUT; only normalize truly generic audio labels. */
      if (!g_strcmp0(p->name, "AUDIO") ||
          !g_strcmp0(p->name, "AUDIO IN") ||
          !g_strcmp0(p->name, "AUDIO OUT") ||
          !g_strcmp0(p->name, "IN") ||
          !g_strcmp0(p->name, "OUT"))
         caption = p->output ? "L OUT" : "L IN";
      else if (!g_strcmp0(p->name, "MONO TAP")) caption = "TAP";
      else if (!g_strcmp0(p->name, "MONITOR")) caption = "MON";
   } else if (!strcmp(p->name, "NOTCH ACTIVE")) caption = "ACTIVE";
   /* Preserve full captions; the bounded socket lane uses the measured
    * text width and wraps tall rows instead of shortening their names. */
   char state_caption[96];
   if (p->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN && p->show_boolean_state) {
      g_snprintf(state_caption, sizeof(state_caption), "%s %c", caption,
                 !p->boolean_valid ? '?' : p->boolean_high ? '1' : '0');
      caption = state_caption;
   }
   /* Live value metadata belongs to the host's wire annotation layer. */
   if (p->unbound) {
      /* An unassigned trunk circuit is a *connectable* neutral socket,
       * not a disabled one or a fixed-direction input/output. Use an
       * amber outlined row, a double ring, and a bright SPARE label so
       * it remains easy to find without implying a signal type. */
      cairo_save(cr);
      const double cx = ox + p->x, cy = oy + p->y;
      if (face && face->trunk_rows) {
         const double x = ox + 5.;
         const double y = cy - RRUI_TRUNK_ROW_HEIGHT * .5 + 3.;
         const double w = RR_GTK_GRAPH_NODE_W - 10.;
         const double h = RRUI_TRUNK_ROW_HEIGHT - 6.;
         cairo_rectangle(cr, x, y, w, h);
         cairo_set_source_rgba(cr, .96, .67, .17, .16);
         cairo_fill_preserve(cr);
         const double dashes[] = {4., 3.};
         cairo_set_dash(cr, dashes, 2, 0.);
         cairo_set_line_width(cr, 1.4);
         cairo_set_source_rgba(cr, 1., .76, .31, .85);
         cairo_stroke(cr);
         cairo_set_dash(cr, NULL, 0, 0);
         cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
         graph_cairo_font_size(cr, 10.);
         cairo_text_extents_t ext;
         cairo_text_extents(cr, "SPARE", &ext);
         cairo_set_source_rgba(cr, 1., .87, .57, 1.);
         cairo_move_to(cr, p->x < RR_GTK_GRAPH_NODE_W * .5 ?
                       cx + 17. : cx - 17. - ext.width, cy + 3.5);
         cairo_show_text(cr, "SPARE");
      }
      /* Always use an empty ring: direction/type are assigned only after
       * connection. A small center dot improves recognition at low zoom. */
      cairo_new_sub_path(cr);
      cairo_arc(cr, cx, cy, 7.5, 0., 2. * G_PI);
      cairo_set_source_rgba(cr, .07, .09, .12, .95);
      cairo_fill_preserve(cr);
      cairo_set_source_rgba(cr, 1., .78, .34, 1.);
      cairo_set_line_width(cr, 2.1);
      cairo_stroke(cr);
      cairo_new_sub_path(cr);
      cairo_arc(cr, cx, cy, 3., 0., 2. * G_PI);
      cairo_set_source_rgba(cr, 1., .87, .60, .95);
      cairo_set_line_width(cr, 1.2);
      cairo_stroke(cr);
      cairo_restore(cr);
      return;
   }
   const rrui_patch_signal_t type = rr_gtk_graph_port_style(p);
   rrui_patch_rgb_t color = rrui_patch_signal_rgb(type);
   double r = color.r, g = color.g, b = color.b;
   if (!p->disabled && p->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN && p->show_boolean_state) {
      /* A low signal is dim, an asserted signal is bright, and an
       * unavailable observation is neutral but still connectable. */
      if (!p->boolean_valid) {
         r = .46; g = .48; b = .50;
      } else if (!p->boolean_high) {
         r *= .48; g *= .48; b *= .48;
      }
   }
   if (graph_rackbay_enabled) {
      /* Rackbay jacks remain exactly at the patchbay's original pin
       * coordinates. Colored metal sockets replace rectangular tabs;
       * cables plug into the dark center, just as in VCV Rack. */
      double x = ox + p->x, y = oy + p->y;
      cairo_save(cr);
      cairo_arc(cr, x, y, 8., 0, 2. * G_PI);
      cairo_set_source_rgb(cr, .065, .08, .1);
      cairo_fill_preserve(cr);
      cairo_set_source_rgb(cr, .53, .6, .65);
      cairo_set_line_width(cr, 1.8);
      cairo_stroke(cr);
      cairo_arc(cr, x, y, 5.6, 0, 2. * G_PI);
      cairo_set_source_rgba(cr, r, g, b, p->disabled ? .18 : .94);
      cairo_set_line_width(cr, 2.3);
      cairo_stroke(cr);
      cairo_arc(cr, x, y, 2.8, 0, 2. * G_PI);
      cairo_set_source_rgb(cr, .015, .022, .03);
      cairo_fill(cr);
      cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
      graph_cairo_font_size(cr, 8.);
      cairo_text_extents_t ext;
      cairo_text_extents(cr, caption, &ext);
      cairo_set_source_rgba(cr, .91, .94, .96, p->disabled ? .5 : .93);
      cairo_move_to(cr, p->output ? x - 12. - ext.x_advance : x + 12., y + 3.);
      cairo_show_text(cr, caption);
      graph_port_multitype_rim(cr,p,ox,oy);
      cairo_restore(cr);
      return;
   }
   cairo_save(cr);
   /* Measure the exact visible caption so L/R/mono labels fit their tabs. */
   /* Width, text lane and socket mating geometry live in librustyui.
    * Both Client Routing and SrvRouting use this single implementation. */
   const gboolean inset = p->x > 1. && p->x < RR_GTK_GRAPH_NODE_W - 1.;
   /* Measure with exactly the same font used to paint the socket. */
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_new();
   pango_font_description_set_family(font, GRAPH_UI_FAMILY);
   pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
   pango_font_description_set_absolute_size(font, 12. * graph_text_scale * PANGO_SCALE);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_text(layout, caption, -1);
   int advance = 0;
   pango_layout_get_pixel_size(layout, &advance, NULL);
   rrui_patch_port_layout_t tab = rrui_patch_face_port_layout(
      ox + p->x, oy + p->y, advance, type, p->output, inset, full_height);
   /* Only the chevron glyph projects beyond the connection edge.
    * Leave the colored tab, its label, and the electrical endpoint fixed. */
   double x = tab.bounds.x, y = tab.bounds.y;
   double w = tab.bounds.w, h = tab.bounds.h;
   if (face && face->trunk_rows) {
      /* One full-width band per circuit; the connector still sits on
       * the real input/output edge. Reserve space for either arrow. */
      x = ox + 2.;
      y = oy + p->y - RRUI_TRUNK_ROW_HEIGHT * .5 + 2.;
      w = RR_GTK_GRAPH_NODE_W - 4.;
      h = RRUI_TRUNK_ROW_HEIGHT - 4.;
      tab.label_x = ox + 14.;
      tab.label_width = RR_GTK_GRAPH_NODE_W - 28.;
   }
   /* Shaped utility sockets are inset from an angled silhouette.
    * Clip only their colored backing and caption, never the chevron:
    * the glyph alone is allowed to project past the connection point. */
   cairo_save(cr);
   if (face) {
      /* Clip the colored band and its caption to the exact block face. */
      graph_node_body_path(cr, face);
      cairo_clip(cr);
   } else if (inset) {
      rr_gtk_graph_shape_path(cr, RR_GTK_GRAPH_SHAPE_UTILITY, ox, oy, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_NODE_H);
      cairo_clip(cr);
   }
   cairo_rectangle(cr, x, y, w, h);
   cairo_set_source_rgba(cr, r, g, b, p->disabled ? .13 : .24);
   cairo_set_line_width(cr, 4.);
   cairo_stroke(cr);
   cairo_rectangle(cr, x, y, w, h);
   cairo_set_source_rgba(cr, r, g, b, p->disabled ? .12 : .43);
   cairo_fill_preserve(cr);
   cairo_set_source_rgba(cr, r, g, b, p->disabled ? .36 : .94);
   cairo_set_line_width(cr, 1.);
   cairo_stroke(cr);
   /* Direction is shown by triple-chevron sockets while signal type is
    * always represented by the colored backing. Ellipsize long names. */
   cairo_set_source_rgba(cr, .98, .99, 1., p->disabled ? .48 : .98);
   /* Full-height ports may wrap to two lines. Compact utility tabs
    * remain single-line so they cannot overlap the next socket. */
   /* A gain-bearing tab needs three separate lanes: rail, caption and
    * numeric value. Keep its label single-line instead of wrapping into
    * the controls. Other full-height tabs may wrap as before. */
   const gboolean gain_tab = full_height && h >= 30.;
   double label_size = (gain_tab ? 11. : 12.) * graph_text_scale;
   pango_font_description_set_absolute_size(font, label_size * PANGO_SCALE);
   pango_layout_set_font_description(layout, font);
   const gboolean wrap = h >= 30. && !gain_tab;
   pango_layout_set_width(layout, (int)(tab.label_width * PANGO_SCALE));
   pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
   pango_layout_set_single_paragraph_mode(layout, !wrap);
   if (wrap) {
      pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
      pango_layout_set_height(layout, -2);
   }
   pango_layout_set_text(layout, caption, -1);
   int text_width = 0, text_height = 0;
   pango_layout_get_pixel_size(layout, &text_width, &text_height);
   /* Enlarged text never changes electrical endpoints. Shrink to the tab's
    * actual height and clip any remaining overflow rather than cover a
    * neighboring pin or gain rail. */
   while (text_height > h - 2. && label_size > 8.) {
      label_size = MAX(8., label_size - .5);
      pango_font_description_set_absolute_size(font, label_size * PANGO_SCALE);
      pango_layout_set_font_description(layout, font);
      pango_layout_get_pixel_size(layout, &text_width, &text_height);
   }
   cairo_save(cr);
   cairo_rectangle(cr, x + 1., y + 1., MAX(0., w - 2.), MAX(0., h - 2.));
   cairo_clip(cr);
   graph_text_move_to(cr, tab.label_x, y + MAX(1., (h - text_height) * .5));
   pango_cairo_show_layout(cr, layout);
   cairo_restore(cr);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_restore(cr); /* end colored body/label clip */
   /* Connector symbols are distinct from connected-wire endpoints. */
   graph_connector_chevrons(cr, ox + p->x, oy + p->y, p->output, p->x >= RR_GTK_GRAPH_NODE_W * .5, p->disabled ? .48 : .98);
   graph_port_multitype_rim(cr,p,ox,oy);
   /* No vertical | cap: an actual cable gets a single source/dest
    * arrow in the foreground wire pass. Unconnected tabs keep >>>/<<<. */
   cairo_restore(cr);
}

static void graph_port_tab(cairo_t *cr, const rr_gtk_graph_port_t *p, double ox, double oy) {
   graph_port_tab_ex(cr, p, ox, oy, FALSE, NULL);
}
static void graph_port_tab_node(cairo_t *cr, const rr_gtk_graph_port_t *p, const rr_gtk_graph_node_t *node) {
   graph_port_tab_ex(cr, p, node->x, node->y, FALSE, node);
}

/* Only PCM pins or slider-bearing controls use tall strips. All
 * other controls are compact, even if their side has spare room.
 * Adjacent lanes may also force a compact strip to avoid overlap. */
static gboolean graph_port_full_height(const rr_gtk_graph_node_t *node, guint index) {
   if (!node || !node->ports || index >= node->port_count) {
      return FALSE;
   }
   const rr_gtk_graph_port_t *p = &node->ports[index];
   if (!p->gain_slider)
      return FALSE;
   for (guint i = 0; i < node->port_count; i++) {
      if (i == index || node->ports[i].disabled) {
         continue;
      }
      const rr_gtk_graph_port_t *other = &node->ports[i];
      if (other->output == p->output && fabs(other->y - p->y) < 34.) {
         return FALSE;
      }
   }
   return TRUE;
}
void rr_gtk_graph_named_port_draw(cairo_t *cr, double x, double y, rr_gtk_graph_signal_t signal, gboolean output, const char *name) {
   if (!cr || !name) {
      return;
   }
   /* Reuse the same faceplate, label lanes and chevrons as graph nodes.
    * Translate the logical utility socket to the caller's exact endpoint. */
   const double px = output ? RR_GTK_GRAPH_NODE_W : 0.;
   rr_gtk_graph_port_t port = {.name = name, .signal = signal, .output = output, .x = px, .y = RR_GTK_GRAPH_PORT_Y(55), .disabled = FALSE};
   graph_port_tab(cr, &port, x - px, y - port.y);
}

/* A filled circle sends audio; a hollow, heavy ring receives it. Keep this shared between the horizontal Routing and vertical editor. */
static void pin(cairo_t *cr, double x, double y, gboolean bypass, gboolean input) {
   if (bypass) {
      cairo_set_source_rgb(cr, .96, .65, .27);
   }
   if (graph_rackbay_enabled) {
      /* Cairo arcs join an existing current point with a straight segment.
       * Text, previous sockets and wire labels may leave a current point
       * even when their paint is finished. Start the next jack as its own
       * path or Rackbay gets long diagonal lines through its faceplates. */
      cairo_new_path(cr);
      /* Any implicit PCM/PTT/numeric pin gets the same recessed connector
       * treatment as explicit named ports. The socket CENTER is unchanged. */
      double r = 0., g = 0., b = 0., a = 0.;
      cairo_save(cr);
      cairo_pattern_t *source = cairo_pattern_reference(cairo_get_source(cr));
      if (cairo_pattern_get_type(source) == CAIRO_PATTERN_TYPE_SOLID) {
         cairo_pattern_get_rgba(source, &r, &g, &b, &a);
      } else {
         r = .4;
         g = .8;
         b = .95;
      }
      cairo_new_path(cr);
      cairo_arc(cr, x, y, 8., 0., 2. * G_PI);
      cairo_set_source_rgb(cr, .08, .10, .12);
      cairo_fill_preserve(cr);
      cairo_set_source_rgb(cr, .57, .63, .69);
      cairo_set_line_width(cr, 1.8);
      cairo_stroke(cr);
      cairo_new_path(cr);
      cairo_arc(cr, x, y, 5.4, 0., 2. * G_PI);
      cairo_set_source_rgba(cr, r, g, b, .96);
      cairo_set_line_width(cr, 2.1);
      cairo_stroke(cr);
      cairo_new_path(cr);
      cairo_arc(cr, x, y, 3.1, 0., 2. * G_PI);
      cairo_set_source_rgb(cr, .012, .020, .028);
      cairo_fill(cr);
      if (!input) {
         cairo_new_path(cr);
         cairo_arc(cr, x, y, 1.1, 0., 2. * G_PI);
         cairo_set_source_rgb(cr, r, g, b);
         cairo_fill(cr);
      }
      cairo_pattern_destroy(source);
      cairo_restore(cr);
      return;
   }
   /* Flat terminal instead of a circle; hit-testing stays at (x,y). */
   cairo_rectangle(cr, x - 1.5, y - 4., 3., 8.);
   cairo_fill(cr);
}

static void graph_arrow(cairo_t *cr, double x, double y, double dx, double dy, double size) {
   double length = hypot(dx, dy);

   if (length < 0.001) {
      return;
   }
   dx /= length;
   dy /= length;
   cairo_new_path(cr);
   cairo_move_to(cr, x, y);
   cairo_line_to(cr, x - size * dx - .52 * size * dy, y - size * dy + .52 * size * dx);
   cairo_line_to(cr, x - size * dx + .52 * size * dy, y - size * dy - .52 * size * dx);
   cairo_close_path(cr);
   cairo_fill(cr);
}

static double pin_y(const rr_gtk_graph_node_t *n, rr_gtk_graph_pin_t channel, gboolean bypass) {
   if (bypass) {
      return n->y + RR_GTK_GRAPH_NODE_H - 13.;
   }

   if (n->stereo_pins) {
      if (channel == RR_GTK_GRAPH_PIN_RIGHT) {
         return n->y + RR_GTK_GRAPH_PIN_R_Y;
      }

      return n->y + RR_GTK_GRAPH_PIN_L_Y;
   }

   return n->y + RR_GTK_GRAPH_PIN_MONO_Y;
}

/* The vertical pipeline editor uses the same mated-chevron geometry,
 * rotated 90 degrees so the cable enters the receiving top socket. */
static void graph_mating_chevrons_down(cairo_t *cr, double x, double y) {
   cairo_save(cr);
   cairo_set_line_width(cr, 2.);
   cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
   for (unsigned i = 0; i < 3; i++) {
      double p[6];
      rrui_patch_chevron_points(y, x, 1, i, p);
      cairo_move_to(cr, p[1], p[0]);
      cairo_line_to(cr, p[3], p[2]);
      cairo_line_to(cr, p[5], p[4]);
   }
   cairo_stroke(cr);
   cairo_restore(cr);
}
/* Place top/bottom port labels outside their blocks, consistently to
 * the LEFT of the pin rather than centered inside the block silhouette. */
static void graph_vertical_pin_label(cairo_t *cr, const char *label, double x, double y, gboolean bottom) {
   cairo_save(cr);
   cairo_set_source_rgb(cr, .85, .89, .93);
   cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
   graph_cairo_font_size(cr, 9.);
   cairo_text_extents_t ext;
   cairo_text_extents(cr, label, &ext);
   cairo_move_to(cr, x - ext.width - ext.x_bearing - 11., bottom ? y + 16. : y - 9.);
   cairo_show_text(cr, label);
   cairo_restore(cr);
}

/* Inactive state owns a quiet translucent backplate, much like a
 * rig group's green region, but sized to the individual block. It is
 * deliberately paint-only: no hitbox, collision geometry, graph mutation
 * or ownership grouping is implied. Selected blocks retain blue faces. */
static void graph_inactive_backplates(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint count) {
   for (guint i = 0; i < count; i++) {
      const rr_gtk_graph_node_t *n = &nodes[i];
      if (n->hidden || n->ports_only || (!n->stale && !n->failed))
         continue;
      const double pad = 10., radius = 10.;
      const double x = MAX(0., n->x - pad), y = MAX(0., n->y - pad);
      const double w = RR_GTK_GRAPH_NODE_W + 2. * pad;
      const double h = rr_gtk_graph_node_height(n) + 2. * pad;
      cairo_save(cr);
      cairo_new_path(cr);
      cairo_arc(cr, x + w - radius, y + radius, radius, -G_PI_2, 0.);
      cairo_arc(cr, x + w - radius, y + h - radius, radius, 0., G_PI_2);
      cairo_arc(cr, x + radius, y + h - radius, radius, G_PI_2, G_PI);
      cairo_arc(cr, x + radius, y + radius, radius, G_PI, 3. * G_PI_2);
      cairo_close_path(cr);
      cairo_set_source_rgba(cr, .92, .17, .22, .13);
      cairo_fill_preserve(cr);
      /* Tiny round dashes read as dots, not as the long dashed inactive
       * cables. The status belongs to the block, never to its connections. */
      cairo_set_source_rgba(cr, .95, .24, .27, .82);
      cairo_set_line_width(cr, 2.2);
      cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
      const double dots[] = {.1, 4.5};
      cairo_set_dash(cr, dots, G_N_ELEMENTS(dots), 0.);
      cairo_stroke(cr);
      cairo_restore(cr);
   }
}
/* Keep the existing audio-routing canvas unchanged. The pipeline editor uses these same nodes and line colors with vertical port placement. */
/* Host-classified block health next to the title; no DSP access here. */
static gboolean graph_health_position(cairo_t *cr, const rr_gtk_graph_node_t *n, double *out_x, double *out_y) {
   const gboolean shaped = !graph_rackbay_enabled &&
      (n->shape != RR_GTK_GRAPH_SHAPE_RECT || n->fwdsp);
   double cx = n->x + 16., cy = n->y + 16.;
   if (shaped) {
      /* Find a complete 22px square inside the actual face, including
       * clearance around the 18px indicator. Tall and curved faces
       * need different insets from the ordinary utility outline. */
      const double h = rr_gtk_graph_node_height(n);
      cairo_save(cr);
      graph_node_body_path(cr, n);
      gboolean found = FALSE;
      for (double y = 25.; y <= h * .5 && !found; y += 2.) {
         for (double x = 35.; x <= RR_GTK_GRAPH_NODE_W * .5; x += 2.) {
            if (cairo_in_fill(cr, n->x + x - 11., n->y + y - 11.) &&
                cairo_in_fill(cr, n->x + x + 11., n->y + y - 11.) &&
                cairo_in_fill(cr, n->x + x - 11., n->y + y + 11.) &&
                cairo_in_fill(cr, n->x + x + 11., n->y + y + 11.)) {
               cx = n->x + x;
               cy = n->y + y;
               found = TRUE;
               break;
            }
         }
      }
      cairo_new_path(cr);
      cairo_restore(cr);
      if (!found) {
         return FALSE;
      }
   }
   *out_x = cx;
   *out_y = cy;
   return TRUE;
}
static void graph_health_icon(cairo_t *cr, const rr_gtk_graph_node_t *n) {
   guint8 state = n->health_icon;
   /* Explicit neutral = configured but not connected/observed.
    * Do not paint every dormant transport red: red is reserved for a
    * failure, while a saved unobserved route is neither online nor broken. */
   if (n->failed || n->deleted)
      state = 3;
   else if (n->stale || n->runtime_led == 4)
      state = 4;
   else if (!state)
      state = n->runtime_led == 1 ? 1 : n->runtime_led == 2 ? 2 :
              n->runtime_led == 3 ? 3 : 0;
   if (!state || n->ports_only) return;
   /* Shaped utility blocks cut away the upper-left corner. Place the
    * indicator inside the actual silhouette instead of clipping it. */
   double cx, cy;
   if (!graph_health_position(cr, n, &cx, &cy)) {
      return;
   }
   double red = .25, green = .86, blue = .45;
   if (state == 2) { red = .99; green = .76; blue = .16; }
   if (state == 3) { red = .98; green = .27; blue = .22; }
   if (state == 4) { red = .61; green = .64; blue = .68; }
   cairo_save(cr);
   cairo_set_source_rgba(cr, .03, .06, .09, .78);
   cairo_arc(cr, cx, cy, 9., 0., 2. * G_PI);
   cairo_fill(cr);
   cairo_set_source_rgb(cr, red, green, blue);
   cairo_set_line_width(cr, 1.5);
   cairo_arc(cr, cx, cy, 7., 0., 2. * G_PI);
   cairo_stroke(cr);
   cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
   cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
   cairo_set_line_width(cr, 2.2);
   if (state == 1 || state == 5) {
      cairo_move_to(cr, cx - 4., cy);
      cairo_line_to(cr, cx - 1., cy + 3.);
      cairo_line_to(cr, cx + 4.5, cy - 4.);
      cairo_stroke(cr);
   } else {
      cairo_move_to(cr, cx, cy - 4.);
      cairo_line_to(cr, cx, cy + 1.);
      cairo_stroke(cr);
      cairo_arc(cr, cx, cy + 4.2, 1., 0., 2. * G_PI);
      cairo_fill(cr);
   }
   cairo_restore(cr);
}
void rr_gtk_graph_draw_vertical(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges) {
   if ((!nodes && n_nodes) || (!edges && n_edges)) {
      return;
   }
   /* Red inactive backplates belong behind wires and faceplates. */
   graph_inactive_backplates(cr, nodes, n_nodes);
   /* Draw the vertical edges first, then the same block primitives through a translated/rotated node drawing pass. */
   cairo_set_line_width(cr, 2.);

   for (guint i = 0; i < n_edges; i++) {
      const rr_gtk_graph_edge_t *e = &edges[i];

      if (e->from >= n_nodes || e->to >= n_nodes) {
         continue;
      }
      const rr_gtk_graph_node_t *a = &nodes[e->from], *b = &nodes[e->to];
      if (a->hidden || b->hidden) {
         continue;
      }
      const double sx = a->x + RR_GTK_GRAPH_NODE_W / 2.;
      const double sy = a->y + RR_GTK_GRAPH_NODE_H;
      const double dx = b->x + RR_GTK_GRAPH_NODE_W / 2.;
      const double dy = b->y;

      if (e->kind == RR_GTK_GRAPH_COS) {
         cairo_set_source_rgb(cr, 1., .87, .13);
         cairo_set_dash(cr, NULL, 0, 0);
      } else if (e->kind == RR_GTK_GRAPH_CONTROL) {
         cairo_set_source_rgb(cr, .96, .20, .20);
         cairo_set_dash(cr, NULL, 0, 0);
      } else if (e->kind == RR_GTK_GRAPH_BYPASS) {
         cairo_set_source_rgb(cr, .96, .65, .27);
         const double dash[] = {6, 5};
         cairo_set_dash(cr, dash, 2, 0);
      } else {
         cairo_set_source_rgb(cr, .34, .78, .93);
         cairo_set_dash(cr, NULL, 0, 0);
      }
      cairo_move_to(cr, sx, sy);
      cairo_curve_to(cr, sx, (sy + dy) / 2., dx, (sy + dy) / 2., dx, dy);
      cairo_stroke(cr);
      cairo_set_dash(cr, NULL, 0, 0);
      if (graph_rackbay_enabled) {
         graph_arrow(cr, dx, dy, 0, 1, 8);
      } else {
         graph_mating_chevrons_down(cr, dx, dy);
      }
   }

   cairo_set_dash(cr, NULL, 0, 0);

   /* Selection is blue; inactive/failed is red; group borders remain
    * green and are drawn by the enclosing patchbay group overlay.
    * The same outline policy applies to vertical and regular sockets. */
   /* Shared block dimensions, palette and type hierarchy with the audio graph; port dots move to the top and bottom on this canvas. */
   for (guint i = 0; i < n_nodes; i++) {
      const rr_gtk_graph_node_t *n = &nodes[i];
      if (n->hidden) {
         continue;
      }
      cairo_set_source_rgb(cr,
                           n->stale      ? .23
                           : n->failed   ? .40
                           : n->selected ? .20
                                         : .15,
                           n->stale      ? .24
                           : n->failed   ? .18
                           : n->selected ? .38
                                         : .25,
                           n->stale      ? .26
                           : n->failed   ? .18
                           : n->selected ? .56
                                         : .34);
      rr_gtk_graph_shape_path(cr, n->shape, n->x, n->y, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_NODE_H);
      cairo_fill_preserve(cr);
      /* Gold denotes a network boundary. Selection and real fault colors
       * outrank the resource kind; the existing socket palette is unchanged. */
      gboolean gold = n->network_transport && !n->selected && !n->stale && !n->failed;
      cairo_set_source_rgb(cr, n->selected ? .27 : (n->stale || n->failed ? .95 : gold ? .97 : .53),
                                  n->selected ? .74 : (n->stale || n->failed ? .23 : gold ? .67 : .65),
                                  n->selected ? 1.  : (n->stale || n->failed ? .27 : gold ? .19 : .75));
      cairo_set_line_width(cr, n->selected ? 3.2 : (n->stale || n->failed ? 2.5 : gold ? 2.5 : 1.3));
      cairo_stroke(cr);
      if (n->shape != RR_GTK_GRAPH_SHAPE_RECT) {
         cairo_set_source_rgb(cr, .53, .65, .75);
         graph_shape_decoration(cr, n->shape, n->x, n->y, RR_GTK_GRAPH_NODE_W, RR_GTK_GRAPH_NODE_H);
      }
      /* GTK/Pango handles Windows font fallback and subpixel hinting more
       * reliably than Cairo's toy text API. Keep captions in their block. */
      cairo_save(cr);
      cairo_rectangle(cr, n->x + 7., n->y + 7.,
                      RR_GTK_GRAPH_NODE_W - 14., RR_GTK_GRAPH_NODE_H - 14.);
      cairo_clip(cr);
      PangoLayout *caption = pango_cairo_create_layout(cr);
      PangoFontDescription *caption_font = pango_font_description_from_string("Sans Bold 13");
      graph_scale_pango_font(caption_font);
      pango_layout_set_width(caption, (int)((RR_GTK_GRAPH_NODE_W - 20.) * PANGO_SCALE));
      pango_layout_set_ellipsize(caption, PANGO_ELLIPSIZE_END);
      pango_layout_set_single_paragraph_mode(caption, TRUE);
      cairo_set_source_rgb(cr, 1., 1., 1.);
      pango_layout_set_font_description(caption, caption_font);
      pango_layout_set_text(caption, n->title ? n->title : "Node", -1);
      const gboolean has_health = n->health_icon || n->runtime_led || n->failed || n->stale;
      const gboolean shaped_header = !graph_rackbay_enabled &&
         (n->shape != RR_GTK_GRAPH_SHAPE_RECT || n->fwdsp);
      /* Shaped faces move the health lamp inward to clear the angled edge.
       * Start the title after that actual inset, not at the rectangular
       * faceplate's old 30px offset. */
      double icon_x, icon_y;
      const gboolean inset = shaped_header && has_health &&
         graph_health_position(cr, n, &icon_x, &icon_y);
      const double title_x = inset ? icon_x - n->x + 13. : (has_health ? 30. : 10.);
      const double title_y = inset ? icon_y - n->y - 8. : 9.;
      pango_layout_set_width(caption, (int)(MAX(1., RR_GTK_GRAPH_NODE_W - title_x - 10.) * PANGO_SCALE));
      cairo_move_to(cr, n->x + title_x, n->y + title_y);
      pango_cairo_show_layout(cr, caption);
      graph_health_icon(cr, n);

      pango_font_description_set_weight(caption_font, PANGO_WEIGHT_MEDIUM);
      pango_font_description_set_size(caption_font, (int)round(11. * graph_text_scale * PANGO_SCALE));
      pango_layout_set_font_description(caption, caption_font);
      pango_layout_set_text(caption, n->subtitle ? n->subtitle : "", -1);
      pango_layout_set_width(caption, (int)((RR_GTK_GRAPH_NODE_W - 20.) * PANGO_SCALE));
      const double subtitle_y = inset ? MAX(32., title_y + 23.) : 32.;
      cairo_move_to(cr, n->x + 10, n->y + subtitle_y);
      pango_cairo_show_layout(cr, caption);
      if (n->detail && *n->detail) {
         pango_font_description_set_size(caption_font, (int)round(10. * graph_text_scale * PANGO_SCALE));
         pango_layout_set_font_description(caption, caption_font);
         pango_layout_set_text(caption, n->detail, -1);
         cairo_move_to(cr, n->x + 10, n->y + subtitle_y + 19.);
         pango_cairo_show_layout(cr, caption);
      }
      pango_font_description_free(caption_font);
      g_object_unref(caption);
      cairo_restore(cr);

      if (n->shape != RR_GTK_GRAPH_SHAPE_RECT) {
         for (guint p = 0; n->ports && p < n->port_count && p < 256; ++p) {
            const rr_gtk_graph_port_t *port = &n->ports[p];
            if (port->x < 0 || port->x > RR_GTK_GRAPH_NODE_W || port->y < 0 || port->y > RR_GTK_GRAPH_NODE_H) {
               continue;
            }
            if (graph_rackbay_enabled) {
               graph_port_tab_node(cr, port, n);
            } else {
               cairo_save(cr);
               graph_node_body_path(cr, n);
               cairo_clip(cr);
               graph_port_tab_node(cr, port, n);
               cairo_restore(cr);
            }
         }
         continue;
      }
      if (n->cos_input) {
         cairo_set_source_rgb(cr, 1., .87, .13);
         pin(cr, n->x + RR_GTK_GRAPH_NODE_W - 12., n->y, FALSE, TRUE);
         graph_vertical_pin_label(cr, "COS", n->x + RR_GTK_GRAPH_NODE_W - 12., n->y, FALSE);
      }

      if (n->cos_pin) {
         cairo_set_source_rgb(cr, 1., .87, .13);
         pin(cr, n->x + RR_GTK_GRAPH_NODE_W - 12., n->y + RR_GTK_GRAPH_NODE_H, FALSE, FALSE);
         graph_vertical_pin_label(cr, "COS", n->x + RR_GTK_GRAPH_NODE_W - 12., n->y + RR_GTK_GRAPH_NODE_H, TRUE);
      }
      cairo_set_source_rgb(cr, .30, .77, .92);

      if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
         pin(cr, n->x + RR_GTK_GRAPH_NODE_W / 2., n->y, FALSE, TRUE);
         graph_vertical_pin_label(cr, "IN", n->x + RR_GTK_GRAPH_NODE_W / 2., n->y, FALSE);
      }

      if (n->io != RR_GTK_GRAPH_IO_SINK) {
         pin(cr, n->x + RR_GTK_GRAPH_NODE_W / 2., n->y + RR_GTK_GRAPH_NODE_H, FALSE, FALSE);
         graph_vertical_pin_label(cr, "OUT", n->x + RR_GTK_GRAPH_NODE_W / 2., n->y + RR_GTK_GRAPH_NODE_H, TRUE);
      }
   }
}

gboolean rr_gtk_graph_wire_pair(const rr_gtk_graph_node_t *nodes, guint count,
   rr_gtk_graph_hit_t a, rr_gtk_graph_hit_t b,
   rr_gtk_graph_hit_t *source, rr_gtk_graph_hit_t *destination) {
   if (!nodes || !source || !destination || !a.on_port || !b.on_port ||
       a.node >= count || b.node >= count || a.node == b.node ||
       nodes[a.node].hidden || nodes[b.node].hidden ||
       !nodes[a.node].ports || !nodes[b.node].ports ||
       a.port >= nodes[a.node].port_count || b.port >= nodes[b.node].port_count)
      return FALSE;
   const rr_gtk_graph_port_t *pa = &nodes[a.node].ports[a.port], *pb = &nodes[b.node].ports[b.port];
   if ((pa->disabled && !pa->allow_inactive_patch) ||
       (pb->disabled && !pb->allow_inactive_patch) || (pa->unbound && pb->unbound)) return FALSE;
   gboolean a_out = pa->unbound ? !pb->output : pa->output;
   gboolean b_out = pb->unbound ? !pa->output : pb->output;
   if (a_out == b_out) return FALSE;
   *source = a_out ? a : b;
   *destination = a_out ? b : a;
   return TRUE;
}
gboolean rr_gtk_graph_hit(const rr_gtk_graph_node_t *nodes, guint count, double x, double y, double radius, rr_gtk_graph_hit_t *hit) {
   if (!nodes || !hit || radius < 0.) {
      return FALSE;
   }
   double nearest = radius;
   gboolean found_pin = FALSE;
   for (guint n = count; n > 0; n--) {
      const guint i = n - 1;
      const rr_gtk_graph_node_t *node = &nodes[i];
      if (node->hidden || !node->ports) {
         continue;
      }
      for (guint p = 0; p < node->port_count; p++) {
         const rr_gtk_graph_port_t *port = &node->ports[p];
         if (port->disabled && !port->allow_inactive_patch) {
            continue;
         }
         /* Spare trunk channels are direction-neutral. Accept drops from
          * either edge of the row (and on its caption), then let the host
          * bind the actual direction from the connected terminal. */
         const gboolean spare_row = node->trunk_rows && port->unbound &&
            x >= node->x - radius && x <= node->x + RR_GTK_GRAPH_NODE_W + radius &&
            fabs(node->y + port->y - y) <= MIN(radius, RRUI_TRUNK_ROW_HEIGHT * .5);
         const double distance = spare_row ? fabs(node->y + port->y - y) :
            rr_gtk_graph_port_distance(node->x, node->y, port, x, y);
         if (distance <= nearest && (!found_pin || distance < nearest)) {
            nearest = distance;
            found_pin = TRUE;
            *hit = (rr_gtk_graph_hit_t){.node = i, .port = p, .on_port = TRUE};
         }
      }
   }
   if (found_pin) return TRUE;
   for (guint n = count; n > 0; n--) {
      guint i = n - 1;
      const rr_gtk_graph_node_t *node = &nodes[i];
      if (!node->hidden) {
         const double height = rr_gtk_graph_node_height(node);
         if (x >= node->x && x <= node->x + RR_GTK_GRAPH_NODE_W && y >= node->y && y <= node->y + height) {
            /* Most patchbay blocks are rectangles. Avoid allocating a Cairo
             * surface and context on every pointer-motion hit test. */
            gboolean inside = node->shape == RR_GTK_GRAPH_SHAPE_RECT;
            if (!inside) {
               cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
               cairo_t *cr = cairo_create(surface);
               graph_node_body_path(cr, node);
               inside = cairo_in_fill(cr, x, y);
               cairo_destroy(cr);
               cairo_surface_destroy(surface);
            }
            if (inside) {
               *hit = (rr_gtk_graph_hit_t){.node = i};
               return TRUE;
            }
         }
      }
   }
   return FALSE;
}
/* Keep long captions inside their blocks, never across neighboring sockets.
 * Full metadata remains accessible to the caller for tooltips/details. */
static void graph_node_caption_font(cairo_t *cr, const char *text, double text_x, double baseline,
                                    double node_x, gboolean technical) {
   const char *value = text ? text : "";
   const double left = MAX(text_x, node_x + 5.);
   const double right = node_x + RR_GTK_GRAPH_NODE_W - 6.;
   if (right <= left || !*value) {
      return;
   }
   cairo_save(cr);
   cairo_rectangle(cr, node_x + 5., baseline - 15. - 8. * (graph_text_scale - 1.),
                   RR_GTK_GRAPH_NODE_W - 10., 19. + 8. * (graph_text_scale - 1.));
   cairo_clip(cr);
   cairo_matrix_t matrix;
   cairo_get_font_matrix(cr, &matrix);
   double size = hypot(matrix.xx, matrix.yx);
   if (!isfinite(size) || size < 5. || size > 40.) {
      size = 10.;
   }
   /* Pango supplies proper UTF-8 shaping, font fallback and readable
    * ellipses; Cairo's toy text API clipped glyphs at random positions. */
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_new();
   pango_font_description_set_family(font, technical ? graph_data_font_family(pango_layout_get_context(layout)) : GRAPH_UI_FAMILY);
   pango_font_description_set_weight(font, technical ? PANGO_WEIGHT_MEDIUM :
      size >= 12. ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_MEDIUM);
   pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_width(layout, (int)((right - left) * PANGO_SCALE));
   pango_layout_set_height(layout, -1);
   pango_layout_set_single_paragraph_mode(layout, TRUE);
   pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
   if (technical) {
      PangoAttrList *attrs = pango_attr_list_new();
      pango_attr_list_insert(attrs, pango_attr_font_features_new("tnum=1"));
      pango_layout_set_attributes(layout, attrs);
      pango_attr_list_unref(attrs);
   }
   pango_layout_set_text(layout, value, -1);
   int lw = 0, lh = 0;
   pango_layout_get_pixel_size(layout, &lw, &lh);
   graph_text_move_to(cr, left, baseline - MIN((double)lh, 17. + 8. * MAX(0., graph_text_scale - 1.)) + 2.);
   pango_cairo_show_layout(cr, layout);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_restore(cr);
}
static void graph_node_caption(cairo_t *cr, const char *text, double text_x, double baseline, double node_x) {
   graph_node_caption_font(cr, text, text_x, baseline, node_x, FALSE);
}
/* Fit PCM footer text to the silhouette, not the connection envelope.
 * Sample the full text band with a small margin before Pango ellipsizes. */
static void graph_pcm_footer_caption(cairo_t *cr, const rr_gtk_graph_node_t *n,
                                     const char *value, double baseline) {
   if (graph_rackbay_enabled ||
       (n->shape == RR_GTK_GRAPH_SHAPE_RECT && !n->fwdsp)) {
      graph_node_caption_font(cr, value, n->x + 9., baseline, n->x, TRUE);
      return;
   }
   cairo_save(cr);
   graph_node_body_path(cr, n);
   /* Inset shapes may end at 90% of the connection envelope. */
   if (n->shape != RR_GTK_GRAPH_SHAPE_RECT &&
       n->shape != RR_GTK_GRAPH_SHAPE_CAPSULE) {
      baseline -= rr_gtk_graph_node_height(n) * .10;
   }
   double left = n->x + 9., right = n->x + RR_GTK_GRAPH_NODE_W - 9.;
   while (left < right &&
          (!cairo_in_fill(cr, left - 3., baseline - 10.) ||
           !cairo_in_fill(cr, left - 3., baseline + 3.))) {
      left += 1.;
   }
   while (right > left &&
          (!cairo_in_fill(cr, right + 3., baseline - 10.) ||
           !cairo_in_fill(cr, right + 3., baseline + 3.))) {
      right -= 1.;
   }
   cairo_new_path(cr);
   if (right > left) {
      cairo_rectangle(cr, left, baseline - 12., right - left, 16.);
      cairo_clip(cr);
      /* Adjust the caption's logical right edge to match the safe band. */
      graph_node_caption_font(cr, value, left, baseline,
                              right - RR_GTK_GRAPH_NODE_W + 6., TRUE);
   }
   cairo_restore(cr);
}
/* A measured, bounded UTF-8 caption. Word wrapping prefers spaces and
 * punctuation, but can break long IDs/URLs without widening the face.
 * The returned height is used to place the next caption, never a socket. */
static double graph_wrapped_caption(cairo_t *cr, const char *value,
                                    double x, double y, double width, double height,
                                    double size, gboolean bold, gboolean complete) {
   if (!value || !*value || width <= 0. || height <= 0.) {
      return 0.;
   }
   PangoLayout *layout = pango_cairo_create_layout(cr);
   PangoFontDescription *font = pango_font_description_new();
   pango_font_description_set_family(font, GRAPH_UI_FAMILY);
   pango_font_description_set_absolute_size(font, size * graph_text_scale * PANGO_SCALE);
   pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_MEDIUM);
   pango_layout_set_font_description(layout, font);
   pango_layout_set_text(layout, "Ag", -1);
   int line_height = 0;
   pango_layout_get_pixel_size(layout, NULL, &line_height);
   const int lines = MIN(2, (int)(height / MAX(1, line_height)));
   double used = 0.;
   if (lines > 0) {
      pango_layout_set_width(layout, (int)(width * PANGO_SCALE));
      pango_layout_set_height(layout, lines * line_height * PANGO_SCALE);
      pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
      pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
      pango_layout_set_text(layout, value, -1);
      int measured = 0;
      pango_layout_get_pixel_size(layout, NULL, &measured);
      if (measured <= height &&
          (!complete || !pango_layout_is_ellipsized(layout))) {
         cairo_save(cr);
         cairo_rectangle(cr, x, y, width, height);
         cairo_clip(cr);
         graph_text_move_to(cr, x, y);
         pango_cairo_show_layout(cr, layout);
         cairo_restore(cr);
         used = measured;
      }
   }
   pango_font_description_free(font);
   g_object_unref(layout);
   return used;
}
static void graph_wrapped_node_captions(cairo_t *cr,
                                        const rr_gtk_graph_node_t *node,
                                        double height) {
   const double end = rr_gtk_graph_caption_header_end(node);
   const double left = node->x + 10.;
   const double width = RR_GTK_GRAPH_NODE_W - 20.;
   double icon_x, icon_y;
   const gboolean shaped = !graph_rackbay_enabled && (node->shape != RR_GTK_GRAPH_SHAPE_RECT || node->fwdsp);
   const gboolean inset = shaped && graph_health_position(cr, node, &icon_x, &icon_y);
   const double title_left = inset ? icon_x - node->x + 13. : 29.;
   /* Reserve the health icon and any right-hand status/network badge.
    * Use a stable header even when a runtime state changes. */
   const double title_width = RR_GTK_GRAPH_NODE_W - title_left -
      ((node->stale || node->deleted || node->runtime_led == 4) ? 77. :
       node->network_transport ? 28. : 10.);
   double y = inset ? icon_y - node->y - 8. : 8.;
   const gboolean subtitle = node->subtitle && *node->subtitle;
   double used = graph_wrapped_caption(cr, node->title ? node->title : "Node",
      node->x + title_left, node->y + y, title_width,
      MIN(36., end - y - (subtitle ? 17. : 0.)), 13., TRUE, FALSE);
   y += used + 3.;
   if(graph_light_blocks() && !graph_rackbay_enabled)
      cairo_set_source_rgba(cr,.17,.25,.32,.94);
   else
      cairo_set_source_rgba(cr, .90, .94, .97, .96);
   used = graph_wrapped_caption(cr, node->subtitle, left, node->y + y,
      width, end - y, 11., FALSE, FALSE);
   if (used > 0.) {
      y += used + 3.;
   }
   if(graph_light_blocks() && !graph_rackbay_enabled)
      cairo_set_source_rgba(cr,.22,.30,.37,.96);
   else
      cairo_set_source_rgba(cr, .87, .93, .97, .98);
   /* Keep short detail in the header; long detail gets a separate lane
    * rather than ellipsizing it above the sockets. A user label tape owns
    * the lower face, so do not draw over it. */
   used = graph_wrapped_caption(cr, node->detail, left, node->y + y,
      width, end - y, 11., FALSE, TRUE);
   if (!used && !(node->label_tape && *node->label_tape) &&
       ((node->ports && node->port_count) || node->pcm_stats)) {
      const double footer_end = height - (node->pcm_stats ? 52. : 8.);
      double occupied = node->ports && node->port_count ? 0. : 142.;
      for (guint i = 0; node->ports && i < node->port_count && i < 256; i++) {
         const double y = node->ports[i].y;
         if (isfinite(y) && y > 0. && y < 2048.) {
            occupied = MAX(occupied, y + 23.);
         }
      }
      /* Compact faces may not have a separate description lane. Never
       * paint a fallback caption over a socket or its gain control. */
      const double lane_height = 27. * graph_text_scale;
       if (footer_end - lane_height - 2. >= occupied) {
          graph_wrapped_caption(cr, node->detail, left,
                                node->y + footer_end - lane_height,
                                width, lane_height, 11., FALSE, FALSE);
       }
   }
}
/* Geometry shared by rendering and host wire selection. Explicit port
 * coordinates are authoritative. Legacy edges use their resolved lanes. */
/* Geometry-scoped LRU. Full obstacle arrays can be tens of kilobytes
 * per edge: repeatedly hashing and comparing GBytes holding that entire
 * array dominated GTK draw time (including unrelated modal dialogs).
 * Fingerprint the initialized scalar values into two independent 64-bit
 * streams, then use a fixed-size 16-byte key. Two digests keep accidental
 * collisions negligible while invalidating routes on all geometry edits. */
#define GRAPH_ROUTE_CACHE_LIMIT 2048u
#define GRAPH_ROUTE_CACHE_BYTES (16u * 1024u * 1024u)
static GHashTable *graph_route_cache;
static GQueue graph_route_cache_order = G_QUEUE_INIT;
static gsize graph_route_cache_bytes;
typedef struct {
   rrui_wire_route_t route;
   GList *lru;
} graph_route_cache_value_t;
typedef struct {
   guint64 a,b;
} graph_route_fingerprint_t;
static void graph_route_fingerprint_add(graph_route_fingerprint_t *hash,
                                        const void *data,gsize size) {
   const guint8 *bytes=data;
   for(gsize i=0;i<size;i++) {
      hash->a=(hash->a ^ bytes[i])*G_GUINT64_CONSTANT(0x100000001b3);
      hash->b=(hash->b ^ bytes[i])*G_GUINT64_CONSTANT(0x9e3779b185ebca87);
      hash->b^=hash->b>>29;
   }
}
static void graph_route_cache_append(GByteArray *key,const void *value,gsize size) {
   g_byte_array_append(key,value,size);
}
static GBytes *graph_route_key(const rrui_wire_obstacle_t *boxes,guint count,
    double x0,double y0,double x1,double y1,int sd,int td,double bottom,
    double route_lane,rrui_wire_style_t style) {
   graph_route_fingerprint_t hash={
      G_GUINT64_CONSTANT(0xcbf29ce484222325),
      G_GUINT64_CONSTANT(0x6c62272e07bb0142)
   };
   const double geometry[]={x0,y0,x1,y1,bottom,graph_wire_sag,route_lane};
   const gint options[]={sd,td,(gint)style};
   graph_route_fingerprint_add(&hash,geometry,sizeof(geometry));
   graph_route_fingerprint_add(&hash,options,sizeof(options));
   graph_route_fingerprint_add(&hash,&count,sizeof(count));
   for(guint i=0;i<count;i++) {
      const double rect[]={boxes[i].left,boxes[i].top,
                           boxes[i].right,boxes[i].bottom};
      graph_route_fingerprint_add(&hash,rect,sizeof(rect));
   }
   return g_bytes_new(&hash,sizeof(hash));
}
static gboolean graph_route_cache_get(GBytes *key,rrui_wire_route_t *route) {
   if (!graph_route_cache) return FALSE;
   graph_route_cache_value_t *v=g_hash_table_lookup(graph_route_cache,key);
   if (!v) return FALSE;
   g_queue_unlink(&graph_route_cache_order,v->lru);
   g_queue_push_tail_link(&graph_route_cache_order,v->lru);
   *route=v->route;
   return TRUE;
}
static void graph_route_cache_put(GBytes *key,const rrui_wire_route_t *route) {
   gsize bytes=g_bytes_get_size(key)+sizeof(graph_route_cache_value_t)+128u;
   if (bytes>GRAPH_ROUTE_CACHE_BYTES) return;
   if (!graph_route_cache)
      graph_route_cache=g_hash_table_new_full(g_bytes_hash,g_bytes_equal,(GDestroyNotify)g_bytes_unref,g_free);
   while (g_hash_table_size(graph_route_cache)>=GRAPH_ROUTE_CACHE_LIMIT ||
          graph_route_cache_bytes+bytes>GRAPH_ROUTE_CACHE_BYTES) {
      GBytes *old=g_queue_pop_head(&graph_route_cache_order);
      graph_route_cache_bytes-=g_bytes_get_size(old)+sizeof(graph_route_cache_value_t)+128u;
      g_hash_table_remove(graph_route_cache,old);
   }
   graph_route_cache_value_t *v=g_new(graph_route_cache_value_t,1);
   v->route=*route;
   GBytes *owned=g_bytes_ref(key);
   g_queue_push_tail(&graph_route_cache_order,owned);
   v->lru=g_queue_peek_tail_link(&graph_route_cache_order);
   g_hash_table_insert(graph_route_cache,owned,v);
   graph_route_cache_bytes+=bytes;
}
#include <librustyui/gtk.patchbay.route-aisles.h>
/* Never join control, I/Q or other typed signals just because their
 * destination geometry overlaps. Only PCM sockets may share this visual
 * terminal lead. Legacy untyped NORMAL edges are PCM by contract. */
static gboolean graph_edge_pcm(const rr_gtk_graph_node_t *nodes,
      guint count, const rr_gtk_graph_edge_t *e) {
   if (!nodes || !e || e->kind != RR_GTK_GRAPH_NORMAL ||
       e->from >= count || e->to >= count) return FALSE;
   const rr_gtk_graph_node_t *from=&nodes[e->from], *to=&nodes[e->to];
   if (e->exact_ports || e->exact_from) {
      if (!from->ports || e->from_port >= from->port_count ||
          !from->ports[e->from_port].output ||
          from->ports[e->from_port].signal != RR_GTK_GRAPH_SIGNAL_AUDIO)
         return FALSE;
   }
   if (e->exact_ports || e->exact_to) {
      if (!to->ports || e->to_port >= to->port_count ||
          to->ports[e->to_port].output ||
          to->ports[e->to_port].signal != RR_GTK_GRAPH_SIGNAL_AUDIO)
         return FALSE;
   }
   return TRUE;
}
/* Compare actual PCM sockets rather than legacy L/R channel hints.
 * In particular, the fallback R->mono descriptor is not a second pin. */
static const rr_gtk_graph_port_t *graph_pcm_port(
      const rr_gtk_graph_node_t *n, const rr_gtk_graph_edge_t *e,
      gboolean output) {
   const gboolean exact=e->exact_ports || (output ? e->exact_from : e->exact_to);
   const guint pos=output ? e->from_port : e->to_port;
   if (exact)
      return n->ports && pos<n->port_count ? &n->ports[pos] : NULL;
   const rr_gtk_graph_port_t *p=rr_gtk_graph_find_port(n->ports,n->port_count,
      output,RR_GTK_GRAPH_SIGNAL_AUDIO,
      (output ? e->src_pin : e->dst_pin)==RR_GTK_GRAPH_PIN_RIGHT);
   return p ? p : rr_gtk_graph_find_port(n->ports,n->port_count,
      output,RR_GTK_GRAPH_SIGNAL_AUDIO,0);
}
static gboolean graph_same_pcm_socket(const rr_gtk_graph_node_t *nodes,
      const rr_gtk_graph_edge_t *a, const rr_gtk_graph_edge_t *b,
      gboolean output) {
   if ((output ? a->from : a->to)!=(output ? b->from : b->to))
      return FALSE;
   const rr_gtk_graph_node_t *n=&nodes[output ? a->from : a->to];
   const rr_gtk_graph_port_t *ap=graph_pcm_port(n,a,output);
   const rr_gtk_graph_port_t *bp=graph_pcm_port(n,b,output);
   if (ap || bp) return ap && ap==bp;
   if (a->exact_ports || b->exact_ports ||
       (output ? a->exact_from || b->exact_from : a->exact_to || b->exact_to))
      return FALSE;
   return !n->stereo_pins ||
      (output ? a->src_pin==b->src_pin : a->dst_pin==b->dst_pin);
}
static gboolean graph_same_pcm_pair(const rr_gtk_graph_node_t *nodes,
      guint count, const rr_gtk_graph_edge_t *a, const rr_gtk_graph_edge_t *b) {
   return graph_edge_pcm(nodes,count,a) && graph_edge_pcm(nodes,count,b) &&
      graph_same_pcm_socket(nodes,a,b,TRUE) &&
      graph_same_pcm_socket(nodes,a,b,FALSE);
}
/* Assign stable, distinct arrival lanes to separate producers feeding
 * the same input socket. Sorting by source geometry keeps the lanes stable
 * when the graph snapshot changes edge enumeration order. */
static gboolean graph_wire_fanin_approach(const rr_gtk_graph_node_t *nodes,
      guint count, const rr_gtk_graph_edge_t *edges, guint edge_count,
      guint index, double *offset, double *x_offset) {
   if (!nodes || !edges || index >= edge_count || !offset || !x_offset) return FALSE;
   const rr_gtk_graph_edge_t *e = &edges[index];
   if (!graph_edge_pcm(nodes,count,e)) return FALSE;
   unsigned rank = 0, total = 0;
   gboolean mixed_activity = FALSE;
   const gboolean inactive=e->pending ||
      nodes[e->from].stale || nodes[e->from].failed ||
      nodes[e->to].stale || nodes[e->to].failed;
   for (guint j = 0; j < edge_count; j++) {
      const rr_gtk_graph_edge_t *other = &edges[j];
      if (other->trunk_pair || other->kind != e->kind ||
          other->to != e->to || !graph_edge_pcm(nodes,count,other) ||
          nodes[other->from].hidden ||
          nodes[other->to].hidden ||
          !graph_same_pcm_socket(nodes,e,other,FALSE)) {
         continue;
      }
      if (j != index && other->pending==e->pending &&
          graph_same_pcm_pair(nodes,count,e,other)) continue;
      /* An offline remembered wire and a live wire still compete for
       * the same L/R input corridor. Rank them together so neither
       * overlays the other in the final approach to the socket. */
      const gboolean other_inactive=other->pending ||
         nodes[other->from].stale || nodes[other->from].failed ||
         nodes[other->to].stale || nodes[other->to].failed;
      if(other_inactive!=inactive) mixed_activity=TRUE;
      const rr_gtk_graph_node_t *oa = &nodes[other->from];
      const rr_gtk_graph_node_t *ea = &nodes[e->from];
      const unsigned other_source = (other->exact_ports || other->exact_from) ?
         other->from_port : other->src_pin;
      const unsigned this_source = (e->exact_ports || e->exact_from) ?
         e->from_port : e->src_pin;
      const gboolean prior = oa->y < ea->y ||
         (oa->y == ea->y && (oa->x < ea->x ||
         (oa->x == ea->x && (other_source < this_source ||
         (other_source == this_source && j < index)))));
      if (prior) rank++;
      total++;
   }
   if (total < 2) return FALSE;
   /* Distinct producers may legitimately feed the same input, but
    * they must not look like one merged net. Widen both approach lanes
    * so an inactive/red route cannot hide under another producer. */
   *offset = ((double)rank - ((double)total - 1.) * .5) * 24.;
   /* The input is one electrical/PCM destination net: distinct
    * producers branch into ONE explicit splice, not independent final
    * stubs drawn over each other. Leave a short common terminal lead.
    * L and R have separate target sockets and never share this splice. */
   /* A remembered/offline cable is a different visual state, not a
    * continuation of the live PCM net. Keep its final approach separate
    * so a red dashed lead cannot conceal the live cyan cable. */
   /* Mixed live/dormant cables are separate display tracks, never
    * one solid/dashed terminal run. Keep the shared end to a 12px socket
    * lead; same-state fan-ins can use a longer common cable. */
   *x_offset = mixed_activity ? 12. :
      MIN(112., (inactive ? 80. : 64.) +
                   ((double)total - 2.) * 16.);
   return TRUE;
}
/* Compare the actual output socket, not a legacy channel hint.
 * A mono producer may feed both ears of a stereo mixer; those are two
 * destination edges from ONE physical source pin and must share a stem. */
static gboolean graph_edge_same_source_socket(const rr_gtk_graph_node_t *nodes,
      const rr_gtk_graph_edge_t *a, const rr_gtk_graph_edge_t *b) {
   if (!nodes || !a || !b || a->from != b->from) return FALSE;
   if (a->kind==RR_GTK_GRAPH_NORMAL && b->kind==RR_GTK_GRAPH_NORMAL &&
       (!(a->exact_ports || a->exact_from) || (graph_pcm_port(&nodes[a->from],a,TRUE) &&
        graph_pcm_port(&nodes[a->from],a,TRUE)->signal==RR_GTK_GRAPH_SIGNAL_AUDIO)) &&
       (!(b->exact_ports || b->exact_from) || (graph_pcm_port(&nodes[b->from],b,TRUE) &&
        graph_pcm_port(&nodes[b->from],b,TRUE)->signal==RR_GTK_GRAPH_SIGNAL_AUDIO)))
      return graph_same_pcm_socket(nodes,a,b,TRUE);
   const gboolean a_exact = a->exact_ports || a->exact_from;
   const gboolean b_exact = b->exact_ports || b->exact_from;
   if (a_exact != b_exact) return FALSE;
   if (a_exact) return a->from_port == b->from_port;
   const rr_gtk_graph_node_t *source = &nodes[a->from];
   if (!source->stereo_pins) return TRUE;
   const rr_gtk_graph_port_t *ap = rr_gtk_graph_find_port(source->ports,
      source->port_count, TRUE, RR_GTK_GRAPH_SIGNAL_AUDIO,
      a->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
   const rr_gtk_graph_port_t *bp = rr_gtk_graph_find_port(source->ports,
      source->port_count, TRUE, RR_GTK_GRAPH_SIGNAL_AUDIO,
      b->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
   if (!ap) ap = rr_gtk_graph_find_port(source->ports, source->port_count,
      TRUE, RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE);
   if (!bp) bp = rr_gtk_graph_find_port(source->ports, source->port_count,
      TRUE, RR_GTK_GRAPH_SIGNAL_AUDIO, FALSE);
   if (ap || bp) return ap && ap == bp;
   return a->src_pin == b->src_pin;
}
/* Only cables ending on the same physical input socket can share a
 * destination trunk. A coincident crossing or adjacent L/R input
 * is never a splice. */
/* Separate graph nodes can represent sockets painted over one parent face.
 * Treat those sibling endpoints as parallel routes when they share a target. */
static gboolean graph_edge_same_route_group_source(
      const rr_gtk_graph_node_t *nodes,
      const rr_gtk_graph_edge_t *a, const rr_gtk_graph_edge_t *b) {
   if (!nodes || !a || !b || a->from == b->from || a->to != b->to)
      return FALSE;
   const char *ag=nodes[a->from].route_group;
   const char *bg=nodes[b->from].route_group;
   return ag && *ag && bg && !strcmp(ag,bg);
}
static gboolean graph_edge_same_destination_socket(
      const rr_gtk_graph_node_t *nodes,
      const rr_gtk_graph_edge_t *a, const rr_gtk_graph_edge_t *b) {
   if (!a || !b || a->to != b->to || a->kind != b->kind)
      return FALSE;
   /* NORMAL includes IQ/REAL and other exact typed edges too.
    * Share terminal corridors only for actual PCM destination sockets. */
   if (a->kind==RR_GTK_GRAPH_NORMAL) {
      const rr_gtk_graph_port_t *ap=graph_pcm_port(&nodes[a->to],a,FALSE);
      const rr_gtk_graph_port_t *bp=graph_pcm_port(&nodes[b->to],b,FALSE);
      const gboolean a_pcm=!(a->exact_ports || a->exact_to) ||
         (ap && ap->signal==RR_GTK_GRAPH_SIGNAL_AUDIO);
      const gboolean b_pcm=!(b->exact_ports || b->exact_to) ||
         (bp && bp->signal==RR_GTK_GRAPH_SIGNAL_AUDIO);
      if (a_pcm && b_pcm)
         return graph_same_pcm_socket(nodes,a,b,FALSE);
   }
   const gboolean a_exact = a->exact_ports || a->exact_to;
   const gboolean b_exact = b->exact_ports || b->exact_to;
   if (a_exact != b_exact) return FALSE;
   return a_exact ? a->to_port == b->to_port : a->dst_pin == b->dst_pin;
}
/* Local geometry memo: avoid recursively recalculating earlier wires
 * once for every dependent wire and again during splice painting. */
typedef struct {
   const rr_gtk_graph_node_t *nodes;
   const rr_gtk_graph_edge_t *edges;
   guint count, edge_count;
   rrui_wire_route_t *routes;
   guint8 *ready;
} graph_route_pass_t;
static graph_route_pass_t *graph_route_pass;
/* A reserved aisle is not sufficient when a same-socket branch (especially
 * a remembered/dashed one) is allowed to reuse its peer's corridor. Detect
 * real, collinear overlap of opposite-state paths and insert two short
 * orthogonal jogs. This is geometry only: endpoints, wiring and pin identity
 * stay unchanged. The drawing and picking passes consume the same route. */
static gboolean graph_route_segment_overlap(rrui_wire_point_t a,rrui_wire_point_t b,
                                             rrui_wire_point_t p,rrui_wire_point_t q,
                                             double *lo,double *hi,gboolean *vertical) {
   if(fabs(a.x-b.x)<.01 && fabs(p.x-q.x)<.01 && fabs(a.x-p.x)<1.) {
      *vertical=TRUE;
      *lo=MAX(MIN(a.y,b.y),MIN(p.y,q.y));
      *hi=MIN(MAX(a.y,b.y),MAX(p.y,q.y));
   } else if(fabs(a.y-b.y)<.01 && fabs(p.y-q.y)<.01 && fabs(a.y-p.y)<1.) {
      *vertical=FALSE;
      *lo=MAX(MIN(a.x,b.x),MIN(p.x,q.x));
      *hi=MIN(MAX(a.x,b.x),MAX(p.x,q.x));
   } else return FALSE;
   return *hi-*lo>=12.;
}
static gboolean graph_route_overlap_peer(const rrui_wire_route_t *route,
                                         const rrui_wire_route_t *peer) {
   for(unsigned i=1;i<route->count;i++)
      for(unsigned j=1;j<peer->count;j++) {
         double lo,hi; gboolean vertical;
         if(graph_route_segment_overlap(route->p[i-1],route->p[i],
            peer->p[j-1],peer->p[j],&lo,&hi,&vertical))return TRUE;
      }
   return FALSE;
}
static rrui_wire_route_t graph_route_separate_overlap(rrui_wire_route_t route,
    const rrui_wire_route_t *peer,const rrui_wire_obstacle_t *boxes,
    unsigned node_boxes) {
   if(route.count<2 || peer->count<2 || route.count+4>RRUI_WIRE_MAX_POINTS)
      return route;
   for(unsigned i=1;i<route.count;i++) {
      const rrui_wire_point_t a=route.p[i-1],b=route.p[i];
      for(unsigned j=1;j<peer->count;j++) {
         double lo,hi; gboolean vertical;
         if(!graph_route_segment_overlap(a,b,peer->p[j-1],peer->p[j],
                                          &lo,&hi,&vertical))continue;
         const double start=vertical?a.y:a.x,end=vertical?b.y:b.x;
         const double direction=end>start?1.:-1.;
         const double length=fabs(end-start);
         if(length<32.)continue;
         /* Enter before the overlap and leave after it, subject to
          * short 8px terminal leads. The earlier +/-12px padding left
          * exactly 12px of coincidence at *both* ends, so validation
          * rejected otherwise good jogs and silently kept the overlap. */
         const double enter=direction>0.?
            MAX(start+8.,lo-2.):MIN(start-8.,hi+2.);
         const double leave=direction>0.?
            MIN(end-8.,hi+2.):MAX(end+8.,lo-2.);
         if((leave-enter)*direction<12.)continue;
         for(int side=0;side<2;side++) {
            const double offset=side ? -16. : 16.;
            rrui_wire_point_t lead=vertical?
               (rrui_wire_point_t){a.x,enter}:(rrui_wire_point_t){enter,a.y};
            rrui_wire_point_t detour0=vertical?
               (rrui_wire_point_t){a.x+offset,enter}:
               (rrui_wire_point_t){enter,a.y+offset};
            rrui_wire_point_t detour1=vertical?
               (rrui_wire_point_t){a.x+offset,leave}:
               (rrui_wire_point_t){leave,a.y+offset};
            rrui_wire_point_t tail=vertical?
               (rrui_wire_point_t){a.x,leave}:(rrui_wire_point_t){leave,a.y};
            rrui_wire_route_t candidate={0};
            for(unsigned k=0;k<i;k++)candidate.p[candidate.count++]=route.p[k];
            candidate.p[candidate.count++]=lead;
            candidate.p[candidate.count++]=detour0;
            candidate.p[candidate.count++]=detour1;
            candidate.p[candidate.count++]=tail;
            for(unsigned k=i;k<route.count;k++)candidate.p[candidate.count++]=route.p[k];
            if(!rrui_wire_route_clear(&candidate,boxes,node_boxes) ||
               graph_route_overlap_peer(&candidate,peer))continue;
            return candidate;
         }
      }
   }
   return route;
}
static rrui_wire_route_t graph_wire_route_calculate(
   const rr_gtk_graph_node_t *nodes,guint count,
   const rr_gtk_graph_edge_t *edges,guint edge_count,guint index);
static rrui_wire_route_t graph_wire_route_calculate(const rr_gtk_graph_node_t *nodes, guint count,
    const rr_gtk_graph_edge_t *edges, guint edge_count, guint index) {
   rrui_wire_route_t empty = {0};
   if (!nodes || !edges || index >= edge_count) return empty;
   const rr_gtk_graph_edge_t *e = &edges[index];
   if (e->trunk_pair || e->from >= count || e->to >= count) return empty;
   const rr_gtk_graph_node_t *a = &nodes[e->from], *b = &nodes[e->to];
   /* Resolve named ports exactly as the cable painter does for PCM.
    * Non-PCM legacy edges retain their existing curve until converted. */
   if (e->kind != RR_GTK_GRAPH_NORMAL && !e->exact_ports) return empty;
   const rr_gtk_graph_port_t *ap = NULL, *bp = NULL;
   if (e->exact_ports || e->exact_from) {
      if (!a->ports || e->from_port >= a->port_count) return empty;
      ap = &a->ports[e->from_port];
   } else {
      ap = rr_gtk_graph_find_port(a->ports,a->port_count,TRUE,RR_GTK_GRAPH_SIGNAL_AUDIO,e->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
      if (!ap) ap = rr_gtk_graph_find_port(a->ports,a->port_count,TRUE,RR_GTK_GRAPH_SIGNAL_AUDIO,0);
   }
   if (e->exact_ports || e->exact_to) {
      if (!b->ports || e->to_port >= b->port_count) return empty;
      bp = &b->ports[e->to_port];
   } else {
      bp = rr_gtk_graph_find_port(b->ports,b->port_count,FALSE,RR_GTK_GRAPH_SIGNAL_AUDIO,e->dst_pin == RR_GTK_GRAPH_PIN_RIGHT);
      if (!bp) bp = rr_gtk_graph_find_port(b->ports,b->port_count,FALSE,RR_GTK_GRAPH_SIGNAL_AUDIO,0);
   }
   int sd = !ap || ap->x >= RR_GTK_GRAPH_NODE_W*.5 ? 1 : -1;
   int td = bp && bp->x >= RR_GTK_GRAPH_NODE_W*.5 ? 1 : -1;
   double x0 = a->x+(ap?ap->x:RR_GTK_GRAPH_NODE_W)+sd*6.;
   double x1 = b->x+(bp?bp->x:0.)+td*6.;
   double y0 = ap?a->y+ap->y:pin_y(a,e->src_pin,FALSE);
   double y1 = bp?b->y+bp->y:pin_y(b,e->dst_pin,FALSE);
   /* Fanout/fanin split lanes are per SIGNAL PIN, never per whole block:
    * L/R are separate mono nets, as are KEY, COS and every numbered pin.
    * Stable geometric ordering prevents cables jumping lanes when the
    * snapshot enumerates links in a different order. */
   const gboolean inactive = e->pending || a->stale || a->failed || b->stale || b->failed;
   /* Reuse the first path for multiple legacy channel records resolving
    * to the same physical sockets and state. Retain every graph record
    * for the observer and disconnect operation. */
   for (guint j=0;j<index;j++) {
      const rr_gtk_graph_edge_t *o=&edges[j];
      if (o->trunk_pair || !graph_same_pcm_pair(nodes,count,e,o)) continue;
      const gboolean dormant=o->pending || a->stale || a->failed || b->stale || b->failed;
      if (dormant==inactive)
         return rr_gtk_graph_wire_route(nodes,count,edges,edge_count,j);
   }
   unsigned lane = 0, live = 0, pair_count = 0, source_fanout = 0;
   unsigned grouped_pair_count = 0;
   for (guint j=0; j<edge_count; j++) {
      const rr_gtk_graph_edge_t *other=&edges[j];
      if (other->trunk_pair || other->kind != e->kind ||
          other->from >= count || other->to >= count ||
          nodes[other->from].hidden || nodes[other->to].hidden) continue;
      const gboolean source_match = graph_edge_same_source_socket(nodes, e, other);
      const gboolean target_match = graph_edge_same_destination_socket(nodes,e,other);
      if (j!=index && other->pending==e->pending &&
          graph_same_pcm_pair(nodes,count,e,other)) continue;
      /* Distinct pins on the same pair of blocks still share a corridor;
       * virtual sockets sharing one faceplate need the same treatment even
       * though each socket has its own graph-node identity. */
      const gboolean grouped_parallel =
         graph_edge_same_route_group_source(nodes,e,other);
      const gboolean parallel_match =
         (other->from == e->from && other->to == e->to && !source_match) ||
         grouped_parallel;
       if (parallel_match && other->kind == e->kind) {
          pair_count++;
          if (grouped_parallel) grouped_pair_count++;
       }
       if (!source_match && !target_match && !parallel_match) continue;
      const gboolean other_inactive = other->pending ||
         nodes[other->from].stale || nodes[other->from].failed ||
         nodes[other->to].stale || nodes[other->to].failed;
      /* A saved inactive branch still belongs to the same source
       * socket net: shape both it and the live branch around one short
       * source stem, then fork visibly. Counting only same-state wires
       * left red dashed and cyan stems coincident across the graph. */
      if (j != index && source_match)
         source_fanout++;
      if (!other_inactive) live++;
      /* Order the branches by their other endpoint's visual position.
       * Only ties require the stable node index or edge index. */
      double key_y = source_match ? b->y : a->y;
      double key_x = source_match ? b->x : a->x;
      double other_y = source_match ? nodes[other->to].y : nodes[other->from].y;
      double other_x = source_match ? nodes[other->to].x : nodes[other->from].x;
      gboolean prior = other_y < key_y;
      if (other_y == key_y) {
         prior = other_x < key_x;
         if (other_x == key_x) {
            prior = other->to < e->to ||
               (other->to == e->to && (other->from < e->from ||
               (other->from == e->from && j < index)));
         }
      }
      if (parallel_match) {
          if (grouped_parallel) {
             /* Sibling virtual outlets share parent x/y; order by the
              * actual source socket coordinates for stable lane assignment. */
             const rr_gtk_graph_port_t *op=graph_pcm_port(&nodes[other->from],other,TRUE);
             const double own_y=a->y+(ap?ap->y:pin_y(a,e->src_pin,FALSE));
             const double peer_y=nodes[other->from].y+
                (op?op->y:pin_y(&nodes[other->from],other->src_pin,FALSE));
             const double own_x=a->x+(ap?ap->x:RR_GTK_GRAPH_NODE_W);
             const double peer_x=nodes[other->from].x+
                (op?op->x:RR_GTK_GRAPH_NODE_W);
             prior = peer_y < own_y ||
                (peer_y == own_y && (peer_x < own_x ||
                 (peer_x == own_x && j < index)));
          } else {
             /* Sort equal-node links by physical pin identity, not by
              * volatile enumeration order. Duplicate port pairs use index. */
             unsigned os = (other->exact_ports || other->exact_from) ?
                            other->from_port : other->src_pin;
             unsigned es = (e->exact_ports || e->exact_from) ? e->from_port : e->src_pin;
             unsigned ot = (other->exact_ports || other->exact_to) ?
                            other->to_port : other->dst_pin;
             unsigned et = (e->exact_ports || e->exact_to) ? e->to_port : e->dst_pin;
             prior = os < es || (os == es && (ot < et || (ot == et && j < index)));
          }
       }
       /* Fanout from the *same socket* is one electrical/audio net.
        * It should share the initial corridor and branch near the targets,
        * not spread across a ladder of offset curves. Conversely, separate
        * L/R or CV pins and multiple incoming producers retain their own
        * lanes: visual convergence must never imply a phantom connection. */
       if (other_inactive == inactive && prior &&
           (!source_match || target_match || parallel_match)) {
          lane++;
       }
   }
   /* Keep inactive red remembered topology apart from live PCM: a short
    * gap separates the bundles, not one giant offset for every wire. */
   if (inactive && live) lane += live + 2;
   /* For facing parallel cables the upper wire must turn later when
    * descending, and earlier when ascending. Otherwise the lower wire's
    * horizontal lead crosses the upper wire's vertical leg. Apply this
    * to remembered topology as well as live connections. */
   /* Virtual outlets have no single shared pin stem: give each sibling
    * a full, clearly visible aisle rather than the compact 8px pin offset. */
   double route_lane = (grouped_pair_count ? 18. : 8.) * lane;
   if (pair_count && sd == 1 && td == -1 && y1 > y0) {
      route_lane = -route_lane;
   }
   double midpoint = 0.;
   if (!inactive && graph_wire_forward_audio_midpoint(nodes, count, e, &midpoint, NULL, NULL)) {
      const double gap = x1 - x0;
      /* Keep remembered/inactive cables in their separate dashed lanes.
       * For live audio, preserve at least 24px of straight cable at both
       * socket ends when space permits. */
      const double group_center = 6. * (pair_count ? pair_count - 1 : 0);
      const double ordered_lane = 12. * lane - group_center;
      route_lane = (pair_count && y1 > y0 ? -ordered_lane : ordered_lane) +
          graph_wire_bundle_shift(nodes, count, edges, edge_count, index, midpoint);
      route_lane = CLAMP(route_lane, 24. - gap * .5, gap * .5 - 24.);
   }
   /* L/R from one module into one destination are separate physical
    * source sockets. Assign them distinct vertical aisles at their own
    * output pins; neither is a branch of the other's electrical net. */
   guint socket_siblings=0, socket_rank=0;
   if (e->kind==RR_GTK_GRAPH_NORMAL && sd==1 && td==-1) {
      for(guint j=0;j<edge_count;j++) {
         const rr_gtk_graph_edge_t *o=&edges[j];
         if(o->trunk_pair || o->kind!=e->kind ||
            o->from!=e->from || o->to!=e->to)continue;
         const gboolean a_exact=e->exact_ports || e->exact_from;
         const gboolean o_exact=o->exact_ports || o->exact_from;
         if(a_exact!=o_exact || graph_edge_same_source_socket(nodes,e,o))continue;
         guint own=a_exact?e->from_port:e->src_pin;
         guint peer=o_exact?o->from_port:o->src_pin;
         if(own==peer)continue;
         socket_siblings++;
         if(peer<own)socket_rank++;
      }
   }
   /* A forced alternate stem also survives when two otherwise independent
    * routes would both choose the same obstacle-free middle corridor. */
   if(socket_siblings) {
      const double separation=22.;
      const double middle=(double)socket_rank-
         (double)socket_siblings*.5;
      route_lane += middle*separation;
   }
   double arrival_offset = 0., arrival_x_offset = 0.;
   /* A cramped gap cannot fit the splice lead and two forward turns.
    * Let the normal obstacle router handle close blocks instead. */
   const gboolean fanin_approach = sd == 1 && td == -1 && x1 - x0 >= 112. &&
      graph_wire_fanin_approach(nodes, count, edges, edge_count, index,
                                &arrival_offset, &arrival_x_offset);
   if (fanin_approach)
      arrival_x_offset = MIN(arrival_x_offset, MAX(28., (x1-x0)*.35));
   double bottom = MAX(a->y+rr_gtk_graph_node_height(a),b->y+rr_gtk_graph_node_height(b));
   rrui_wire_style_t style=rr_gtk_graph_wire_style(rr_gtk_graph_rackbay_style());
   /* Remembered inactive connections should use legible orthogonal
    * fanout, not a nest of large dashed cubic curves over live cables.
    * Respect explicit Curved user preference; AUTO alone is simplified. */
   if (inactive && style == RRUI_WIRE_AUTO) style = RRUI_WIRE_ROUTED;
   /* A physical splice is an orthogonal junction, regardless of the
    * user's ordinary cable curve preference. A curved branch can appear to
    * enter the junction tangentially or cross the other branch; keep the
    * lead and the first/last departure segment straight. */
   if (source_fanout || fanin_approach)
      style = RRUI_WIRE_ROUTED;
   if (style == RRUI_WIRE_CURVED) return empty;
   /* Adjacent, facing sockets with a clear horizontal corridor need no
    * maze, heap allocation or cache-key construction. Their normal cubic
    * is both shorter and visually stable when the blocks are dragged.
    * Keep this restricted to near-horizontal links so sagging or crossing
    * paths still get obstacle routing as usual. */
   if (style == RRUI_WIRE_AUTO && sd == 1 && td == -1 &&
       x1 > x0 && fabs(y1-y0) < 1. && x1-x0 < 220.) {
      gboolean clear = TRUE;
      for (guint j=0; j<count; j++) {
         if (j==e->from || j==e->to || nodes[j].hidden || nodes[j].ports_only) continue;
         const rr_gtk_graph_node_t *n=&nodes[j];
         if (n->x-10. < x1 && n->x+RR_GTK_GRAPH_NODE_W+10. > x0 &&
             n->y-10. < y0 && n->y+rr_gtk_graph_node_height(n)+10. > y0) {
            clear = FALSE;
            break;
         }
      }
      if (clear && graph_wire_sag == 0. && route_lane == 0.) return empty;
   }
   /* One prior orthogonal route can contribute at most MAX_POINTS-1
    * reserved segments. The graph snapshot is immutable for this pass. */
   rrui_wire_obstacle_t *boxes=g_new(rrui_wire_obstacle_t,
      count+2u+(gsize)index*(RRUI_WIRE_MAX_POINTS-1u));
   unsigned used=0;
   for (guint j=0;j<count;j++) {
      const rr_gtk_graph_node_t *n=&nodes[j];
      if (n->hidden || n->ports_only || j==e->from || j==e->to) continue;
      boxes[used++]=(rrui_wire_obstacle_t){n->x-10.,n->y-10.,
         n->x+RR_GTK_GRAPH_NODE_W+10.,n->y+rr_gtk_graph_node_height(n)+10.};
   }
   guint intervening=used;
   for (guint j=0;j<count;j++) {
      const rr_gtk_graph_node_t *n=&nodes[j];
      if ((j!=e->from && j!=e->to) || n->ports_only) continue;
      boxes[used++]=(rrui_wire_obstacle_t){n->x-5.,n->y-10.,
         n->x+RR_GTK_GRAPH_NODE_W+5.,n->y+rr_gtk_graph_node_height(n)+10.};
   }
   /* Reserve every earlier, independent cable corridor. A wire is not
    * allowed to cross or run alongside another net: keep at least 16px
    * between centerlines (8px clearance on each side). Same-source fanout
    * and same-input fanin are deliberately exempt; those are electrical
    * branches and the painter supplies their explicit splice junction. */
   for (guint j=0;j<index;j++) {
      const rr_gtk_graph_edge_t *peer=&edges[j];
      if (peer->trunk_pair || peer->kind!=e->kind ||
          peer->from>=count || peer->to>=count ||
          nodes[peer->from].hidden || nodes[peer->to].hidden)
         continue;
      const gboolean same_source=graph_edge_same_source_socket(nodes,e,peer);
      const gboolean same_target=graph_edge_same_destination_socket(nodes,e,peer);
      const gboolean peer_inactive=peer->pending ||
         nodes[peer->from].stale || nodes[peer->from].failed ||
         nodes[peer->to].stale || nodes[peer->to].failed;
      /* Cables belonging to the same source or target may share a tiny
       * terminal lead. Across live/dormant states the remainder must be
       * treated as an occupied aisle, not blanket-exempted: otherwise
       * a red dashed run is painted directly on the solid PCM line. */
      if ((same_source || same_target) && peer_inactive==inactive)
         continue;
      rrui_wire_route_t occupied=rr_gtk_graph_wire_route(
         nodes,count,edges,edge_count,j);
      for (guint k=1;k<occupied.count;k++) {
         if ((same_source && k==1) ||
             (same_target && k+1==occupied.count)) continue;
         const rrui_wire_point_t p=occupied.p[k-1], q=occupied.p[k];
         if (fabs(p.x-q.x)<.01) {
            boxes[used++]=(rrui_wire_obstacle_t){
               p.x-8.,MIN(p.y,q.y)-8.,p.x+8.,MAX(p.y,q.y)+8.};
         } else if (fabs(p.y-q.y)<.01) {
            boxes[used++]=(rrui_wire_obstacle_t){
               MIN(p.x,q.x)-8.,p.y-8.,MAX(p.x,q.x)+8.,p.y+8.};
         }
      }
   }
   /* The drawing pass already memoizes routes by edge index.
    * Avoid serializing and hashing a growing obstacle list on every
    * interaction: that was a major CPU hot spot in perf samples. All
    * calls through rr_gtk_graph_wire_route() have a temporary route
    * frame, including standalone route queries; no cross-frame cache is
    * needed to preserve correct geometry when blocks move. */
   GBytes *key=NULL;
   if(!graph_route_pass) {
      GBytes *geometry=graph_route_key(boxes,used,x0,y0,x1,y1,sd,td,bottom,route_lane,style);
      GByteArray *key_bytes=g_byte_array_new();
      gsize geometry_size;
      const guint8 *geometry_data=g_bytes_get_data(geometry,&geometry_size);
      g_byte_array_append(key_bytes,geometry_data,geometry_size);
      graph_route_cache_append(key_bytes,&intervening,sizeof(intervening));
      graph_route_cache_append(key_bytes,&arrival_offset,sizeof(arrival_offset));
      graph_route_cache_append(key_bytes,&arrival_x_offset,sizeof(arrival_x_offset));
      graph_route_cache_append(key_bytes,&source_fanout,sizeof(source_fanout));
      graph_route_cache_append(key_bytes,&fanin_approach,sizeof(fanin_approach));
      graph_route_cache_append(key_bytes,&socket_siblings,sizeof(socket_siblings));
      graph_route_cache_append(key_bytes,&socket_rank,sizeof(socket_rank));
      key=g_byte_array_free_to_bytes(key_bytes);
      g_bytes_unref(geometry);
      rrui_wire_route_t cached;
      if(graph_route_cache_get(key,&cached)) {
         g_bytes_unref(key);
         g_free(boxes);
         return cached;
      }
   }
   rrui_wire_route_t route=rrui_wire_route(style,x0,y0,x1,y1,sd,td,bottom,route_lane);
   if (!route.count && !rrui_wire_curve_clear(x0,y0,x1,y1,graph_wire_sag,boxes,intervening))
      route=rrui_wire_route(RRUI_WIRE_ROUTED,x0,y0,x1,y1,sd,td,bottom,route_lane);
   if (route.count) {
      /* Multiple producers of one input socket join at a deliberate
       * splice just before the input. Independent upstream lanes remain
       * separate, and all members share only the final short terminal
       * segment. This removes accidental coincident approaches. */
      if (fanin_approach) {
         const double gap = x1 - x0;
         /* Fanout and fanin can coexist (e.g. a mono filter feeding
          * both ears of a mixer). Give both branches the same source
          * lead even when each destination has other producers. */
         const double junction_x = x1 - arrival_x_offset;
         /* A tall mixer fan-in can have playback, soundboard and
          * resampler sources with different X origins. The generic
          * midpoint puts their long vertical legs on top of each other,
          * even though the final destination splice is legitimate.
          * Fan-in arrival_offset already ranks the distinct sources by
          * position: spread their upstream turns too, while keeping the
          * short common terminal and bounded maze fallback unchanged. */
         double preferred_mid = source_fanout
            ? x0 + MIN(42., gap * .32)
            : x0 + gap * .5 + route_lane + arrival_offset * .85;
         /* Two (or more) stereo-producing trunk blocks feeding one
          * speaker must not choose the same midpoint for L/R and then
          * weave across each other's horizontal run. Assign one aisle
          * per producer, in vertical order, and a second short offset
          * for that producer's individual L/R socket. The upper source
          * turns nearer the speaker; the lower source turns earlier.
          * Arrival Y already separates their horizontal runs. */
         if (!source_fanout && socket_siblings && gap >= 180.) {
            unsigned producers=0, producer_rank=0;
            for (guint j=0;j<edge_count;j++) {
               const rr_gtk_graph_edge_t *peer=&edges[j];
               if (peer->trunk_pair || peer->to!=e->to ||
                   peer->from>=count ||
                   nodes[peer->from].hidden ||
                   !graph_edge_pcm(nodes,count,peer)) continue;
               gboolean seen=FALSE;
               for (guint k=0;k<j;k++) {
                  if (edges[k].to==e->to && edges[k].from==peer->from &&
                      !edges[k].trunk_pair &&
                      graph_edge_pcm(nodes,count,&edges[k])) {
                     seen=TRUE; break;
                  }
               }
               if (seen) continue;
               const rr_gtk_graph_node_t *p=&nodes[peer->from];
               if (p->y<a->y || (p->y==a->y &&
                   (p->x<a->x || (p->x==a->x && peer->from<e->from))))
                  producer_rank++;
               producers++;
            }
            if (producers>1) {
               const double group_fraction=CLAMP(.30+
                  .22*(double)(producers-1-producer_rank),.30,.74);
               const double socket_offset=((double)socket_rank-
                  (double)socket_siblings*.5)*22.;
               preferred_mid=x0+gap*group_fraction+socket_offset;
            }
         }
         /* Keep the source stem and the upstream splice distinct even in
          * narrow corridors; large lane offsets must not reverse the run. */
         const double mid = CLAMP(preferred_mid,x0+24.,junction_x-24.);
         rrui_wire_route_t approach = {
            .p = {{x0,y0}, {mid,y0}, {mid,y1 + arrival_offset},
                  {junction_x,y1 + arrival_offset},
                  {junction_x,y1}, {x1,y1}},
            .count = 6
         };
         if (rrui_wire_route_clear(&approach, boxes, used)) {
            route = approach;
         } else {
            route=rrui_wire_avoid(route,x0,y0,x1,y1,sd,td,route_lane,boxes,intervening);
         }
      } else {
         route=rrui_wire_avoid(route,x0,y0,x1,y1,sd,td,route_lane,boxes,intervening);
      }
      /* All consumers of ONE physical output are the same net.
       * Prefer a short common source stem with visible branches rather
       * than independently choosing slightly different near-source
       * trajectories. An obstacle vetoes this candidate completely;
       * generic obstacle routing remains the fallback. A separate L/R
       * output never qualifies because its source socket ID differs. */
      if (source_fanout && !fanin_approach &&
          sd == 1 && td == -1 && x1-x0 > 20.) {
         /* Use the SAME source-stem X for a short upper AF tap and
          * a much more distant switch input. Short AF taps can have
          * only ~23px between their endpoint tips; earlier gap checks
          * excluded them, putting the dot down at the source socket.
          * A common 16px stem leaves a small lead into that nearby
          * input. Reject the candidate if any faceplate blocks it. */
         const double junction_x=x0+16.;
         rrui_wire_route_t branched = {
            .p = {{x0,y0}, {junction_x,y0},
                  {junction_x,y1}, {x1,y1}},
            .count = 4
         };
         if (rrui_wire_route_clear(&branched,boxes,used))
            route=branched;
      }
      /* Prefer two explicit near-source branches for distinct L/R
       * output pins. The normal router remains the fallback when another
       * block occupies this corridor. */
      if(socket_siblings && !fanin_approach && x1-x0>96. && sd==1 && td==-1) {
         const double gap=x1-x0;
         const double aisle=x0+CLAMP(gap*.5+
            ((double)socket_rank-(double)socket_siblings*.5)*22.,
            30.,gap-30.);
         rrui_wire_route_t split={
            .p={{x0,y0},{aisle,y0},{aisle,y1},{x1,y1}},
            .count=4
         };
         if(rrui_wire_route_clear(&split,boxes,used))
            route=split;
      }
      /* Include the endpoint faceplates in the maze. They are inset
       * relative to the wire tips so terminal leads remain legal.
       * The simple corridor path is accepted only when it also clears
       * these faces. */
      /* Reverse-facing fanout often has a usable narrow aisle between
       * the source and destination blocks (for example, a filter above a
       * waterfall). The first clear U-route can go all the way around both
       * blocks and miss that aisle. Run the bounded maze for these bundles
       * even when the fallback is clear, then keep whichever path is shorter. */
      const gboolean compact_reverse_fanout =
         source_fanout && sd == 1 && td == -1 && x1 < x0;
      if (!rrui_wire_route_clear(&route,boxes,used) ||
          compact_reverse_fanout) {
         rrui_wire_route_t maze=rrui_wire_maze((rrui_wire_point_t){x0,y0},
            sd>0?RRUI_WIRE_EAST:RRUI_WIRE_WEST,
            (rrui_wire_point_t){x1,y1},td>0?RRUI_WIRE_EAST:RRUI_WIRE_WEST,
            boxes,used,12.+MIN(24.,fabs(route_lane)),24.,0.,0.,
            /* Each maze step scans all obstacles; the old 12,000-step
             * search on 32-link canvases blocked GTK for 2-4 seconds.
             * Keep the full budget for small isolated graphs, but bound
             * work per cable on interactive/large graphs. */
            edge_count<=8u && used<=24u ? 12000u :
            edge_count<=16u && used<=48u ? 1200u : 256u);
         if (maze.count &&
             (!rrui_wire_route_clear(&route,boxes,used) ||
              rrui_wire_route_length(&maze)+.01 <
                 rrui_wire_route_length(&route)))
            route=maze;
      }
   }
   /* Route after obstacle avoidance: independently styled branches may still have
    * coincident straight runs with an earlier route when they share
    * a corridor. Avoid alternate-colored/dashed overpainting by jogging the
    * later path into a separate aisle. Stop after a bounded number of
    * refinements, and never route a jog through a block face. */
   if(route.count>=2) {
      unsigned repairs=0;
      for(guint j=0;j<index && repairs<4;j++) {
         const rr_gtk_graph_edge_t *peer=&edges[j];
         if(peer->trunk_pair || peer->from>=count || peer->to>=count ||
            nodes[peer->from].hidden || nodes[peer->to].hidden)continue;
         const gboolean peer_inactive=peer->pending ||
            nodes[peer->from].stale || nodes[peer->from].failed ||
            nodes[peer->to].stale || nodes[peer->to].failed;
         /* An intentional shared source stem or destination terminal of
          * the same state is one net, not two lanes. Different state,
          * signal type, or independent sockets must remain distinguishable. */
         if(peer_inactive==inactive && peer->kind==e->kind &&
            (graph_edge_same_source_socket(nodes,e,peer) ||
             graph_edge_same_destination_socket(nodes,e,peer)))continue;
         const rrui_wire_route_t previous=rr_gtk_graph_wire_route(
            nodes,count,edges,edge_count,j);
         if(previous.count<2 || !graph_route_overlap_peer(&route,&previous))
            continue;
         rrui_wire_route_t separated=graph_route_separate_overlap(
            route,&previous,boxes,intervening);
         if(separated.count!=route.count) {
            route=separated;
            repairs++;
         }
      }
   }
   if(key) {
      graph_route_cache_put(key,&route);
      g_bytes_unref(key);
   }
   g_free(boxes);
   return route;
}
rrui_wire_route_t rr_gtk_graph_wire_route(const rr_gtk_graph_node_t *nodes,
      guint count,const rr_gtk_graph_edge_t *edges,
      guint edge_count,guint index) {
   rrui_wire_route_t empty={0};
   if(!nodes || !edges || index>=edge_count)return empty;
   graph_route_pass_t local={0};
   graph_route_pass_t *pass=graph_route_pass;
   const gboolean own=!pass || pass->nodes!=nodes ||
      pass->edges!=edges || pass->count!=count ||
      pass->edge_count!=edge_count;
   if(own) {
      local=(graph_route_pass_t){
         .nodes=nodes,.edges=edges,.count=count,.edge_count=edge_count,
         .routes=g_new0(rrui_wire_route_t,edge_count),
         .ready=g_new0(guint8,edge_count)
      };
      pass=&local;
   }
   graph_route_pass_t *previous=graph_route_pass;
   graph_route_pass=pass;
   if(!pass->ready[index]) {
      pass->routes[index]=graph_wire_route_calculate(
         nodes,count,edges,edge_count,index);
      pass->ready[index]=TRUE;
   }
   rrui_wire_route_t result=pass->routes[index];
   graph_route_pass=previous;
   if(own) {
      g_free(local.ready);
      g_free(local.routes);
   }
   return result;
}
static void graph_routed_path(cairo_t *cr, const rrui_wire_route_t *r,
                               gboolean square_start, gboolean square_end) {
   cairo_move_to(cr,r->p[0].x,r->p[0].y);
   for (unsigned i=1; i+1<r->count; i++) {
      const rrui_wire_point_t a=r->p[i-1], b=r->p[i], c=r->p[i+1];
      double d0=hypot(b.x-a.x,b.y-a.y), d1=hypot(c.x-b.x,c.y-b.y);
      if (d0 < .001 || d1 < .001 ||
          (square_start && i==1) ||
          (square_end && i+2==r->count)) {
         cairo_line_to(cr,b.x,b.y);
         continue;
      }
      double radius=MIN(6.,MIN(d0,d1)*.5);
      double x=b.x+(a.x-b.x)*radius/d0, y=b.y+(a.y-b.y)*radius/d0;
      double ex=b.x+(c.x-b.x)*radius/d1, ey=b.y+(c.y-b.y)*radius/d1;
      cairo_line_to(cr,x,y);
      cairo_curve_to(cr,x+(b.x-x)*2./3.,y+(b.y-y)*2./3.,
                     ex+(b.x-ex)*2./3.,ey+(b.y-ey)*2./3.,ex,ey);
   }
   cairo_line_to(cr,r->p[r->count-1].x,r->p[r->count-1].y);
}
/* The common destination tail of two fan-ins is a physical junction,
 * not an occasion to draw an inactive dashed line over the live PCM. */
static void graph_wire_reverse_route(rrui_wire_route_t *r) {
   for (unsigned i=0; i<r->count/2; i++) {
      rrui_wire_point_t p=r->p[i];
      r->p[i]=r->p[r->count-1-i];
      r->p[r->count-1-i]=p;
   }
}
/* Walk two orthogonal routes from their common source. A shorter
 * segment can end at a branch inside the other route's longer segment. */
static double graph_wire_common_prefix(const rrui_wire_route_t *a,
                                       const rrui_wire_route_t *b) {
   if (a->count < 2 || b->count < 2 ||
       hypot(a->p[0].x-b->p[0].x, a->p[0].y-b->p[0].y) > .01) {
      return 0.;
   }
   rrui_wire_point_t p = a->p[0];
   unsigned i = 1, j = 1;
   double length = 0.;
   while (i < a->count && j < b->count) {
      double ax = a->p[i].x-p.x, ay = a->p[i].y-p.y;
      double bx = b->p[j].x-p.x, by = b->p[j].y-p.y;
      double al = hypot(ax,ay), bl = hypot(bx,by);
      if (al < .01) { i++; continue; }
      if (bl < .01) { j++; continue; }
      if (fabs(ax/al-bx/bl) > .001 || fabs(ay/al-by/bl) > .001) {
         break;
      }
      double step = MIN(al,bl);
      p.x += ax/al*step;
      p.y += ay/al*step;
      length += step;
      if (al <= step+.01) i++;
      if (bl <= step+.01) j++;
   }
   return length;
}
static void graph_wire_trim_prefix(rrui_wire_route_t *r, double length) {
   unsigned i = 1;
   while (i < r->count) {
      double dx = r->p[i].x-r->p[i-1].x, dy = r->p[i].y-r->p[i-1].y;
      double d = hypot(dx,dy);
      if (length < d-.01) {
         r->p[i-1].x += dx*length/d;
         r->p[i-1].y += dy*length/d;
         break;
      }
      length -= d;
      i++;
   }
   if (i >= r->count) {
      r->count = 0;
      return;
   }
   if (i > 1) {
      memmove(r->p, r->p+i-1, (r->count-i+1)*sizeof(r->p[0]));
      r->count -= i-1;
   }
}
static double graph_wire_common_suffix(const rrui_wire_route_t *a,
                                       const rrui_wire_route_t *b) {
   rrui_wire_route_t x=*a, y=*b;
   graph_wire_reverse_route(&x);
   graph_wire_reverse_route(&y);
   return graph_wire_common_prefix(&x,&y);
}
static void graph_wire_trim_suffix(rrui_wire_route_t *r,double length) {
   graph_wire_reverse_route(r);
   graph_wire_trim_prefix(r,length);
   graph_wire_reverse_route(r);
}
static gboolean graph_highlight_paint;
static const gboolean *graph_highlight_edge_mask;
/* Wire-end markers are drawn in a separate foreground pass. */
/* Single cable painter shared by the local and remote render order. */
/* Audio wire identity follows the producer, not the receiving ear.
 * Named sockets also cover exact-port server and plugin edges. */
static gboolean graph_audio_source_right(const rr_gtk_graph_edge_t *edge,
                                          const rr_gtk_graph_port_t *source) {
   if (source && source->signal == RR_GTK_GRAPH_SIGNAL_AUDIO &&
       source->pcm_lane)
      return source->pcm_lane == 2;
   if (source && source->signal == RR_GTK_GRAPH_SIGNAL_AUDIO && source->name) {
      const char *n = source->name;
      /* A trunk row displays block:pin; the remote socket's own
       * lane determines wire color, never its enclosing block name. */
      const char *socket = strrchr(n, ':');
      if (socket) n = socket + 1;
      if (!strcmp(n, "R") || !strcmp(n, "FR") || !strcmp(n, "SR") ||
          !strcmp(n, "BR") || !strcmp(n, "RIGHT") ||
          !strcmp(n, "R OUT") || !strcmp(n, "OUT R") ||
          !strcmp(n, "OUT_R") || !strcmp(n, "R_OUT") ||
          !strcmp(n, "RIGHT OUT") || !strcmp(n, "OUT_RIGHT")) {
         return TRUE;
      }
      if (!strcmp(n, "MONO OUT") || !strcmp(n, "MONO") ||
          !strcmp(n, "AUDIO") || !strcmp(n, "AUDIO OUT") ||
          !strcmp(n, "L") || !strcmp(n, "L OUT") ||
          !strcmp(n, "OUT L") || !strcmp(n, "LEFT") ||
          !strcmp(n, "LEFT OUT") || !strcmp(n, "OUT_LEFT") ||
          !strcmp(n, "OUT_L") || !strcmp(n, "L_OUT")) {
         return FALSE;
      }
   }
   return edge->src_pin == RR_GTK_GRAPH_PIN_RIGHT;
}
static void graph_audio_wire_color(cairo_t *cr, const rr_gtk_graph_edge_t *edge,
                                    const rr_gtk_graph_node_t *node,
                                    const rr_gtk_graph_port_t *source) {
   if ((source || node->stereo_pins) && graph_audio_source_right(edge, source)) {
      cairo_set_source_rgb(cr, .73, .48, 1.);
   } else {
      cairo_set_source_rgb(cr, .34, .78, .93);
   }
}
/* Scoped observers are used only by the synchronous GTK renderer. They
 * see the path after routing, lane offsets, and fanout trimming, so a
 * hit cannot drift away from its visible cable. */
static rr_gtk_graph_wire_path_fn graph_wire_observe;
static gpointer graph_wire_observe_user;
double rr_gtk_graph_wire_path_distance(const cairo_path_t *flat, double x, double y) {
   if (!flat || flat->status != CAIRO_STATUS_SUCCESS) {
      return G_MAXDOUBLE;
   }
   double best = G_MAXDOUBLE, px = 0., py = 0., sx = 0., sy = 0.;
   gboolean have_point = FALSE;
   for (int i = 0; i < flat->num_data;) {
      const cairo_path_data_t *d = &flat->data[i];
      if (d->header.length <= 0 || d->header.length > flat->num_data - i) {
         break;
      }
      if (d->header.type == CAIRO_PATH_MOVE_TO && d->header.length >= 2) {
         px = sx = d[1].point.x;
         py = sy = d[1].point.y;
         have_point = TRUE;
      } else if (have_point && (d->header.type == CAIRO_PATH_CLOSE_PATH ||
                 (d->header.type == CAIRO_PATH_LINE_TO && d->header.length >= 2))) {
         const double nx = d->header.type == CAIRO_PATH_CLOSE_PATH ? sx : d[1].point.x;
         const double ny = d->header.type == CAIRO_PATH_CLOSE_PATH ? sy : d[1].point.y;
         const double dx = nx - px, dy = ny - py;
         const double len2 = dx * dx + dy * dy;
         const double t = len2 > 0. ? CLAMP(((x - px) * dx + (y - py) * dy) / len2, 0., 1.) : 0.;
         best = MIN(best, hypot(x - px - t * dx, y - py - t * dy));
         px = nx;
         py = ny;
      }
      i += d->header.length;
   }
   return best;
}
static void graph_draw_edges(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges) {
   /* Reuse routes within this paint only; recompute when block geometry
    * changes so dragging never sees stale cable positions. */
   graph_route_pass_t frame={
      .nodes=nodes,.edges=edges,.count=n_nodes,.edge_count=n_edges,
      .routes=g_new0(rrui_wire_route_t,n_edges),
      .ready=g_new0(guint8,n_edges)
   };
   graph_route_pass_t *previous_frame=graph_route_pass;
   graph_route_pass=&frame;
   cairo_set_line_width(cr, graph_highlight_paint ? 8. : 2.);
   for (guint i = 0; i < n_edges; i++) {
      if (graph_highlight_edge_mask && !graph_highlight_edge_mask[i]) continue;
      const rr_gtk_graph_edge_t *e = &edges[i];

      if (e->from >= n_nodes || e->to >= n_nodes) {
         continue;
      }
      const rr_gtk_graph_node_t *a = &nodes[e->from], *b = &nodes[e->to];
      if (a->hidden || b->hidden) {
         continue;
      }
      /* A graph may describe the same physical PCM socket pair more
       * than once (e.g. saved + observed route). Draw that net once,
       * while leaving the graph records and their identities intact.
       * Different source pins, destination pins, or live/pending states
       * are independent and must never be visually coalesced. */
      gboolean already_painted=FALSE;
      if (e->kind==RR_GTK_GRAPH_NORMAL && !e->trunk_pair &&
          graph_edge_pcm(nodes,n_nodes,e)) {
         for (guint j=0;j<i;j++) {
            const rr_gtk_graph_edge_t *earlier=&edges[j];
            if (earlier->trunk_pair || earlier->kind!=e->kind ||
                earlier->from>=n_nodes || earlier->to>=n_nodes ||
                nodes[earlier->from].hidden || nodes[earlier->to].hidden ||
                (graph_highlight_edge_mask && !graph_highlight_edge_mask[j]))
               continue;
            const gboolean was_inactive=earlier->pending ||
                nodes[earlier->from].stale || nodes[earlier->from].failed ||
                nodes[earlier->to].stale || nodes[earlier->to].failed;
            const gboolean is_inactive=e->pending ||
                a->stale || a->failed || b->stale || b->failed;
            if (was_inactive==is_inactive &&
                graph_same_pcm_pair(nodes,n_nodes,e,earlier)) {
               already_painted=TRUE;
               break;
            }
         }
      }
      if (already_painted) continue;
      if (e->trunk_pair) {
         /* Only SrvRouting adds these when both ends occupy one page.
          * The connection denotes a shared trunk, not a PCM signal or
          * an executable wire, and deliberately has no pin markers. */
         if (graph_shadow_paint && graph_wire_shadow_size <= 0.) continue;
         cairo_save(cr);
         if (graph_shadow_paint) {
            cairo_translate(cr, graph_wire_shadow_offset, graph_wire_shadow_offset);
            cairo_set_source_rgba(cr, 0., 0., 0., .32);
            cairo_set_line_width(cr, 5. * (1. + graph_wire_shadow_size));
         } else {
            if (graph_highlight_paint) {
               cairo_set_source_rgba(cr, 1., .55, .10, .55);
            } else {
               cairo_set_source_rgba(cr, .70, .78, .86, .85);
            }
            cairo_set_line_width(cr, graph_highlight_paint ? 12. : 5.);
         }
         const double sx = a->x + RR_GTK_GRAPH_NODE_W * .5;
         const double sy = a->y + rr_gtk_graph_node_height(a) * .5;
         const double ex = b->x + RR_GTK_GRAPH_NODE_W * .5;
         const double ey = b->y + rr_gtk_graph_node_height(b) * .5;
         cairo_move_to(cr, sx, sy);
         cairo_curve_to(cr, (sx + ex) * .5, sy, (sx + ex) * .5, ey, ex, ey);
         cairo_stroke(cr);
         cairo_restore(cr);
         continue;
      }
      const gboolean inactive = e->pending || a->failed || a->stale || b->failed || b->stale;
      gboolean bypass = e->kind == RR_GTK_GRAPH_BYPASS;
      gboolean control = e->kind == RR_GTK_GRAPH_CONTROL;
      gboolean cos = e->kind == RR_GTK_GRAPH_COS;
      gboolean number = e->kind == RR_GTK_GRAPH_NUMBER;
      double from_y = number ? a->y + RR_GTK_GRAPH_PIN_MONO_Y : cos ? a->y + 14 : control ? a->y + RR_GTK_GRAPH_NODE_H - 16 : pin_y(a, e->src_pin, bypass);
      double to_y =
         number    ? b->y + (b->ports && b->port_count && b->ports[0].signal == RR_GTK_GRAPH_SIGNAL_NUMBER ? b->ports[0].y : 55. + 19. * MIN(e->control_pin, 2))
         : cos     ? b->y + 14
         : control ? b->y + RR_GTK_GRAPH_NODE_H - 16
                   : pin_y(b, e->dst_pin, bypass);

      if (number) {
         cairo_set_source_rgb(cr, .29, .84, .46);
         cairo_set_dash(cr, NULL, 0, 0);
      } else if (cos) {
         cairo_set_source_rgb(cr, 1., .87, .13);
         cairo_set_dash(cr, NULL, 0, 0);
      } else if (control) {
         cairo_set_source_rgb(cr, .96, .20, .20);
         cairo_set_dash(cr, NULL, 0, 0);
      } else if (bypass) {
         cairo_set_source_rgb(cr, .96, .65, .27);
         const double dash[] = {6, 5};
         cairo_set_dash(cr, dash, 2, 0);
      } else {
         graph_audio_wire_color(cr, e, a, NULL);
         cairo_set_dash(cr, NULL, 0, 0);
      }
      rr_gtk_graph_signal_t signal = number ? RR_GTK_GRAPH_SIGNAL_NUMBER : (control || cos) ? RR_GTK_GRAPH_SIGNAL_BOOLEAN : RR_GTK_GRAPH_SIGNAL_AUDIO;
      const rr_gtk_graph_port_t *ap =
         rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, signal, !number && !control && !cos && e->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
      const rr_gtk_graph_port_t *bp =
         rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, signal, number ? e->control_pin : (!control && !cos && e->dst_pin == RR_GTK_GRAPH_PIN_RIGHT));
      rr_gtk_graph_port_color_t wire_color_variant = RR_GTK_GRAPH_PORT_COLOR_DEFAULT;
      /* A Speech Detector COS is Boolean, while a Squelch/CNG CONTROL
       * input accepts numeric 0/1. The graph stores that legitimate
       * conversion as a NUMBER edge. Resolve each socket independently
       * instead of drawing from the generic block wall (which makes a
       * perfectly valid cable look disconnected). */
      if (number && !ap) {
         ap = rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, RR_GTK_GRAPH_SIGNAL_BOOLEAN, 0);
      }
      if (e->exact_ports || e->exact_from || e->exact_to) {
         if (e->exact_ports || e->exact_from) {
            if (!a->ports || e->from_port >= a->port_count) {
               continue;
            }
            ap = &a->ports[e->from_port];
         }
         if (e->exact_ports || e->exact_to) {
            if (!b->ports || e->to_port >= b->port_count) {
               continue;
            }
            bp = &b->ports[e->to_port];
         }
         /* Physical pin direction, disable state and type remain strict
          * even when only one of the ends has an explicit socket index. */
         if ((ap && (ap->disabled || !ap->output)) || (bp && (bp->disabled || bp->output)) || (ap && bp && !rr_gtk_graph_ports_compatible(ap, bp))) {
            continue;
         }
      }
      if (ap && ap->signal == RR_GTK_GRAPH_SIGNAL_REAL) {
         wire_color_variant = ap->color_variant;
      }
      if (wire_color_variant == RR_GTK_GRAPH_PORT_COLOR_DEFAULT && bp && bp->signal == RR_GTK_GRAPH_SIGNAL_REAL) {
         wire_color_variant = bp->color_variant;
      }
      if (e->exact_ports || e->exact_from || e->exact_to) {
         const rr_gtk_graph_port_t *typed = e->exact_from ? ap : e->exact_to ? bp : ap;
         if (!typed) {
            continue;
         }
         /* Explicit CAT/IQ/PCM cables use their actual signal color,
          * independent of the legacy edge category. */
         switch (typed->signal) {
            case RR_GTK_GRAPH_SIGNAL_AUDIO:
               graph_audio_wire_color(cr, e, a, ap);
               break;
            case RR_GTK_GRAPH_SIGNAL_NUMBER:
               cairo_set_source_rgb(cr, .29, .84, .46);
               break;
            case RR_GTK_GRAPH_SIGNAL_IQ:
               cairo_set_source_rgb(cr, .48, .51, .55);
               break;
            case RR_GTK_GRAPH_SIGNAL_REAL: {
               const rrui_patch_signal_t color_type =
                  typed->color_variant == RR_GTK_GRAPH_PORT_COLOR_I ? RRUI_PATCH_I :
                  typed->color_variant == RR_GTK_GRAPH_PORT_COLOR_Q ? RRUI_PATCH_Q : RRUI_PATCH_REAL;
               const rrui_patch_rgb_t color = rrui_patch_signal_rgb(color_type);
               cairo_set_source_rgb(cr, color.r, color.g, color.b);
               break;
            }
            case RR_GTK_GRAPH_SIGNAL_BOOLEAN: {
               const guint ar = rr_gtk_graph_port_role(ap), br = rr_gtk_graph_port_role(bp);
               const rrui_patch_signal_t style =
                  ar == RRUI_GTK_PORT_ROLE_PTT || br == RRUI_GTK_PORT_ROLE_PTT ? RRUI_PATCH_PTT :
                  ar == RRUI_GTK_PORT_ROLE_COS || br == RRUI_GTK_PORT_ROLE_COS ? RRUI_PATCH_COS : RRUI_PATCH_NUMBER;
               const rrui_patch_rgb_t rgb = rrui_patch_signal_rgb(style);
               cairo_set_source_rgb(cr, rgb.r, rgb.g, rgb.b);
               break;
            }
            case RR_GTK_GRAPH_SIGNAL_SERIAL:
               cairo_set_source_rgb(cr, .98, .64, .32);
               break;
            case RR_GTK_GRAPH_SIGNAL_SPECTRUM:
               cairo_set_source_rgb(cr, .71, .51, .96);
               break;
            case RR_GTK_GRAPH_SIGNAL_TEXT:
               cairo_set_source_rgb(cr, .70, .83, .86);
               break;
            case RR_GTK_GRAPH_SIGNAL_MESSAGE: {
               const rrui_patch_rgb_t color=rrui_patch_signal_rgb(RRUI_PATCH_MESSAGE);
               cairo_set_source_rgb(cr,color.r,color.g,color.b);
               break;
            }
            default:
               break;
         }
      }
      if (!ap && signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
         ap = rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, signal, 0);
      }
      if (!bp && number) {
         bp = rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, RR_GTK_GRAPH_SIGNAL_NUMBER, 0);
      }
      if (!bp && signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
         bp = rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, signal, 0);
      }
      if (!number && !control && !cos && !bypass &&
          (!ap || ap->signal == RR_GTK_GRAPH_SIGNAL_AUDIO)) {
         graph_audio_wire_color(cr, e, a, ap);
      }
      /* Remember the signal color for a live-to-inactive splice marker. */
      double splice_r = .85, splice_g = .85, splice_b = .85, splice_a = 1.;
      cairo_pattern_get_rgba(cairo_get_source(cr), &splice_r, &splice_g, &splice_b, &splice_a);
      gboolean mixed_splice = FALSE;
      rrui_wire_point_t splice = {0};
      /* Halo pass only: the normal signal-colored centerline is painted
       * immediately afterwards, restoring the original cable colors.
       * Alpha remains translucent so neighboring wires show through. */
      if (graph_highlight_paint) {
         /* The highlight is an overlay on selected topology, including
          * dormant or deleted endpoints. Keep the saved cable dashed
          * while making its orange selection halo equally visible. */
         if (inactive) {
            const double inactive_dashes[] = {8., 6.};
            cairo_set_dash(cr, inactive_dashes, 2, 0.);
         } else {
            cairo_set_dash(cr, NULL, 0, 0);
         }
         cairo_set_source_rgba(cr, 1., .52, .08, .78);
      } else if (inactive) {
         const double inactive_dashes[] = {8., 6.};
         cairo_set_dash(cr, inactive_dashes, 2, 0.);
         cairo_set_source_rgba(cr, 1., .32, .36, .60);
      }
      cairo_set_line_width(cr, graph_highlight_paint ? 8. : 2.);
      if (ap) {
         from_y = a->y + ap->y;
      }
      if (bp) {
         to_y = b->y + bp->y;
      }
      const double sx = a->x + (ap ? ap->x : RR_GTK_GRAPH_NODE_W);
      /* The endpoint and socket share one authoritative coordinate.
       * The socket is repainted over the cable/arrow in foreground mode;
       * an artificial 6-9px gap made connected wires look unplugged. */
      double ex;
      rrui_patch_wire_mate(b->x, 0., bp ? bp->x : 0., 0., &ex, NULL);
      double start, end, cx, cy0, cy1;
      /* Put the cable ends under their single arrows, without pale socket stubs. */
      const gboolean source_right = !ap || ap->x >= RR_GTK_GRAPH_NODE_W * .5;
      const gboolean target_right = bp && bp->x >= RR_GTK_GRAPH_NODE_W * .5;
      const double wire_sx = sx + (source_right ? 6. : -6.);
      const double wire_ex = ex + (target_right ? 6. : -6.);
      rrui_wire_route_t route = rr_gtk_graph_wire_route(nodes,n_nodes,edges,n_edges,i);
      gboolean branch_junction=FALSE, fanin_junction=FALSE;
      rrui_wire_point_t junction={0};
      if (route.count && inactive) {
         /* A missing source meets the same live input net at a visible
          * splice. Only a matching destination socket can be joined.
          * Never merge L with R or unrelated wires that merely cross. */
         double common_tail=0.;
         for (guint j=0;j<n_edges;++j) {
            const rr_gtk_graph_edge_t *o=&edges[j];
            if(j==i || o->trunk_pair || o->kind!=e->kind ||
               o->to!=e->to || o->from>=n_nodes || nodes[o->from].hidden ||
               (graph_highlight_edge_mask && !graph_highlight_edge_mask[j]))
               continue;
            if(!graph_edge_same_destination_socket(nodes,e,o))
               continue;
            if(o->pending || nodes[o->from].stale || nodes[o->from].failed ||
               nodes[o->to].stale || nodes[o->to].failed)
               continue;
            rrui_wire_route_t other=rr_gtk_graph_wire_route(nodes,n_nodes,edges,n_edges,j);
            common_tail=MAX(common_tail,graph_wire_common_suffix(&route,&other));
         }
         if(common_tail>12.) {
            /* Locate the true fan-in without deleting the visible upstream
             * path. A previously painted cable may itself have had a stem
             * elided; trimming both sides against the original route then
             * leaves a floating terminal in otherwise empty canvas space. */
            rrui_wire_route_t junction_probe=route;
            graph_wire_trim_suffix(&junction_probe,common_tail);
            if(junction_probe.count>=2) {
               fanin_junction=TRUE;

            }
         }
      }
      gboolean input_splice=FALSE;

      if (route.count >= 3 && !graph_highlight_paint &&
          graph_edge_pcm(nodes,n_nodes,e)) {
         /* One short terminal lead is drawn once. Other branches stop
          * at its splice point; each retains an independent graph edge. */
         const rrui_wire_point_t end=route.p[route.count-1];
         const rrui_wire_point_t junction=route.p[route.count-2];
         gboolean first=TRUE, matching=FALSE;
         for (guint j=0;j<n_edges;j++) {
            const rr_gtk_graph_edge_t *o=&edges[j];
            if (i==j || o->trunk_pair || o->from>=n_nodes ||
                o->to>=n_nodes || nodes[o->from].hidden ||
                nodes[o->to].hidden ||
                !graph_edge_pcm(nodes,n_nodes,o) ||
                !graph_edge_same_destination_socket(nodes,e,o) ||
                graph_same_pcm_pair(nodes,n_nodes,e,o))
               continue;
            const gboolean other_inactive=o->pending ||
                nodes[o->from].stale || nodes[o->from].failed ||
                nodes[o->to].stale || nodes[o->to].failed;
            if (other_inactive!=inactive) continue;
            rrui_wire_route_t peer=rr_gtk_graph_wire_route(
               nodes,n_nodes,edges,n_edges,j);
            if (peer.count<3) continue;
            rrui_wire_point_t peer_end=peer.p[peer.count-1];
            rrui_wire_point_t peer_join=peer.p[peer.count-2];
            if (hypot(peer_end.x-end.x,peer_end.y-end.y)>.01 ||
                hypot(peer_join.x-junction.x,peer_join.y-junction.y)>.01)
               continue;
            matching=TRUE;
            if (j<i) first=FALSE;
         }
         if (matching) {
            /* Preserve complete paths for picking and highlighting.
             * A shared terminal lead is coincident geometry, not an
             * excuse to discard a branch's endpoint. */
            if (first) {
               input_splice=TRUE;

            }
         }
      }
      if (route.count) {
         /* Paint each common source stem only once. Preserve full routing
          * geometry for the independent underlying graph connections. */
         rrui_wire_route_t drawn_route=route;
         /* A fanout is one net until it diverges. Give live routes
          * ownership of the shared stem, then use edge order to avoid
          * drawing the same stem twice among equally styled branches.
          * Never merge distinct output sockets or unrelated crossings. */
         double shared = 0., live_shared = 0.;
         for (guint j = 0; j < n_edges; j++) {
            const rr_gtk_graph_edge_t *o = &edges[j];
            if (j == i || o->trunk_pair || o->from != e->from ||
                o->kind != e->kind || o->to >= n_nodes || nodes[o->to].hidden ||
                (graph_highlight_edge_mask && !graph_highlight_edge_mask[j])) {
               continue;
            }
            if (graph_same_pcm_pair(nodes,n_nodes,e,o) ||
                !graph_edge_same_source_socket(nodes, e, o) ||
                (!(e->exact_ports || e->exact_from) && number &&
                 e->control_pin != o->control_pin)) {
               continue;
            }
            const gboolean dormant = o->pending || a->stale || a->failed ||
               nodes[o->to].stale || nodes[o->to].failed;
            if ((!inactive && dormant) || (inactive == dormant && j > i)) {
               continue;
            }
            rrui_wire_route_t other = rr_gtk_graph_wire_route(nodes,n_nodes,edges,n_edges,j);
            const double prefix = graph_wire_common_prefix(&route, &other);
            shared = MAX(shared, prefix);
            if (inactive && !dormant) {
               live_shared = MAX(live_shared, prefix);
            }
         }
         if (shared > 10.) {
            /* An earlier live or same-state cable owns the common
             * prefix. This edge begins at the actual divergence point:
             * no overdrawn parallel duplicate stems or phantom lanes. */
            graph_wire_trim_prefix(&drawn_route,shared);
            if (drawn_route.count >= 2) {
               junction=drawn_route.p[0];
               branch_junction=TRUE;
               if (live_shared > .01 &&
                   fabs(shared-live_shared) < .01) {
                  mixed_splice=TRUE;
                  splice=junction;
               }
            } else {
               drawn_route=route;
            }
         }
         graph_routed_path(cr,&drawn_route,branch_junction,input_splice || fanin_junction);
      } else {
         rr_patchbay_wire_stem_controls(wire_sx, from_y, wire_ex, to_y, graph_wire_sag, &start, &end, &cx, &cy0, &cy1);
         cairo_move_to(cr, wire_sx, from_y);
         cairo_line_to(cr, start, from_y);
         cairo_curve_to(cr, cx, cy0, cx, cy1, end, to_y);
         cairo_line_to(cr, wire_ex, to_y);
      }
      if (graph_wire_observe && !graph_shadow_paint && !graph_highlight_paint) {
         graph_wire_observe(i, cr, graph_wire_observe_user);
      }
      if (graph_shadow_paint) {
         /* The path is the exact parent cable; its shadow width is scaled
          * from the parent's 2px stroke. In the separate background pass
          * shadows cannot paint over other cables or block faceplates. */
         if (graph_wire_shadow_size > 0.) {
            cairo_save(cr);
            cairo_translate(cr, graph_wire_shadow_offset, graph_wire_shadow_offset);
            cairo_set_dash(cr, NULL, 0, 0);
            cairo_set_line_width(cr, 2. * (1. + graph_wire_shadow_size));
            cairo_set_source_rgba(cr, 0., 0., 0., .34);
            cairo_stroke(cr);
            cairo_restore(cr);
         } else {
            cairo_new_path(cr);
         }
      } else {
         if (!inactive && !graph_highlight_paint &&
             (wire_color_variant == RR_GTK_GRAPH_PORT_COLOR_I || wire_color_variant == RR_GTK_GRAPH_PORT_COLOR_Q)) {
            /* The neutral grey core keeps I/Q distinct from PCM; the
             * alternating accent identifies each real component without
             * changing its RR_SIGNAL_REAL compatibility contract. */
            const rrui_patch_signal_t color_type = wire_color_variant == RR_GTK_GRAPH_PORT_COLOR_I ? RRUI_PATCH_I : RRUI_PATCH_Q;
            const rrui_patch_rgb_t color = rrui_patch_signal_rgb(color_type);
            const double accent_dash[] = {5., 4.};
            cairo_set_dash(cr, NULL, 0, 0);
            cairo_set_line_width(cr, 3.2);
            cairo_set_source_rgb(cr, .43, .45, .48);
            cairo_stroke_preserve(cr);
            cairo_set_dash(cr, accent_dash, 2, wire_color_variant == RR_GTK_GRAPH_PORT_COLOR_Q ? 4.5 : 0.);
            cairo_set_line_width(cr, 1.7);
            cairo_set_source_rgb(cr, color.r, color.g, color.b);
            cairo_stroke(cr);
         } else {
            cairo_stroke(cr);
         }
         /* A PCM mixer accepts independent sources; sharing the final
          * painted terminal lead is not a user-created patchbay splice.
          * Never draw a junction dot at a destination simply because two
          * PCM paths converge on the same socket. */
         if (branch_junction && !graph_highlight_paint) {
            cairo_save(cr);
            cairo_set_dash(cr,NULL,0,0);
            cairo_set_source_rgb(cr,splice_r,splice_g,splice_b);
            cairo_arc(cr,junction.x,junction.y,3.4,0.,2.*G_PI);
            cairo_fill(cr);
            cairo_restore(cr);
         }
         /* An inactive cable joining a live PCM input is a routing
          * overlap, not a physical split/splice. Keep the dashed route
          * visible, but don't invent a junction marker. */
         if (mixed_splice && !graph_highlight_paint) {
            /* Live PCM owns the common source lead. Outline the splice
             * in dormant red, leaving its live-colored center visible:
             * the dashed saved branch is distinct without painting over
             * its active sibling's trunk. */
            cairo_save(cr);
            cairo_set_dash(cr, NULL, 0, 0);
            cairo_set_line_width(cr, 1.8);
            cairo_set_source_rgba(cr, 1., .32, .36, .92);
            cairo_arc(cr, splice.x, splice.y, 5., 0., 2. * G_PI);
            cairo_stroke(cr);
            cairo_restore(cr);
         }
      }
   }

   cairo_set_dash(cr, NULL, 0, 0);
   graph_route_pass=previous_frame;
   g_free(frame.ready);
   g_free(frame.routes);
}
/* A single terminal glyph belongs to the wire destination, never the
 * colored tab. Direction follows the cable's actual approach; a reverse
 * mate denotes a bidirectional connection and gets a circular endpoint.
 * The tip protrudes one third of its width beyond the pin coordinate. */
static void graph_wire_end_marker(cairo_t *cr, double x, double y, gboolean receiving_on_right_edge, gboolean bidirectional) {
   cairo_save(cr);
   cairo_set_dash(cr, NULL, 0, 0);
   cairo_set_line_width(cr, 1.8);
   if (bidirectional) {
      cairo_arc(cr, x + (receiving_on_right_edge ? 5. : -5.), y, 3., 0., 2. * G_PI);
      cairo_stroke(cr);
   } else {
      double pts[6];
      rrui_patch_wire_endpoint_points(x, y, receiving_on_right_edge, pts);
      cairo_move_to(cr, pts[0], pts[1]);
      cairo_line_to(cr, pts[2], pts[3]);
      cairo_line_to(cr, pts[4], pts[5]);
      cairo_stroke(cr);
   }
   cairo_restore(cr);
}
static void graph_wire_source_marker(cairo_t *cr, double x, double y, gboolean source_on_right_edge, gboolean bidirectional) {
   cairo_save(cr);
   cairo_set_dash(cr, NULL, 0, 0);
   cairo_set_line_width(cr, 1.8);
   if (bidirectional) {
      cairo_arc(cr, x + (source_on_right_edge ? 7. : -7.), y, 3., 0., 2. * G_PI);
      cairo_stroke(cr);
   } else {
      double pts[6];
      rrui_patch_wire_source_points(x, y, source_on_right_edge, pts);
      cairo_move_to(cr, pts[0], pts[1]);
      cairo_line_to(cr, pts[2], pts[3]);
      cairo_line_to(cr, pts[4], pts[5]);
      cairo_stroke(cr);
   }
   cairo_restore(cr);
}
/* Paint one destination marker per connected wire after socket facings.
 * This also prevents markers from appearing on unconnected inputs. */
static void graph_draw_wire_markers(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint node_count, const rr_gtk_graph_edge_t *edges, guint edge_count) {
   for (guint i = 0; i < edge_count; i++) {
      if (graph_highlight_edge_mask && !graph_highlight_edge_mask[i]) continue;
      const rr_gtk_graph_edge_t *e = &edges[i];
      if (e->from >= node_count || e->to >= node_count) {
         continue;
      }
      const rr_gtk_graph_node_t *a = &nodes[e->from], *b = &nodes[e->to];
      if (a->hidden || b->hidden || e->trunk_pair) {
         /* An implicit paired trunk is not a physical signal cable. */
         continue;
      }
      const gboolean inactive = e->pending || a->stale || b->stale || a->failed || b->failed;
      gboolean number = e->kind == RR_GTK_GRAPH_NUMBER;
      gboolean control = e->kind == RR_GTK_GRAPH_CONTROL;
      gboolean cos = e->kind == RR_GTK_GRAPH_COS;
      gboolean bypass = e->kind == RR_GTK_GRAPH_BYPASS;
      rr_gtk_graph_signal_t signal = number ? RR_GTK_GRAPH_SIGNAL_NUMBER : (control || cos) ? RR_GTK_GRAPH_SIGNAL_BOOLEAN : RR_GTK_GRAPH_SIGNAL_AUDIO;
      const rr_gtk_graph_port_t *ap =
         rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, signal, !number && !control && !cos && e->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
      const rr_gtk_graph_port_t *bp =
         rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, signal, number ? e->control_pin : (!control && !cos && e->dst_pin == RR_GTK_GRAPH_PIN_RIGHT));
      if (number && !ap) {
         ap = rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, RR_GTK_GRAPH_SIGNAL_BOOLEAN, 0);
      }
      if (e->exact_ports) {
         if (!a->ports || !b->ports || e->from_port >= a->port_count || e->to_port >= b->port_count) {
            continue;
         }
         ap = &a->ports[e->from_port];
         bp = &b->ports[e->to_port];
         if (!rr_gtk_graph_ports_compatible(ap, bp)) {
            continue;
         }
      }
      if (!ap && signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
         ap = rr_gtk_graph_find_port(a->ports, a->port_count, TRUE, signal, 0);
      }
      if (!bp && number) {
         bp = rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, RR_GTK_GRAPH_SIGNAL_NUMBER, 0);
      }
      if (!bp && signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
         bp = rr_gtk_graph_find_port(b->ports, b->port_count, FALSE, signal, 0);
      }
      double ex = b->x + (bp ? bp->x : 0.);
      double ey =
         bp        ? b->y + bp->y
         : number  ? b->y + (b->ports && b->port_count && b->ports[0].signal == RR_GTK_GRAPH_SIGNAL_NUMBER ? b->ports[0].y : 55. + 19. * MIN(e->control_pin, 2))
         : cos     ? b->y + 14.
         : control ? b->y + RR_GTK_GRAPH_NODE_H - 16.
                   : pin_y(b, e->dst_pin, bypass);
      gboolean receiving_on_right_edge = bp && bp->x > RR_GTK_GRAPH_NODE_W * .5;
      gboolean bidirectional = FALSE;
      for (guint j = 0; j < edge_count; j++) {
         const rr_gtk_graph_edge_t *reverse = &edges[j];
         if (reverse->from == e->to && reverse->to == e->from && reverse->kind == e->kind &&
             (!e->exact_ports || !reverse->exact_ports || (reverse->from_port == e->to_port && reverse->to_port == e->from_port))) {
            bidirectional = TRUE;
            break;
         }
      }
      if (e->kind == RR_GTK_GRAPH_NUMBER) {
         cairo_set_source_rgb(cr, .29, .84, .46);
      } else if (e->kind == RR_GTK_GRAPH_COS) {
         cairo_set_source_rgb(cr, 1., .87, .13);
      } else if (e->kind == RR_GTK_GRAPH_CONTROL) {
         cairo_set_source_rgb(cr, .96, .20, .20);
      } else if (bypass) {
         cairo_set_source_rgb(cr, .96, .65, .27);
      } else {
         graph_audio_wire_color(cr, e, a, ap);
      }
      if ((e->exact_ports || e->exact_from) && ap) {
         if (ap->signal == RR_GTK_GRAPH_SIGNAL_AUDIO) {
            graph_audio_wire_color(cr, e, a, ap);
         } else if (ap->signal == RR_GTK_GRAPH_SIGNAL_NUMBER) {
            cairo_set_source_rgb(cr, .29, .84, .46);
         } else if (ap->signal == RR_GTK_GRAPH_SIGNAL_IQ) {
            cairo_set_source_rgb(cr, .48, .51, .55);
         } else if (ap->signal == RR_GTK_GRAPH_SIGNAL_REAL) {
            const rrui_patch_signal_t color_type =
               ap->color_variant == RR_GTK_GRAPH_PORT_COLOR_I ? RRUI_PATCH_I :
               ap->color_variant == RR_GTK_GRAPH_PORT_COLOR_Q ? RRUI_PATCH_Q : RRUI_PATCH_REAL;
            const rrui_patch_rgb_t color = rrui_patch_signal_rgb(color_type);
            cairo_set_source_rgb(cr, color.r, color.g, color.b);
         } else {
            const rr_gtk_graph_port_t *color_port =
               ap->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN && bp &&
               rr_gtk_graph_port_role(ap) == RRUI_GTK_PORT_ROLE_GENERIC ? bp : ap;
            const rrui_patch_rgb_t rgb = rrui_patch_signal_rgb(rr_gtk_graph_port_style(color_port));
            cairo_set_source_rgb(cr, rgb.r, rgb.g, rgb.b);
         }
      }
      const double sx = a->x + (ap ? ap->x : RR_GTK_GRAPH_NODE_W);
      const double sy = ap        ? a->y + ap->y
                        : number  ? a->y + RR_GTK_GRAPH_PIN_MONO_Y
                        : cos     ? a->y + 14.
                        : control ? a->y + rr_gtk_graph_node_height(a) - 16.
                                  : pin_y(a, e->src_pin, bypass);
      const gboolean source_right = !ap || ap->x >= RR_GTK_GRAPH_NODE_W * .5;
      /* Inactive cables retain identifiers without misleading live arrows. */
      if (!inactive && !e->trunk_pair) {
         graph_wire_source_marker(cr, sx, sy, source_right, bidirectional);
         graph_wire_end_marker(cr, ex, ey, receiving_on_right_edge, bidirectional);
      }
   }
}
static void graph_redraw_sockets(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes) {
   /* Foreground wires may cross a block, but socket rings remain readable
    * and the cable never visually paints over its destination terminal. */
   for (guint i = 0; i < n_nodes; i++) {
      const rr_gtk_graph_node_t *n = &nodes[i];
      if (n->hidden) {
         continue;
      }
      if (n->ports && n->port_count) {
         for (guint j = 0; j < n->port_count && j < 256; j++) {
            const rr_gtk_graph_port_t *p = &n->ports[j];
            if (p->x < 0 || p->x > RR_GTK_GRAPH_NODE_W || p->y < 0 || p->y > rr_gtk_graph_node_height(n)) {
               continue;
            }
            if (!graph_rackbay_enabled) {
               /* Redraw the matching socket face over the cable,
                * using the same height as the initial node pass. */
               graph_port_tab_ex(cr, p, n->x, n->y, graph_port_full_height(n, j), n);
               continue;
            }
            if (p->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN && !g_strcmp0(p->name, "COS")) {
               cairo_set_source_rgb(cr, 1., .87, .13);
               pin(cr, n->x + p->x, n->y + p->y, FALSE, !p->output);
            } else if (p->signal == RR_GTK_GRAPH_SIGNAL_AUDIO && (p->name && (p->name[0] == 'R' || !strcmp(p->name, "FR") || !strcmp(p->name, "SR")))) {
               cairo_set_source_rgb(cr, .73, .48, 1.);
               pin(cr, n->x + p->x, n->y + p->y, FALSE, !p->output);
            } else if (p->signal == RR_GTK_GRAPH_SIGNAL_REAL &&
                       (p->color_variant == RR_GTK_GRAPH_PORT_COLOR_I || p->color_variant == RR_GTK_GRAPH_PORT_COLOR_Q)) {
               const rrui_patch_signal_t color_type = p->color_variant == RR_GTK_GRAPH_PORT_COLOR_I ? RRUI_PATCH_I : RRUI_PATCH_Q;
               const rrui_patch_rgb_t color = rrui_patch_signal_rgb(color_type);
               cairo_set_source_rgb(cr, color.r, color.g, color.b);
               pin(cr, n->x + p->x, n->y + p->y, FALSE, !p->output);
            } else {
               const rrui_patch_rgb_t rgb = rrui_patch_signal_rgb(rr_gtk_graph_port_style(p));
               cairo_set_source_rgb(cr, rgb.r, rgb.g, rgb.b);
               pin(cr, n->x + p->x, n->y + p->y, FALSE, !p->output);
            }
         }
      } else if (!n->ports_only) {
         if (!graph_rackbay_enabled && !n->gain_pins && !(n->title && (g_str_has_prefix(n->title, "control.") || g_str_has_prefix(n->title, "osc.")))) {
            const unsigned channels = n->stereo_pins ? 2u : 1u;
            for (unsigned channel = 0; channel < channels; channel++) {
               const double yy = pin_y(n, channels == 2 ? (channel ? RR_GTK_GRAPH_PIN_RIGHT : RR_GTK_GRAPH_PIN_LEFT) : RR_GTK_GRAPH_PIN_DEFAULT, FALSE) - n->y;
               if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
                  rr_gtk_graph_port_t port = {
                     .name = channels == 2 ? (channel ? "R IN" : "L IN") : "IN", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO, .output = FALSE, .x = 0., .y = yy};
                  graph_port_tab_node(cr, &port, n);
               }
               if (n->io != RR_GTK_GRAPH_IO_SINK) {
                  rr_gtk_graph_port_t port = {.name = channels == 2 ? (channel ? "R OUT" : "L OUT") : "OUT",
                                              .signal = RR_GTK_GRAPH_SIGNAL_AUDIO,
                                              .output = TRUE,
                                              .x = RR_GTK_GRAPH_NODE_W,
                                              .y = yy};
                  graph_port_tab_node(cr, &port, n);
               }
            }
            continue;
         }
         /* Match the channels painted in the node pass. Previously the
          * foreground socket pass drew ONE mono marker onto stereo nodes,
          * so L/R sockets appeared to lose their chevrons after wiring. */
         const unsigned channels = n->stereo_pins ? 2u : 1u;
         for (unsigned channel = 0; channel < channels; channel++) {
            const rr_gtk_graph_pin_t side = channels == 1 ? RR_GTK_GRAPH_PIN_DEFAULT : (channel ? RR_GTK_GRAPH_PIN_RIGHT : RR_GTK_GRAPH_PIN_LEFT);
            const double py = pin_y(n, side, FALSE);
            const rrui_patch_rgb_t color = rrui_patch_signal_rgb(channel ? RRUI_PATCH_AUDIO_R : RRUI_PATCH_AUDIO_L);
            if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
               cairo_set_source_rgb(cr, color.r, color.g, color.b);
               pin(cr, n->x, py, FALSE, TRUE);
               if (!graph_rackbay_enabled && n->gain_pins) {
                  graph_connector_chevrons(cr, n->x, py, FALSE, FALSE, .98);
               }
            }
            if (n->io != RR_GTK_GRAPH_IO_SINK) {
               cairo_set_source_rgb(cr, color.r, color.g, color.b);
               pin(cr, n->x + RR_GTK_GRAPH_NODE_W, py, FALSE, FALSE);
               if (!graph_rackbay_enabled && n->gain_pins) {
                  graph_connector_chevrons(cr, n->x + RR_GTK_GRAPH_NODE_W, py, TRUE, TRUE, .98);
               }
            }
         }
      }
   }
}
/* Script-controlled face layout; no DSP operations or mutable values here.
 * The four-by-two grid deliberately stays clear of the left/right sockets. */
static void graph_rackbay_controls(cairo_t *cr, const rr_gtk_graph_node_t *n) {
   if (!n->rack_controls || !n->rack_control_count) {
      return;
   }
   cairo_save(cr);
   cairo_rectangle(cr, n->x + 12., n->y + 47., RR_GTK_GRAPH_NODE_W - 24., 59.);
   cairo_clip(cr);
   const guint count = MIN(n->rack_control_count, 8u);
   for (guint i = 0; i < count; i++) {
      const rr_gtk_rack_control_t *c = &n->rack_controls[i];
      const double cx = n->x + 27. + (i % 4) * 35.;
      const double cy = n->y + 61. + (i / 4) * 29.;
      cairo_set_line_width(cr, 1.5);
      cairo_set_source_rgb(cr, c->bound ? .84 : .43, c->bound ? .91 : .48, c->bound ? .95 : .52);
      double fraction = c->bound && c->maximum > c->minimum ? CLAMP((c->value - c->minimum) / (c->maximum - c->minimum), 0., 1.) : 0.;
      switch (c->kind) {
         case RR_GTK_RACK_KNOB: {
            /* Functional position indicator, with a dark engraved body. */
            cairo_arc(cr, cx, cy, 9., 0., 2. * G_PI);
            cairo_set_source_rgb(cr, .085, .10, .12);
            cairo_fill_preserve(cr);
            cairo_set_source_rgb(cr, .61, .67, .72);
            cairo_set_line_width(cr, 1.5);
            cairo_stroke(cr);
            double angle = 2.35 + 4.73 * fraction;
            cairo_move_to(cr, cx, cy);
            cairo_line_to(cr, cx + 6. * cos(angle), cy + 6. * sin(angle));
            cairo_set_source_rgb(cr, c->bound ? .23 : .43, c->bound ? .78 : .48, c->bound ? .96 : .52);
            cairo_set_line_width(cr, 2.);
            cairo_stroke(cr);
            break;
         }
         case RR_GTK_RACK_SLIDER:
         case RR_GTK_RACK_METER:
            cairo_rectangle(cr, cx - 10., cy - 7., 20., 7.);
            cairo_stroke(cr);
            if (c->bound) {
               cairo_rectangle(cr, cx - 9., cy - 6., 18. * fraction, 5.);
               cairo_set_source_rgb(cr, .25, .78, .93);
               cairo_fill(cr);
            }
            if (c->kind == RR_GTK_RACK_SLIDER) {
               cairo_move_to(cr, cx - 9. + 18. * fraction, cy - 9.);
               cairo_line_to(cr, cx - 9. + 18. * fraction, cy + 2.);
               cairo_set_source_rgb(cr, .95, .96, .97);
               cairo_stroke(cr);
            }
            break;
         case RR_GTK_RACK_SWITCH:
            cairo_rectangle(cr, cx - 6., cy - 7., 12., 12.);
            cairo_stroke(cr);
            cairo_move_to(cr, cx, cy - 6.);
            cairo_line_to(cr, cx, cy + ((c->bound && fraction >= .5) ? 2. : -2.));
            cairo_stroke(cr);
            break;
         case RR_GTK_RACK_LED:
            cairo_arc(cr, cx, cy, 5., 0., 2. * G_PI);
            if (c->bound && fraction >= .5) {
               cairo_set_source_rgb(cr, .30, .91, .37);
               cairo_fill(cr);
            } else {
               cairo_stroke(cr);
            }
            break;
         case RR_GTK_RACK_TEXT: {
            char value[32];
            if (c->bound) {
               g_snprintf(value, sizeof(value), "%.0f", c->value);
            } else {
               g_strlcpy(value, "--", sizeof(value));
            }
            cairo_move_to(cr, cx - 7., cy + 3.);
            cairo_show_text(cr, value);
            break;
         }
      }
      cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
      graph_cairo_font_size(cr, 7.);
      if (c->label) {
         cairo_text_extents_t ex;
         cairo_text_extents(cr, c->label, &ex);
         cairo_move_to(cr, cx - ex.width / 2., cy + 12.);
         cairo_show_text(cr, c->label);
      }
   }
   if (n->rack_control_count > count) {
      graph_cairo_font_size(cr, 7.);
      cairo_move_to(cr, n->x + RR_GTK_GRAPH_NODE_W - 22., n->y + 105.);
      cairo_show_text(cr, "+");
   }
   cairo_restore(cr);
}
/* The same kind-specific outline is used for fill, I/O clipping,
 * glow, and hit silhouettes. In particular, fwdsp capsules must not
 * become rectangular when Hybrid lighting is enabled. */
static void graph_node_body_path(cairo_t *cr, const rr_gtk_graph_node_t *n) {
   cairo_new_path(cr);
   if (graph_rackbay_enabled) {
      cairo_rectangle(cr, n->x, n->y, RR_GTK_GRAPH_NODE_W, rr_gtk_graph_node_height(n));
   } else if (n->shape != RR_GTK_GRAPH_SHAPE_RECT) {
      rr_gtk_graph_shape_path(cr, n->shape, n->x, n->y, RR_GTK_GRAPH_NODE_W, rr_gtk_graph_node_height(n));
   } else if (n->fwdsp) {
      rr_gtk_graph_shape_path(cr, RR_GTK_GRAPH_SHAPE_CAPSULE, n->x, n->y, RR_GTK_GRAPH_NODE_W, rr_gtk_graph_node_height(n));
   } else {
      cairo_rectangle(cr, n->x, n->y, RR_GTK_GRAPH_NODE_W, rr_gtk_graph_node_height(n));
   }
}
/* Render mounted controls as the *existing* controls' faceplates.
 * The host supplies readback; unknown controls are drawn unlit, never as
 * confirmed states. Layout is in trunk-local graph coordinates. */
static void graph_compound_face_controls(cairo_t *cr,const rr_gtk_graph_node_t *n) {
   if(!n || !n->compound_symbol || !n->face_controls || !n->face_control_count)
      return;
   cairo_save(cr);
   graph_node_body_path(cr,n);
   cairo_clip(cr);
   for(guint i=0;i<n->face_control_count && i<RRS_PATCH_COMPOUND_MAX_CONTROLS;i++) {
      const rrs_patch_compound_face_control_t *c=&n->face_controls[i];
      const double x=n->x+c->x,y=n->y+c->y;
      const gboolean known=n->face_bound[i];
      const double v=n->face_values[i];
      cairo_set_line_width(cr,1.7);
      cairo_set_source_rgba(cr,.75,.87,.95,known?1.:.50);
      if(c->kind==RRS_PATCH_FACE_KNOB) {
         cairo_arc(cr,x,y,12.,0.,2.*G_PI);
         cairo_stroke(cr);
         cairo_move_to(cr,x,y);
         double angle=2.35+4.73*CLAMP(v,0.,1.);
         cairo_line_to(cr,x+9.*cos(angle),y+9.*sin(angle));
         cairo_stroke(cr);
      } else if(c->kind==RRS_PATCH_FACE_SLIDER || c->kind==RRS_PATCH_FACE_METER) {
         cairo_rectangle(cr,x-17.,y-4.,34.,9.);
         cairo_stroke(cr);
         if(known) {
            cairo_rectangle(cr,x-15.,y-2.,30.*CLAMP(v,0.,1.),5.);
            cairo_fill(cr);
         }
      } else if(c->kind==RRS_PATCH_FACE_TOGGLE) {
         cairo_rectangle(cr,x-10.,y-9.,20.,18.);
         cairo_stroke(cr);
         cairo_move_to(cr,x,y-6.);
         cairo_line_to(cr,x,y+3.);
         cairo_stroke(cr);
      } else if(c->kind==RRS_PATCH_FACE_LED) {
         cairo_arc(cr,x,y,8.,0.,2.*G_PI);
         if(known && v>=.5) cairo_fill(cr);
         else cairo_stroke(cr);
      } else {
         cairo_move_to(cr,x-12.,y+2.);
         cairo_show_text(cr,known?"VALUE":"--");
      }
      cairo_select_font_face(cr,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_NORMAL);
      graph_cairo_font_size(cr, 9.);
      cairo_move_to(cr,x-25.,y+24.);
      cairo_show_text(cr,*c->label?c->label:c->id);
   }
   cairo_restore(cr);
}
/* Stereo PCM blocks have gain controls above the label row.
 * Give the sockets a type-colored backing without overwriting the dynamic
 * dB readouts painted by the routing view. */
static void graph_pin_backing(cairo_t *cr, double x, double y, rrui_patch_signal_t type, gboolean output, gboolean compact, const rr_gtk_graph_node_t *face) {
   if (graph_rackbay_enabled) {
      return;
   }
   rrui_patch_rgb_t rgb = rrui_patch_signal_rgb(type);
   double w = compact ? 28. : 105., h = compact ? 21. : 34.;
   /* Pin centers are on the OUTER edge of the faceplate. All of the
    * chevrons and slider furniture are inset; cables mate at x, not at
    * an imaginary point in the middle of the colored socket label. */
   double left = output ? x - w : x;
   cairo_save(cr);
   cairo_save(cr);
   if (face) {
      graph_node_body_path(cr,face);
      cairo_clip(cr);
   }
   cairo_rectangle(cr, left, y - h * .5, w, h);
   cairo_pattern_t *finish = cairo_pattern_create_linear(left, y - h * .5, left, y + h * .5);
   cairo_pattern_add_color_stop_rgba(finish, 0., rgb.r, rgb.g, rgb.b, .30);
   cairo_pattern_add_color_stop_rgba(finish, .48, rgb.r, rgb.g, rgb.b, .60);
   cairo_pattern_add_color_stop_rgba(finish, 1., rgb.r * .64, rgb.g * .64, rgb.b * .64, .53);
   cairo_set_source(cr, finish);
   cairo_fill_preserve(cr);
   cairo_pattern_destroy(finish);
   cairo_set_source_rgba(cr, rgb.r, rgb.g, rgb.b, .92);
   cairo_set_line_width(cr, 1.);
   cairo_stroke(cr);
   if (!compact) {
      /* Reserve separate vertical lanes for the gain rail, socket caption
       * and live dB readback; they must never paint over one another. */
      cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
      graph_cairo_font_size(cr, 9.);
      cairo_set_source_rgba(cr, .98, .99, 1., .94);
      /* Gain-backed stereo sockets are independent mono L/R jacks.
       * AUDIO is a signal class, not a useful pin name. */
      const char *name = type == RRUI_PATCH_AUDIO_R ?
         (output ? "R OUT" : "R IN") : (output ? "L OUT" : "L IN");
      cairo_move_to(cr, output ? x - w + 9. : x + 23., y + 3.);
      cairo_show_text(cr, name);
   }
   cairo_restore(cr); /* colored surface and caption clipped to the block */
   /* Chevron tips remain visible outside the faceplate silhouette. */
   graph_connector_chevrons(cr, x, y, output, output, .98);
   cairo_restore(cr);
}
/* Shadows are a dedicated BACKGROUND pass: the entire set is painted
 * before any live cable or block, so late nodes cannot cast a black shadow
 * over earlier faceplates. The soft-edge radius is measured in logical pixels,
 * and the user offset shifts both canvas axes down/right. */
static void graph_draw_block_shadows(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint count) {
   if (graph_block_shadow_size <= 0.) return;
   for (guint i = 0; i < count; i++) {
      const rr_gtk_graph_node_t *n = &nodes[i];
      if (n->hidden || n->ports_only) continue;
      /* Size is the soft-edge radius in logical pixels, independent of
       * the module dimensions. Offset alone determines the light direction. */
      const double radius = graph_block_shadow_size;
      cairo_save(cr);
      cairo_translate(cr, graph_block_shadow_offset, graph_block_shadow_offset);
      graph_node_body_path(cr, n);
      cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
      /* A few progressively narrower translucent outlines approximate
       * softness without an offscreen blur surface per module. */
      for (unsigned step = 4; step > 0; step--) {
         cairo_set_line_width(cr, 2. * radius * step / 4.);
         cairo_set_source_rgba(cr, 0., 0., 0., .045);
         cairo_stroke_preserve(cr);
      }
      cairo_set_source_rgba(cr, 0., 0., 0., .30);
      cairo_fill(cr);
      cairo_restore(cr);
   }
}
static void graph_draw_shadows(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes,
                               const rr_gtk_graph_edge_t *edges, guint n_edges) {
   if (!graph_shadows_enabled) return;
   cairo_save(cr);
   graph_shadow_paint = TRUE;
   if (edges && n_edges) graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   graph_shadow_paint = FALSE;
   graph_draw_block_shadows(cr, nodes, n_nodes);
   cairo_restore(cr);
}
static double graph_node_detail_baseline(const rr_gtk_graph_node_t *node,
                                         double node_height, gboolean has_mute) {
   if (!node || !node->ports || !node->port_count) {
      return 52.;
   }
   double first_top = G_MAXDOUBLE;
   double last_bottom = 0.;
   for (guint i = 0; i < node->port_count && i < 256; i++) {
      const rr_gtk_graph_port_t *port = &node->ports[i];
      if (!port->name || !isfinite(port->y) || port->y < 0. ||
          port->y > node_height) {
         continue;
      }
      const double half_height = port->gain_slider ? 17. : 9.5;
      first_top = MIN(first_top, port->y - half_height);
      last_bottom = MAX(last_bottom, port->y + half_height);
   }
   if (first_top == G_MAXDOUBLE) {
      return 52.;
   }
   /* Prefer the reserved header gap when the first port row leaves room. */
   if (first_top >= 62.) {
      return first_top - 10.;
   }
   /* Otherwise use the clear space after the final port and before the
    * PCM footer. If neither lane exists, omit redundant detail text. */
   const double below = last_bottom + 9.;
   const double footer_limit = node->pcm_stats ? node_height - 39. :
                                                node_height - 6.;
   if (below <= footer_limit) {
      return below;
   }
   if (has_mute) {
      const double mute_detail = node_height - (node->pcm_stats ? 55. : 18.);
      if (mute_detail >= last_bottom + 8.) {
         return mute_detail;
      }
   }
   return 0.;
}
static void graph_highlight_clip_outside_nodes(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes);
static void graph_draw_internal(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges,
                                gboolean foreground) {
   if ((!nodes && n_nodes) || (!edges && n_edges)) {
      return;
   }
   /* The integrated draw owns its background pass; a composite foreground
    * draw gets it from rr_gtk_graph_draw_cables() instead. */
   if (!foreground) graph_draw_shadows(cr, nodes, n_nodes, edges, n_edges);
   /* Status shading goes behind cables and blocks, and never affects the
    * position or lifetime of an inactive saved node. */
   graph_inactive_backplates(cr, nodes, n_nodes);
   /* Cables are composited above the faceplate artwork, but the final
    * cable pass excludes the actual module silhouettes so labels, LEDs
    * and controls never get obscured. */
   const gboolean hybrid = graph_hybrid_enabled();
   const gboolean light_blocks=graph_light_blocks();
   const double decoration = graph_decoration_strength();
   cairo_set_dash(cr, NULL, 0, 0);

   /* Paint the primary face before any supplemental ports, regardless of snapshot order. */
   for (unsigned pass = 0; pass < 2; pass++) {
      for (guint i = 0; i < n_nodes; i++) {
         const rr_gtk_graph_node_t *n = &nodes[i];
         const double node_h = rr_gtk_graph_node_height(n);
         if (n->hidden || (!!n->ports_only) != (pass == 1)) {
            continue;
         }
         if (!n->ports_only) {
            /* Block shadows were painted below ALL cables and faceplates
             * in the canvas shadow pass, not here in per-node order. */
            if(light_blocks && !graph_rackbay_enabled) {
               /* Soft pale surfaces for ordinary, selected, and offline
                * blocks. Red fault outlines and status lamps stay vivid. */
               cairo_set_source_rgb(cr,
                  n->stale ? .97 : n->failed ? .99 : n->selected ? .69 : .80,
                  n->stale ? .82 : n->failed ? .85 : n->selected ? .83 : .87,
                  n->stale ? .84 : n->failed ? .81 : n->selected ? .94 : .93);
            } else {
               cairo_set_source_rgb(cr,
                  n->stale ? .30 : n->failed ? .40 : n->selected ? .20 : .15,
                  n->stale ? .13 : n->failed ? .15 : n->selected ? .38 : .25,
                  n->stale ? .15 : n->failed ? .16 : n->selected ? .56 : .34);
            }

            graph_node_body_path(cr, n);
            if (graph_rackbay_enabled) {
               cairo_pattern_t *face = cairo_pattern_create_linear(n->x, n->y, n->x + RR_GTK_GRAPH_NODE_W, n->y);
               /* The script-defined finish affects paint only, never pin types. */
               static const double palette[4][3] = {
                  {.25, .27, .29}, /* dark anodized slate */
                  {.79, .80, .79}, /* brushed silver */
                  {.59, .40, .28}, /* warm copper */
                  {.27, .40, .57}  /* blue enamel */
               };
               const double *base = palette[MIN((guint)n->rack_finish, 3u)];
               for (unsigned k = 0; k < 5; k++) {
                  const double positions[] = {0., .13, .5, .87, 1.};
                  const double shading[] = {.55, 1.08, .91, 1.18, .55};
                  cairo_pattern_add_color_stop_rgb(face, positions[k], MIN(1., base[0] * shading[k]), MIN(1., base[1] * shading[k]),
                                                   MIN(1., base[2] * shading[k]));
               }
               cairo_set_source(cr, face);
               cairo_pattern_destroy(face);
            }
            if (!graph_rackbay_enabled && hybrid && decoration > 0. && !n->failed && !n->stale) {
               /* Soft enamel face, a bevel rather than a glow outside the
                * geometry; Cairo keeps every effect inside the shape. */
               cairo_pattern_t *enamel = cairo_pattern_create_linear(n->x, n->y, n->x, n->y + node_h);
               if(light_blocks) {
                  cairo_pattern_add_color_stop_rgb(enamel, 0., .94, .97, .99);
                  cairo_pattern_add_color_stop_rgb(enamel, .35, .86, .92, .96);
                  cairo_pattern_add_color_stop_rgb(enamel, 1., .77, .85, .92);
               } else {
                  cairo_pattern_add_color_stop_rgb(enamel, 0., .18, .30, .42);
                  cairo_pattern_add_color_stop_rgb(enamel, .35, .11, .21, .31);
                  cairo_pattern_add_color_stop_rgb(enamel, 1., .08, .17, .26);
               }
               cairo_set_source(cr, enamel);
               cairo_pattern_destroy(enamel);
            }
            cairo_fill_preserve(cr);
            /* An offline/stale resource stays in the patchbay for wiring,
             * repositioning and removal. Red is a status outline, not a
             * hit-test/port-disable flag. Selection remains visible. */
            /* Network transports have a warm gold frame, never the red
             * fault or blue selection outline. The inset gold stroke makes
             * their role apparent even without the icon. */
            gboolean gold = n->network_transport && !n->selected && !n->stale && !n->failed;
            cairo_set_source_rgb(cr, n->selected ? .27 : (n->stale || n->failed ? .95 : gold ? .97 : .53),
                                        n->selected ? .74 : (n->stale || n->failed ? .23 : gold ? .67 : .65),
                                        n->selected ? 1.  : (n->stale || n->failed ? .27 : gold ? .19 : .75));
            cairo_set_line_width(cr, n->selected ? 3.2 : (n->stale || n->failed ? 2.5 : gold ? 2.7 : 1.3));
            cairo_stroke(cr);
            if (gold) {
               cairo_save(cr);
               graph_node_body_path(cr, n);
               cairo_clip(cr);
               cairo_set_source_rgba(cr, 1., .72, .24, .60);
               cairo_set_line_width(cr, 7.);
               graph_node_body_path(cr, n);
               cairo_stroke(cr);
               cairo_restore(cr);
            }
            if (!graph_rackbay_enabled && !n->ports_only) {
               /* Keep all illumination INSIDE the original silhouette. */
               cairo_save(cr);
               graph_node_body_path(cr, n);
               cairo_clip(cr);
               cairo_set_source_rgba(cr, .25, .77, 1., MIN(.65, decoration * (n->selected ? .32 : .11)));
               cairo_set_line_width(cr, n->selected ? 9. : 5.);
               graph_node_body_path(cr, n);
               cairo_stroke(cr);
               cairo_restore(cr);
               /* Direction is already encoded by typed pin glyphs and cable colors.
                * Rectangular I/O bands look like stray blue traces on shaped
                * faceplates and obscure the controls and telemetry. */
               cairo_save(cr);
               graph_node_body_path(cr, n);
               cairo_clip(cr);
               cairo_set_source_rgba(cr, .30, .83, 1., MIN(.38, decoration * (n->selected ? .20 : .07)));
               cairo_set_line_width(cr, n->selected ? 7. : 4.);
               graph_node_body_path(cr, n);
               cairo_stroke(cr);
               cairo_restore(cr);
            }
            if (graph_rackbay_enabled) {
               graph_rackbay_hardware(cr, n->x, n->y, RR_GTK_GRAPH_NODE_W, node_h);
            }
            if (!graph_rackbay_enabled && hybrid && decoration > 0.) {
               cairo_save(cr);
               graph_node_body_path(cr, n);
               cairo_clip(cr);
               cairo_pattern_t *shine = cairo_pattern_create_linear(n->x, n->y, n->x, n->y + 34.);
               cairo_pattern_add_color_stop_rgba(shine, 0., 1., 1., 1., MIN(.22, .12 * decoration));
               cairo_pattern_add_color_stop_rgba(shine, 1., 1., 1., 1., 0.);
               cairo_rectangle(cr, n->x, n->y, RR_GTK_GRAPH_NODE_W, 34.);
               cairo_set_source(cr, shine);
               cairo_fill(cr);
               cairo_pattern_destroy(shine);
               cairo_restore(cr);
            }
            if (!graph_rackbay_enabled && n->shape != RR_GTK_GRAPH_SHAPE_RECT) {
               graph_shape_decoration(cr, n->shape, n->x, n->y, RR_GTK_GRAPH_NODE_W, node_h);
            }
            /* Keep headings, stats and subtitles inside the block silhouette. */
            cairo_save(cr);
            graph_node_body_path(cr, n);
            cairo_clip(cr);
            if (graph_rackbay_enabled && n->rack_finish == 1) {
               cairo_set_source_rgb(cr, .10, .12, .14);
            } else if(light_blocks && !graph_rackbay_enabled) {
               cairo_set_source_rgb(cr,.10,.18,.25);
            } else {
               cairo_set_source_rgb(cr, n->stale ? .66 : 1., n->stale ? .68 : 1., n->stale ? .70 : 1.);
            }
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            graph_cairo_font_size(cr, 13);
            const char *title = n->title ? n->title : "Node";
            const char *newline = strchr(title, '\n');
            const gboolean wrapped_captions = rr_gtk_graph_wrap_captions(n);
            if (wrapped_captions) {
               graph_wrapped_node_captions(cr, n, node_h);
            } else if (graph_rackbay_enabled) {
               if (n->notch_status) graph_rackbay_notch_title(cr, n->x, n->y);
               else graph_rackbay_title(cr, n->x, n->y, title);
            } else if (n->notch_status && newline) {
               /* Only Beep Buster uses a rectangular status face. Pango's
                * single-paragraph caption otherwise renders the embedded
                * newline as a visible symbol and clips the combined title.
                * Reserve separate lines above its first socket row. */
               char *name = g_strndup(title, (gsize)(newline - title));
               graph_node_caption(cr, name, n->x + 29., n->y + 20., n->x);
               graph_cairo_font_size(cr, 10.);
               graph_node_caption(cr, newline + 1, n->x + 10., n->y + 36., n->x);
               graph_cairo_font_size(cr, 12.);
               g_free(name);
            } else if (n->shape != RR_GTK_GRAPH_SHAPE_RECT && newline) {
               /* Status and percentage get independent non-port rows. The
                * upper ports span roughly y=44..71 and lower ports y=94..123:
                * status goes into the header, percentage between those rows.
                * The previous y=65/93 layout painted both OVER pin labels. */
               char *first = g_strndup(title, (gsize)(newline - title));
               const char *second = newline + 1;
               const char *third = strchr(second, '\n');
               char *state = third ? g_strndup(second, (gsize)(third - second)) : NULL;
               cairo_text_extents_t ext;
               cairo_text_extents(cr, first, &ext);
               double center = n->x + RR_GTK_GRAPH_NODE_W * .54;
               /* Inset header from the sloped upper wall, including speech and
                * squelch modules. Extra VAD status uses its own second line. */
               double icon_x, icon_y;
               const gboolean inset = graph_health_position(cr, n, &icon_x, &icon_y);
               graph_node_caption(cr, first, inset ? MAX(center - ext.width / 2., icon_x + 13.) : center - ext.width / 2., inset ? icon_y + 4. : n->y + 33., n->x);
               if (third) {
                  graph_cairo_font_size(cr, 10.);
                  cairo_text_extents(cr, state, &ext);
                  graph_node_caption(cr, state, center - ext.width / 2., n->y + 49., n->x);
                  second = third + 1;
               }
               cairo_text_extents(cr, second, &ext);
               if (g_str_has_prefix(title, "Tone Detector")) {
                  /* Detector state/frequency occupy dedicated header lines
                   * above every socket; never paint status across the pins. */
                  graph_cairo_font_size(cr, 10.);
                  cairo_save(cr);
                  cairo_rectangle(cr, n->x + 23., n->y + 43., RR_GTK_GRAPH_NODE_W - 46., 34.);
                  cairo_clip(cr);
                  graph_node_caption(cr, second, center - ext.width / 2., n->y + 65., n->x);
                  cairo_restore(cr);
               } else {
                  graph_cairo_font_size(cr, 11.);
                  /* Other shaped modules retain their center status lane. */
                  cairo_save(cr);
                  cairo_rectangle(cr, n->x + 23., n->y + 76., RR_GTK_GRAPH_NODE_W - 46., 17.);
                  cairo_clip(cr);
                  graph_node_caption(cr, second, center - ext.width / 2., n->y + 88., n->x);
                  cairo_restore(cr);
               }
               graph_cairo_font_size(cr, 12.);
               g_free(state);
               g_free(first);
            } else {
               if ((n->shape != RR_GTK_GRAPH_SHAPE_RECT || n->fwdsp) && !graph_rackbay_enabled) {
                  /* Named ports occupy the center row of shaped modules. Keep
                   * the module title in its own header row, not across sockets. */
                  if (n->ports && n->port_count) {
                     /* Utility shapes have a sloping upper-left corner.
                      * Place the heading inside the upper face, away from
                      * the angled wall and the first socket row. */
                     double icon_x, icon_y;
                     if (graph_health_position(cr, n, &icon_x, &icon_y)) {
                        cairo_move_to(cr, icon_x + 13., icon_y + 4.);
                     } else {
                        cairo_move_to(cr, n->x + 43., n->y + 34.);
                     }
                  } else {
                     cairo_text_extents_t ext;
                     cairo_text_extents(cr, title, &ext);
                     double tx = n->x + RR_GTK_GRAPH_NODE_W * .54 - ext.width / 2.;
                     double ty = n->y + node_h * .50;
                     double icon_x, icon_y;
                     if (graph_health_position(cr, n, &icon_x, &icon_y) &&
                         ty - 15. < icon_y + 11. && ty + 4. > icon_y - 11.) {
                        tx = MAX(tx, icon_x + 13.);
                     }
                     cairo_move_to(cr, tx, ty);
                  }
               } else {
                  /* LV2 parameters occupy the upper edge. Reserve that lane
                   * for their labels; move the processor's own heading down. */
                  gboolean lv2 = n->title && g_str_has_prefix(n->title, "proc.lv2.");
                  cairo_move_to(cr, n->x + (graph_rackbay_enabled ? 30. : 29.), n->y + (lv2 ? 51. : 23.));
               }
               double caption_x, caption_y;
               cairo_get_current_point(cr, &caption_x, &caption_y);
               graph_node_caption(cr, title, caption_x, caption_y, n->x);
            }
            graph_health_icon(cr, n);
            if (n->network_transport && !n->stale && !n->failed &&
                !n->deleted && n->runtime_led != 4) {
               /* Compact three-node network emblem, independent of font and
                * user color theme. Positioned opposite the health LED. */
               cairo_save(cr);
               const double nx = n->x + RR_GTK_GRAPH_NODE_W - 18., ny = n->y + 18.;
               cairo_set_source_rgba(cr, 1., .77, .30, .95);
               cairo_set_line_width(cr, 1.5);
               cairo_move_to(cr, nx - 5., ny - 4.);
               cairo_line_to(cr, nx + 5., ny);
               cairo_line_to(cr, nx - 5., ny + 5.);
               cairo_stroke(cr);
               const double dx[] = {-5., 5., -5.}, dy[] = {-4., 0., 5.};
               for (guint k = 0; k < 3; k++) {
                  cairo_arc(cr, nx + dx[k], ny + dy[k], 2.2, 0., 2. * G_PI);
                  cairo_fill(cr);
               }
               cairo_restore(cr);
            }
            if (n->deleted || n->stale || n->runtime_led == 4) {
               /* A retained saved topology whose runtime provider is absent
                * is MISSING, not DELETED: the operator can reinstall its
                * module and restore the same identity and saved wiring.
                * Explicitly deleted nodes remain a different condition. */
               const gboolean missing =
                  n->deleted && n->detail &&
                  g_str_has_prefix(n->detail, "MISSING");
               const char *status = missing ? "MISSING" :
                                    n->deleted ? "DELETED" : "INACTIVE";
               cairo_save(cr);
               cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
               graph_cairo_font_size(cr, 10.);
               cairo_set_source_rgb(cr, .99, .25, .27);
               cairo_move_to(cr, n->x + RR_GTK_GRAPH_NODE_W -
                             (missing ? 68. : n->deleted ? 65. : 69.), n->y + 24.);
               cairo_show_text(cr, status);
               cairo_restore(cr);
            }
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            graph_cairo_font_size(cr, 10);
            if (n->shape == RR_GTK_GRAPH_SHAPE_RECT && !wrapped_captions) {
               if (graph_rackbay_enabled) {
                  gboolean light = n->rack_finish == 1;
                  cairo_set_source_rgb(cr, light ? .15 : .82, light ? .16 : .86, light ? .17 : .89);
                  graph_cairo_font_size(cr, 8.5);
                  graph_node_caption(cr, n->subtitle, n->x + 21, n->y + 36, n->x);
               } else {
                  graph_node_caption(cr, n->subtitle, n->x + 10,
                                     n->y + (n->notch_status ? 51. :
                                             n->title && g_str_has_prefix(n->title, "proc.lv2.") ? 65. : 39.), n->x);
               }
            }

            if (graph_rackbay_enabled) {
               graph_rackbay_controls(cr, n);
            }
            if (n->notch_status) {
               /* Six visible rows below the terminal strips, with each track's
                * actual DSP state. IDLE slots retain recent pitch history. */
               cairo_save(cr);
               const double panel_y=rr_gtk_graph_status_panel_y(n);
               cairo_rectangle(cr, n->x + 22., n->y + panel_y, RR_GTK_GRAPH_NODE_W - 44., 82.);
               cairo_clip(cr);
               cairo_set_source_rgba(cr, .02, .07, .11, .45);
               cairo_paint(cr);
               graph_cairo_font_size(cr, 8.);
               char status[96];
               g_snprintf(status, sizeof(status), "NOTCHES  %u / 6", n->notch_count);
               cairo_set_source_rgb(cr, .87, .92, .96);
               graph_node_caption(cr, status, n->x + 31., n->y + panel_y + 14., n->x);
               for (guint i = 0; i < 6; i++) {
                  const double y = n->y + panel_y + 29. + i * 10.;
                  const gboolean active = n->notch_tracks[i].active;
                  const guint mode = n->notch_tracks[i].mode;
                  const char *kind = mode == 1 ? "CW" : mode == 2 ? "CAR" : "--";
                  const char *state = active ? (n->notch_tracks[i].observed ? "ON" : "HOLD") :
                        n->notch_tracks[i].hz > 0. ? "MEM" : "FREE";
                  cairo_set_source_rgb(cr, active ? .98 : .35, active ? .18 : .38, active ? .16 : .40);
                  cairo_arc(cr, n->x + 33., y - 3., 2.8, 0, 2. * G_PI);
                  cairo_fill(cr);
                  if (n->notch_tracks[i].hz > 0.)
                     g_snprintf(status, sizeof(status), "%u %-3s %4.0f <%.0f> Hz %-4s",
                                i + 1, kind, n->notch_tracks[i].hz,
                                n->notch_tracks[i].width_hz, state);
                  else
                     g_snprintf(status, sizeof(status), "%u ---  ---- Hz FREE", i + 1);
                  cairo_set_source_rgb(cr, .86, .9, .93);
                  graph_node_caption(cr, status, n->x + 44., y, n->x);
               }
               cairo_restore(cr);
            }

            /* A hierarchical schematic reads like an IC in the parent
             * schematic. Its terminals are still the normal typed ports,
             * so this badge neither invents audio pins nor changes hits. */
            if (n->compound_symbol) {
               cairo_save(cr);
               const double cx=n->x+RR_GTK_GRAPH_NODE_W-31., cy=n->y+27.;
               cairo_set_source_rgba(cr,.74,.88,1.,.88);
               cairo_set_line_width(cr,1.5);
               cairo_rectangle(cr,cx-12.,cy-10.,24.,20.);
               cairo_stroke(cr);
               for (int lead=0;lead<3;lead++) {
                  double y=cy-7.+lead*7.;
                  cairo_move_to(cr,cx-17.,y);
                  cairo_line_to(cr,cx-12.,y);
                  cairo_move_to(cr,cx+12.,y);
                  cairo_line_to(cr,cx+17.,y);
               }
               cairo_stroke(cr);
               cairo_select_font_face(cr,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_BOLD);
               graph_cairo_font_size(cr, 9.);
               cairo_move_to(cr,cx-5.5,cy+3.5);
               cairo_show_text(cr,"IC");
               cairo_restore(cr);
            }
            if (n->trunk_rows)
               graph_trunk_tape(cr, n);
            else graph_block_user_tape(cr, n);
            if(n->compound_symbol) graph_compound_face_controls(cr,n);
            if (!wrapped_captions && n->shape == RR_GTK_GRAPH_SHAPE_RECT && !n->trunk_rows && !n->notch_status && n->detail && *n->detail &&
                !(n->title && g_str_has_prefix(n->title, "proc.lv2."))) {
               graph_cairo_font_size(cr, 9);
               /* Place detail in an unoccupied header/footer lane derived from
                * actual socket geometry, never over a colored faceplate. */
               gboolean has_mute = FALSE;
               for (guint p = 0; n->ports && p < n->port_count && p < 256; p++) {
                  const rr_gtk_graph_port_t *port = &n->ports[p];
                  if (!port->output && port->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN &&
                      port->name && !g_ascii_strcasecmp(port->name, "MUTE")) {
                     has_mute = TRUE;
                     break;
                  }
               }
               /* Leave room for the two-line PCM Q/D/U + low/high footer.
                * Source metadata must not cover the telemetry row. */
               const double detail_y = graph_node_detail_baseline(n, node_h, has_mute);
               if (detail_y > 0.) {
                  graph_node_caption(cr, n->detail, n->x + 10.,
                                     n->y + detail_y, n->x);
               }
            }

            /* Standard PCM statistics are visible on every audio block,
             * independent of its gain controls or DSP-specific status. */
            if (n->pcm_stats) {
               char stats[104];
               if (n->pcm_direct && n->pcm_stats_known)
                  g_snprintf(stats, sizeof(stats), "Dropped: %" G_GUINT64_FORMAT " frames",
                             n->pcm_dropped_frames);
               else if (n->pcm_stats_known)
                  g_snprintf(stats, sizeof(stats),
                             "Q:%ums D:%" G_GUINT64_FORMAT " U:%" G_GUINT64_FORMAT,
                             n->pcm_queue_ms, n->pcm_dropped_frames, n->pcm_underruns);
               else
                  g_strlcpy(stats, "Q:-- D:-- U:--", sizeof(stats));
               cairo_set_source_rgb(cr, .86, .92, .96);
               graph_cairo_font_size(cr, 9.5);
               graph_pcm_footer_caption(cr, n, stats, n->y + node_h - 31.);
               char range[104];
               if (n->health_icon == 5) {
                  g_strlcpy(range, n->pcm_direct ? "WAITING · worker PCM" : "WAITING", sizeof(range));
                  cairo_set_source_rgb(cr, .25, .86, .45);
               } else if (n->pcm_direct) {
                  g_strlcpy(range, "Direct worker PCM", sizeof(range));
               } else if (n->network_transport && n->network_frames_sent_known) {
                  g_snprintf(range, sizeof(range), "NET TX: %" G_GUINT64_FORMAT, n->network_frames_sent);
               } else if (n->network_transport && n->network_frames_received_known) {
                  g_snprintf(range, sizeof(range), "NET RX: %" G_GUINT64_FORMAT, n->network_frames_received);
               } else if (n->pcm_stats_known && n->pcm_queue_range_known) {
                  g_snprintf(range, sizeof(range), "Q low/high: %u / %u ms", n->pcm_queue_min_ms, n->pcm_queue_max_ms);
               } else {
                  g_strlcpy(range, "Q low/high: not measured", sizeof(range));
               }
               graph_pcm_footer_caption(cr, n, range, n->y + node_h - 19.);
               cairo_set_source_rgb(cr, .86, .92, .96);
               char frames[112], in[32], out[32];
               if (n->pcm_input_frames_known) {
                  g_snprintf(in, sizeof(in), "%" G_GUINT64_FORMAT, n->pcm_input_frames);
               }
               if (n->pcm_output_frames_known) {
                  g_snprintf(out, sizeof(out), "%" G_GUINT64_FORMAT, n->pcm_output_frames);
               }
               if (n->pcm_input_frames_known && n->pcm_output_frames_known) {
                  g_snprintf(frames, sizeof(frames), "PCM in:%s out:%s", in, out);
               } else if (n->pcm_input_frames_known) {
                  g_snprintf(frames, sizeof(frames), "PCM in: %s frames", in);
               } else if (n->pcm_output_frames_known) {
                  g_snprintf(frames, sizeof(frames), "PCM out: %s frames", out);
               } else {
                  g_strlcpy(frames, "PCM frames: not measured", sizeof(frames));
               }
               graph_pcm_footer_caption(cr, n, frames, n->y + node_h - 7.);
            }

            /* Runtime health now uses the left-hand check/alert glyph.
             * Do not draw a duplicate right-hand lamp. */

            cairo_restore(cr);
         }
         if (n->title && !strncmp(n->title, "osc.", 4)) {
            const char *names[] = {"FREQ", "LEVEL", "WAVE"};
            for (unsigned p = 0; p < 3; p++) {
               rr_gtk_graph_port_t port = {.name = names[p], .signal = RR_GTK_GRAPH_SIGNAL_NUMBER, .output = FALSE, .x = 0., .y = 55. + 19. * p};
               graph_port_tab_node(cr, &port, n);
            }
         } else if (n->title && !strncmp(n->title, "control.", 8)) {
            rr_gtk_graph_port_t port = {
               .name = "VALUE", .signal = RR_GTK_GRAPH_SIGNAL_NUMBER, .output = TRUE, .x = RR_GTK_GRAPH_NODE_W, .y = RR_GTK_GRAPH_PIN_MONO_Y};
            graph_port_tab_node(cr, &port, n);
         }
         if (n->cos_input) {
            const double px = n->x, py = n->y + 14.;
            graph_pin_backing(cr, px, py, RRUI_PATCH_COS, FALSE, TRUE, n);
            cairo_set_source_rgb(cr, 1., .87, .13);
            pin(cr, px, py, FALSE, TRUE);
         }
         if (n->cos_pin) {
            const double px = n->x + RR_GTK_GRAPH_NODE_W, py = n->y + 14.;
            graph_pin_backing(cr, px, py, RRUI_PATCH_COS, TRUE, TRUE, n);
            cairo_set_source_rgb(cr, 1., .87, .13);
            pin(cr, px, py, FALSE, FALSE);
         }
         if (n->ptt_pin) {
            rr_gtk_graph_port_t port = {.name = "PTT", .signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN, .output = TRUE, .x = RR_GTK_GRAPH_NODE_W, .y = node_h - (n->pcm_stats ? 55. : 16.)};
            graph_port_tab_node(cr, &port, n);
         }

         if (n->fwdsp) {
            cairo_set_source_rgb(cr, .98, .77, .43);
            graph_cairo_font_size(cr, 9);
            cairo_move_to(cr, n->x + RR_GTK_GRAPH_NODE_W - 44., n->y + node_h - 7.);
            cairo_show_text(cr, "fwdsp");
         }
         graph_cairo_font_size(cr, 10);

         if (n->trunk_rows || n->shape != RR_GTK_GRAPH_SHAPE_RECT || (n->ports && n->port_count)) {
            /* Rectangular DSP/PCM blocks also own explicit named ports.
             * Never replace those with fabricated default mono sockets. */
            gboolean has_typed_ptt_input = FALSE;
            for (guint p = 0; n->ports && p < n->port_count && p < 256; ++p) {
               const rr_gtk_graph_port_t *port = &n->ports[p];
               if (port->x < 0 || port->x > RR_GTK_GRAPH_NODE_W || port->y < 0 || port->y > node_h) {
                  continue;
               }
               if (!port->output && port->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN &&
                   port->name && !g_ascii_strcasecmp(port->name, "PTT")) {
                  has_typed_ptt_input = TRUE;
               }
               /* Both local and server PCM faceplates use full-height
                * strips when enough room exists. Crowded control lanes
                * retain the compact size, without overlapping rows. */
               graph_port_tab_ex(cr, port, n->x, n->y, graph_port_full_height(n, p), n);
            }
            /* Legacy graph-owned PTT input is a real connectable Boolean
             * socket too. Typed-port blocks previously skipped this face
             * control along with their generic PCM pins, hiding PTT. */
            if (n->ptt_input && !has_typed_ptt_input) {
               rr_gtk_graph_port_t port = {
                  .name = "PTT", .signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN,
                  .output = FALSE, .x = 0., .y = node_h - (n->pcm_stats ? 55. : 16.)
               };
               graph_port_tab_node(cr, &port, n);
            }
            continue;
         }

         if (n->title && !strncmp(n->title, "control.", 8)) {
            continue; /* Numeric source has no PCM L/R ports. */
         }
         if (n->stereo_pins) {
            for (unsigned channel = 0; channel < 2; channel++) {
               rr_gtk_graph_pin_t side = channel ? RR_GTK_GRAPH_PIN_RIGHT : RR_GTK_GRAPH_PIN_LEFT;
               double py = pin_y(n, side, FALSE);
               rrui_patch_signal_t type = channel ? RRUI_PATCH_AUDIO_R : RRUI_PATCH_AUDIO_L;
               if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
                  if (n->gain_pins) {
                     graph_pin_backing(cr, n->x, py, type, FALSE, FALSE, n);
                     cairo_set_source_rgb(cr, channel ? .73 : .34, channel ? .48 : .78, channel ? 1. : .93);
                     pin(cr, n->x, py, FALSE, TRUE);
                  } else {
                     rr_gtk_graph_port_t port = {
                        .name = channel ? "R IN" : "L IN", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO, .output = FALSE, .x = 0., .y = py - n->y};
                     graph_port_tab_node(cr, &port, n);
                  }
               }
               if (n->io != RR_GTK_GRAPH_IO_SINK) {
                  if (n->gain_pins) {
                     graph_pin_backing(cr, n->x + RR_GTK_GRAPH_NODE_W, py, type, TRUE, FALSE, n);
                     cairo_set_source_rgb(cr, channel ? .73 : .34, channel ? .48 : .78, channel ? 1. : .93);
                     pin(cr, n->x + RR_GTK_GRAPH_NODE_W, py, FALSE, FALSE);
                  } else {
                     rr_gtk_graph_port_t port = {.name =
                                                    n->title && !strncmp(n->title, "osc.", 4) ? (channel ? "Q OUT" : "I OUT") : (channel ? "R OUT" : "L OUT"),
                                                 .signal = RR_GTK_GRAPH_SIGNAL_AUDIO,
                                                 .output = TRUE,
                                                 .x = RR_GTK_GRAPH_NODE_W,
                                                 .y = py - n->y};
                     graph_port_tab_node(cr, &port, n);
                  }
               }
            }
         } else {
            double py = pin_y(n, RR_GTK_GRAPH_PIN_DEFAULT, FALSE);
            if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
               rr_gtk_graph_port_t port = {.name = "L IN", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO, .output = FALSE, .x = 0., .y = py - n->y};
               graph_port_tab_node(cr, &port, n);
            }
            if (n->io != RR_GTK_GRAPH_IO_SINK) {
               rr_gtk_graph_port_t port = {
                  .name = "L OUT", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO, .output = TRUE, .x = RR_GTK_GRAPH_NODE_W, .y = py - n->y};
               graph_port_tab_node(cr, &port, n);
            }
         }

         if (n->ptt_input) {
            rr_gtk_graph_port_t port = {.name = "PTT", .signal = RR_GTK_GRAPH_SIGNAL_BOOLEAN, .output = FALSE, .x = 0., .y = node_h - 16.};
            graph_port_tab_node(cr, &port, n);
         }

         if (n->bypass_pins) {
            if (n->io != RR_GTK_GRAPH_IO_SOURCE) {
               double y = pin_y(n, RR_GTK_GRAPH_PIN_DEFAULT, TRUE);
               graph_pin_backing(cr, n->x, y, RRUI_PATCH_BYPASS, FALSE, TRUE, n);
               pin(cr, n->x, y, TRUE, TRUE);
            }
            if (n->io != RR_GTK_GRAPH_IO_SINK) {
               double y = pin_y(n, RR_GTK_GRAPH_PIN_DEFAULT, TRUE);
               graph_pin_backing(cr, n->x + RR_GTK_GRAPH_NODE_W, y, RRUI_PATCH_BYPASS, TRUE, TRUE, n);
               pin(cr, n->x + RR_GTK_GRAPH_NODE_W, y, TRUE, FALSE);
            }
            cairo_set_source_rgb(cr, .96, .65, .27);
            graph_cairo_font_size(cr, 8);
            cairo_move_to(cr, n->x + 10, n->y + 102);
            cairo_show_text(cr, "BYPASS");
         }
      }
   }
   if (n_edges) {
      cairo_save(cr);
      graph_highlight_clip_outside_nodes(cr, nodes, n_nodes);
      graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
      cairo_restore(cr);
   }
   /* Both public draw entry points restore socket tips over cable strokes.
    * Foreground composites additionally draw the endpoint markers. */
   graph_redraw_sockets(cr, nodes, n_nodes);
   if (foreground) {
      graph_draw_wire_markers(cr, nodes, n_nodes, edges, n_edges);
   }
}
/* Draw only the requested hops with the same socket/curve code used by
 * normal wires. A separate overlay ensures unselected paths are unchanged. */
/* Highlight only the free cable plane. Exclude actual faceplate shapes,
 * not oversized rectangles: curved/capsule silhouettes and their sockets
 * retain a clean illuminated connection without painting over text/LEDs. */
static void graph_highlight_clip_outside_nodes(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes) {
   double x0, y0, x1, y1;
   cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
   if (!isfinite(x0) || !isfinite(x1) || !isfinite(y0) || !isfinite(y1) || x0 >= x1 || y0 >= y1)
      return;
   cairo_new_path(cr);
   cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
   cairo_rectangle(cr, x0 - 1., y0 - 1., x1 - x0 + 2., y1 - y0 + 2.);
   /* graph_node_body_path resets the current path. Build silhouettes on
    * a scratch context so the destination clip grows linearly instead of
    * repeatedly copying the whole accumulated path for each block. */
   cairo_surface_t *scratch_surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
   cairo_t *scratch = cairo_create(scratch_surface);
   for (guint i = 0; i < n_nodes; i++) {
      const rr_gtk_graph_node_t *n = &nodes[i];
      if (n->hidden || n->ports_only) continue;
      graph_node_body_path(scratch, n);
      cairo_path_t *shape = cairo_copy_path(scratch);
      if (shape) {
         cairo_append_path(cr, shape);
         cairo_path_destroy(shape);
      }
   }
   cairo_destroy(scratch);
   cairo_surface_destroy(scratch_surface);
   cairo_clip(cr);
   cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
}
void rr_gtk_graph_draw_highlight(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges) {
   if (!cr || !nodes || !edges || !n_edges) {
      return;
   }
   cairo_save(cr);
   /* The halo is painted first, with a thicker, translucent stroke.
    * Repainting just the selected cable cores in their original colors
    * avoids obscuring audio/channel/CAT/PTT/COS signal identity. */
   cairo_save(cr);
   graph_highlight_clip_outside_nodes(cr, nodes, n_nodes);
   graph_highlight_paint = TRUE;
   graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   graph_highlight_paint = FALSE;
   graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   cairo_restore(cr);
   graph_redraw_sockets(cr, nodes, n_nodes);
   graph_draw_wire_markers(cr, nodes, n_nodes, edges, n_edges);
   cairo_restore(cr);
}
/* Keep original edge indices during the highlighted rerender: otherwise
 * destination lane numbering changes and smart-routed wire paths shift. */
void rr_gtk_graph_draw_highlight_indices(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes,
                                         const rr_gtk_graph_edge_t *edges, guint n_edges,
                                         const guint *indices, guint n_indices) {
   if (!cr || !nodes || !edges || !indices || !n_indices || !n_edges) return;
   gboolean *mask = g_new0(gboolean, n_edges);
   for (guint i = 0; i < n_indices; i++)
      if (indices[i] < n_edges) mask[indices[i]] = TRUE;
   cairo_save(cr);
   cairo_save(cr);
   graph_highlight_clip_outside_nodes(cr, nodes, n_nodes);
   graph_highlight_edge_mask = mask;
   graph_highlight_paint = TRUE;
   graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   graph_highlight_paint = FALSE;
   graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   cairo_restore(cr);
   graph_redraw_sockets(cr, nodes, n_nodes);
   graph_draw_wire_markers(cr, nodes, n_nodes, edges, n_edges);
   graph_highlight_edge_mask = NULL;
   cairo_restore(cr);
   g_free(mask);
}
void rr_gtk_graph_draw(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges) {
   graph_draw_internal(cr, nodes, n_nodes, edges, n_edges, FALSE);
}
void rr_gtk_graph_draw_wire_shadow_layer(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes,
                                         const rr_gtk_graph_edge_t *edges, guint n_edges) {
   if (!cr || !nodes || !edges || !n_edges || !graph_shadows_enabled) {
      return;
   }
   cairo_save(cr);
   graph_shadow_paint = TRUE;
   graph_draw_edges(cr, nodes, n_nodes, edges, n_edges);
   graph_shadow_paint = FALSE;
   cairo_restore(cr);
}
void rr_gtk_graph_draw_shadow_layer(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes,
                                    const rr_gtk_graph_edge_t *edges, guint n_edges) {
   if (!cr || (!nodes && n_nodes) || (!edges && n_edges)) {
      return;
   }
   graph_draw_shadows(cr, nodes, n_nodes, edges, n_edges);
}
void rr_gtk_graph_draw_cables(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint count, const rr_gtk_graph_edge_t *edges, guint edge_count) {
   if (!cr || !nodes || !edges) {
      return;
   }
   graph_draw_edges(cr, nodes, count, edges, edge_count);
   graph_draw_wire_markers(cr, nodes, count, edges, edge_count);
}
void rr_gtk_graph_draw_foreground(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges) {
   graph_draw_internal(cr, nodes, n_nodes, edges, n_edges, TRUE);
}

void rr_gtk_graph_draw_foreground_observe(cairo_t *cr, const rr_gtk_graph_node_t *nodes,
   guint count, const rr_gtk_graph_edge_t *edges, guint edge_count,
   rr_gtk_graph_wire_path_fn observe, gpointer user) {
   rr_gtk_graph_wire_path_fn previous = graph_wire_observe;
   gpointer previous_user = graph_wire_observe_user;
   graph_wire_observe = observe;
   graph_wire_observe_user = user;
   rr_gtk_graph_draw_foreground(cr, nodes, count, edges, edge_count);
   graph_wire_observe = previous;
   graph_wire_observe_user = previous_user;
}
void rr_gtk_graph_draw_cables_observe(cairo_t *cr, const rr_gtk_graph_node_t *nodes,
   guint count, const rr_gtk_graph_edge_t *edges, guint edge_count,
   rr_gtk_graph_wire_path_fn observe, gpointer user) {
   rr_gtk_graph_wire_path_fn previous = graph_wire_observe;
   gpointer previous_user = graph_wire_observe_user;
   graph_wire_observe = observe;
   graph_wire_observe_user = user;
   rr_gtk_graph_draw_cables(cr, nodes, count, edges, edge_count);
   graph_wire_observe = previous;
   graph_wire_observe_user = previous_user;
}
typedef struct {
   const gboolean *eligible;
   double x, y, distance;
   gint index;
} graph_wire_picker_t;
static void graph_wire_pick_path(guint index, cairo_t *cr, gpointer user) {
   graph_wire_picker_t *pick = user;
   if (pick->eligible && !pick->eligible[index]) {
      return;
   }
   cairo_path_t *path = cairo_copy_path_flat(cr);
   const double d = rr_gtk_graph_wire_path_distance(path, pick->x, pick->y);
   cairo_path_destroy(path);
   if (d < pick->distance) {
      pick->distance = d;
      pick->index = (gint)index;
   }
}
gint rr_gtk_graph_pick_wire(const rr_gtk_graph_node_t *nodes, guint count,
   const rr_gtk_graph_edge_t *edges, guint edge_count, const gboolean *eligible,
   double x, double y, double tolerance) {
   if (!nodes || !edges || !edge_count || tolerance <= 0.) {
      return -1;
   }
   graph_wire_picker_t pick = {.eligible = eligible, .x = x, .y = y,
      .distance = tolerance, .index = -1};
   cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
   cairo_t *cr = cairo_create(surface);
   rr_gtk_graph_wire_path_fn previous = graph_wire_observe;
   gpointer previous_user = graph_wire_observe_user;
   graph_wire_observe = graph_wire_pick_path;
   graph_wire_observe_user = &pick;
   graph_draw_edges(cr, nodes, count, edges, edge_count);
   graph_wire_observe = previous;
   graph_wire_observe_user = previous_user;
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return pick.index;
}

/* One deterministic graph arranger for the client and server patchbays.
 * Edges set horizontal flow, and disconnected pipelines occupy separate
 * vertical bands. Do not co-locate 240x168 blocks or squeeze out wire aisles.
 * Cycles are left at the nearest reachable layer (Kahn fallback). */
void rr_gtk_graph_auto_layout(rr_gtk_graph_node_t *nodes, guint count, const rr_gtk_graph_edge_t *edges, guint edge_count, double column_gap, double row_gap) {
   if (!nodes || !count) {
      return;
   }
   const double sx = RR_GTK_GRAPH_NODE_W + MAX(90., column_gap);
   double tallest = RR_GTK_GRAPH_NODE_H;
   for (guint i = 0; i < count; i++) {
      if (!nodes[i].hidden)
         tallest = MAX(tallest, rr_gtk_graph_node_height(&nodes[i]));
   }
   const double sy = tallest + MAX(76., row_gap);
   guint *parent = g_new(guint, count);
   guint *degree = g_new0(guint, count);
   guint *level = g_new0(guint, count);
   guint *queue = g_new(guint, count);
   gboolean *visited = g_new0(gboolean, count);
   guint *rank = g_new0(guint, count);
   for (guint i = 0; i < count; i++) {
      parent[i] = i;
   }
   /* Component membership ignores link direction; hidden legacy rig
    * hardware does not introduce invisible obstacles. */
   for (guint e = 0; edges && e < edge_count; e++) {
      guint a = edges[e].from, b = edges[e].to;
      if (a >= count || b >= count || a == b || nodes[a].hidden || nodes[b].hidden) {
         continue;
      }
      while (parent[a] != a) {
         a = parent[a] = parent[parent[a]];
      }
      while (parent[b] != b) {
         b = parent[b] = parent[parent[b]];
      }
      if (a != b) {
         parent[b] = a;
      }
      degree[edges[e].to]++;
   }
   /* Longest path through acyclic parts, choosing the first available
    * layer for any cycles instead of looping forever on feedback links. */
   guint head = 0, tail = 0;
   for (guint i = 0; i < count; i++) {
      if (!nodes[i].hidden && !degree[i]) {
         queue[tail++] = i;
      }
   }
   while (head < tail) {
      guint from = queue[head++];
      if (visited[from]) {
         continue;
      }
      visited[from] = TRUE;
      for (guint e = 0; edges && e < edge_count; e++) {
         if (edges[e].from != from || edges[e].to >= count || nodes[edges[e].to].hidden) {
            continue;
         }
         guint to = edges[e].to;
         level[to] = MAX(level[to], level[from] + 1);
         if (degree[to] && !--degree[to]) {
            queue[tail++] = to;
         }
      }
   }
   /* Remaining strongly connected nodes use stable insertion order.
    * Their connections are still drawn; they cannot inflate depth. */
   for (guint i = 0; i < count; i++) {
      if (!nodes[i].hidden && !visited[i]) {
         level[i] = 0;
         visited[i] = TRUE;
      }
   }
   double next_y = 38.;
   for (guint seed = 0; seed < count; seed++) {
      if (nodes[seed].hidden) {
         continue;
      }
      guint root = seed;
      while (parent[root] != root) {
         root = parent[root] = parent[parent[root]];
      }
      if (root != seed) {
         continue;
      }
      guint max_level = 0;
      for (guint i = 0; i < count; i++) {
         if (nodes[i].hidden) {
            continue;
         }
         guint r = i;
         while (parent[r] != r) {
            r = parent[r] = parent[parent[r]];
         }
         if (r == seed) {
            max_level = MAX(max_level, MIN(level[i], count - 1));
         }
      }
      memset(rank, 0, sizeof(*rank) * count);
      guint max_rows = 0;
      for (guint i = 0; i < count; i++) {
         if (nodes[i].hidden) {
            continue;
         }
         guint r = i;
         while (parent[r] != r) {
            r = parent[r] = parent[parent[r]];
         }
         if (r != seed) {
            continue;
         }
         const guint layer = MIN(level[i], count - 1);
         const guint row = rank[layer]++;
         nodes[i].x = 38. + layer * sx;
         nodes[i].y = next_y + row * sy;
         max_rows = MAX(max_rows, row + 1);
      }
      next_y += MAX(1u, max_rows) * sy + MAX(85., row_gap);
   }
   g_free(parent);
   g_free(degree);
   g_free(level);
   g_free(queue);
   g_free(visited);
   g_free(rank);
}

/* Geometric shove, without touching graph wiring or persistent positions.
 * Candidate boxes are private until all collisions and bounds are solved.
 * Propagation is directional: only unselected neighbors move. */
gboolean rr_gtk_graph_shove(rr_gtk_graph_shove_box_t *boxes, guint count,
                            double dx, double dy, double gap,
                            double limit_x, double limit_y) {
   if (!boxes || !count || count > 4096) return FALSE;
   rrui_patch_box_t *copy = g_new(rrui_patch_box_t, count);
   for (guint i = 0; i < count; i++) {
      copy[i] = (rrui_patch_box_t) {
         .x = boxes[i].x, .y = boxes[i].y,
         .w = boxes[i].w, .h = boxes[i].h,
         .selected = boxes[i].selected, .hidden = boxes[i].hidden
      };
   }
   const gboolean ok = rrui_patch_shove(copy, count, dx, dy, gap,
                                        limit_x, limit_y);
   if (ok) {
      for (guint i = 0; i < count; i++) {
         boxes[i].x = copy[i].x;
         boxes[i].y = copy[i].y;
      }
   }
   g_free(copy);
   return ok;
}

#endif /* RRUI_GTK_PATCHBAY_RENDER_IMPL_H */
