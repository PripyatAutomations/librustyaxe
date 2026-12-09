/* SPDX-License-Identifier: MIT */
#ifndef RRUI_SCHEMATIC_H
#define RRUI_SCHEMATIC_H
#include <librustyui/shape.h>
/* Presentation only. Symbol references are stable, namespaced strings.
 * Unknown references fall back to builtin:box, without losing metadata. */
typedef struct {
   const char *ref;
   rrui_shape_t shape;
   double aspect;
} rrui_schematic_symbol_t;
typedef struct {
   unsigned socket_id; /* Stable module-local identity, never a caption. */
   rrui_pin_side_t side;
   double offset;
} rrui_schematic_pin_t;
typedef struct {
   const char *symbol_ref;
   const rrui_schematic_pin_t *pins;
   size_t pin_count;
   /* Optional plugin-authored CAD path in normalized 0..1 symbol space.
    * Never evaluated as script; copied into the viewer snapshot. */
   const rrui_path_command_t *path;
   size_t path_count;
} rrui_schematic_spec_t;
const rrui_schematic_symbol_t *rrui_schematic_symbol_find(const char *ref);
bool rrui_schematic_anchor_parse(const char *notation, rrui_pin_side_t *side, double *offset);
/* Explicit placement wins; otherwise ordinal/count refer to the input
 * or output group, not the entire socket array. */
bool rrui_schematic_pin_resolve(const rrui_schematic_spec_t *spec, unsigned socket_id,
   rrui_pin_direction_t direction, size_t ordinal, size_t count, rrui_schematic_pin_t *out);
/* Emit CAD-style paths, not patchbay faceplates. Outline and markings
 * are emitted separately so backends can choose stroke/fill treatment. */
bool rrui_schematic_symbol_path(const char *ref, rrui_shape_bounds_t bounds,
   bool markings, rrui_path_fn emit, void *user);
bool rrui_schematic_spec_path(const rrui_schematic_spec_t *spec,
   rrui_shape_bounds_t bounds,bool markings,rrui_path_fn emit,void *user);
#endif
