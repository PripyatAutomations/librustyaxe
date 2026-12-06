/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.arrange.h>
#include <assert.h>
#include <math.h>
static int near(double a,double b) { return fabs(a-b)<1e-9; }
int main(void) {
   rrui_patch_arrange_box_t b[3]={{10,5,20,30},{100,30,40,20},{250,60,10,40}};
   assert(rrui_patch_arrange(b,3,RRUI_PATCH_DISTRIBUTE_HORIZONTAL,12));
   assert(near(b[0].x,10) && near(b[1].x,110) && near(b[2].x,250));
   assert(rrui_patch_arrange(b,3,RRUI_PATCH_ALIGN_BOTTOM,12));
   assert(near(b[0].y,70) && near(b[1].y,80) && near(b[2].y,60));
   assert(rrui_patch_arrange(b,3,RRUI_PATCH_PACK_HORIZONTAL,16));
   assert(near(b[0].x,10) && near(b[1].x,46) && near(b[2].x,102));
   assert(rrui_patch_arrange(b,3,RRUI_PATCH_ALIGN_HCENTER,0));
   assert(near(b[0].x+b[0].width/2,b[1].x+b[1].width/2));
   assert(!rrui_patch_arrange(b,1,RRUI_PATCH_ALIGN_LEFT,0));
   assert(!rrui_patch_arrange(b,3,RRUI_PATCH_ALIGN_LEFT,-1));
   return 0;
}
