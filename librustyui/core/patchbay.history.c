/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.history.h>
#include <string.h>
void rrui_patch_history_init(rrui_patch_history_t *h, guint limit) {
   if (!h) return;
   h->states = g_ptr_array_new_with_free_func(g_free);
   h->labels = g_ptr_array_new_with_free_func(g_free);
   h->rejections = g_ptr_array_new_with_free_func(g_free);
   h->timestamps = g_array_new(FALSE, FALSE, sizeof(gint64));
   h->revision = 1;
   h->current = 0;
   h->limit = MAX(2u, limit);
}
void rrui_patch_history_clear(rrui_patch_history_t *h) {
   if (!h) return;
   g_clear_pointer(&h->states, g_ptr_array_unref);
   g_clear_pointer(&h->labels, g_ptr_array_unref);
   g_clear_pointer(&h->rejections, g_ptr_array_unref);
   g_clear_pointer(&h->timestamps, g_array_unref);
   h->current = h->limit = 0;
   ++h->revision;
}
void rrui_patch_history_reset(rrui_patch_history_t *h, const char *state) {
   if (!h || !h->states) return;
   g_ptr_array_set_size(h->states, 0);
   g_ptr_array_set_size(h->labels, 0);
   g_ptr_array_set_size(h->rejections, 0);
   g_array_set_size(h->timestamps, 0);
   h->current = 0;
   if (state) {
      gint64 now = g_get_real_time();
      g_ptr_array_add(h->states, g_strdup(state));
      g_ptr_array_add(h->labels, g_strdup("Initial snapshot"));
      g_ptr_array_add(h->rejections, NULL);
      g_array_append_val(h->timestamps, now);
   }
   ++h->revision;
}
gboolean rrui_patch_history_capture(rrui_patch_history_t *h, const char *state) {
   return rrui_patch_history_capture_labeled(h, state, NULL);
}
gboolean rrui_patch_history_capture_labeled(rrui_patch_history_t *h, const char *state,
                                            const char *operation) {
   if (!h || !h->states || !state) return FALSE;
   if (h->states->len &&
       !strcmp(g_ptr_array_index(h->states, h->current), state)) return FALSE;
   if (h->states->len) {
      g_ptr_array_set_size(h->states, h->current + 1);
      g_ptr_array_set_size(h->labels, h->current + 1);
      g_ptr_array_set_size(h->rejections, h->current + 1);
      g_array_set_size(h->timestamps, h->current + 1);
   }
   if (h->states->len >= h->limit) {
      g_ptr_array_remove_index(h->states, 0);
      g_ptr_array_remove_index(h->labels, 0);
      g_ptr_array_remove_index(h->rejections, 0);
      g_array_remove_index(h->timestamps, 0);
      if (h->current) --h->current;
   }
   g_ptr_array_add(h->states, g_strdup(state));
   g_ptr_array_add(h->labels, g_strdup(operation && *operation ? operation : "Graph change"));
   g_ptr_array_add(h->rejections, NULL);
   gint64 now = g_get_real_time();
   g_array_append_val(h->timestamps, now);
   h->current = h->states->len - 1;
   ++h->revision;
   return TRUE;
}
const char *rrui_patch_history_label(const rrui_patch_history_t *h, guint index) {
   return h && h->labels && index < h->labels->len ?
      g_ptr_array_index(h->labels, index) : NULL;
}
const char *rrui_patch_history_rejection(const rrui_patch_history_t *h, guint index) {
   return h && h->rejections && index < h->rejections->len ?
      g_ptr_array_index(h->rejections, index) : NULL;
}
void rrui_patch_history_set_rejection(rrui_patch_history_t *h, guint index,
                                      const char *reason) {
   if (!h || !h->rejections || index >= h->rejections->len) return;
   char *old = g_ptr_array_index(h->rejections, index);
   if (!g_strcmp0(old, reason)) return;
   g_free(old);
   g_ptr_array_index(h->rejections, index) = reason && *reason ? g_strdup(reason) : NULL;
   ++h->revision;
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
   return rrui_patch_history_commit_index(h, redo ? h->current + 1 : h->current - 1);
}
const char *rrui_patch_history_at(const rrui_patch_history_t *h, guint index) {
   if (!h || !h->states || index >= h->states->len) {
      return NULL;
   }
   return g_ptr_array_index(h->states, index);
}
gint64 rrui_patch_history_timestamp(const rrui_patch_history_t *h, guint index) {
   if (!h || !h->timestamps || index >= h->timestamps->len) {
      return 0;
   }
   return g_array_index(h->timestamps, gint64, index);
}
gboolean rrui_patch_history_commit_index(rrui_patch_history_t *h, guint index) {
   if (!rrui_patch_history_at(h, index) || index == h->current) {
      return FALSE;
   }
   h->current = index;
   ++h->revision;
   return TRUE;
}

