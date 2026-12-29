/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_PATCH_EDITOR_H
#define RRUI_GTK_PATCH_EDITOR_H
/*
 * Embeddable GTK3 patchbay controller. Applications provide a graph adapter,
 * not another canvas implementation. The reusable RustyUI core owns viewport,
 * selection, pointer actions and context-menu construction.
 *
 * This GTK adapter is header-only so the base librustyui ABI stays GTK-free.
 * Clients may embed the returned GtkWidget in any container. A native GTK
 * module can replace these inline methods without changing host callbacks.
 */
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>
#include <librustyui/patchbay.h>
#include <librustyui/patchbay.group.h>
#include <librustyui/gtk.patchbay.page.h>
#include <librustyui/gtk.patchbay.controls.h>
#include <librustyui/gtk.patchbay.view.h>

/* Bridge for hosts migrating from their original canvas implementation.
 * RustyUI owns pointer input dispatch and anchoring; a backend only applies
 * the requested viewport operation. This API is usable by external apps and
 * does not depend on RustyRig config, transport or PCM graph types. */
typedef struct {
   void *user;
   void (*pan)(double dx, double dy, void *user);
   void (*zoom)(double factor, double pointer_x, double pointer_y, void *user);
} rrui_gtk_patch_viewport_backend_t;

/* Preserve the graph point under the cursor across a change in zoom. Hosts
 * can pass any graph-to-widget origin (canvas offset or scroll adjustment).
 * The result is the new offset in that same coordinate system. */
static inline double rrui_gtk_patch_zoom_anchor(double pointer,
                                                 double old_origin,
                                                 double old_scale,
                                                 double new_scale) {
   if (!isfinite(old_scale) || old_scale <= 0. ||
       !isfinite(new_scale) || new_scale <= 0.)
      return old_origin;
   return pointer - ((pointer - old_origin) / old_scale) * new_scale;
}

/* Common wheel semantics for every graph host: discrete wheel zooms,
 * smooth touchpad pans, Shift horizontal pans, Ctrl forces zoom. */
static inline gboolean rrui_gtk_patch_viewport_scroll(
      const GdkEventScroll *event,
      const rrui_gtk_patch_viewport_backend_t *backend) {
   if (!event || !backend)
      return FALSE;
   rrui_gtk_patch_scroll_t action = rrui_gtk_patch_scroll_parse(event);
   if (action.mode == RRUI_GTK_PATCH_SCROLL_PAN && backend->pan) {
      backend->pan(action.dx, action.dy, backend->user);
      return TRUE;
   }
   if (action.mode == RRUI_GTK_PATCH_SCROLL_ZOOM && backend->zoom) {
      backend->zoom(action.factor, event->x, event->y, backend->user);
      return TRUE;
   }
   return FALSE;
}

/* Identical graph keyboard commands and default accelerator chords for
 * every embedding host. Registration remains host-owned (local/remote
 * shortcut scopes), while action vocabulary must not drift. */
typedef struct {
   const char *id, *label, *keys;
   guint keyval, modifiers;
} rrui_gtk_patch_hotkey_t;
#define RRUI_GTK_PATCH_DEFAULT_HOTKEYS(prefix, title) \
   {prefix ".select_all", title ": Select all", "_^A", GDK_KEY_a, GDK_CONTROL_MASK | GDK_SHIFT_MASK}, \
   {prefix ".cancel", title ": Cancel selection", "Escape", GDK_KEY_Escape, 0}, \
   {prefix ".undo", title ": Undo", "^Z", GDK_KEY_z, GDK_CONTROL_MASK}, \
   {prefix ".redo", title ": Redo", "_^Z;^Y;_^Y", GDK_KEY_z, GDK_CONTROL_MASK | GDK_SHIFT_MASK}, \
   {prefix ".delete", title ": Delete selection", "Delete;BackSpace", GDK_KEY_Delete, 0}

typedef struct rrui_gtk_patch_editor rrui_gtk_patch_editor_t;
/* Optional host menu extension, owned by the canvas as GObject data
 * under "rrui-patch-menu-extension". Does not change the backend ABI. */
