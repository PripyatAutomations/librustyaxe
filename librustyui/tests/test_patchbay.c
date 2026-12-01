/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void) {
   rrui_patch_view_t v;
   rrui_patch_view_init(&v);
   rrui_patch_view_resize(&v,2000,1200,500,300);
   rrui_patch_scroll(&v,200,100);
   double x,y;
   rrui_patch_to_graph(&v,120,80,&x,&y);
   assert(x==320 && y==180);
   rrui_patch_zoom_at(&v,2.,120,80);
   rrui_patch_to_graph(&v,120,80,&x,&y);
   assert(fabs(x-320)<1e-9 && fabs(y-180)<1e-9);
   assert(rrui_patch_snap(&v,33)==32);
   rrui_patch_selection_t select={0};
   assert(rrui_patch_selection_set(&select,"rig0",true));
   assert(rrui_patch_selection_set(&select,"rig1",true));
   assert(rrui_patch_selection_set(&select,"rig0",true));
   assert(select.count==2);
   assert(rrui_patch_selection_set(&select,"rig0",false));
   assert(!rrui_patch_selection_has(&select,"rig0"));
   rrui_patch_drag_t drag={0};
   rrui_patch_pointer_down(&drag,&v,1,false,false,RRUI_PATCH_EMPTY,100,100);
   assert(drag.action==RRUI_PATCH_PAN);
   double dx=0,dy=0;
   assert(rrui_patch_pointer_move(&drag,&v,70,50,&dx,&dy));
   assert(dx==-15 && dy==-25);
   assert(!rrui_patch_pointer_up(&drag,2));
   assert(rrui_patch_pointer_up(&drag,1));
   rrui_patch_pointer_down(&drag,&v,1,false,false,RRUI_PATCH_BLOCK,10,10);
   assert(drag.action==RRUI_PATCH_MOVE);
   rrui_patch_cancel(&drag);
   puts("PASS: RustyUI shared patchbay viewport, gestures and selection");
   return 0;
}
