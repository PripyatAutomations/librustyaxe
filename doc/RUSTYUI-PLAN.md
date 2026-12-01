# RustyUI implementation plan and handoff

## Architecture decisions

- Keep librustyui in the librustyaxe repository but independently packaged.
- librustyaxe depends only on system libraries. librustyscript depends on
  librustyaxe, not IRC or UI. librustyui requires both Axe and Script.
- GTK dependencies belong only to optional graphical backends. Develop TUI
  first; target GTK4 for the eventual graphical rewrite. Preserve existing GTK3
  until the replacement is ready.
- Bundle MIT libtermkey in librustyui/vendor/libtermkey, preserve attribution
  and CHANGES.rrui; use system libtinfo/ncurses terminfo, not curses rendering.
- RustyScript describes creation, placement, sizing, properties and bindings;
  native code owns rendering, interaction, widget lifetime and application logic.
- Share functional forms, not graphical parity. Waterfalls, spectrum, patchbay
  and video need not have terminal equivalents.
- Use a single native form state and action interface for all renderers.
- Preserve existing working frontends until their replacements are tested.

## Patchbay controller extraction (2026-12-01)

- [x] Add MIT-licensed `<librustyui/patchbay.h>` and `core/patchbay.c`.
  They provide backend-neutral panning, zoom, logical/screen transforms,
  selection by stable node ID, snapping and button-bound drag state.
- [x] Register the controller in the `librustyui` shared library build and
  include an independent `test_patchbay` regression target.
- [x] Start consuming the API from both RustyRig GTK Client Routing and
  Srv Routing for background panning; Srv Routing also uses it for wheel
  viewport movement.
- [x] Add shared modifier-aware selection, rectangle selection,
  group-displacement snapping and typed wire direction/type checks.
- [x] Adopt shared click-selection policy in both GTK Routing editors;
  adopt shared snap policy for client and server drag positions and
  common typed wire checks before server-side link validation.
- [ ] Move the rest of block dragging, live marquee adapters, cable gesture
  lifecycle, hit testing, keyboard navigation and menus into the common
  controller. Do not replace existing working routes with UI-only wires.
- [ ] Make GTK and TUI adapters use those shared actions, while graph
  validation, DSP execution, persistent edits and rrprotocol remain
  application-owned.
- [ ] Build and execute the complete dependent-package tests in the
  native development environment before marking the migration complete.

The controller does not include GTK, ncurses, DSP, radio control or network
headers. `rustyscript/patchbay` remains the independent C topology model.
Consumers must install the new RustyUI development package before rebuilding.

## Current checkpoint (2026-11-24)

Branches: PripyatAutomations/librustyaxe:librustyui-foundation and
PripyatAutomations/rustyrig-fw:librustyui-foundation. Not merged.
RustyScript anonymous dictionary expressions also on Axe main.

- [x] TUI extraction into librustyui.
- [x] Vendored libtermkey separation and attribution (cc2060a).
- [x] Common layout model, mandatory scripting dependency, capability query,
  transactional script loading (b93f9b8).
- [x] Anonymous dict expressions and nested dict shorthand (5770ea0 on main,
  3481f5e on foundation).
- [x] User reports core, headless and TUI color/completion tests passed.
- [x] User reports shared layout, property blocks, backend selection and
  atomic reload test passed.
- [ ] Standalone new RustyScript regression suite and Debian packaging verified.
- [ ] Full RustyRig consumer migration and test harness linker flags verified.
- [ ] Interactive renderers implemented. Current model is layout-only.

## Phase 1: common interactive state, TUI first

- [ ] Owned form instance independent of layout lifetime; stable widget IDs.
- [ ] Native action callback with form state, widget ID and action name.
- [ ] Shared values, checkbox state and list items with stable keys and
  selection preserved across refresh; distinguish display text from identity.
- [ ] Focus traversal skips hidden/disabled controls and ancestors.
- [ ] UTF-8 entry editing, cursor movement, delete/backspace, max character
  count, masked display and horizontal scrolling.
- [ ] List navigation, viewport, selection, activation.
- [ ] Modal dialog handling, Escape cancellation, Enter activation, Tab and
  Shift-Tab; no leaked input into chat or PTT hotkeys.
- [ ] Terminal-size-aware renderer with clipping and scrollable viewport,
  keyboard and mouse hit testing; sanitize untrusted terminal text.
- [ ] Integrate with existing libtermkey decoder, GLib input loop and redraw
  infrastructure. Do not introduce a second terminal input loop.
- [ ] Tests for focus, text, selection, actions, bounds and lifecycle.

## Phase 2: first production consumer (RustyRig)

- [ ] Inspect current TUI/GTK server picker and profile store APIs.
- [ ] Shared server picker script and profile editor script: profile list,
  folders/status, connect/new/edit/delete/cancel, host/port, transport,
  identity and TLS options as supported by existing profile model.
- [ ] Use application-owned profile IDs and actions; keep networking,
  credential handling and profile persistence in RustyRig.
