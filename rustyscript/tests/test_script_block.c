/* SPDX-License-Identifier: MIT */
#include "../script.block.h"
#include "../signal.gate.h"
#include <assert.h>
#include <string.h>
typedef struct { int calls; int64_t last; char instance[64], pin[64]; } output_t;
static void emitted(const char *instance,const char *pin,const rrs_value_t *v,void *user) {
   output_t *o=user;
   o->calls++;o->last=rrs_value_int(v);
   strcpy(o->instance,instance);strcpy(o->pin,pin);
}
static void test_numbered_script_pins(void) {
   const char *source =
      "event script.init {\n"
      " block.input(42, \"Same label\", \"bool\")\n"
      " block.output(7, \"Same label\", \"int\")\n"
      "}\n"
      "event block.pin {\n"
      " if (event.port_id == 42 && block.get(42)) {\n"
      "   block.set(7, 123)\n"
      " }\n"
      "}\n";
   output_t emitted_value = {0};
   rrs_script_block_t *b = rrs_script_block_new("numbered",source,emitted,&emitted_value);
   assert(b);
   rrs_patch_graph_t *g = rrs_patch_graph_new();
   assert(g && rrs_script_block_attach(g,"numbered",b,0,0));
   const rrs_patch_port_t *input = rrs_patch_socket_find(g,"numbered",42);
   assert(input && !strcmp(input->label,"Same label"));
   assert(rrs_patch_socket_find(g,"numbered",7));
   assert(rrs_patch_socket_set_label(g,"numbered",42,"New label"));
   rrs_patch_link_t cable = {0};
   strcpy(cable.to,"numbered");
   strcpy(cable.in,input->id);
   bool value = true;
   assert(rrs_script_block_receive(b,&cable,(rrs_patch_value_t){.type=RR_SIGNAL_BOOL,.valid=true,.data=&value,.bytes=sizeof(value)}));
   assert(emitted_value.calls == 1 && emitted_value.last == 123);
   assert(!strcmp(emitted_value.pin,"socket:7"));
   rrs_patch_graph_free(g);
   rrs_script_block_free(b);
}
int main(void) {
   test_numbered_script_pins();
   const char *source=
      "event script.init {\n"
      " block.input(\"trigger\",\"bool\")\n"
      " block.output(\"count\",\"int\")\n"
      "}\n"
      "event block.pin {\n"
      " if (event.value) {\n"
      "  block.set(\"count\", 1)\n"
      " }\n"
      "}\n";
   output_t a={0},b={0};
   rrs_script_block_t *one=rrs_script_block_new("script.1",source,emitted,&a);
   rrs_script_block_t *two=rrs_script_block_new("script.2",source,emitted,&b);
   assert(one&&two);
   assert(rrs_script_block_pin_count(one)==2);
   rrs_patch_graph_t *graph=rrs_patch_graph_new();
   assert(graph);
   assert(rrs_script_block_attach(graph,"script.1",one,20,20));
   assert(rrs_script_block_attach(graph,"script.2",two,120,20));
   const rrs_patch_node_t *node=rrs_patch_node_find(graph,"script.1");
   assert(node && node->port_count==2);
   assert(node->ports[0].type==RR_SIGNAL_BOOL && node->ports[0].direction==RRS_PATCH_INPUT);
   assert(node->ports[1].type==RR_SIGNAL_NUMBER && node->ports[1].direction==RRS_PATCH_OUTPUT);
   assert(!rrs_script_block_attach(graph,"script.1",one,10,10));
   rrs_patch_link_t wire={0};
   strcpy(wire.to,"script.1");
   strcpy(wire.in,"trigger");
   bool signal=true;
   rrs_patch_value_t delivery={.type=RR_SIGNAL_BOOL,.valid=true,
                               .data=&signal,.bytes=sizeof(signal)};
   assert(rrs_script_block_receive(one,&wire,delivery));
   assert(a.calls==1&&b.calls==0);
   assert(!rrs_script_block_receive(two,&wire,delivery));
   assert(b.calls==0); /* Even matching pin names cannot cross instances. */
   signal=false;
   assert(rrs_script_block_receive(one,&wire,delivery));
   assert(a.calls==1);
   signal=true;
   assert(!rrs_script_block_receive(two,&wire,(rrs_patch_value_t){
      .type=RR_SIGNAL_NUMBER,.valid=true,.data=&signal,.bytes=sizeof(signal)}));
   /* Subsequent checks start from the low state. */

   rrs_script_pin_t pin={0};
   assert(rrs_script_block_pin(one,0,&pin));
   assert(!strcmp(pin.name,"trigger")&&pin.direction==RRS_SCRIPT_PIN_INPUT&&pin.type==RRS_BOOL);
   rrs_value_t *on=rrs_boolean(true),*off=rrs_boolean(false);
   assert(rrs_script_block_input(one,"trigger",on));
   assert(a.calls==2&&b.calls==0&&!strcmp(a.instance,"script.1")&&!strcmp(a.pin,"count"));
   assert(rrs_script_block_input(one,"trigger",on));/* unchanged input does not retrigger */
   assert(a.calls==2);
   assert(rrs_script_block_input(two,"trigger",on));
   assert(a.calls==2&&b.calls==1&&!strcmp(b.instance,"script.2"));
   assert(rrs_script_block_input(one,"trigger",off));
   assert(a.calls==2);/* falling edge handler produces no output */
   assert(!rrs_script_block_input(one,"count",on));
   assert(!rrs_script_block_input(one,"unknown",on));
   rrs_value_free(on);rrs_value_free(off);
   rrs_patch_graph_free(graph);
   rrs_script_block_free(one);rrs_script_block_free(two);
   return 0;
}
