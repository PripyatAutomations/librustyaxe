/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.patchbay.page.h>

static rrui_gtk_patch_dialog_runner_t patch_dialog_runner;
static gpointer patch_dialog_runner_user;
void rrui_gtk_patch_dialog_runner_set(rrui_gtk_patch_dialog_runner_t runner,
                                      gpointer user) {
   patch_dialog_runner = runner;
   patch_dialog_runner_user = user;
}
gint rrui_gtk_patch_dialog_run(GtkDialog *dialog, GtkWidget *owner) {
   return patch_dialog_runner ?
      patch_dialog_runner(dialog, owner, patch_dialog_runner_user) :
      gtk_dialog_run(dialog);
}

rrui_gtk_page_background_t
rrui_gtk_page_background_add(GtkWidget *box, const char *saved) {
   rrui_gtk_page_background_t b = {
      .automatic = gtk_check_button_new_with_label("Automatic background (follow theme)"),
      .picker = gtk_color_button_new()
   };
   GdkRGBA color = {.red=.16, .green=.17, .blue=.19, .alpha=1.};
   gboolean custom = saved && *saved && g_strcmp0(saved,"auto") &&
                     gdk_rgba_parse(&color,saved);
   gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(b.picker),FALSE);
   gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(b.picker),&color);
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b.automatic),!custom);
   g_object_bind_property(b.automatic,"active",b.picker,"sensitive",
                          G_BINDING_SYNC_CREATE|G_BINDING_INVERT_BOOLEAN);
   gtk_box_pack_start(GTK_BOX(box),b.automatic,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),b.picker,FALSE,FALSE,0);
   return b;
}

char *rrui_gtk_page_background_value(const rrui_gtk_page_background_t *b) {
   if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->automatic)))
      return g_strdup("auto");
   GdkRGBA color;
   gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(b->picker),&color);
   color.alpha=1.;
   return gdk_rgba_to_string(&color);
}

gboolean rrui_gtk_page_background_paint(cairo_t *cr,
                                                       const char *value,
                                                       double width,double height) {
   if (!cr) return FALSE;
   /* Automatic pages should not inherit the blinding white of GTK's
    * light drawing-area background. Give the graph its own quiet canvas,
    * retaining user-selected backgrounds and the existing dark theme. */
   const gboolean automatic=!value || !*value ||
      !g_strcmp0(value,"auto");
   GdkRGBA color;
   if (automatic) {
      GtkSettings *settings=gtk_settings_get_default();
      gboolean dark=FALSE;
      gchar *theme=NULL;
      if(settings)
         g_object_get(settings,"gtk-application-prefer-dark-theme",&dark,
                               "gtk-theme-name",&theme,NULL);
      if(theme && g_str_has_suffix(theme,"-dark"))dark=TRUE;
      g_free(theme);
      if(dark)return FALSE; /* Keep the existing dark canvas style. */
      color=(GdkRGBA){.red=.82,.green=.85,.blue=.88,.alpha=1.};
   } else if(!gdk_rgba_parse(&color,value)) return FALSE;
   cairo_save(cr);
   cairo_set_source_rgba(cr,color.red,color.green,color.blue,color.alpha);
   cairo_rectangle(cr,0.,0.,width,height);
   cairo_fill(cr);
   cairo_restore(cr);
   return TRUE;
}

GtkWidget *rrui_gtk_patch_menu_category(GtkWidget *menu,const char *name) {
   GtkWidget *head=gtk_menu_item_new_with_label(name), *sub=gtk_menu_new();
   gtk_menu_item_set_submenu(GTK_MENU_ITEM(head),sub);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),head);
   return sub;
}

void rrui_gtk_patch_menu_item(GtkWidget *menu,const char *name,
                                            guint action,GCallback cb,gpointer user) {
   GtkWidget *item=gtk_menu_item_new_with_label(name);
   g_object_set_data(G_OBJECT(item),"rrui-menu-action",GUINT_TO_POINTER(action));
   g_signal_connect(item,"activate",cb,user);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),item);
}