typedef struct {
   void (*append)(GtkWidget *menu,gpointer user);
   gpointer user;
} rrui_gtk_patch_menu_extension_t;
typedef enum {
   RRUI_GTK_PATCH_ADD = 1,
   RRUI_GTK_PATCH_PAGE_PROPERTIES,
   RRUI_GTK_PATCH_REFRESH,
   RRUI_GTK_PATCH_BLOCK_PROPERTIES,
   RRUI_GTK_PATCH_CONNECT,
   RRUI_GTK_PATCH_DISCONNECT,
   RRUI_GTK_PATCH_DUPLICATE,
   /* Hierarchical graph navigation; the host owns mutation/authorization. */
   RRUI_GTK_PATCH_COMPOUND_ENTER,
   RRUI_GTK_PATCH_COMPOUND_EXIT,
   RRUI_GTK_PATCH_COMPOUND_EDIT_DEFINITION,
   RRUI_GTK_PATCH_COMPOUND_INDEPENDENT,
   RRUI_GTK_PATCH_COMPOUND_EDIT_LABEL
} rrui_gtk_patch_command_t;

typedef struct {
   /* Borrowed nodes, refreshed on redraw or after a host graph change.
    * Coordinates are in unscaled graph units; socket callbacks optional. */
   size_t (*nodes)(void *user, const rrui_patch_block_t **blocks);
   void (*draw)(cairo_t *cr, const rrui_patch_view_t *view, void *user);
   /* Optional custom hit test returns an ID and precise target type. */
   rrui_patch_target_t (*hit)(double x, double y, const char **id, void *user);
   /* Host validates ownership, PTT and graph edits. */
   bool (*command)(rrui_gtk_patch_command_t command, const char *id,
                   double x, double y, void *user);
   /* Read-only graph attributes; connections and failed states are host facts. */
   bool (*connected)(const char *id, void *user);
   bool (*inactive)(const char *id, void *user);
   /* Called only for an actual selected-block move. Host persists location. */
   bool (*move)(const char *id, double x, double y, void *user);
   /* Optional: script runtime owned by host; this canvas never executes VM
    * callbacks or allows audio/PCM/IQ into scripts. */
   void (*instance_signal)(const char *instance_id, const char *pin, void *user);
   /* Validate and persist the ENTIRE selected move as one transaction.
    * The host may reject the batch; no partial graph edits are permitted. */
   bool (*move_group)(const rrui_patch_block_t *blocks, size_t count, void *user);
   /* View-specific persistence/geometry are host-owned. Schematic moves
    * must update only its presentation layout. Return false to reject
    * a view change before any editor state is modified. */
   bool (*view_changed)(rrui_gtk_patch_view_kind_t kind,void *user);
   void (*grid_changed)(rrui_gtk_patch_view_kind_t kind,bool visible,void *user);
   /* Optional layout transaction boundary, for presentation-only viewers.
    * Pointer motion may preview positions, but persistence/history should
    * happen once per completed gesture. */
   void (*layout_begin)(void *user);
   void (*layout_end)(bool moved,void *user);
   /* Optional layout history actions, never graph-configuration history. */
   bool (*layout_undo)(void *user);
   bool (*layout_redo)(void *user);
   /* Schematic documentation layout only; never modifies live graph wiring. */
   void (*block_rotate)(void *user);
   /* Provider-neutral hierarchical schematic support. The editor never
    * manufactures runtime connections or bypasses a graph transaction.
    * is_compound/inside_compound are read-only queries. 'command' handles
    * navigation and edits after the backend validates its graph/revision.
    * collapse_selection receives stable IDs collected from this editor's
    * actual selection (not canvas coordinates or display labels). */
   bool (*is_compound)(const char *id, void *user);
   bool (*inside_compound)(void *user);
   bool (*compound_writable)(void *user);
   bool (*collapse_selection)(const char *const *ids, size_t count, void *user);
} rrui_gtk_patch_backend_t;

