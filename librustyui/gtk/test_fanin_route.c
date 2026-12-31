/* SPDX-License-Identifier: MIT */
/* Standalone regression: live and missing PCM fan-in must not alternate
 * red/cyan on top of one another or merge LEFT with RIGHT. */
#include <librustyui/gtk.patchbay.render-impl.h>
#include <math.h>
#include <stdio.h>
#include <stdbool.h>
typedef struct {
   const rr_gtk_graph_node_t *nodes;
   const rr_gtk_graph_edge_t *edges;
   unsigned count;
   unsigned seen;
   bool dangling;
} route_capture_t;
static void assert_full_wire(guint index,cairo_t *cr,gpointer user) {
   route_capture_t *test=user;
   cairo_path_t *path=cairo_copy_path_flat(cr);
   if (!path || path->status != CAIRO_STATUS_SUCCESS || index>=test->count) {
      test->dangling=true;
      if(path)cairo_path_destroy(path);
      return;
   }
   double start_x=0.,start_y=0.,end_x=0.,end_y=0.;
   bool have_start=false;
   for(int i=0;i<path->num_data;i+=path->data[i].header.length) {
      const cairo_path_data_t *p=&path->data[i];
      if(p->header.type!=CAIRO_PATH_MOVE_TO &&
         p->header.type!=CAIRO_PATH_LINE_TO) continue;
      if(!have_start) {
         start_x=p[1].point.x;start_y=p[1].point.y;
         have_start=true;
      }
      end_x=p[1].point.x;end_y=p[1].point.y;
   }
   const rr_gtk_graph_edge_t *edge=&test->edges[index];
   const rr_gtk_graph_node_t *source=&test->nodes[edge->from];
   const rr_gtk_graph_node_t *target=&test->nodes[edge->to];
   const rr_gtk_graph_port_t *from=&source->ports[edge->from_port];
   const rr_gtk_graph_port_t *to=&target->ports[edge->to_port];
   if(!have_start ||
      hypot(start_x-(source->x+from->x+6.),start_y-(source->y+from->y))>1. ||
      hypot(end_x-(target->x+to->x-6.),end_y-(target->y+to->y))>1.)
      test->dangling=true;
   test->seen++;
   cairo_path_destroy(path);
}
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
   /* Regression: three destinations sharing one output must each draw a
    * complete colored path. Trimming their common prefix produced isolated
    * colored dots in the Local/Remote trunk -> speaker/meter layouts. */
   rr_gtk_graph_port_t mono={
      .name="OUT",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.output=TRUE,
      .x=RR_GTK_GRAPH_NODE_W,.y=80.
   };
   rr_gtk_graph_port_t sink={
      .name="IN",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,.x=0.,.y=80.
   };
   rr_gtk_graph_node_t fanout[]={
      {.x=20.,.y=240.,.title="Trunk B",.ports=&mono,.port_count=1},
      {.x=650.,.y=20.,.title="Meter",.ports=&sink,.port_count=1},
      {.x=650.,.y=240.,.title="Speaker",.ports=&sink,.port_count=1},
      {.x=650.,.y=500.,.title="AF Waterfall",.ports=&sink,.port_count=1}
   };
   rr_gtk_graph_edge_t branches[]={
      {.from=0,.to=1,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=0,.to=3,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0}
   };
   route_capture_t capture={.nodes=fanout,.edges=branches,.count=3};
   cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1200,900);
   cairo_t *cr=cairo_create(surface);
   rr_gtk_graph_draw_cables_observe(cr,fanout,4,branches,3,assert_full_wire,&capture);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   if(capture.seen!=3 || capture.dangling)return 6;
   /* Live plus remembered/dashed sources feeding a common input must also
    * retain the entire path rather than showing an unattached red stub. */
   route_capture_t remembered={.nodes=nodes,.edges=edges,.count=4};
   surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1200,900);
   cr=cairo_create(surface);
   rr_gtk_graph_draw_cables_observe(cr,nodes,3,edges,4,
                                    assert_full_wire,&remembered);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   if(remembered.seen!=4 || remembered.dangling)return 7;
   /* Virtual switch outlets are separate graph nodes over one parent
    * face. Their cables must use separate return aisles even though the
    * endpoint nodes share the same visual position. */
   rr_gtk_graph_port_t outlet_top={
      .name="OUT1",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
      .output=TRUE,.x=RR_GTK_GRAPH_NODE_W,.y=146.
   };
   rr_gtk_graph_port_t outlet_bottom={
      .name="OUT2",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
      .output=TRUE,.x=RR_GTK_GRAPH_NODE_W,.y=176.
   };
   rr_gtk_graph_port_t trunk_ports[]={
      {.name="PIN1",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
       .output=FALSE,.x=RR_GTK_GRAPH_NODE_W,.y=146.},
      {.name="PIN2",.signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
       .output=FALSE,.x=RR_GTK_GRAPH_NODE_W,.y=176.}
   };
   rr_gtk_graph_node_t virtual_outlets[]={
      {.x=520.,.y=0.,.title="OUT1",.ports=&outlet_top,.port_count=1,
       .route_group="proc.utility.7"},
      {.x=520.,.y=0.,.title="OUT2",.ports=&outlet_bottom,.port_count=1,
       .route_group="proc.utility.7"},
      {.x=100.,.y=0.,.title="Trunk A",
       .ports=trunk_ports,.port_count=2}
   };
   rr_gtk_graph_edge_t virtual_edges[]={
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=1}
   };
   rr_gtk_graph_set_wire_style(FALSE,RRUI_WIRE_ROUTED);
   rrui_wire_route_t virtual_routes[2];
   for(unsigned i=0;i<2;i++) {
      virtual_routes[i]=rr_gtk_graph_wire_route(
         virtual_outlets,3,virtual_edges,2,i);
      if(virtual_routes[i].count<4)return 8;
   }
   double aisle_y[2]={-INFINITY,-INFINITY};
   for(unsigned i=0;i<2;i++)
      for(unsigned p=0;p<virtual_routes[i].count;p++)
         aisle_y[i]=fmax(aisle_y[i],virtual_routes[i].p[p].y);
   if(fabs(aisle_y[0]-aisle_y[1])<16.)return 9;
   /* A playback feed above an HQ mixer and a resampler below it
    * share a destination socket but must not share their long upstream
    * vertical run. The small terminal splice is still one PCM net. */
   rr_gtk_graph_node_t mixer_feeds[]={
      {.x=100.,.y=0.,.title="local.playback.hq",
       .ports=&mono,.port_count=1},
      {.x=100.,.y=440.,.title="local.resample.rx.hq",
       .ports=&mono,.port_count=1},
      {.x=760.,.y=220.,.title="local.mix.rx.hq",
       .ports=&sink,.port_count=1}
   };
   rr_gtk_graph_edge_t mixer_wires[]={
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0}
   };
   double top_offset=0.,bottom_offset=0.,top_lead=0.,bottom_lead=0.;
   if(!graph_wire_fanin_approach(mixer_feeds,3,mixer_wires,2,0,
                                &top_offset,&top_lead) ||
      !graph_wire_fanin_approach(mixer_feeds,3,mixer_wires,2,1,
                                &bottom_offset,&bottom_lead) ||
      fabs(top_offset-bottom_offset)<20.)
      return 10;
   rrui_wire_route_t mixer_a=rr_gtk_graph_wire_route(
      mixer_feeds,3,mixer_wires,2,0);
   rrui_wire_route_t mixer_b=rr_gtk_graph_wire_route(
      mixer_feeds,3,mixer_wires,2,1);
   if(mixer_a.count<3 || mixer_b.count<3)return 11;
   /* When both compact approaches clear obstacles, their first
    * vertical alleys must remain visibly distinct. */
   if(mixer_a.count==6 && mixer_b.count==6 &&
      fabs(mixer_a.p[1].x-mixer_b.p[1].x)<15.)return 12;
   /* Deconfliction must remove a long coincident segment without moving
    * either endpoint. This is a view-only splice: no graph mutation. */
   rrui_wire_route_t long_run={
      .p={{10.,40.},{70.,40.},{70.,240.},{260.,240.}},
      .count=4
   };
   rrui_wire_route_t overlapped={
      .p={{40.,120.},{70.,120.},{70.,200.},{180.,200.}},
      .count=4
   };
   if(!graph_route_overlap_peer(&long_run,&overlapped))return 13;
   rrui_wire_route_t detached=graph_route_separate_overlap(
      overlapped,&long_run,NULL,0);
   if(detached.count<=overlapped.count ||
      graph_route_overlap_peer(&detached,&long_run) ||
      hypot(detached.p[0].x-overlapped.p[0].x,
            detached.p[0].y-overlapped.p[0].y)>.01 ||
      hypot(detached.p[detached.count-1].x-
            overlapped.p[overlapped.count-1].x,
            detached.p[detached.count-1].y-
            overlapped.p[overlapped.count-1].y)>.01)return 14;
   /* A blocking face prevents a jog through the block; the original
    * route survives unchanged rather than drawing through geometry. */
   rrui_wire_obstacle_t forbidden[]={{78.,110.,90.,210.},
                                     {50.,110.,62.,210.}};
   rrui_wire_route_t blocked=graph_route_separate_overlap(
      overlapped,&long_run,forbidden,G_N_ELEMENTS(forbidden));
   if(blocked.count!=overlapped.count)return 15;
   /* Identical entire socket-to-socket runs retain short leads. Once
    * the overlap is avoided, no substantial coincident segment remains. */
   rrui_wire_route_t identical={
      .p={{100.,50.},{100.,200.}},.count=2
   };
   rrui_wire_route_t jogged=graph_route_separate_overlap(
      identical,&identical,NULL,0);
   if(jogged.count!=6 || graph_route_overlap_peer(&jogged,&identical))
      return 16;
   puts("PASS: distinct fan-in and sibling virtual-outlet cable aisles");
   return 0;
}
