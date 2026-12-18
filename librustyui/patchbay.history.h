/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_HISTORY_H
#define RRUI_PATCHBAY_HISTORY_H
#include <glib.h>
/* Submission state is independent of graph state and warning severity.
 * NONE is appropriate for local-only histories; server hosts explicitly
 * mark revisions as pending, in-flight, applied or partially applied. */
typedef enum {
   RRUI_HISTORY_DELIVERY_NONE,
   RRUI_HISTORY_DELIVERY_PENDING,
   RRUI_HISTORY_DELIVERY_SENDING,
   RRUI_HISTORY_DELIVERY_APPLIED,
   RRUI_HISTORY_DELIVERY_PARTIAL
} rrui_history_delivery_t;
/* Toolkit-neutral, bounded immutable graph snapshots. The host validates and
 * applies candidates before advancing the cursor; history never mutates audio
 * or external state itself. */
typedef struct {
   GPtrArray *states;
   GPtrArray *labels;    /* operation which produced each state */
   GPtrArray *rejections; /* Apply errors belong to a candidate, not a blamed edit */
   GPtrArray *warnings;  /* diagnostics that did not reject the graph */
   GArray *delivery;    /* rrui_history_delivery_t for each snapshot */
   guint current;
   guint limit;
   GArray *timestamps; /* gint64 Unix microseconds, parallel to states */
   guint64 revision;   /* increments for visible history changes */
} rrui_patch_history_t;
void rrui_patch_history_init(rrui_patch_history_t *history, guint limit);
void rrui_patch_history_clear(rrui_patch_history_t *history);
void rrui_patch_history_reset(rrui_patch_history_t *history, const char *state);
gboolean rrui_patch_history_capture(rrui_patch_history_t *history, const char *state);
gboolean rrui_patch_history_capture_labeled(rrui_patch_history_t *history, const char *state, const char *operation);
const char *rrui_patch_history_label(const rrui_patch_history_t *history, guint index);
const char *rrui_patch_history_rejection(const rrui_patch_history_t *history, guint index);
void rrui_patch_history_set_rejection(rrui_patch_history_t *history, guint index, const char *reason);
const char *rrui_patch_history_warning(const rrui_patch_history_t *history, guint index);
void rrui_patch_history_set_warning(rrui_patch_history_t *history, guint index, const char *reason);
rrui_history_delivery_t rrui_patch_history_delivery(const rrui_patch_history_t *history, guint index);
void rrui_patch_history_set_delivery(rrui_patch_history_t *history, guint index,
                                     rrui_history_delivery_t delivery);
gboolean rrui_patch_history_can_step(const rrui_patch_history_t *history, gboolean redo);
const char *rrui_patch_history_candidate(const rrui_patch_history_t *history, gboolean redo);
gboolean rrui_patch_history_commit_step(rrui_patch_history_t *history, gboolean redo);
/* Browse without exposing the host's mutable graph. Returned strings are
 * borrowed until the history changes. Restore validates before commit_index. */
const char *rrui_patch_history_at(const rrui_patch_history_t *, guint index);
gint64 rrui_patch_history_timestamp(const rrui_patch_history_t *, guint index);
gboolean rrui_patch_history_commit_index(rrui_patch_history_t *, guint index);
/* Optional GKeyFile semantics for revisioned graph editors. They never mutate
 * an active graph; hosts validate any excluded delta before staging it. */
char *rrui_patch_history_describe_keyfile_diff(const char *before, const char *after);
char *rrui_patch_history_exclude_keyfile_delta(const char *before, const char *selected,
                                                const char *current, char *error, gsize size);
#endif