void rrui_gtk_patch_view_menu(GtkWidget *menu,
                                            GCallback zoom,GCallback select,
                                            GCallback page,gpointer user) {
   static const guint zoom_values[]={50,75,100,125,150,200};
   static const char *selection[]={"All","None","Invert","Disconnected","Inactive"};
   GtkWidget *z=rrui_gtk_patch_menu_category(menu,"Zoom");
   for(guint i=0;i<G_N_ELEMENTS(zoom_values);i++){
      gchar *name=g_strdup_printf("%u%%",zoom_values[i]);
      rrui_gtk_patch_menu_item(z,name,zoom_values[i],zoom,user);
      g_free(name);
   }
   GtkWidget *s=rrui_gtk_patch_menu_category(menu,"Select");
   for(guint i=0;i<G_N_ELEMENTS(selection);i++)
      rrui_gtk_patch_menu_item(s,selection[i],i,select,user);
   rrui_gtk_patch_menu_item(menu,"Page Properties…",0,page,user);
}

gboolean rrui_gtk_patch_page_delete_dialog(GtkWidget *owner,
      rrui_gtk_patch_page_edit_result_t *result) {
   if (!result) {
      return FALSE;
   }
   *result = (rrui_gtk_patch_page_edit_result_t){0};
   GtkWidget *top = GTK_IS_WIDGET(owner) ? gtk_widget_get_toplevel(owner) : NULL;
   GtkWidget *confirm = gtk_message_dialog_new(
      GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
      GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
      "Delete this patchbay page?");
   gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(confirm),
      "Without the option below, only an empty page can be deleted. "
      "Deleting blocks also removes their connections; protected hardware, "
      "rig-owned objects and cross-page trunks must be removed separately. "
      "Some live Routing changes cannot be undone.");
   GtkWidget *delete_blocks = gtk_check_button_new_with_label(
      "Delete removable blocks with this page (including connections)");
   gtk_widget_set_tooltip_text(delete_blocks,
      "Leave unchecked to delete an empty page only. Check to delete "
      "removable blocks and their wires along with the page.");
   gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(confirm))),
                      delete_blocks, FALSE, FALSE, 8);
   gtk_dialog_add_buttons(GTK_DIALOG(confirm), "_Cancel", GTK_RESPONSE_CANCEL,
                          "_Delete Page", GTK_RESPONSE_ACCEPT, NULL);
   gtk_widget_show_all(gtk_dialog_get_content_area(GTK_DIALOG(confirm)));
   const gboolean accepted = rrui_gtk_patch_dialog_run(GTK_DIALOG(confirm), owner) == GTK_RESPONSE_ACCEPT;
   result->delete_requested = accepted;
   result->delete_blocks = accepted &&
      gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(delete_blocks));
   gtk_widget_destroy(confirm);
   return accepted;
}

gboolean rrui_gtk_patch_page_edit_dialog(
      GtkWidget *owner, gboolean create,
      const char *current_name, const char *current_description,
      const char *saved_background,
      guint maximum_name, guint maximum_description, gboolean allow_delete,
      rrui_gtk_patch_page_edit_result_t *result) {
   if (!result) return FALSE;
   *result = (rrui_gtk_patch_page_edit_result_t){0};
   GtkWidget *top = GTK_IS_WIDGET(owner) ? gtk_widget_get_toplevel(owner) : NULL;
   GtkWidget *dialog = gtk_dialog_new_with_buttons(
      create ? "New Patchbay Page" : "Page Properties",
      GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
      GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      "_Cancel",GTK_RESPONSE_CANCEL,"_Save",GTK_RESPONSE_ACCEPT,NULL);
   if (!create && allow_delete)
      gtk_dialog_add_button(GTK_DIALOG(dialog), "_Delete Page", GTK_RESPONSE_REJECT);
   GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL,6);
   gtk_container_set_border_width(GTK_CONTAINER(box),12);
   GtkWidget *name = gtk_entry_new();
   GtkWidget *description = gtk_entry_new();
   gtk_entry_set_max_length(GTK_ENTRY(name),maximum_name);
   gtk_entry_set_max_length(GTK_ENTRY(description),maximum_description);
   gtk_entry_set_text(GTK_ENTRY(name),current_name ? current_name : "");
   gtk_entry_set_text(GTK_ENTRY(description),
                      current_description ? current_description : "");
   gtk_entry_set_placeholder_text(GTK_ENTRY(name),"Optional page name");
   gtk_entry_set_placeholder_text(GTK_ENTRY(description),
                                  "What does this page do?");
   gtk_box_pack_start(GTK_BOX(box),gtk_label_new("Name"),FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),name,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),gtk_label_new("Description"),FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),description,FALSE,FALSE,0);
   rrui_gtk_page_background_t background =
      rrui_gtk_page_background_add(box,create ? NULL : saved_background);
   gtk_widget_set_size_request(box,420,-1);
   gtk_container_add(GTK_CONTAINER(
      gtk_dialog_get_content_area(GTK_DIALOG(dialog))),box);
   gtk_widget_show_all(gtk_dialog_get_content_area(GTK_DIALOG(dialog)));
   const gint response = rrui_gtk_patch_dialog_run(GTK_DIALOG(dialog), owner);
   gboolean accepted = response == GTK_RESPONSE_ACCEPT;
   if (response == GTK_RESPONSE_REJECT && !create && allow_delete) {
      accepted = rrui_gtk_patch_page_delete_dialog(owner, result);
   }
   if (accepted && !result->delete_requested) {
      result->name = g_strdup(gtk_entry_get_text(GTK_ENTRY(name)));
      result->description = g_strdup(gtk_entry_get_text(GTK_ENTRY(description)));
      result->background = rrui_gtk_page_background_value(&background);
   }
   gtk_widget_destroy(dialog);
   return accepted;
}

