/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.trunk.h>
#include <assert.h>
#include <string.h>
#include <math.h>
int main(void) {
   rrs_patch_graph_t *g=rrs_patch_graph_new();
   assert(g);
   uint32_t page=0;
   assert(rrs_patch_page_add(g,"DSP","",&page));
   char a[RRS_PATCH_NAME_MAX],b[RRS_PATCH_NAME_MAX];
   assert(!rrui_trunk_create(g,999,20,30,a,b));
   assert(rrui_trunk_create(g,page,20,30,a,b));
   rrui_trunk_block_t av,bv;
   assert(rrui_trunk_block(g,a,&av));
   assert(rrui_trunk_block(g,b,&bv));
   assert(av.is_a && !bv.is_a);
   assert(av.page_id==page && bv.page_id==page);
   assert(av.count==1 && bv.count==1 && av.pins[0].spare);
   assert(!strcmp(av.pins[0].label,"SPARE"));
   assert(av.pins[0].x==RRUI_TRUNK_BLOCK_WIDTH/2.);
   assert(av.height==RRUI_TRUNK_HEADER_HEIGHT+RRUI_TRUNK_ROW_HEIGHT+
                     RRUI_TRUNK_FOOTER_HEIGHT);
   assert(fabs(bv.x-av.x-RRUI_TRUNK_BLOCK_WIDTH-24.)<.001);
   assert(rrui_trunk_send_to_page(g,b,1));
   assert(rrui_trunk_block(g,a,&av) && rrui_trunk_block(g,b,&bv));
   assert(av.page_id==page && av.peer_page_id==1);
   assert(bv.page_id==1 && bv.peer_page_id==page);
   assert(rrui_trunk_attach_terminal(g,b,"P1","source","out",7,0,
                                       true,1));
   assert(rrui_trunk_block(g,a,&av) && rrui_trunk_block(g,b,&bv));
   assert(av.count==2 && bv.count==2);
   assert(av.pins[0].direction==RRS_PATCH_OUTPUT);
   assert(bv.pins[0].direction==RRS_PATCH_INPUT);
   assert(!strcmp(av.pins[0].label,"B>A"));
   assert(!strcmp(bv.pins[0].label,"B>A"));
   assert(av.pins[1].spare && bv.pins[1].spare);
   uint64_t before=rrs_patch_revision(g);
   /* A wrong-type remote connection rolls back to the exact same circuit. */
   assert(!rrui_trunk_attach_terminal(g,a,"P1","wrong","in",4,0,
                                      false,page));
   assert(!rrs_patch_node_find(g,"wrong"));
   assert(rrs_patch_revision(g)>=before);
   assert(rrui_trunk_attach_terminal(g,a,"P1","sink","in",7,0,
                                     false,page));
   assert(rrs_patch_link_count(g)==2);
   assert(rrui_trunk_detach_terminal(g,a,"P1","sink","in",false));
   assert(rrs_patch_link_count(g)==1);
   assert(!rrui_trunk_send_to_page(g,b,page)); /* live physical wire */
   assert(rrs_patch_disconnect(g,"source","out",b,"P1"));
   assert(rrui_trunk_block(g,a,&av) && av.count==1);
   assert(rrui_trunk_send_to_page(g,b,page));
   assert(rrs_patch_node_remove(g,a));
   assert(!rrs_patch_node_find(g,b));
   rrs_patch_graph_free(g);
   return 0;
}
