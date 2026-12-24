# Reusable RustyUI patchbay API

The patchbay user-interface primitives live in **librustyui**, not in a
particular radio client. The core headers are MIT-licensed and do not require
GTK, Cairo, Pango, an audio engine, or RustyRig's network protocol.

## Ownership boundaries

| Layer | Owns | Does not own |
|---|---|---|
| `librustyui/patchbay.h` | Viewport, selection, drag/zoom/pan, generic interaction | DSP processing or graph persistence |
| `librustyui/shape.h` | Shape paths, pin geometry, graph-port lookup/hits | Application-specific block types |
| `librustyui/patchbay.style.h` | I/O strip proportions, signal colors, port label bounds, cable mating, chevrons and sag | Toolkit rendering |
| `librustyui/patchbay.legend.h` | Common signal and silhouette legend metadata | Human-language localization |
| Application adapter | Draw via Cairo/GTK, web canvas, terminal, etc.; tooltip, accessibility, theme | Redefining core socket positions or signal compatibility |
| Application graph | Type/rate/permission checks, real connections, page ownership, trunks | Visual connector offsets |

A block's **silhouette denotes its kind**. The teal input/blue output area
denotes direction, and the **actual pin background and cable** share the
type's color. In other words, a red PTT input is red even though it sits in
the teal input section; a purple right-channel output is purple even though
the surrounding strip is blue. No type/permission inference comes from color.

## Faceplate layout contract

The routing editor is equipment UI: readable labels and deliberate spacing
take priority over fitting the maximum number of blocks on screen. The
common GTK faceplate is 240 logical pixels wide. Width remains bounded;
ordinary rectangular modules wrap titles and descriptions to at most two
lines per caption, using the same Pango font metrics for measurement and
painting. Long unbroken identifiers can break at character boundaries.
Socket tabs use measured label widths within their input/output columns;
tall rows can wrap, while compact rows use ellipses when necessary.

The shared height calculation reserves a separate description lane below
the sockets when needed for ordinary typed/PCM faces. It does not depend
on changing runtime text, so receiving telemetry must not resize a block
or move a socket. Specialized rack, IC, PTT and DSP status faces retain
their own reserved geometry. Full strings belong in metadata/tooltips
rather than being discarded from the graph.

Before introducing variable node widths, make every host consumer
(layout, selection, wire endpoints, dragging, trunk/IC placement and
obstacles) use the same width calculation. Do not expand a block only
during paint: the visible jack must match the actual patchable endpoint.

## Paired trunk blocks

`patchbay.trunk.h` and `core/patchbay.trunk.c` provide a shared
adapter over the real `rustyscript/patchbay` graph. Call
`rrui_trunk_create(graph, active_page, x, y, a, b)` to create **both**
ends side-by-side on the current page. Then use
`rrui_trunk_send_to_page(graph, a_or_b, target_page)` to move exactly
one end. The other end stays where it was created. Moving a connected
block across a page boundary fails if doing so would strand a direct
physical cable.

`rrui_trunk_block` returns a presentation snapshot with per-port
socket positions, type, direction, role, label and a height that grows
in 34px increments. Both ends keep a neutral SPARE socket. The first
wire connected at either A or B binds the pair's type, role, and
opposite directions; the channel is labelled `A>B` or `B>A` on
**both** ends. A new spare appears automatically. No more than 31
circuits can be bound with the current 32-slot capacity, preserving a
spare at all times. Deleting either end removes the pair.

Rendering these snapshots in a frontend is not sufficient to
enable live audio or serial routing: its source and sink adapters must
be connected to the authoritative graph and preserve server ACL and
PTT checks. Neither creation nor display grants transmit permission.

## Existing RustyRig GTK adapter

`rustyrig-client/rrclient/gtk/gtk.graph.c` currently translates RustyUI's
backend-neutral paths, label/pin layouts, and signal colors into Cairo/Pango.
It is shared by Client Routing and Srv Routing. The GTK context-sensitive
legend uses the same shared definitions. Wire curves and hit testing use
`rrui_patch_wire_bezier`, while exact socket coordinates use
`rrui_patch_wire_mate`; neither should introduce a visual gap.

Both Client Routing and SrvRouting call the same `rr_gtk_graph_draw_foreground`
Cairo adapter. The adapter must not keep different connector implementations
for server-provided named ports and client gain/PCM ports. Both now obtain
faceplate bounds from `rrui_patch_face_port_layout`, triple
`<<<`/`>>>` symbols from `rrui_patch_connector_chevron_points`, and
single wire destination `<`/`>` shapes from
`rrui_patch_wire_endpoint_points`. The color band, connector symbol and
wire end are independent; neither glyph alters the socket's electrical
coordinate or its hit test.

The server and client can still expose different block capabilities:
gain sliders, server-backed sound devices, and local DSP controls need
different model data. Those controls should be added through the common
renderer rather than painted in duplicated patchbay drawing code.

