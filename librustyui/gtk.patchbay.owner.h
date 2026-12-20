/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_OWNER_H
#define RRUI_GTK_PATCHBAY_OWNER_H
/* Visual-only ownership group. No graph edges, device ownership, movement
 * constraints, authorization or persistence are implied by the frame. */
#include <librustyui/gtk.patchbay.render.h>
#include <librustyui/gtk.patchbay.page.h>
#include <pango/pangocairo.h>
#include <math.h>
typedef struct {
   double x, y, width, height;
} rrui_gtk_patch_owner_frame_t;
/* Partition an owner's visible nodes into spatially connected islands.
 * Different islands retain the same owner accent. No graph links are made.
 * 48 logical pixels of clearance merges frames naturally when repositioned. */
static inline void rrui_gtk_patch_owner_components(
   const rr_gtk_graph_node_t *nodes, const guint *owners, guint count,
   guint *components, double clearance) {
   if (!nodes || !owners || !components) return;
   for (guint i = 0; i < count; i++)
      components[i] = owners[i] && !nodes[i].hidden ? i + 1 : 0;
   gboolean changed;
   do {
      changed = FALSE;
      for (guint i = 0; i < count; i++) {
         if (!components[i]) continue;
         const rr_gtk_graph_node_t *a = &nodes[i];
         const double ah = rr_gtk_graph_node_height(a);
         for (guint j = i + 1; j < count; j++) {
            if (!components[j] || owners[i] != owners[j]) continue;
            const rr_gtk_graph_node_t *b = &nodes[j];
            const double bh = rr_gtk_graph_node_height(b);
            if (a->x > b->x + RR_GTK_GRAPH_NODE_W + clearance ||
                b->x > a->x + RR_GTK_GRAPH_NODE_W + clearance ||
                a->y > b->y + bh + clearance ||
                b->y > a->y + ah + clearance) continue;
            guint root = MIN(components[i], components[j]);
            if (components[i] != root || components[j] != root) {
               components[i] = components[j] = root;
               changed = TRUE;
            }
         }
      }
   } while (changed);
}
static inline gboolean rrui_gtk_patch_owner_bounds(
   const rr_gtk_graph_node_t *nodes, guint count, rrui_gtk_patch_owner_frame_t *out) {
   if (!nodes || !out || !count) return FALSE;
   double left=G_MAXDOUBLE, top=G_MAXDOUBLE, right=-G_MAXDOUBLE, bottom=-G_MAXDOUBLE;
   for (guint i=0; i<count; ++i) {
      const rr_gtk_graph_node_t *n=&nodes[i];
      if (n->hidden) continue;
      left=MIN(left,n->x); top=MIN(top,n->y);
      right=MAX(right,n->x+RR_GTK_GRAPH_NODE_W);
      bottom=MAX(bottom,n->y+rr_gtk_graph_node_height(n));
   }
   if (right<left || bottom<top) return FALSE;
   out->x=MAX(0.,left-22.);
   out->y=MAX(0.,top-38.);
   out->width=right+22.-out->x;
   out->height=bottom+22.-out->y;
   return TRUE;
}
/* Bounds for one spatial island of an owner. This leaves distant cards
 * outside the group box instead of stretching a frame across the canvas. */
static inline gboolean rrui_gtk_patch_owner_component_bounds(
   const rr_gtk_graph_node_t *nodes, const guint *components, guint count,
   guint component, rrui_gtk_patch_owner_frame_t *out) {
   if (!nodes || !components || !out || !component) return FALSE;
   double left=G_MAXDOUBLE, top=G_MAXDOUBLE, right=-G_MAXDOUBLE, bottom=-G_MAXDOUBLE;
   for (guint i=0;i<count;i++) {
      if (components[i]!=component || nodes[i].hidden) continue;
      left=MIN(left,nodes[i].x);
      top=MIN(top,nodes[i].y);
      right=MAX(right,nodes[i].x+RR_GTK_GRAPH_NODE_W);
      bottom=MAX(bottom,nodes[i].y+rr_gtk_graph_node_height(&nodes[i]));
   }
   if (right<left || bottom<top) return FALSE;
   out->x=MAX(0.,left-22.);
   out->y=MAX(0.,top-38.);
   out->width=right+22.-out->x;
   out->height=bottom+22.-out->y;
   return TRUE;
}
static inline gboolean rrui_gtk_patch_owner_header_hit(
   const rrui_gtk_patch_owner_frame_t *frame, double x, double y) {
   if (!frame) return FALSE;
   const double w=MAX(0.,frame->width-12.);
   return w>0. && x>=frame->x+6. && x<=frame->x+6.+w &&
          y>=frame->y+3. && y<=frame->y+38.;
}
/* Used only after the caller has checked that no faceplate/port was hit.
 * The green region, including the border and title, belongs to the group. */
