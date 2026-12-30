/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef RRCLIENT_SIGNAL_GATE_H
#define RRCLIENT_SIGNAL_GATE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

/* Transport-neutral pin contract. ANY is resolved by a patch, never a
 * payload type. PTT/COS are semantic roles of Boolean signals. */
typedef enum {
   RR_SIGNAL_ANY = 0,
   RR_SIGNAL_BOOL,
   RR_SIGNAL_NUMBER,
   RR_SIGNAL_PCM,
   RR_SIGNAL_SERIAL,
   RR_SIGNAL_SPECTRUM,
   RR_SIGNAL_STRING,
   RR_SIGNAL_IQ,
   RR_SIGNAL_REAL, /* synchronous real-valued sample stream (I or Q), not scalar CV */
   RR_SIGNAL_MIDI /* discrete, typed MIDI message; not arbitrary SERIAL bytes */
} rr_signal_type_t;
typedef enum { RR_SIGNAL_ROLE_GENERIC = 0, RR_SIGNAL_ROLE_PTT, RR_SIGNAL_ROLE_COS } rr_signal_role_t;
typedef struct {
   rr_signal_type_t type;
   rr_signal_role_t role;
} rr_signal_pin_t;
typedef struct {
   rr_signal_pin_t pin;
   bool valid;
   const void *data;
   size_t bytes;
} rr_signal_value_t;

/* No implicit reinterpretation of a payload as another signal type. */
static inline bool rr_signal_pin_compatible(rr_signal_pin_t from, rr_signal_pin_t to) {
   if (from.type > RR_SIGNAL_MIDI || to.type > RR_SIGNAL_MIDI || from.role > RR_SIGNAL_ROLE_COS || to.role > RR_SIGNAL_ROLE_COS) {
      return false;
   }
   if ((from.role != RR_SIGNAL_ROLE_GENERIC && from.type != RR_SIGNAL_BOOL && from.type != RR_SIGNAL_ANY) ||
       (to.role != RR_SIGNAL_ROLE_GENERIC && to.type != RR_SIGNAL_BOOL && to.type != RR_SIGNAL_ANY)) {
      return false;
   }
   /* Roles describe endpoints for inspectors; only payload type matters.
    * This does not authorize execution of a hardware sink. */
   return from.type == RR_SIGNAL_ANY || to.type == RR_SIGNAL_ANY || from.type == to.type;
}

/* Resolve polymorphic sockets at connection time, never while forwarding.
 * Both endpoints must agree on a concrete payload. Roles are descriptive. */
static inline bool rr_signal_pin_resolve(rr_signal_pin_t from, rr_signal_pin_t to, rr_signal_pin_t *resolved) {
   if (!resolved || !rr_signal_pin_compatible(from, to)) {
      return false;
   }
   rr_signal_type_t type = from.type != RR_SIGNAL_ANY ? from.type : to.type;
   if (type == RR_SIGNAL_ANY) {
      return false;
   }
   rr_signal_role_t role = RR_SIGNAL_ROLE_GENERIC;
   if (type == RR_SIGNAL_BOOL) {
      if (from.role == to.role || to.role == RR_SIGNAL_ROLE_GENERIC) {
         role = from.role;
      } else if (from.role == RR_SIGNAL_ROLE_GENERIC) {
         role = to.role;
      }
   }
   *resolved = (rr_signal_pin_t){type, role};
   return true;
}

/* A cable's runtime value must match the type resolved at patch time.
 * This prevents ANY from becoming an untyped escape hatch. */
static inline bool rr_signal_value_matches(rr_signal_value_t value, rr_signal_pin_t patched) {
   return value.valid && value.data && value.bytes && patched.type != RR_SIGNAL_ANY && value.pin.type == patched.type &&
          rr_signal_pin_compatible(value.pin, patched);
}

/* Host-independent socket definition for any modular graph. The host owns
 * placement, persistence and execution; socket direction and compatibility
 * are shared by radio, audio and automation applications. */
typedef enum { RR_SIGNAL_INPUT = 0, RR_SIGNAL_OUTPUT = 1 } rr_signal_direction_t;
typedef struct {
   const char *id; /* Stable within its owning module. */
   rr_signal_pin_t pin;
   rr_signal_direction_t direction;
} rr_signal_port_t;

/* Output -> input only. The resolved type belongs to this connection,
 * not globally to a polymorphic socket (which may have many cables). */
static inline bool rr_signal_patch_resolve(const rr_signal_port_t *source, const rr_signal_port_t *sink, rr_signal_pin_t *resolved) {
   if (!source || !sink || !source->id || !*source->id || !sink->id || !*sink->id || !resolved || source->direction != RR_SIGNAL_OUTPUT ||
       sink->direction != RR_SIGNAL_INPUT) {
      return false;
   }
   return rr_signal_pin_resolve(source->pin, sink->pin, resolved);
}

