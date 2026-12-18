/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.patchbay.history.h>

gboolean rrui_gtk_history_selected(rrui_gtk_history_window_t *w, guint *index) {
   GtkTreeModel *model = NULL;
   GtkTreeIter iter;
   GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->view));
   if (!gtk_tree_selection_get_selected(selection, &model, &iter)) {
      return FALSE;
   }
   gtk_tree_model_get(model, &iter, RRUI_HISTORY_INDEX, index, -1);
   return TRUE;
}

void rrui_gtk_history_sensitivity(rrui_gtk_history_window_t *w) {
   guint index = 0;
   gboolean selected = rrui_gtk_history_selected(w, &index);
   gtk_widget_set_sensitive(w->undo, w->editable && rrui_patch_history_can_step(w->history, FALSE));
   gtk_widget_set_sensitive(w->redo, w->editable && rrui_patch_history_can_step(w->history, TRUE));
   gtk_widget_set_sensitive(w->restore, w->editable && selected && index != w->history->current);
   if (w->exclude)
      gtk_widget_set_sensitive(w->exclude, w->editable && w->exclude_fn &&
                               selected && index > 0 && index <= w->history->current);
}

void rrui_gtk_history_selection(GtkTreeSelection *selection, gpointer user) {
   (void)selection;
   rrui_gtk_history_window_t *w = user;
   if (!w->filling) {
      rrui_gtk_history_sensitivity(w);
      guint index;
      if (rrui_gtk_history_selected(w, &index)) {
         const char *reason = rrui_patch_history_rejection(w->history, index);
         const char *warning = rrui_patch_history_warning(w->history, index);
         rrui_history_delivery_t delivery = rrui_patch_history_delivery(w->history, index);
         if (reason || warning) {
            char *message = g_strdup_printf("%s: %s",
                    reason ? "Server rejected the submitted graph" : "Warning",
                    reason ? reason : warning);
            gtk_label_set_text(GTK_LABEL(w->status), message);
            g_free(message);
         } else if (delivery == RRUI_HISTORY_DELIVERY_PENDING)
            gtk_label_set_text(GTK_LABEL(w->status), "Pending: graph edit not yet acknowledged by the server.");
         else if (delivery == RRUI_HISTORY_DELIVERY_SENDING)
            gtk_label_set_text(GTK_LABEL(w->status), "Sending: waiting for a server acknowledgment; not yet applied.");
         else if (delivery == RRUI_HISTORY_DELIVERY_PARTIAL)
            gtk_label_set_text(GTK_LABEL(w->status), "Partially applied: ordinary graph edits confirmed; device changes still require APPLY.");
         else gtk_label_set_text(GTK_LABEL(w->status), "");

      }
   }
}

void rrui_gtk_history_refresh(rrui_gtk_history_window_t *w, gboolean editable) {
   if (!w) {
      return;
   }
   w->editable = editable;
   rrui_patch_history_t *h = w->history;
   /* Light and dark GTK themes both get legible severity rows. The
    * default rows continue using the theme's own background/foreground. */
   GdkRGBA theme_fg = {0};
   gtk_style_context_get_color(gtk_widget_get_style_context(w->view),
                               GTK_STATE_FLAG_NORMAL, &theme_fg);
   const gboolean dark_theme = (theme_fg.red * .2126 +
                                theme_fg.green * .7152 +
                                theme_fg.blue * .0722) > .56;
   if (!w->initialized || w->displayed_revision != h->revision) {
      w->initialized = TRUE;
      w->displayed_revision = h->revision;
      w->filling = TRUE;
      gtk_list_store_clear(w->store);
      for (guint i = 0; h->states && i < h->states->len; ++i) {
         GtkTreeIter iter;
         gint64 stamp = rrui_patch_history_timestamp(h, i);
         GDateTime *date = stamp ? g_date_time_new_from_unix_local(stamp / G_USEC_PER_SEC) : NULL;
         char *time = date ? g_date_time_format(date, "%H:%M:%S") : g_strdup("—");
         const char *operation = rrui_patch_history_label(h, i);
         const char *rejection = rrui_patch_history_rejection(h, i);
         const char *warning = rrui_patch_history_warning(h, i);
         rrui_history_delivery_t delivery = rrui_patch_history_delivery(h, i);
         const gboolean pending = delivery == RRUI_HISTORY_DELIVERY_PENDING ||
                                   delivery == RRUI_HISTORY_DELIVERY_SENDING ||
                                   delivery == RRUI_HISTORY_DELIVERY_PARTIAL;
         const char *bg = rejection ? (dark_theme ? "#642C33" : "#F9DDDF") :
                          (warning || pending) ? (dark_theme ? "#65490F" : "#FFE8B0") : NULL;
         const char *fg = rejection ? (dark_theme ? "#FFE0E2" : "#751E28") :
                          (warning || pending) ? (dark_theme ? "#FFE6A4" : "#654600") : NULL;
         char *state = g_strdup_printf("%u — %s", i + 1, operation ? operation : "Graph change");
         const char *delivery_text =
            delivery == RRUI_HISTORY_DELIVERY_PENDING ? "Pending server acknowledgment" :
            delivery == RRUI_HISTORY_DELIVERY_SENDING ? "Applying — awaiting response" :
            delivery == RRUI_HISTORY_DELIVERY_PARTIAL ? "Device change pending APPLY" :
            delivery == RRUI_HISTORY_DELIVERY_APPLIED ? "Applied" : NULL;
         char *tooltip = rejection ?
            g_strdup_printf("%s\nSUBMISSION REJECTED: %s\nThis identifies a rejected candidate, not necessarily the individual offending edit.", state, rejection) :
            warning ? g_strdup_printf("%s\nWarning: %s", state, warning) :
            delivery_text ? g_strdup_printf("%s\n%s", state, delivery_text) : g_strdup(state);
         gtk_list_store_append(w->store, &iter);
         gtk_list_store_set(w->store, &iter, RRUI_HISTORY_INDEX, i,
            RRUI_HISTORY_STATE, state, RRUI_HISTORY_TIME, time,
            RRUI_HISTORY_STATUS, rejection ? "Rejected" : warning ? "Warning" :
               delivery == RRUI_HISTORY_DELIVERY_PENDING ? "Pending" :
               delivery == RRUI_HISTORY_DELIVERY_SENDING ? "Applying…" :
               delivery == RRUI_HISTORY_DELIVERY_PARTIAL ? "Device pending" :
               delivery == RRUI_HISTORY_DELIVERY_APPLIED ? "Applied" :
               i == h->current ? "Current" : i < h->current ? "Earlier" : "Redo",
            RRUI_HISTORY_TOOLTIP, tooltip, RRUI_HISTORY_BG, bg,
            RRUI_HISTORY_FG, fg, RRUI_HISTORY_COLORED, bg != NULL, -1);
         if (i == h->current) {
            GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(w->view));
            gtk_tree_selection_select_iter(selection, &iter);
         }
         g_free(state);
         g_free(tooltip);
         g_free(time);
         if (date) {
            g_date_time_unref(date);
         }
      }
      w->filling = FALSE;
      rrui_gtk_history_selection(NULL, w);
   }
   rrui_gtk_history_sensitivity(w);
}