static inline gboolean rrui_gtk_patch_owner_background_hit(
   const rrui_gtk_patch_owner_frame_t *frame, double x, double y) {
   return frame && x>=frame->x && y>=frame->y &&
          x<=frame->x+frame->width && y<=frame->y+frame->height;
}
/* A generous hit area on the green outline; avoid stealing double-clicks
 * on ordinary wires and empty space inside the grouping rectangle. */
static inline gboolean rrui_gtk_patch_owner_border_hit(
   const rrui_gtk_patch_owner_frame_t *frame, double x, double y) {
   if (!rrui_gtk_patch_owner_background_hit(frame,x,y)) return FALSE;
   const double dx=MIN(x-frame->x,frame->x+frame->width-x);
   const double dy=MIN(y-frame->y,frame->y+frame->height-y);
   return rrui_gtk_patch_owner_header_hit(frame,x,y) || dx<=10. || dy<=10.;
}
typedef struct {
   char *name, *label, *description;
} rrui_gtk_patch_owner_properties_t;
static inline void rrui_gtk_patch_owner_properties_clear(
   rrui_gtk_patch_owner_properties_t *value) {
   if (!value) return;
   g_clear_pointer(&value->name,g_free);
   g_clear_pointer(&value->label,g_free);
   g_clear_pointer(&value->description,g_free);
}
/* Reusable GTK editor. Hosts normalize/validate script names and persist
 * values; this adapter changes no graph edges or owner identities. */
