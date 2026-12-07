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

## Debian packages and runtime dependencies

The optional renderer is built and staged by the top-level makefile when
`WITH_GTK=true` (or `auto` with GTK3 SDK installed). The Debian defaults
are GTK-enabled unless you choose `pkg.librustyaxe.noui` or
`pkg.librustyaxe.nogtk`.

- `librustyui1` and `librustyui-dev` remain toolkit-neutral: **no GTK
  runtime dependency**. They include the shared UI models, viewport logic,
  selection, palettes and geometry
- `librustyui-gtk1` contains `librustyui-gtk.so.1` and acquires its GTK
  runtime dependency via Debian `${shlibs:Depends}`
- `librustyui-gtk-dev` contains the linker symlink and pkg-config file and
  explicitly depends on `libgtk-3-dev` and the matching UI development
  packages

Build the GTK-backed library without curses/Pulse/ALSA, or exclude it
entirely for a headless build:

```sh
make WITH_GTK=true WITH_CURSES=false
DEB_BUILD_PROFILES="pkg.librustyaxe.nogtk" dpkg-buildpackage -b -us -uc
```

### Standard gates and timers, without RustyRig dependencies

The `librustyui/patchbay.blocks.h` catalog supplies stable action IDs,
labels, geometric shapes and control pin counts for AND/OR/XOR/NOT/NAND/
NOR/XNOR gates, Boolean constants, and duration/delay/repeat/daily/solar
timers. Use `rrui_patch_builtin_count()`, `rrui_patch_builtin_at()` and
`rrui_patch_builtin_find()` to construct your palette.

**Execution lives outside the UI:** `librustyscript/audio.logic.h` already
implements bounded, fail-closed Boolean gates and numeric thresholds;
`librustyscript/control.graph.h` provides the reusable named-pin logic
graph; RustyScript scheduling/solar utilities handle timer clocks. The
existing RustyRig timer editor still owns some UI state, persistence, and
graph/source dispatch. The RustyUI catalog never authorizes outputs/PTT,
spawns devices or runs real-time DSP.

## Shared GTK graph renderer

The real GTK graph renderer now **lives in RustyUI**, not in the RustyRig
client repository:

- `gtk.patchbay.render.h` — shared graph node/port/edge types, painter,
  hit-testing, rackbay faces, typed pin labels, cable highlights and layout
- `gtk.patchbay.render-impl.h` — the implementation, compilable in one
  translation unit of any GTK3 application (no RustyRig header or config
  dependency)
- `gtk.patchbay.controls.h` — one GTK3 Arrange/Distribute menu,
  styled pin legend and zoom footer, Routing's wheel/trackpad policy,
  Wires/Highlight/Duplicate and Send to Page menus, movement settings,
  and keyboard shortcut decoding for local, remote and embedded editors
- `gtk.patchbay.page.h` — shared page selector and properties dialog
  with optional name, description and background color
- `patchbay.group.h` — GTK-independent grouped drag, obstacle avoidance,
  hybrid/shove movement and transactional collision propagation. Routing is
  the behavioral baseline; both RustyRig editors now call this same engine
- `patchbay.wire.h` — wire curves, sag, endpoints and hit-testing geometry
- `gtk/renderer.c` and `gtk/GNUmakefile` — optional shared
  `librustyui-gtk.so` build so applications need not compile the renderer

Build the optional renderer with:

```sh
make -C librustyui WITH_CURSES=false all
make -C librustyui gtk
# after installing the core and headers: make -C librustyui gtk-install
# consuming app: pkg-config --cflags --libs librustyui-gtk
```

A host's draw callback can call
`rr_gtk_graph_draw(cr, nodes, count, edges, edge_count)` on its translated
canvas. Shapes, sockets and wire endpoints are the same on local and remote
hosts; app-specific blocks must construct the common view structures.
Appearance is set explicitly with `rr_gtk_graph_set_appearance(style, detail)`
rather than reading another application's configuration singleton. The
header-only implementation is an alternative to linking `librustyui-gtk`;
**do not use both**, or you will get duplicate symbols.

The project-owned GTK renderer and toolkit-neutral RustyUI core are both
**MIT-licensed**. The author has approved relicensing the reusable renderer;
embedding applications retain their own license and graph-runtime responsibilities.

The GTK adapter uses the common `librustyui/patchbay.h` gesture/view
engine and `librustyui/gtk.patchbay.page.h` menu/page-color controls.
Selection filter semantics and page appearance are shared between client and
server. Hosts only provide topology and backend operations, so remote
authorization, live apply, undo and device-specific properties stay outside
the visual layer. RustyScript should attach to the host's typed control signal
dispatcher through stable block-instance IDs. Audio and IQ signals are **not**
sent through script VMs.

## One editor, separate authorities

**Routing is the reference for patchbay appearance and interactions.**
SrvRouting is not a separate canvas product: it is the same RustyUI
editor connected to a remote graph authority. The server-specific toolbar
may provide server selection, device discovery, revision/conflict status,
live apply, and authorization feedback. It must not implement its own
block geometry, drag physics, selection, page presentation, menus, or
drawing rules.

The shared `patchbay.group.h` controller owns frozen drag snapshots,
rigid multi-block movement, grid snapping (including grid origin),
bounded per-frame motion, obstacle avoidance, sustained-pressure shove,
and restoration of displaced neighbors. The same algorithm is now used
by both RustyRig Routing and SrvRouting; GTK's `rr_gtk_graph_shove`
compatibility function delegates to this toolkit-independent engine.
Hosts only apply the resulting positions to their authoritative graph
or local layout and are responsible for validation, undo and persistence.

Do not introduce `routing_*` and `server_routing_*` copies of the same
canvas behavior. New shared gestures should land in RustyUI with tests,
then be consumed by both adapters. If a difference is genuinely
server-only, make it a capability or callback instead.

## Current migration status

This is a reusable **embedding/API foundation**, not yet feature-parity with
RustyRig's large, established GTK editors. The generic controller supports canvas rendering callbacks, viewport,
zoom/scroll, selection filters, marquee selection, grouped block dragging,
block-property double-click, shortcut dispatch, and context menus.
The library also owns shared move/obstacle physics used by both RustyRig
routing editors. It has the shared graph renderer available to host draw callbacks but does
**not yet** automatically assemble typed graph snapshots, serialize pages,
own undo/redo, or expose every RustyRig menu, page-management action,
annotation tool and multi-block editing feature. Existing
`gtk.audio-routing.c` and `gtk.server-routing.c` have not yet been replaced
by instances of this new widget: they still contain substantial duplicated
code. The **renderer migration is complete**: `rustyrig-fw/rrclient/gtk/gtk.graph.c`
and its header are thin compatibility wrappers around the RustyUI
implementation. **The grouped movement engine, marquee geometry and
autopan math are now shared** and used in the RustyRig host canvases.
The full widget migration is not finished: replace the two host-specific
canvas event controllers with embedded-editor instances and migrate flow
controllers, graph-specific property actions, annotation event handling
and undo/redo into RustyUI before claiming full parity. The page and wire
context menus, Arrange menus, movement settings, page properties form,
zoom footer, pin legend, pointer-wheel behavior and keyboard shortcut
decoding already share GTK builders. Only graph authority adapters should
own permissions, typed graph edits, server revisions and persistence.

Do not tell downstream embedders that renderer or scripting are automatically
provided until those remaining pieces are migrated. Native GTK compile tests
are required before release.
