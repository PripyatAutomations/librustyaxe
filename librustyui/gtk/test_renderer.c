/* SPDX-License-Identifier: MIT */
/* Compile this as a standalone TU with GTK3 headers but no RustyRig headers.
 * A separate GTK program should be able to use exactly this API. */
#include <librustyui/gtk.patchbay.render-impl.h>
#include <librustyui/gtk.patchbay.owner.h>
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
   /* Plug-in ports use the same rules as built-in block ports.
    * Generic controls cannot silently drive PTT or convert numeric data. */
   rr_gtk_graph_port_t number_out = {.name="VALUE", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER, .output=TRUE};
   rr_gtk_graph_port_t number_in = {.name="REDUCE dB", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER};
   rr_gtk_graph_port_t bool_in = {.name="ENABLE", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN};
   rr_gtk_graph_port_t ptt_in = {.name="PTT", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN, .role=RRUI_GTK_PORT_ROLE_PTT};
   rr_gtk_graph_port_t bool_out = {.name="ACTIVE", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN, .output=TRUE};
   if (!rr_gtk_graph_ports_compatible(&number_out, &number_in) ||
       rr_gtk_graph_ports_compatible(&number_out, &bool_in) ||
       rr_gtk_graph_ports_compatible(&bool_out, &ptt_in))
      return 8;
   number_in.disabled=TRUE;
   if (rr_gtk_graph_ports_compatible(&number_out,&number_in)) return 9;
   rr_gtk_graph_set_appearance("hybrid", "subtle");
   rr_gtk_graph_set_wire_sag(25.);
   rr_gtk_graph_set_shadows(2., 12., 2.5, 10.);
   rr_gtk_graph_set_shadows_enabled(FALSE);
   if (rr_gtk_graph_shadows_enabled()) return 4;
   double bs = 0., bo = 0., ws = 0., wo = 0.;
   rr_gtk_graph_get_shadows(&bs, &bo, &ws, &wo);
   if (bs != 2. || bo != 12. || ws != 2.5 || wo != 10.) return 5;
   rr_gtk_graph_set_shadows_enabled(TRUE);
   if (!rr_gtk_graph_shadows_enabled()) return 6;
   rr_gtk_graph_get_shadows(&bs, &bo, &ws, &wo);
   if (bs != 2. || bo != 12. || ws != 2.5 || wo != 10.) return 7;
   guint notch_count = 0;
   const rr_gtk_graph_port_t *notch = rr_gtk_graph_utility_ports('F', &notch_count);
   if (!notch || notch_count != 5 ||
       notch[0].x != 0. || notch[1].x != 0. || notch[2].x != 0. ||
       notch[3].x != RR_GTK_GRAPH_NODE_W ||
       notch[4].x != RR_GTK_GRAPH_NODE_W)
      return 2;
   rr_gtk_graph_node_t notch_node = {
      .x = 12., .y = 20., .title = "Beep Buster\\n-30 dB · IDLE",
      .subtitle = "proc.utility.3", .shape = RR_GTK_GRAPH_SHAPE_RECT,
      .notch_status = TRUE, .ports = notch, .port_count = notch_count
   };
   rr_gtk_graph_node_t node = {
      .x = 12., .y = 20., .title = "Reusable block",
      .shape = RR_GTK_GRAPH_SHAPE_RECT,
      .pcm_stats = TRUE, .pcm_stats_known = TRUE,
      .pcm_queue_ms = 40, .pcm_dropped_frames = 2, .pcm_underruns = 1,
      .pcm_queue_range_known = TRUE, .pcm_queue_min_ms = 20, .pcm_queue_max_ms = 100
   };
   rr_gtk_graph_port_t measured_port = {
      .name = "AUDIO IN", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO,
      .x = 0., .y = 150.
   };
   node.ports = &measured_port;
   node.port_count = 1;
   if(graph_port_full_height(&node,0)) return 13;
   measured_port.gain_slider=TRUE;
   if(!graph_port_full_height(&node,0)) return 14;
   rr_gtk_graph_port_t spaced[]={
      {.output=FALSE},{.output=FALSE},{.output=TRUE},
      {.output=FALSE},{.output=TRUE}};
   rr_gtk_graph_ports_space_evenly(spaced,G_N_ELEMENTS(spaced),75.,32.);
   if(spaced[0].y!=75. || spaced[1].y!=107. ||
      spaced[2].y!=75. || spaced[3].y!=139. ||
      spaced[4].y!=107.) return 15;
   rr_gtk_graph_node_t compact = node;
   compact.pcm_stats = FALSE;
   if (rr_gtk_graph_node_height(&node) < rr_gtk_graph_node_height(&compact) + 30.)
      return 11;
   notch_node.pcm_stats = TRUE;
   if (rr_gtk_graph_node_height(&notch_node) < rr_gtk_graph_status_panel_y(&notch_node) + 100.)
      return 12;
   cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *cr = cairo_create(surface);
   rr_gtk_graph_draw(cr, &node, 1, NULL, 0);
   rr_gtk_graph_draw(cr, &notch_node, 1, NULL, 0);
   /* Full-width headers remain selectable to the right of the label.
    * The header lives in the reserved strip above the rig's blocks. */
   rrui_gtk_patch_owner_frame_t group = {.x=4., .y=4., .width=290., .height=250.};
   if (!rrui_gtk_patch_owner_header_hit(&group, 280., 14.) ||
       rrui_gtk_patch_owner_header_hit(&group, 298., 14.))
      return 10;
   rrui_gtk_patch_owner_draw_detail(cr, &group, "rig0", "Rig Zero",
                                     "Full width group heading", FALSE, TRUE);

   /* Both normal and vertical patchbays use the same translucent red
    * background behind an inactive block. It is not drawn for live ones.
    * Sample outside the faceplate, inside the 10px backplate region. */
   cairo_surface_t *inactive = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *inactive_cr = cairo_create(inactive);
   rr_gtk_graph_node_t stopped = node;
   stopped.stale = TRUE;
   rr_gtk_graph_draw(inactive_cr, &stopped, 1, NULL, 0);
   cairo_surface_flush(inactive);
   const unsigned char *pixels = cairo_image_surface_get_data(inactive);
   const int stride = cairo_image_surface_get_stride(inactive);
   const unsigned char backplate_alpha = pixels[58 * stride + 6 * 4 + 3];
   cairo_destroy(inactive_cr);
   cairo_surface_destroy(inactive);
   if (!backplate_alpha) return 3;
   rr_gtk_graph_hit_t hit = {0};
   gboolean selected = rr_gtk_graph_hit(&node, 1, 120., 90., 8., &hit);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return selected ? 0 : 1;
}
