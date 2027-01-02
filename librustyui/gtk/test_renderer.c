/* SPDX-License-Identifier: MIT */
/* Compile this as a standalone TU with GTK3 headers but no RustyRig headers.
 * A separate GTK program should be able to use exactly this API. */
#include <librustyui/gtk.patchbay.render-impl.h>
#include <librustyui/gtk.patchbay.owner.h>
#include <rustyscript/signal.gate.h>
_Static_assert((int)RRUI_GTK_PORT_ROLE_COS == (int)RR_SIGNAL_ROLE_COS,
               "COS role ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_BOOL == (int)RR_SIGNAL_BOOL,
               "boolean pin ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_NUMBER == (int)RR_SIGNAL_NUMBER,
               "numeric pin ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_PCM == (int)RR_SIGNAL_PCM,
               "PCM trunk ABI diverged from typed signal schema");
_Static_assert((int)RRUI_GTK_SIGNAL_IQ == (int)RR_SIGNAL_IQ,
               "IQ trunk ABI diverged from typed signal schema");

int main(void) {
   if (RR_GTK_GRAPH_NODE_W != 240 || RR_GTK_GRAPH_COMPACT_H != 168) {
      return 21;
   }
   /* Typed trunks must paint MESSAGE as MESSAGE, while an unassigned
    * socket remains independently hit-testable and amber/neutral. */
   rrui_trunk_block_t trunk={0};
   trunk.count=2;
   trunk.width=RRUI_TRUNK_BLOCK_WIDTH;
   trunk.height=RRUI_TRUNK_HEADER_HEIGHT+2*RRUI_TRUNK_ROW_HEIGHT+
                RRUI_TRUNK_FOOTER_HEIGHT;
   trunk.pins[0].type=RRUI_GTK_SIGNAL_MESSAGE;
   trunk.pins[0].direction=RRS_PATCH_OUTPUT;
   strcpy(trunk.pins[0].label,"MESSAGE OUT");
   trunk.pins[0].x=trunk.width;
   trunk.pins[0].y=96.;
   trunk.pins[1].type=RRUI_GTK_SIGNAL_ANY;
   trunk.pins[1].direction=RRS_PATCH_UNBOUND;
   trunk.pins[1].spare=true;
   strcpy(trunk.pins[1].label,"SPARE");
   trunk.pins[1].x=0.;
   trunk.pins[1].y=130.;
   rr_gtk_graph_node_t trunk_node={0};
   rr_gtk_graph_port_t trunk_ports[2]={0};
   if(!rr_gtk_graph_trunk_node(&trunk,&trunk_node,trunk_ports,2) ||
      trunk_ports[0].signal!=RR_GTK_GRAPH_SIGNAL_MESSAGE ||
      trunk_ports[0].unbound || !trunk_ports[0].output ||
      !trunk_ports[1].unbound ||
      trunk_ports[1].x!=trunk.pins[1].x ||
      trunk_ports[1].y!=trunk.pins[1].y ||
      rr_gtk_graph_port_style(&trunk_ports[0])!=RRUI_PATCH_MESSAGE)
      return 25;
   /* Even a matching display class cannot bypass trunk admission:
    * SPARE is direction/type-neutral, not a normal MESSAGE sink. */
   rr_gtk_graph_port_t pretend_message=trunk_ports[1];
   pretend_message.signal=RR_GTK_GRAPH_SIGNAL_MESSAGE;
   if(rr_gtk_graph_ports_compatible(&trunk_ports[0],&pretend_message))
      return 26;
   rr_gtk_graph_node_t baseline = {.title = "Basic block"};
   if (rr_gtk_graph_node_height(&baseline) != RR_GTK_GRAPH_COMPACT_H) {
      return 22;
   }
   rr_gtk_graph_node_t ptt_block = {.title = "Rig TX", .ptt_input = TRUE};
   if (rr_gtk_graph_node_height(&ptt_block) != RR_GTK_GRAPH_NODE_H) {
      return 24;
   }
   rr_gtk_graph_port_t bottom_port = {.name = "EXTRA", .y = 260.};
   rr_gtk_graph_node_t sizing[] = {
      {.title = "Basic", .hidden = FALSE},
      {.title = "Expanded", .notch_status = TRUE, .pcm_stats = TRUE},
      {.title = "Many ports", .ports = &bottom_port, .port_count = 1, .pcm_stats = TRUE}
   };
   if (rr_gtk_graph_node_height(&sizing[2]) < 314. ||
       rr_gtk_graph_max_node_height(sizing, G_N_ELEMENTS(sizing)) <
       rr_gtk_graph_node_height(&sizing[2])) {
      return 23;
   }
   /* Long UTF-8 captions grow vertically within a fixed envelope and
    * never mutate the typed socket coordinates. */
   rr_gtk_graph_port_t wrap_pin = {.name = "INPUT", .y = 80.};
   rr_gtk_graph_node_t wrap_node = {
      .title = "A very long equipment title with several separate words",
      .subtitle = "An unusually long description with additional words",
      .detail = "More information about the module and its configuration",
      .ports = &wrap_pin, .port_count = 1, .pcm_stats = TRUE
   };
   if (!rr_gtk_graph_wrap_captions(&wrap_node) ||
       rr_gtk_graph_node_height(&wrap_node) < 166. ||
       RRUI_TRUNK_BLOCK_WIDTH != RR_GTK_GRAPH_NODE_W) {
      return 25;
   }
   cairo_surface_t *wrap_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *wrap_cr = cairo_create(wrap_surface);
   /* A branch leaving or entering an electrical splice must keep its
    * first/last lead square; only bends farther along the cable may round. */
   const rrui_wire_route_t splice_route = {
      .p={{20.,20.},{60.,20.},{60.,60.}},.count=3
   };
   cairo_new_path(wrap_cr);
   graph_routed_path(wrap_cr,&splice_route,TRUE,FALSE);
   cairo_path_t *splice_path=cairo_copy_path(wrap_cr);
   gboolean splice_start_curved=FALSE;
   for(int pi=0;pi<splice_path->num_data;) {
      const cairo_path_data_t *d=&splice_path->data[pi];
      if(d->header.type==CAIRO_PATH_CURVE_TO)splice_start_curved=TRUE;
      pi+=d->header.length;
   }
   cairo_path_destroy(splice_path);
   if(splice_start_curved)return 47;
   cairo_new_path(wrap_cr);
   graph_routed_path(wrap_cr,&splice_route,FALSE,TRUE);
   splice_path=cairo_copy_path(wrap_cr);
   gboolean splice_end_curved=FALSE;
   for(int pi=0;pi<splice_path->num_data;) {
      const cairo_path_data_t *d=&splice_path->data[pi];
      if(d->header.type==CAIRO_PATH_CURVE_TO)splice_end_curved=TRUE;
      pi+=d->header.length;
   }
   cairo_path_destroy(splice_path);
   if(splice_end_curved)return 48;
   double wrapped = graph_wrapped_caption(wrap_cr,
      "A long caption with multiple words and an unbroken identifier",
      10., 10., 95., 40., 12., TRUE, FALSE);
   if (wrapped <= 15. || wrapped > 40.) {
      return 26;
   }
   const double wrap_height = rr_gtk_graph_node_height(&wrap_node);
   /* Typography is a view preference. Bounds grow with font size while the
    * saved terminal coordinate remains exactly where it was. */
   rr_gtk_graph_set_text_scale(1.25);
   if (fabs(rr_gtk_graph_text_scale() - 1.25) > .001 ||
       rr_gtk_graph_node_height(&wrap_node) <= wrap_height ||
       wrap_pin.y != 80.) {
      return 28;
   }
   rr_gtk_graph_draw(wrap_cr, &wrap_node, 1, NULL, 0);
   if (cairo_status(wrap_cr) != CAIRO_STATUS_SUCCESS) {
      return 29;
   }
   rr_gtk_graph_set_text_scale(2.);
   if (fabs(rr_gtk_graph_text_scale() - 1.5) > .001) {
      return 30;
   }
   rr_gtk_graph_set_text_scale(.6);
   if (fabs(rr_gtk_graph_text_scale() - .75) > .001) {
      return 31;
   }
   rr_gtk_graph_set_text_scale(1.);
   if (fabs(rr_gtk_graph_text_scale() - 1.) > .001 ||
       rr_gtk_graph_node_height(&wrap_node) != wrap_height) {
      return 32;
   }
   rr_gtk_graph_draw(wrap_cr, &wrap_node, 1, NULL, 0);
   wrap_node.detail = "Short";
   if (rr_gtk_graph_node_height(&wrap_node) != wrap_height ||
       wrap_pin.y != 80. || cairo_status(wrap_cr) != CAIRO_STATUS_SUCCESS) {
      return 27;
   }
   cairo_destroy(wrap_cr);
   cairo_surface_destroy(wrap_surface);
   /* Plug-in ports use the same rules as built-in block ports.
    * Generic controls cannot silently drive PTT or convert numeric data. */
   /* Multiway Output Switch is not an ordinary demux: its numbered output
    * sockets are separate stable child nodes, so its parent must not
    * accidentally paint a generic output over the face selector. */
   guint switch_ports_count=0;
   const rr_gtk_graph_port_t *switch_ports=
      rr_gtk_graph_utility_ports('Z',&switch_ports_count);
   if(switch_ports_count!=2 || !switch_ports ||
      g_strcmp0(switch_ports[0].name,"IN") ||
      g_strcmp0(switch_ports[1].name,"SELECT") ||
      switch_ports[0].output || switch_ports[1].output ||
      switch_ports[0].y<100. || switch_ports[1].y-switch_ports[0].y<32.)
      return 39;
   rr_gtk_graph_port_t number_out = {.name="VALUE", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER, .output=TRUE};
   rr_gtk_graph_port_t number_in = {.name="REDUCE dB", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER};
   rr_gtk_graph_port_t bool_in = {.name="ENABLE", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN};
   rr_gtk_graph_port_t ptt_in = {.name="PTT", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN, .role=RRUI_GTK_PORT_ROLE_PTT};
   rr_gtk_graph_port_t bool_out = {.name="ACTIVE", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN, .output=TRUE};
   if (!rr_gtk_graph_ports_compatible(&number_out, &number_in) ||
       rr_gtk_graph_ports_compatible(&number_out, &bool_in) ||
       rr_gtk_graph_ports_compatible(&bool_out, &ptt_in))
      return 8;
   /* Two socket hit circles overlap at reduced zoom. The actual closest
    * NUMBER socket wins and disabled rows retain direction ordinals. */
   rr_gtk_graph_port_t close_pins[] = {
      {.name="PCM", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .x=0., .y=60.},
      {.name="FREQ", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER, .x=0., .y=82.},
      {.name="OUT", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .output=TRUE, .x=240., .y=60.},
      {.name="Q", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER, .x=0., .y=104.}
   };
   guint input_ordinal = 0;
   if (rr_gtk_graph_nearest_port(close_pins, G_N_ELEMENTS(close_pins),
         0., 0., 0., 104., 32., &input_ordinal, NULL) != 3 || input_ordinal != 2)
      return 36;
   close_pins[1].disabled = TRUE;
   if (rr_gtk_graph_nearest_port(close_pins, G_N_ELEMENTS(close_pins),
         0., 0., 0., 104., 32., &input_ordinal, NULL) != 3 || input_ordinal != 2)
      return 37;
   rr_gtk_graph_port_t named_ptt = {.name="PTT INPUT", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN};
   if (rr_gtk_graph_ports_compatible(&bool_out, &named_ptt))
      return 38;
   rr_gtk_graph_port_t resolved = {0};
   rr_gtk_graph_node_t numeric = {.title="control.test", .io=RR_GTK_GRAPH_IO_SOURCE};
   rr_gtk_graph_node_t oscillator = {.title="osc.1", .io=RR_GTK_GRAPH_IO_SOURCE, .stereo_pins=TRUE};
   rr_gtk_graph_node_t tx = {.title="rig.tx", .io=RR_GTK_GRAPH_IO_SINK, .ptt_input=TRUE};
   if (!graph_suggestion_port(&numeric, TRUE, 0, &resolved) ||
       resolved.signal != RR_GTK_GRAPH_SIGNAL_NUMBER || strcmp(resolved.name, "VALUE") ||
       graph_suggestion_port(&numeric, FALSE, 0, &resolved) ||
       graph_suggestion_port(&numeric, TRUE, 1, &resolved)) {
      return 32;
   }
   if (!graph_suggestion_port(&oscillator, FALSE, 2, &resolved) ||
       resolved.signal != RR_GTK_GRAPH_SIGNAL_NUMBER || strcmp(resolved.name, "WAVE") ||
       graph_suggestion_port(&oscillator, FALSE, 3, &resolved)) {
      return 33;
   }
   if (!graph_suggestion_port(&tx, FALSE, 1, &resolved) ||
       resolved.role != RRUI_GTK_PORT_ROLE_PTT ||
       rr_gtk_graph_ports_compatible(&number_out, &resolved)) {
      return 34;
   }
   rr_gtk_graph_port_t cos_port = {.name="COS", .signal=RR_GTK_GRAPH_SIGNAL_BOOLEAN, .output=TRUE};
   rr_gtk_graph_port_t serial_port = {.name="DATA", .signal=RR_GTK_GRAPH_SIGNAL_SERIAL};
   if (rr_gtk_graph_port_style(&bool_out) != RRUI_PATCH_NUMBER ||
       rr_gtk_graph_port_style(&ptt_in) != RRUI_PATCH_PTT ||
       rr_gtk_graph_port_style(&cos_port) != RRUI_PATCH_COS ||
       rr_gtk_graph_port_style(&serial_port) != RRUI_PATCH_SERIAL) {
      return 35;
   }
   number_in.disabled=TRUE;
   if (rr_gtk_graph_ports_compatible(&number_out,&number_in)) return 9;
   /*
    * Reproduce the crowded local.chat.mix + playback -> RX mixer layout.
    * Stereo channels must leave on distinct, straight terminal runs;
    * unrelated bundles get separate vertical aisles, independent of the
    * incidental order in which the graph snapshot lists its links.
    */
   rr_gtk_graph_port_t outputs[] = {
      {.name="L", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .output=TRUE,
       .x=RR_GTK_GRAPH_NODE_W, .y=90.},
      {.name="R", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .output=TRUE,
       .x=RR_GTK_GRAPH_NODE_W, .y=130.}
   };
   rr_gtk_graph_port_t inputs[] = {
      {.name="L", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .x=0., .y=90.},
      {.name="R", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .x=0., .y=130.}
   };
   rr_gtk_graph_node_t crowded[] = {
      {.x=174., .y=0., .title="local.chat.mix",
       .ports=outputs, .port_count=G_N_ELEMENTS(outputs)},
      {.x=151., .y=201., .title="local.playback.hq",
       .ports=outputs, .port_count=G_N_ELEMENTS(outputs)},
      {.x=532., .y=201., .title="local.mix.rx.hq",
       .ports=inputs, .port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t stereo_edges[] = {
      {.from=0, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0},
      {.from=0, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=1, .to_port=1},
      {.from=1, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0},
      {.from=1, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=1, .to_port=1}
   };
   rr_gtk_graph_set_wire_style(FALSE, RRUI_WIRE_ROUTED);
   rrui_wire_route_t aisles[4];
   for (guint i = 0; i < G_N_ELEMENTS(stereo_edges); i++) {
      aisles[i] = rr_gtk_graph_wire_route(crowded, G_N_ELEMENTS(crowded),
          stereo_edges, G_N_ELEMENTS(stereo_edges), i);
      if (aisles[i].count < 4) {
         return 16;
      }
      if (aisles[i].p[1].x - aisles[i].p[0].x < 24. ||
          aisles[i].p[aisles[i].count - 1].x -
          aisles[i].p[aisles[i].count - 2].x < 24.) {
         return 17;
      }
   }
   if (fabs(aisles[0].p[1].x - aisles[1].p[1].x) < 9. ||
       fabs(aisles[2].p[1].x - aisles[3].p[1].x) < 9.) {
      return 18;
   }
   if (MIN(aisles[0].p[1].x, aisles[1].p[1].x) -
       MAX(aisles[2].p[1].x, aisles[3].p[1].x) < 16.) {
      return 19;
   }
   /* Trunk A and B both supply L/R into the same speaker.hq.
    * Give each producing block its own turn aisle in source-Y order,
    * and keep that block's L/R turns independent. The physical PCM
    * endpoints and shared final socket lead remain unchanged. */
   rr_gtk_graph_node_t speaker_nodes[] = {
      {.x=0.,.y=0.,.title="trunk A",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=0.,.y=240.,.title="trunk B",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=820.,.y=140.,.title="local.dsp0.speaker.hq",
       .ports=inputs,.port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t speaker_edges[] = {
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=1,.to_port=1},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=1,.to_port=1}
   };
   rrui_wire_route_t speaker_routes[4];
   for(unsigned i=0;i<4;i++) {
      speaker_routes[i]=rr_gtk_graph_wire_route(speaker_nodes,3,
         speaker_edges,4,i);
      if(speaker_routes[i].count!=6)return 52;
   }
   /* The upper producer turns nearer the destination; the lower
    * producer turns earlier, without four coincident vertical legs. */
   const double upper_mid=MIN(speaker_routes[0].p[1].x,
                              speaker_routes[1].p[1].x);
   const double lower_mid=MAX(speaker_routes[2].p[1].x,
                              speaker_routes[3].p[1].x);
   if(upper_mid-lower_mid<48. ||
      fabs(speaker_routes[0].p[1].x-speaker_routes[1].p[1].x)<16. ||
      fabs(speaker_routes[2].p[1].x-speaker_routes[3].p[1].x)<16.)
      return 53;
   /* Geometry fingerprints stay fixed-size even for dense graphs;
    * moving any obstacle must invalidate the cached route. */
   rrui_wire_obstacle_t sample_obstacles[2]={
      {10.,20.,30.,40.},{50.,60.,70.,80.}
   };
   GBytes *fingerprint_a=graph_route_key(sample_obstacles,2,
      0.,0.,100.,100.,1,-1,150.,24.,RRUI_WIRE_ROUTED);
   sample_obstacles[1].left+=1.;
   GBytes *fingerprint_b=graph_route_key(sample_obstacles,2,
      0.,0.,100.,100.,1,-1,150.,24.,RRUI_WIRE_ROUTED);
   if(g_bytes_get_size(fingerprint_a)!=16u ||
      g_bytes_get_size(fingerprint_b)!=16u ||
      g_bytes_equal(fingerprint_a,fingerprint_b))
      return 51;
   g_bytes_unref(fingerprint_a);
   g_bytes_unref(fingerprint_b);
   /* A render pass computes recursive prerequisite routes only once.
     * A subsequent redraw receives a fresh geometry-scoped cache. */
    graph_route_pass_t pass={
       .nodes=crowded,.edges=stereo_edges,
       .count=G_N_ELEMENTS(crowded),
       .edge_count=G_N_ELEMENTS(stereo_edges),
       .routes=g_new0(rrui_wire_route_t,G_N_ELEMENTS(stereo_edges)),
       .ready=g_new0(guint8,G_N_ELEMENTS(stereo_edges))
    };
    graph_route_pass_t *old_pass=graph_route_pass;
    graph_route_pass=&pass;
    rrui_wire_route_t cached_last=rr_gtk_graph_wire_route(
       crowded,G_N_ELEMENTS(crowded),stereo_edges,
       G_N_ELEMENTS(stereo_edges),3);
    if(cached_last.count<2 || !pass.ready[3])return 49;
    rrui_wire_route_t cached_again=rr_gtk_graph_wire_route(
       crowded,G_N_ELEMENTS(crowded),stereo_edges,
       G_N_ELEMENTS(stereo_edges),3);
    if(cached_again.count!=cached_last.count ||
       memcmp(&cached_again,&cached_last,sizeof(cached_last)))return 50;
    graph_route_pass=old_pass;
    g_free(pass.ready);
    g_free(pass.routes);
    /* Distinct producers approach along separate aisles, then meet
    * at ONE physical splice 34 logical units before the L or R input.
    * The shared terminal lead is painted once, not once per producer. */
   if (aisles[0].count != 6 || aisles[2].count != 6 ||
       fabs(aisles[0].p[3].y - aisles[2].p[3].y) < 10. ||
       fabs(aisles[0].p[4].x - aisles[2].p[4].x) > .01 ||
       fabs(aisles[0].p[4].y - aisles[2].p[4].y) > .01 ||
       fabs(aisles[0].p[5].x - aisles[2].p[5].x) > .01 ||
       fabs(aisles[0].p[4].x - aisles[0].p[5].x) < 25. ||
       !graph_edge_same_destination_socket(&stereo_edges[0],&stereo_edges[2]) ||
       graph_edge_same_destination_socket(&stereo_edges[0],&stereo_edges[3])) {
      return 21;
   }
   rr_gtk_graph_edge_t reordered[] = {
      stereo_edges[3], stereo_edges[1], stereo_edges[0], stereo_edges[2]
   };
   rrui_wire_route_t unchanged = rr_gtk_graph_wire_route(crowded,
       G_N_ELEMENTS(crowded), reordered, G_N_ELEMENTS(reordered), 2);
   if (unchanged.count != aisles[0].count ||
       fabs(unchanged.p[1].x - aisles[0].p[1].x) > .01) {
      return 20;
   }
   /* Typed CV/IQ sockets cannot inherit PCM splice routing just because
    * a pair of edges reaches the same node. */
   rr_gtk_graph_port_t cv_out = {
      .name="CV", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER,
      .output=TRUE, .x=RR_GTK_GRAPH_NODE_W, .y=90.
   };
   rr_gtk_graph_port_t cv_in = {
      .name="SELECT", .signal=RR_GTK_GRAPH_SIGNAL_NUMBER,
      .x=0., .y=90.
   };
   rr_gtk_graph_node_t cv_nodes[] = {
      {.x=0., .y=0., .ports=&cv_out, .port_count=1},
      {.x=0., .y=240., .ports=&cv_out, .port_count=1},
      {.x=500., .y=0., .ports=&cv_in, .port_count=1}
   };
   rr_gtk_graph_edge_t cv_edges[] = {
      {.from=0, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0},
      {.from=1, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0}
   };
   double cv_offset=0., cv_x=0.;
   if (graph_edge_pcm(cv_nodes, G_N_ELEMENTS(cv_nodes), &cv_edges[0]) ||
       graph_wire_fanin_approach(cv_nodes, G_N_ELEMENTS(cv_nodes),
           cv_edges, G_N_ELEMENTS(cv_edges), 0, &cv_offset, &cv_x))
      return 41;
   /* A multi-producer input should splice upstream enough to avoid
    * running every producer almost to the destination before joining. */
   rr_gtk_graph_node_t fanin_nodes[] = {
      {.x=0.,.y=0.,.title="source A",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=0.,.y=220.,.title="source B",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=560.,.y=100.,.title="shared input",
       .ports=inputs,.port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t fanin_edges[] = {
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=1,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0}
   };
   double fanin_offset=0.,fanin_x=0.;
   if(!graph_wire_fanin_approach(fanin_nodes,G_N_ELEMENTS(fanin_nodes),
         fanin_edges,G_N_ELEMENTS(fanin_edges),0,&fanin_offset,&fanin_x) ||
      fabs(fanin_x-64.)>.01)
      return 42;
   /* A saved inactive route beside a live route must approach the
    * shared socket on separate lanes until the final short terminal. */
   fanin_edges[1].pending=TRUE;
   if(!graph_wire_fanin_approach(fanin_nodes,G_N_ELEMENTS(fanin_nodes),
         fanin_edges,G_N_ELEMENTS(fanin_edges),0,&fanin_offset,&fanin_x) ||
      fabs(fanin_x-12.)>.01)
      return 49;
   fanin_edges[1].pending=FALSE;
   rr_gtk_graph_node_t fanin_three_nodes[] = {
      fanin_nodes[0],fanin_nodes[1],
      {.x=0.,.y=440.,.title="source C",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      fanin_nodes[2]
   };
   rr_gtk_graph_edge_t fanin_three_edges[] = {
      fanin_edges[0],fanin_edges[1],
      {.from=2,.to=3,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0}
   };
   if(!graph_wire_fanin_approach(fanin_three_nodes,
         G_N_ELEMENTS(fanin_three_nodes),fanin_three_edges,
         G_N_ELEMENTS(fanin_three_edges),0,&fanin_offset,&fanin_x) ||
      fabs(fanin_x-80.)>.01)
      return 43;
   /* A filter above a waterfall has reverse-facing sockets, but the
    * 20px gap between the blocks is a usable cable aisle. Do not route
    * both output branches around the bottom of the entire waterfall. */
   rr_gtk_graph_node_t reverse_nodes[] = {
      {.x=560.,.y=0.,.title="Low-pass Filter",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=380.,.y=188.,.title="AF Waterfall",
       .ports=inputs,.port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t reverse_edges[] = {
      {.from=0,.to=1,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=0,.to=1,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=1}
   };
   rrui_wire_route_t reverse_routes[2];
   const double reverse_x0=reverse_nodes[0].x+outputs[0].x+6.;
   const double reverse_bottom=MAX(
      reverse_nodes[0].y+rr_gtk_graph_node_height(&reverse_nodes[0]),
      reverse_nodes[1].y+rr_gtk_graph_node_height(&reverse_nodes[1]));
   for(guint i=0;i<G_N_ELEMENTS(reverse_edges);i++) {
      const rr_gtk_graph_port_t *target=&inputs[i];
      const double reverse_x1=reverse_nodes[1].x+target->x-6.;
      const double reverse_y0=reverse_nodes[0].y+outputs[0].y;
      const double reverse_y1=reverse_nodes[1].y+target->y;
      rrui_wire_route_t old_detour=rrui_wire_route(RRUI_WIRE_ROUTED,
         reverse_x0,reverse_y0,reverse_x1,reverse_y1,1,-1,
         reverse_bottom,0.);
      reverse_routes[i]=rr_gtk_graph_wire_route(reverse_nodes,
         G_N_ELEMENTS(reverse_nodes),reverse_edges,
         G_N_ELEMENTS(reverse_edges),i);
      if(reverse_routes[i].count<4 ||
         rrui_wire_route_length(&reverse_routes[i]) >=
            rrui_wire_route_length(&old_detour)*.9)
         return 44;
      gboolean uses_between_block_aisle=FALSE;
      const double aisle_y=reverse_nodes[0].y+
         rr_gtk_graph_node_height(&reverse_nodes[0])+10.;
      for(guint j=1;j<reverse_routes[i].count;j++) {
         const rrui_wire_point_t a=reverse_routes[i].p[j-1];
         const rrui_wire_point_t b=reverse_routes[i].p[j];
         if(fabs(a.y-aisle_y)<.01 && fabs(b.y-aisle_y)<.01)
            uses_between_block_aisle=TRUE;
      }
      if(!uses_between_block_aisle)
         return 45;
   }
   /* Independent nets may not cross or occupy the same cable aisle.
    * The second route must reserve a full 16px corridor around the first,
    * even though neither endpoint socket is shared. */
   rr_gtk_graph_node_t separated_nodes[] = {
      {.x=0.,.y=0.,.title="upper source",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=0.,.y=240.,.title="lower source",
       .ports=outputs,.port_count=G_N_ELEMENTS(outputs)},
      {.x=620.,.y=240.,.title="lower sink",
       .ports=inputs,.port_count=G_N_ELEMENTS(inputs)},
      {.x=620.,.y=0.,.title="upper sink",
       .ports=inputs,.port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t separated_edges[] = {
      {.from=0,.to=2,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0},
      {.from=1,.to=3,.kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE,.from_port=0,.to_port=0}
   };
   rrui_wire_route_t separated_a=rr_gtk_graph_wire_route(
      separated_nodes,G_N_ELEMENTS(separated_nodes),separated_edges,
      G_N_ELEMENTS(separated_edges),0);
   rrui_wire_route_t separated_b=rr_gtk_graph_wire_route(
      separated_nodes,G_N_ELEMENTS(separated_nodes),separated_edges,
      G_N_ELEMENTS(separated_edges),1);
   rrui_wire_obstacle_t separated_boxes[RRUI_WIRE_MAX_POINTS-1];
   unsigned separated_count=0;
   for(guint i=1;i<separated_a.count;i++) {
      const rrui_wire_point_t p=separated_a.p[i-1],q=separated_a.p[i];
      if(fabs(p.x-q.x)<.01)
         separated_boxes[separated_count++]=(rrui_wire_obstacle_t){
            p.x-8.,MIN(p.y,q.y)-8.,p.x+8.,MAX(p.y,q.y)+8.};
      else if(fabs(p.y-q.y)<.01)
         separated_boxes[separated_count++]=(rrui_wire_obstacle_t){
            MIN(p.x,q.x)-8.,p.y-8.,MAX(p.x,q.x)+8.,p.y+8.};
   }
   if(separated_a.count<2 || separated_b.count<2 ||
      !rrui_wire_route_clear(&separated_b,separated_boxes,separated_count))
      return 46;
   /* Different destination columns can still share a long cable aisle.
    * Their midpoints differ by >38px, so comparing centers alone misses
    * the collision until a block is nudged sideways. */
   rr_gtk_graph_node_t offset_columns[] = {
      {.x=0., .y=0., .title="local.playback",
       .ports=outputs, .port_count=G_N_ELEMENTS(outputs)},
      {.x=80., .y=220., .title="local.ui.sounds",
       .ports=outputs, .port_count=G_N_ELEMENTS(outputs)},
      {.x=550., .y=180., .title="local.mix.rx.lq",
       .ports=inputs, .port_count=G_N_ELEMENTS(inputs)},
      {.x=650., .y=0., .title="local.ui.sounds.hq",
       .ports=inputs, .port_count=G_N_ELEMENTS(inputs)}
   };
   rr_gtk_graph_edge_t offset_links[] = {
      {.from=0, .to=2, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0},
      {.from=1, .to=3, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0}
   };
   double offset_mid=0.;
   if (!graph_wire_forward_audio_midpoint(offset_columns,
           G_N_ELEMENTS(offset_columns), &offset_links[0],
           &offset_mid, NULL, NULL) ||
       graph_wire_bundle_shift(offset_columns, G_N_ELEMENTS(offset_columns),
           offset_links, G_N_ELEMENTS(offset_links), 0, offset_mid) < 20.) {
      return 39;
   }
   /* Moving either source a small horizontal amount must not collapse the
    * independent routes into one visually connected cable. */
   offset_columns[1].x += 3.;
   if (graph_wire_bundle_shift(offset_columns, G_N_ELEMENTS(offset_columns),
           offset_links, G_N_ELEMENTS(offset_links), 0, offset_mid) < 20.) {
      return 40;
   }
   /* One mono output feeding both ears is one source socket. The
    * two destination edges must share their initial cable stem. */
   rr_gtk_graph_port_t mono_out = {
      .name="MONO OUT", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO,
      .output=TRUE, .x=RR_GTK_GRAPH_NODE_W, .y=RR_GTK_GRAPH_PIN_MONO_Y
   };
   rr_gtk_graph_port_t stereo_in[] = {
      {.name="L IN", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .x=0., .y=80.},
      {.name="R IN", .signal=RR_GTK_GRAPH_SIGNAL_AUDIO, .x=0., .y=116.}
   };
   rr_gtk_graph_node_t mono_fanout[] = {
      {.x=0., .y=40., .title="mono", .ports=&mono_out,
       .port_count=1, .stereo_pins=FALSE},
      {.x=420., .y=0., .title="stereo", .ports=stereo_in,
       .port_count=2, .stereo_pins=TRUE}
   };
   rr_gtk_graph_edge_t mono_edges[] = {
      {.from=0, .to=1, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=0},
      {.from=0, .to=1, .kind=RR_GTK_GRAPH_NORMAL,
       .exact_ports=TRUE, .from_port=0, .to_port=1}
   };
   if (!graph_edge_same_source_socket(mono_fanout, &mono_edges[0], &mono_edges[1])) {
      return 28;
   }
   rrui_wire_route_t mono_route_a = rr_gtk_graph_wire_route(
      mono_fanout, G_N_ELEMENTS(mono_fanout), mono_edges, 2, 0);
   rrui_wire_route_t mono_route_b = rr_gtk_graph_wire_route(
      mono_fanout, G_N_ELEMENTS(mono_fanout), mono_edges, 2, 1);
   if (graph_wire_common_prefix(&mono_route_a, &mono_route_b) < 24.) {
      return 29;
   }
   /* An unavailable second source is still a separate mixer input.
    * It may meet the solid L/R net at a splice, but the inactive and live
    * approach lanes must not run exactly on top of one another. */
   stereo_edges[2].pending=TRUE;
   stereo_edges[3].pending=TRUE;
   crowded[1].stale=TRUE;
   rrui_wire_route_t live_left=rr_gtk_graph_wire_route(crowded,3,stereo_edges,4,0);
   rrui_wire_route_t dead_left=rr_gtk_graph_wire_route(crowded,3,stereo_edges,4,2);
   rrui_wire_route_t live_right=rr_gtk_graph_wire_route(crowded,3,stereo_edges,4,1);
   rrui_wire_route_t dead_right=rr_gtk_graph_wire_route(crowded,3,stereo_edges,4,3);
   if(live_left.count<3 || dead_left.count<3 ||
      live_right.count<3 || dead_right.count<3) return 33;
   if(fabs(live_left.p[live_left.count-2].x-
           dead_left.p[dead_left.count-2].x)<.01 &&
      fabs(live_left.p[live_left.count-2].y-
           dead_left.p[dead_left.count-2].y)<.01) return 34;
   if(fabs(live_right.p[live_right.count-2].x-
           dead_right.p[dead_right.count-2].x)<.01 &&
      fabs(live_right.p[live_right.count-2].y-
           dead_right.p[dead_right.count-2].y)<.01) return 35;
   /* A shared destination tail is a true fan-in; L and R remain distinct. */
   if(graph_wire_common_suffix(&live_left,&live_right)>.01) return 36;
   stereo_edges[2].pending=FALSE;
   stereo_edges[3].pending=FALSE;
   crowded[1].stale=FALSE;
   rr_gtk_graph_set_wire_style(FALSE, RRUI_WIRE_AUTO);
   rr_gtk_graph_set_appearance("hybrid", "subtle");
   rr_gtk_graph_set_wire_sag(25.);
   rr_gtk_graph_set_shadows(2., 12., 2.5, 10.);
   rr_gtk_graph_set_shadows_enabled(FALSE);
   if (rr_gtk_graph_shadows_enabled()) return 4;
   double bs = 0., bo = 0., ws = 0., wo = 0.;
   rr_gtk_graph_get_shadows(&bs, &bo, &ws, &wo);
   if (bs != 2. || bo != 12. || ws != 2.5 || wo != 10.) return 5;
   rr_gtk_graph_set_shadows_enabled(TRUE);
   if (!rr_gtk_graph_shadows_enabled()) return 6;
   rr_gtk_graph_get_shadows(&bs, &bo, &ws, &wo);
   if (bs != 2. || bo != 12. || ws != 2.5 || wo != 10.) return 7;
   guint notch_count = 0;
   const rr_gtk_graph_port_t *notch = rr_gtk_graph_utility_ports('F', &notch_count);
   if (!notch || notch_count != 5 ||
       notch[0].x != 0. || notch[1].x != 0. || notch[2].x != 0. ||
       notch[3].x != RR_GTK_GRAPH_NODE_W ||
       notch[4].x != RR_GTK_GRAPH_NODE_W)
      return 2;
   rr_gtk_graph_node_t notch_node = {
      .x = 12., .y = 20., .title = "Beep Buster\\n-30 dB · IDLE",
      .subtitle = "proc.utility.3", .shape = RR_GTK_GRAPH_SHAPE_RECT,
      .notch_status = TRUE, .ports = notch, .port_count = notch_count
   };
   rr_gtk_graph_node_t node = {
      .x = 12., .y = 20., .title = "Reusable block",
      .shape = RR_GTK_GRAPH_SHAPE_RECT,
      .pcm_stats = TRUE, .pcm_stats_known = TRUE,
      .pcm_queue_ms = 40, .pcm_dropped_frames = 2, .pcm_underruns = 1,
      .pcm_queue_range_known = TRUE, .pcm_queue_min_ms = 20, .pcm_queue_max_ms = 100
   };
   rr_gtk_graph_port_t measured_port = {
      .name = "AUDIO IN", .signal = RR_GTK_GRAPH_SIGNAL_AUDIO,
      .x = 0., .y = 150.
   };
   node.ports = &measured_port;
   node.port_count = 1;
   if(graph_port_full_height(&node,0)) return 13;
   measured_port.gain_slider=TRUE;
   if(!graph_port_full_height(&node,0)) return 14;
   rr_gtk_graph_port_t spaced[]={
      {.output=FALSE},{.output=FALSE},{.output=TRUE},
      {.output=FALSE},{.output=TRUE}};
   rr_gtk_graph_ports_space_evenly(spaced,G_N_ELEMENTS(spaced),75.,32.);
   if(spaced[0].y!=75. || spaced[1].y!=107. ||
      spaced[2].y!=75. || spaced[3].y!=139. ||
      spaced[4].y!=107.) return 15;
   rr_gtk_graph_node_t compact_pcm = {
      .shape = RR_GTK_GRAPH_SHAPE_RECT, .gain_pins = TRUE,
      .stereo_pins = TRUE, .pcm_stats = TRUE
   };
   if (!rr_gtk_graph_compact_pcm_face(&compact_pcm) ||
       rr_gtk_graph_node_height(&compact_pcm) != RR_GTK_GRAPH_PIN_R_Y + 35.) {
      return 22;
   }
   compact_pcm.stereo_pins = FALSE;
   if (rr_gtk_graph_node_height(&compact_pcm) != RR_GTK_GRAPH_PIN_MONO_Y + 35.) {
      return 23;
   }
   rr_gtk_graph_node_t compact = node;
   compact.pcm_stats = FALSE;
   if (rr_gtk_graph_node_height(&node) < rr_gtk_graph_node_height(&compact) + 30.)
      return 11;
   notch_node.pcm_stats = TRUE;
   if (rr_gtk_graph_node_height(&notch_node) < rr_gtk_graph_status_panel_y(&notch_node) + 100.)
      return 12;
   cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *cr = cairo_create(surface);
   rr_gtk_graph_draw(cr, &node, 1, NULL, 0);
   rr_gtk_graph_draw(cr, &notch_node, 1, NULL, 0);
   /* Full-width headers remain selectable to the right of the label.
    * The header lives in the reserved strip above the rig's blocks. */
   rrui_gtk_patch_owner_frame_t group = {.x=4., .y=4., .width=290., .height=250.};
   if (!rrui_gtk_patch_owner_header_hit(&group, 280., 14.) ||
       rrui_gtk_patch_owner_header_hit(&group, 298., 14.))
      return 10;
   rrui_gtk_patch_owner_draw_detail(cr, &group, "rig0", "Rig Zero",
                                     "Full width group heading", FALSE, TRUE);

   /* Both normal and vertical patchbays use the same translucent red
    * background behind an inactive block. It is not drawn for live ones.
    * Sample outside the faceplate, inside the 10px backplate region. */
   cairo_surface_t *inactive = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 320, 320);
   cairo_t *inactive_cr = cairo_create(inactive);
   rr_gtk_graph_node_t stopped = node;
   stopped.stale = TRUE;
   rr_gtk_graph_draw(inactive_cr, &stopped, 1, NULL, 0);
   cairo_surface_flush(inactive);
   const unsigned char *pixels = cairo_image_surface_get_data(inactive);
   const int stride = cairo_image_surface_get_stride(inactive);
   const unsigned char backplate_alpha = pixels[58 * stride + 6 * 4 + 3];
   cairo_destroy(inactive_cr);
   cairo_surface_destroy(inactive);
   if (!backplate_alpha) return 3;
   rr_gtk_graph_hit_t hit = {0};
   gboolean selected = rr_gtk_graph_hit(&node, 1, 120., 90., 8., &hit);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return selected ? 0 : 1;
}
