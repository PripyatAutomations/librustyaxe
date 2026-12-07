/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.h>
#include <math.h>
#include <string.h>
bool rrui_patch_select_match(rrui_patch_select_mode_t mode, rrui_patch_select_item_t item) {
   if (mode == RRUI_PATCH_SELECT_NONE) return false;
   if (mode == RRUI_PATCH_SELECT_INACTIVE) return item.inactive;
   if (!item.visible) return false;
   switch (mode) {
      case RRUI_PATCH_SELECT_ALL: return true;
      case RRUI_PATCH_SELECT_INVERT: return !item.selected;
      case RRUI_PATCH_SELECT_DISCONNECTED: return !item.connected;
      default: return false;
   }
}
static double bounded(double value, double fallback) {
   return isfinite(value) ? value : fallback;
}
void rrui_patch_view_init(rrui_patch_view_t *view) {
   if (!view) {
      return;
   }
   *view = (rrui_patch_view_t){.zoom = 1., .grid = 16., .snap = true};
}
void rrui_patch_view_clamp(rrui_patch_view_t *view) {
   if (!view) {
      return;
   }
   view->zoom = fmax(.1, fmin(6., bounded(view->zoom, 1.)));
   view->x = fmax(0., fmin(bounded(view->x, 0.), fmax(0., view->width * view->zoom - view->viewport_width)));
   view->y = fmax(0., fmin(bounded(view->y, 0.), fmax(0., view->height * view->zoom - view->viewport_height)));
}
void rrui_patch_view_resize(rrui_patch_view_t *view, double cw, double ch, double vw, double vh) {
   if (!view) {
      return;
   }
   view->width = fmax(0., bounded(cw, 0.));
   view->height = fmax(0., bounded(ch, 0.));
   view->viewport_width = fmax(0., bounded(vw, 0.));
   view->viewport_height = fmax(0., bounded(vh, 0.));
   rrui_patch_view_clamp(view);
}
void rrui_patch_to_graph(const rrui_patch_view_t *view, double sx, double sy, double *gx, double *gy) {
   if (!view) {
      return;
   }
   double z = fmax(.1, view->zoom);
   if (gx) {
      *gx = (sx + view->x) / z;
   }
   if (gy) {
      *gy = (sy + view->y) / z;
   }
}
void rrui_patch_to_screen(const rrui_patch_view_t *view, double gx, double gy, double *sx, double *sy) {
   if (!view) {
      return;
   }
   if (sx) {
      *sx = gx * view->zoom - view->x;
   }
   if (sy) {
      *sy = gy * view->zoom - view->y;
   }
}
void rrui_patch_zoom_at(rrui_patch_view_t *view, double factor, double sx, double sy) {
   if (!view || !isfinite(factor) || factor <= 0.) {
      return;
   }
   double gx, gy;
   rrui_patch_to_graph(view, sx, sy, &gx, &gy);
   view->zoom = fmax(.1, fmin(6., view->zoom * factor));
   view->x = gx * view->zoom - sx;
   view->y = gy * view->zoom - sy;
   rrui_patch_view_clamp(view);
}
void rrui_patch_scroll(rrui_patch_view_t *view, double dx, double dy) {
   if (!view) {
      return;
   }
   view->x += bounded(dx, 0.);
   view->y += bounded(dy, 0.);
   rrui_patch_view_clamp(view);
}
double rrui_patch_snap(const rrui_patch_view_t *view, double coordinate) {
   if (!view || !view->snap || !isfinite(coordinate) || !isfinite(view->grid) || view->grid <= 0.) {
      return coordinate;
   }
   return round(coordinate / view->grid) * view->grid;
}
bool rrui_patch_selection_index(bool *selected, size_t count, size_t index, bool shift, bool control) {
   if (!selected || index >= count) {
      return false;
   }
   if (shift || control) {
      selected[index] = !selected[index];
   } else if (!selected[index]) {
      memset(selected, 0, count * sizeof(*selected));
      selected[index] = true;
   }
   return true;
}
bool rrui_patch_selection_click(rrui_patch_selection_t *selection, const char *id, bool shift, bool control) {
   if (!selection || !id || !*id) {
      return false;
   }
   bool already = rrui_patch_selection_has(selection, id);
   if (shift || control) {
      return rrui_patch_selection_set(selection, id, !already);
   }
   if (already) {
      return true;
   }
   rrui_patch_selection_clear(selection);
   return rrui_patch_selection_set(selection, id, true);
}
size_t rrui_patch_selection_rect(rrui_patch_selection_t *selection, const rrui_patch_block_t *blocks, size_t count, double x0, double y0, double x1, double y1,
                                 bool additive) {
   if (!selection || (!blocks && count) || !isfinite(x0) || !isfinite(x1) || !isfinite(y0) || !isfinite(y1)) {
      return 0;
   }
   if (!additive) {
      rrui_patch_selection_clear(selection);
   }
   const double left = fmin(x0, x1), right = fmax(x0, x1);
   const double top = fmin(y0, y1), bottom = fmax(y0, y1);
   size_t added = 0;
   for (size_t i = 0; i < count; i++) {
      const rrui_patch_block_t *b = &blocks[i];
      if (!b->id || !isfinite(b->x) || !isfinite(b->y) || !isfinite(b->width) || !isfinite(b->height) || b->width <= 0. || b->height <= 0.) {
         continue;
      }
      if (b->x > right || b->x + b->width < left || b->y > bottom || b->y + b->height < top) {
         continue;
      }
      if (!rrui_patch_selection_has(selection, b->id)) {
         if (rrui_patch_selection_set(selection, b->id, true)) {
            added++;
         }
      }
   }
   return added;
}
bool rrui_patch_move_offset(const rrui_patch_view_t *view, double anchor_x, double anchor_y, double desired_x, double desired_y, bool disable_snap, double *dx,
                            double *dy) {
   if (!view || !dx || !dy || !isfinite(anchor_x) || !isfinite(anchor_y) || !isfinite(desired_x) || !isfinite(desired_y)) {
      return false;
   }
   if (!disable_snap) {
      desired_x = rrui_patch_snap(view, desired_x);
      desired_y = rrui_patch_snap(view, desired_y);
   }
   *dx = desired_x - anchor_x;
   *dy = desired_y - anchor_y;
   return true;
}

