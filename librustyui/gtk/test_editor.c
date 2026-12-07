/* SPDX-License-Identifier: MIT */
/* Compile standalone: a non-RustyRig application can embed the same canvas. */
#include <librustyui/gtk.patchbay.editor.h>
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
   return api.nodes && api.draw && api.move_group ? 0 : 1;
}
