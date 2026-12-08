/* SPDX-License-Identifier: MIT */
#include "script.block.h"
#include "signal.gate.h"
#include <string.h>
static uint32_t pin_signal_type(rrs_type_t type) {
   if(type==RRS_BOOL)return RR_SIGNAL_BOOL;
   if(type==RRS_INT||type==RRS_FLOAT)return RR_SIGNAL_NUMBER;
   return RR_SIGNAL_ANY;
}
bool rrs_script_block_attach(rrs_patch_graph_t *graph,const char *id,
                             const rrs_script_block_t *block,double x,double y) {
   if(!graph||!id||!block||!rrs_patch_node_add(graph,id,x,y))return false;
   bool ok=true;
   for(size_t i=0;i<rrs_script_block_pin_count(block)&&ok;i++) {
      rrs_script_pin_t pin={0};
      ok=rrs_script_block_pin(block,i,&pin);
      if (ok) {
         rrs_patch_direction_t direction = pin.direction == RRS_SCRIPT_PIN_INPUT ? RRS_PATCH_INPUT : RRS_PATCH_OUTPUT;
         ok = pin.port_id ? rrs_patch_socket_add(graph,id,pin.port_id,pin_signal_type(pin.type),direction,pin.label)
                          : rrs_patch_port_add(graph,id,pin.name,pin_signal_type(pin.type),direction);
      }
   }
   if(!ok)rrs_patch_node_remove(graph,id);
   return ok;
}
bool rrs_script_block_receive(rrs_script_block_t *block,
                              const rrs_patch_link_t *link,rrs_patch_value_t value) {
   if(!block||!link||!value.valid||!value.data ||
      strcmp(link->to,rrs_script_block_id(block)))return false;
   rrs_script_pin_t pin={0};
   bool found=false;
   for(size_t i=0;i<rrs_script_block_pin_count(block);i++){
      if(rrs_script_block_pin(block,i,&pin) && !strcmp(pin.name,link->in)) {
         found=true;break;
      }
   }
   if(!found||pin.direction!=RRS_SCRIPT_PIN_INPUT||
       pin_signal_type(pin.type)!=value.type)return false;
   rrs_value_t *v=NULL;
   if(pin.type==RRS_BOOL&&value.bytes==sizeof(bool))
      v=rrs_boolean(*(const bool *)value.data);
   else if(pin.type==RRS_INT&&value.bytes==sizeof(int64_t))
      v=rrs_integer(*(const int64_t *)value.data);
   else if(pin.type==RRS_FLOAT&&value.bytes==sizeof(double))
      v=rrs_floating(*(const double *)value.data);
   if(!v)return false;
   bool ok=rrs_script_block_input(block,link->in,v);
   rrs_value_free(v);
   return ok;
}