The legacy Rackbay face is intentionally a **different style** (recessed
metal sockets), but shares socket coordinates, types, and routing semantics.

## Schematic view, stable sockets and plugin symbols

The schematic is an alternate **presentation of the same authoritative graph**,
not a second connection editor. The shared implementation is in
`gtk.schematic.viewer.h`, `gtk.schematic.h`, `schematic.h`, and
`gtk.schematic.storage.h`.

* The host passes a graph snapshot to `rrui_gtk_schematic_viewer_widget_new`
  to embed it in a tab or `rrui_gtk_schematic_viewer_open_ex` to open a window.
  Both use the same viewer. A prepared snapshot can be constructed with
  `rrui_schematic_viewer_refresh` and displayed later using
  `rrui_gtk_schematic_viewer_window_from_snapshot`, avoiding GTK window
  creation inside a canvas draw callback.
* A `rr_gtk_graph_port_t.socket_id` is its **stable, module-local ID**;
  zero denotes a legacy port whose array index is the provisional fallback.
  Port captions and array indices are not stable identities. A schematic net
  is identified by the source block ID **and source socket ID**, never by
  matching a caption.
* An optional `rr_gtk_graph_node_t.schematic` points to a
  `rrui_schematic_spec_t`. Its `symbol_ref` is a namespaced identifier,
  `pins` declare terminal positions (`W:25`, `E:50`, etc.), and optional
  `path` contains normalized CAD drawing commands. The shared viewer **copies**
  these arrays before retaining the graph. Invalid path commands are rejected
  and the renderer falls back to a box.
* A paired trunk is shown by **labeled peer references**, not a fabricated
  electrical cable. If the host has not provided a destination page, the
  display uses the stable peer ID rather than guessing its location.
* The layout is local presentation state. Position and quarter-turn rotation
  are stored by `rrui_schematic_storage_t` using a host-provided get/set
  adapter. Layout drag changes are persisted once on release, not per mouse
  event. Ctrl+Z and Ctrl+Shift+Z operate on schematic history without changing
  the executable graph. During movement the vector preview suppresses
  expensive cable routing and redraws the final maze routes on release.
* `rrui_schematic_viewer_refresh` preserves positions and rotations by stable
  block ID across topology changes. An unchanged topology retains its layout
  undo history; a changed node set starts a fresh history.
* The renderer draws CAD-style line art and can export SVG. A separately
  toggled 20-unit alignment grid does not alter snap-to-grid behavior.

For a plugin-defined symbol:

```c
static const rrui_schematic_pin_t pins[] = {
   {.socket_id=7, .side=RRUI_PIN_LEFT, .offset=.25},
   {.socket_id=8, .side=RRUI_PIN_RIGHT, .offset=.75}
};
static const rrui_path_command_t outline[] = {
   {.kind=RRUI_PATH_MOVE, .x1=0., .y1=.5},
   {.kind=RRUI_PATH_LINE, .x1=.5, .y1=0.},
   {.kind=RRUI_PATH_LINE, .x1=1., .y1=.5},
   {.kind=RRUI_PATH_CLOSE}
};
static const rrui_schematic_spec_t schematic = {
   .symbol_ref="example:my-effect",
   .pins=pins, .pin_count=2,
   .path=outline, .path_count=4
};
/* Assign node.schematic=&schematic; and port.socket_id=7/8 in the adapter. */
```

The plugin provides declarative geometry only; rendering does not run
RustyScript or mutate PTT/PCM/serial connections. The host still validates
actual graph edits and permissions independently.

GTK schematic checks run in the `gtk-patchbay-renderer.yml` workflow. The
standalone runtime regression exercises terminal rotation, stable sockets,
layout refresh, persistence, CAD paths and paired trunk references.

## Help and page semantics

`Alt+?` toggles context help; `F1` remains an alternative.
Patchbay help lists the shape vocabulary, actual signal colors, directions,
and basic gestures. Application adapters may supply help for other views.

Each page has its own viewport and annotations. Graph execution is shared;
only paired trunks may intentionally represent interpage connectivity.
Moving blocks or annotations transfers ownership, not a copy. Direct
cross-page wires must be rejected by the application graph API, **not** merely
hidden by the renderer.

## Tests

Run:

```sh
make -C librustyui test
```

`tests/test_shape.c` covers all shared silhouettes and connector bounds.
`tests/test_patchbay_trunk.c` covers paired creation, page moves, labels, spare pins and deletion.\n`tests/test_patchbay_style.c` covers typed colors, direction-specific
port layouts, I/O strips, exact socket mating, cable sag, and chevrons.

## Remaining extraction work

The client still owns some GTK-specific presentation and input processing:
canvas marks/annotation editing, menus, runtime graph snapshots and custom
gain controls. A future optional `librustyui-gtk` adapter should move
these without making the MIT-licensed backend-neutral core depend on GTK or
copying GPL client implementation into MIT code. Server routing also needs
authoritative page/trunk validation across all wire families before it can
promise fully functional interpage PCM/serial routing.
