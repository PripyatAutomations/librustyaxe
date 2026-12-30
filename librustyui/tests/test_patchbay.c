/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.h>
#include <librustyui/patchbay.pin.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
int main(void) {
   /* Same plain-C pin presentation works without GTK, curses or GLib. */
   const rr_signal_port_contract_t multi={
      .port={.id="modem.data",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_INPUT},
      .accepted_types=RR_SIGNAL_TYPE_BIT(RR_SIGNAL_PCM) |
                      RR_SIGNAL_TYPE_BIT(RR_SIGNAL_MIDI)
   };
   char types[32]={0}, short_types[5]={0};
   assert(rrui_patch_pin_types_caption(&multi,types,sizeof(types)));
   assert(!strcmp(types,"[PCM|MIDI]"));
   assert(!rrui_patch_pin_types_caption(&multi,short_types,sizeof(short_types)));
   assert(short_types[0] == 0); /* No misleading partial type list. */
   const rr_signal_port_contract_t fixed={
      .port={.id="ptt",.pin={RR_SIGNAL_BOOL,RR_SIGNAL_ROLE_PTT},
             .direction=RR_SIGNAL_INPUT}
   };
   assert(rrui_patch_pin_types_caption(&fixed,types,sizeof(types)));
   assert(!strcmp(types,"[BOOL]"));
   const rr_signal_port_contract_t not_advertised={
      .port={.id="invalid",.pin={RR_SIGNAL_ANY,RR_SIGNAL_ROLE_GENERIC},
             .direction=RR_SIGNAL_INPUT}
   };
   assert(!rrui_patch_pin_types_caption(&not_advertised,types,sizeof(types)));
   rrui_patch_view_t v;
   rrui_patch_view_init(&v);
   rrui_patch_view_resize(&v, 2000, 1200, 500, 300);
   rrui_patch_scroll(&v, 200, 100);
   double x, y;
   rrui_patch_to_graph(&v, 120, 80, &x, &y);
   assert(x == 320 && y == 180);
   rrui_patch_zoom_at(&v, 2., 120, 80);
   rrui_patch_to_graph(&v, 120, 80, &x, &y);
   assert(fabs(x - 320) < 1e-9 && fabs(y - 180) < 1e-9);
   assert(rrui_patch_snap(&v, 33) == 32);
   rrui_patch_selection_t select = {0};
   assert(rrui_patch_selection_set(&select, "rig0", true));
   assert(rrui_patch_selection_set(&select, "rig1", true));
   assert(rrui_patch_selection_set(&select, "rig0", true));
   assert(select.count == 2);
   assert(rrui_patch_selection_set(&select, "rig0", false));
   assert(!rrui_patch_selection_has(&select, "rig0"));
   rrui_patch_drag_t drag = {0};
   rrui_patch_pointer_down(&drag, &v, 1, false, false, RRUI_PATCH_EMPTY, 100, 100);
   assert(drag.action == RRUI_PATCH_PAN);
   double dx = 0, dy = 0;
   assert(rrui_patch_pointer_move(&drag, &v, 70, 50, &dx, &dy));
   assert(dx == -15 && dy == -25);
   assert(!rrui_patch_pointer_up(&drag, 2));
   assert(rrui_patch_pointer_up(&drag, 1));
   rrui_patch_pointer_down(&drag, &v, 1, false, false, RRUI_PATCH_BLOCK, 10, 10);
   assert(drag.action == RRUI_PATCH_MOVE);
   rrui_patch_cancel(&drag);
   assert(rrui_patch_selection_click(&select, "a", false, false));
   assert(select.count == 1 && rrui_patch_selection_has(&select, "a"));
   assert(rrui_patch_selection_click(&select, "b", true, false));
   assert(select.count == 2);
   assert(rrui_patch_selection_click(&select, "a", false, false));
   assert(select.count == 2); /* preserve group on selected-block drag */
   assert(rrui_patch_selection_click(&select, "b", false, true));
   assert(select.count == 1 && !rrui_patch_selection_has(&select, "b"));
   rrui_patch_block_t blocks[] = {{"a", 10, 10, 20, 20}, {"b", 45, 45, 20, 20}, {"c", 90, 90, 20, 20}, {"d", 140, 140, 20, 20}};
   assert(rrui_patch_selection_rect(&select, blocks, 4, 75, 75, 0, 0, false) == 2);
   assert(select.count == 2);
   assert(rrui_patch_selection_rect(&select, blocks, 4, 160, 160, 100, 100, true) == 2);
   assert(select.count == 4);
   dx = 0;
   dy = 0;
   assert(rrui_patch_move_offset(&v, 11, 21, 27, 46, false, &dx, &dy));
   assert(dx == 21 && dy == 27); /* 32,48 after 16-unit snap */
   assert(rrui_patch_move_offset(&v, 11, 21, 27, 46, true, &dx, &dy));
   assert(dx == 16 && dy == 25);
   assert(rrui_patch_wire_compatible(5, true, 5, false));
   assert(!rrui_patch_wire_compatible(5, true, 7, false));
   assert(!rrui_patch_wire_compatible(5, false, 5, true));
   assert(!rrui_patch_wire_compatible(5, true, 5, true));
   rrui_patch_wire_ref_t pending = {
      .uuid = "d67c85c8-76e5-4e9e-bc27-64006f2c9001",
      .source = "plugin.23", .destination = "plugin.7",
      .source_port = 12, .destination_port = 91,
      .signal_type = 17, .state = RRUI_PATCH_WIRE_PENDING
   };
   rrui_patch_wire_ref_t same = pending;
   assert(rrui_patch_wire_ref_valid(&pending));
   assert(rrui_patch_wire_ref_equal(&pending, &same));
   same.destination_port++;
   assert(rrui_patch_wire_ref_equal(&pending, &same)); /* UUID, not position */
   assert(rrui_patch_wire_ref_compatible(17, 17, true, false));
   assert(!rrui_patch_wire_ref_compatible(17, 17, true, true));
   assert(!rrui_patch_wire_ref_compatible(17, 3, true, false));
   assert(rrui_patch_wire_ref_observe(&pending, false, true, false, false, false) == RRUI_PATCH_WIRE_OFFLINE);
   assert(rrui_patch_wire_ref_observe(&pending, true, true, false, false, false) == RRUI_PATCH_WIRE_PENDING);
   assert(rrui_patch_wire_ref_observe(&pending, true, true, true, false, false) == RRUI_PATCH_WIRE_LIVE);
   assert(rrui_patch_wire_ref_observe(&pending, true, true, false, true, false) == RRUI_PATCH_WIRE_REJECTED);
   assert(rrui_patch_wire_ref_observe(&pending, true, true, true, false, true) == RRUI_PATCH_WIRE_DISABLED);
   rrui_patch_edge_delta(495, 150, 500, 300, 40, 20, &dx, &dy);
   assert(dx > 0 && dx <= 20 && dy == 0);
   rrui_patch_edge_delta(5, 5, 500, 300, 40, 20, &dx, &dy);
   assert(dx < 0 && dy < 0);
   rrui_patch_edge_delta(250, 150, 500, 300, 40, 20, &dx, &dy);
   assert(dx == 0 && dy == 0);
   assert(rrui_patch_drag_max(800, 500, 1., 180, 220) == 840);
   assert(rrui_patch_drag_max(800, 500, 1., 180, 220) == rrui_patch_drag_max(800, 500, 1., 180, 220));
   bool large_selection[513] = {false};
   assert(rrui_patch_selection_index(large_selection, 513, 512, false, false));
   assert(large_selection[512]);
   assert(rrui_patch_selection_index(large_selection, 513, 511, true, false));
   assert(large_selection[511] && large_selection[512]);
   assert(rrui_patch_selection_index(large_selection, 513, 512, false, false));
   assert(large_selection[511] && large_selection[512]);
   assert(rrui_patch_selection_index(large_selection, 513, 511, false, true));
   assert(!large_selection[511] && large_selection[512]);
   assert(rrui_patch_selection_index(large_selection, 513, 0, false, false));
   assert(large_selection[0] && !large_selection[512]);
   assert(!rrui_patch_selection_index(large_selection, 513, 513, false, false));

   assert(rrui_patch_marquee_contains(100., 100., 0., 0., 10., 10., 20., 20.));
   assert(!rrui_patch_marquee_contains(0., 0., 25., 25., 10., 10., 20., 20.));
   double vx = 0., vy = 0.;
   rrui_patch_autopan_velocity(490., 150., 500., 300., 48., 480., 2.2, .016, &vx, &vy);
   assert(vx > 0. && vy == 0.);
   rrui_patch_autopan_velocity(10., 150., 500., 300., 48., 480., 2.2, .016, &vx, &vy);
   assert(vx < 480. && vy == 0.);
   puts("PASS: RustyUI shared patchbay viewport, gestures and selection");
   return 0;
}