void rrui_gtk_patch_page_edit_result_clear(
      rrui_gtk_patch_page_edit_result_t *r) {
   if (!r) return;
   g_clear_pointer(&r->name,g_free);
   g_clear_pointer(&r->description,g_free);
   g_clear_pointer(&r->background,g_free);
}

rrui_gtk_patch_history_controls_t rrui_gtk_patch_history_controls(
   GtkFlowBox *toolbar, GCallback undo_action, GCallback redo_action, gpointer user) {
   rrui_gtk_patch_history_controls_t controls = {
      .undo = gtk_button_new_from_icon_name("edit-undo-symbolic", GTK_ICON_SIZE_BUTTON),
      .redo = gtk_button_new_from_icon_name("edit-redo-symbolic", GTK_ICON_SIZE_BUTTON)
   };
   gtk_widget_set_tooltip_text(controls.undo, "Undo (Ctrl+Z)");
   gtk_widget_set_tooltip_text(controls.redo, "Redo (Ctrl+Shift+Z)");
   gtk_widget_set_sensitive(controls.undo, FALSE);
   gtk_widget_set_sensitive(controls.redo, FALSE);
   gtk_button_set_relief(GTK_BUTTON(controls.undo), GTK_RELIEF_NONE);
   gtk_button_set_relief(GTK_BUTTON(controls.redo), GTK_RELIEF_NONE);
   if (undo_action) g_signal_connect(controls.undo, "clicked", undo_action, user);
   if (redo_action) g_signal_connect(controls.redo, "clicked", redo_action, user);
   gtk_flow_box_insert(toolbar, controls.undo, -1);
   gtk_flow_box_insert(toolbar, controls.redo, -1);
   return controls;
}

unsigned rrui_gtk_patch_pages_fill(GtkComboBoxText *combo,
   const rrui_gtk_patch_page_item_t *pages, size_t count, unsigned active) {
   if (!GTK_IS_COMBO_BOX_TEXT(combo)) return 0;
   gtk_combo_box_text_remove_all(combo);
   unsigned first = 0, selected = 0;
   for (size_t i = 0; pages && i < count; i++) {
      if (!pages[i].id) continue;
      if (!first) first = pages[i].id;
      char id[24];
      g_snprintf(id, sizeof(id), "%u", pages[i].id);
      /* The visible page number follows the current order, not the stable
       * page ID. Keep the combo row ID unchanged for routing/trunk references. */
      char *name = pages[i].name && *pages[i].name ?
         g_strdup_printf("Page %zu: %s", i + 1, pages[i].name) :
         g_strdup_printf("Page %zu", i + 1);
      char *label = pages[i].description && *pages[i].description ?
         g_strdup_printf("%s — %.60s", name, pages[i].description) :
         g_strdup(name);
      gtk_combo_box_text_append(combo, id, label);
      if (pages[i].id == active) selected = active;
      g_free(label);
      g_free(name);
   }
   if (!selected) selected = first;
   if (selected) {
      char id[24];
      g_snprintf(id,sizeof(id),"%u",selected);
      gtk_combo_box_set_active_id(GTK_COMBO_BOX(combo),id);
   }
   return selected;
}

