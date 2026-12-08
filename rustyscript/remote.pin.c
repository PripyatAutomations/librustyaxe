/* SPDX-License-Identifier: MIT */
#include "remote.pin.h"
#include <string.h>

static bool name_ok(const char *s) {
   if (!s || !*s || strlen(s) >= RRS_PATCH_NAME_MAX) {
      return false;
   }
   for (; *s; ++s) {
      unsigned char c = (unsigned char)*s;
      if (c < 33 || c == 127) {
         return false;
      }
   }
   return true;
}
bool rrs_remote_pin_id(rrs_remote_pin_id_t *out, const char *domain, const char *node, uint32_t socket, uint32_t type) {
   if (!out || !name_ok(domain) || !name_ok(node) || !socket || !type) {
      return false;
   }
   rrs_remote_pin_id_t id = {.socket = socket, .type = type};
   strcpy(id.domain, domain);
   strcpy(id.node, node);
   *out = id;
   return true;
}
bool rrs_remote_pin_rx_init(rrs_remote_pin_rx_t *rx, const rrs_remote_pin_id_t *id,
      rrs_remote_pin_mode_t mode, size_t max_bytes, rrs_remote_pin_sink_fn sink, void *user) {
   if (!rx || !id || !memchr(id->domain, 0, sizeof(id->domain)) || !memchr(id->node, 0, sizeof(id->node)) ||
       (mode != RRS_REMOTE_STATE && mode != RRS_REMOTE_ORDERED) || !max_bytes || !sink) {
      return false;
   }
   rrs_remote_pin_id_t checked;
   if (!rrs_remote_pin_id(&checked, id->domain, id->node, id->socket, id->type)) {
      return false;
   }
   *rx = (rrs_remote_pin_rx_t){.id = checked, .mode = mode, .max_bytes = max_bytes, .sink = sink, .user = user};
   return true;
}
static bool invalidate(rrs_remote_pin_rx_t *rx) {
   rx->valid = false;
   rrs_patch_value_t invalid = {.type = rx->id.type};
   return rx->sink(&rx->id, invalid, rx->user);
}
bool rrs_remote_pin_rx_open(rrs_remote_pin_rx_t *rx, uint64_t epoch) {
   if (!rx || !rx->sink || !epoch || epoch <= rx->epoch) {
      return false;
   }
   rx->epoch = epoch;
   rx->sequence = 0;
   rx->online = false;
   if (!invalidate(rx)) {
      return false;
   }
   rx->online = true;
   return true;
}
bool rrs_remote_pin_rx_close(rrs_remote_pin_rx_t *rx, uint64_t epoch) {
   if (!rx || !rx->sink || !rx->online || epoch != rx->epoch) {
      return false;
   }
   rx->online = false;
   return invalidate(rx);
}
bool rrs_remote_pin_rx_receive(rrs_remote_pin_rx_t *rx, uint64_t epoch, uint64_t sequence, rrs_patch_value_t value) {
   if (!rx || !rx->sink || !rx->online || epoch != rx->epoch || !sequence || sequence <= rx->sequence) {
      return false;
   }
   if ((rx->mode == RRS_REMOTE_ORDERED && sequence != rx->sequence + 1) ||
       value.type != rx->id.type || value.bytes > rx->max_bytes ||
       (value.valid ? (!value.data || !value.bytes) : (value.data || value.bytes))) {
      rrs_remote_pin_rx_close(rx, epoch);
      return false;
   }
   rx->sequence = sequence;
   if (!rx->sink(&rx->id, value, rx->user)) {
      rrs_remote_pin_rx_close(rx, epoch);
      return false;
   }
   rx->valid = value.valid;
   return true;
}