void rrui_gtk_history_clicked(GtkButton *button, gpointer user) {
   rrui_gtk_history_window_t *w = user;
   guint target;
   if (!w->editable) {
      return;
   }
   if (GTK_WIDGET(button) == w->undo) {
      if (!rrui_patch_history_can_step(w->history, FALSE)) {
         return;
      }
      target = w->history->current - 1;
   } else if (GTK_WIDGET(button) == w->redo) {
      if (!rrui_patch_history_can_step(w->history, TRUE)) {
         return;
      }
      target = w->history->current + 1;
   } else if (GTK_WIDGET(button) == w->exclude) {
      if (!w->exclude_fn || !rrui_gtk_history_selected(w, &target) ||
          !target || target > w->history->current) return;
      GtkWidget *window = g_object_ref(w->window);
      w->error_reported = FALSE;
      gboolean ok = w->exclude_fn(target, w->displayed_revision, w->user);
      if (*w->slot == w) {
         if (ok || !w->error_reported)
            gtk_label_set_text(GTK_LABEL(w->status), ok ?
               "Change excluded from staged draft; review and APPLY to save." :
               "Could not safely exclude this change. Draft left unchanged.");
         rrui_gtk_history_refresh(w, w->editable);
      }
      g_object_unref(window);
      return;
   } else if (!rrui_gtk_history_selected(w, &target) || target == w->history->current) {
      return;
   }
   /* The callback may refresh or close the window. Keep the widget alive
    * for the duration of the operation. */
   GtkWidget *window = g_object_ref(w->window);
   gboolean ok = w->restore_fn(target, w->displayed_revision, w->user);
   if (*w->slot == w) {
      gtk_label_set_text(GTK_LABEL(w->status), ok ? "Restored selected graph state." :
         "Restore rejected or history changed; select a current entry.");
      rrui_gtk_history_refresh(w, w->editable);
   }
   g_object_unref(window);
}

void rrui_gtk_history_destroy(GtkWidget *window, gpointer user) {
   (void)window;
   rrui_gtk_history_window_t *w = user;
   if (*w->slot == w) {
      *w->slot = NULL;
   }
}

void rrui_gtk_history_report_error(rrui_gtk_history_window_t *w, const char *reason) {
   if (!w || !w->status || !reason || !*reason) return;
   w->error_reported = TRUE;
   gtk_label_set_text(GTK_LABEL(w->status), reason);
}

void rrui_gtk_history_set_exclude(rrui_gtk_history_window_t *w,
                                    rrui_gtk_history_restore_fn exclude) {
   if (!w) return;
   w->exclude_fn = exclude;
   if (w->exclude) {
      gtk_widget_set_no_show_all(w->exclude, exclude == NULL);
      gtk_widget_set_visible(w->exclude, exclude != NULL);
   }
   rrui_gtk_history_sensitivity(w);
}

