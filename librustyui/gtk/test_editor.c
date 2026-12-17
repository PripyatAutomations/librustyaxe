/* SPDX-License-Identifier: MIT */
/* Compile standalone: a non-RustyRig application can embed the same canvas. */
#include <librustyui/gtk.patchbay.editor.h>
#include <librustyui/gtk.patchbay.owner.h>
#include <librustyui/gtk.patchbay.page.h>
#include <librustyui/patchbay.group.h>
static size_t nodes(void *u, const rrui_patch_block_t **p) {
   (void)u;
   static const rrui_patch_block_t block[]={{"test",10.,20.,100.,70.}};
   *p=block;
   return 1;
}
static void draw(cairo_t *cr,const rrui_patch_view_t *v,void *u) {
   (void)cr;(void)v;(void)u;
}
static bool move_group(const rrui_patch_block_t *b,size_t n,void *u) {
   (void)u;return b&&n>0;
}
static bool compound(const char *id,void *user) {
   (void)user;return id && !strcmp(id,"test");
}
static bool inside(void *user) {(void)user;return true;}
static bool compound_writable(void *user) {(void)user;return false;}
static bool collapse_selection(const char *const *ids,size_t n,void *user) {
   (void)user;return ids && n==2;
}
typedef struct {
   guint pans, zooms;
   double last_dx, last_dy, factor, x, y;
} viewport_probe_t;
static void probe_pan(double dx, double dy, void *user) {
   viewport_probe_t *probe = user;
   probe->pans++;
   probe->last_dx = dx;
   probe->last_dy = dy;
}
static void probe_zoom(double factor, double x, double y, void *user) {
   viewport_probe_t *probe = user;
   probe->zooms++;
   probe->factor = factor;
   probe->x = x;
   probe->y = y;
}
int main(void) {
   rrui_gtk_patch_backend_t api={
      .nodes=nodes,.draw=draw,.move_group=move_group,
      .is_compound=compound,.inside_compound=inside,
      .compound_writable=compound_writable,.collapse_selection=collapse_selection
   };
   rr_gtk_graph_node_t rig_nodes[2] = {
      {.x=50.,.y=100.}, {.x=300.,.y=150.,.hidden=TRUE}
   };
   rrui_gtk_patch_owner_frame_t frame;
   if (!rrui_gtk_patch_owner_bounds(rig_nodes,2,&frame) ||
       frame.x != 28. || frame.y != 62. ||
       !rrui_gtk_patch_owner_header_hit(&frame,frame.x+10.,frame.y+8.) ||
       rrui_gtk_patch_owner_header_hit(&frame,frame.x+frame.width+1.,frame.y+8.))
      return 2;
   if (strcmp(rrui_gtk_patch_view_name(RRUI_VIEW_SCHEMATIC),"schematic")) return 3;
   if (!api.nodes || !api.draw || !api.move_group) return 1;
   /* The ordinary shared editor owns hierarchical navigation hooks.
    * A read-only backend remains non-mutating on every graph surface. */
   if (!api.is_compound("test",NULL) || !api.inside_compound(NULL) ||
       api.compound_writable(NULL) ||
       RRUI_GTK_PATCH_COMPOUND_ENTER<=RRUI_GTK_PATCH_DUPLICATE ||
       RRUI_GTK_PATCH_COMPOUND_INDEPENDENT<=RRUI_GTK_PATCH_COMPOUND_EXIT)
      return 8;
   rr_gtk_graph_node_t compound_face={.compound_symbol=TRUE};
   if (!compound_face.compound_symbol) return 9;
   /* Both client and server adapt their viewport state through this
    * one RustyUI controller. No display server or device backend needed. */
   viewport_probe_t probe = {0};
   rrui_gtk_patch_viewport_backend_t backend = {
      .user = &probe, .pan = probe_pan, .zoom = probe_zoom
   };
   GdkEventScroll wheel = {
      .type = GDK_SCROLL, .direction = GDK_SCROLL_UP, .x = 124., .y = 87.
   };
   if (!rrui_gtk_patch_viewport_scroll(&wheel, &backend) ||
       probe.zooms != 1 || probe.pans != 0 ||
       fabs(probe.x - 124.) > 1.e-9 || fabs(probe.y - 87.) > 1.e-9 ||
       probe.factor <= 1.) return 4;
   wheel.direction = GDK_SCROLL_SMOOTH;
   wheel.delta_x = 1.25;
   wheel.delta_y = -2.;
   if (!rrui_gtk_patch_viewport_scroll(&wheel, &backend) ||
       probe.pans != 1 || probe.zooms != 1 ||
       fabs(probe.last_dx - 1.25) > 1.e-9 ||
       fabs(probe.last_dy + 2.) > 1.e-9) return 5;
   /* The same graph point remains under the pointer at every zoom. */
   const double origin = rrui_gtk_patch_zoom_anchor(124., 17., 1.5, 2.25);
   if (fabs((124. - origin) / 2.25 - (124. - 17.) / 1.5) > 1.e-9)
      return 6;
   static const rrui_gtk_patch_hotkey_t shortcuts[] = {
      RRUI_GTK_PATCH_DEFAULT_HOTKEYS("test", "Test Routing")
   };
   if (G_N_ELEMENTS(shortcuts) != 5 ||
       strcmp(shortcuts[0].id, "test.select_all") ||
       strcmp(shortcuts[4].keys, "Delete;BackSpace")) return 7;
   return 0;
}
