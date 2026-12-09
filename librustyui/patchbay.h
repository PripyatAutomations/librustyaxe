/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_H
#define RRUI_PATCHBAY_H
#include <stdbool.h>
#include <stddef.h>
/* Toolkit-independent patchbay viewport and interaction state.
 * Coordinates are screen pixels; positions/deltas are logical graph units.
 * Applications own their nodes, sockets, graph mutations and persistence. */
typedef enum { RRUI_PATCH_IDLE, RRUI_PATCH_PAN, RRUI_PATCH_MOVE, RRUI_PATCH_WIRE, RRUI_PATCH_MARQUEE } rrui_patch_action_t;
typedef enum { RRUI_PATCH_EMPTY, RRUI_PATCH_BLOCK, RRUI_PATCH_PORT, RRUI_PATCH_CABLE } rrui_patch_target_t;
typedef struct {
   double x, y, zoom;
   double width, height, viewport_width, viewport_height;
   double grid;
   bool snap;
} rrui_patch_view_t;
typedef struct {
   rrui_patch_action_t action;
   unsigned button;
   double start_x, start_y, last_x, last_y;
   double origin_x, origin_y;
} rrui_patch_drag_t;
typedef struct {
   char ids[256][64];
   size_t count;
} rrui_patch_selection_t;
void rrui_patch_view_init(rrui_patch_view_t *view);
void rrui_patch_view_resize(rrui_patch_view_t *view, double content_w, double content_h, double viewport_w, double viewport_h);
void rrui_patch_view_clamp(rrui_patch_view_t *view);
void rrui_patch_to_graph(const rrui_patch_view_t *view, double sx, double sy, double *gx, double *gy);
void rrui_patch_to_screen(const rrui_patch_view_t *view, double gx, double gy, double *sx, double *sy);
void rrui_patch_zoom_at(rrui_patch_view_t *view, double factor, double sx, double sy);
void rrui_patch_scroll(rrui_patch_view_t *view, double dx, double dy);
double rrui_patch_snap(const rrui_patch_view_t *view, double coordinate);
/* Selection semantics are identical in GTK and TUI: ordinary click
 * selects only the target; Shift/Ctrl click toggles it. Clicking an already
 * selected block without modifiers preserves the group for dragging. */
/* Array-backed selection for live graphs larger than the portable 256-ID
 * snapshot set. Matches click/toggle/group-preserving drag semantics. */
bool rrui_patch_selection_index(bool *selected, size_t count, size_t index, bool shift, bool control);
bool rrui_patch_selection_click(rrui_patch_selection_t *selection, const char *id, bool shift, bool control);
typedef struct {
   const char *id;
   double x, y, width, height;
} rrui_patch_block_t;
/* Select intersecting blocks within an inclusive world-coordinate marquee.
 * Add/toggle modifiers use the same stable IDs as click selection. */
size_t rrui_patch_selection_rect(rrui_patch_selection_t *selection, const rrui_patch_block_t *blocks, size_t count, double x0, double y0, double x1, double y1,
                                 bool additive);
/* Compute and optionally snap the primary block's proposed destination.
 * The returned offset is applied uniformly to all selected blocks. */
bool rrui_patch_move_offset(const rrui_patch_view_t *view, double anchor_x, double anchor_y, double desired_x, double desired_y, bool disable_snap, double *dx,
                            double *dy);
/* Selected graph positions are sampled at drag start; unselected nodes must
 * not constrain the group's translation. Each member moves by ONE delta. */
/* Complete containment: Shift-drag marquee; not the intersection policy of
 * rrui_patch_selection_rect(), which remains useful to other UI clients. */
bool rrui_patch_marquee_contains(double x0, double y0, double x1, double y1,
                                 double box_x, double box_y, double width, double height);
/* Shared easing for hover/drag autopan. The host owns its frame timer and
 * viewport scroll and passes existing velocity by pointer. */
