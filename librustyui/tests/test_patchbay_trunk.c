/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.trunk.h>
#include <assert.h>
#include <string.h>
#include <math.h>
static bool received(const rrs_patch_link_t *link,rrs_patch_value_t value,void *context) {
   int *count=context;
   assert(link && value.type==7 && 
          (!strcmp(link->to,"filter") || !strcmp(link->to,"sink")));
   ++*count;
   return true;
}
int main(void) {
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g);
   uint32_t page = 0;
   assert(rrs_patch_page_add(g, "DSP", "", &page));
   char a[RRS_PATCH_NAME_MAX], b[RRS_PATCH_NAME_MAX];
   assert(!rrui_trunk_create(g, 999, 20, 30, a, b));
   assert(rrui_trunk_create(g, page, 20, 30, a, b));
   rrui_trunk_block_t av, bv;
   assert(rrui_trunk_block(g, a, &av));
   assert(rrui_trunk_block(g, b, &bv));
   assert(av.is_a && !bv.is_a);
   assert(av.page_id == page && bv.page_id == page);
   assert(av.count == 1 && bv.count == 1 && av.pins[0].spare);
   assert(rrui_trunk_label_valid("Radio CAT / audio"));
   assert(!rrui_trunk_label_valid("bad\nlabel"));
   assert(!rrui_trunk_label_valid(NULL));
   assert(rrs_patch_trunk_set_label(g, a, "Radio CAT / audio"));
   assert(!strcmp(rrs_patch_trunk_label(g, b), "Radio CAT / audio"));
   assert(rrui_trunk_block(g, a, &av) && rrui_trunk_block(g, b, &bv));
   assert(!strcmp(av.label, bv.label) && !strcmp(av.label, "Radio CAT / audio"));
   uint64_t labeled_revision = rrs_patch_revision(g);
   assert(!rrs_patch_trunk_set_label(g, b, "bad\nlabel"));
   assert(rrs_patch_revision(g) == labeled_revision);
   rrs_patch_graph_t *copy = rrs_patch_graph_copy(g);
   assert(copy && !strcmp(rrs_patch_trunk_label(copy, a), "Radio CAT / audio"));
   assert(rrs_patch_trunk_set_label(copy, b, "Copied"));
   assert(!strcmp(rrs_patch_trunk_label(copy, a), "Copied"));
   assert(!strcmp(rrs_patch_trunk_label(g, a), "Radio CAT / audio"));
   rrs_patch_graph_free(copy);
   assert(!strcmp(av.pins[0].label, "SPARE"));
   assert(av.pins[0].x == 0. && bv.pins[0].x == RRUI_TRUNK_BLOCK_WIDTH);
   assert(av.height == RRUI_TRUNK_HEADER_HEIGHT + RRUI_TRUNK_ROW_HEIGHT + RRUI_TRUNK_FOOTER_HEIGHT);
   assert(fabs(bv.x - av.x - RRUI_TRUNK_BLOCK_WIDTH - 24.) < .001);
   assert(rrui_trunk_send_to_page(g, b, 1));
   assert(rrui_trunk_block(g, a, &av) && rrui_trunk_block(g, b, &bv));
   assert(av.page_id == page && av.peer_page_id == 1);
   assert(bv.page_id == 1 && bv.peer_page_id == page);
   assert(rrui_trunk_attach_terminal(g, b, "P1", "source", "out", 7, 0, true, 1));
   assert(rrui_trunk_block(g, a, &av) && rrui_trunk_block(g, b, &bv));
   assert(av.count == 2 && bv.count == 2);
   assert(av.pins[0].direction == RRS_PATCH_OUTPUT);
   assert(bv.pins[0].direction == RRS_PATCH_INPUT);
   assert(!strcmp(av.pins[0].label, "out  B>A"));
   assert(!strcmp(bv.pins[0].label, "out  B>A"));
   assert(av.pins[1].spare && bv.pins[1].spare);
   assert(av.pins[1].x == 0. && bv.pins[1].x == RRUI_TRUNK_BLOCK_WIDTH);
   assert(!strcmp(av.label, bv.label));
   uint64_t before = rrs_patch_revision(g);
   /* A wrong-type remote connection rolls back to the exact same circuit. */
   assert(!rrui_trunk_attach_terminal(g, a, "P1", "wrong", "in", 4, 0, false, page));
   assert(!rrs_patch_node_find(g, "wrong"));
   assert(rrs_patch_revision(g) >= before);
   assert(rrui_trunk_attach_terminal(g, a, "P1", "sink", "in", 7, 0, false, page));
   assert(rrs_patch_link_count(g) == 2);
   assert(rrui_trunk_detach_terminal(g, a, "P1", "sink", "in", false));
   assert(rrs_patch_link_count(g) == 1);
   assert(!rrui_trunk_send_to_page(g, b, page)); /* live physical wire */
   assert(rrs_patch_disconnect(g, "source", "out", b, "P1"));
   assert(rrui_trunk_block(g, a, &av) && av.count == 1);
   /* An unbound spare negotiates its signal on EACH new connection, not
    * permanently on the first use. Once assigned, the opposite end must
    * agree on that signal; a failed attempt must not change its type. */
   assert(rrui_trunk_attach_terminal(g,b,"P1","serial.source","out",
                                     4,0,true,1));
   assert(rrui_trunk_block(g,a,&av) && !av.pins[0].spare &&
          av.pins[0].type==4);
   assert(!rrui_trunk_attach_terminal(g,a,"P1","wrong.type","in",
                                      7,0,false,page));
   assert(rrui_trunk_block(g,a,&av) && av.pins[0].type==4);
   assert(rrui_trunk_attach_terminal(g,a,"P1","serial.sink","in",
                                     4,0,false,page));
   assert(rrui_trunk_detach_terminal(g,a,"P1","serial.sink","in",false));
   assert(rrui_trunk_detach_terminal(g,b,"P1","serial.source","out",true));
   assert(rrui_trunk_block(g,a,&av) && av.count==1 &&
          av.pins[0].spare && av.pins[0].type==0);
   assert(rrui_trunk_send_to_page(g, b, page));
   assert(rrs_patch_node_remove(g, a));
   assert(!rrs_patch_node_find(g, b));
   rrs_patch_graph_free(g);

   /* Turning a connected selection into a new named page preserves all
    * delivery through the automatically created trunk circuits. */
   g=rrs_patch_graph_new();
   assert(g && rrs_patch_node_add(g,"source",20.,40.));
   assert(rrs_patch_port_add(g,"source","OUT",7,RRS_PATCH_OUTPUT));
   assert(rrs_patch_node_add(g,"filter",120.,40.));
   assert(rrs_patch_port_add(g,"filter","IN",7,RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g,"filter","OUT",7,RRS_PATCH_OUTPUT));
   assert(rrs_patch_node_add(g,"sink",240.,40.));
   assert(rrs_patch_port_add(g,"sink","IN",7,RRS_PATCH_INPUT));
   assert(rrs_patch_connect(g,"source","OUT","filter","IN"));
   assert(rrs_patch_connect(g,"filter","OUT","sink","IN"));
   const char *move[]={"filter"};
   uint64_t revision=rrs_patch_revision(g);
   char error[128]={0};
   uint32_t child=0;
   const char *invalid_selection[]={"filter","missing"};
   assert(!rrui_trunk_compound_selection(g,1,"New Filter",invalid_selection,2,
      30.,50.,&child,a,error,sizeof(error)));
   assert(rrs_patch_revision(g)==revision);
   assert(rrui_trunk_compound_selection(g,1,"New Filter",move,1,
      30.,50.,&child,a,error,sizeof(error)));
   const rrs_patch_page_t *child_page=rrs_patch_page_find(g,child);
   assert(child_page && !strcmp(child_page->title,"New Filter"));
   assert(child_page->compound_parent_page==1);
   assert(rrs_patch_node_find(g,"filter")->page_id==child);
   assert(rrs_patch_node_find(g,"source")->page_id==1);
   assert(rrs_patch_node_find(g,"sink")->page_id==1);
   assert(rrui_trunk_block(g,a,&av));
   assert(av.compound && av.outside && !strcmp(av.compound_title,"New Filter"));
   assert(av.count==2 && !av.pins[0].spare && !av.pins[1].spare);
   const char *peer=rrs_patch_trunk_peer(g,a);
   assert(peer && rrui_trunk_block(g,peer,&bv));
   assert(bv.compound && !bv.outside && bv.count==3);
   assert(bv.pins[2].spare);
   assert(rrs_patch_link_count(g)==4);
   int deliveries=0;
   /* The trunk transports each stage's output, but is not itself the
    * filter DSP. One source emission reaches its input; the filter's
    * subsequent independent output emission reaches the external sink. */
   assert(rrs_patch_emit(g,"source","OUT",
        (rrs_patch_value_t){.type=7,.valid=false},received,&deliveries)==1);
   assert(rrs_patch_emit(g,"filter","OUT",
        (rrs_patch_value_t){.type=7,.valid=false},received,&deliveries)==1);
   assert(deliveries==2);
   assert(!rrs_patch_page_remove(g,child)); /* keeps its interface */
   assert(!rrs_patch_node_remove(g,a)); /* must unconvert explicitly */
   assert(rrs_patch_page_compound_shape_set(g,child,9));
   rrs_patch_compound_face_control_t knob={.kind=RRS_PATCH_FACE_KNOB,.x=48.,.y=180.};
   strcpy(knob.id,"local.knob0");
   strcpy(knob.label,"Bandwidth");
   assert(rrs_patch_page_compound_control_put(g,child,&knob));
   assert(rrui_trunk_block(g,a,&av));
   assert(av.compound_shape==9 && av.face_control_count==1);
   assert(!strcmp(av.face_controls[0].id,"local.knob0"));
   assert(av.height>=205.);
   copy=rrs_patch_graph_copy(g);
   assert(copy && rrui_trunk_block(copy,a,&av));
   assert(av.compound_shape==9 && av.face_control_count==1);
   assert(rrs_patch_page_compound_control_remove(copy,child,"local.knob0"));
   assert(rrui_trunk_block(copy,a,&av) && av.face_control_count==0);
   assert(rrui_trunk_block(g,a,&av) && av.face_control_count==1);
   rrs_patch_graph_free(copy);
   assert(rrs_patch_page_set_compound(g,child,0,NULL));
   assert(rrs_patch_node_remove(g,a));
   rrs_patch_graph_free(g);

   /* UI-host variant: new page already allocated in its own page catalog.
    * A pinless compound hides SPARE on A but retains B's connection slot. */
   g=rrs_patch_graph_new();
   assert(g && rrs_patch_page_add(g,"Inner Receiver","",&child));
   revision=rrs_patch_revision(g);
   assert(rrui_trunk_compound_into_page(g,1,child,NULL,0,
                                      180.,120.,a,error,sizeof(error)));
   assert(rrs_patch_revision(g)==revision+1);
   assert(rrui_trunk_block(g,a,&av) && av.compound && av.outside &&
          av.count==0 && !strcmp(av.compound_title,"Inner Receiver"));
   peer=rrs_patch_trunk_peer(g,a);
   assert(peer && rrui_trunk_block(g,peer,&bv) && bv.count==1 && bv.pins[0].spare);
   assert(!rrui_trunk_attach_terminal(g,a,"P1","outside.source","out",
      7,0,true,1)); /* no pin creation from public A side */
   assert(rrui_trunk_attach_terminal(g,peer,"P1","inside.source","out",
      7,0,true,child)); /* B-side publishes the pin */
   assert(rrui_trunk_block(g,a,&av) && av.count==1 && !av.pins[0].spare);
   assert(rrui_trunk_attach_terminal(g,a,"P1","outside.sink","in",
      7,0,false,1)); /* established A-side pin remains connectable */
   assert(!rrui_trunk_uncompound_page(g,child,error,sizeof(error)));
   assert(rrui_trunk_detach_terminal(g,a,"P1","outside.sink","in",false));
   assert(rrui_trunk_detach_terminal(g,peer,"P1","inside.source","out",true));

   assert(rrs_patch_page_compound_shape_set(g,child,10));
   rrs_patch_compound_face_control_t old_face={.kind=RRS_PATCH_FACE_KNOB,
      .x=48.,.y=180.};
   strcpy(old_face.id,"old.face.knob");
   strcpy(old_face.label,"Temporary IC Gain");
   assert(rrs_patch_page_compound_control_put(g,child,&old_face));
   assert(rrs_patch_page_find(g,child)->compound_control_count==1);
   assert(rrui_trunk_block(g,a,&av) && av.compound_shape==10);
   assert(rrs_patch_page_update(g,child,"Receiver IC",""));
   assert(rrui_trunk_block(g,a,&av) && !strcmp(av.compound_title,"Receiver IC"));
   assert(!rrs_patch_page_set_compound(g,child,child,a)); /* recursive hierarchy */
   assert(!rrs_patch_node_set_page(g,a,child)); /* protect live IC */
   /* Unwrap exactly the inside interface; page and independent nodes remain. */
   assert(rrui_trunk_uncompound_page(g,child,error,sizeof(error)));
   assert(rrs_patch_page_find(g,child) &&
      !rrs_patch_page_find(g,child)->compound_parent_page);
   assert(rrs_patch_page_find(g,child)->compound_control_count==0);
   assert(rrs_patch_page_find(g,child)->compound_shape==0);
   assert(!rrs_patch_node_find(g,a));
   assert(!rrui_trunk_uncompound_page(g,child,error,sizeof(error)));
   rrs_patch_graph_free(g);

   g=rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_page_ensure_id(g,7,"Page Seven",""));
   assert(rrs_patch_page_ensure_id(g,3,"Page Three",""));
   assert(rrs_patch_page_count(g)==3); /* no synthetic pages 2,4,5,6 */
   assert(!rrs_patch_page_find(g,2));
   assert(rrs_patch_page_ensure_id(g,7,"Inner Radio","Updated"));
   assert(rrs_patch_page_count(g)==3);
   assert(rrui_trunk_compound_into_page(g,1,7,NULL,0,
                           100.,100.,a,error,sizeof(error)));
   assert(rrui_trunk_block(g,a,&av) &&
          !strcmp(av.compound_title,"Inner Radio") && av.compound_page_id==7);
   assert(rrs_patch_page_add(g,"Next","",&child) && child==8);
   rrs_patch_graph_free(g);
   return 0;
}
