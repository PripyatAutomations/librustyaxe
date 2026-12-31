/* SPDX-License-Identifier: GPL-2.0-only */
#include <librustyui/patchbay.wire.h>
#include <assert.h>
#include <stdio.h>
static void check(rrui_wire_route_t r,rrui_wire_point_t a,rrui_wire_point_t b,
                  const rrui_wire_obstacle_t *o,unsigned n) {
   assert(r.count>=2);
   assert(r.p[0].x==a.x && r.p[0].y==a.y);
   assert(r.p[r.count-1].x==b.x && r.p[r.count-1].y==b.y);
   assert(rrui_wire_route_clear(&r,o,n));
}
int main(void) {
   rrui_wire_point_t a={10,50},b={210,50};
   rrui_wire_obstacle_t wall[]={{80,0,120,100},{140,80,180,150}};
   rrui_wire_route_t r=rrui_wire_maze(a,RRUI_WIRE_EAST,b,RRUI_WIRE_WEST,wall,2,10,20,0,0,10000);
   check(r,a,b,wall,2);
   assert(r.count>=6);
   assert(r.p[1].x>a.x && r.p[1].y==a.y);
   assert(r.p[r.count-2].x<b.x && r.p[r.count-2].y==b.y);
   /* Close facing connectors should use a short cubic bridge, not a
    * six-segment U-shaped route far below both faceplates. */
   for (unsigned style=RRUI_WIRE_AUTO; style<=RRUI_WIRE_ROUTED; style++) {
      rrui_wire_route_t close=rrui_wire_route((rrui_wire_style_t)style,
         220.,80.,242.,80.,1,-1,200.,0.);
      assert(close.count==0);
   }
   /* Normal clearance still uses the compact orthogonal midline. */
   rrui_wire_route_t normal=rrui_wire_route(RRUI_WIRE_ROUTED,
      220.,80.,290.,80.,1,-1,200.,0.);
   assert(normal.count==4);
   assert(normal.p[1].y==80. && normal.p[2].y==80.);
   rrui_wire_point_t c={50,10},d={50,210};
   r=rrui_wire_maze(c,RRUI_WIRE_SOUTH,d,RRUI_WIRE_NORTH,NULL,0,10,20,0,0,10000);
   check(r,c,d,NULL,0);
   assert(r.count==2);
   assert(rrui_wire_route_distance(&r,55,100)==5.);
   r=rrui_wire_maze(a,RRUI_WIRE_EAST,b,RRUI_WIRE_WEST,wall,2,10,20,0,0,1);
   assert(!r.count);
   rrui_wire_obstacle_t blocked={15,40,35,60};
   r=rrui_wire_maze(a,RRUI_WIRE_EAST,b,RRUI_WIRE_WEST,&blocked,1,10,20,0,0,10000);
   assert(!r.count);
   /* A clear initial route is not necessarily the shortest one. When the
    * block-bottom U-turn is clear but a short upper aisle is also open,
    * choose the shorter aisle instead of dragging the cable needlessly. */
   rrui_wire_route_t detour=rrui_wire_route(RRUI_WIRE_ROUTED,
      10.,50.,210.,50.,1,1,200.,0.);
   assert(detour.count==6);
   double detour_length=rrui_wire_route_length(&detour);
   rrui_wire_route_t compact=rrui_wire_avoid(detour,
      10.,50.,210.,50.,1,1,0.,NULL,0);
   assert(compact.count>=2);
   assert(rrui_wire_route_clear(&compact,NULL,0));
   assert(rrui_wire_route_length(&compact)<detour_length*.6);
   /* Facing sockets retain their compact middle route when it is shortest. */
   rrui_wire_route_t facing=rrui_wire_route(RRUI_WIRE_ROUTED,
      10.,50.,210.,50.,1,-1,200.,0.);
   rrui_wire_route_t facing_best=rrui_wire_avoid(facing,
      10.,50.,210.,50.,1,-1,0.,NULL,0);
   assert(facing_best.count==facing.count);
   assert(rrui_wire_route_length(&facing_best)<=
          rrui_wire_route_length(&facing)+.001);
   puts("patchbay wire maze: PASS");
   return 0;
}
