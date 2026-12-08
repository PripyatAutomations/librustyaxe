# Semantic actions and graph history

The action registry is owned by the application model's execution context, not
by a window or a toolkit. GTK, curses, a headless host and a RustyScript VM can
invoke the same registered action. Descriptors supply a stable ID, a description,
a definite GVariant tuple signature and explicit recording/reversibility flags.

Handlers validate and authorize the operation before applying it. A failed
handler must leave the model unchanged. A successful reversible handler returns
an owned inverse action and arguments. An asynchronous request being queued is
not a successful action: hosts must wait for authoritative completion before
recording it or committing history. External changes invalidate inverses unless
the host can prove their continued validity.

## Script bindings

A host creates a registry with `rrui_actions_new()`, registers its allowed
actions, and attaches a VM with `rrui_actions_bind()`. Registry lifetime exceeds
that of the attached VM. All accesses occur on the owning execution context;
handlers cannot re-enter the registry.

The library provides these natives when bound by a host:

- `action.list()`, `action.invoke(id, tuple_text)`
- `action.history.list()`, `action.history.undo()`,
  `action.history.redo()`, `action.history.clear()`
- `action.macro.start()`, `action.macro.pause()`,
  `action.macro.resume()`, `action.macro.stop()`

Arguments are parsed using the registered GVariant tuple type.
For example, with the generic patchbay adapter registered:

```
action.invoke("graph.node.add", "('source', 0.0, 0.0)");
action.invoke("graph.node.add", "('sink', 200.0, 0.0)");
action.invoke("graph.socket.add", "('source', 1, 9001, true, 'OUT')");
action.invoke("graph.socket.add", "('sink', 5, 9001, false, 'IN')");
action.invoke("graph.connect", "('source', 1, 'sink', 5)");
```

Socket IDs are stable within a node; type identifiers are payload identities,
not display labels. The adapter supports construction, movement, socket labels,
ordinary cables and cable muting. Removal is restricted to operations with an
exact inverse (last empty node, unused socket or eligible cable). Trunks and
general destructive edits need full transactions. Direct graph mutations
invalidate the adapter's revision; explicit resync discards stale history.

Recording is opt-in and only includes successful explicitly recordable actions,
including inverse operations performed while recording. A nonrecordable mutation
or size overflow invalidates the recording instead of silently exporting a
partial script. Pausing deliberately omits actions. Do not mark credential or
private-data actions recordable. Stopping returns editable RustyScript source
with an explicit /recorded-macro command; it does not install or execute it.

## Snapshot history

The indexed snapshot history API tracks capture timestamps and revisions.
A restore selection must be checked against the displayed revision, and
the cursor advances only after the application successfully restores the
snapshot. The reusable GTK browser does not own application state.

## Remote graph boundary

The remote-pin receiver in rustyscript/remote.pin.h uses a domain, node,
numeric socket and payload type identity. Authentication, endpoint publication,
subscription authorization, negotiated codecs and local proxy mapping belong
to the host transport. The local connection manager assigns increasing epochs;
stale epochs and duplicate sequences cannot deliver. State signals allow
skipped sequences; ordered signals invalidate on gaps. Opening, closing or
receiving malformed data invalidates the local sink. Hosts must impose lease
expiry, queue limits and hardware fail-safe policies, especially for PTT.

This primitive does not itself implement rrprotocol messages, network discovery,
a server-side graph service or transmit authority. Those integrations must use
acknowledged operations and normal permission checks.

## Verification

The semantic-actions CI workflow exercises real RustyScript replay, typed graph
delivery, undo/redo and the GTK history browser under Xvfb. The RustyScript
test target includes the remote-pin receiver tests.
