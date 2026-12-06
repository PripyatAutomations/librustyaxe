/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.trunk.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static bool page_exists(const rrs_patch_graph_t *g,uint32_t page) {
   for(size_t i=0;i<rrs_patch_page_count(g);i++) {
      const rrs_patch_page_t *p=rrs_patch_page_at(g,i);
      if(p && p->id==page)return true;
   }
   return false;
}
bool rrui_trunk_create(rrs_patch_graph_t *g,uint32_t page,
                       double x,double y,char a[RRS_PATCH_NAME_MAX],
                       char b[RRS_PATCH_NAME_MAX]) {
   if(!g || !a || !b || !isfinite(x) || !isfinite(y) ||
      !page_exists(g,page))return false;
   char left[RRS_PATCH_NAME_MAX],right[RRS_PATCH_NAME_MAX];
   unsigned number;
   for(number=1;number<1000000;number++) {
      snprintf(left,sizeof(left),"trunk.%u.A",number);
      snprintf(right,sizeof(right),"trunk.%u.B",number);
      if(!rrs_patch_node_find(g,left) && !rrs_patch_node_find(g,right))break;
   }
   if(number==1000000 || !rrs_patch_trunk_add(g,left,x,y,right,
                               x+RRUI_TRUNK_BLOCK_WIDTH+24.,y))return false;
   /* A and B start on Page 1 in the graph core. Moves to the selected
    * current page cannot fail here: both are fresh and unwired. */
   if(page!=1) {
      if(!rrs_patch_node_set_page(g,left,page) ||
         !rrs_patch_node_set_page(g,right,page)) {
         (void)rrs_patch_node_remove(g,left);
         return false;
      }
   }
   strcpy(a,left);strcpy(b,right);
   return true;
}
bool rrui_trunk_send_to_page(rrs_patch_graph_t *g,const char *id,
                             uint32_t destination) {
   return g && id && rrs_patch_trunk_peer(g,id) &&
      rrs_patch_node_set_page(g,id,destination);
}
bool rrui_trunk_block(const rrs_patch_graph_t *g,const char *id,
                      rrui_trunk_block_t *out) {
   if(!g || !id || !out)return false;
   const rrs_patch_node_t *n=rrs_patch_node_find(g,id);
   const char *peer=rrs_patch_trunk_peer(g,id);
   if(!n || !peer || n->port_count>RRS_PATCH_MAX_PORTS)return false;
   const rrs_patch_node_t *other=rrs_patch_node_find(g,peer);
   if(!other || other->port_count!=n->port_count)return false;
   rrui_trunk_block_t v={0};
   strcpy(v.id,id);strcpy(v.peer,peer);
   v.is_a=strcmp(id,peer)<0; /* UUID pair suffixes .A and .B */
   v.page_id=n->page_id;v.peer_page_id=other->page_id;
   v.x=n->x;v.y=n->y;v.width=RRUI_TRUNK_BLOCK_WIDTH;
   v.count=n->port_count;
   v.height=RRUI_TRUNK_HEADER_HEIGHT+
      v.count*RRUI_TRUNK_ROW_HEIGHT+RRUI_TRUNK_FOOTER_HEIGHT;
   for(size_t i=0;i<v.count;i++) {
      const rrs_patch_port_t *p=&n->ports[i];
      rrui_trunk_pin_t *dst=&v.pins[i];
      strcpy(dst->id,p->id);
      if(!rrs_patch_trunk_pin_label(g,id,p->id,dst->label))return false;
      dst->type=p->type;dst->role=p->role;
      dst->direction=p->direction;
      dst->spare=p->direction==RRS_PATCH_UNBOUND;
      dst->x=p->direction==RRS_PATCH_OUTPUT?v.width:
         p->direction==RRS_PATCH_INPUT?0.:v.width*.5;
      dst->y=RRUI_TRUNK_HEADER_HEIGHT+
         RRUI_TRUNK_ROW_HEIGHT*(i+.5);
   }
   *out=v;
   return true;
}
