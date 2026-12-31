/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCHBAY_PAGE_H
#define RRUI_GTK_PATCHBAY_PAGE_H
/* Optional GTK3 adapter for librustyui. Implemented in the optional GTK library; the core/TUI library
 * keeps its strict no-GTK dependency. */
#include <gtk/gtk.h>
typedef struct {
   GtkWidget *automatic, *picker;
} rrui_gtk_page_background_t;
/* Include in the host's existing page-properties editor. The caller owns
 * persistence and supplies the stored CSS/Gdk color or "auto". */
rrui_gtk_page_background_t
rrui_gtk_page_background_add(GtkWidget *box, const char *saved);
char *rrui_gtk_page_background_value(const rrui_gtk_page_background_t *b);
/* Device pixel coordinates: paint before zoom or graph transforms. */
gboolean rrui_gtk_page_background_paint(cairo_t *cr,
                                                       const char *value,
                                                       double width,double height);
/* Share the menu's hierarchy and labels; each host performs its own actions. */
typedef void (*rrui_gtk_patch_menu_action_fn)(GtkMenuItem *, gpointer);
GtkWidget *rrui_gtk_patch_menu_category(GtkWidget *menu,const char *name);
void rrui_gtk_patch_menu_item(GtkWidget *menu,const char *name,
                                            guint action,GCallback cb,gpointer user);
/* Consistent menu heading order in Routing/SrvRouting/Rackbay. Callbacks
 * receive action ID: zoom percentage, select 0..4, page-properties 0. */
void rrui_gtk_patch_view_menu(GtkWidget *menu,
                                            GCallback zoom,GCallback select,
                                            GCallback page,gpointer user);
/* A host may supply an in-window MDI runner; the reusable GTK library
 * never depends on the embedding application's notebook or window manager.
 * NULL resets to ordinary GtkDialog behavior. */
typedef gint (*rrui_gtk_patch_dialog_runner_t)(GtkDialog *dialog,
                                                 GtkWidget *owner,
                                                 gpointer user);
void rrui_gtk_patch_dialog_runner_set(rrui_gtk_patch_dialog_runner_t runner,
                                      gpointer user);
gint rrui_gtk_patch_dialog_run(GtkDialog *dialog, GtkWidget *owner);

/* Same modal page-properties UI regardless of local/server authority. The
 * host owns the page model, permission checks, persistence and navigation. */
typedef struct {
   char *name, *description, *background;
   gboolean delete_requested; /* Confirmed deletion, never inferred from Cancel. */
   gboolean delete_blocks; /* Explicit opt-in; caller must validate removability. */
} rrui_gtk_patch_page_edit_result_t;
gboolean rrui_gtk_patch_page_edit_dialog(
      GtkWidget *owner, gboolean create,
      const char *current_name, const char *current_description,
      const char *saved_background,
      guint maximum_name, guint maximum_description, gboolean allow_delete,
      rrui_gtk_patch_page_edit_result_t *result);
/* Direct Delete Page actions use exactly the same confirmation as Properties. */
gboolean rrui_gtk_patch_page_delete_dialog(GtkWidget *owner,
      rrui_gtk_patch_page_edit_result_t *result);
void rrui_gtk_patch_page_edit_result_clear(
      rrui_gtk_patch_page_edit_result_t *r);

/* Compact, consistent history controls in both routing toolbars.
 * Callers own history, disabled state and undo/redo callbacks. */
typedef struct {
   GtkWidget *undo, *redo;
} rrui_gtk_patch_history_controls_t;
rrui_gtk_patch_history_controls_t rrui_gtk_patch_history_controls(
   GtkFlowBox *toolbar, GCallback undo_action, GCallback redo_action, gpointer user);
/* A single page picker appearance for Routing, SrvRouting and embedders.
 * Host adapters own their page models and perform navigation/persistence. */
typedef struct {
   unsigned id;
   const char *name;
   const char *description;
} rrui_gtk_patch_page_item_t;
/* Returns the selected page ID, or zero when the picker is empty.
 * Append stable IDs: consumers must not rely on provider-specific indices. */
unsigned rrui_gtk_patch_pages_fill(GtkComboBoxText *combo,
   const rrui_gtk_patch_page_item_t *pages, size_t count, unsigned active);

/* Toolbar menu and transactional reorder/delete dialog; host commits the action. */
GtkWidget *rrui_gtk_patch_pages_menu(GCallback edit, GCallback manage, gpointer user);
gboolean rrui_gtk_patch_pages_manage(GtkWidget *owner,
   const rrui_gtk_patch_page_item_t *pages, size_t count, unsigned *order,
   unsigned *delete_page, gboolean *delete_blocks);
#endif
