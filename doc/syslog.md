# Remote syslog forwarding

Set these in the application's general configuration before startup:

    log.syslog = syslogs://collector.example.net:6514
    log.syslog.app = rrserver

Supported schemes: `syslog://host:514` (TCP), `syslogs://host:6514`
(TLS, system CA trust and hostname validation), and `udpsyslog://host:514`
(UDP, one datagram per message). Bracket IPv6 literals. No credentials
or URL paths. Blank disables forwarding. Optional `log.syslog.hostname`
and `log.syslog.app` override RFC 5424 headers. Uses local0 facility and
octet-counted framing over streams. TLS needs a working GIO TLS backend.

Forwarding follows visible logger levels, with an independent INFO floor
for auth/audit namespaces and AUDIT/CRIT. CRAZY and BLITZ are excluded
unconditionally, including UDP. It is additive, not a replacement for
local audit storage. The application may independently configure its
local file destination. Remote diagnostic commands cannot change destinations.

A dedicated worker owns all DNS, socket and TLS operations. The queue is
bounded (768 ordinary, 256 protected records); overflow is reported on
stderr, with protected capacity reserved for audit/auth/critical events.
A failed collector is retried every five seconds. No disk spool, delivery
acknowledgment, or guarantee of exactly-once delivery is provided; UDP
can lose packets silently. Use TLS for sensitive logging across a network.
Shutdown cancels the worker and may discard outstanding forwarded records.
