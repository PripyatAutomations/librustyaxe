/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_H
#define RRUI_PATCHBAY_H
#include <stdbool.h>
#include <stddef.h>
/* Toolkit-independent patchbay viewport and interaction state.
 * Coordinates are screen pixels; positions/deltas are logical graph units.
 * Applications own their nodes, sockets, graph mutations and persistence. */
typedef enum {
   RRUI_PATCH_IDLE, RRUI_PATCH_PAN, RRUI_PATCH_MOVE,
   RRUI_PATCH_WIRE
} rrui_patch_action_t;
typedef enum {
   RRUI_PATCH_EMPTY, RRUI_PATCH_BLOCK, RRUI_PATCH_PORT,
   RRUI_PATCH_CABLE
} rrui_patch_target_t;
typedef struct {
   double x,y,zoom;
   double width,height,viewport_width,viewport_height;
   double grid;
   bool snap;
} rrui_patch_view_t;
typedef struct {
   rrui_patch_action_t action;
   unsigned button;
   double start_x,start_y,last_x,last_y;
   double origin_x,origin_y;
} rrui_patch_drag_t;
typedef struct {
   char ids[256][64];
   size_t count;
} rrui_patch_selection_t;
void rrui_patch_view_init(rrui_patch_view_t *view);
void rrui_patch_view_resize(rrui_patch_view_t *view,double content_w,
                            double content_h,double viewport_w,double viewport_h);
void rrui_patch_view_clamp(rrui_patch_view_t *view);
void rrui_patch_to_graph(const rrui_patch_view_t *view,double sx,double sy,
                          double *gx,double *gy);
void rrui_patch_to_screen(const rrui_patch_view_t *view,double gx,double gy,
                           double *sx,double *sy);
void rrui_patch_zoom_at(rrui_patch_view_t *view,double factor,double sx,double sy);
void rrui_patch_scroll(rrui_patch_view_t *view,double dx,double dy);
double rrui_patch_snap(const rrui_patch_view_t *view,double coordinate);
void rrui_patch_selection_clear(rrui_patch_selection_t *selection);
bool rrui_patch_selection_has(const rrui_patch_selection_t *selection,const char *id);
bool rrui_patch_selection_set(rrui_patch_selection_t *selection,const char *id,
                              bool selected);
void rrui_patch_pointer_down(rrui_patch_drag_t *drag,const rrui_patch_view_t *view,
                              unsigned button,bool alt,bool shift,
                              rrui_patch_target_t target,double sx,double sy);
bool rrui_patch_pointer_move(rrui_patch_drag_t *drag,rrui_patch_view_t *view,
                              double sx,double sy,double *dx,double *dy);
bool rrui_patch_pointer_up(rrui_patch_drag_t *drag,unsigned button);
void rrui_patch_cancel(rrui_patch_drag_t *drag);
#endif