- [ ] Confirm destructive operations, keep password fields masked.
- [ ] Package default scripts under /usr/share/rustyrig/scripts/client/ui/.
  Resolve per file: user ~/.config/rustyrig/scripts/client/ui/ overrides
  administrator /etc/rustyrig/scripts/client/ui/ overrides packaged default.
- [ ] Transactional reload: keep last working model on error; recover default.
  Future /ui list, reload, edit, reset, inspect commands.
- [ ] Test actual TUI picker and profile editing before replacing legacy code.

## Phase 3: GTK4 graphical replacement

- [ ] Optional backend consuming same form/layout state and action interface.
- [ ] Native GTK sizing, focus, accessibility, list/tree and dialog controls.
- [ ] Reuse same server picker/editor scripts, test functional parity.
- [ ] Extract reusable GTK components incrementally; preserve source licenses.
- [ ] Keep GTK out of core and TUI linkage.

## Build and release gates

Run make test, make -C librustyscript test, make -C librustyui test,
headless build WITH_UI=false, Debian binary package build, and RustyRig test
suite. Verify runtime dependencies with readelf and package metadata. Audit
consumer includes, test linker flags, SDK header installation and package
installation scripts before merging. Record actual test results, not assumptions.

## Script example

```c
ui.add(dict {
   kind = "dialog";
   id = "settings";
   label = "Server settings";
});
ui.add(dict {
   kind = "entry";
   id = "host";
   parent = "settings";
   label = "Hostname";
   width_chars = 30;
   max_length = 255;
});
```

The existing ui.add API consumes a dictionary snapshot. Native renderers,
live bindings and nested validation properties are not yet implemented.
Do not treat example syntax beyond the implemented API as shipped features.

## Handoff procedure

Update this document with each implementation milestone, relevant commit IDs,
tests actually run, unresolved defects, and the next concrete task. Keep this
document on the foundation branch alongside the implementation. The next task
is Phase 1 shared form state and nonblocking terminal renderer integration.

## Interactive TUI checkpoint

Implemented owned form snapshots, native actions, focus traversal, entry editing,
checkbox state, keyed list selection, and a nonblocking modal terminal renderer
using the existing input loop. Initial renderer uses vertical stacking (row/grid
geometry not yet implemented). Tests added; not yet run. Next: verify compile,
fix redraw and geometry edge cases, integrate actual RustyRig server picker.

## Phase 1b: terminal workspace and floating panels

Goal: functional terminal workspace comparable to the GTK workspace, not a
pixel-level recreation. Chat remains available alongside VFO, audio and other
controls. Extend the common RustyUI form model rather than embedding RustyRig
business logic in the terminal library.

- [ ] Add nonmodal panel instances with stable IDs, cell rectangles, visibility,
  z-order, focus, minimum dimensions, move/resize and optional collapse.
- [ ] Draw a clipped character-cell workspace and composite panels back-to-front;
  preserve the chat viewport and prevent ANSI escapes from untrusted text.
- [ ] Mouse title-bar dragging, resize edges, raise-on-click and close/collapse
  controls; keyboard-only panel selection, move and resize as alternatives.
- [ ] Modal forms take input priority; focused nonmodal panels consume only their
  own input. Explicit PTT safety: no accidental transmit while editing fields.
- [ ] Support docked left/right/top/bottom panels, floating panels and a chat
  center region. On narrow terminals collapse or hide optional panels rather
  than overlap controls or shrink chat below its minimum useful size.
- [ ] Persist per-workspace geometry and visibility through host-owned storage;
  clamp restored positions to current terminal size and recover after resize.
- [ ] Share scripts, IDs, bindings and actions with GTK. Cell sizes are the TUI
  backend's interpretation of layout; allow backend-specific overrides.
- [ ] Add reusable numeric frequency entry, mode/width selector, compact sliders,
  checkboxes, status indicators and simple signal/level meters. No waterfalls,
  graphical spectrum, patchbay or video required.
- [ ] First workspace demonstration: chat + VFO + audio controls + station
  status, with host mock values; then integrate live RustyRig actions.
- [ ] Test z-order, clipping, hit testing, focus, resize, persistence and modal
  priority; verify SSH and keyboard-only use.

Implementation order: stabilize the existing modal form renderer and complete
server picker integration first, then extract a cell-rectangle compositor and
introduce nonmodal floating panels. Do not create another terminal input loop.
The initial modal renderer is commit f516f21; it is not yet compiled/tested by
this session. Floating panels are planned, not implemented.

### Workspace prototype checkpoint

Implemented nonmodal panel registration, cell geometry, clipped overlay drawing,
z-order, mouse focus/raise and title drag/resize, Ctrl+arrow and Ctrl+keypad
spatial selection, keypad 5/Escape chat focus, modal priority. Terminals may
not report modified keypad keys distinctly. Existing chat draws beneath panels;
reserved/docked chat geometry, persistence, script geometry, native widgets and
live RustyRig integration remain outstanding. Workspace tests added, not run.

### Shared keyboard focus conventions

- Active panel frame/title uses bright cyan; inactive panel frames use ordinary
  cyan. Preserve an unmistakable focus indicator independent of widget focus.
