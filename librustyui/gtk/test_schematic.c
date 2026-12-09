/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.schematic.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
static int near(double a,double b) {
   return fabs(a-b)<.001;
}
int main(void) {
   const rrui_schematic_socket_t sockets[] = {
      {.socket_id=7,.label="IN",.direction=RRUI_PIN_INPUT,.signal_type=3},
      {.socket_id=11,.label="OUT",.direction=RRUI_PIN_OUTPUT,.signal_type=3}
   };
   const rrui_schematic_pin_t pins[] = {
      {.socket_id=7,.side=RRUI_PIN_TOP,.offset=.25},
      {.socket_id=11,.side=RRUI_PIN_RIGHT,.offset=.75}
   };
   const rrui_schematic_spec_t spec = {.symbol_ref="builtin:and",.pins=pins,.pin_count=2};
   rrui_schematic_node_t n={
      .id="amp",.label="Amplifier",
      .bounds={100.,200.,160.,120.},.spec=&spec,
      .sockets=sockets,.socket_count=2
   };
   rrui_wire_point_t p;
   rrui_wire_direction_t d;
   assert(rrui_schematic_terminal(&n,7,&p,&d));
   assert(near(p.x,140.) && near(p.y,200.) && d==RRUI_WIRE_NORTH);
   assert(rrui_schematic_terminal(&n,11,&p,&d));
   assert(near(p.x,260.) && near(p.y,290.) && d==RRUI_WIRE_EAST);
   n.quarter_turns=1;
   assert(rrui_schematic_terminal(&n,7,&p,&d));
   assert(near(p.x,260.) && near(p.y,230.) && d==RRUI_WIRE_EAST);
   assert(rrui_schematic_terminal(&n,11,&p,&d));
   assert(near(p.x,140.) && near(p.y,320.) && d==RRUI_WIRE_SOUTH);
   n.quarter_turns=2;
   assert(rrui_schematic_terminal(&n,7,&p,&d));
   assert(near(p.x,220.) && near(p.y,320.) && d==RRUI_WIRE_SOUTH);
   n.quarter_turns=3;
   assert(rrui_schematic_terminal(&n,7,&p,&d));
   assert(near(p.x,100.) && near(p.y,290.) && d==RRUI_WIRE_WEST);
   assert(!rrui_schematic_terminal(&n,999,&p,&d));
   cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA,NULL);
   cairo_t *cr=cairo_create(surface);
   rrui_gtk_schematic_draw(cr,&n,1,NULL,0,true);
   assert(cairo_status(cr)==CAIRO_STATUS_SUCCESS);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   assert(sockets[0].socket_id==7 && sockets[1].socket_id==11);
   puts("RustyUI schematic geometry: PASS");
   return 0;
}
