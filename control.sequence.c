/* SPDX-License-Identifier: MIT */
#include "control.sequence.h"
#include <stddef.h>
#include <string.h>
#include <limits.h>
#define MAX_DELAY_MS (24u * 60u * 60u * 1000u)
static bool config_ok(const rr_seq_config_t *c) {
   if (!c || c->kind < RR_SEQ_EDGE || c->kind > RR_SEQ_PULSE || c->retrigger > RR_SEQ_EXTEND || c->on_delay_ms > MAX_DELAY_MS ||
       c->off_delay_ms > MAX_DELAY_MS || c->min_on_ms > MAX_DELAY_MS || c->debounce_ms > MAX_DELAY_MS || c->duration_ms > MAX_DELAY_MS ||
       c->timeout_ms > MAX_DELAY_MS) {
      return false;
   }
   if ((c->kind == RR_SEQ_ONESHOT || c->kind == RR_SEQ_PULSE) && !c->duration_ms) {
      return false;
   }
   if (c->kind == RR_SEQ_WATCHDOG && !c->timeout_ms) {
      return false;
   }
   return true;
}
static uint64_t add_ms(uint64_t now, uint32_t ms) {
   return now > UINT64_MAX - ms ? UINT64_MAX : now + ms;
}
static void output(rr_seq_logic_t *n, bool valid, bool level) {
   bool before_valid = n->output.valid;
   bool before = n->output.level;
   n->output.valid = valid;
   n->output.level = valid && level;
   if (before_valid && valid && before != level) {
      if (level) {
         n->output.rising++;
      } else {
         n->output.falling++;
      }
      n->output.changed++;
   }
}
bool rr_seq_logic_init(rr_seq_logic_t *n, const rr_seq_config_t *c) {
   if (!n || !config_ok(c)) {
      return false;
   }
   memset(n, 0, sizeof(*n));
   n->config = *c;
   return true;
}
void rr_seq_logic_reset(rr_seq_logic_t *n) {
   if (!n) {
      return;
   }
   rr_seq_config_t config = n->config;
   memset(n, 0, sizeof(*n));
   n->config = config;
}
bool rr_seq_logic_configure(rr_seq_logic_t *n, const rr_seq_config_t *c) {
   if (!n || !config_ok(c) || c->kind != n->config.kind) {
      return false;
   }
   rr_seq_logic_reset(n);
   n->config = *c;
   return true;
}
rr_seq_state_t rr_seq_logic_state(const rr_seq_logic_t *n) {
   return n ? n->output : (rr_seq_state_t){0};
}
static void accept_input(rr_seq_logic_t *n, uint64_t now, bool valid, bool level) {
   if (!valid) {
      n->input_seen = false;
      n->input_valid = false;
      n->raw_valid = false;
      return;
   }
   if (!n->raw_valid || n->raw_level != level) {
      n->raw_valid = true;
      n->raw_level = level;
      n->input_since_ms = now;
   }
   if (now - n->input_since_ms < n->config.debounce_ms) {
      return;
   }
   if (!n->input_seen) {
      n->input_seen = true;
      n->input_valid = true;
      n->input_level = level;
      return;
   }
   n->input_level = level;
   n->input_valid = true;
}
bool rr_seq_logic_step(rr_seq_logic_t *n, uint64_t now, bool valid, bool level, bool trigger, bool cancel, bool kick) {
   if (!n || now < n->now_ms) {
      return false;
   }
   n->now_ms = now;
   rr_seq_config_t *c = &n->config;
   if (c->kind == RR_SEQ_EDGE) {
      bool old_valid = n->input_seen && n->input_valid;
      bool old = n->input_level;
      accept_input(n, now, valid, level);
      bool new_valid = n->input_seen && n->input_valid;
      if (!new_valid) {
         output(n, false, false);
         return true;
      }
      if (old_valid && old != n->input_level) {
         if (n->input_level) {
            n->output.rising++;
         } else {
            n->output.falling++;
         }
         n->output.changed++;
      }
      n->output.valid = true;
      n->output.level = n->input_level;
      return true;
   }
   if (c->kind == RR_SEQ_DELAY_STRETCH) {
      bool oldvalid = n->input_seen && n->input_valid;
      bool old = n->input_level;
      accept_input(n, now, valid, level);
      if (!n->input_seen || !n->input_valid) {
         n->pending = false;
         n->active = false;
         output(n, false, false);
         return true;
      }
      bool value = n->input_level;
      if (!oldvalid) {
         /* Warm start establishes a baseline; never infer a rising edge. */
         output(n, true, value);
         n->active = value;
         n->on_since_ms = now;
         return true;
      }
      if (value != old) {
         if (value) {
            n->pending = true;
            n->deadline_ms = add_ms(now, c->on_delay_ms);
         } else if (n->output.level) {
            n->pending = true;
            uint64_t off = add_ms(now, c->off_delay_ms);
            uint64_t min = add_ms(n->on_since_ms, c->min_on_ms);
            n->deadline_ms = off > min ? off : min;
         } else {
            n->pending = false;
         }
      }
      if (value && n->pending && !n->output.level && now >= n->deadline_ms) {
         n->pending = false;
         n->on_since_ms = now;
         n->active = true;
         output(n, true, true);
      } else if (!value && n->pending && n->output.level && now >= n->deadline_ms) {
         n->pending = false;
         n->active = false;
         output(n, true, false);
      } else if (value && n->output.level) {
         n->pending = false;
      }
      if (cancel) {
         n->pending = false;
         n->active = false;
         output(n, true, false);
      }
      return true;
   }
   if (c->kind == RR_SEQ_LATCH) {
      if (cancel) {
         n->active = false;
         output(n, true, false);
      } else if (trigger) {
         n->active = true;
         output(n, true, true);
      } else if (!n->output.valid) {
         output(n, true, false);
      }
      return true;
   }
   if (cancel) {
      n->active = false;
      output(n, true, false);
      return true;
   }
   if (c->kind == RR_SEQ_WATCHDOG && kick && n->active) {
      n->deadline_ms = add_ms(now, c->timeout_ms);
   }
   if (trigger) {
      uint32_t duration = c->kind == RR_SEQ_WATCHDOG ? c->timeout_ms : c->duration_ms;
      if (!n->active) {
         n->active = true;
         n->deadline_ms = add_ms(now, duration);
         output(n, true, true);
      } else if (c->retrigger == RR_SEQ_RESTART) {
         n->deadline_ms = add_ms(now, duration);
      } else if (c->retrigger == RR_SEQ_EXTEND) {
         n->deadline_ms = add_ms(n->deadline_ms, duration);
      }
   }
   if (n->active && now >= n->deadline_ms) {
      n->active = false;
      output(n, true, false);
      if (c->kind == RR_SEQ_WATCHDOG) {
         n->output.expired++;
      } else {
         n->output.done++;
      }
   }
   if (!n->output.valid) {
      output(n, true, false);
   }
   return true;
}
