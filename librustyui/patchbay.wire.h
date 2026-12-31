/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared graph-space cable geometry for GTK and non-GTK patchbay hosts.
 * Draw and hit testing must use the same control points and lead lengths. */
#ifndef RRUI_PATCHBAY_WIRE_H
#define RRUI_PATCHBAY_WIRE_H
#include <math.h>
#include <stddef.h>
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
#define RRUI_WIRE_MAX_POINTS 128
typedef struct { rrui_wire_point_t p[RRUI_WIRE_MAX_POINTS]; unsigned count; } rrui_wire_route_t;
typedef enum { RRUI_WIRE_EAST, RRUI_WIRE_SOUTH, RRUI_WIRE_WEST, RRUI_WIRE_NORTH } rrui_wire_direction_t;
static inline rrui_wire_route_t rrui_wire_route(rrui_wire_style_t style,
    double x0, double y0, double x1, double y1, int sd, int td,
    double bottom, double lane) {
   rrui_wire_route_t r = {0};
   const double gap = (x1 - x0) * sd;
   const int opposed = sd == -td && gap >= 0.;
   /* Closely spaced, facing sockets have no room for the regular
    * orthogonal stems. Use the compact cubic bridge instead of routing
    * a cable all the way below both blocks and back up. */
   if (style == RRUI_WIRE_CURVED || (opposed && gap < 28.) ||
       (style == RRUI_WIRE_AUTO && opposed && gap > 220.))
      return r;
   const int facing = opposed && gap >= 28.;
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
/* Orthogonal clearance test. Rectangles are already expanded by the
 * caller to allow for stroke width and rounded corners. Touching a
 * clearance boundary is legal. */
typedef struct { double left, top, right, bottom; } rrui_wire_obstacle_t;
static inline int rrui_wire_segment_clear(rrui_wire_point_t a, rrui_wire_point_t b,
    const rrui_wire_obstacle_t *boxes, unsigned count) {
   for (unsigned i = 0; i < count; i++) {
      const rrui_wire_obstacle_t *o = &boxes[i];
      if (a.x == b.x) {
         if (a.x > o->left && a.x < o->right &&
             fmax(a.y,b.y) > o->top && fmin(a.y,b.y) < o->bottom)
            return 0;
      } else if (a.y == b.y) {
         if (a.y > o->top && a.y < o->bottom &&
             fmax(a.x,b.x) > o->left && fmin(a.x,b.x) < o->right)
            return 0;
      } else {
         return 0;
      }
   }
   return 1;
}
static inline int rrui_wire_route_clear(const rrui_wire_route_t *r,
    const rrui_wire_obstacle_t *boxes, unsigned count) {
   for (unsigned i = 1; i < r->count; i++) {
      if (!rrui_wire_segment_clear(r->p[i-1],r->p[i],boxes,count))
         return 0;
   }
   return r->count > 1;
}
/* Test the ordinary curve as a polyline against expanded rectangles.
 * This is deliberately conservative near corners. */
static inline int rrui_wire_curve_clear(double x0,double y0,double x1,double y1,
    double sag,const rrui_wire_obstacle_t *boxes,unsigned count) {
   double px=x0,py=y0;
   for (unsigned i=1;i<=32;i++) {
      double x,y;
      rr_patchbay_wire_point(x0,y0,x1,y1,sag,i/32.,&x,&y);
      for (unsigned j=0;j<count;j++) {
         const rrui_wire_obstacle_t *o=&boxes[j];
         if (fmax(px,x)>o->left && fmin(px,x)<o->right &&
             fmax(py,y)>o->top && fmin(py,y)<o->bottom)
            return 0;
      }
      px=x;py=y;
   }
   return 1;
}
/* Coordinate-compressed orthogonal A*. The caller supplies expanded
 * obstacles, outward terminal directions and a finite search budget.
 * Returns an empty route on failure; never changes signal topology.
 * min_x/min_y bound the drawable canvas; use negative values for a
 * schematic sheet with an arbitrary coordinate origin. */
rrui_wire_route_t rrui_wire_maze(rrui_wire_point_t start, rrui_wire_direction_t source,
    rrui_wire_point_t end, rrui_wire_direction_t target,
    const rrui_wire_obstacle_t *boxes, unsigned count,
    double lead, double bend_cost, double min_x, double min_y,
    unsigned budget);
/* Manhattan length of an orthogonal route in graph coordinates. */
static inline double rrui_wire_route_length(const rrui_wire_route_t *r) {
   if (!r || r->count < 2) return HUGE_VAL;
   double length=0.;
   for (unsigned i=1;i<r->count;i++)
      length += hypot(r->p[i].x-r->p[i-1].x,
                      r->p[i].y-r->p[i-1].y);
   return length;
}
/* Bounded corridor search: consider upper/lower obstacle boundaries
 * and endpoint-facing vertical lanes. Pick the shortest clear route.
 * No graph edits, heap allocation or routing state are needed. */
static inline rrui_wire_route_t rrui_wire_avoid(rrui_wire_route_t initial,
    double x0,double y0,double x1,double y1,int sd,int td,double lane,
    const rrui_wire_obstacle_t *boxes,unsigned count) {
   /* The initial orthogonal route often takes the full bottom-of-block
    * detour. Keep it as a candidate, but do not accept it merely because it
    * is clear: a much shorter upper/inner aisle may also be available. */
   rrui_wire_route_t best={0};
   double cost=HUGE_VAL;
   if (rrui_wire_route_clear(&initial,boxes,count)) {
      best=initial;
      cost=rrui_wire_route_length(&initial);
   }
   double lead=12.+fabs(lane);
   double a=x0+sd*lead,b=x1+td*lead;
   for (unsigned k=0;k<2*count+2;k++) {
      double y;
      if (k==0) y=fmin(y0,y1)-lead;
      else if (k==1) y=fmax(y0,y1)+lead;
      else {
         const rrui_wire_obstacle_t *o=&boxes[(k-2)/2];
         y=(k%2)?o->bottom+lead:o->top-lead;
      }
      if (y<0.) continue;
      rrui_wire_route_t candidate={.p={{x0,y0},{a,y0},{a,y},{b,y},{b,y1},{x1,y1}},.count=6};
      if (!rrui_wire_route_clear(&candidate,boxes,count)) continue;
      double length=2.*lead+fabs(y-y0)+fabs(b-a)+fabs(y-y1);
      if (length<cost) {
         best=candidate;
         cost=length;
      }
   }
   if (best.count) return best;
   return initial;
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
