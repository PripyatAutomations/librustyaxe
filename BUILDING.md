# Standalone librustyaxe build

librustyaxe remains MIT licensed. It builds independently of rustyrig-fw and
librrprotocol on Debian/Linux.

Install prerequisites:

```sh
sudo apt install build-essential pkg-config libglib2.0-dev libbsd-dev libncurses-dev
make -j4
make test
make DESTDIR=/tmp/axe-root install
```

The build emits a versioned shared library with SONAME `librustyaxe.so.0`,
a development linker symlink, public headers and pkg-config metadata.
Supported overrides include PREFIX, LIBDIR, INCLUDEDIR, DESTDIR, CC,
CPPFLAGS, CFLAGS and LDFLAGS.

The standalone build defaults to `WITH_MONGOOSE=false`, even if
`mongoose-webserver-source` is installed. To explicitly build the legacy
Mongoose adapter, use `WITH_MONGOOSE=true` with `/usr/src/mongoose.c` and
`/usr/include/mongoose.h` installed, or `WITH_MONGOOSE=auto` to enable it
only when both are present. Set `MONGOOSE_SOURCE` and
`MONGOOSE_INCLUDE_DIR` for custom source installations. The
installed `<librustyaxe/build_config.h>` records the compiled feature;
consumers do not need Mongoose headers. It must not require librrprotocol, because
librrprotocol depends on librustyaxe.

RustyRig's in-tree build continues to include `librustyaxe/rules.mk`.
Both modes share the maintained object inventory in `sources.mk`.

Next for Debian: create separate source packaging in this repository and
verify the ABI/SONAME, clean sbuild and tests before switching RustyRig
to installed library development packages.

**Licensing:** Mongoose is GPL-2.0-only or commercial licensed. Including
its source in the RustyAxe shared library means the resulting combined binary
must meet the selected Mongoose license (GPLv2 for Debian), even though
RustyAxe's own source remains MIT. The Mongoose-free build remains MIT-only.

## Native WebSocket client

The reusable `<librustyaxe/transport.wss.h>` driver implements
`rr_transport_t` using POSIX sockets, OpenSSL and libwslay. It supports
`ws://` and `wss://`, verifies TLS server certificates and DNS names, and
performs DNS resolution on a worker thread rather than the application's
audio/event polling thread. Applications call `rr_transport_poll(t, 0)` for
nonblocking progress, then release the transport following CLOSE.
HTTP 307 redirects are bounded and same-origin by default.

Debian build prerequisites additionally include `libssl-dev` and
`libwslay-dev`; the pkg-config module is called `libwslay`. The
`make test` suite includes a local test of WebSocket upgrade followed by
a binary message in the same TCP packet.

The Mongoose adapter remains optional and separate from the native client.

## RustyUI

The terminal engine is now built as `librustyui.so.1` with public headers
under `<librustyui/>`. Use `pkg-config --cflags --libs librustyui` for
terminal applications. No GTK dependency is introduced. Build core, IRC and
RustyScript without the UI using `make WITH_UI=false`; use the same option
for install and test. Debian's `pkg.librustyaxe.noui` build profile omits
the UI packages and terminal development dependency.

GTK backends and the declarative widget model are later work.

## Independently installable host audio modules

`librustyaxe1` has no runtime dependency on PulseAudio or ALSA. The
optional modules use a versioned, backend-independent
`<librustyaxe/audio.host.h>` device enumeration ABI.

```sh
# Locally compile only ALSA, without installing libpulse-dev:
make WITH_UI=false WITH_PULSE=false WITH_ALSA=true
# Or only Pulse, or neither:
make WITH_UI=false WITH_PULSE=true WITH_ALSA=false
make WITH_UI=false WITH_PULSE=false WITH_ALSA=false
```

With both SDKs installed, normal builds produce these separate modules:
`build/audio/librustyaxe-pulse.so` and
`build/audio/librustyaxe-alsa.so`. The default `auto` mode builds only
the modules whose development libraries are available. They install to
`/usr/lib/rustyrig/modules/audio`; neither is linked into the core
library.

Debian binary packages (the PulseAudio package name differs from its stable module name):
- `librustyaxe-pulseaudio` requires `librustyaxe1` and libpulse at runtime,
  **not** `librustyaxe-alsa`.
- `librustyaxe-alsa` requires `librustyaxe1` and libasound at runtime,
  **not** `librustyaxe-pulseaudio`.

Debian source profiles `pkg.librustyaxe.no-pulse` and
`pkg.librustyaxe.no-alsa` independently omit a module and its build
SDK. Installing one module now and the other later requires no core
rebuild if the corresponding versioned Debian package is available.
Restart the host for fresh module discovery. Applications can disable
auto-loading with `[modules] librustyaxe-pulse=noload`, independently
from the ALSA setting. The PulseAudio module remains `librustyaxe-pulse.so`
and `[modules] librustyaxe-pulse=noload` remains valid.

The current ABI supports **host device enumeration**. Audio stream
capture/playback and card profile management have not yet been
migrated to this interface; these providers must not be described as
complete PCM drivers.
