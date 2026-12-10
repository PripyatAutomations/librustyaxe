/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.group.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static void *rrui_dup(const void *src, size_t bytes) {
   void *copy = malloc(bytes);
   if (copy) memcpy(copy, src, bytes);
   return copy;
}
/* Transactional collision propagation shared by all frontends. */
bool rrui_patch_shove(rrui_patch_box_t *boxes, size_t count, double dx, double dy, double gap, double limit_x, double limit_y) {
   if (!boxes || !count || count > 4096 || !isfinite(dx) || !isfinite(dy) || !isfinite(gap) || gap < 0. || !isfinite(limit_x) || !isfinite(limit_y) ||
       limit_x <= 0. || limit_y <= 0.) {
      return false;
   }
   rrui_patch_box_t *work = rrui_dup(boxes, sizeof(*boxes) * count);
   uint8_t *pending = calloc(count, sizeof(uint8_t));
   size_t *queue = malloc(sizeof(size_t) * count);
   if (!work || !pending || !queue) {
      free(work); free(pending); free(queue);
      return false;
   }
   size_t head = 0, tail = 0, queued = 0;
   bool valid = true;
   /* Chosen dominant direction remains stable throughout a drag. This
    * prevents alternating pushes and makes chained boxes move predictably. */
   bool horizontal = fabs(dx) >= fabs(dy);
   double sign = horizontal ? (dx < 0. ? -1. : 1.) : (dy < 0. ? -1. : 1.);
   for (size_t i = 0; i < count; i++) {
      if (work[i].hidden) {
         continue;
      }
      if (!isfinite(work[i].x) || !isfinite(work[i].y) || !isfinite(work[i].w) || !isfinite(work[i].h) || work[i].w <= 0. || work[i].h <= 0.) {
         valid = false;
         break;
      }
      if (work[i].selected) {
         work[i].x += dx;
         work[i].y += dy;
         queue[tail] = i;
         tail = (tail + 1) % count;
         queued++;
         pending[i] = 1;
      }
   }
   size_t steps = 0;
   while (valid && queued) {
      if (++steps > count * count) {
         valid = false;
         break;
      }
      size_t i = queue[head];
      head = (head + 1) % count;
      queued--;
      pending[i] = 0;
      const rrui_patch_box_t a = work[i];
      if (a.x < 0. || a.y < 0. || a.x + a.w > limit_x || a.y + a.h > limit_y) {
         valid = false;
         break;
      }
      for (size_t j = 0; j < count; j++) {
         rrui_patch_box_t *b = &work[j];
         if (i == j || b->hidden) {
            continue;
         }
         /* A selected group is rigid; selected-to-selected overlap is
          * preexisting geometry, not a reason to move either member. */
         if (a.selected && b->selected) {
            continue;
         }
         if (a.x >= b->x + b->w || a.x + a.w <= b->x || a.y >= b->y + b->h || a.y + a.h <= b->y) {
            continue;
         }
         if (b->selected) {
            valid = false;
            break;
         }
         /* Move every obstructing neighbor by the same incremental
          * displacement, preserving the space between consecutive blocks.
          * Never teleport a neighbor to the far side of the dragged one. */
         double coord = horizontal ? b->x + dx : b->y + dy;
         const double clear = horizontal ? (sign > 0. ? a.x + a.w + gap : a.x - b->w - gap) : (sign > 0. ? a.y + a.h + gap : a.y - b->h - gap);
         if (horizontal) {
            if (sign > 0.) {
               coord = fmax(coord, clear);
            } else {
               coord = fmin(coord, clear);
            }
            if (sign > 0. && coord <= b->x) {
               continue;
            }
            if (sign < 0. && coord >= b->x) {
               continue;
            }
            b->x = coord;
         } else {
            if (sign > 0.) {
               coord = fmax(coord, clear);
            } else {
               coord = fmin(coord, clear);
            }
            if (sign > 0. && coord <= b->y) {
               continue;
            }
            if (sign < 0. && coord >= b->y) {
               continue;
            }
            b->y = coord;
         }
         /* A node can be queued more than once as another branch of a
          * shove reaches it; keep queue bounded with a pending set. */
         if (!pending[j]) {
            if (queued >= count) {
               valid = false;
               break;
            }
            queue[tail] = j;
            tail = (tail + 1) % count;
            queued++;
            pending[j] = 1;
         }
      }
   }
   if (valid) {
      for (size_t i = 0; i < count; i++) {
         const rrui_patch_box_t *b = &work[i];
         if (!b->hidden && (b->x < 0. || b->y < 0. || b->x + b->w > limit_x || b->y + b->h > limit_y)) {
            valid = false;
            break;
         }
      }
   }
   if (valid) {
      memcpy(boxes, work, sizeof(*boxes) * count);
   }
   free(work);
   free(pending);
   free(queue);
   return valid;
}

