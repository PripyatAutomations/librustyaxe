# Instance-isolated RustyScript patchbay blocks

The reusable core in `librustyscript` supports dynamically declared
**control-signal** pins. Every block instance has its **own VM**, pin state and
`event block.pin` handler. This is not a subscription to the process-global
event bus, and no other instance sees the input event.

An example script (for a single block instance):

```rustyscript
event script.init {
    block.input("gate", "bool")
    block.output("led", "bool")
}

event block.pin {
    if (event.pin == "gate") {
        block.set("led", event.value)
    }
}
```

Use `rrs_script_block_new("script.1", source, emit_output, user)` to create an
instance and invoke `script.init` to register its pins. Supported pin data
types are `bool`, `int` and `float`; one instance is limited to 32 pins.
`rrs_script_block_attach(graph, id, instance, x, y)` adds the resulting
typed pins to the shared `rrs_patch_graph_t` topology. The C signal graph
represents bool as `RR_SIGNAL_BOOL` and both numeric types as
`RR_SIGNAL_NUMBER`. Input delivery uses `rrs_script_block_receive` for
the exact destination node, or `rrs_script_block_input` for the named input.

The handler receives `event.instance`, `event.pin`, `event.value` and
`event.previous`, and may call `block.get(name)` and
`block.set(output, value)`. Identical repeated input values are coalesced;
outputs can be forwarded by the host's graph callback, with a bounded per-event
output budget. Each script VM must execute on one serial owner context: audio
callbacks **must queue/coalesce** their events rather than invoke RustyScript.
A block never implicitly obtains TX/PTT authority.

**Integration status:** This is the isolated VM + pin schema + C topology
adapter and its native regression test. Client Routing and server SrvRouting
use distinct live audio graph/runtime adapters and do **not yet** have the
Add Script Block UI, serialized block-instance configuration, or live audio
delivery wired to this core. PCM/IQ signal pins are intentionally unsupported
until a bounded real-time-safe buffer/queue contract exists.