/* A module may advertise several concrete payloads without admitting all
 * possible signal types. This headless contract is shared by GTK, TUI,
 * scripts and server; renderers never decide compatibility.
 *
 * A fixed pin has a concrete pin.type and may leave accepted_types zero.
 * An ANY pin MUST explicitly enumerate its accepted types. Zero is never
 * an executable signal. Resolution is per cable, not per module instance.
 * Multi-type intersections require an explicit requested concrete type. */
#define RR_SIGNAL_TYPE_BIT(type) (UINT32_C(1) << (unsigned)(type))
#define RR_SIGNAL_CONCRETE_TYPES ((RR_SIGNAL_TYPE_BIT(RR_SIGNAL_MIDI) << 1) - 2u)
typedef struct {
   rr_signal_port_t port;
   uint32_t accepted_types; /* bit N = RR_SIGNAL_* value N; no ANY bit */
} rr_signal_port_contract_t;

static inline uint32_t rr_signal_contract_types(const rr_signal_port_contract_t *c) {
   if (!c || !c->port.id || !*c->port.id ||
       c->port.pin.type < RR_SIGNAL_ANY ||
       c->port.pin.type > RR_SIGNAL_MIDI ||
       c->port.pin.role > RR_SIGNAL_ROLE_COS ||
       (c->port.pin.role != RR_SIGNAL_ROLE_GENERIC &&
        c->port.pin.type != RR_SIGNAL_ANY &&
        c->port.pin.type != RR_SIGNAL_BOOL) ||
       (c->accepted_types & ~RR_SIGNAL_CONCRETE_TYPES))
      return 0;
   const uint32_t concrete = c->port.pin.type == RR_SIGNAL_ANY ? 0 :
      RR_SIGNAL_TYPE_BIT(c->port.pin.type);
   const uint32_t mask = c->accepted_types ? c->accepted_types : concrete;
   /* A declared concrete pin cannot silently turn into a wildcard. */
   if (!mask || (concrete && mask != concrete) ||
       (c->port.pin.role != RR_SIGNAL_ROLE_GENERIC &&
        mask != RR_SIGNAL_TYPE_BIT(RR_SIGNAL_BOOL)))
      return 0;
   return mask;
}

/* requested=ANY means infer only an unambiguous single-type intersection;
 * when several types intersect the user/host must choose a real type.
 * The resolved type belongs on the *wire*, not the wildcard endpoint.
 * Hardware PTT authorization remains a separate backend responsibility. */
static inline bool rr_signal_contract_resolve(
   const rr_signal_port_contract_t *source,
   const rr_signal_port_contract_t *sink,
   rr_signal_type_t requested, rr_signal_pin_t *resolved) {
   if (!source || !sink || !resolved ||
       source->port.direction != RR_SIGNAL_OUTPUT ||
       sink->port.direction != RR_SIGNAL_INPUT ||
       requested < RR_SIGNAL_ANY || requested > RR_SIGNAL_MIDI)
      return false;
   uint32_t common = rr_signal_contract_types(source) &
                     rr_signal_contract_types(sink);
   if (!common) return false;
   if (requested == RR_SIGNAL_ANY) {
      if (common & (common - 1u)) return false;
   } else {
      const uint32_t selected = RR_SIGNAL_TYPE_BIT(requested);
      if (!(common & selected)) return false;
      common = selected;
   }
   rr_signal_type_t type = RR_SIGNAL_ANY;
   for (unsigned i = RR_SIGNAL_BOOL; i <= RR_SIGNAL_MIDI; ++i)
      if (common == RR_SIGNAL_TYPE_BIT(i)) {
         type = (rr_signal_type_t)i;
         break;
      }
   if (type == RR_SIGNAL_ANY) return false;
   const rr_signal_role_t a = source->port.pin.role;
   const rr_signal_role_t b = sink->port.pin.role;
   if (a != RR_SIGNAL_ROLE_GENERIC && b != RR_SIGNAL_ROLE_GENERIC &&
       a != b)
      return false; /* PTT must never silently become COS. */
   *resolved = (rr_signal_pin_t){
      .type = type,
      .role = type == RR_SIGNAL_BOOL ?
              (a != RR_SIGNAL_ROLE_GENERIC ? a : b) :
              RR_SIGNAL_ROLE_GENERIC
   };
   return true;
}

/* A gate forwards a borrowed payload unchanged. Closed means absent,
 * not a fabricated numeric value or a buffered packet. Consumers choose
 * silence/invalid/deassertion as appropriate for their type. */
static inline rr_signal_value_t rr_signal_gate(rr_signal_value_t input, bool enable_valid, bool enable) {
   if (!enable_valid || !enable || !input.valid || input.pin.type == RR_SIGNAL_ANY || input.pin.type > RR_SIGNAL_MIDI || !input.data || !input.bytes) {
      input.valid = false;
      input.data = NULL;
      input.bytes = 0;
   }
   return input;
}
/* Typed Boolean trigger path used by any gate, including PCM and serial.
 * An invalid or non-Boolean trigger closes the gate (fail-safe). */
