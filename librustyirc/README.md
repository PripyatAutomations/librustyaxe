# librustyirc

MIT-licensed IRC library built alongside MIT-licensed librustyaxe. The source is maintained in this repository, but is a separate ELF shared library and Debian runtime/development pair. It requires librustyaxe; librustyaxe does not require IRC.

From the repository root: `make`, `make test`, `make install`, `make uninstall`. `make deb` builds the four Debian binary packages, and `make src-deb` builds source packaging.

## Paced channel auto-joins

Configure auto-join channels on an `irc_conn_t` with
`rustyirc_connection_set_autojoin(connection, "#one, #two, #three")`
before connecting. After welcome numeric `001`, call
`rustyirc_connection_poll(connection)` on the owner's existing transport
poll loop. The first JOIN is eligible immediately; subsequent channels are
sent **2.5 seconds apart**, with no sleeps or background threads.

The queue belongs to the connection: separate IRC servers are paced
independently, manual JOINs are immediate, and pending joins are discarded
on reset/disconnect (then restarted after a new welcome). Send backpressure
defers the same JOIN rather than silently skipping a channel. As with the
other connection APIs, invoke configuration, feed and poll serially.

RustyRig's GTK/TUI client calls this poll from both native TCP and Mongoose
transports. WebSocket/rrprotocol room auto-joins are separate and unchanged.
