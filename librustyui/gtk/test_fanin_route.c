/* SPDX-License-Identifier: MIT */
/* Standalone regression: live and missing PCM fan-in must not alternate
 * red/cyan on top of one another or merge LEFT with RIGHT. */
#include <librustyui/gtk.patchbay.render-impl.h>
#include <math.h>
#include <stdio.h>
int main(void) {
   rr_gtk_graph_port_t outputs[] = {
      {.name="L OUT",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
       .output=TRUE,.x=RR_GTK_GRAPH_NODE_W,.y=80.},
      {.name="R OUT",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
       .output=TRUE,.x=RR_GTK_GRAPH_NODE_W,.y=130.}
   };
   rr_gtk_graph_port_t inputs[] = {
      {.name="L IN",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.x=0.,.y=80.},
      {.name="R IN",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.x=0.,.y=130.}
   };
   rr_gtk_graph_node_t nodes[] = {
      {.x=160.,.y=0.,.title="local.playback",
       .ports=outputs,.port_count=2},
      {.x=160.,.y=300.,.title="missing decoder",.stale=TRUE,
       .ports=outputs,.port_count=2},
      {.x=560.,.y=180.,.title="local.mix.rx.lq",
       .ports=inputs,.port_count=2}
   };
   rr_gtk_graph_edge_t edges[] = {
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=1,.to_port=1},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0,.pending=TRUE},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=1,.to_port=1,.pending=TRUE}
   };
   rr_gtk_graph_set_wire_style(FALSE,RRUI_WIRE_ROUTED);
   rrui_wire_route_t routes[4];
   for(unsigned i=0;i<4;i++) {
      routes[i]=rr_gtk_graph_wire_route(nodes,3,edges,4,i);
      if(routes[i].count<3)return 1;
      if(fabs(routes[i].p[routes[i].count-1].x-
              (nodes[2].x+6.))>12.)return 2;
   }
   for(unsigned ear=0;ear<2;ear++) {
      const rrui_wire_route_t *live=&routes[ear],*dead=&routes[ear+2];
      const rrui_wire_point_t a=live->p[live->count-2];
      const rrui_wire_point_t b=dead->p[dead->count-2];
      if(hypot(a.x-b.x,a.y-b.y)<1.)return 3;
   }
   if(graph_wire_common_suffix(&routes[0],&routes[1])>0.01)return 4;
   if(graph_wire_common_suffix(&routes[2],&routes[3])>0.01)return 5;
   puts("PASS: distinct L/R live and missing mixer fan-in corridors");
   return 0;
}
