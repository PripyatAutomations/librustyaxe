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
   assert(rrui_patch_history_delivery(&h, 1) == RRUI_HISTORY_DELIVERY_NONE);
   rrui_patch_history_set_delivery(&h, 1, RRUI_HISTORY_DELIVERY_PENDING);
   assert(rrui_patch_history_delivery(&h, 1) == RRUI_HISTORY_DELIVERY_PENDING);
   rrui_patch_history_set_delivery(&h, 1, RRUI_HISTORY_DELIVERY_SENDING);
   assert(rrui_patch_history_delivery(&h, 1) == RRUI_HISTORY_DELIVERY_SENDING);
   rrui_patch_history_set_delivery(&h, 1, RRUI_HISTORY_DELIVERY_PARTIAL);
   assert(rrui_patch_history_delivery(&h, 1) == RRUI_HISTORY_DELIVERY_PARTIAL);
   rrui_patch_history_set_rejection(&h, 1, "Invalid PCM graph");
   assert(!strcmp(rrui_patch_history_rejection(&h, 1), "Invalid PCM graph"));
   guint64 warning_rev = h.revision;
   rrui_patch_history_set_warning(&h, 1, "Page move blocked; draft unchanged");
   assert(h.revision > warning_rev);
   assert(!strcmp(rrui_patch_history_warning(&h, 1),
                  "Page move blocked; draft unchanged"));
   /* Explicit clear keeps a previously rejected state from remaining
    * highlighted after the same submitted revision succeeds. */
   rrui_patch_history_set_rejection(&h, 1, NULL);
   assert(rrui_patch_history_rejection(&h, 1) == NULL);
   rrui_patch_history_set_rejection(&h, 1, "Invalid PCM graph");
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
   assert(h.warnings->len == h.states->len);
   assert(h.delivery->len == h.states->len);
   assert(rrui_patch_history_delivery(&h, 0) == RRUI_HISTORY_DELIVERY_NONE);
   assert(rrui_patch_history_warning(&h, 0) == NULL);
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
   assert(h.warnings->len == h.states->len);
   assert(h.delivery->len == h.states->len);
   assert(rrui_patch_history_delivery(&h, 1) == RRUI_HISTORY_DELIVERY_NONE);
   assert(!rrui_patch_history_can_step(&h, TRUE));
   rrui_patch_history_clear(&h);

   const char *initial =
      "[control]\nversion=2\ngates=1\nwires=0\n"
      "[block.0]\nid=local.mix.rx.hq\nx=1\ny=2\n";
   const char *moved =
      "[control]\nversion=2\ngates=1\nwires=0\n"
      "[block.0]\nid=local.mix.rx.hq\nx=22\ny=2\n";
   char *label = rrui_patch_history_describe_keyfile_diff(initial, moved);
   assert(!strcmp(label, "Move block: local.mix.rx.hq"));
   g_free(label);
   const char *wired =
      "[control]\nversion=2\ngates=1\nwires=1\n"
      "[block.0]\nid=local.mix.rx.hq\nx=22\ny=2\n"
      "[wire.0]\nfrom=local.mix.rx.hq\nto=local.speaker.0\n"
      "from_port=out\nto_port=in\n";
   label = rrui_patch_history_describe_keyfile_diff(moved, wired);
   assert(strstr(label, "Add wire: local.mix.rx.hq.out > local.speaker.0.in"));
   g_free(label);
   const char *later =
      "[control]\nversion=2\ngates=1\nwires=1\n"
      "[block.0]\nid=local.mix.rx.hq\nx=35\ny=2\n"
      "[wire.0]\nfrom=local.mix.rx.hq\nto=local.speaker.0\n"
      "from_port=out\nto_port=in\n";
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

   const char *pcm_before =
      "[audio-routing]\nversion=7\n"
      "[sink.0]\nname=alsa_output.usb-0\n";
   const char *pcm_after =
      "[audio-routing]\nversion=7\n"
      "[sink.0]\nname=alsa_output.usb-0\n"
      "[sink-edge.0]\nrig_uuid=rig-alpha\nsource_channel=1\n"
      "sink_index=0\nsink_channel=0\ngain_percent=100\n";
   label = rrui_patch_history_describe_keyfile_diff(pcm_before, pcm_after);
   assert(strstr(label, "Add wire: rig.rig-alpha.mix.tx.hq[1] > alsa_output.usb-0[0] (PCM)"));
   g_free(label);
   const char *capture_before = "[audio-routing]\nversion=7\n"
      "[capture.0]\nname=alsa_input.usb-0\n";
   const char *capture_after = "[audio-routing]\nversion=7\n"
      "[capture.0]\nname=alsa_input.usb-0\n"
      "[capture-edge.0]\ncapture_index=0\nsource_channel=1\n"
      "rig_uuid=rig-alpha\ntarget_channel=0\ngain_percent=100\n";
   label = rrui_patch_history_describe_keyfile_diff(capture_before, capture_after);
   assert(strstr(label, "Add wire: alsa_input.usb-0[1] > rig.rig-alpha.mix.rx.hq[0] (PCM)"));
   g_free(label);
   const char *trunk_before = "[audio-routing]\nversion=7\n";
   const char *trunk_after = "[audio-routing]\nversion=7\n"
      "[trunk-wire.0.0]\nsource=local.mix.rx.hq\nsource_pin=1\n"
      "destination=trunk.0\ndestination_pin=2\ntype=2\n";
   label = rrui_patch_history_describe_keyfile_diff(trunk_before, trunk_after);
   assert(strstr(label, "Add wire: local.mix.rx.hq[1] > trunk.0[2] (2)"));
   g_free(label);
   return 0;
}
