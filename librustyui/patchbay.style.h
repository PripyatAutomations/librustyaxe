/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_STYLE_H
#define RRUI_PATCHBAY_STYLE_H
/* Shared, toolkit-neutral Hybrid patchbay visual language.
 * Shape means component kind; direction sets the I/O strip; signal type
 * determines the pin/chevron background AND cable color. */
#include <stdbool.h>
typedef struct { double r,g,b; } rrui_patch_rgb_t;
typedef enum {
   RRUI_PATCH_AUDIO_L, RRUI_PATCH_AUDIO_R, RRUI_PATCH_PTT,
   RRUI_PATCH_COS, RRUI_PATCH_NUMBER, RRUI_PATCH_IQ,
   RRUI_PATCH_BYPASS, RRUI_PATCH_DISABLED
} rrui_patch_signal_t;
static inline rrui_patch_rgb_t rrui_patch_signal_rgb(rrui_patch_signal_t type) {
   switch(type) {
      case RRUI_PATCH_AUDIO_L: return (rrui_patch_rgb_t){.34,.78,.93};
      case RRUI_PATCH_AUDIO_R: return (rrui_patch_rgb_t){.73,.48,1.};
      case RRUI_PATCH_PTT: return (rrui_patch_rgb_t){.96,.20,.20};
      case RRUI_PATCH_COS: return (rrui_patch_rgb_t){1.,.87,.13};
      case RRUI_PATCH_NUMBER: return (rrui_patch_rgb_t){.29,.84,.46};
      case RRUI_PATCH_IQ: return (rrui_patch_rgb_t){.80,.52,.98};
      case RRUI_PATCH_BYPASS: return (rrui_patch_rgb_t){.96,.65,.27};
      default: return (rrui_patch_rgb_t){.43,.45,.48};
   }
}
static inline rrui_patch_rgb_t rrui_patch_direction_rgb(bool output) {
   return output?(rrui_patch_rgb_t){.13,.31,.66}:
                 (rrui_patch_rgb_t){.08,.39,.35};
}
/* Input chevrons point toward the block's center (rightwards on its left
 * edge), while output chevrons point outwards (rightwards on right edge).
 * Pin/cable geometry is kept by the graph renderer, not inferred here. */
#define RRUI_PATCH_CHEVRONS "»»»"
#endif
