/* SPDX-License-Identifier: MIT */
#include "../patchbay.h"
#include "../signal.gate.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef struct { unsigned count; int value; } delivery_t;
static bool receive_value(const rrs_patch_link_t *link,rrs_patch_value_t v,void *userdata) {
   delivery_t *d=userdata;
   assert(link && d && v.type==1 && v.valid && v.bytes==sizeof(int));
   assert(v.data);
   d->value=*(const int *)v.data;
   d->count++;
   return true;
}
int main(void) {
   rrs_patch_graph_t *g=rrs_patch_graph_new();
   assert(g);
   assert(rrs_patch_node_add(g,"source",10,20));
   assert(rrs_patch_node_add(g,"gate",30,40));
   assert(rrs_patch_node_add(g,"sink",50,60));
   assert(!rrs_patch_node_add(g,"source",1,2));
   assert(!rrs_patch_node_move(g,"gate",NAN,4));
   assert(rrs_patch_port_add(g,"source","out",1,RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g,"gate","in",1,RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g,"gate","out",1,RRS_PATCH_OUTPUT));
   assert(rrs_patch_port_add(g,"sink","in",1,RRS_PATCH_INPUT));
   assert(rrs_patch_port_add(g,"sink","other",2,RRS_PATCH_INPUT));
   assert(!rrs_patch_connect(g,"source","out","sink","other"));
   assert(!rrs_patch_connect(g,"source","out","gate","out"));
   assert(rrs_patch_connect(g,"source","out","gate","in"));
   assert(rrs_patch_connect(g,"gate","out","sink","in"));
   assert(rrs_patch_revision(g)>0);
   uint64_t revision=rrs_patch_revision(g);
   int sample=17;
   delivery_t delivery={0};
   rrs_patch_value_t v={.type=1,.valid=true,.data=&sample,.bytes=sizeof(sample)};
   assert(rrs_patch_emit(g,"gate","out",v,receive_value,&delivery)==1);
   assert(delivery.count==1 && delivery.value==17);
   assert(rrs_patch_emit(g,"gate","in",v,receive_value,&delivery)==0);
   assert(rrs_patch_emit(g,"gate","out",(rrs_patch_value_t){.type=2,.valid=true,.data=&sample,.bytes=sizeof(sample)},receive_value,&delivery)==0);
   assert(rrs_patch_revision(g)==revision);
   assert(!rrs_patch_connect(g,"gate","out","sink","in"));
   assert(rrs_patch_revision(g)==revision);
   assert(!rrs_patch_connect(g,"sink","in","gate","in"));
   assert(!rrs_patch_connect(g,"gate","out","gate","in"));
   assert(rrs_patch_node_move(g,"gate",333,444));
   assert(rrs_patch_node_find(g,"gate")->x==333);
   assert(rrs_patch_link_count(g)==2);
   assert(!strcmp(rrs_patch_link_at(g,0)->from,"source"));
   assert(rrs_patch_port_remove(g,"gate","in"));
   assert(rrs_patch_link_count(g)==1);
   assert(rrs_patch_node_remove(g,"gate"));
   assert(rrs_patch_link_count(g)==0);
   assert(rrs_patch_node_count(g)==2);
   assert(!rrs_patch_node_find(g,"gate"));
   assert(rrs_patch_ab_switch_add(g,"ab",80,40,RR_SIGNAL_PCM,RR_SIGNAL_BOOL));
   assert(rrs_patch_noise_gate_add(g,"noise",100,40));
   const rrs_patch_node_t *ab=rrs_patch_node_find(g,"ab");
   const rrs_patch_node_t *noise=rrs_patch_node_find(g,"noise");
   assert(ab && ab->port_count==4);
   assert(noise && noise->port_count==3);
   assert(!strcmp(ab->ports[0].id,"A") && ab->ports[0].type==RR_SIGNAL_PCM);
   assert(!strcmp(ab->ports[2].id,"SELECT") && ab->ports[2].type==RR_SIGNAL_BOOL);
   assert(!strcmp(noise->ports[1].id,"THRESHOLD") && noise->ports[1].type==RR_SIGNAL_NUMBER);
   assert(rrs_patch_connect(g,"ab","OUT","noise","IN"));
   assert(!rrs_patch_connect(g,"noise","OUT","ab","A")); /* cycle */
   assert(!rrs_patch_ab_switch_add(g,"bad",0,0,RR_SIGNAL_ANY,RR_SIGNAL_BOOL));
   assert(!rrs_patch_node_find(g,"bad"));
   assert(rrs_patch_node_remove(g,"ab"));
   assert(rrs_patch_link_count(g)==0);
   rrs_patch_graph_free(g);
   puts("PASS: reusable C patchbay topology");
   return 0;
}
