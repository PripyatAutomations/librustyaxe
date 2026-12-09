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

/* Schematic marks are normalized to a symbol's body. Electrical and DSP
 * meaning is supplied by the existing block definition and socket IDs. */
static void schematic_line(rrui_path_fn emit, void *user, rrui_shape_bounds_t b,
   double x0, double y0, double x1, double y1) {
   rrui_path_command_t p = {.kind=RRUI_PATH_MOVE,.x1=b.x+x0*b.w,.y1=b.y+y0*b.h};
   emit(&p,user);
   p.kind=RRUI_PATH_LINE;
   p.x1=b.x+x1*b.w;
   p.y1=b.y+y1*b.h;
   emit(&p,user);
}
bool rrui_schematic_symbol_path(const char *ref, rrui_shape_bounds_t b,
   bool markings, rrui_path_fn emit, void *user) {
   if (!emit || !isfinite(b.x) || !isfinite(b.y) || !isfinite(b.w) ||
       !isfinite(b.h) || b.w<=0. || b.h<=0. ||
       !isfinite(b.x+b.w) || !isfinite(b.y+b.h)) {
      return false;
   }
   const rrui_schematic_symbol_t *s=rrui_schematic_symbol_find(ref);
   if (!rrui_shape_path(s->shape,b,markings,emit,user)) {
      return false;
   }
   if (!markings) {
      return true;
   }
#define LINE(a,b0,c,d) schematic_line(emit,user,b,a,b0,c,d)
   if (!strcmp(s->ref,"builtin:mixer")) {
      LINE(.30,.30,.70,.70);
      LINE(.30,.70,.70,.30);
   } else if (!strcmp(s->ref,"builtin:source")) {
      rrui_path_command_t p={.kind=RRUI_PATH_MOVE,.x1=b.x+.18*b.w,.y1=b.y+.50*b.h};
      emit(&p,user);
      p=(rrui_path_command_t){RRUI_PATH_CUBIC,b.x+.29*b.w,b.y+.10*b.h,
          b.x+.39*b.w,b.y+.10*b.h,b.x+.50*b.w,b.y+.50*b.h};
      emit(&p,user);
      p=(rrui_path_command_t){RRUI_PATH_CUBIC,b.x+.61*b.w,b.y+.90*b.h,
          b.x+.71*b.w,b.y+.90*b.h,b.x+.82*b.w,b.y+.50*b.h};
      emit(&p,user);
   } else if (!strcmp(s->ref,"builtin:timer")) {
      LINE(.16,.65,.35,.65);
      LINE(.35,.65,.35,.35);
      LINE(.35,.35,.65,.35);
      LINE(.65,.35,.65,.65);
      LINE(.65,.65,.84,.65);
   } else if (!strcmp(s->ref,"builtin:switch")) {
      LINE(.15,.25,.30,.25);
      LINE(.15,.75,.30,.75);
      LINE(.70,.50,.85,.50);
      LINE(.32,.25,.70,.50);
   } else if (!strcmp(s->ref,"builtin:filter")) {
      LINE(.18,.72,.38,.35);
      LINE(.38,.35,.62,.35);
      LINE(.62,.35,.82,.72);
   } else if (!strcmp(s->ref,"builtin:display")) {
      LINE(.13,.22,.87,.22);
      LINE(.13,.78,.87,.78);
      LINE(.13,.22,.13,.78);
      LINE(.87,.22,.87,.78);
      LINE(.21,.55,.38,.42);
      LINE(.38,.42,.52,.65);
      LINE(.52,.65,.78,.34);
   }
#undef LINE
   return true;
}

/* Interpret plugin line-art as pure bounded geometry; reject malformed
 * commands before emitting any partial path into a renderer. The host may
 * supply paths from plugins or RustyScript, but this API never runs them. */
bool rrui_schematic_spec_path(const rrui_schematic_spec_t *spec,
    rrui_shape_bounds_t b,bool markings,rrui_path_fn emit,void *user) {
   if (!spec || !spec->path || !spec->path_count) {
      return rrui_schematic_symbol_path(spec?spec->symbol_ref:NULL,b,markings,emit,user);
   }
   if (!emit || spec->path_count>512 || !isfinite(b.x) || !isfinite(b.y) ||
       !isfinite(b.w) || !isfinite(b.h) || b.w<=0. || b.h<=0. ||
       !isfinite(b.x+b.w) || !isfinite(b.y+b.h)) return false;
   for (size_t i=0;i<spec->path_count;i++) {
      const rrui_path_command_t *p=&spec->path[i];
      if (p->kind>RRUI_PATH_CLOSE) return false;
      unsigned pairs=0;
      if (p->kind==RRUI_PATH_MOVE || p->kind==RRUI_PATH_LINE) pairs=1;
      else if (p->kind==RRUI_PATH_CUBIC) pairs=3;
      else if (p->kind==RRUI_PATH_ARC) pairs=2;
      const double xy[]={p->x1,p->y1,p->x2,p->y2,p->x3,p->y3};
      for (unsigned j=0;j<pairs*2;j++) {
         if (!isfinite(xy[j]) || xy[j]<0. || xy[j]>1.) return false;
      }
      if (p->kind==RRUI_PATH_ARC &&
          (!isfinite(p->x3) || !isfinite(p->y3) ||
           p->x2<=0. || p->y2<=0.)) return false;
   }
   if (markings) return true;
   for (size_t i=0;i<spec->path_count;i++) {
      rrui_path_command_t p=spec->path[i];
      if (p.kind!=RRUI_PATH_CLOSE) {
         p.x1=b.x+p.x1*b.w;
         p.y1=b.y+p.y1*b.h;
         if (p.kind==RRUI_PATH_CUBIC) {
            p.x2=b.x+p.x2*b.w;
            p.y2=b.y+p.y2*b.h;
            p.x3=b.x+p.x3*b.w;
            p.y3=b.y+p.y3*b.h;
         } else if (p.kind==RRUI_PATH_ARC) {
            p.x2*=b.w;
            p.y2*=b.h;
         }
      }
      emit(&p,user);
   }
   return true;
}
