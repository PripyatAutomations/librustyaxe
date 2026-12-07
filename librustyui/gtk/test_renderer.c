/* SPDX-License-Identifier: GPL-2.0-only */
/* Compile this as a standalone TU with GTK3 headers but no RustyRig headers.
 * A separate GTK program should be able to use exactly this API. */
#include <librustyui/gtk.patchbay.render-impl.h>
#include <rustyscript/signal.gate.h>
_Static_assert((int)RRUI_GTK_PORT_ROLE_COS == (int)RR_SIGNAL_ROLE_COS,
               "COS role ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_BOOL == (int)RR_SIGNAL_BOOL,
               "boolean pin ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_NUMBER == (int)RR_SIGNAL_NUMBER,
               "numeric pin ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_PCM == (int)RR_SIGNAL_PCM,
               "PCM trunk ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_IQ == (int)RR_SIGNAL_IQ,
               "IQ trunk ABI diverged from typed signal schema");

int main(void) {
   rr_gtk_graph_set_appearance("hybrid", "subtle");
   rr_gtk_graph_set_wire_sag(25.);
   rr_gtk_graph_node_t node = {
      .x = 12., .y = 20., .title = "Reusable block",
      .shape = RR_GTK_GRAPH_SHAPE_RECT
   };
   cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *cr = cairo_create(surface);
   rr_gtk_graph_draw(cr, &node, 1, NULL, 0);
   rr_gtk_graph_hit_t hit = {0};
   gboolean selected = rr_gtk_graph_hit(&node, 1, 120., 90., 8., &hit);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return selected ? 0 : 1;
}