GtkWidget *rrui_gtk_patch_pages_menu(GCallback edit, GCallback manage, gpointer user) {
   GtkWidget *button = gtk_menu_button_new();
   GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
   GtkWidget *image = gtk_image_new_from_icon_name("edit-copy-symbolic", GTK_ICON_SIZE_BUTTON);
   gtk_box_pack_start(GTK_BOX(box), image, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(box), gtk_label_new("Pages"), FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(box), gtk_image_new_from_icon_name("pan-down-symbolic", GTK_ICON_SIZE_MENU), FALSE, FALSE, 0);
   gtk_container_add(GTK_CONTAINER(button), box);
   GtkWidget *menu = gtk_menu_new();
   GtkWidget *add = gtk_menu_item_new_with_label("Add Page");
   GtkWidget *properties = gtk_menu_item_new_with_label("Edit Current Page");
   GtkWidget *manager = gtk_menu_item_new_with_label("Manage Pages…");
   g_signal_connect(add, "activate", edit, GINT_TO_POINTER(1));
   g_signal_connect(properties, "activate", edit, NULL);
   g_signal_connect(manager, "activate", manage, user);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu), add);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu), properties);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
   gtk_menu_shell_append(GTK_MENU_SHELL(menu), manager);
   gtk_widget_show_all(menu);
   gtk_menu_button_set_popup(GTK_MENU_BUTTON(button), menu);
   gtk_widget_set_tooltip_text(button, "Add, edit and reorder patchbay pages");
   return button;
}

static void page_move_clicked(GtkButton *button, gpointer user) {
   GtkTreeView *view = GTK_TREE_VIEW(user);
   GtkTreeModel *model = NULL;
   GtkTreeIter selected, neighbor;
   if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(view), &model, &selected)) {
      return;
   }
   GtkTreePath *path = gtk_tree_model_get_path(model, &selected);
   gboolean up = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "move-up"));
   gboolean valid = TRUE;
   if (up) {
      valid = gtk_tree_path_prev(path);
   } else {
      gtk_tree_path_next(path);
   }
   if (valid && gtk_tree_model_get_iter(model, &neighbor, path)) {
      gtk_list_store_swap(GTK_LIST_STORE(model), &selected, &neighbor);
      gtk_tree_selection_select_iter(gtk_tree_view_get_selection(view), &selected);
   }
   gtk_tree_path_free(path);
}

typedef struct {
   GtkWidget *dialog;
   GtkTreeView *view;
   GtkWidget *delete_button;
   GtkWidget *owner;
   unsigned selected_id;
   gboolean delete_blocks;
} rrui_page_manage_delete_t;

static void page_manage_selection_changed(GtkTreeSelection *selection, gpointer user) {
   rrui_page_manage_delete_t *state = user;
   GtkTreeModel *model = NULL;
   GtkTreeIter iter;
   unsigned id = 0;
   if (gtk_tree_selection_get_selected(selection, &model, &iter))
      gtk_tree_model_get(model, &iter, 0, &id, -1);
   gtk_widget_set_sensitive(state->delete_button, id != 0 && id != 1);
}

static void page_manage_delete_clicked(GtkButton *button, gpointer user) {
   (void)button;
   rrui_page_manage_delete_t *state = user;
   GtkTreeModel *model = NULL;
   GtkTreeIter iter;
   unsigned id = 0;
   if (!gtk_tree_selection_get_selected(
          gtk_tree_view_get_selection(state->view), &model, &iter))
      return;
   gtk_tree_model_get(model, &iter, 0, &id, -1);
   if (id <= 1) return;
   rrui_gtk_patch_page_edit_result_t result = {0};
   if (rrui_gtk_patch_page_delete_dialog(state->owner, &result)) {
      state->selected_id = id;
      state->delete_blocks = result.delete_blocks;
      gtk_dialog_response(GTK_DIALOG(state->dialog), GTK_RESPONSE_REJECT);
   }
}

