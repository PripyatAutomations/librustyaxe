/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.blocks.h>
#include <assert.h>
#include <string.h>
int main(void) {
   assert(rrui_patch_builtin_count() == 15);
   unsigned gates=0, timers=0, constants=0, switches=0;
   for (size_t i=0; i<rrui_patch_builtin_count(); i++) {
      const rrui_patch_block_spec_t *b=rrui_patch_builtin_at(i);
      assert(b && b->id && b->label && *b->description);
      assert(rrui_patch_builtin_find(b->id) == b);
      assert(b->max_inputs >= b->min_inputs);
      if (b->group == RRUI_PATCH_BLOCK_GATES) {
         gates++;
         assert(b->max_inputs <= 32 && b->outputs == 1);
      } else if (b->group == RRUI_PATCH_BLOCK_TIMERS) {
         timers++;
         assert(b->min_inputs == 0);
      } else if (b->group == RRUI_PATCH_BLOCK_SWITCHES) {
         switches++;
         assert(b->min_inputs == 3 && b->max_inputs == 3 && b->outputs == 3);
      } else {
         assert(b->group == RRUI_PATCH_BLOCK_CONSTANTS);
         constants++;
         assert(b->outputs == 1);
      }
   }
   assert(gates==7 && timers==5 && constants==2 && switches==1);
   assert(rrui_patch_builtin_at(rrui_patch_builtin_count())==NULL);
   assert(rrui_patch_builtin_find("gate:invalid")==NULL);
   assert(rrui_patch_builtin_find(NULL)==NULL);
   assert(rrui_patch_builtin_find("timer:solar")->outputs==3);
   assert(!strcmp(rrui_patch_builtin_find("gate:NOT")->label,"NOT"));
   return 0;
}
