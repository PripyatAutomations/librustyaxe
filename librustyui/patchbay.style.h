/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_STYLE_H
#define RRUI_PATCHBAY_STYLE_H
/* Shared, toolkit-neutral Hybrid patchbay visual language.
 * Shape means component kind; direction sets the I/O strip; signal type
 * determines the pin/chevron background AND cable color. */
#include <stdbool.h>
#include <math.h>
typedef struct { double r,g,b; } rrui_patch_rgb_t;
typedef enum {
   RRUI_PATCH_AUDIO_L, RRUI_PATCH_AUDIO_R, RRUI_PATCH_PTT,
   RRUI_PATCH_COS, RRUI_PATCH_NUMBER, RRUI_PATCH_IQ,
   RRUI_PATCH_BYPASS, RRUI_PATCH_DISABLED
} rrui_patch_signal_t;
static inline rrui_patch_rgb_t rrui_patch_signal_rgb(rrui_patch_signal_t type) {
   switch(type) {
      case RRUI_PATCH_AUDIO_L: return (rrui_patch_rgb_t){.34,.78,.93};
      case RRUI_PATCH_AUDIO_R: return (rrui_patch_rgb_t){.73,.48,1.};
      case RRUI_PATCH_PTT: return (rrui_patch_rgb_t){.96,.20,.20};
      case RRUI_PATCH_COS: return (rrui_patch_rgb_t){1.,.87,.13};
      case RRUI_PATCH_NUMBER: return (rrui_patch_rgb_t){.29,.84,.46};
      case RRUI_PATCH_IQ: return (rrui_patch_rgb_t){.80,.52,.98};
      case RRUI_PATCH_BYPASS: return (rrui_patch_rgb_t){.96,.65,.27};
      default: return (rrui_patch_rgb_t){.43,.45,.48};
   }
}
static inline rrui_patch_rgb_t rrui_patch_direction_rgb(bool output) {
   return output?(rrui_patch_rgb_t){.13,.31,.66}:
                 (rrui_patch_rgb_t){.08,.39,.35};
}

/* Toolkit-neutral bounds; clip to the actual component silhouette in a
 * renderer. A GTK, curses, web or other backend can share these dimensions. */
typedef struct { double x,y,w,h; } rrui_patch_rect_t;
static inline rrui_patch_rect_t rrui_patch_io_band(
   double x,double y,double width,double height,bool output)
{
   if(!isfinite(width)||width<0.)width=0.;
   if(!isfinite(height)||height<0.)height=0.;
   double half=width*.5;
   return (rrui_patch_rect_t){
      x+(output?half:0.), y+height*.52, half, height*.48
   };
}
/* Uniform port tabs: label text may be measured with Pango, Cairo, DOM,
 * or terminal backends; all placement remains renderer-independent. */
typedef struct {
   rrui_patch_rect_t bounds;
   rrui_patch_rgb_t signal_color,direction_color;
   double label_x,label_y,chevron_x,chevron_y,label_width;
   bool output;
} rrui_patch_port_layout_t;
static inline rrui_patch_port_layout_t rrui_patch_port_layout(
   double socket_x,double socket_y,double label_advance,
   rrui_patch_signal_t signal,bool output)
{
   if(!isfinite(label_advance)||label_advance<0.)label_advance=0.;
   double width=fmax(43.,fmin(78.,label_advance+29.));
   double height=19.;
   double x=socket_x+(output?-width+3.:-3.);
   double y=socket_y-height*.5;
   return (rrui_patch_port_layout_t){
      .bounds={x,y,width,height},
      .signal_color=rrui_patch_signal_rgb(signal),
      .direction_color=rrui_patch_direction_rgb(output),
      .label_x=output?x+4.:x+20.,
      .label_y=y+3.,
      .chevron_x=output?x+width-20.:x+3.,
      .chevron_y=y+13.,
      .label_width=width-26.,
      .output=output
   };
}
/* The wire joins the exact socket center, without visual-only offsets. */
static inline void rrui_patch_wire_mate(
   double node_x,double node_y,double port_x,double port_y,
   double *wire_x,double *wire_y)
{
   if(wire_x)*wire_x=node_x+port_x;
   if(wire_y)*wire_y=node_y+port_y;
}
/* Geometry shared by drawing and cable hit-testing. */
static inline void rrui_patch_wire_bezier(
   double x0,double y0,double x1,double y1,double sag,
   double *cx,double *cy0,double *cy1)
{
   if(!isfinite(sag)||sag<0.)sag=0.;
   if(sag>240.)sag=240.;
   if(cx)*cx=(x0+x1)*.5;
   if(cy0)*cy0=y0+sag;
   if(cy1)*cy1=y1+sag;
}
/* Three rightward cable chevrons. Output direction is +1; inputs can
 * mirror them with -1. Return a V-shaped polyline per index (0..2).
 * This is presentation geometry only, never a connection offset. */
static inline void rrui_patch_chevron_points(
   double x,double y,int direction,unsigned index,double points[6])
{
   double dir=direction<0?-1.:1.;
   double tip=x-dir*(3.+index*5.);
   double tail=tip-dir*4.;
   points[0]=tail;points[1]=y-3.;
   points[2]=tip;points[3]=y;
   points[4]=tail;points[5]=y+3.;
}
/* Input chevrons point toward the block's center (rightwards on its left
 * edge), while output chevrons point outwards (rightwards on right edge).
 * Pin/cable geometry is kept by the graph renderer, not inferred here. */
#define RRUI_PATCH_CHEVRONS "»»»"
#endif
