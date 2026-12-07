/* SPDX-License-Identifier: MIT */
/* No display server required: exercise the same gesture decoder used by both
 * GTK graph editors and ensure the shared controls API compiles standalone. */
#include <librustyui/gtk.patchbay.controls.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void) {
   GdkEventScroll e = {.type = GDK_SCROLL, .direction = GDK_SCROLL_UP};
   rrui_gtk_patch_scroll_t s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_ZOOM);
   assert(fabs(s.factor - 1.12) < 1e-8);
   e.direction = GDK_SCROLL_DOWN;
   s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_ZOOM && s.factor < 1.);
   e.state = GDK_SHIFT_MASK;
   s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_PAN && s.dx == 1. && s.dy == 0.);
   e.direction = GDK_SCROLL_SMOOTH;
   e.state = 0;
   e.delta_x = 0.5;
   e.delta_y = 2.0;
   s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_PAN && s.dx == .5 && s.dy == 2.);
   e.state = GDK_CONTROL_MASK;
   s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_ZOOM && s.factor < 1.);
   e.state = 0;
   e.delta_y = NAN;
   s = rrui_gtk_patch_scroll_parse(&e);
   assert(s.mode == RRUI_GTK_PATCH_SCROLL_IGNORE);
   assert(rrui_gtk_patch_zoom_step(1., 1) == 1.25);
   assert(rrui_gtk_patch_zoom_step(1.25, -1) == 1.);
   assert(rrui_gtk_patch_zoom_clamp(900.) == 6.);
   assert(rrui_gtk_patch_zoom_clamp(-900.) == .10);
   GdkEventKey key = {.type = GDK_KEY_PRESS, .keyval = GDK_KEY_a,
                      .state = GDK_CONTROL_MASK | GDK_SHIFT_MASK};
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_SELECT_ALL);
   key.keyval = GDK_KEY_z;
   key.state = GDK_CONTROL_MASK;
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_UNDO);
   key.state |= GDK_SHIFT_MASK;
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_REDO);
   key.keyval = GDK_KEY_y;
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_REDO);
   key.keyval = GDK_KEY_Escape;
   key.state = 0;
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_CANCEL);
   key.keyval = GDK_KEY_a;
   assert(rrui_gtk_patch_key_action(&key) == RRUI_GTK_PATCH_KEY_NONE);
   puts("PASS: shared GTK scroll, zoom, and control APIs");
   return 0;
}
