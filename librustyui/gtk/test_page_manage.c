/* SPDX-License-Identifier: MIT */
/* GTK page manager regression: selected deletion is an explicit action,
 * Page 1 is protected and the host receives the correct stable page ID. */
#include <librustyui/gtk.patchbay.page.h>
#include <string.h>

static GtkWidget *find_widget(GtkWidget *root, GType type, const char *label) {
   if (g_type_is_a(G_OBJECT_TYPE(root), type)) {
      if (!label) return root;
      if (GTK_IS_BUTTON(root) &&
          !g_strcmp0(gtk_button_get_label(GTK_BUTTON(root)), label))
         return root;
   }
   if (!GTK_IS_CONTAINER(root)) return NULL;
   GList *children = gtk_container_get_children(GTK_CONTAINER(root));
   GtkWidget *found = NULL;
   for (GList *it = children; it && !found; it = it->next)
      found = find_widget(GTK_WIDGET(it->data), type, label);
   g_list_free(children);
   return found;
}

static gint captured_response;
static void got_response(GtkDialog *dialog, gint response, gpointer unused) {
   (void)dialog; (void)unused;
   captured_response = response;
}

static gint run_dialog(GtkDialog *dialog, GtkWidget *owner, gpointer unused) {
   (void)owner; (void)unused;
   if (GTK_IS_MESSAGE_DIALOG(dialog)) {
      GtkWidget *checkbox = find_widget(GTK_WIDGET(dialog),
                                       GTK_TYPE_CHECK_BUTTON, NULL);
      g_assert_nonnull(checkbox);
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(checkbox), TRUE);
      return GTK_RESPONSE_ACCEPT;
   }
   GtkWidget *view = find_widget(GTK_WIDGET(dialog), GTK_TYPE_TREE_VIEW, NULL);
   g_assert_nonnull(view);
   GtkWidget *remove = find_widget(GTK_WIDGET(dialog), GTK_TYPE_BUTTON,
                                   "Delete Selected Page…");
   g_assert_nonnull(remove);
   GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(view));
   GtkTreeIter iter;
   g_assert_true(gtk_tree_model_get_iter_first(model, &iter));
   GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(view));
   gtk_tree_selection_select_iter(selection, &iter);
   g_assert_false(gtk_widget_get_sensitive(remove)); /* Page 1 */
   g_assert_true(gtk_tree_model_iter_next(model, &iter));
   gtk_tree_selection_select_iter(selection, &iter);
   g_assert_true(gtk_widget_get_sensitive(remove));
   captured_response = GTK_RESPONSE_NONE;
   g_signal_connect(dialog, "response", G_CALLBACK(got_response), NULL);
   gtk_button_clicked(GTK_BUTTON(remove));
   g_assert_cmpint(captured_response, ==, GTK_RESPONSE_REJECT);
   return captured_response;
}

int main(int argc, char **argv) {
   if (!gtk_init_check(&argc, &argv)) {
      g_print("SKIP: GTK display unavailable\\n");
      return 0;
   }
   /* Automatic light pages use a quiet opaque canvas, whereas a
    * user-selected page color remains authoritative. */
   GtkSettings *settings=gtk_settings_get_default();
   if(settings) {
      gboolean previous_dark=FALSE;
      gchar *previous_theme=NULL;
      g_object_get(settings,"gtk-application-prefer-dark-theme",&previous_dark,
                            "gtk-theme-name",&previous_theme,NULL);
      g_object_set(settings,"gtk-application-prefer-dark-theme",FALSE,
                            "gtk-theme-name","Adwaita",NULL);
      cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,8,8);
      cairo_t *paint=cairo_create(surface);
      g_assert_true(rrui_gtk_page_background_paint(paint,"auto",8.,8.));
      g_assert_true(rrui_gtk_page_background_paint(paint,"#667788",8.,8.));
      g_assert_false(rrui_gtk_page_background_paint(paint,"not-a-color",8.,8.));
      cairo_destroy(paint);
      cairo_surface_destroy(surface);
      g_object_set(settings,"gtk-application-prefer-dark-theme",previous_dark,
                            "gtk-theme-name",previous_theme,NULL);
      g_free(previous_theme);
   }
   const rrui_gtk_patch_page_item_t pages[] = {
      {1, "Main", "Protected"},
      {42, "DSP", "Selected for deletion"},
      {77, "Other", "Unchanged"}
   };
   unsigned order[G_N_ELEMENTS(pages)] = {0};
   unsigned deleted = 0;
   gboolean delete_blocks = FALSE;
   rrui_gtk_patch_dialog_runner_set(run_dialog, NULL);
   g_assert_true(rrui_gtk_patch_pages_manage(NULL, pages, G_N_ELEMENTS(pages),
                   order, &deleted, &delete_blocks));
   g_assert_cmpuint(deleted, ==, 42);
   g_assert_true(delete_blocks);
   rrui_gtk_patch_dialog_runner_set(NULL, NULL);
   return 0;
}