struct rrui_patch_group {
   rrui_patch_box_t *origin, *current;
   uint32_t *owners;
   uint8_t *original_selection, *magnetic_held;
   size_t count, anchor;
   double press_x, press_y, anchor_x, anchor_y;
   double last_dx, last_dy, push_pressure, push_target_x, push_target_y;
   int glide_side;
   int64_t blocked_since_us, last_pointer_us;
   double last_pointer_x, last_pointer_y;
   bool moved, detached;
};
static double clampd(double v, double lo, double hi) {
   return fmin(fmax(v, lo), hi);
}
static bool overlap(const rrui_patch_box_t *a, const rrui_patch_box_t *b) {
   return a->x < b->x + b->w && a->x + a->w > b->x &&
          a->y < b->y + b->h && a->y + a->h > b->y;
}
rrui_patch_group_t *rrui_patch_group_begin(const rrui_patch_box_t *boxes,
                                            size_t count, size_t anchor,
                                            double px, double py) {
   if (!boxes || !count || count > 4096 || anchor >= count ||
       !boxes[anchor].selected || !isfinite(px) || !isfinite(py)) return NULL;
   rrui_patch_group_t *g = calloc(1, sizeof(rrui_patch_group_t));
   if (!g) return NULL;
   g->origin = rrui_dup(boxes, count * sizeof(*boxes));
   g->current = rrui_dup(boxes, count * sizeof(*boxes));
   if (!g->origin || !g->current) { rrui_patch_group_free(g); return NULL; }
   g->count = count;
   g->anchor = anchor;
   g->anchor_x = boxes[anchor].x;
   g->anchor_y = boxes[anchor].y;
   g->press_x = px;
   g->press_y = py;
   return g;
}
void rrui_patch_group_free(rrui_patch_group_t *g) {
   if (!g) return;
   free(g->origin);
   free(g->current);
   free(g->owners);
   free(g->original_selection);
   free(g->magnetic_held);
   free(g);
}
/* Separated rectangles have zero distance at contact. */
static double box_gap(const rrui_patch_box_t *a, const rrui_patch_box_t *b) {
   double dx = fmax(0., fmax(a->x - b->x - b->w, b->x - a->x - a->w));
   double dy = fmax(0., fmax(a->y - b->y - b->h, b->y - a->y - a->h));
   return hypot(dx, dy);
}
static void magnetic_capture(rrui_patch_group_t *g, double px, double zoom,
                             double dx, double dy) {
   if (!g->owners || g->detached || px <= 0.) return;
   double distance = px / fmax(.1, zoom);
   bool changed;
   do {
      changed = false;
      for (size_t i = 0; i < g->count; i++) {
         if (!g->origin[i].selected || g->origin[i].hidden || !g->owners[i]) continue;
         for (size_t j = 0; j < g->count; j++) {
            if (g->origin[j].selected || g->origin[j].hidden ||
                g->owners[i] != g->owners[j]) continue;
            if (box_gap(&g->current[i], &g->current[j]) > distance) continue;
            g->origin[j].selected = true;
            g->magnetic_held[j] = 1;
            /* Attachment is position-neutral: do not teleport the
             * newly joined box to the original drag offset. */
            g->origin[j].x = g->current[j].x - dx;
            g->origin[j].y = g->current[j].y - dy;
            changed = true;
         }
      }
   } while (changed);
}
bool rrui_patch_group_set_owners(rrui_patch_group_t *g,
                                 const uint32_t *owners, size_t count,
                                 double capture_px, double zoom) {
   if (!g || !owners || count != g->count ||
       !isfinite(capture_px) || capture_px < 0. ||
       !isfinite(zoom) || zoom <= 0.) return false;
   uint32_t *copy = rrui_dup(owners, count * sizeof(*owners));
   uint8_t *selected = calloc(count, 1);
   uint8_t *held = calloc(count, 1);
   if (!copy || !selected || !held) {
      free(copy); free(selected); free(held);
      return false;
   }
   free(g->owners); free(g->original_selection); free(g->magnetic_held);
   g->owners = copy;
   g->original_selection = selected;
   g->magnetic_held = held;
   g->detached = false;
   for (size_t i = 0; i < count; i++)
      selected[i] = g->origin[i].selected;
   magnetic_capture(g, capture_px, zoom, 0., 0.);
   return true;
}
size_t rrui_patch_group_count(const rrui_patch_group_t *g) {
   return g ? g->count : 0;
}
bool rrui_patch_group_moved(const rrui_patch_group_t *g) {
   return g && g->moved;
}
bool rrui_patch_group_position(const rrui_patch_group_t *g, size_t i,
                               double *x, double *y, bool *changed) {
   if (!g || i >= g->count) return false;
   if (x) *x = g->current[i].x;
   if (y) *y = g->current[i].y;
   if (changed) *changed =
      g->current[i].x != g->origin[i].x || g->current[i].y != g->origin[i].y;
   return true;
}
static bool clear_offset(const rrui_patch_group_t *g,double dx,double dy) {
   for (size_t i = 0; i < g->count; i++) {
      if (!g->origin[i].selected || g->origin[i].hidden) continue;
      rrui_patch_box_t a = g->origin[i];
      a.x += dx; a.y += dy;
      for (size_t j = 0; j < g->count; j++) {
         if (j == i || g->origin[j].selected || g->origin[j].hidden) continue;
         if (overlap(&a, &g->current[j]) &&
             !overlap(&g->current[i], &g->current[j])) return false;
      }
   }
   return true;
}
/* Find the first clear position beyond an obstacle in the travel direction.
 * The selected group remains rigid; neighbors never move. This differs from
 * merely allowing overlaps, which could save an unusable stacked layout. */
