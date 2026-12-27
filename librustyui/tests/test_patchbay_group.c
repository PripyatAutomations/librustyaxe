/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.group.h>
#include <assert.h>
#include <stdio.h>
static void shove(void) {
   rrui_patch_box_t boxes[]={{20,20,20,20,true,false},
                              {40,20,20,20,false,false},
                              {60,20,20,20,false,false}};
   assert(rrui_patch_shove(boxes,3,10,0,0,200,200));
   assert(boxes[0].x==30 && boxes[1].x==50 && boxes[2].x==70);
   assert(!rrui_patch_shove(boxes,3,160,0,0,200,200));
   assert(boxes[0].x==30 && boxes[1].x==50 && boxes[2].x==70);
}
static void long_chain(void) {
   rrui_patch_box_t boxes[128] = {0};
   for (unsigned i = 0; i < 128; i++) {
      boxes[i] = (rrui_patch_box_t){
         .x=10. + 10. * i, .y=10., .w=10., .h=10.,
         .selected=i==0, .hidden=false
      };
   }
   assert(rrui_patch_shove(boxes,128,5.,0.,0.,2000.,100.));
   for (unsigned i = 0; i < 128; i++)
      assert(boxes[i].x == 15. + 10. * i);
}
static void group(void) {
   rrui_patch_box_t b[]={{20,20,20,20,true,false},
                          {50,20,20,20,true,false},
                          {100,20,20,20,false,false}};
   rrui_patch_group_policy_t p={.grid=10.,.zoom=1.,.limit_x=200.,
      .limit_y=200.,.max_step_px=24.,.snap=true,.obstacles=RRUI_PATCH_AVOID};
   rrui_patch_group_t *g=rrui_patch_group_begin(b,3,0,20,20);
   assert(g);
   assert(rrui_patch_group_motion(g,43,20,false,1000000,&p));
   double x=0,y=0; bool changed=false;
   assert(rrui_patch_group_position(g,0,&x,&y,&changed) && x==40 && y==20 && changed);
   assert(rrui_patch_group_position(g,1,&x,&y,&changed) && x==70 && changed);
   assert(rrui_patch_group_position(g,2,&x,&y,&changed) && x==100 && !changed);
   assert(rrui_patch_group_moved(g));
   rrui_patch_group_free(g);
   assert(!rrui_patch_group_begin(b,3,2,20,20));
}
static void jump(void) {
   rrui_patch_box_t boxes[] = {
      {10., 20., 20., 20., true, false},
      {45., 20., 20., 20., false, false},
      {90., 20., 20., 20., false, false}
   };
   rrui_patch_group_policy_t p = {
      .zoom=1., .limit_x=250., .limit_y=150., .max_step_px=24.,
      .obstacles=RRUI_PATCH_HYBRID, .push_threshold=28.,
      .hybrid_delay_us=500000, .jump_speed_px_s=900.
   };
   rrui_patch_group_t *g=rrui_patch_group_begin(boxes,3,0,10,20);
   assert(g);
   p.jump_over=true;
   assert(rrui_patch_group_motion(g,50,20,false,1000000,&p));
   double x=0;
   assert(rrui_patch_group_position(g,0,&x,NULL,NULL) && x>=65.);
   assert(rrui_patch_group_position(g,1,&x,NULL,NULL) && x==45.);
   rrui_patch_group_free(g);
   /* Fast pointer movement in hybrid mode jumps without a modifier. */
   g=rrui_patch_group_begin(boxes,3,0,10,20);
   assert(g);
   p.jump_over=false;
   assert(rrui_patch_group_motion(g,14,20,false,1000000,&p));
   assert(rrui_patch_group_motion(g,53,20,false,1010000,&p));
   assert(rrui_patch_group_position(g,0,&x,NULL,NULL) && x>=65.);
   assert(rrui_patch_group_position(g,1,&x,NULL,NULL) && x==45.);
   rrui_patch_group_free(g);
   /* Slow movement does not jump. */
   g=rrui_patch_group_begin(boxes,3,0,10,20);
   assert(g);
   assert(rrui_patch_group_motion(g,14,20,false,1000000,&p));
   assert(rrui_patch_group_motion(g,38,20,false,1200000,&p));
   assert(rrui_patch_group_position(g,0,&x,NULL,NULL) && x<45.);
   rrui_patch_group_free(g);
}
static void pointer_locked_and_rack_grid(void) {
   rrui_patch_box_t blocks[] = {{20., 64., 20., 20., true, false}};
   rrui_patch_group_policy_t p = {
      .grid = 20., .grid_y = 40., .snap_origin_y = 64.,
      .snap = true, .zoom = .25, .max_step_px = 1000000.,
      .limit_x = 2000., .limit_y = 2000.,
      .obstacles = RRUI_PATCH_AVOID
   };
   rrui_patch_group_t *g = rrui_patch_group_begin(blocks, 1, 0, 25., 70.);
   assert(g);
   assert(rrui_patch_group_motion(g, 230., 204., false, 1000000, &p));
   double x, y;
   assert(rrui_patch_group_position(g, 0, &x, &y, NULL));
   assert(x == 220. && y == 184.);
   rrui_patch_group_free(g);
}
static void bounded_workspace(void) {
   const rrui_patch_box_t blocks[] = {
      {20., 20., 30., 40., true, false},
      {70., 60., 50., 30., true, false}
   };
   rrui_patch_group_policy_t p = {
      .zoom=.25, .limit_x=240., .limit_y=160.,
      .max_step_px=1000000., .obstacles=RRUI_PATCH_HYBRID
   };
   rrui_patch_group_t *g = rrui_patch_group_begin(blocks, 2, 0, 25., 25.);
   assert(g);
   /* A huge off-window pointer coordinate must not stretch the workspace
    * or change the relative positions of selected blocks. */
   assert(rrui_patch_group_motion(g, 1e7, 1e7, false, 1000000, &p));
   double x, y, x2, y2;
   assert(rrui_patch_group_position(g, 0, &x, &y, NULL));
   assert(rrui_patch_group_position(g, 1, &x2, &y2, NULL));
   assert(x2 + 50. == 240. && y2 + 30. == 160.);
   assert(x2 - x == 50. && y2 - y == 40.);
   assert(rrui_patch_group_motion(g, -1e7, -1e7, false, 1200000, &p));
   assert(rrui_patch_group_position(g, 0, &x, &y, NULL));
   assert(rrui_patch_group_position(g, 1, &x2, &y2, NULL));
   assert(x == 0. && y == 0.);
   assert(x2 - x == 50. && y2 - y == 40.);
   rrui_patch_group_free(g);
   /* A push at the edge is transactional: do not displace the neighbor
    * beyond the available page even when the pointer keeps advancing. */
   rrui_patch_box_t edge[] = {
      {100., 20., 30., 30., true, false},
      {130., 20., 30., 30., false, false}
   };
   assert(!rrui_patch_shove(edge, 2, 20., 0., 0., 160., 100.));
   assert(edge[0].x == 100. && edge[1].x == 130.);
}
/* Repeated horizontal collision must never generate an unsolicited Y drift.
 * The pointer's Y stays fixed while the hybrid policy waits to shove. */
