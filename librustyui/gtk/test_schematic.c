/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.schematic.storage.h>
#include <assert.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static void test_path(const rrui_path_command_t *p,void *user) {
   if (!user) return;
   cairo_t *cr=user;
   switch (p->kind) {
      case RRUI_PATH_MOVE: cairo_move_to(cr,p->x1,p->y1); break;
      case RRUI_PATH_LINE: cairo_line_to(cr,p->x1,p->y1); break;
      case RRUI_PATH_CLOSE: cairo_close_path(cr); break;
      default: break;
   }
}
static char *storage_get(const char *key,void *user) {
   const char *value=g_hash_table_lookup(user,key);
   return value?g_strdup(value):NULL;
}
static void storage_set(const char *key,const char *value,void *user) {
   g_hash_table_replace(user,g_strdup(key),g_strdup(value));
}
static int near(double a,double b) {
   return fabs(a-b)<.001;
}
/* A paper-schematic bridge clears the unrelated crossing, instead of
 * hiding connectivity with opaque white masks. Same-net wires remain
 * continuous, and both directions work in the SVG/GTK Cairo path. */
static bool ink_at(cairo_surface_t *surface,unsigned x,unsigned y) {
   cairo_surface_flush(surface);
   const unsigned char *data=cairo_image_surface_get_data(surface);
   const int stride=cairo_image_surface_get_stride(surface);
   uint32_t pixel=0;
   memcpy(&pixel,data+y*stride+x*4,sizeof(pixel));
   return (pixel>>24)>100;
}
static void crossing_symbol_test(void) {
   const rrui_wire_route_t horizontal={.count=2,.p={{10.,50.},{90.,50.}}};
   const rrui_wire_route_t vertical={.count=2,.p={{50.,10.},{50.,90.}}};
   rrui_schematic_edge_t edges[2]={
      {.net_id="rig.rx.left"}, {.net_id="rig.rx.right"}
   };
   cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,100,100);
   cairo_t *cr=cairo_create(surface);
   cairo_set_source_rgb(cr,0,0,0);
   cairo_set_line_width(cr,1.6);
   rrui_schematic_wire_with_bridges(cr,&horizontal,&vertical,edges,1);
   assert(cairo_status(cr)==CAIRO_STATUS_SUCCESS);
   /* Cairo butt caps end at the specified coordinate; inspect the drawn
    * segment interior instead of pixels straddling the cap boundary. */
   assert(ink_at(surface,12,50) && ink_at(surface,88,50));
   assert(!ink_at(surface,50,50)); /* Independent net is not connected. */
   assert(ink_at(surface,50,45)); /* Raised semicircular jump. */
   cairo_destroy(cr);cairo_surface_destroy(surface);
   /* Two segments on the same electrical net must not get a bridge. */
   edges[1].net_id="rig.rx.left";
   surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,100,100);
   cr=cairo_create(surface);
   cairo_set_source_rgb(cr,0,0,0);
   cairo_set_line_width(cr,1.6);
   rrui_schematic_wire_with_bridges(cr,&horizontal,&vertical,edges,1);
   assert(ink_at(surface,50,50));
   cairo_destroy(cr);cairo_surface_destroy(surface);
   /* A vertical crossover bends rightwards, not back into itself. */
   edges[1].net_id="rig.rx.right";
   surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,100,100);
   cr=cairo_create(surface);
   cairo_set_source_rgb(cr,0,0,0);
   cairo_set_line_width(cr,1.6);
   rrui_schematic_wire_with_bridges(cr,&vertical,&horizontal,edges,1);
   assert(!ink_at(surface,50,50));
   assert(ink_at(surface,55,50));
   cairo_destroy(cr);cairo_surface_destroy(surface);
}
static void splice_geometry_test(void) {
   const rrui_wire_route_t a={.count=3,.p={{10.,50.},{70.,50.},{90.,50.}}};
   const rrui_wire_route_t b={.count=4,.p={{10.,50.},{30.,50.},{50.,50.},{50.,90.}}};
   rrui_wire_point_t p;
   assert(rrui_schematic_route_splice(&a,&b,false,&p));
   assert(near(p.x,50.) && near(p.y,50.));
   const rrui_wire_route_t c={.count=3,.p={{50.,10.},{50.,50.},{90.,50.}}};
   assert(rrui_schematic_route_splice(&a,&c,true,&p));
   assert(near(p.x,50.) && near(p.y,50.));
   const rrui_wire_route_t cross={.count=2,.p={{50.,10.},{50.,90.}}};
   assert(!rrui_schematic_route_splice(&a,&cross,false,&p));
   assert(!rrui_schematic_route_splice(&a,&a,false,&p));
   assert(!rrui_schematic_route_splice(&a,&a,true,&p));
}
int main(void) {
   crossing_symbol_test();
   splice_geometry_test();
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
   /* Print routing must never replace a simple elbow with a page-scale
    * loop. Obstacles force deterministic rerouting rather than diagonals. */
   {
      const rrui_wire_point_t a={10.,20.},b={180.,95.};
      const rrui_wire_obstacle_t no_obstacles[]={{1000.,1000.,1100.,1100.}};
      rrui_wire_route_t direct=rrui_schematic_simple_route(a,b,no_obstacles,1);
      assert(direct.count>=2 && direct.count<=4);
      assert(near(direct.p[0].x,a.x) && near(direct.p[0].y,a.y));
      assert(near(direct.p[direct.count-1].x,b.x) &&
             near(direct.p[direct.count-1].y,b.y));
      assert(rrui_wire_route_clear(&direct,no_obstacles,1));
      rrui_wire_route_t loop={.count=6,.p={
         {0.,0.},{20.,0.},{20.,-150.},{90.,-150.},{90.,0.},{110.,0.}
      }};
      rrui_schematic_route_simplify(&loop,no_obstacles,1);
      assert(loop.count==4);
      assert(near(loop.p[1].x,20.) && near(loop.p[2].x,90.));
      assert(near(loop.p[1].y,0.) && near(loop.p[2].y,0.));
      const rrui_wire_obstacle_t block[]={{60.,-20.,80.,20.}};
      rrui_wire_route_t blocked={.count=6,.p={
         {0.,0.},{20.,0.},{20.,-150.},{90.,-150.},{90.,0.},{110.,0.}
      }};
      rrui_schematic_route_simplify(&blocked,block,1);
      assert(blocked.count==6); /* The bypass protects the symbol. */
      rrui_wire_route_t corridor=rrui_schematic_simple_route(
         (rrui_wire_point_t){20.,0.},(rrui_wire_point_t){120.,0.},block,1);
      assert(!corridor.count);
   }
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
   /* Plugin-defined CAD symbols are pure normalized paths, never code. */
   const rrui_path_command_t custom_path[] = {
      {.kind=RRUI_PATH_MOVE,.x1=0.,.y1=0.},
      {.kind=RRUI_PATH_LINE,.x1=1.,.y1=0.},
      {.kind=RRUI_PATH_LINE,.x1=.5,.y1=1.},
      {.kind=RRUI_PATH_CLOSE}
   };
   rrui_schematic_spec_t custom={.symbol_ref="plugin:test/triangle",
      .path=custom_path,.path_count=G_N_ELEMENTS(custom_path)};
   cairo_surface_t *custom_surface=cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA,NULL);
   cairo_t *custom_cr=cairo_create(custom_surface);
   assert(rrui_schematic_spec_path(&custom,(rrui_shape_bounds_t){10.,20.,40.,60.},
      false,test_path,custom_cr));
   assert(cairo_status(custom_cr)==CAIRO_STATUS_SUCCESS);
   cairo_destroy(custom_cr);
   cairo_surface_destroy(custom_surface);
   rrui_path_command_t bad_path={.kind=RRUI_PATH_LINE,.x1=NAN,.y1=.5};
   custom.path=&bad_path;
   custom.path_count=1;
   /* Invalid path data must be rejected before any rendering callbacks. */
   assert(!rrui_schematic_spec_path(&custom,(rrui_shape_bounds_t){10.,20.,40.,60.},
      false,test_path,NULL));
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
   rr_gtk_graph_edge_t trunk={.from=0,.to=1,.trunk_pair=TRUE};
   assert(rrui_schematic_viewer_refresh(viewer,next,reordered,2,&trunk,1,NULL,NULL));
   assert(viewer->edge_count==0);
   assert(viewer->offpage_refs && viewer->offpage_refs->len==2);
   const rrui_schematic_offpage_ref_t *ref=g_ptr_array_index(viewer->offpage_refs,0);
   assert(!strcmp(ref->peer_id,"source"));
   cairo_surface_t *recording=rrui_schematic_viewer_record(viewer);
   assert(cairo_surface_status(recording)==CAIRO_STATUS_SUCCESS);
   /* Clipboard and file export use the identical vector renderer. */
   GString *svg=g_string_new(NULL);
   assert(rrui_schematic_viewer_svg(viewer,NULL,svg)==CAIRO_STATUS_SUCCESS);
   assert(strstr(svg->str,"<svg")!=NULL);
   /* Cairo legitimately emits text as SVG glyph paths, not plain XML. */
   assert(svg->len>200);
   assert(strstr(svg->str,"</svg>")!=NULL);
   g_string_free(svg,TRUE);
   /* Corrupt plugin port counts must never trigger out-of-bounds reads or
    * unbounded allocations when the live graph is refreshed. */
   rrui_schematic_viewer_free(viewer);
   viewer=g_new0(rrui_schematic_viewer_t,1);
   viewer->scope=g_strdup("test/bad-ports");
   rr_gtk_graph_node_t malformed={.x=20.,.y=30.,.title="Bad plugin",
      .ports=source_ports,.port_count=65};
   const char *invalid_ids[]={"bad-plugin"};
   assert(rrui_schematic_viewer_refresh(viewer,&malformed,invalid_ids,1,
      NULL,0,NULL,NULL));
   assert(viewer->count==0 && viewer->edge_count==0);
   rrui_schematic_viewer_free(viewer);
   GHashTable *settings=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
   rrui_schematic_storage_t adapter={.get=storage_get,.set=storage_set,.user=settings};
   char *keyA=rrui_schematic_storage_key("server/one/page1","gain",""),
        *keyB=rrui_schematic_storage_key("server/two/page1","gain","");
   assert(strcmp(keyA,keyB));
   g_free(keyA);
   g_free(keyB);
   double x=1.,y=2.;
   assert(!rrui_schematic_storage_load("server/one/page1","gain",&x,&y,&adapter));
   rrui_schematic_storage_save("server/one/page1","gain",123.75,987.5,&adapter);
   assert(rrui_schematic_storage_load("server/one/page1","gain",&x,&y,&adapter));
   assert(near(x,123.75) && near(y,987.5));
   assert(!rrui_schematic_storage_load("server/two/page1","gain",&x,&y,&adapter));
   assert(rrui_schematic_storage_rotation_load("server/one/page1","gain",&adapter)==0);
   rrui_schematic_storage_rotation_save("server/one/page1","gain",7,&adapter);
   assert(rrui_schematic_storage_rotation_load("server/one/page1","gain",&adapter)==3);
   char *bad=rrui_schematic_storage_key("server/one/page1","gain",NULL);
   storage_set(bad,"NaN,1",settings);
   assert(!rrui_schematic_storage_load("server/one/page1","gain",&x,&y,&adapter));
   assert(near(x,123.75) && near(y,987.5));
   g_free(bad);
   /* Embedding owns no second toolbar or footer; the host draws both.
    * Run the GTK assertion under Xvfb or when a display is available. */
   if (gtk_init_check(NULL,NULL)) {
      rr_gtk_graph_node_t ui_nodes[] = {
         {.x=20.,.y=30.,.title="Source"},
         {.x=300.,.y=30.,.title="Sink"}
      };
      const char *ui_ids[]={"source","sink"};
      GtkWidget *embedded=rrui_gtk_schematic_viewer_widget_new_embedded(
         "test/embedded",ui_nodes,ui_ids,2,NULL,0,false,
         NULL,NULL,NULL,NULL,NULL);
      assert(embedded!=NULL);
      gtk_widget_show_all(embedded);
      GList *children=gtk_container_get_children(GTK_CONTAINER(embedded));
      assert(g_list_length(children)==1); /* canvas only */
      g_list_free(children);
      /* Align acts on selected schematic symbols only and can be undone.
       * It must never alter signal topology or block rotation. */
      rrui_schematic_viewer_t *arranged=g_object_get_data(
         G_OBJECT(embedded),"rrui-schematic-viewer");
      assert(arranged && arranged->count==2 && arranged->edge_count==0);
      rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(arranged->canvas);
      assert(editor);
      assert(rrui_patch_selection_set(&editor->selection,"source",true));
      assert(rrui_patch_selection_set(&editor->selection,"sink",true));
      const double old_y0=arranged->blocks[0].y;
      const double old_y1=arranged->blocks[1].y;
      assert(!near(old_y0,old_y1) || near(old_y0,30.)); /* valid initial geometry */
      arranged->blocks[1].y=arranged->nodes[1].bounds.y=old_y1+77.;
      rrui_schematic_layout_commit(arranged);
      const guint prior_history=arranged->history->len;
      assert(rrui_schematic_viewer_arrange(arranged,RRUI_PATCH_ALIGN_TOP));
      assert(near(arranged->blocks[0].y,arranged->blocks[1].y));
      assert(arranged->history->len==prior_history+1);
      assert(rrui_schematic_viewer_history_step(arranged,true));
      assert(near(arranged->blocks[0].y,old_y0));
      assert(near(arranged->blocks[1].y,old_y1+77.));
      assert(arranged->edge_count==0);
      gtk_widget_destroy(embedded);
      GtkWidget *standalone=rrui_gtk_schematic_viewer_widget_new(
         "test/standalone",ui_nodes,ui_ids,2,NULL,0,false,
         NULL,NULL,NULL,NULL,NULL);
      assert(standalone!=NULL);
      children=gtk_container_get_children(GTK_CONTAINER(standalone));
      assert(g_list_length(children)==3); /* toolbar, canvas, footer */
      g_list_free(children);
      gtk_widget_destroy(standalone);
   }
   g_hash_table_unref(settings);
   puts("RustyUI schematic geometry and storage: PASS");
   return 0;
}
