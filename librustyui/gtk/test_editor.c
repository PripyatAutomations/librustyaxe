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
int main(void) {
   rrui_gtk_patch_backend_t api={
      .nodes=nodes,.draw=draw,.move_group=move_group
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
   return 0;
}