struct rrui_gtk_patch_editor {
   GtkWidget *canvas;
   rrui_patch_view_t view;
   rrui_gtk_patch_view_kind_t kind;
   rrui_patch_view_t saved_views[RRUI_VIEW_COUNT];
   bool grid_visible[RRUI_VIEW_COUNT];
   rrui_patch_drag_t drag;
   rrui_patch_selection_t selection;
   rrui_gtk_patch_backend_t backend;
   void *user;
   char *drag_id;
   double drag_origin_x, drag_origin_y;
   gboolean suppress_click;
   GArray *drag_blocks;       /* frozen rrui_patch_block_t, with owned stable IDs */
   rrui_patch_group_t *group;
   rrui_patch_group_policy_t move_policy; /* host may customize before drag */
   rrui_patch_selection_t marquee_base;
   gboolean marquee_active;
   double marquee_x0, marquee_y0, marquee_x1, marquee_y1;
};

void rrui_gtk_patch_editor_redraw(rrui_gtk_patch_editor_t *editor);
void rrui_gtk_patch_editor_resize(rrui_gtk_patch_editor_t *e,
                                                double width,double height);
gboolean rrui_gtk_patch_editor_draw(GtkWidget *canvas,cairo_t *cr,
                                                  gpointer data);
gboolean rrui_gtk_patch_editor_scroll(GtkWidget *canvas,GdkEventScroll *event,
                                                     gpointer data);
void rrui_gtk_patch_editor_select(rrui_gtk_patch_editor_t *e,unsigned mode);
void rrui_gtk_patch_editor_zoom_action(GtkMenuItem *item,gpointer data);
void rrui_gtk_patch_editor_select_action(GtkMenuItem *item,gpointer data);
void rrui_gtk_patch_editor_page_action(GtkMenuItem *item,gpointer data);
void rrui_gtk_patch_editor_menu_action(GtkMenuItem *item,gpointer data);
void rrui_gtk_patch_editor_menu(rrui_gtk_patch_editor_t *e,double sx,double sy,
                                               GdkEvent *event);
/* The group is captured by stable identity; the host can rebuild its graph
 * between mouse events without invalidating the drag's starting positions. */
void rrui_gtk_patch_editor_drag_clear(rrui_gtk_patch_editor_t *e);
void rrui_gtk_patch_editor_drag_capture(rrui_gtk_patch_editor_t *e,
                                                         const char *anchor,
                                                         double pointer_x,double pointer_y);
void rrui_gtk_patch_editor_marquee_update(rrui_gtk_patch_editor_t *e);
gboolean rrui_gtk_patch_editor_key(GtkWidget *canvas,
                                                  GdkEventKey *event,gpointer data);
gboolean rrui_gtk_patch_editor_press(GtkWidget *canvas,GdkEventButton *event,
                                                    gpointer data);
gboolean rrui_gtk_patch_editor_motion(GtkWidget *canvas,GdkEventMotion *event,
                                                     gpointer data);
gboolean rrui_gtk_patch_editor_release(GtkWidget *canvas,GdkEventButton *event,
                                                      gpointer data);
void rrui_gtk_patch_editor_long_press(GtkGestureLongPress *gesture,
                                                    gdouble x,gdouble y,gpointer data);
void rrui_gtk_patch_editor_destroy(GtkWidget *canvas,gpointer data);
/* Switch view without sharing viewport state or retaining stale drag IDs.
 * Hosts must opt in to schematic mode and supply separate presentation
 * positions. No executable graph command is dispatched here. */
bool rrui_gtk_patch_editor_set_view(rrui_gtk_patch_editor_t *e,rrui_gtk_patch_view_kind_t kind);
void rrui_gtk_patch_editor_set_grid(rrui_gtk_patch_editor_t *e,bool visible);
GtkWidget *rrui_gtk_patch_editor_new(const rrui_gtk_patch_backend_t *backend,
                                                   void *user);
rrui_gtk_patch_editor_t *rrui_gtk_patch_editor_get(GtkWidget *canvas);
#endif
