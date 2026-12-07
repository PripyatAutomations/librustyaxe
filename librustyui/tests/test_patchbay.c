/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void) {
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

   rrui_patch_move_member_t group[] = {{10., 20., 10., 10., true},
                                        {50., 60., 10., 10., true},
                                        {900., 900., 10., 10., false}};
   dx = -100.; dy = -100.;
   assert(rrui_patch_group_clamp(group, 3, 0., 0., 100., 100., &dx, &dy));
   assert(dx == -10. && dy == -20.); /* keep group together at the edge */
   dx = 200.; dy = 200.;
   assert(rrui_patch_group_clamp(group, 3, 0., 0., 100., 100., &dx, &dy));
   assert(dx == 40. && dy == 30.);
   assert(!rrui_patch_group_clamp(group, 0, 0., 0., 100., 100., &dx, &dy));
   rrui_patch_group_step(0., 0., 100., -100., 24., &dx, &dy);
   assert(dx == 24. && dy == -24.);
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
