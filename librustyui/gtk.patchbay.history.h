/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_HISTORY_H
#define RRUI_GTK_PATCHBAY_HISTORY_H
#include <gtk/gtk.h>
#include <librustyui/patchbay.history.h>

/* Shared non-modal snapshot browser. The host remains responsible for
 * validation, permission checks, dirty state and remote acknowledgements.
 * A restore must reject a stale displayed revision. No snapshot is applied
 * by this widget itself. Host closes the window before freeing its model. */
typedef gboolean (*rrui_gtk_history_restore_fn)(guint index, guint64 revision, gpointer user);
typedef struct rrui_gtk_history_window {
   GtkWidget *window, *view, *undo, *redo, *restore, *exclude, *status;
   GtkListStore *store;
   rrui_patch_history_t *history;
   struct rrui_gtk_history_window **slot;
   rrui_gtk_history_restore_fn restore_fn, exclude_fn;
   gpointer user;
   guint64 displayed_revision;
   gboolean editable, initialized, filling, error_reported;
} rrui_gtk_history_window_t;

enum {
   RRUI_HISTORY_INDEX,
   RRUI_HISTORY_STATE,
   RRUI_HISTORY_TIME,
   RRUI_HISTORY_STATUS,
   RRUI_HISTORY_TOOLTIP,
   RRUI_HISTORY_BG,
   RRUI_HISTORY_FG,
   RRUI_HISTORY_COLORED,
   RRUI_HISTORY_COLS
};

gboolean rrui_gtk_history_selected(rrui_gtk_history_window_t *w, guint *index);
void rrui_gtk_history_sensitivity(rrui_gtk_history_window_t *w);
void rrui_gtk_history_selection(GtkTreeSelection *selection, gpointer user);
void rrui_gtk_history_refresh(rrui_gtk_history_window_t *w, gboolean editable);
void rrui_gtk_history_clicked(GtkButton *button, gpointer user);
void rrui_gtk_history_destroy(GtkWidget *window, gpointer user);
void rrui_gtk_history_close(rrui_gtk_history_window_t **slot);
/* Enable selective staged-delta exclusion only for hosts which can validate
 * and stage the resulting graph. Never sends a server Apply itself. */
/* Error from a host validation callback, visible in this history window. */
void rrui_gtk_history_report_error(rrui_gtk_history_window_t *window, const char *reason);
void rrui_gtk_history_set_exclude(rrui_gtk_history_window_t *window,
                                   rrui_gtk_history_restore_fn exclude);
void rrui_gtk_history_show(GtkWidget *parent, rrui_gtk_history_window_t **slot,
      rrui_patch_history_t *history, const char *title, const char *scope,
      rrui_gtk_history_restore_fn restore, gpointer user, gboolean editable);
#endif
