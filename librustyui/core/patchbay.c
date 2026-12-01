/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.h>
#include <math.h>
#include <string.h>
static double bounded(double value,double fallback) {
   return isfinite(value)?value:fallback;
}
void rrui_patch_view_init(rrui_patch_view_t *view) {
   if(!view) { return; }
   *view=(rrui_patch_view_t){.zoom=1.,.grid=16.,.snap=true};
}
void rrui_patch_view_clamp(rrui_patch_view_t *view) {
   if(!view) { return; }
   view->zoom=fmax(.1,fmin(6.,bounded(view->zoom,1.)));
   view->x=fmax(0.,fmin(bounded(view->x,0.),
      fmax(0.,view->width*view->zoom-view->viewport_width)));
   view->y=fmax(0.,fmin(bounded(view->y,0.),
      fmax(0.,view->height*view->zoom-view->viewport_height)));
}
void rrui_patch_view_resize(rrui_patch_view_t *view,double cw,double ch,
                            double vw,double vh) {
   if(!view) { return; }
   view->width=fmax(0.,bounded(cw,0.));
   view->height=fmax(0.,bounded(ch,0.));
   view->viewport_width=fmax(0.,bounded(vw,0.));
   view->viewport_height=fmax(0.,bounded(vh,0.));
   rrui_patch_view_clamp(view);
}
void rrui_patch_to_graph(const rrui_patch_view_t *view,double sx,double sy,
                          double *gx,double *gy) {
   if(!view) { return; }
   double z=fmax(.1,view->zoom);
   if(gx) { *gx=(sx+view->x)/z; }
   if(gy) { *gy=(sy+view->y)/z; }
}
void rrui_patch_to_screen(const rrui_patch_view_t *view,double gx,double gy,
                           double *sx,double *sy) {
   if(!view) { return; }
   if(sx) { *sx=gx*view->zoom-view->x; }
   if(sy) { *sy=gy*view->zoom-view->y; }
}
void rrui_patch_zoom_at(rrui_patch_view_t *view,double factor,double sx,double sy) {
   if(!view || !isfinite(factor) || factor<=0.) { return; }
   double gx,gy;
   rrui_patch_to_graph(view,sx,sy,&gx,&gy);
   view->zoom=fmax(.1,fmin(6.,view->zoom*factor));
   view->x=gx*view->zoom-sx;
   view->y=gy*view->zoom-sy;
   rrui_patch_view_clamp(view);
}
void rrui_patch_scroll(rrui_patch_view_t *view,double dx,double dy) {
   if(!view) { return; }
   view->x+=bounded(dx,0.);
   view->y+=bounded(dy,0.);
   rrui_patch_view_clamp(view);
}
double rrui_patch_snap(const rrui_patch_view_t *view,double coordinate) {
   if(!view || !view->snap || !isfinite(coordinate) ||
      !isfinite(view->grid) || view->grid<=0.) { return coordinate; }
   return round(coordinate/view->grid)*view->grid;
}
void rrui_patch_selection_clear(rrui_patch_selection_t *selection) {
   if(selection) { selection->count=0; }
}
bool rrui_patch_selection_has(const rrui_patch_selection_t *selection,const char *id) {
   if(!selection || !id || !*id) { return false; }
   for(size_t i=0;i<selection->count;i++) {
      if(!strcmp(selection->ids[i],id)) { return true; }
   }
   return false;
}
bool rrui_patch_selection_set(rrui_patch_selection_t *selection,const char *id,
                              bool selected) {
   if(!selection || !id || !*id || strlen(id)>=sizeof(selection->ids[0])) {
      return false;
   }
   for(size_t i=0;i<selection->count;i++) {
      if(!strcmp(selection->ids[i],id)) {
         if(!selected) {
            for(size_t j=i+1;j<selection->count;j++) {
               memcpy(selection->ids[j-1],selection->ids[j],
                      sizeof(selection->ids[0]));
            }
            selection->count--;
         }
         return true;
      }
   }
   if(!selected) { return true; }
   if(selection->count>=sizeof(selection->ids)/sizeof(selection->ids[0])) {
      return false;
   }
   strcpy(selection->ids[selection->count++],id);
   return true;
}
void rrui_patch_pointer_down(rrui_patch_drag_t *drag,const rrui_patch_view_t *view,
                              unsigned button,bool alt,bool shift,
                              rrui_patch_target_t target,double sx,double sy) {
   (void)shift;
   if(!drag || !view || !isfinite(sx) || !isfinite(sy)) { return; }
   *drag=(rrui_patch_drag_t){.button=button,.start_x=sx,.start_y=sy,
      .last_x=sx,.last_y=sy,.origin_x=view->x,.origin_y=view->y};
   if(button==2 || (button==1 && (alt || target==RRUI_PATCH_EMPTY))) {
      drag->action=RRUI_PATCH_PAN;
   } else if(button==1 && target==RRUI_PATCH_BLOCK) {
      drag->action=RRUI_PATCH_MOVE;
   } else if(button==1 && target==RRUI_PATCH_PORT) {
      drag->action=RRUI_PATCH_WIRE;
   }
}
bool rrui_patch_pointer_move(rrui_patch_drag_t *drag,rrui_patch_view_t *view,
                              double sx,double sy,double *dx,double *dy) {
   if(!drag || !view || drag->action==RRUI_PATCH_IDLE ||
      !isfinite(sx) || !isfinite(sy)) { return false; }
   if(dx) { *dx=(sx-drag->last_x)/view->zoom; }
   if(dy) { *dy=(sy-drag->last_y)/view->zoom; }
   drag->last_x=sx;
   drag->last_y=sy;
   if(drag->action==RRUI_PATCH_PAN) {
      view->x=drag->origin_x+drag->start_x-sx;
      view->y=drag->origin_y+drag->start_y-sy;
      rrui_patch_view_clamp(view);
   }
   return true;
}
bool rrui_patch_pointer_up(rrui_patch_drag_t *drag,unsigned button) {
   if(!drag || drag->action==RRUI_PATCH_IDLE || drag->button!=button) {
      return false;
   }
   rrui_patch_cancel(drag);
   return true;
}
void rrui_patch_cancel(rrui_patch_drag_t *drag) {
   if(drag) { memset(drag,0,sizeof(*drag)); }
}
