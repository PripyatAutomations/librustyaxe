/* SPDX-License-Identifier: MIT */
#include <librustyui/schematic.h>
#include <librustyui/patchbay.blocks.h>
#include <assert.h>
#include <string.h>
int main(void) {
   rrui_pin_side_t side;
   double offset;
   assert(rrui_schematic_anchor_parse("S:50",&side,&offset));
   assert(side==RRUI_PIN_BOTTOM && offset==.5);
   assert(!rrui_schematic_anchor_parse("W:101",&side,&offset));
   assert(!rrui_schematic_anchor_parse("E:25x",&side,&offset));
   assert(!rrui_schematic_anchor_parse("",&side,&offset));
   assert(!rrui_schematic_anchor_parse("N:",&side,&offset));
   rrui_schematic_pin_t pins[]={{17,RRUI_PIN_TOP,.25}};
   rrui_schematic_spec_t spec={"builtin:gain",pins,1};
   rrui_schematic_pin_t p;
   assert(rrui_schematic_pin_resolve(&spec,17,RRUI_PIN_INPUT,0,3,&p));
   assert(p.side==RRUI_PIN_TOP && p.offset==.25);
   assert(rrui_schematic_pin_resolve(&spec,2,RRUI_PIN_OUTPUT,1,3,&p));
   assert(p.side==RRUI_PIN_RIGHT && p.offset==.5);
   assert(!rrui_schematic_pin_resolve(&spec,0,RRUI_PIN_INPUT,0,1,&p));
   assert(!strcmp(rrui_schematic_symbol_find("missing:foo")->ref,"builtin:box"));
   for (size_t i=0;i<rrui_patch_builtin_count();i++) {
      const rrui_patch_block_spec_t *block=rrui_patch_builtin_at(i);
      assert(block->schematic.symbol_ref);
      assert(!strcmp(rrui_schematic_symbol_find(block->schematic.symbol_ref)->ref,block->schematic.symbol_ref));
   }
   return 0;
}
