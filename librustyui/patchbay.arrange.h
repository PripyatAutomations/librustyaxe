/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_ARRANGE_H
#define RRUI_PATCHBAY_ARRANGE_H
#include <stdbool.h>
#include <stddef.h>
#include <math.h>

/* Toolkit-neutral layout; only positions change. Caller persists/redraws.
 * Supply the visible selected blocks in any order. */
typedef struct {
   double x, y, width, height;
} rrui_patch_arrange_box_t;
typedef enum {
   RRUI_PATCH_ALIGN_LEFT, RRUI_PATCH_ALIGN_RIGHT,
   RRUI_PATCH_ALIGN_TOP, RRUI_PATCH_ALIGN_BOTTOM,
   RRUI_PATCH_ALIGN_HCENTER, RRUI_PATCH_ALIGN_VCENTER,
   RRUI_PATCH_DISTRIBUTE_HORIZONTAL, RRUI_PATCH_DISTRIBUTE_VERTICAL,
   RRUI_PATCH_PACK_HORIZONTAL, RRUI_PATCH_PACK_VERTICAL
} rrui_patch_arrange_action_t;
static inline bool rrui_patch_arrange(rrui_patch_arrange_box_t *b, size_t n,
                                      rrui_patch_arrange_action_t action, double gap) {
   if (!b || n < 2 || !isfinite(gap) || gap < 0) return false;
   double left=INFINITY, top=INFINITY, right=-INFINITY, bottom=-INFINITY;
   for (size_t i=0; i<n; ++i) {
      if (!isfinite(b[i].x) || !isfinite(b[i].y) ||
          !isfinite(b[i].width) || !isfinite(b[i].height) ||
          b[i].width <= 0 || b[i].height <= 0) return false;
      if (b[i].x < left) left=b[i].x;
      if (b[i].y < top) top=b[i].y;
      if (b[i].x+b[i].width > right) right=b[i].x+b[i].width;
      if (b[i].y+b[i].height > bottom) bottom=b[i].y+b[i].height;
   }
   if (action <= RRUI_PATCH_ALIGN_VCENTER) {
      for (size_t i=0; i<n; ++i) {
         switch (action) {
            case RRUI_PATCH_ALIGN_LEFT: b[i].x=left; break;
            case RRUI_PATCH_ALIGN_RIGHT: b[i].x=right-b[i].width; break;
            case RRUI_PATCH_ALIGN_TOP: b[i].y=top; break;
            case RRUI_PATCH_ALIGN_BOTTOM: b[i].y=bottom-b[i].height; break;
            case RRUI_PATCH_ALIGN_HCENTER: b[i].x=(left+right-b[i].width)*.5; break;
            case RRUI_PATCH_ALIGN_VCENTER: b[i].y=(top+bottom-b[i].height)*.5; break;
            default: break;
         }
      }
      return true;
   }
   const bool horizontal=action==RRUI_PATCH_DISTRIBUTE_HORIZONTAL || action==RRUI_PATCH_PACK_HORIZONTAL;
   const bool pack=action==RRUI_PATCH_PACK_HORIZONTAL || action==RRUI_PATCH_PACK_VERTICAL;
   /* Insertion-sort indexes, leaving caller's order undisturbed. */
   size_t order[n];
   for (size_t i=0; i<n; ++i) {
      size_t j=i;
      const double key=horizontal ? b[i].x : b[i].y;
      while (j && (horizontal ? b[order[j-1]].x : b[order[j-1]].y)>key) {
         order[j]=order[j-1]; --j;
      }
      order[j]=i;
   }
   double total=0;
   for (size_t i=0; i<n; ++i)
      total+=horizontal ? b[i].width : b[i].height;
   const double extent=horizontal ? right-left : bottom-top;
   const double spacing=pack ? gap : (extent-total)/(double)(n-1);
   double at=horizontal ? left : top;
   for (size_t i=0; i<n; ++i) {
      rrui_patch_arrange_box_t *box=&b[order[i]];
      if (horizontal) { box->x=at; at+=box->width+spacing; }
      else { box->y=at; at+=box->height+spacing; }
   }
   return true;
}
#endif
