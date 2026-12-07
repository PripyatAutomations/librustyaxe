/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_OWNER_H
#define RRUI_GTK_PATCHBAY_OWNER_H
/* Visual-only ownership group. No graph edges, device ownership, movement
 * constraints, authorization or persistence are implied by the frame. */
#include <librustyui/gtk.patchbay.render.h>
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
   const double w=MIN(frame->width-12.,MAX(125.,frame->width*.43));
   return w>0. && x>=frame->x+6. && x<=frame->x+6.+w &&
          y>=frame->y+6. && y<=frame->y+32.;
}
static inline GdkRGBA rrui_gtk_patch_owner_accent(const char *stable_id) {
   (void)stable_id;
   /* Rig ownership uses a consistent green, never the inactive-block red.
    * UUIDs still identify ownership but do not change its visual meaning. */
   return (GdkRGBA){.red=.22,.green=.66,.blue=.36,.alpha=1.};
}
static inline void rrui_gtk_patch_owner_draw(cairo_t *cr,
   const rrui_gtk_patch_owner_frame_t *frame, const char *stable_id,
   const char *label, gboolean selected, gboolean header) {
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
      const double w=MIN(frame->width-12.,MAX(125.,frame->width*.43));
      if (w>0.) {
         cairo_rectangle(cr,frame->x+6.,frame->y+6.,w,26.);
         cairo_set_source_rgba(cr,accent.red*.58,accent.green*.58,accent.blue*.58,
                               selected?.96:.86);
         cairo_fill(cr);
         PangoLayout *layout=pango_cairo_create_layout(cr);
         PangoFontDescription *font=pango_font_description_from_string("Sans Bold 11");
         pango_layout_set_font_description(layout,font);
         pango_layout_set_width(layout,(int)MAX(1.,w-16.)*PANGO_SCALE);
         pango_layout_set_ellipsize(layout,PANGO_ELLIPSIZE_END);
         pango_layout_set_single_paragraph_mode(layout,TRUE);
         pango_layout_set_text(layout,label && *label?label:"Rig",-1);
         cairo_set_source_rgba(cr,.98,1.,.97,.98);
         cairo_move_to(cr,frame->x+14.,frame->y+9.);
         pango_cairo_show_layout(cr,layout);
         pango_font_description_free(font);
         g_object_unref(layout);
      }
   }
   cairo_restore(cr);
}
#endif
