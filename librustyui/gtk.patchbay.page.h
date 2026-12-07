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
