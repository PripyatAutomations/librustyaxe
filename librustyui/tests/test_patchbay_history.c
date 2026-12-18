/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.history.h>
#include <assert.h>
#include <string.h>
int main(void) {
   rrui_patch_history_t h = {0};
   rrui_patch_history_init(&h, 3);
   rrui_patch_history_reset(&h, "one");
   assert(!rrui_patch_history_can_step(&h, FALSE));
   assert(rrui_patch_history_capture_labeled(&h, "two", "Move block: local.mix.rx.hq"));
   assert(!strcmp(rrui_patch_history_label(&h, 1), "Move block: local.mix.rx.hq"));
   rrui_patch_history_set_rejection(&h, 1, "Invalid PCM graph");
   assert(!strcmp(rrui_patch_history_rejection(&h, 1), "Invalid PCM graph"));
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
   assert(h.labels->len == h.states->len);
   assert(h.rejections->len == h.states->len);
   assert(!strcmp(rrui_patch_history_label(&h, 0), "Graph change"));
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

   const char *initial =
      "[control]\\nversion=2\\ngates=1\\nwires=0\\n"
      "[block.0]\\nid=local.mix.rx.hq\\nx=1\\ny=2\\n";
   const char *moved =
      "[control]\\nversion=2\\ngates=1\\nwires=0\\n"
      "[block.0]\\nid=local.mix.rx.hq\\nx=22\\ny=2\\n";
   char *label = rrui_patch_history_describe_keyfile_diff(initial, moved);
   assert(!strcmp(label, "Move block: local.mix.rx.hq"));
   g_free(label);
   const char *wired =
      "[control]\\nversion=2\\ngates=1\\nwires=1\\n"
      "[block.0]\\nid=local.mix.rx.hq\\nx=22\\ny=2\\n"
      "[wire.0]\\nfrom=local.mix.rx.hq\\nto=local.speaker.0\\n"
      "from_port=out\\nto_port=in\\n";
   label = rrui_patch_history_describe_keyfile_diff(moved, wired);
   assert(strstr(label, "Add wire: local.mix.rx.hq.out > local.speaker.0.in"));
   g_free(label);
   const char *later =
      "[control]\\nversion=2\\ngates=1\\nwires=1\\n"
      "[block.0]\\nid=local.mix.rx.hq\\nx=35\\ny=2\\n"
      "[wire.0]\\nfrom=local.mix.rx.hq\\nto=local.speaker.0\\n"
      "from_port=out\\nto_port=in\\n";
   char error[256];
   /* Disjoint later block motion survives wire exclusion. */
   char *excluding = rrui_patch_history_exclude_keyfile_delta(moved, wired, later,
                                                             error, sizeof(error));
   assert(excluding);
   GKeyFile *candidate = g_key_file_new();
   assert(g_key_file_load_from_data(candidate, excluding, -1, G_KEY_FILE_NONE, NULL));
   assert(!g_key_file_has_group(candidate, "wire.0"));
   assert(g_key_file_get_integer(candidate, "block.0", "x", NULL) == 35);
   assert(g_key_file_get_integer(candidate, "control", "wires", NULL) == 0);
   g_key_file_unref(candidate);
   g_free(excluding);
   /* A later edit to the same key cannot be silently discarded. */
   excluding = rrui_patch_history_exclude_keyfile_delta(initial, moved, later,
                                                       error, sizeof(error));
   assert(!excluding && strstr(error, "conflicts"));
   return 0;
}
