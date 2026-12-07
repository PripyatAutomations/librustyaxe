# Reusing the RustyUI patchbay

Goal: a program embeds one editor and provides a graph adapter. The same
controller should power Routing, SrvRouting, Rackbay and third-party
applications. The process hosting the editor owns graph edits and device
permissions; the UI library owns interaction and presentation.

The new optional GTK3 adapter lives in `librustyui/gtk.patchbay.editor.h`
and returns an ordinary `GtkDrawingArea`. The core library does not link GTK:

```c
#include <librustyui/gtk.patchbay.editor.h>

static void draw_patch(cairo_t *cr, const rrui_patch_view_t *view, void *app) {
    /* Draw your app's graph snapshot in logical canvas coordinates.
       The shared controller has already applied the viewport transform. */
}
static const rrui_gtk_patch_backend_t backend = {
    .draw = draw_patch,
    .nodes = app_list_nodes,     /* returns borrowed rrui_patch_block_t[] */
    .hit = app_hit_test,         /* block, port, cable or empty */
    .connected = app_is_connected,
    .inactive = app_is_inactive,
    .move = app_move_block,
    .command = app_patch_command
};

GtkWidget *canvas = rrui_gtk_patch_editor_new(&backend, app);
gtk_container_add(GTK_CONTAINER(parent), canvas);
```

`rrui_gtk_patch_editor_get(canvas)` exposes the editor's local selection and
viewport state. `rrui_gtk_patch_editor_resize(...)` updates content bounds
and `rrui_gtk_patch_editor_redraw(...)` schedules refresh after backend
changes.

The GTK adapter uses the common `librustyui/patchbay.h` gesture/view
engine and `librustyui/gtk.patchbay.page.h` menu/page-color controls.
Selection filter semantics and page appearance are shared between client and
server. Hosts only provide topology and backend operations, so remote
authorization, live apply, undo and device-specific properties stay outside
the visual layer. RustyScript should attach to the host's typed control signal
dispatcher through stable block-instance IDs. Audio and IQ signals are **not**
sent through script VMs.

## Current migration status

This is a reusable **embedding/API foundation**, not yet feature-parity with
RustyRig's large, established GTK editors. The generic controller supports
canvas rendering callbacks, viewport, zoom/scroll, selection filters, block
drag dispatch, right-click and long-press menus. It does **not yet** render
all port/wire types itself, serialize pages, own undo/redo, or expose every
RustyRig menu and multi-block editing feature. Existing
`gtk.audio-routing.c` and `gtk.server-routing.c` have not yet been replaced
by instances of this new widget: they still contain substantial duplicated
code. The next migration is to move the common renderer and hit-test
implementation out of `rustyrig-fw/rrclient/gtk/gtk.graph.c` into RustyUI,
then replace both host canvas controllers with one instantiation each.

Do not tell downstream embedders that renderer or scripting are automatically
provided until those remaining pieces are migrated. Native GTK compile tests
are required before release.
