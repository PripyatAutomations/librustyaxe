/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_GROUP_H
#define RRUI_PATCHBAY_GROUP_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* The same geometry and movement policy for Routing, SrvRouting and embedders.
 * Blocks are identified by their indices in the host's frozen drag snapshot;
 * stable IDs, permissions and persistence remain the host adapter's job. */
typedef struct {
   double x, y, w, h;
   bool selected, hidden;
} rrui_patch_box_t;
typedef enum {
   RRUI_PATCH_AVOID = 0,
   RRUI_PATCH_SHOVE = 1,
   RRUI_PATCH_HYBRID = 2
} rrui_patch_obstacle_t;
typedef struct {
   double grid, snap_origin, zoom, limit_x, limit_y, max_step_px;
   double push_threshold;
   bool snap;
   rrui_patch_obstacle_t obstacles;
   int64_t hybrid_delay_us;
   /* Pass selected blocks across occupied slots without moving neighbors.
    * Force via host modifier, or trigger with fast pointer movement in hybrid. */
   bool jump_over;
   double jump_speed_px_s; /* Screen pixels/second; 0 uses 900. */
   double grid_y, snap_origin_y; /* Optional independent vertical rack-unit grid. */
} rrui_patch_group_policy_t;
typedef struct rrui_patch_group rrui_patch_group_t;
/* All-or-nothing directional shove. No graph mutation on rejection. */
bool rrui_patch_shove(rrui_patch_box_t *boxes, size_t count, double dx,
                      double dy, double gap, double limit_x, double limit_y);
/* Capture selection and layout once at press; a moving host graph must cancel
 * and rebuild the transaction rather than silently changing block identities. */
rrui_patch_group_t *rrui_patch_group_begin(const rrui_patch_box_t *boxes,
                                            size_t count, size_t anchor,
                                            double pointer_x, double pointer_y);
void rrui_patch_group_free(rrui_patch_group_t *group);
/* Pointer and coordinates are logical graph units. Shift bypasses snap.
 * Clock comes from the host's monotonic clock, never from a GUI timer. */
bool rrui_patch_group_motion(rrui_patch_group_t *group, double pointer_x,
                             double pointer_y, bool disable_snap,
                             int64_t now_us,
                             const rrui_patch_group_policy_t *policy);
size_t rrui_patch_group_count(const rrui_patch_group_t *group);
bool rrui_patch_group_position(const rrui_patch_group_t *group, size_t index,
                               double *x, double *y, bool *changed);
bool rrui_patch_group_moved(const rrui_patch_group_t *group);
#endif