static inline rr_signal_value_t rr_signal_gate_trigger(rr_signal_value_t input, rr_signal_value_t trigger) {
   bool enabled = false;
   bool valid = trigger.valid && trigger.pin.type == RR_SIGNAL_BOOL && trigger.data && trigger.bytes >= sizeof(enabled);
   if (valid) {
      memcpy(&enabled, trigger.data, sizeof(enabled));
   }
   return rr_signal_gate(input, valid, enabled);
}
/* Stateful A/B selector. A valid Boolean selects immediately; a NUMBER
 * selector uses Schmitt hysteresis: <= off selects A, >= on selects B.
 * Values between boundaries retain the previous selection. Invalid controls
 * and absent source data fail closed instead of forwarding a stale payload.
 * NUMBER values use the shared double precision control wire format. */
typedef struct {
   double off_threshold, on_threshold;
   bool select_b;
} rr_signal_ab_state_t;
static inline rr_signal_ab_state_t rr_signal_ab_default(void) {
   return (rr_signal_ab_state_t){.off_threshold = 0.25, .on_threshold = 0.75};
}
static inline rr_signal_value_t rr_signal_absent(rr_signal_value_t value) {
   value.valid = false;
   value.data = NULL;
   value.bytes = 0;
   return value;
}
static inline rr_signal_value_t rr_signal_ab_select(rr_signal_ab_state_t *state, rr_signal_value_t a, rr_signal_value_t b, rr_signal_value_t control) {
   if (!state || !isfinite(state->off_threshold) || !isfinite(state->on_threshold) || state->off_threshold > state->on_threshold ||
       !rr_signal_pin_compatible(a.pin, b.pin) || a.pin.type != b.pin.type || a.pin.type == RR_SIGNAL_ANY || !control.valid || !control.data) {
      return rr_signal_absent(a);
   }
   if (control.pin.type == RR_SIGNAL_BOOL && control.bytes >= sizeof(bool)) {
      bool active = false;
      memcpy(&active, control.data, sizeof(active));
      state->select_b = active;
   } else if (control.pin.type == RR_SIGNAL_NUMBER && control.bytes == sizeof(double)) {
      double numeric = 0.;
      memcpy(&numeric, control.data, sizeof(numeric));
      if (!isfinite(numeric)) {
         return rr_signal_absent(a);
      }
      if (numeric >= state->on_threshold) {
         state->select_b = true;
      } else if (numeric <= state->off_threshold) {
         state->select_b = false;
      }
   } else {
      return rr_signal_absent(a);
   }
   rr_signal_value_t chosen = state->select_b ? b : a;
   if (!chosen.valid || !chosen.data || !chosen.bytes) {
      return rr_signal_absent(chosen);
   }
   return chosen;
}

/* Peak-detector PCM16 noise gate. The block's audio output preserves its
 * input format; the runtime controls attack/release buffering and ramping.
 * A high threshold opens, a lower threshold closes (hysteresis).
 * Invalid input and thresholds produce silence, not retained audio. */
typedef struct {
   double open_level, close_level; /* normalized PCM peak, 0..1 */
   bool open;
} rr_noise_gate_state_t;
static inline rr_noise_gate_state_t rr_noise_gate_default(void) {
   return (rr_noise_gate_state_t){.open_level = .05, .close_level = .025};
}
static inline bool rr_noise_gate_pcm16(rr_noise_gate_state_t *gate, const int16_t *input, int16_t *output, size_t samples) {
   if (!output) {
      return false;
   }
   if (samples && !input) {
      memset(output, 0, samples * sizeof(*output));
      if (gate) {
         gate->open = false;
      }
      return false;
   }
   bool configured = gate && isfinite(gate->open_level) && isfinite(gate->close_level) && gate->close_level >= 0. && gate->open_level >= gate->close_level &&
                     gate->open_level <= 1.;
   if (!configured) {
      if (output) {
         memset(output, 0, samples * sizeof(*output));
      }
      if (gate) {
         gate->open = false;
      }
      return false;
   }
   double peak = 0.;
   for (size_t i = 0; i < samples; i++) {
      double amplitude = fabs((double)input[i]) / 32768.;
      if (amplitude > peak) {
         peak = amplitude;
      }
   }
   if (gate->open) {
      if (peak < gate->close_level) {
         gate->open = false;
      }
   } else if (peak >= gate->open_level) {
      gate->open = true;
   }
   if (samples) {
      if (gate->open) {
         memmove(output, input, samples * sizeof(*output));
      } else {
         memset(output, 0, samples * sizeof(*output));
      }
   }
   return true;
}

#endif