double rrui_patch_autopan_axis(double position, double extent, double zone);
void rrui_patch_autopan_velocity(double cursor_x, double cursor_y,
                                 double viewport_w, double viewport_h,
                                 double zone, double speed, double resistance,
                                 double elapsed_seconds, double *vx, double *vy);
/* Return a compatible directed cable pair without changing topology.
 * Application graph validation (including feedback) is still mandatory. */
bool rrui_patch_wire_compatible(unsigned source_type, bool source_output, unsigned target_type, bool target_output);

/* Persistent cable identity is independent of visible labels, port order,
 * renderer coordinates, and live worker indices. The application decides
 * whether the endpoint module exists and accepts an execution request. */
typedef enum {
   RRUI_PATCH_WIRE_PENDING,
   RRUI_PATCH_WIRE_LIVE,
   RRUI_PATCH_WIRE_OFFLINE,
   RRUI_PATCH_WIRE_REJECTED,
   RRUI_PATCH_WIRE_DISABLED
} rrui_patch_wire_state_t;
typedef struct {
   char uuid[40];
   char source[128], destination[128];
   unsigned source_port, destination_port;
   unsigned signal_type;
   rrui_patch_wire_state_t state;
} rrui_patch_wire_ref_t;
/* Identity and signal compatibility never inspect labels or node classes. */
bool rrui_patch_wire_ref_valid(const rrui_patch_wire_ref_t *wire);
bool rrui_patch_wire_ref_equal(const rrui_patch_wire_ref_t *a, const rrui_patch_wire_ref_t *b);
bool rrui_patch_wire_ref_compatible(unsigned source_type, unsigned destination_type,
                                   bool source_output, bool destination_output);
/* Observation alone marks LIVE; online endpoints never imply connection. */
rrui_patch_wire_state_t rrui_patch_wire_ref_observe(rrui_patch_wire_ref_t *wire,
                                                    bool source_online, bool destination_online,
                                                    bool confirmed, bool rejected, bool disabled);

/* Common canvas Select submenu semantics. A host snapshots all visible and
 * inactive nodes, and passes a previous selection state before applying
 * the returned selection in a single batch. */
typedef enum {
   RRUI_PATCH_SELECT_ALL,
   RRUI_PATCH_SELECT_NONE,
   RRUI_PATCH_SELECT_INVERT,
   RRUI_PATCH_SELECT_DISCONNECTED,
   RRUI_PATCH_SELECT_INACTIVE
} rrui_patch_select_mode_t;
typedef struct {
   bool visible, selected, connected, inactive;
} rrui_patch_select_item_t;
bool rrui_patch_select_match(rrui_patch_select_mode_t mode, rrui_patch_select_item_t item);
void rrui_patch_selection_clear(rrui_patch_selection_t *selection);
bool rrui_patch_selection_has(const rrui_patch_selection_t *selection, const char *id);
bool rrui_patch_selection_set(rrui_patch_selection_t *selection, const char *id, bool selected);
void rrui_patch_pointer_down(rrui_patch_drag_t *drag, const rrui_patch_view_t *view, unsigned button, bool alt, bool shift, rrui_patch_target_t target,
                             double sx, double sy);
bool rrui_patch_pointer_move(rrui_patch_drag_t *drag, rrui_patch_view_t *view, double sx, double sy, double *dx, double *dy);
bool rrui_patch_pointer_up(rrui_patch_drag_t *drag, unsigned button);
/* Cursor proximity to the viewport edge requests bounded scroll in pixels.
 * This does not change graph geometry or scroll past a caller's limits. */
void rrui_patch_edge_delta(double cursor_x, double cursor_y, double viewport_w, double viewport_h, double threshold, double maximum_step, double *dx,
                           double *dy);
/* Freeze these limits at drag start. The allowance beyond the occupied
 * bounds is measured in graph units; moving the block cannot grow its
 * own permitted extent indefinitely. */
double rrui_patch_drag_max(double occupied_end, double viewport_extent, double zoom, double block_extent, double margin);
void rrui_patch_cancel(rrui_patch_drag_t *drag);
#endif
