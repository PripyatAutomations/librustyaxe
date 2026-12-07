/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_HISTORY_H
#define RRUI_PATCHBAY_HISTORY_H
#include <glib.h>
/* Toolkit-neutral, bounded immutable graph snapshots. The host validates and
 * applies candidates before advancing the cursor; history never mutates audio
 * or external state itself. */
typedef struct {
   GPtrArray *states;
   guint current;
   guint limit;
} rrui_patch_history_t;
void rrui_patch_history_init(rrui_patch_history_t *history, guint limit);
void rrui_patch_history_clear(rrui_patch_history_t *history);
void rrui_patch_history_reset(rrui_patch_history_t *history, const char *state);
gboolean rrui_patch_history_capture(rrui_patch_history_t *history, const char *state);
gboolean rrui_patch_history_can_step(const rrui_patch_history_t *history, gboolean redo);
const char *rrui_patch_history_candidate(const rrui_patch_history_t *history, gboolean redo);
gboolean rrui_patch_history_commit_step(rrui_patch_history_t *history, gboolean redo);
#endif
