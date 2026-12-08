/* SPDX-License-Identifier: MIT */
#include "../remote.pin.h"
#include <assert.h>
#include <string.h>
typedef struct { unsigned calls, invalid; bool valid, reject; } sink_t;
static bool sink(const rrs_remote_pin_id_t *id, rrs_patch_value_t value, void *user) {
   sink_t *s = user;
   assert(!strcmp(id->domain, "station-a") && id->socket == 7 && value.type == 42);
   ++s->calls;
   s->valid = value.valid;
   if (!value.valid) {
      assert(!value.data && !value.bytes);
      ++s->invalid;
   }
   return !s->reject;
}
int main(void) {
   rrs_remote_pin_id_t id;
   assert(!rrs_remote_pin_id(&id, "", "block", 7, 42));
   assert(!rrs_remote_pin_id(&id, "station-a", "block", 0, 42));
   assert(rrs_remote_pin_id(&id, "station-a", "block", 7, 42));
   sink_t s = {0};
   rrs_remote_pin_rx_t rx;
   assert(rrs_remote_pin_rx_init(&rx, &id, RRS_REMOTE_STATE, 64, sink, &s));
   assert(rrs_remote_pin_rx_open(&rx, 1) && s.invalid == 1 && !rx.valid);
   int data = 10;
   rrs_patch_value_t v = {.type = 42, .valid = true, .data = &data, .bytes = sizeof(data)};
   assert(rrs_remote_pin_rx_receive(&rx, 1, 1, v) && rx.valid);
   assert(!rrs_remote_pin_rx_receive(&rx, 1, 1, v));
   assert(rrs_remote_pin_rx_receive(&rx, 1, 5, v));
   assert(rrs_remote_pin_rx_close(&rx, 1) && !rx.valid && !s.valid);
   assert(!rrs_remote_pin_rx_receive(&rx, 1, 6, v));
   assert(!rrs_remote_pin_rx_open(&rx, 1));
   assert(rrs_remote_pin_rx_open(&rx, 2) && !rx.valid);
   assert(!rrs_remote_pin_rx_close(&rx, 1));
   assert(!rrs_remote_pin_rx_receive(&rx, 1, 7, v));
   assert(rrs_remote_pin_rx_receive(&rx, 2, 1, v));
   v.type = 99;
   assert(!rrs_remote_pin_rx_receive(&rx, 2, 2, v) && !rx.online && !s.valid);
   v.type = 42;
   assert(rrs_remote_pin_rx_init(&rx, &id, RRS_REMOTE_ORDERED, 64, sink, &s));
   assert(rrs_remote_pin_rx_open(&rx, 3));
   assert(rrs_remote_pin_rx_receive(&rx, 3, 1, v));
   assert(!rrs_remote_pin_rx_receive(&rx, 3, 3, v) && !rx.online && !s.valid);
   assert(rrs_remote_pin_rx_open(&rx, 4));
   s.reject = true;
   assert(!rrs_remote_pin_rx_receive(&rx, 4, 1, v) && !rx.online && !rx.valid);
   return 0;
}
