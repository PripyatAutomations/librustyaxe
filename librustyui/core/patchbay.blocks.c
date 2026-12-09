/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.blocks.h>
#include <string.h>
/* Palette order and topology are shared between all RustyUI applications.
 * No UI callback or RustyRig hardware dependency belongs in this table. */
static const rrui_patch_block_spec_t builtins[] = {
   {"gate:AND", "AND", "TRUE when all inputs are valid and asserted", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_AND, 2, 32, 1, {.symbol_ref="builtin:and"}},
   {"gate:OR", "OR", "TRUE when any input is asserted; invalid inputs fail closed", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_OR, 2, 32, 1, {.symbol_ref="builtin:or"}},
   {"gate:XOR", "XOR", "TRUE for an odd number of asserted inputs", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_XOR, 2, 32, 1, {.symbol_ref="builtin:xor"}},
   {"gate:NOT", "NOT", "Invert one valid Boolean input", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_NOT, 1, 1, 1, {.symbol_ref="builtin:not"}},
   {"gate:NAND", "NAND", "Inverted AND, with invalid inputs failing closed", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_NAND, 2, 32, 1, {.symbol_ref="builtin:nand"}},
   {"gate:NOR", "NOR", "Inverted OR, with invalid inputs failing closed", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_NOR, 2, 32, 1, {.symbol_ref="builtin:nor"}},
   {"gate:XNOR", "XNOR", "Even parity of asserted inputs", RRUI_PATCH_BLOCK_GATES, RRUI_SHAPE_XNOR, 2, 32, 1, {.symbol_ref="builtin:xnor"}},
   {"switch:ab", "Switch, A/B", "Typed A/B selection; matched payload sockets, SELECT plus A/B state LEDs", RRUI_PATCH_BLOCK_SWITCHES, RRUI_SHAPE_UTILITY, 3, 3, 3, {.symbol_ref="builtin:switch"}},
   {"true", "TRUE", "Constant asserted Boolean control source", RRUI_PATCH_BLOCK_CONSTANTS, RRUI_SHAPE_RECT, 0, 0, 1, {.symbol_ref="builtin:source"}},
   {"false", "FALSE", "Constant unasserted Boolean control source", RRUI_PATCH_BLOCK_CONSTANTS, RRUI_SHAPE_RECT, 0, 0, 1, {.symbol_ref="builtin:source"}},
   {"timer:duration", "Duration…", "Stay asserted for a configured interval", RRUI_PATCH_BLOCK_TIMERS, RRUI_SHAPE_UTILITY, 0, 0, 1, {.symbol_ref="builtin:timer"}},
   {"timer:delay", "Delayed Trigger…", "Trigger after a configurable delay", RRUI_PATCH_BLOCK_TIMERS, RRUI_SHAPE_UTILITY, 0, 0, 1, {.symbol_ref="builtin:timer"}},
   {"timer:repeat", "Repeating Trigger…", "Emit periodic one-shot triggers", RRUI_PATCH_BLOCK_TIMERS, RRUI_SHAPE_UTILITY, 0, 0, 1, {.symbol_ref="builtin:timer"}},
   {"timer:daily", "Time of Day…", "Trigger at a configured local time", RRUI_PATCH_BLOCK_TIMERS, RRUI_SHAPE_UTILITY, 0, 0, 1, {.symbol_ref="builtin:timer"}},
   {"timer:solar", "Solar Timer (OUT / DUSK / DAWN)…", "Track dusk/dawn state with edge trigger outputs", RRUI_PATCH_BLOCK_TIMERS, RRUI_SHAPE_UTILITY, 0, 0, 3, {.symbol_ref="builtin:timer"}}
};
size_t rrui_patch_builtin_count(void) {
   return sizeof(builtins) / sizeof(builtins[0]);
}
const rrui_patch_block_spec_t *rrui_patch_builtin_at(size_t index) {
   return index < rrui_patch_builtin_count() ? &builtins[index] : NULL;
}
const rrui_patch_block_spec_t *rrui_patch_builtin_find(const char *id) {
   if (!id) return NULL;
   for (size_t i = 0; i < rrui_patch_builtin_count(); i++)
      if (!strcmp(id, builtins[i].id)) return &builtins[i];
   return NULL;
}
