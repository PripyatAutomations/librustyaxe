/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.history.h>
#include <string.h>
void rrui_patch_history_init(rrui_patch_history_t *h, guint limit) {
   if (!h) return;
   h->states = g_ptr_array_new_with_free_func(g_free);
   h->current = 0;
   h->limit = MAX(2u, limit);
}
void rrui_patch_history_clear(rrui_patch_history_t *h) {
   if (!h) return;
   g_clear_pointer(&h->states, g_ptr_array_unref);
   h->current = h->limit = 0;
}
void rrui_patch_history_reset(rrui_patch_history_t *h, const char *state) {
   if (!h || !h->states) return;
   g_ptr_array_set_size(h->states, 0);
   h->current = 0;
   if (state) g_ptr_array_add(h->states, g_strdup(state));
}
gboolean rrui_patch_history_capture(rrui_patch_history_t *h, const char *state) {
   if (!h || !h->states || !state) return FALSE;
   if (h->states->len &&
       !strcmp(g_ptr_array_index(h->states, h->current), state)) return FALSE;
   if (h->states->len) g_ptr_array_set_size(h->states, h->current + 1);
   if (h->states->len >= h->limit) {
      g_ptr_array_remove_index(h->states, 0);
      if (h->current) --h->current;
   }
   g_ptr_array_add(h->states, g_strdup(state));
   h->current = h->states->len - 1;
   return TRUE;
}
gboolean rrui_patch_history_can_step(const rrui_patch_history_t *h, gboolean redo) {
   return h && h->states && h->states->len &&
      (redo ? h->current + 1 < h->states->len : h->current > 0);
}
const char *rrui_patch_history_candidate(const rrui_patch_history_t *h, gboolean redo) {
   if (!rrui_patch_history_can_step(h, redo)) return NULL;
   return g_ptr_array_index(h->states, redo ? h->current + 1 : h->current - 1);
}
gboolean rrui_patch_history_commit_step(rrui_patch_history_t *h, gboolean redo) {
   if (!rrui_patch_history_can_step(h, redo)) return FALSE;
   if (redo) ++h->current;
   else --h->current;
   return TRUE;
}
