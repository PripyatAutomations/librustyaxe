/* SPDX-License-Identifier: MIT */
#ifndef RRS_REMOTE_PIN_H
#define RRS_REMOTE_PIN_H
#include "patchbay.h"

/* Transport-independent identity for an explicitly published output.
 * The authenticated host maps its domain and stable numeric socket to a
 * local proxy; a display label is never part of the remote address.
 * type is a negotiated payload ID (nonzero), not a semantic role. */
typedef struct {
   char domain[RRS_PATCH_NAME_MAX], node[RRS_PATCH_NAME_MAX];
   uint32_t socket, type;
} rrs_remote_pin_id_t;
bool rrs_remote_pin_id(rrs_remote_pin_id_t *, const char *domain, const char *node, uint32_t socket, uint32_t type);

/* The callback receives a borrowed, already decoded local payload.
 * On open, disconnect, expiry or malformed current-session input, it
 * receives an invalid value of the declared type. The host must also
 * enforce its hardware fail-safe policy if delivery fails.
 * No callbacks may re-enter the receiver. All calls run on its owner
 * context, never a real-time audio thread. */
typedef bool (*rrs_remote_pin_sink_fn)(const rrs_remote_pin_id_t *, rrs_patch_value_t, void *);
typedef enum { RRS_REMOTE_STATE, RRS_REMOTE_ORDERED } rrs_remote_pin_mode_t;
typedef struct {
   rrs_remote_pin_id_t id;
   rrs_remote_pin_mode_t mode;
   size_t max_bytes;
   uint64_t epoch, sequence;
   bool online, valid;
   rrs_remote_pin_sink_fn sink;
   void *user;
} rrs_remote_pin_rx_t;

bool rrs_remote_pin_rx_init(rrs_remote_pin_rx_t *, const rrs_remote_pin_id_t *,
                           rrs_remote_pin_mode_t, size_t max_bytes, rrs_remote_pin_sink_fn, void *);
/* Epochs are strictly increasing, assigned by the local authenticated
 * connection manager (never accepted from an untrusted peer). Opening
 * does not replay the preceding value. */
bool rrs_remote_pin_rx_open(rrs_remote_pin_rx_t *, uint64_t epoch);
/* State signals may skip sequence numbers; ordered streams must not.
 * Duplicates/old epochs never deliver. A gap in ORDERED mode or malformed
 * current-session value closes the receiver and invalidates the sink.
 * The host validates decoded payload representation and authorization
 * before delivery, particularly PTT. No implicit transmit authority. */
bool rrs_remote_pin_rx_receive(rrs_remote_pin_rx_t *, uint64_t epoch, uint64_t sequence, rrs_patch_value_t);
/* Host calls close on disconnect, subscription revocation or watchdog expiry.
 * A stale close from another epoch cannot affect a new session. */
bool rrs_remote_pin_rx_close(rrs_remote_pin_rx_t *, uint64_t epoch);
#endif