gboolean rrui_gtk_patch_pages_manage(GtkWidget *owner,
   const rrui_gtk_patch_page_item_t *pages, size_t count, unsigned *order,
   unsigned *delete_page, gboolean *delete_blocks) {
   if (!pages || !count || !order || !delete_page || !delete_blocks) {
      return FALSE;
   }
   *delete_page = 0;
   *delete_blocks = FALSE;
   GtkWidget *top = GTK_IS_WIDGET(owner) ? gtk_widget_get_toplevel(owner) : NULL;
   GtkWidget *dialog = gtk_dialog_new_with_buttons("Manage Pages",
      GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
      GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      "_Cancel", GTK_RESPONSE_CANCEL, "_Save", GTK_RESPONSE_ACCEPT, NULL);
   gtk_window_set_default_size(GTK_WINDOW(dialog), 480, 340);
   GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
   gtk_box_pack_start(GTK_BOX(box), gtk_label_new("Select a page to delete, or drag pages to reorder."), FALSE, FALSE, 6);
   GtkListStore *store = gtk_list_store_new(3, G_TYPE_UINT, G_TYPE_STRING, G_TYPE_STRING);
   for (size_t i = 0; i < count; i++) {
      GtkTreeIter iter;
      char *label = pages[i].name && *pages[i].name ? g_strdup(pages[i].name) : g_strdup_printf("Page %u", pages[i].id);
      gtk_list_store_append(store, &iter);
      gtk_list_store_set(store, &iter, 0, pages[i].id, 1, label, 2, pages[i].description ? pages[i].description : "", -1);
      g_free(label);
   }
   GtkWidget *view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
   gtk_tree_view_set_reorderable(GTK_TREE_VIEW(view), TRUE);
   gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, "Page", gtk_cell_renderer_text_new(), "text", 1, NULL);
   gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, "Description", gtk_cell_renderer_text_new(), "text", 2, NULL);
   GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
   gtk_container_add(GTK_CONTAINER(scroll), view);
   gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 6);
   GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
   GtkWidget *up = gtk_button_new_with_label("Move Up");
   GtkWidget *down = gtk_button_new_with_label("Move Down");
   g_object_set_data(G_OBJECT(up), "move-up", GINT_TO_POINTER(1));
   g_signal_connect(up, "clicked", G_CALLBACK(page_move_clicked), view);
   g_signal_connect(down, "clicked", G_CALLBACK(page_move_clicked), view);
   gtk_box_pack_start(GTK_BOX(buttons), up, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(buttons), down, FALSE, FALSE, 0);
   GtkWidget *remove = gtk_button_new_with_label("Delete Selected Page…");
   gtk_widget_set_sensitive(remove, FALSE);
   rrui_page_manage_delete_t delete_state = {
      .dialog = dialog, .view = GTK_TREE_VIEW(view),
      .delete_button = remove, .owner = owner
   };
   g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(view)), "changed",
                    G_CALLBACK(page_manage_selection_changed), &delete_state);
   g_signal_connect(remove, "clicked", G_CALLBACK(page_manage_delete_clicked),
                    &delete_state);
   gtk_box_pack_end(GTK_BOX(buttons), remove, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(box), buttons, FALSE, FALSE, 6);
   gtk_widget_show_all(gtk_dialog_get_content_area(GTK_DIALOG(dialog)));
   const gint response = rrui_gtk_patch_dialog_run(GTK_DIALOG(dialog), owner);
   gboolean accepted = response == GTK_RESPONSE_ACCEPT;
   if (response == GTK_RESPONSE_REJECT && delete_state.selected_id) {
      *delete_page = delete_state.selected_id;
      *delete_blocks = delete_state.delete_blocks;
      accepted = TRUE;
   }
   if (response == GTK_RESPONSE_ACCEPT) {
      GtkTreeIter iter;
      gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &iter);
      for (size_t i = 0; i < count; i++) {
         if (!valid) {
            accepted = FALSE;
            break;
         }
         gtk_tree_model_get(GTK_TREE_MODEL(store), &iter, 0, &order[i], -1);
         valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(store), &iter);
      }
      if (valid) {
         accepted = FALSE;
      }
   }
   gtk_widget_destroy(dialog);
   g_object_unref(store);
   return accepted;
}
