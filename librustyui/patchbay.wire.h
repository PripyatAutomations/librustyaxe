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
#endif
