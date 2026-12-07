/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.history.h>
#include <assert.h>
#include <string.h>
int main(void) {
   rrui_patch_history_t h = {0};
   rrui_patch_history_init(&h, 3);
   rrui_patch_history_reset(&h, "one");
   assert(!rrui_patch_history_can_step(&h, FALSE));
   assert(rrui_patch_history_capture(&h, "two"));
   assert(!rrui_patch_history_capture(&h, "two"));
   assert(!strcmp(rrui_patch_history_candidate(&h, FALSE), "one"));
   assert(rrui_patch_history_commit_step(&h, FALSE));
   assert(!strcmp(rrui_patch_history_candidate(&h, TRUE), "two"));
   assert(rrui_patch_history_capture(&h, "three"));
   assert(!rrui_patch_history_can_step(&h, TRUE));
   assert(rrui_patch_history_capture(&h, "four"));
   assert(rrui_patch_history_capture(&h, "five"));
   assert(h.states->len == 3);
   assert(!strcmp(rrui_patch_history_candidate(&h, FALSE), "four"));
   rrui_patch_history_clear(&h);
   return 0;
}
