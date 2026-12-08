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
   assert(h.timestamps->len == h.states->len);
   assert(rrui_patch_history_timestamp(&h, 0) > 0);
   assert(rrui_patch_history_timestamp(&h, 3) == 0);
   assert(!strcmp(rrui_patch_history_at(&h, 0), "three"));
   guint64 revision = h.revision;
   assert(rrui_patch_history_commit_index(&h, 0));
   assert(h.revision > revision);
   assert(!rrui_patch_history_can_step(&h, FALSE));
   assert(rrui_patch_history_can_step(&h, TRUE));
   assert(!rrui_patch_history_commit_index(&h, 99));
   assert(rrui_patch_history_capture(&h, "new"));
   assert(h.timestamps->len == 2 && h.states->len == 2);
   assert(!rrui_patch_history_can_step(&h, TRUE));
   rrui_patch_history_clear(&h);
   return 0;
}
