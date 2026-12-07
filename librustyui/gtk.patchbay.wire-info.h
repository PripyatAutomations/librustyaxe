/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_WIRE_INFO_H
#define RRUI_GTK_PATCHBAY_WIRE_INFO_H
/* Presentation-only hover details for embedders. Endpoint names and type
 * come from the host graph, never from guessed visual coordinates. */
#include <gtk/gtk.h>
#include <pango/pango.h>
static inline const char *rrui_gtk_wire_type(unsigned type) {
   switch (type) {
   case 1: return "BOOL";
   case 2: return "NUMBER";
   case 3: return "AUDIO";
   case 4: return "SERIAL";
   case 5: return "SPECTRUM";
   case 6: return "TEXT";
   case 7: return "IQ";
   default: return "SIGNAL";
   }
}
static inline void rrui_gtk_wire_line(GString *text, unsigned pin,
                                       const char *type,
                                       const char *a, const char *z) {
   if (!text) return;
   g_string_append_printf(text, "%2u  %-9s  %s  /  %s\n", pin,
                          type ? type : "SIGNAL",
                          a && *a ? a : "(unconnected)",
                          z && *z ? z : "(unconnected)");
}
static inline void rrui_gtk_wire_tooltip(GtkTooltip *tooltip, const char *details) {
   if (!tooltip || !details) return;
   GtkWidget *label = gtk_label_new(details);
   gtk_label_set_xalign(GTK_LABEL(label), 0.);
   gtk_label_set_selectable(GTK_LABEL(label), FALSE);
   PangoAttrList *attrs = pango_attr_list_new();
   PangoAttribute *mono = pango_attr_family_new("monospace");
   mono->start_index = 0;
   mono->end_index = G_MAXUINT;
   pango_attr_list_insert(attrs, mono);
   gtk_label_set_attributes(GTK_LABEL(label), attrs);
   pango_attr_list_unref(attrs);
   gtk_widget_show(label);
   gtk_tooltip_set_custom(tooltip, label);
}
#endif