- Carry spatial Ctrl+arrow / Ctrl+keypad navigation, keypad 5 chat focus,
  click-to-focus and raise, remembered per-panel control focus, and ordinary
  Tab/Shift-Tab/arrows/Space/Enter form navigation into GTK3 and future backends.
- GTK must not intercept ordinary entry editing or allow panel-navigation keys
  to leak to PTT; respect modal priority and use theme-appropriate contrast.
- TUI frame implemented with ANSI 16-color SGR; visual testing still pending.

### Production TUI integration checkpoint

Foundation merged into Axe main (9949362) and RustyRig main (8d28f32).
User reports reinstall-debs.sh builds, legacy TUI works and GTK starts without
new errors. RustyRig e42cf10 adds packaged server-picker.rrs/server-editor.rrs,
user/admin overrides, native profile list/select/connect/disconnect and basic
name/URL/user/password editor. Legacy picker fallback retained. New code not
yet compiled/tested. Editor lacks full GTK profile options, atomic multi-field
save and inline error label. Alt-X while modal, list refresh, compact row layout
and terminal repaint/cursor behavior require follow-up testing. Next stabilize
picker, then add VFO panel and audio controls. No GTK implementation changes.

### Tiled workspace checkpoint

Default side-column tiling reserves chat width; ordered weighted tile heights,
minimum sizes, automatic hiding on narrow/short terminals, draggable column
divider, directional focus. Structured full-screen tabs suppress tiles.
Floating panels remain optional. Dynamic labels support host state readback.
This is a side-column prototype, not yet an arbitrary recursive split tree;
vertical divider dragging, persistence, user rearrangement and compact forms
remain pending. Test geometry and redraw with real terminal before expanding.

Room workspace default: call the primary pane Main (not Chat); right column
user roster above VFO, weighted 2:1 subject to minimum usable heights.
Roster list fills available tile rows. Keep GTK unchanged.

### Default room workspace integration

RustyRig main 5b592f6 installs userlist.rrs and vfo.rrs and opens the 2:1
roster/VFO side column automatically. Main retains the original scrollback
and input. 0d747d4 consolidates layout lookup, logs actual selected paths,
validates required IDs/kinds and masked password fields, and packages
/etc/rustyrig/scripts/README.md. Source installs use the same distribution
path as Debian. User/admin files are independent overrides. New workspace
build/package and interactive rig testing still pending; GTK unchanged.

### Agreed architecture: scriptable native UI and addons (2026-11-25)

- RustyScript constructs widgets and workspaces, binds events, reads/writes
  widget properties and implements addon behavior. It does not draw widgets,
  emit terminal escape sequences or manipulate backend-native objects.
- RustyUI owns common widget models, sizing, layout, focus, lifetime, native
  input dispatch, and semantic theme properties. Backend renderers interpret
  those properties as terminal cells or native graphical widgets.
- Preserve and converge the existing script API (ui.add, ui.set, ui.val,
  ui.show and ui.* events, as exercised by RustyRig ascii-art.rrs) with the
  newer dictionary-based declarative layout interface. Do not claim the
  restricted layout VM already supports the full addon API.
- Share widget semantics, application bindings, actions and addon preferences
  across TUI and future GTK4. Backend capability checks permit graceful
  fallback for graphical-only widgets. Native widgets such as IRC preview,
  frequency entry, meters and file lists provide their own presentation.
- Persist workspace geometry, docking, zoom, collapse, visibility and ordering
  separately per backend; use stable script identity plus widget/panel ID
  to namespace saved state and addon instances. Shared functional settings
  must not be overwritten by backend-specific geometry. Restore safely when
  display size, available widgets or backend changes.
- Shared semantic themes with backend-specific overrides, mapped to terminal
  truecolor/256/16-color and future GTK4 CSS. Never confuse native control
  styling with explicit user-supplied IRC message colors. Theme lookup should
  follow user > administrator > distribution precedence.
- Addons participate in the same workspace, keyboard focus, docking and
  window-management system as built-in panels without backend GUI coding.
  Unload/reload removes owned widgets and event bindings safely. Keep host
  permissions and privileged radio operations authoritative in RustyRig.
- Default application UI should progressively become replaceable scripts.
  Do not change existing GTK3 during the TUI migration.

User screenshot confirms the default TUI roster/VFO tiles load and render.
Known bug: VFO tile uses uppercase membership search against room reference
strings rather than the room VFO bitmask; top status line shows valid frequency
while tile says No active VFO. Next implementation: fix binding, theme model
and terminal rendering (filled headers, Main frame, input area, focus styling,
frequency emphasis), then expose workspace placement and persistent geometry.
This section records design decisions, not completed features.

### Preview implementation checkpoint

Added backend-neutral RGB theme roles, keyfile parser, terminal palette mapping
and themed panel backgrounds, title bars, selection and footer. List rows
can carry a typed RGB foreground without accepting terminal escape codes.
Full Main frame, inline layout, tab strips in TUI and live reload still pending.
No build or interactive testing performed yet.
