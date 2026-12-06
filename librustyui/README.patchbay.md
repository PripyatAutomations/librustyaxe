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

## Existing RustyRig GTK adapter

`rustyrig-fw/rrclient/gtk/gtk.graph.c` currently translates RustyUI's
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
`tests/test_patchbay_style.c` covers typed colors, direction-specific
port layouts, I/O strips, exact socket mating, cable sag, and chevrons.

## Remaining extraction work

The client still owns some GTK-specific presentation and input processing:
canvas marks/annotation editing, menus, runtime graph snapshots and custom
gain controls. A future optional `librustyui-gtk` adapter should move
these without making the MIT-licensed backend-neutral core depend on GTK or
copying GPL client implementation into MIT code. Server routing also needs
authoritative page/trunk validation across all wire families before it can
promise fully functional interpage PCM/serial routing.
