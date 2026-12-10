/* SPDX-License-Identifier: MIT */
#include "../patchbay.pages.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
   rr_pages_t *p = rr_pages_new();
   assert(p && rr_pages_count(p) == 1);
   assert(rr_pages_node(p, "rig0") == 1);
   assert(rr_pages_wire_allowed(p, "rig0", "mixer0"));
   uint32_t effects = 0, transmit = 0;
   assert(rr_pages_add(p, &effects) && effects == 2);
   assert(rr_pages_add(p, &transmit) && transmit == 3);
   assert(rr_pages_update(p, effects, "DSP", "Resamplers and digital modems"));
   assert(rr_pages_update(p, transmit, "TX", "Transmit signal chain"));
   assert(rr_pages_page_empty(p, effects));
   assert(rr_pages_move(p, "proc.utility.1", effects));
   assert(!rr_pages_page_empty(p, effects));
   assert(rr_pages_move(p, "trunk.1.A", effects));
   assert(rr_pages_move(p, "trunk.1.B", transmit));
   assert(rr_pages_wire_allowed(p, "proc.utility.1", "trunk.1.A"));
   assert(!rr_pages_wire_allowed(p, "proc.utility.1", "trunk.1.B"));
   assert(rr_pages_wire_allowed(p, "rig0", "mixer0"));
   assert(!rr_pages_move(p, "rig0", 9999));
   rr_page_info_t info = {0};
   assert(rr_pages_get(p, effects, &info) && !strcmp(info.name, "DSP"));
   uint32_t order[] = {transmit, 1, effects};
   uint32_t bad[] = {transmit, transmit, effects};
   assert(!rr_pages_reorder(p, bad, 3));
   assert(rr_pages_reorder(p, order, 3));
   assert(rr_pages_at(p, 0, &info) && info.id == transmit);
   assert(rr_pages_node(p, "trunk.1.A") == effects);
   char *serialized = rr_pages_export(p);
   assert(serialized);
   rr_pages_t *q = rr_pages_import(serialized);
   assert(q && rr_pages_count(q) == 3);
   for (size_t i = 0; i < 3; i++) {
      assert(rr_pages_at(q, i, &info) && info.id == order[i]);
   }
   assert(rr_pages_node(q, "proc.utility.1") == effects);
   assert(!rr_pages_wire_allowed(q, "proc.utility.1", "trunk.1.B"));
   assert(rr_pages_get(q, transmit, &info) && !strcmp(info.description, "Transmit signal chain"));
   rr_pages_free(p);
   assert(!rr_pages_page_empty(q, effects));
   assert(rr_pages_remove(q, effects));
   assert(rr_pages_node(q, "proc.utility.1") == 1);
   assert(!rr_pages_remove(q, 1));
   assert(!rr_pages_import("[pages]\nversion=2\nnext-id=2\n"));
   assert(!rr_pages_move(q, "bad/name", 2));
   free(serialized);
   rr_pages_free(q);
   puts("PASS: patchbay page metadata, persisted IDs and cross-page cable rejection");
   return 0;
}
