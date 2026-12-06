/* SPDX-License-Identifier: MIT */
#include "../control.sequence.h"
#include <assert.h>
#include <stdio.h>
static void step(rr_seq_logic_t *n, uint64_t t, bool v, bool level, bool trigger, bool cancel, bool kick) {
   assert(rr_seq_logic_step(n, t, v, level, trigger, cancel, kick));
}
int main(void) {
   rr_seq_logic_t edge;
   rr_seq_config_t ec = {.kind = RR_SEQ_EDGE, .debounce_ms = 10};
   assert(rr_seq_logic_init(&edge, &ec));
   step(&edge, 0, false, false, false, false, false);
   step(&edge, 10, true, true, false, false, false);
   step(&edge, 20, true, true, false, false, false);
   assert(edge.output.rising == 0); /* Initial attach is not a transition. */
   step(&edge, 30, true, false, false, false, false);
   step(&edge, 40, true, false, false, false, false);
   assert(edge.output.falling == 1 && edge.output.changed == 1);
   step(&edge, 50, false, false, false, false, false);
   step(&edge, 60, true, false, false, false, false);
   step(&edge, 70, true, false, false, false, false);
   assert(edge.output.falling == 1); /* Reconnect must not create edges. */
   rr_seq_logic_t delay;
   rr_seq_config_t dc = {.kind = RR_SEQ_DELAY_STRETCH, .on_delay_ms = 100, .off_delay_ms = 200, .min_on_ms = 300};
   assert(rr_seq_logic_init(&delay, &dc));
   step(&delay, 0, true, false, false, false, false);
   step(&delay, 10, true, true, false, false, false);
   assert(!delay.output.level);
   step(&delay, 110, true, true, false, false, false);
   assert(delay.output.level && delay.output.rising == 1);
   step(&delay, 160, true, false, false, false, false);
   step(&delay, 359, true, false, false, false, false);
   assert(delay.output.level);
   step(&delay, 410, true, false, false, false, false);
   assert(!delay.output.level && delay.output.falling == 1);
   rr_seq_logic_t one;
   rr_seq_config_t oc = {.kind = RR_SEQ_ONESHOT, .duration_ms = 100, .retrigger = RR_SEQ_RESTART};
   assert(rr_seq_logic_init(&one, &oc));
   step(&one, 0, false, false, true, false, false);
   assert(one.output.level);
   step(&one, 50, false, false, true, false, false);
   step(&one, 100, false, false, false, false, false);
   assert(one.output.level);
   step(&one, 150, false, false, false, false, false);
   assert(!one.output.level && one.output.done == 1);
   step(&one, 200, false, false, false, false, false);
   assert(one.output.done == 1);
   rr_seq_logic_t watchdog;
   rr_seq_config_t wc = {.kind = RR_SEQ_WATCHDOG, .timeout_ms = 200};
   assert(rr_seq_logic_init(&watchdog, &wc));
   step(&watchdog, 0, false, false, true, false, false);
   step(&watchdog, 150, false, false, false, false, true);
   step(&watchdog, 201, false, false, false, false, false);
   assert(watchdog.output.level);
   step(&watchdog, 350, false, false, false, false, false);
   assert(!watchdog.output.level && watchdog.output.expired == 1);
   rr_seq_logic_t latch;
   rr_seq_config_t lc = {.kind = RR_SEQ_LATCH};
   assert(rr_seq_logic_init(&latch, &lc));
   step(&latch, 0, false, false, true, false, false);
   assert(latch.output.level);
   step(&latch, 1, false, false, false, true, false);
   assert(!latch.output.level);
   assert(!rr_seq_logic_step(&latch, 0, false, false, false, false, false));
   puts("PASS: control sequence edge, debounce, stretch, one-shot, watchdog and latch");
   return 0;
}