static void hybrid_no_vertical_drift(void) {
   rrui_patch_box_t blocks[] = {
      {20.,20.,20.,20.,true,false},
      {45.,20.,20.,20.,false,false},
      {70.,20.,20.,20.,false,false}
   };
   rrui_patch_group_policy_t p = {
      .zoom=1.,.limit_x=500.,.limit_y=500.,.max_step_px=1000000.,
      .obstacles=RRUI_PATCH_HYBRID,.push_threshold=100000.,
      .hybrid_delay_us=500000,.jump_speed_px_s=1000000.
   };
   rrui_patch_group_t *g=rrui_patch_group_begin(blocks,3,0,20.,20.);
   assert(g);
   for(unsigned i=0;i<100;i++) {
      assert(rrui_patch_group_motion(g,48.+i*.1,20.,false,
                                    1000000+(int64_t)i*200000,&p));
      double x,y;
      assert(rrui_patch_group_position(g,0,&x,&y,NULL));
      assert(y==20.);
   }
   rrui_patch_group_free(g);
}
static void magnetic_docking(void) {
   rrui_patch_box_t blocks[] = {
      {10, 20, 20, 20, true, false},
      {37, 20, 20, 20, false, false},
      {400, 20, 20, 20, false, false}
   };
   const uint32_t owners[] = {7, 7, 8};
   rrui_patch_group_t *g = rrui_patch_group_begin(blocks, 3, 0, 10, 20);
   rrui_patch_group_policy_t policy = {
      .zoom=1., .limit_x=1000., .limit_y=400., .max_step_px=1000000.,
      .obstacles=RRUI_PATCH_AVOID, .dock_enabled=true,
      .dock_capture_px=18., .dock_release_px=96.,
      .dock_release_speed_px_s=900.
   };
   assert(g && rrui_patch_group_set_owners(g, owners, 3, 18., 1.));
   /* Slow movement translates the joined island indefinitely. */
   assert(rrui_patch_group_motion(g, 50, 20, false, 1000000, &policy));
   double x;
   assert(rrui_patch_group_position(g, 1, &x, NULL, NULL) && x == 77.);
   assert(rrui_patch_group_position(g, 2, &x, NULL, NULL) && x == 400.);
   assert(rrui_patch_group_motion(g, 130, 20, false, 1200000, &policy));
   assert(rrui_patch_group_position(g, 1, &x, NULL, NULL) && x == 157.);
   assert(rrui_patch_group_motion(g, 240, 20, false, 1210000, &policy));
   assert(rrui_patch_group_position(g, 1, &x, NULL, NULL) && x == 157.);
   rrui_patch_group_free(g);
   /* Initially separate block docks when dragged inside capture range. */
   blocks[1].x = 70;
   g = rrui_patch_group_begin(blocks, 3, 0, 10, 20);
   assert(g && rrui_patch_group_set_owners(g, owners, 3, 18., 1.));
   assert(rrui_patch_group_motion(g, 32, 20, false, 1000000, &policy));
   assert(rrui_patch_group_motion(g, 48, 20, false, 1100000, &policy));
   assert(rrui_patch_group_motion(g, 60, 20, false, 1200000, &policy));
   assert(rrui_patch_group_position(g, 1, &x, NULL, NULL) && x > 70);
   rrui_patch_group_free(g);
}
int main(void) {
   shove(); long_chain(); group(); jump(); pointer_locked_and_rack_grid(); bounded_workspace(); magnetic_docking(); hybrid_no_vertical_drift();
   puts("PASS: shared patchbay grouped drag and transactional shove");
   return 0;
}
