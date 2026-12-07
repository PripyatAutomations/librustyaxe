/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_PAGE_H
#define RRUI_GTK_PATCHBAY_PAGE_H
/* Optional GTK3 adapter for librustyui. Header-only so the core/TUI library
 * keeps its strict no-GTK dependency; both patchbay hosts use identical UI. */
#include <gtk/gtk.h>
typedef struct {
   GtkWidget *automatic, *picker;
} rrui_gtk_page_background_t;
/* Include in the host's existing page-properties editor. The caller owns
 * persistence and supplies the stored CSS/Gdk color or "auto". */
static inline rrui_gtk_page_background_t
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
static inline char *rrui_gtk_page_background_value(const rrui_gtk_page_background_t *b) {
   if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b->automatic)))
      return g_strdup("auto");
   GdkRGBA color;
   gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(b->picker),&color);
   color.alpha=1.;
   return gdk_rgba_to_string(&color);
}
/* Device pixel coordinates: paint before zoom or graph transforms. */
static inline gboolean rrui_gtk_page_background_paint(cairo_t *cr,
                                                       const char *value,
                                                       double width,double height) {
   GdkRGBA color;
   if (!cr || !value || !*value || !g_strcmp0(value,"auto") ||
       !gdk_rgba_parse(&color,value)) return FALSE;
   cairo_save(cr);
   cairo_set_source_rgba(cr,color.red,color.green,color.blue,color.alpha);
   cairo_rectangle(cr,0.,0.,width,height);
   cairo_fill(cr);
   cairo_restore(cr);
   return TRUE;
}
/* Share the menu's hierarchy and labels; each host performs its own actions. */
typedef void (*rrui_gtk_patch_menu_action_fn)(GtkMenuItem *, gpointer);
static inline GtkWidget *rrui_gtk_patch_menu_category(GtkWidget *menu,const char *name) {
   GtkWidget *head=gtk_menu_item_new_with_label(name), *sub=gtk_menu_new();
   gtk_menu_item_set_submenu(GTK_MENU_ITEM(head),sub);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),head);
   return sub;
}
static inline void rrui_gtk_patch_menu_item(GtkWidget *menu,const char *name,
                                            guint action,GCallback cb,gpointer user) {
   GtkWidget *item=gtk_menu_item_new_with_label(name);
   g_object_set_data(G_OBJECT(item),"rrui-menu-action",GUINT_TO_POINTER(action));
   g_signal_connect(item,"activate",cb,user);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),item);
}
/* Consistent menu heading order in Routing/SrvRouting/Rackbay. Callbacks
 * receive action ID: zoom percentage, select 0..4, page-properties 0. */
static inline void rrui_gtk_patch_view_menu(GtkWidget *menu,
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
/* Same modal page-properties UI regardless of local/server authority. The
 * host owns the page model, permission checks, persistence and navigation. */
typedef struct {
   char *name, *description, *background;
   gboolean delete_requested; /* Confirmed deletion, never inferred from Cancel. */
   gboolean delete_blocks; /* Explicit opt-in; caller must validate removability. */
} rrui_gtk_patch_page_edit_result_t;
static inline gboolean rrui_gtk_patch_page_edit_dialog(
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
   GtkWidget *delete_blocks = NULL;
   if (!create && allow_delete) {
      delete_blocks = gtk_check_button_new_with_label(
         "Delete blocks on this page too (including their connections)");
      gtk_widget_set_tooltip_text(delete_blocks,
         "Unchecked: only an empty page can be removed. Checked: remove "
         "deletable blocks and their connections. Hardware, rig-owned and "
         "cross-page resources may require removal separately.");
      gtk_box_pack_start(GTK_BOX(box), delete_blocks, FALSE, FALSE, 8);
   }
   gtk_widget_set_size_request(box,420,-1);
   gtk_container_add(GTK_CONTAINER(
      gtk_dialog_get_content_area(GTK_DIALOG(dialog))),box);
   gtk_widget_show_all(dialog);
   const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
   gboolean accepted = response == GTK_RESPONSE_ACCEPT;
   if (response == GTK_RESPONSE_REJECT && !create && allow_delete) {
      GtkWidget *confirm = gtk_message_dialog_new(
         GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
         "Delete this patchbay page?");
      result->delete_blocks = delete_blocks &&
         gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(delete_blocks));
      gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(confirm),
         result->delete_blocks ?
            "Delete the supported blocks and their connected wires on this page? "
            "Removing sound devices can disconnect routes to other pages. "
            "Protected blocks and cross-page trunks require separate handling. "
            "Some live Routing changes cannot be undone." :
            "Only empty pages can be deleted. Move or delete blocks and "
            "trunk endpoints first, or enable the delete-blocks checkbox.");
      gtk_dialog_add_buttons(GTK_DIALOG(confirm), "_Cancel", GTK_RESPONSE_CANCEL,
                             "_Delete Page", GTK_RESPONSE_ACCEPT, NULL);
      accepted = gtk_dialog_run(GTK_DIALOG(confirm)) == GTK_RESPONSE_ACCEPT;
      result->delete_requested = accepted;
      gtk_widget_destroy(confirm);
   }
   if (accepted && !result->delete_requested) {
      result->name = g_strdup(gtk_entry_get_text(GTK_ENTRY(name)));
      result->description = g_strdup(gtk_entry_get_text(GTK_ENTRY(description)));
      result->background = rrui_gtk_page_background_value(&background);
   }
   gtk_widget_destroy(dialog);
   return accepted;
}
static inline void rrui_gtk_patch_page_edit_result_clear(
      rrui_gtk_patch_page_edit_result_t *r) {
   if (!r) return;
   g_clear_pointer(&r->name,g_free);
   g_clear_pointer(&r->description,g_free);
   g_clear_pointer(&r->background,g_free);
}

/* Compact, consistent history controls in both routing toolbars.
 * Callers own history, disabled state and undo/redo callbacks. */
typedef struct {
   GtkWidget *undo, *redo;
} rrui_gtk_patch_history_controls_t;
static inline rrui_gtk_patch_history_controls_t rrui_gtk_patch_history_controls(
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
/* A single page picker appearance for Routing, SrvRouting and embedders.
 * Host adapters own their page models and perform navigation/persistence. */
typedef struct {
   unsigned id;
   const char *name;
   const char *description;
} rrui_gtk_patch_page_item_t;
/* Returns the selected page ID, or zero when the picker is empty.
 * Append stable IDs: consumers must not rely on provider-specific indices. */
static inline unsigned rrui_gtk_patch_pages_fill(GtkComboBoxText *combo,
   const rrui_gtk_patch_page_item_t *pages, size_t count, unsigned active) {
   if (!GTK_IS_COMBO_BOX_TEXT(combo)) return 0;
   gtk_combo_box_text_remove_all(combo);
   unsigned first = 0, selected = 0;
   for (size_t i = 0; pages && i < count; i++) {
      if (!pages[i].id) continue;
      if (!first) first = pages[i].id;
      char id[24];
      g_snprintf(id, sizeof(id), "%u", pages[i].id);
      char *name = pages[i].name && *pages[i].name ?
         g_strdup_printf("Page %u: %s", pages[i].id, pages[i].name) :
         g_strdup_printf("Page %u", pages[i].id);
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

#endif