static inline gboolean rrui_gtk_patch_owner_properties_dialog(
   GtkWidget *owner, const char *name, const char *label,
   const char *description, rrui_gtk_patch_owner_properties_t *out) {
   if (!out) return FALSE;
   *out=(rrui_gtk_patch_owner_properties_t){0};
   GtkWidget *top=GTK_IS_WIDGET(owner)?gtk_widget_get_toplevel(owner):NULL;
   GtkWidget *dialog=gtk_dialog_new_with_buttons(
      "Rig Group Properties",GTK_IS_WINDOW(top)?GTK_WINDOW(top):NULL,
      GTK_DIALOG_MODAL|GTK_DIALOG_DESTROY_WITH_PARENT,
      "_Cancel",GTK_RESPONSE_CANCEL,"_Save",GTK_RESPONSE_ACCEPT,NULL);
   GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,7);
   gtk_container_set_border_width(GTK_CONTAINER(box),12);
   GtkWidget *entry=gtk_entry_new(), *title=gtk_entry_new();
   gtk_entry_set_max_length(GTK_ENTRY(entry),63);
   gtk_entry_set_max_length(GTK_ENTRY(title),255);
   gtk_entry_set_text(GTK_ENTRY(entry),name?name:"");
   gtk_entry_set_text(GTK_ENTRY(title),label?label:"");
   gtk_box_pack_start(GTK_BOX(box),gtk_label_new("Script name"),FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),entry,FALSE,FALSE,0);
   GtkWidget *hint=gtk_label_new(
      "Normalized to lowercase letters, digits and underscores (no dots).");
   gtk_label_set_xalign(GTK_LABEL(hint),0.);
   gtk_box_pack_start(GTK_BOX(box),hint,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),gtk_label_new("Display label"),FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),title,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),gtk_label_new("Description (shown under label)"),FALSE,FALSE,0);
   GtkWidget *scroll=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                  GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_widget_set_size_request(scroll,420,90);
   GtkWidget *memo=gtk_text_view_new();
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(memo),GTK_WRAP_WORD_CHAR);
   gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(memo)),
                            description?description:"",-1);
   gtk_container_add(GTK_CONTAINER(scroll),memo);
   gtk_box_pack_start(GTK_BOX(box),scroll,FALSE,FALSE,0);
   gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))),box);
   gtk_widget_show_all(gtk_dialog_get_content_area(GTK_DIALOG(dialog)));
   gboolean saved=rrui_gtk_patch_dialog_run(GTK_DIALOG(dialog),owner)==GTK_RESPONSE_ACCEPT;
   if (saved) {
      out->name=g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
      out->label=g_strdup(gtk_entry_get_text(GTK_ENTRY(title)));
      GtkTextIter start,end;
      GtkTextBuffer *buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(memo));
      gtk_text_buffer_get_bounds(buffer,&start,&end);
      out->description=gtk_text_buffer_get_text(buffer,&start,&end,FALSE);
   }
   gtk_widget_destroy(dialog);
   return saved;
}
static inline GdkRGBA rrui_gtk_patch_owner_accent(const char *stable_id) {
   (void)stable_id;
   /* Rig ownership uses a consistent green, never the inactive-block red.
    * UUIDs still identify ownership but do not change its visual meaning. */
   return (GdkRGBA){.red=.22,.green=.66,.blue=.36,.alpha=1.};
}
static inline void rrui_gtk_patch_owner_draw_detail(cairo_t *cr,
   const rrui_gtk_patch_owner_frame_t *frame, const char *stable_id,
   const char *label, const char *description,
   gboolean selected, gboolean header) {
   if (!cr || !frame || frame->width<=0. || frame->height<=0.) return;
   GdkRGBA accent=rrui_gtk_patch_owner_accent(stable_id);
   cairo_save(cr);
   if (!header) {
      cairo_new_path(cr);
      cairo_rectangle(cr,frame->x,frame->y,frame->width,frame->height);
      cairo_set_source_rgba(cr,accent.red,accent.green,accent.blue,selected?.092:.037);
      cairo_fill_preserve(cr);
      const double dashes[]={7.,6.};
      cairo_set_dash(cr,dashes,2,0.);
      cairo_set_source_rgba(cr,accent.red,accent.green,accent.blue,selected?.85:.43);
      cairo_set_line_width(cr,selected?1.8:1.2);
      cairo_stroke(cr);
   } else {
      /* An inset title strip belongs to the group box, not a rig node.
       * Keep it entirely inside the top edge and above member faceplates. */
      const double w=MAX(0.,frame->width-12.);
      if (w>0.) {
         cairo_rectangle(cr,frame->x+6.,frame->y+3.,w,34.);
         cairo_set_source_rgba(cr,accent.red*.58,accent.green*.58,accent.blue*.58,
                               selected?.96:.86);
         cairo_fill(cr);
         PangoLayout *layout=pango_cairo_create_layout(cr);
         PangoFontDescription *font=pango_font_description_from_string("Sans Bold 10");
         pango_layout_set_font_description(layout,font);
         pango_layout_set_width(layout,(int)MAX(1.,w-16.)*PANGO_SCALE);
         pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
         pango_layout_set_single_paragraph_mode(layout,TRUE);
         pango_layout_set_text(layout,label && *label?label:"Rig",-1);
         cairo_set_source_rgba(cr,.98,1.,.97,.98);
         cairo_move_to(cr,frame->x+14.,frame->y+3.);
         pango_cairo_show_layout(cr,layout);
         if (description && *description) {
            pango_font_description_set_weight(font,PANGO_WEIGHT_NORMAL);
            pango_font_description_set_size(font,8*PANGO_SCALE);
            pango_layout_set_font_description(layout,font);
            pango_layout_set_text(layout,description,-1);
            pango_layout_set_width(layout,(int)MAX(1.,w-16.)*PANGO_SCALE);
            pango_layout_set_height(layout,-1); /* one visible summary line */
            pango_layout_set_single_paragraph_mode(layout,FALSE);
            pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
            cairo_set_source_rgba(cr,.93,.98,.94,.94);
            cairo_move_to(cr,frame->x+14.,frame->y+20.);
            pango_cairo_show_layout(cr,layout);
         }
         pango_font_description_free(font);
         g_object_unref(layout);
      }
   }
   cairo_restore(cr);
}
/* Backwards-compatible single-line API for other librustyui users. */
static inline void rrui_gtk_patch_owner_draw(cairo_t *cr,
   const rrui_gtk_patch_owner_frame_t *frame, const char *stable_id,
   const char *label, gboolean selected, gboolean header) {
   rrui_gtk_patch_owner_draw_detail(cr,frame,stable_id,label,NULL,selected,header);
}
#endif