static bool rrui_patch_rect_overlap(const rrui_patch_move_member_t *a,
                                    const rrui_patch_move_member_t *b,
                                    double dx, double dy) {
   return a->x+dx < b->x+b->width && a->x+dx+a->width > b->x &&
          a->y+dy < b->y+b->height && a->y+dy+a->height > b->y;
}
bool rrui_patch_group_collides(const rrui_patch_move_member_t *members,
                               size_t count, double dx, double dy,
                               bool ignore_existing) {
   if (!members || !isfinite(dx) || !isfinite(dy)) return false;
   for (size_t i=0;i<count;i++) {
      const rrui_patch_move_member_t *a=&members[i];
      if (!a->selected || a->hidden || !isfinite(a->x) || !isfinite(a->y) ||
          !isfinite(a->width) || !isfinite(a->height) ||
          a->width<=0. || a->height<=0.) continue;
      for (size_t j=0;j<count;j++) {
         const rrui_patch_move_member_t *b=&members[j];
         if (i==j || b->hidden || b->selected ||
             !isfinite(b->x) || !isfinite(b->y) ||
             !isfinite(b->width) || !isfinite(b->height) ||
             b->width<=0. || b->height<=0.) continue;
         if (rrui_patch_rect_overlap(a,b,dx,dy) &&
             (!ignore_existing || !rrui_patch_rect_overlap(a,b,0.,0.)))
            return true;
      }
   }
   return false;
}
bool rrui_patch_group_clamp(const rrui_patch_move_member_t *members, size_t count,
                            double left, double top, double right, double bottom,
                            double *dx, double *dy) {
   if (!members || !count || !dx || !dy || !isfinite(*dx) || !isfinite(*dy) ||
       !isfinite(left) || !isfinite(top) || !isfinite(right) ||
       !isfinite(bottom) || right < left || bottom < top) return false;
   double min_dx = -INFINITY, min_dy = -INFINITY;
   double max_dx = INFINITY, max_dy = INFINITY;
   bool any = false;
   for (size_t i = 0; i < count; i++) {
      if (!members[i].selected) continue;
      if (!isfinite(members[i].x) || !isfinite(members[i].y) ||
          !isfinite(members[i].width) || !isfinite(members[i].height) ||
          members[i].width < 0. || members[i].height < 0.) return false;
      any = true;
      min_dx = fmax(min_dx, left - members[i].x);
      min_dy = fmax(min_dy, top - members[i].y);
      max_dx = fmin(max_dx, right - (members[i].x + members[i].width));
      max_dy = fmin(max_dy, bottom - (members[i].y + members[i].height));
   }
   if (!any || min_dx > max_dx || min_dy > max_dy) return false;
   *dx = fmax(min_dx, fmin(max_dx, *dx));
   *dy = fmax(min_dy, fmin(max_dy, *dy));
   return true;
}
void rrui_patch_group_step(double previous_dx, double previous_dy,
                           double target_dx, double target_dy, double maximum_step,
                           double *dx, double *dy) {
   if (!dx || !dy) return;
   *dx = previous_dx;
   *dy = previous_dy;
   if (!isfinite(previous_dx) || !isfinite(previous_dy) ||
       !isfinite(target_dx) || !isfinite(target_dy) ||
       !isfinite(maximum_step) || maximum_step <= 0.) return;
   *dx = previous_dx + fmax(-maximum_step, fmin(maximum_step, target_dx - previous_dx));
   *dy = previous_dy + fmax(-maximum_step, fmin(maximum_step, target_dy - previous_dy));
}
bool rrui_patch_marquee_contains(double x0, double y0, double x1, double y1,
                                 double box_x, double box_y, double width, double height) {
   return isfinite(x0) && isfinite(x1) && isfinite(y0) && isfinite(y1) &&
          isfinite(box_x) && isfinite(box_y) && isfinite(width) &&
          isfinite(height) && width > 0. && height > 0. &&
          box_x >= fmin(x0, x1) && box_y >= fmin(y0, y1) &&
          box_x + width <= fmax(x0, x1) &&
          box_y + height <= fmax(y0, y1);
}
double rrui_patch_autopan_axis(double position, double extent, double zone) {
   if (!isfinite(position) || !isfinite(extent) || !isfinite(zone) || zone <= 0. || extent < 2. * zone + 32.) return 0.;
   if (position < zone) return -fmax(0., fmin(1., (zone - position) / zone));
   if (position > extent - zone) return fmax(0., fmin(1., (position - (extent - zone)) / zone));
   return 0.;
}
void rrui_patch_autopan_velocity(double cursor_x, double cursor_y,
                                 double viewport_w, double viewport_h,
                                 double zone, double speed, double resistance,
                                 double elapsed_seconds, double *vx, double *vy) {
   if (!vx || !vy || !isfinite(cursor_x) || !isfinite(cursor_y) ||
       !isfinite(viewport_w) || !isfinite(viewport_h) ||
       !isfinite(zone) || zone <= 0. || !isfinite(speed) || speed <= 0. ||
       !isfinite(resistance) || resistance <= 0. ||
       !isfinite(elapsed_seconds) || elapsed_seconds <= 0.) return;
   double ax = rrui_patch_autopan_axis(cursor_x, viewport_w, zone);
   double ay = rrui_patch_autopan_axis(cursor_y, viewport_h, zone);
   double tx = copysign(pow(fabs(ax), resistance), ax) * speed;
   double ty = copysign(pow(fabs(ay), resistance), ay) * speed;
   double magnitude = hypot(tx, ty);
   if (magnitude > speed) { tx *= speed / magnitude; ty *= speed / magnitude; }
   double alpha = 1. - exp(-fmin(elapsed_seconds, .05) * 10.);
   *vx += (tx - *vx) * alpha;
   *vy += (ty - *vy) * alpha;
   if (fabs(*vx) < .25) *vx = 0.;
   if (fabs(*vy) < .25) *vy = 0.;
}
bool rrui_patch_wire_compatible(unsigned source_type, bool source_output, unsigned target_type, bool target_output) {
   return source_type != 0 && source_type == target_type && source_output && !target_output;
}
void rrui_patch_selection_clear(rrui_patch_selection_t *selection) {
   if (selection) {
      selection->count = 0;
   }
}
bool rrui_patch_selection_has(const rrui_patch_selection_t *selection, const char *id) {
   if (!selection || !id || !*id) {
      return false;
   }
   for (size_t i = 0; i < selection->count; i++) {
      if (!strcmp(selection->ids[i], id)) {
         return true;
      }
   }
   return false;
}
bool rrui_patch_selection_set(rrui_patch_selection_t *selection, const char *id, bool selected) {
   if (!selection || !id || !*id || strlen(id) >= sizeof(selection->ids[0])) {
      return false;
   }
   for (size_t i = 0; i < selection->count; i++) {
      if (!strcmp(selection->ids[i], id)) {
         if (!selected) {
            for (size_t j = i + 1; j < selection->count; j++) {
               memcpy(selection->ids[j - 1], selection->ids[j], sizeof(selection->ids[0]));
            }
            selection->count--;
         }
         return true;
      }
   }
   if (!selected) {
      return true;
   }
   if (selection->count >= sizeof(selection->ids) / sizeof(selection->ids[0])) {
      return false;
   }
   strcpy(selection->ids[selection->count++], id);
   return true;
}
void rrui_patch_pointer_down(rrui_patch_drag_t *drag, const rrui_patch_view_t *view, unsigned button, bool alt, bool shift, rrui_patch_target_t target,
                             double sx, double sy) {
   (void)shift;
   if (!drag || !view || !isfinite(sx) || !isfinite(sy)) {
      return;
   }
   *drag = (rrui_patch_drag_t){.button = button, .start_x = sx, .start_y = sy, .last_x = sx, .last_y = sy, .origin_x = view->x, .origin_y = view->y};
   if (button == 2 || (button == 1 && (alt || target == RRUI_PATCH_EMPTY))) {
      drag->action = RRUI_PATCH_PAN;
   } else if (button == 1 && target == RRUI_PATCH_BLOCK) {
      drag->action = RRUI_PATCH_MOVE;
   } else if (button == 1 && target == RRUI_PATCH_PORT) {
      drag->action = RRUI_PATCH_WIRE;
   }
}
bool rrui_patch_pointer_move(rrui_patch_drag_t *drag, rrui_patch_view_t *view, double sx, double sy, double *dx, double *dy) {
   if (!drag || !view || drag->action == RRUI_PATCH_IDLE || !isfinite(sx) || !isfinite(sy)) {
      return false;
   }
   if (dx) {
      *dx = (sx - drag->last_x) / view->zoom;
   }
   if (dy) {
      *dy = (sy - drag->last_y) / view->zoom;
   }
   drag->last_x = sx;
   drag->last_y = sy;
   if (drag->action == RRUI_PATCH_PAN) {
      view->x = drag->origin_x + drag->start_x - sx;
      view->y = drag->origin_y + drag->start_y - sy;
      rrui_patch_view_clamp(view);
   }
   return true;
}
bool rrui_patch_pointer_up(rrui_patch_drag_t *drag, unsigned button) {
   if (!drag || drag->action == RRUI_PATCH_IDLE || drag->button != button) {
      return false;
   }
   rrui_patch_cancel(drag);
   return true;
}
void rrui_patch_edge_delta(double cursor_x, double cursor_y, double viewport_w, double viewport_h, double threshold, double maximum_step, double *dx,
                           double *dy) {
   if (dx) {
      *dx = 0.;
   }
   if (dy) {
      *dy = 0.;
   }
   if (!isfinite(cursor_x) || !isfinite(cursor_y) || !isfinite(viewport_w) || !isfinite(viewport_h) || !isfinite(threshold) || !isfinite(maximum_step) ||
       threshold <= 0. || maximum_step <= 0.) {
      return;
   }
   if (dx && viewport_w > 2. * threshold) {
      if (cursor_x < threshold) {
         *dx = -maximum_step * fmin(1., (threshold - cursor_x) / threshold);
      } else if (cursor_x > viewport_w - threshold) {
         *dx = maximum_step * fmin(1., (cursor_x - (viewport_w - threshold)) / threshold);
      }
   }
   if (dy && viewport_h > 2. * threshold) {
      if (cursor_y < threshold) {
         *dy = -maximum_step * fmin(1., (threshold - cursor_y) / threshold);
      } else if (cursor_y > viewport_h - threshold) {
         *dy = maximum_step * fmin(1., (cursor_y - (viewport_h - threshold)) / threshold);
      }
   }
}
double rrui_patch_drag_max(double occupied_end, double viewport_extent, double zoom, double block_extent, double margin) {
   if (!isfinite(occupied_end) || !isfinite(viewport_extent) || !isfinite(zoom) || !isfinite(block_extent) || !isfinite(margin) || zoom <= 0.) {
      return 0.;
   }
   double limit = fmax(occupied_end + fmax(0., margin), viewport_extent / zoom);
   return fmax(0., fmin(100000. - fmax(0., block_extent), limit - fmax(0., block_extent)));
}
void rrui_patch_cancel(rrui_patch_drag_t *drag) {
   if (drag) {
      memset(drag, 0, sizeof(*drag));
   }
}
