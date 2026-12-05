/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_MENU_H
#define RRUI_PATCHBAY_MENU_H
#include <stdbool.h>
#include <stddef.h>
/* UI-neutral patchbay context actions. Application backends execute them:
 * the visual library never silently mutates DSP, logic, or server routing. */
typedef enum {
   RRUI_PATCH_WIRE_AUTOCONNECT,
   RRUI_PATCH_WIRE_DISCONNECT_ALL,
   RRUI_PATCH_WIRE_HIGHLIGHT,
   RRUI_PATCH_DUPLICATE_BLOCK
} rrui_patch_menu_action_t;
/* Automatic cable emphasis is a one-block affordance, never a group
 * operation. Explicit context-menu highlights may cover any selection. */
static inline bool rrui_patch_auto_highlight(bool enabled,size_t selected_count) {
   return enabled && selected_count==1;
}
typedef struct {
   size_t selected_blocks;
   size_t adjacent_links;
   bool all_clonable;
   bool autorouter_available;
   bool editable;
} rrui_patch_menu_state_t;
static inline bool rrui_patch_menu_enabled(rrui_patch_menu_action_t action,
                                            rrui_patch_menu_state_t state)
{
   switch(action) {
      case RRUI_PATCH_WIRE_AUTOCONNECT:
         return state.editable && state.selected_blocks &&
                state.autorouter_available;
      case RRUI_PATCH_WIRE_DISCONNECT_ALL:
         return state.editable && state.selected_blocks &&
                state.adjacent_links;
      case RRUI_PATCH_WIRE_HIGHLIGHT:
         return state.selected_blocks && state.adjacent_links;
      case RRUI_PATCH_DUPLICATE_BLOCK:
         return state.editable && state.selected_blocks &&
                state.all_clonable;
      default: return false;
   }
}
#endif
