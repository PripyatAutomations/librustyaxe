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
int main(void) {
   shove(); long_chain(); group();
   puts("PASS: shared patchbay grouped drag and transactional shove");
   return 0;
}
