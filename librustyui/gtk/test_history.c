/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.patchbay.history.h>
#include <assert.h>
#include <string.h>

static gboolean restore(guint index, guint64 revision, gpointer user) {
   rrui_patch_history_t *history = user;
   return history->revision == revision && rrui_patch_history_commit_index(history, index);
}
int main(int argc, char **argv) {
   gtk_init(&argc, &argv);
   rrui_patch_history_t history = {0};
   rrui_patch_history_init(&history, 4);
   rrui_patch_history_reset(&history, "one");
   rrui_patch_history_set_delivery(&history, 0, RRUI_HISTORY_DELIVERY_APPLIED);
   assert(rrui_patch_history_capture(&history, "two"));
   rrui_patch_history_set_delivery(&history, 1, RRUI_HISTORY_DELIVERY_SENDING);
   assert(rrui_patch_history_capture(&history, "three"));
   rrui_patch_history_set_delivery(&history, 2, RRUI_HISTORY_DELIVERY_PENDING);
   rrui_patch_history_set_rejection(&history, 1, "Invalid PCM graph");
   rrui_patch_history_set_warning(&history, 2, "Saved but not activated");
   rrui_gtk_history_window_t *window = NULL;
   rrui_gtk_history_show(NULL, &window, &history, "Test history", "Test snapshots", restore, &history, TRUE);
   assert(window);
   assert(gtk_tree_model_iter_n_children(GTK_TREE_MODEL(window->store), NULL) == 3);
   GtkTreeIter row;
   char *background = NULL, *tooltip = NULL, *state = NULL;
   gboolean colored = FALSE;
   assert(gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(window->store), &row, NULL, 0));
   gtk_tree_model_get(GTK_TREE_MODEL(window->store), &row, RRUI_HISTORY_COLORED,
                      &colored, RRUI_HISTORY_BG, &background, -1);
   assert(!colored && !background);
   assert(gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(window->store), &row, NULL, 1));
   gtk_tree_model_get(GTK_TREE_MODEL(window->store), &row, RRUI_HISTORY_COLORED,
                      &colored, RRUI_HISTORY_BG, &background,
                      RRUI_HISTORY_TOOLTIP, &tooltip, RRUI_HISTORY_STATUS, &state, -1);
   assert(colored && background && strstr(tooltip, "Invalid PCM graph"));
   assert(!strcmp(state, "Rejected"));
   g_free(background); g_free(tooltip); g_free(state);
   assert(gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(window->store), &row, NULL, 2));
   gtk_tree_model_get(GTK_TREE_MODEL(window->store), &row, RRUI_HISTORY_COLORED,
                      &colored, RRUI_HISTORY_BG, &background,
                      RRUI_HISTORY_TOOLTIP, &tooltip, RRUI_HISTORY_STATUS, &state, -1);
   assert(colored && background && strstr(tooltip, "Saved but not activated"));
   assert(!strcmp(state, "Warning"));
   g_free(background); g_free(tooltip); g_free(state);
   rrui_patch_history_set_warning(&history, 2, NULL);
   rrui_gtk_history_refresh(window, TRUE);
   assert(gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(window->store), &row, NULL, 2));
   gtk_tree_model_get(GTK_TREE_MODEL(window->store), &row, RRUI_HISTORY_COLORED,
                      &colored, RRUI_HISTORY_TOOLTIP, &tooltip,
                      RRUI_HISTORY_STATUS, &state, -1);
   assert(colored && !strcmp(state, "Pending") && strstr(tooltip, "Pending"));
   g_free(tooltip); g_free(state);
   rrui_patch_history_set_delivery(&history, 2, RRUI_HISTORY_DELIVERY_PARTIAL);
   rrui_gtk_history_refresh(window, TRUE);
   assert(gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(window->store), &row, NULL, 2));
   gtk_tree_model_get(GTK_TREE_MODEL(window->store), &row, RRUI_HISTORY_COLORED,
                      &colored, RRUI_HISTORY_STATUS, &state, -1);
   assert(colored && !strcmp(state, "Device pending"));
   g_free(state);
   assert(gtk_widget_get_sensitive(window->undo));
   assert(!gtk_widget_get_sensitive(window->redo));
   GtkTreePath *path = gtk_tree_path_new_from_indices(0, -1);
   gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(window->view)), path);
   gtk_tree_path_free(path);
   assert(gtk_widget_get_sensitive(window->restore));
   gtk_button_clicked(GTK_BUTTON(window->restore));
   assert(history.current == 0);
   assert(!gtk_widget_get_sensitive(window->undo));
   assert(gtk_widget_get_sensitive(window->redo));
   gtk_button_clicked(GTK_BUTTON(window->redo));
   assert(history.current == 1);
   rrui_gtk_history_refresh(window, FALSE);
   assert(!gtk_widget_get_sensitive(window->redo));
   rrui_gtk_history_close(&window);
   assert(!window);
   rrui_patch_history_clear(&history);
   return 0;
}