void rrui_gtk_history_close(rrui_gtk_history_window_t **slot) {
   if (slot && *slot) {
      gtk_widget_destroy((*slot)->window);
   }
}

void rrui_gtk_history_show(GtkWidget *parent, rrui_gtk_history_window_t **slot,
      rrui_patch_history_t *history, const char *title, const char *scope,
      rrui_gtk_history_restore_fn restore, gpointer user, gboolean editable) {
   if (!slot || !history || !restore) {
      return;
   }
   if (*slot) {
      rrui_gtk_history_refresh(*slot, editable);
      gtk_window_present(GTK_WINDOW((*slot)->window));
      return;
   }
   rrui_gtk_history_window_t *w = g_new0(rrui_gtk_history_window_t, 1);
   *slot = w;
   w->slot = slot;
   w->history = history;
   w->restore_fn = restore;
   w->user = user;
   w->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
   g_object_set_data_full(G_OBJECT(w->window), "rrui-history-state", w, g_free);
   g_signal_connect(w->window, "destroy", G_CALLBACK(rrui_gtk_history_destroy), w);
   GtkWidget *top = parent ? gtk_widget_get_toplevel(parent) : NULL;
   if (GTK_IS_WINDOW(top)) {
      gtk_window_set_transient_for(GTK_WINDOW(w->window), GTK_WINDOW(top));
      gtk_window_set_destroy_with_parent(GTK_WINDOW(w->window), TRUE);
   }
   gtk_window_set_title(GTK_WINDOW(w->window), title);
   gtk_window_set_default_size(GTK_WINDOW(w->window), 760, 420);
   GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
   gtk_container_set_border_width(GTK_CONTAINER(box), 10);
   gtk_container_add(GTK_CONTAINER(w->window), box);
   GtkWidget *description = gtk_label_new(scope);
   gtk_label_set_xalign(GTK_LABEL(description), 0);
   gtk_label_set_line_wrap(GTK_LABEL(description), TRUE);
   gtk_box_pack_start(GTK_BOX(box), description, FALSE, FALSE, 0);
   w->store = gtk_list_store_new(RRUI_HISTORY_COLS, G_TYPE_UINT, G_TYPE_STRING,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN);
   w->view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(w->store));
   g_object_unref(w->store);
   gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(w->view), RRUI_HISTORY_TOOLTIP);
   const char *titles[] = {"Operation", "Captured", "Status"};
   const int columns[] = {RRUI_HISTORY_STATE, RRUI_HISTORY_TIME, RRUI_HISTORY_STATUS};
   for (guint i = 0; i < G_N_ELEMENTS(columns); ++i) {
      GtkCellRenderer *cell = gtk_cell_renderer_text_new();
      GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(
         titles[i], cell, "text", columns[i],
         "cell-background", RRUI_HISTORY_BG,
         "foreground", RRUI_HISTORY_FG,
         "cell-background-set", RRUI_HISTORY_COLORED,
         "foreground-set", RRUI_HISTORY_COLORED, NULL);
      gtk_tree_view_append_column(GTK_TREE_VIEW(w->view), column);
      if (!i) gtk_tree_view_column_set_expand(column, TRUE);
   }
   GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
   gtk_container_add(GTK_CONTAINER(scroll), w->view);
   gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
   GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
   w->undo = gtk_button_new_with_label("Undo");
   w->redo = gtk_button_new_with_label("Redo");
   w->restore = gtk_button_new_with_label("Restore Selected");
   w->exclude = gtk_button_new_with_label("Exclude Selected Change");
   gtk_widget_set_tooltip_text(w->exclude,
      "Reverse just this operation in the staged draft, preserving unrelated later edits. Validation required; nothing is applied live.");
   gtk_widget_set_no_show_all(w->exclude, TRUE);
   gtk_box_pack_start(GTK_BOX(buttons), w->undo, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(buttons), w->redo, FALSE, FALSE, 0);
   gtk_box_pack_end(GTK_BOX(buttons), w->restore, FALSE, FALSE, 0);
   gtk_box_pack_end(GTK_BOX(buttons), w->exclude, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 0);
   w->status = gtk_label_new("");
   gtk_label_set_xalign(GTK_LABEL(w->status), 0);
   gtk_label_set_line_wrap(GTK_LABEL(w->status), TRUE);
   gtk_box_pack_start(GTK_BOX(box), w->status, FALSE, FALSE, 0);
   g_signal_connect(w->undo, "clicked", G_CALLBACK(rrui_gtk_history_clicked), w);
   g_signal_connect(w->redo, "clicked", G_CALLBACK(rrui_gtk_history_clicked), w);
   g_signal_connect(w->restore, "clicked", G_CALLBACK(rrui_gtk_history_clicked), w);
   g_signal_connect(w->exclude, "clicked", G_CALLBACK(rrui_gtk_history_clicked), w);
   g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(w->view)), "changed",
      G_CALLBACK(rrui_gtk_history_selection), w);
   rrui_gtk_history_refresh(w, editable);
   gtk_widget_show_all(w->window);
   gtk_window_present(GTK_WINDOW(w->window));
}
