/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.schematic.viewer.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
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
   /* Topology refresh follows stable node IDs, not array indices. */
   rrui_schematic_viewer_t *viewer=g_new0(rrui_schematic_viewer_t,1);
   viewer->scope=g_strdup("test/page1");
   rr_gtk_graph_node_t graph[2] = {
      {.x=20.,.y=30.,.title="Source"},
      {.x=300.,.y=30.,.title="Sink"}
   };
   const char *ids[]={"source","sink"};
   rr_gtk_graph_edge_t link={.from=0,.to=1,.kind=RR_GTK_GRAPH_NORMAL};
   assert(rrui_schematic_viewer_refresh(viewer,graph,ids,2,&link,1,NULL,NULL));
   assert(viewer->count==2 && viewer->edge_count==1);
   assert(viewer->edges[0].net_id != NULL);
   viewer->blocks[0].x=245.;
   viewer->nodes[0].bounds.x=245.;
   viewer->nodes[0].quarter_turns=3;
   rr_gtk_graph_node_t next[]={
      {.x=310.,.y=50.,.title="Sink revised"},
      {.x=30.,.y=40.,.title="Source revised"}
   };
   const char *reordered[]={"sink","source"};
   rr_gtk_graph_edge_t changed={.from=1,.to=0,.kind=RR_GTK_GRAPH_NORMAL};
   assert(rrui_schematic_viewer_refresh(viewer,next,reordered,2,&changed,1,NULL,NULL));
   assert(viewer->count==2 && viewer->edge_count==1);
   assert(near(viewer->blocks[1].x,245.));
   assert(viewer->nodes[1].quarter_turns==3);
   assert(!strcmp(viewer->nodes[1].label,"Source revised"));
   assert(viewer->history->len==1);
   viewer->blocks[1].x+=20.;
   viewer->nodes[1].bounds.x+=20.;
   rrui_schematic_layout_commit(viewer);
   assert(viewer->history->len==2);
   /* State-only updates must not invalidate the saved layout history. */
   assert(rrui_schematic_viewer_refresh(viewer,next,reordered,2,&changed,1,NULL,NULL));
   assert(viewer->history->len==2);
   assert(near(viewer->blocks[1].x,265.));
   /* Named typed sockets remain stable even if displayed port order changes. */
   const rr_gtk_graph_port_t source_ports[] = {
      {.name="TX",.output=TRUE,.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.socket_id=74}
   };
   const rr_gtk_graph_port_t sink_ports[] = {
      {.name="RX",.output=FALSE,.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.socket_id=81}
   };
   next[1].ports=source_ports;
   next[1].port_count=1;
   next[0].ports=sink_ports;
   next[0].port_count=1;
   changed.exact_ports=TRUE;
   changed.from_port=0;
   changed.to_port=0;
   assert(rrui_schematic_viewer_refresh(viewer,next,reordered,2,&changed,1,NULL,NULL));
   assert(viewer->edge_count==1);
   assert(viewer->edges[0].source_socket==74);
   assert(viewer->edges[0].target_socket==81);
   assert(!strcmp(viewer->edges[0].net_id,"source/74"));
   assert(near(viewer->blocks[1].x,265.));
   assert(viewer->nodes[1].quarter_turns==3);
   rrui_schematic_viewer_free(viewer);
   puts("RustyUI schematic geometry: PASS");
   return 0;
}
