/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_BLOCKS_H
#define RRUI_PATCHBAY_BLOCKS_H
#include <stddef.h>
#include <librustyui/shape.h>
#include <librustyui/schematic.h>
/* Toolkit- and host-independent catalogue for the standard control palette.
 * Describes presentation and ports; does NOT execute a gate, schedule a timer,
 * authorize TX, or bind a script instance. The execution engine is supplied
 * by librustyscript or the embedding application's backend. */
typedef enum {
   RRUI_PATCH_BLOCK_GATES,
   RRUI_PATCH_BLOCK_CONSTANTS,
   RRUI_PATCH_BLOCK_TIMERS,
   RRUI_PATCH_BLOCK_SWITCHES
} rrui_patch_block_group_t;
typedef struct {
   const char *id;          /* Stable action ID for host backend dispatch */
   const char *label;       /* Consistent palette/display label */
   const char *description; /* Tooltip; neutral across client/server hosts */
   rrui_patch_block_group_t group;
   rrui_shape_t shape;
   unsigned min_inputs, max_inputs, outputs; /* Host configures typed data/control pins for switches. */
   rrui_schematic_spec_t schematic;
} rrui_patch_block_spec_t;
size_t rrui_patch_builtin_count(void);
const rrui_patch_block_spec_t *rrui_patch_builtin_at(size_t index);
const rrui_patch_block_spec_t *rrui_patch_builtin_find(const char *id);
#endif
