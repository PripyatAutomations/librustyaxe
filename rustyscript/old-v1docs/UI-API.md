> **Historical snapshot — superseded documentation.** This copy predates the central documentation migration. Use [RustyScript widget and packing API](https://github.com/PripyatAutomations/rustyrig-doc/blob/main/reference/scripting/ui.md) for reviewed guidance. Original [source revision](https://github.com/PripyatAutomations/librustyaxe/blob/d34114ab6a758a1376ef6277434af5f678a1e266/rustyscript/UI-API.md).

# RustyScript UI API reference

> Status: **experimental, source-based reference** (December 2026). This document
> describes APIs implemented in the interpreter and the current RustyRig client
> host. It is not a promise of a stable ABI or that every frontend implements
> every widget. Its examples use the current required braced control-flow syntax.

**Related documentation:** [RustyScript language and VM](../README.md) ·
[RustyUI layout model](../../librustyui/ui.h) ·
[RustyRig UI controls, events and host capabilities](https://github.com/PripyatAutomations/rustyrig-fw/blob/main/doc/RUSTYSCRIPT-UI.md) ·
[RustyRig scripting API reference](https://github.com/PripyatAutomations/rustyrig-fw/blob/main/doc/RUSTYSCRIPT.md) ·
[Beginner tutorial](https://github.com/PripyatAutomations/rustyrig-fw/blob/main/doc/RUSTYSCRIPT-START-HERE.md).

## Architecture and availability

`librustyscript` supplies the **`widget` value type**, its method dispatch,
and basic `.id`, `.text`, and `.value` syntax. **No GUI is created
by the language runtime itself.** The embedding application registers the
`ui.*` native functions, owns the widgets, and implements their presentation
and event delivery. Consequently, widget factories are unavailable in an
unconfigured standalone VM, in server scripts without a GUI host, or in a
headless client.

The current RustyRig **executable script UI** uses `rrclient/script.c` as
the native bridge and `rrclient/gtk/gtk.script-gui.c` as its GTK3 renderer.
Commands are delivered asynchronously. The RustyUI **declarative form/layout
VM** uses `librustyui/core/layout.c` and supports TUI and GTK3 form models.
The two contexts have different factory argument shapes; see below.

The `widget` value is an **opaque, owner-scoped ID**, not a `GtkWidget*` or
curses address. Saving a handle does not keep the native object alive.
Destroying a control or unloading its script invalidates its target. The host
cleans up script-owned controls on unload. Do not use saved IDs as proof that
a widget still exists, and do not access widgets owned by another script.

## Executable client script API

These native functions are available only when the host has registered the
client GUI API. The function signatures are source-level, not C ABI types.

| Function | Arguments | Returns | Meaning |
| --- | --- | --- | --- |
| `ui.window.create` | `(id, title)` | `widget` | Top-level customizable **dialog** |
| `ui.panel.create` | `(id, title)` | `widget` | Dockable floating panel |
| `ui.utility.create` | `(id, title)` | `widget` | Utility/overlay panel |
| `ui.column.create` | `(parent, id)` | `widget` | Vertical box |
| `ui.row.create` | `(parent, id)` | `widget` | Horizontal box |
| `ui.button.create` | `(parent, id, label)` | `widget` | Pushbutton |
| `ui.entry.create` | `(parent, id, label, initial_value)` | `widget` | Text entry |
| `ui.widget.create` | `(parent, kind, id, label[, initial_value])` | `widget` | Any kind supported by the host |
| `ui.widget.get` | `(id)` | `widget` | Construct a typed handle for a known script-local ID |
| `ui.pack` | `(parent, child[, options_dict])` | `bool` | Set a child's layout options in a box |
| `ui.show`, `ui.hide`, `ui.destroy` | `(id_or_widget)` | Host result | Visibility/lifecycle commands |
| `ui.set` | `(id_or_widget, value)` | Host result | Update the widget's logical value |
| `ui.val` | `(id_or_widget)` | Value or `null` | Last known/cached value |

`ui.widget.get` validates ID syntax; in the executable client host it does
**not** synchronously confirm that a renderer-side widget exists. Use it for
IDs your own script created. The `ui.widget.create` factories do not perform
automatic packing beyond their frontend's existing default: call `pack`
when a child needs explicit sizing or alignment.

Legacy `ui.dialog(id,title)`, `ui.panel(id,title)`,
`ui.utility(id,title)`, `ui.add(parent,kind,id,label[,value])`,
`ui.set(id,value)`, and other string-ID calls are retained. In the new API,
`ui.window.create` currently means a *dialog*, not a generic bare OS window.

### Complete example: two independently controlled windows

```rustyscript
script("/widget-demo", "Show two script-owned windows", {
    widget settings = ui.window.create("demo_settings", "Settings")
    widget body = ui.column.create(settings, "demo_body")
    widget callsign = ui.entry.create(body, "demo_call", "Callsign", "")
    widget save = ui.button.create(body, "demo_save", "Save")

    body.pack(callsign, dict { expand=true; fill=true; fit_width=true; padding=6; })
    body.pack(save, dict { expand=false; fill=false; align="end"; padding=6; })

    widget status = ui.panel.create("demo_status", "Status")
    widget status_body = ui.column.create(status, "demo_status_body")
    ui.widget.create(status_body, "label", "demo_message", "Ready")

    settings.show()
    status.show()
})

event ui.click {
    if (event.id == "demo_save") {
        ui.set("demo_message", "Callsign: " + string.str(ui.val("demo_call")))
    }
}

event script.fini {
    ui.destroy("demo_settings")
    ui.destroy("demo_status")
}
```

The `settings`, `save`, etc. variables above belong to the command
invocation. **They are not script globals**: a later `event ui.click` handler
identifies widgets by stable ID (or retrieves a handle with `ui.widget.get`).
Use `state.*` for host-supported cross-event state, not a local variable.

### Handle syntax

| Expression | Behavior |
| --- | --- |
| `widget h = ui.widget.get("id")` | Declare a handle |
| `h.id` | Read the underlying ID as a string |
| `h.text` / `h.value` | Read the current cached logical value via `ui.val` |
| `h.text = "Apply"` / `h.value = 5` | Dispatch `ui.set` |
| `h.show()` / `h.hide()` / `h.destroy()` | Dispatch corresponding `ui.*` action |
| `h.set(value)` / `h.val()` | Value operation |
| `h.pack(child[, dict])` | Equivalent to `ui.pack(h,child[,dict])` |

A `widget` compares equal to another handle with the same ID or to the
matching string. Thus `event.id == h` works **when `h` is in scope**.
A reference can be copied or stored in arrays/dictionaries; its lifecycle
still belongs to the host. Properties other than `id`, `text` and `value`
(such as `enabled`, `visible`, `parent`, `pack.hexpand`) **are not yet
live widget-object properties**; use existing host functions or explicit
packing requests where supported.

## Layout and packing

Use a row or column container to determine the basic placement order:

```rustyscript
widget row = ui.row.create(parent, "button_row")
widget action = ui.button.create(row, "apply", "Apply")
row.pack(action, dict { expand=false; fill=false; padding=8; side="end"; })
```

Options may be omitted (`row.pack(action)`), in which case the current
frontend's defaults are preserved. GTK applies the options through the
existing `GtkBox` child packing and alignment APIs. `expand` allocates
extra space along the box axis; `fill` controls filling its allocated slot.
They are deliberately separate.

| Key | Type | Implemented GTK3 behavior |
| --- | --- | --- |
| `expand` | bool | Extra space along the parent box axis |
| `fill` | bool | Fill allocated slot |
| `hexpand`, `vexpand` | bool | Widget expansion requests on each axis |
| `fit_width`, `fit_height` | bool | Axis expansion + fill alignment when true |
| `align` | string | `start`, `center`, `end`, or `fill` on the cross axis |
| `padding` | int | GTK box child padding, 0–256 |
| `min_width`, `min_height` | int | GTK widget size request, 0–4096 |
| `position` | int | Reorder child in the box (0–1024) |
| `side` | string | `start` / `end` (`GtkPackType`) |

The host encodes only the recognized keys. Packing is currently applied
to GTK3 row/column box children (including appropriate frame wrappers).
Unsupported container/backends may ignore requests; this is not a fully
portable grid/flow layout contract yet. `max_width`, `max_height`,
`homogeneous`, and mutable `handle.pack.*` properties are **not
implemented** by this executable GUI packing bridge.

## Widget events and scheduling

GTK sends script-local events such as `ui.click`, `ui.change`,
`ui.close` and `ui.response`; inspect `event.id` and `event.kind`
to distinguish widgets. Dialog responses also expose `event.answer`
and `event.accepted`. The event bus uses owner-scoped delivery. UI
commands are queued, not immediate GTK calls; `ui.val` reads the
script-host cache, not an on-demand native widget getter.

For precise widget kinds, initial-value syntax, special controls, dialog
responses, geometry methods (`ui.size`, `ui.place`, `ui.root`,
`ui.shrinkwrap`) and permitted control bindings, consult the
[RustyRig UI reference](https://github.com/PripyatAutomations/rustyrig-fw/blob/main/doc/RUSTYSCRIPT-UI.md).

## Declarative RustyUI layout files (different API)

The shared `librustyui` form loader evaluates layout-only source, commonly
`rrscripts/ui/*.rrs`, using the same interpreter but a **different native
binding set**. It deliberately models forms for both GTK and TUI rather than
executing a client's `ui.click` callbacks.

In these files **`ui.widget.create` takes one dictionary argument**,
not the five-argument executable-client form:

```rustyscript
widget dialog = ui.widget.create(dict {
    kind="dialog"; id="server"; label="Server configuration";
})
widget row = ui.widget.create(dict {
    kind="row"; id="controls"; parent="server";
})
widget entry = ui.widget.create(dict {
    kind="entry"; id="name"; parent="controls"; label="Name";
})
row.pack(entry, dict { expand=true; fill=true; padding=4; })
```

The declarative model retains `ui.add(dict {...})`, `ui.pack`,
`ui.unpack`, `ui.set`, `ui.get`, `ui.remove` and
`ui.capability`; `ui.widget.get(id)` returns a typed handle to a
model widget that already exists. The declarative `rrui_pack_options_t`
currently supports `padding` (0–64), `expand`, `fill`, `row`,
`column`, `x` and `y`. It does **not** have the executable GTK
bridge's `fit_width` or `align` arguments. The form loader validates
the full layout and atomically replaces its model on success.

**Do not copy positional executable UI factory calls into declarative
layout files or vice versa.** Hosts should document their registered
native signatures; the language can only dispatch the bindings a host
actually registered.

## Testing and source of truth

- Runtime and language behavior: `rustyscript/runtime.h`,
  `rustyscript/runtime.c`; `make -C rustyscript test`.
- Shared declarative layouts: `librustyui/ui.h`,
  `librustyui/core/layout.c`, `librustyui/tests/test_layout.c`.
- Executable RustyRig binding registrations: `rrclient/script.c`;
  frontend: `rrclient/gtk/gtk.script-gui.c`.
- RustyRig package examples: `rrscripts/cfgwizard.rrs`,
  `rrscripts/voltmeter.rrs`, `rrscripts/wire-sag.rrs`;
  model-only forms: `rrscripts/ui/*.rrs`.

This page intentionally separates **language features**, **host-provided
APIs**, **backend support**, and **proposals**. For a generated user
handbook, link to the canonical chapter rather than copying APIs into
multiple divergent documents.
