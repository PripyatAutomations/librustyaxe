/* SPDX-License-Identifier: MIT */
#include <librustyui/schematic.h>
#include <string.h>
#include <math.h>
static const rrui_schematic_symbol_t symbols[] = {
   {"builtin:box", RRUI_SHAPE_RECT, 1.5},
   {"builtin:and", RRUI_SHAPE_AND, 1.5},
   {"builtin:or", RRUI_SHAPE_OR, 1.5},
   {"builtin:xor", RRUI_SHAPE_XOR, 1.5},
   {"builtin:not", RRUI_SHAPE_NOT, 1.5},
   {"builtin:nand", RRUI_SHAPE_NAND, 1.5},
   {"builtin:nor", RRUI_SHAPE_NOR, 1.5},
   {"builtin:xnor", RRUI_SHAPE_XNOR, 1.5},
   {"builtin:gain", RRUI_SHAPE_TRIANGLE, 1.3},
   {"builtin:source", RRUI_SHAPE_ELLIPSE, 1.},
   {"builtin:timer", RRUI_SHAPE_RECT, 1.4},
   {"builtin:switch", RRUI_SHAPE_RECT, 1.4},
   {"builtin:mixer", RRUI_SHAPE_ELLIPSE, 1.},
   {"builtin:filter", RRUI_SHAPE_RECT, 1.5},
   {"builtin:display", RRUI_SHAPE_RECT, 1.5}
};
const rrui_schematic_symbol_t *rrui_schematic_symbol_find(const char *ref) {
   if (ref) {
      for (size_t i=0; i<sizeof(symbols)/sizeof(symbols[0]); i++) {
         if (!strcmp(ref,symbols[i].ref)) {
            return &symbols[i];
         }
      }
   }
   return &symbols[0];
}
bool rrui_schematic_anchor_parse(const char *s, rrui_pin_side_t *side, double *offset) {
   if (!s || !side || !offset || !s[0] || s[1]!=':') {
      return false;
   }
   rrui_pin_side_t edge;
   switch (s[0]) {
      case 'W': edge=RRUI_PIN_LEFT; break;
      case 'E': edge=RRUI_PIN_RIGHT; break;
      case 'N': edge=RRUI_PIN_TOP; break;
      case 'S': edge=RRUI_PIN_BOTTOM; break;
      default: return false;
   }
   unsigned value=0, digits=0;
   for (s+=2; *s; s++) {
      if (*s<'0' || *s>'9' || ++digits>3) {
         return false;
      }
      value=value*10u+(unsigned)(*s-'0');
   }
   if (!digits || value>100) {
      return false;
   }
   *side=edge;
   *offset=value/100.;
   return true;
}
bool rrui_schematic_pin_resolve(const rrui_schematic_spec_t *spec, unsigned socket_id,
   rrui_pin_direction_t direction, size_t ordinal, size_t count, rrui_schematic_pin_t *out) {
   if (!out || !socket_id || (unsigned)direction>RRUI_PIN_OUTPUT) {
      return false;
   }
   if (spec && spec->pins) {
      for (size_t i=0; i<spec->pin_count; i++) {
         const rrui_schematic_pin_t *p=&spec->pins[i];
         if (p->socket_id==socket_id) {
            if ((unsigned)p->side>RRUI_PIN_BOTTOM || !isfinite(p->offset) || p->offset<0. || p->offset>1.) {
               return false;
            }
            *out=*p;
            return true;
         }
      }
   }
   if (!count || ordinal>=count) {
      return false;
   }
   *out=(rrui_schematic_pin_t){socket_id,
      direction==RRUI_PIN_OUTPUT?RRUI_PIN_RIGHT:RRUI_PIN_LEFT,
      ((double)ordinal+1.)/((double)count+1.)};
   return true;
}