static bool jump_clear_offset(const rrui_patch_group_t *g,
                              double *dx, double *dy, double vx, double vy,
                              double minx, double miny, double maxx, double maxy) {
   if (fabs(vx) < .001 && fabs(vy) < .001) return false;
   const bool horizontal = fabs(vx) >= fabs(vy);
   const double sign = (horizontal ? vx : vy) >= 0. ? 1. : -1.;
   double x = *dx, y = *dy;
   for (size_t attempt = 0; attempt <= g->count; attempt++) {
      bool blocked = false;
      double next = horizontal ? x : y;
      for (size_t i = 0; i < g->count; i++) {
         if (!g->origin[i].selected || g->origin[i].hidden) continue;
         rrui_patch_box_t a = g->origin[i];
         a.x += x; a.y += y;
         for (size_t j = 0; j < g->count; j++) {
            if (g->origin[j].selected || g->origin[j].hidden ||
                !overlap(&a, &g->current[j])) continue;
            const rrui_patch_box_t b = g->current[j];
            const double clearance = horizontal ?
               (sign > 0. ? b.x + b.w - g->origin[i].x + 1. :
                             b.x - g->origin[i].w - g->origin[i].x - 1.) :
               (sign > 0. ? b.y + b.h - g->origin[i].y + 1. :
                             b.y - g->origin[i].h - g->origin[i].y - 1.);
            next = sign > 0. ? fmax(next, clearance) : fmin(next, clearance);
            blocked = true;
         }
      }
      if (!blocked) { *dx = x; *dy = y; return true; }
      if (horizontal) x = next; else y = next;
      if (x < minx || x > maxx || y < miny || y > maxy) return false;
   }
   return false;
}
bool rrui_patch_group_motion(rrui_patch_group_t *g, double px, double py,
                             bool disable_snap, int64_t now,
                             const rrui_patch_group_policy_t *p) {
   if (!g || !p || !isfinite(px) || !isfinite(py) ||
       !isfinite(p->limit_x) || !isfinite(p->limit_y) ||
       p->limit_x <= 0. || p->limit_y <= 0.) return false;
   if (!g->moved && hypot(px - g->press_x, py - g->press_y) <= 3.) return true;
   const double moved_px = hypot(px - g->last_pointer_x, py - g->last_pointer_y);
   const int64_t elapsed_us = now - g->last_pointer_us;
   const bool fast = g->last_pointer_us > 0 && elapsed_us > 0 && elapsed_us <= 150000 &&
      moved_px * fmax(.1, p->zoom) * 1000000. / elapsed_us >=
         (p->jump_speed_px_s > 0. ? p->jump_speed_px_s : 900.);
   g->last_pointer_us = now;
   g->last_pointer_x = px;
   g->last_pointer_y = py;
   double dx = px - g->press_x, dy = py - g->press_y;
   /* A long, fast pull tears only the anchor's layout bond. A slow
    * translation carries the entire connected island indefinitely. */
   bool bonded = false;
   if (g->magnetic_held) {
      for (size_t i = 0; i < g->count; i++) {
         bonded |= g->magnetic_held[i] == 1;
      }
   }
   if (p->dock_enabled && bonded && !g->detached &&
       hypot(dx, dy) * fmax(.1, p->zoom) >=
          (p->dock_release_px > 0. ? p->dock_release_px : 96.) &&
       g->last_pointer_us > 0 && elapsed_us > 0 && elapsed_us <= 150000 &&
       moved_px * fmax(.1, p->zoom) * 1000000. / elapsed_us >=
          (p->dock_release_speed_px_s > 0. ? p->dock_release_speed_px_s : 900.)) {
      g->detached = true;
      for (size_t i = 0; i < g->count; i++) {
         if (g->magnetic_held[i]) {
            g->origin[i].selected = false;
            /* The other blocks stay wherever the rigid island arrived;
             * they must not spring back during this gesture. */
            g->magnetic_held[i] = 2;
         }
      }
   }
   if (p->snap && !disable_snap && p->grid > 0. && isfinite(p->grid)) {
      dx = round((g->anchor_x + dx - p->snap_origin) / p->grid) * p->grid + p->snap_origin - g->anchor_x;
      const double y_grid = p->grid_y > 0. ? p->grid_y : p->grid;
      const double y_origin = p->grid_y > 0. ? p->snap_origin_y : p->snap_origin;
      dy = round((g->anchor_y + dy - y_origin) / y_grid) * y_grid + y_origin - g->anchor_y;
   }
   double minx = -DBL_MAX, miny = -DBL_MAX;
   double maxx = DBL_MAX, maxy = DBL_MAX;
   for (size_t i = 0; i < g->count; i++) {
      rrui_patch_box_t b = g->origin[i];
      if (!b.selected || b.hidden) continue;
      minx = fmax(minx, -b.x); miny = fmax(miny, -b.y);
      maxx = fmin(maxx, p->limit_x - b.x - b.w);
      maxy = fmin(maxy, p->limit_y - b.y - b.h);
   }
   if (minx > maxx || miny > maxy) return false;
   dx = clampd(dx, minx, maxx);
   dy = clampd(dy, miny, maxy);
   double step = (p->max_step_px > 0. ? p->max_step_px : 24.) /
                 fmax(.5, p->zoom > 0. ? p->zoom : 1.);
   double target_dx = dx, target_dy = dy;
   dx = g->last_dx + clampd(dx - g->last_dx, -step, step);
   dy = g->last_dy + clampd(dy - g->last_dy, -step, step);
   bool shoved = false;
   const bool jump = p->jump_over ||
      (p->obstacles == RRUI_PATCH_HYBRID && fast);
   /* A jump must cover the whole obstruction in one motion. The usual
    * step-limiter would otherwise stall at the near edge forever. */
   if (jump && !clear_offset(g, dx, dy)) {
      double jx = target_dx, jy = target_dy;
      if (jump_clear_offset(g, &jx, &jy,
                            target_dx - g->last_dx, target_dy - g->last_dy,
                            minx, miny, maxx, maxy)) {
         dx = jx; dy = jy;
      } else {
         /* An impossible jump must not accidentally shove or reposition
          * neighbors. Preserve the last valid selection position. */
         dx = g->last_dx; dy = g->last_dy;
      }
      g->push_pressure = 0.;
      g->blocked_since_us = 0;
   }
   if (!clear_offset(g, dx, dy)) {
      if (!g->blocked_since_us) g->blocked_since_us = now ? now : 1;
      double sx = dx - g->last_dx, sy = dy - g->last_dy;
      double tx = target_dx - g->push_target_x;
      double ty = target_dy - g->push_target_y;
      double forward = fmax(0., fabs(sx) >= fabs(sy) ?
         tx * sx / (fabs(sx) + .001) : ty * sy / (fabs(sy) + .001));
      g->push_target_x = target_dx;
      g->push_target_y = target_dy;
      if (p->obstacles != RRUI_PATCH_AVOID) g->push_pressure += fmin(8., forward);
      bool push = (p->obstacles == RRUI_PATCH_SHOVE && g->push_pressure >= 12.) ||
         (p->obstacles == RRUI_PATCH_HYBRID &&
          g->push_pressure >= (p->push_threshold > 0. ? p->push_threshold : 28.) &&
          now - g->blocked_since_us >= (p->hybrid_delay_us > 0 ? p->hybrid_delay_us : 500000));
      if (push) {
         rrui_patch_box_t *work = rrui_dup(g->current, g->count * sizeof(*work));
         shoved = work && rrui_patch_shove(work, g->count, dx - g->last_dx,
                                   dy - g->last_dy, 0., p->limit_x, p->limit_y);
         if (shoved) {
            for (size_t i = 0; i < g->count; i++) {
               if (!g->origin[i].selected) g->current[i] = work[i];
            }
         } else {
            dx = g->last_dx; dy = g->last_dy;
         }
         free(work);
      } else if (fabs(sx) > .5 && clear_offset(g, dx, g->last_dy)) {
         dy = g->last_dy;
      } else if (fabs(sy) > .5 &&
                 (!g->glide_side || sy * g->glide_side >= 0.) &&
                 clear_offset(g, g->last_dx, dy)) {
         dx = g->last_dx;
      } else {
         int side = g->glide_side;
         if (!side) side = g->glide_side = target_dy < g->last_dy ? -1 : 1;
         double nudge = fmin(step, fmax(8., fabs(sx) + fabs(sy)));
         if (clear_offset(g, g->last_dx, g->last_dy + side * nudge)) {
            dx = g->last_dx; dy = g->last_dy + side * nudge;
         } else if (clear_offset(g, g->last_dx + side * nudge, g->last_dy)) {
            dx = g->last_dx + side * nudge; dy = g->last_dy;
         } else if (clear_offset(g, g->last_dx, g->last_dy - side * nudge)) {
            dx = g->last_dx; dy = g->last_dy - side * nudge; g->glide_side = -side;
         } else {
            dx = g->last_dx; dy = g->last_dy;
         }
      }
   } else {
      g->push_pressure = 0.;
      g->blocked_since_us = 0;
      g->push_target_x = target_dx;
      g->push_target_y = target_dy;
      if (fabs(target_dx - dx) < step && fabs(target_dy - dy) < step)
         g->glide_side = 0;
   }
   /* A glide nudge may propose a point outside the workspace. Clamp
    * before collision testing so clamping cannot introduce an overlap
    * that the unclamped candidate never encountered. */
   dx = clampd(dx, minx, maxx);
   dy = clampd(dy, miny, maxy);
   if (!shoved && !clear_offset(g, dx, dy)) {
      dx = clampd(g->last_dx, minx, maxx);
      dy = clampd(g->last_dy, miny, maxy);
   }
   g->last_dx = dx; g->last_dy = dy;
   for (size_t i = 0; i < g->count; i++) {
      if (!g->origin[i].selected) continue;
      g->current[i].x = g->origin[i].x + dx;
      g->current[i].y = g->origin[i].y + dy;
   }
   /* Attach nearby owned blocks after a valid move. This is a layout
    * constraint only; it never creates or deletes a graph connection. */
   if (p->dock_enabled && g->owners && !g->detached) {
      magnetic_capture(g, p->dock_capture_px > 0. ? p->dock_capture_px : 18.,
                       p->zoom, dx, dy);
   }
   /* Restore displaced neighbors when the drag clears their original home. */
   for (size_t i = 0; i < g->count; i++) {
      if (g->origin[i].selected || (g->magnetic_held && g->magnetic_held[i] == 2) ||
          g->origin[i].hidden ||
          (g->current[i].x == g->origin[i].x &&
           g->current[i].y == g->origin[i].y)) continue;
      rrui_patch_box_t candidate = g->origin[i];
      bool clear = true;
      for (size_t j = 0; j < g->count; j++) {
         if (i != j && !g->current[j].hidden &&
             overlap(&candidate, &g->current[j])) { clear = false; break; }
      }
      if (clear) g->current[i] = g->origin[i];
   }
   g->moved = true;
   return true;
}
