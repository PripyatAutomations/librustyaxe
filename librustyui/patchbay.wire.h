/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared graph-space cable geometry for GTK and non-GTK patchbay hosts.
 * Draw and hit testing must use the same control points and lead lengths. */
#ifndef RRUI_PATCHBAY_WIRE_H
#define RRUI_PATCHBAY_WIRE_H
#include <math.h>
#include <librustyui/patchbay.style.h>
static inline void rr_patchbay_wire_controls(double x0, double y0, double x1, double y1, double sag,
                                              double *cx, double *cy0, double *cy1) {
   rrui_patch_wire_bezier(x0, y0, x1, y1, sag, cx, cy0, cy1);
}
static inline double rr_patchbay_wire_lead(double x0, double x1) {
   return fmin(14., fabs(x1 - x0) * .20);
}
static inline void rr_patchbay_wire_stem_controls(double x0, double y0, double x1, double y1, double sag,
                                                   double *start, double *end, double *cx, double *cy0, double *cy1) {
   const double lead = rr_patchbay_wire_lead(x0, x1);
   *start = x0 + lead;
   *end = x1 - lead;
   rr_patchbay_wire_controls(*start, y0, *end, y1, sag, cx, cy0, cy1);
}
static inline void rr_patchbay_wire_point(double x0, double y0, double x1, double y1, double sag,
                                           double t, double *x, double *y) {
   double start, end, cx, cy0, cy1;
   rr_patchbay_wire_stem_controls(x0, y0, x1, y1, sag, &start, &end, &cx, &cy0, &cy1);
   t = fmax(0., fmin(1., t));
   if (t < .125) {
      *x = x0 + (start - x0) * t / .125;
      *y = y0;
      return;
   }
   if (t > .875) {
      *x = end + (x1 - end) * (t - .875) / .125;
      *y = y1;
      return;
   }
   t = (t - .125) / .75;
   const double u = 1. - t;
   *x = u * u * u * start + 3. * u * u * t * cx + 3. * u * t * t * cx + t * t * t * end;
   *y = u * u * u * y0 + 3. * u * u * t * cy0 + 3. * u * t * t * cy1 + t * t * t * y1;
}
/* View preference, not graph topology. Coordinates are in canvas units. */
typedef enum {
   RRUI_WIRE_AUTO, RRUI_WIRE_CURVED, RRUI_WIRE_ROUTED
} rrui_wire_style_t;
typedef struct { double x, y; } rrui_wire_point_t;
typedef struct { rrui_wire_point_t p[6]; unsigned count; } rrui_wire_route_t;
static inline rrui_wire_route_t rrui_wire_route(rrui_wire_style_t style,
    double x0, double y0, double x1, double y1, int sd, int td,
    double bottom, double lane) {
   rrui_wire_route_t r = {0};
   const double gap = (x1 - x0) * sd;
   const int facing = sd == -td && gap >= 28.;
   if (style == RRUI_WIRE_CURVED ||
       (style == RRUI_WIRE_AUTO && facing && gap > 220.))
      return r;
   r.p[r.count++] = (rrui_wire_point_t){x0,y0};
   if (facing) {
      double mid = x0 + sd * fmax(12., fmin(gap - 12., gap * .5 + lane));
      r.p[r.count++] = (rrui_wire_point_t){mid,y0};
      r.p[r.count++] = (rrui_wire_point_t){mid,y1};
   } else {
      double lead = 18. + fabs(lane);
      double a = x0 + sd * lead, b = x1 + td * lead;
      double low = fmax(bottom, fmax(y0,y1)) + lead;
      r.p[r.count++] = (rrui_wire_point_t){a,y0};
      r.p[r.count++] = (rrui_wire_point_t){a,low};
      r.p[r.count++] = (rrui_wire_point_t){b,low};
      r.p[r.count++] = (rrui_wire_point_t){b,y1};
   }
   r.p[r.count++] = (rrui_wire_point_t){x1,y1};
   return r;
}
static inline double rrui_wire_route_distance(const rrui_wire_route_t *r, double x, double y) {
   double best = HUGE_VAL;
   for (unsigned i = 1; i < r->count; i++) {
      double ax = r->p[i-1].x, ay = r->p[i-1].y;
      double dx = r->p[i].x - ax, dy = r->p[i].y - ay;
      double n = dx*dx + dy*dy;
      double t = n > 0. ? fmax(0., fmin(1., ((x-ax)*dx+(y-ay)*dy)/n)) : 0.;
      best = fmin(best, hypot(x-ax-t*dx,y-ay-t*dy));
   }
   return best;
}
#endif
