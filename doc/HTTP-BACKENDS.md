# RustyAxe outbound HTTP providers

`librustyaxe1` owns the HTTP transport contract, **not** a particular
HTTP library. The optional Debian package `librustyaxe-http-curl` supplies
the initial provider and is discovered from
`/usr/lib/rustyrig/modules/http/librustyaxe-http-curl.so`.

Consumers use `<librustyaxe/http.client.h>`:

- `rr_http_perform`: synchronous GET/POST, status, errors and bounded body;
- `rr_http_perform_extended`: response header callback (validators, retry);
- `rr_http_perform_pinned`: explicitly enforced SHA-256 SPKI pin for
  security-critical bootstrap, **fail closed** if a provider cannot pin;
- `rr_http_response_clear`: release all response-owned fields;
- `rr_http_parse_date`: protocol HTTP-date parser, independent of curl.

All operations are thread-safe but synchronous: run them in a dedicated
worker, **never** on GTK or server event-loop threads. The core never links
libcurl. Cancellation is an atomic `gint *` in the request.

## Modules and future alternatives

A provider loads via RustyAxe's module loader and registers its entry
points with `rr_http_backend_register` (ABI 1), optionally
`rr_http_backend_register_extended` (ABI 2) and
`rr_http_backend_register_pinned` (ABI 3). Registration is first-wins.
Do not unload a provider while requests can still execute.

Every provider must enforce HTTPS by default, explicit opt-in for plaintext
HTTP, bounded response bodies, timeouts, safe URL/header validation, and
certificate/hostname verification. No automatic redirects that could forward
credentials or signed POST payloads to another origin. A backend **must
not** register the pinned entry point unless it can enforce the supplied
SPKI. Returning a normal CA-verified response is not a replacement for an
explicit enrollment pin.

A provider using Mongoose could be developed in a separate module later,
but Mongoose is neither needed nor enabled by this API. wslay supplies
WebSocket framing and is not a general HTTP client.

## Packaging

| Package | Purpose |
| --- | --- |
| `librustyaxe1` | Minimal backend-neutral API and loader |
| `librustyaxe-http-curl` | Optional curl transport (only package linking libcurl) |
| `librustyscript1` | Interpreter; script host uses RustyAxe HTTP |
| `librustyrig1` | Catalog schema/normalizers and script host |
| `rustyrig-server-directory-http` | Optional fetch scheduling bridge, delegates to RustyAxe |
| `rustyrig-server-mesh-enroll` | Optional outbound enrollment, requires pinned provider |

From rrpk menuconfig, deselect **Outbound HTTP provider** to activate
`pkg.librustyaxe.no-http-curl`. On minimal hosts the common libraries and
server still work, cached directories remain available, and calls requiring
HTTP report an unavailable backend. Do not silently downgrade to unpinned
transport. For full installations the curl provider is recommended by the
relevant client/server packages, not a hard requirement of the core.

## Regression checks

`.github/workflows/http-modules.yml` builds the core with/without the
libcurl SDK, checks ELF linkage, exercises the backend-neutral API, and
tests pinned HTTPS against a disposable local self-signed issuer.
