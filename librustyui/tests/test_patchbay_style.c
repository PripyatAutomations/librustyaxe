/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.style.h>
#include <librustyui/patchbay.legend.h>
#include <librustyui/patchbay.menu.h>
#include <assert.h>
#include <string.h>
#include <math.h>
int main(void) {
   /* Shared inactive filter applies identically in local and remote views. */
   assert(rrui_patch_block_visible(true, true, false));
   assert(rrui_patch_block_visible(true, false, true));
   assert(rrui_patch_block_visible(false, false, false));
   assert(!rrui_patch_block_visible(false, true, false));
   assert(!rrui_patch_block_visible(false, false, true));
   assert(!strcmp(RRUI_PATCH_SHOW_INACTIVE_LABEL, "Show inactive blocks?"));

   assert(!rrui_patch_auto_highlight(false, 1));
   assert(!rrui_patch_auto_highlight(true, 0));
   assert(rrui_patch_auto_highlight(true, 1));
   assert(!rrui_patch_auto_highlight(true, 2));
   rrui_patch_menu_state_t policy = {.selected_blocks = 1, .adjacent_links = 2, .editable = true, .all_clonable = false, .autorouter_available = false};
   assert(rrui_patch_menu_enabled(RRUI_PATCH_WIRE_HIGHLIGHT, policy));
   assert(rrui_patch_menu_enabled(RRUI_PATCH_WIRE_DISCONNECT_ALL, policy));
   assert(!rrui_patch_menu_enabled(RRUI_PATCH_WIRE_AUTOCONNECT, policy));
   assert(!rrui_patch_menu_enabled(RRUI_PATCH_DUPLICATE_BLOCK, policy));
   policy.editable = false;
   assert(rrui_patch_menu_enabled(RRUI_PATCH_WIRE_HIGHLIGHT, policy));
   assert(!rrui_patch_menu_enabled(RRUI_PATCH_WIRE_DISCONNECT_ALL, policy));
   rrui_patch_rect_t in = rrui_patch_io_band(10., 20., 160., 112., false);
   rrui_patch_rect_t out = rrui_patch_io_band(10., 20., 160., 112., true);
   assert(in.x == 10. && out.x == 90. && in.w == 80. && out.w == 80.);
   assert(in.y == out.y && in.h == out.h);
   assert(fabs(in.y - 78.24) < .0001);
   rrui_patch_rgb_t red = rrui_patch_signal_rgb(RRUI_PATCH_PTT);
   rrui_patch_rgb_t yellow = rrui_patch_signal_rgb(RRUI_PATCH_COS);
   assert(red.r > red.g && yellow.r > yellow.b);
   rrui_patch_rgb_t iq = rrui_patch_signal_rgb(RRUI_PATCH_IQ);
   rrui_patch_rgb_t i = rrui_patch_signal_rgb(RRUI_PATCH_I);
   rrui_patch_rgb_t q = rrui_patch_signal_rgb(RRUI_PATCH_Q);
   assert(fabs(iq.r - iq.g) < .1 && fabs(iq.g - iq.b) < .1);
   assert(i.g > i.r && i.b > i.r);
   assert(q.r > q.g && q.b > q.g);
   assert(i.g > q.g && q.r > i.r);
   assert(rrui_patch_signal_rgb(RRUI_PATCH_AUDIO_L).b > rrui_patch_signal_rgb(RRUI_PATCH_AUDIO_L).r);
   assert(rrui_patch_direction_rgb(true).b > rrui_patch_direction_rgb(false).b);
   double x = -1., y = -1.;
   rrui_patch_wire_mate(100., 200., 0., 68., &x, &y);
   assert(x == 100. && y == 268.);
   double cx = 0., cy0 = 0., cy1 = 0.;
   rrui_patch_wire_bezier(0., 10., 100., 20., 300., &cx, &cy0, &cy1);
   assert(cx == 50. && cy0 == 250. && cy1 == 260.);
   double pts[6];
   rrui_patch_chevron_points(100., 20., 1, 0, pts);
   assert(pts[2] == 97. && pts[0] == 93. && pts[3] == 20.);
   rrui_patch_chevron_points(100., 20., -1, 0, pts);
   assert(pts[2] == 103. && pts[0] == 107.);
   rrui_patch_port_layout_t input = rrui_patch_port_layout(10., 50., 40., RRUI_PATCH_NUMBER, false);
   rrui_patch_port_layout_t output = rrui_patch_port_layout(170., 50., 40., RRUI_PATCH_NUMBER, true);
   assert(input.bounds.w == 69. && output.bounds.w == 69.);
   assert(input.bounds.x == 7. && output.bounds.x == 104.);
   assert(input.label_x > input.chevron_x);
   assert(output.label_x < output.chevron_x);
   assert(input.signal_color.g == output.signal_color.g);
   rrui_patch_port_layout_t face = rrui_patch_face_port_layout(21.6, 50., 40., RRUI_PATCH_NUMBER, false, true, false);
   assert(face.bounds.x == 21.6 && face.bounds.w == 88.);
   rrui_patch_port_layout_t inset_output = rrui_patch_face_port_layout(
      218.4, 50., 500., RRUI_PATCH_AUDIO_L, true, true, false);
   assert(fabs(inset_output.bounds.x - 124.4) < .001 && inset_output.bounds.w == 94.);
   assert(inset_output.label_width == 64.);
   assert(inset_output.bounds.x > face.bounds.x + face.bounds.w);
   rrui_patch_port_layout_t wide_input = rrui_patch_face_port_layout(
      21.6, 50., 500., RRUI_PATCH_NUMBER, false, true, false);
   assert(wide_input.bounds.w == 94.);
   assert(inset_output.bounds.x - (wide_input.bounds.x + wide_input.bounds.w) >= 8.);
   rrui_patch_port_layout_t wide_external = rrui_patch_face_port_layout(
      240., 50., 500., RRUI_PATCH_NUMBER, true, false, false);
   assert(wide_external.bounds.w == 114. && wide_external.bounds.x == 126.);
   face = rrui_patch_face_port_layout(170., 50., 40., RRUI_PATCH_NUMBER, true, false, true);
   /* The 108px external tab keeps MONO OUT on one line and mates at the socket. */
   assert(face.bounds.x == 62. && face.bounds.w == 108.);
   assert(face.bounds.x + face.bounds.w == 170.);
   assert(face.bounds.h == 34. && face.bounds.y == 33.);
   /* Left input and right output both follow the usual left-to-right
    * flow. Reversed port placement must reverse the glyph. */
   assert(rrui_patch_socket_flow_direction(false, false) == 1);
   assert(rrui_patch_socket_flow_direction(true, true) == 1);
   assert(rrui_patch_socket_flow_direction(true, false) == -1);
   assert(rrui_patch_socket_flow_direction(false, true) == -1);
   rrui_patch_connector_chevron_points(10., 50., false, false, 0, pts);
   assert(pts[2] > 10. && pts[0] < pts[2]);
   rrui_patch_connector_chevron_points(10., 50., false, false, 2, pts);
   assert(fabs(pts[0] - (10. - RRUI_PATCH_CONNECTOR_GLYPH_WIDTH / 3.)) < .1);
   rrui_patch_connector_chevron_points(170., 50., true, true, 0, pts);
   assert(pts[2] > 170. && pts[0] < pts[2]);
   assert(fabs(pts[2] - (170. + RRUI_PATCH_CONNECTOR_GLYPH_WIDTH / 3.)) < .1);
   rrui_patch_connector_chevron_points(10., 50., true, false, 0, pts);
   assert(pts[2] < 10. && pts[0] > pts[2]);
   rrui_patch_connector_chevron_points(170., 50., false, true, 0, pts);
   assert(pts[2] < 170. && pts[0] > pts[2]);
   /* A destination input on the left points right, even if the source
    * block is physically to its right. */
   rrui_patch_wire_endpoint_points(10., 50., false, pts);
   assert(pts[2] == 7. && pts[0] == 2.);
   rrui_patch_wire_endpoint_points(10., 50., true, pts);
   assert(pts[2] == 13. && pts[0] == 18.);

   rrui_patch_wire_source_points(170., 50., true, pts);
   assert(pts[2] == 176. && pts[0] == 171.);
   rrui_patch_wire_source_points(10., 50., false, pts);
   assert(pts[2] == 4. && pts[0] == 9.);

   assert(RRUI_PATCH_SHAPE_LEGEND_COUNT >= 4);
   assert(RRUI_PATCH_SIGNAL_LEGEND_COUNT >= 7);
   return 0;
}
