/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.schematic.h>
#include <glib.h>
#include <pango/pangocairo.h>
#include <math.h>
#include <string.h>

static double schematic_text_scale = 1.;
void rrui_gtk_schematic_set_text_scale(double scale) {
   if (isfinite(scale)) {
      schematic_text_scale = CLAMP(round(scale * 20.) / 20., .75, 1.5);
   }
}
double rrui_gtk_schematic_text_scale(void) {
   return schematic_text_scale;
}
static PangoFontDescription *schematic_scaled_font(const char *name) {
   PangoFontDescription *font = pango_font_description_from_string(name);
   const int old_size = pango_font_description_get_size(font);
   if (old_size > 0) {
      pango_font_description_set_size(font,
         (int)round(old_size * schematic_text_scale));
   }
   return font;
}


bool rrui_schematic_terminal(const rrui_schematic_node_t *n,unsigned id,
    rrui_wire_point_t *point,rrui_wire_direction_t *direction) {
   if (!n || !point || !direction || !n->sockets || !id ||
       !(n->bounds.w>0.) || !(n->bounds.h>0.)) {
      return false;
   }
   for (size_t i=0;i<n->socket_count;i++) {
      const rrui_schematic_socket_t *s=&n->sockets[i];
      if (s->socket_id!=id) continue;
      size_t ordinal=0,count=0;
      for (size_t j=0;j<n->socket_count;j++) {
         if (n->sockets[j].direction==s->direction) {
            count++;
            if (j<i) ordinal++;
         }
      }
      rrui_schematic_pin_t anchor;
      if (!rrui_schematic_pin_resolve(n->spec,id,s->direction,ordinal,count,&anchor)) {
         return false;
      }
      if ((unsigned)anchor.side>3 || !isfinite(anchor.offset)) return false;
      rrui_pin_t pin={.side=anchor.side,.offset=anchor.offset};
      double x,y;
      if (!rrui_shape_pin_position(RRUI_SHAPE_RECT,n->bounds,&pin,&x,&y)) {
         return false;
      }
      double u=(x-n->bounds.x)/n->bounds.w, v=(y-n->bounds.y)/n->bounds.h;
      static const rrui_wire_direction_t dirs[]={RRUI_WIRE_WEST,RRUI_WIRE_EAST,RRUI_WIRE_NORTH,RRUI_WIRE_SOUTH};
      rrui_wire_direction_t d=dirs[anchor.side];
      for (unsigned turn=0;turn<(n->quarter_turns%4);turn++) {
         double next=1.-v;
         v=u;
         u=next;
         d=(d+1)%4;
      }
      point->x=n->bounds.x+u*n->bounds.w;
      point->y=n->bounds.y+v*n->bounds.h;
      *direction=d;
      return true;
   }
   return false;
}
static void schematic_path(const rrui_path_command_t *p,void *user) {
   cairo_t *cr=user;
   switch (p->kind) {
      case RRUI_PATH_MOVE: cairo_move_to(cr,p->x1,p->y1); break;
      case RRUI_PATH_LINE: cairo_line_to(cr,p->x1,p->y1); break;
      case RRUI_PATH_CUBIC: cairo_curve_to(cr,p->x1,p->y1,p->x2,p->y2,p->x3,p->y3); break;
      case RRUI_PATH_ARC:
         /* Cairo joins an arc to the current path point unless we begin
          * a new subpath. That implicit join drew stray diagonal strokes
          * (\\ and /) across schematic symbol connectors. */
         cairo_new_sub_path(cr);
         cairo_save(cr);
         cairo_translate(cr,p->x1,p->y1);
         cairo_scale(cr,p->x2,p->y2);
         cairo_arc(cr,0.,0.,1.,p->x3,p->y3);
         cairo_restore(cr);
         break;
      case RRUI_PATH_CLOSE: cairo_close_path(cr); break;
   }
}
static void text_at(cairo_t *cr,const char *text,double x,double y,bool center) {
   PangoLayout *l=pango_cairo_create_layout(cr);
   PangoFontDescription *font=schematic_scaled_font("Sans 9");
   pango_layout_set_font_description(l,font);
   pango_layout_set_text(l,text?text:"",-1);
   int w,h;
   pango_layout_get_pixel_size(l,&w,&h);
   cairo_move_to(cr,x-(center?w*.5:0.),y-h*.5);
   pango_cairo_show_layout(cr,l);
   pango_font_description_free(font);
   g_object_unref(l);
}
/* Stop the lead at the actual symbol outline, not an imaginary rectangle.
 * The path is rebuilt in an isolated Cairo context so stroke sampling
 * cannot consume the renderer's current path. */
static double terminal_length(const rrui_schematic_node_t *node,rrui_shape_bounds_t body,
    rrui_wire_point_t p,rrui_wire_direction_t d) {
   cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_ALPHA,NULL);
   cairo_t *cr=cairo_create(surface);
   cairo_new_path(cr);
   cairo_save(cr);
   if (node->quarter_turns%4) {
      rrui_shape_bounds_t bounds=node->bounds;
      cairo_translate(cr,bounds.x+bounds.w*.5,bounds.y+bounds.h*.5);
      cairo_scale(cr,bounds.w,bounds.h);
      cairo_rotate(cr,(node->quarter_turns%4)*G_PI/2.);
      cairo_scale(cr,1./bounds.w,1./bounds.h);
      cairo_translate(cr,-bounds.x-bounds.w*.5,-bounds.y-bounds.h*.5);
   }
   if (!rrui_schematic_spec_path(node->spec,body,false,schematic_path,cr))
      rrui_schematic_symbol_path("builtin:box",body,false,schematic_path,cr);
   cairo_restore(cr);
   cairo_set_line_width(cr,1.4);
   const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
   double limit=(d==RRUI_WIRE_EAST||d==RRUI_WIRE_WEST)?body.w+20.:body.h+20.;
   double length=10.;
   for (double t=0.;t<=limit*.5;t+=.5) {
      if (cairo_in_stroke(cr,p.x-dx[d]*t,p.y-dy[d]*t)) {
         length=t;
         break;
      }
   }
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return length;
}
static void terminal_stub(cairo_t *cr,rrui_wire_point_t p,rrui_wire_direction_t d,double length) {
   const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
   cairo_move_to(cr,p.x,p.y);
   cairo_line_to(cr,p.x-dx[d]*length,p.y-dy[d]*length);
   cairo_stroke(cr);
}

/* Electrical separation at crossings: route around prior nets only when
 * the detour is modest, otherwise interrupt the newer wire at a crossing.
 * Unrelated net IDs never make a junction. */
static bool schematic_lead_clear(rrui_wire_point_t a,rrui_wire_point_t b,
      const rrui_wire_obstacle_t *boxes,size_t count,size_t own_node) {
   for (size_t i=0;i<count;i++) {
      if (i==own_node) continue; /* terminal begins on its own outline */
      if (!rrui_wire_segment_clear(a,b,&boxes[i],1)) return false;
   }
   return true;
}
/* Editorial wire cleanup for paper/SVG. The maze search optimizes a
 * coordinate grid; after reconstruction that can leave rectangular ears
 * or a trip out-and-back in otherwise open space. Keep the terminal
 * lead points (indices 0/1 and count-2/count-1) fixed so printed socket
 * captions never get wires crossing their symbols. */
void rrui_schematic_route_simplify(rrui_wire_route_t *route,
                                     const rrui_wire_obstacle_t *boxes,
                                     size_t box_count) {
   if (!route || route->count < 4) return;
   bool changed;
   do {
      changed=false;
      for (unsigned i=1;i+2<route->count;i++) {
         /* Protect both labeled terminal leads, but remove any internal
          * orthogonal detour whose straight replacement is clear. */
         for (unsigned j=route->count-2;j>i+1;j--) {
            rrui_wire_point_t a=route->p[i],b=route->p[j];
            if (fabs(a.x-b.x)>.01 && fabs(a.y-b.y)>.01) continue;
            if (!rrui_wire_segment_clear(a,b,boxes,(unsigned)box_count)) continue;
            /* Skip only interior points; preserve the intended output
             * and input lead orientation and graph topology. */
            memmove(&route->p[i+1],&route->p[j],
                    (route->count-j)*sizeof(route->p[0]));
            route->count-=j-i-1;
            changed=true;
            break;
         }
         if (changed) break;
      }
   } while (changed);
}
/* Prefer simple diagrammatic corridors before expanding A* to hundreds
 * of grid intersections. For a direct L- or Z-shaped connection this
 * avoids route loops and makes minor block movements visually stable. */
rrui_wire_route_t rrui_schematic_simple_route(rrui_wire_point_t a,
         rrui_wire_point_t b,const rrui_wire_obstacle_t *boxes,size_t count) {
   rrui_wire_route_t best={0};
   double best_cost=HUGE_VAL;
   rrui_wire_point_t bends[4]={{a.x,b.y},{b.x,a.y},
      {(a.x+b.x)*.5,a.y},{(a.x+b.x)*.5,b.y}};
   for (unsigned option=0;option<3;option++) {
      rrui_wire_route_t candidate={0};
      candidate.p[candidate.count++]=a;
      if (option<2) candidate.p[candidate.count++]=bends[option];
      else {
         /* A balanced three-segment elbow avoids a pin-side U-turn. */
         candidate.p[candidate.count++]=bends[2];
         candidate.p[candidate.count++]=bends[3];
      }
      candidate.p[candidate.count++]=b;
      bool clear=true;
      for (unsigned j=1;j<candidate.count;j++) {
         rrui_wire_point_t x=candidate.p[j-1],y=candidate.p[j];
         if ((fabs(x.x-y.x)>.01 && fabs(x.y-y.y)>.01) ||
             !rrui_wire_segment_clear(x,y,boxes,(unsigned)count)) {
            clear=false;break;
         }
      }
      if (!clear) continue;
      double len=0.;
      for (unsigned j=1;j<candidate.count;j++)
         len+=fabs(candidate.p[j].x-candidate.p[j-1].x)+
              fabs(candidate.p[j].y-candidate.p[j-1].y);
      double score=len+20.*(candidate.count-2);
      if (score<best_cost) {best=candidate;best_cost=score;}
   }
   return best;
}
static double schematic_wire_length(const rrui_wire_route_t *route) {
   double total=0.;
   for (unsigned i=1;i<route->count;i++)
      total+=fabs(route->p[i].x-route->p[i-1].x)+fabs(route->p[i].y-route->p[i-1].y);
   return total;
}
static unsigned schematic_wire_crossings(const rrui_wire_route_t *route,
      const rrui_wire_route_t *other) {
   unsigned hits=0;
   for (unsigned i=1;i<route->count;i++) {
      rrui_wire_point_t a=route->p[i-1],b=route->p[i];
      for (unsigned j=1;j<other->count;j++) {
         rrui_wire_point_t c=other->p[j-1],d=other->p[j];
         bool ah=fabs(a.y-b.y)<.01,bh=fabs(c.y-d.y)<.01;
         bool av=fabs(a.x-b.x)<.01,bv=fabs(c.x-d.x)<.01;
         if (ah && bv && c.x>fmin(a.x,b.x)+3. && c.x<fmax(a.x,b.x)-3. &&
             a.y>fmin(c.y,d.y)+3. && a.y<fmax(c.y,d.y)-3.) hits++;
         else if (av && bh && a.x>fmin(c.x,d.x)+3. && a.x<fmax(c.x,d.x)-3. &&
                  c.y>fmin(a.y,b.y)+3. && c.y<fmax(a.y,b.y)-3.) hits++;
         else if (ah && bh && fabs(a.y-c.y)<5. &&
                  fmin(fmax(a.x,b.x),fmax(c.x,d.x))>
                  fmax(fmin(a.x,b.x),fmin(c.x,d.x))+3.) hits+=2;
         else if (av && bv && fabs(a.x-c.x)<5. &&
                  fmin(fmax(a.y,b.y),fmax(c.y,d.y))>
                  fmax(fmin(a.y,b.y),fmin(c.y,d.y))+3.) hits+=2;
      }
   }
   return hits;
}
static bool schematic_same_net(const rrui_schematic_edge_t *a,
                               const rrui_schematic_edge_t *b) {
   return a->net_id && b->net_id && *a->net_id && !strcmp(a->net_id,b->net_id);
}
static unsigned schematic_crossing_count(const rrui_wire_route_t *route,
      const rrui_wire_route_t *prior,const rrui_schematic_edge_t *edges,unsigned index) {
   unsigned hits=0;
   for (unsigned j=0;j<index;j++) {
      if (schematic_same_net(&edges[index],&edges[j])) continue;
      hits+=schematic_wire_crossings(route,&prior[j]);
   }
   return hits;
}
static rrui_wire_route_t schematic_full_route(rrui_wire_point_t a,
      rrui_wire_route_t middle,rrui_wire_point_t b) {
   rrui_wire_route_t result={0};
   result.p[result.count++]=a;
   for (unsigned j=0;j<middle.count;j++) {
      const rrui_wire_point_t p=middle.p[j];
      const rrui_wire_point_t last=result.p[result.count-1];
      if (!isfinite(p.x) || !isfinite(p.y)) return (rrui_wire_route_t){0};
      if (fabs(last.x-p.x)<.01 && fabs(last.y-p.y)<.01) continue;
      /* A shortened, capacity-truncated route previously joined its last
       * maze vertex straight to the destination, producing diagonal
       * strokes through block connectors. Never truncate a route. */
      if (result.count>=RRUI_WIRE_MAX_POINTS-1 ||
          (fabs(last.x-p.x)>.01 && fabs(last.y-p.y)>.01))
         return (rrui_wire_route_t){0};
      result.p[result.count++]=p;
   }
   const rrui_wire_point_t last=result.p[result.count-1];
   if (fabs(last.x-b.x)<.01 && fabs(last.y-b.y)<.01) return result;
   if (result.count>=RRUI_WIRE_MAX_POINTS ||
       (fabs(last.x-b.x)>.01 && fabs(last.y-b.y)>.01))
      return (rrui_wire_route_t){0};
   result.p[result.count++]=b;
   return result;
}
/* Penalize visually stacked corridors even when they do not technically
 * intersect. This is visual routing only: stereo L/R and unrelated nets
 * remain separate electrical connections with their own socket IDs. */
static double schematic_parallel_overlap(const rrui_wire_route_t *route,
      const rrui_wire_route_t *prior,const rrui_schematic_edge_t *edges,unsigned index) {
   double cost=0.;
   for(unsigned j=0;j<index;j++) {
      /* Same net may intentionally fan out from a common terminal. */
      if(schematic_same_net(&edges[index],&edges[j])) continue;
      for(unsigned i=1;i<route->count;i++) {
         rrui_wire_point_t a=route->p[i-1],b=route->p[i];
         const bool ah=fabs(a.y-b.y)<.01,av=fabs(a.x-b.x)<.01;
         for(unsigned k=1;k<prior[j].count;k++) {
            rrui_wire_point_t c=prior[j].p[k-1],d=prior[j].p[k];
            const bool bh=fabs(c.y-d.y)<.01,bv=fabs(c.x-d.x)<.01;
            double distance=HUGE_VAL,overlap=0.;
            if(ah && bh) {
               distance=fabs(a.y-c.y);
               overlap=fmin(fmax(a.x,b.x),fmax(c.x,d.x))-
                       fmax(fmin(a.x,b.x),fmin(c.x,d.x));
            } else if(av && bv) {
               distance=fabs(a.x-c.x);
               overlap=fmin(fmax(a.y,b.y),fmax(c.y,d.y))-
                       fmax(fmin(a.y,b.y),fmin(c.y,d.y));
            }
            if(overlap>4. && distance<13.)
               cost+=overlap*(13.-distance)/13.;
         }
      }
   }
   return cost;
}
/* Fan long coincident wire runs into bounded 12/24/36px corridors.
 * Preserve both terminal leads and reject any candidate crossing a block.
 * Use the same returned route for GTK, SVG and print rendering. */
static rrui_wire_route_t schematic_spaced_route(rrui_wire_point_t a,
      rrui_wire_point_t start,rrui_wire_point_t end,rrui_wire_point_t b,
      rrui_wire_route_t original,const rrui_wire_obstacle_t *boxes,size_t count,
      const rrui_wire_route_t *prior,const rrui_schematic_edge_t *edges,unsigned index) {
   if(!index || !original.count) return original;
   const double original_length=schematic_wire_length(&original);
   const unsigned crossings=schematic_crossing_count(&original,prior,edges,index);
   const double overlap=schematic_parallel_overlap(&original,prior,edges,index);
   if(overlap<6.) return original;
   rrui_wire_route_t best=original;
   double best_score=overlap*2.5+crossings*35.;
   const double offsets[]={-36.,-24.,-12.,12.,24.,36.};
   for(unsigned axis=0;axis<2;axis++) {
      for(unsigned choice=0;choice<G_N_ELEMENTS(offsets);choice++) {
         rrui_wire_route_t middle={0};
         double delta=offsets[choice];
         /* The shared corridor is never the terminal stub itself. */
         if(axis==0) {
            if(fabs(end.x-start.x)<48.) continue;
            double left=start.x+(end.x-start.x)*.20;
            double right=end.x-(end.x-start.x)*.20;
            middle=(rrui_wire_route_t){.count=6,.p={
               start,{left,start.y},{left,start.y+delta},
               {right,start.y+delta},{right,end.y},end}};
         } else {
            if(fabs(end.y-start.y)<48.) continue;
            double top=start.y+(end.y-start.y)*.20;
            double bottom=end.y-(end.y-start.y)*.20;
            middle=(rrui_wire_route_t){.count=6,.p={
               start,{start.x,top},{start.x+delta,top},
               {start.x+delta,bottom},{end.x,bottom},end}};
         }
         bool clear=true;
         for(unsigned k=1;k<middle.count;k++) {
            rrui_wire_point_t u=middle.p[k-1],v=middle.p[k];
            if((fabs(u.x-v.x)>.01 && fabs(u.y-v.y)>.01) ||
               !rrui_wire_segment_clear(u,v,boxes,(unsigned)count)) {
               clear=false;break;
            }
         }
         if(!clear) continue;
         rrui_wire_route_t candidate=schematic_full_route(a,middle,b);
         if(!candidate.count) continue;
         const double length=schematic_wire_length(&candidate);
         if(length>original_length*1.35+18. || length>original_length+96.)
            continue;
         const unsigned cross=schematic_crossing_count(&candidate,prior,edges,index);
         if(cross>crossings) continue;
         const double parallel=schematic_parallel_overlap(&candidate,prior,edges,index);
         const double score=parallel*2.5+cross*35.+(length-original_length)*.35;
         if(score+2.<best_score) {best=candidate;best_score=score;}
      }
   }
   return best;
}
static double schematic_caption_width(cairo_t *cr,const char *caption) {
   if (!caption || !*caption) return 0.;
   PangoLayout *layout=pango_cairo_create_layout(cr);
   pango_layout_set_text(layout,caption,-1);
   PangoFontDescription *font=schematic_scaled_font("Sans 9");
   pango_layout_set_font_description(layout,font);
   int width=0;
   pango_layout_get_pixel_size(layout,&width,NULL);
   pango_font_description_free(font);
   g_object_unref(layout);
   return (double)width;
}
static double schematic_stub_length(cairo_t *cr,const rrui_schematic_node_t *node,
                                    unsigned socket,rrui_wire_direction_t dir) {
   for (size_t j=0;j<node->socket_count;j++) {
      if (node->sockets[j].socket_id!=socket) continue;
      double width=schematic_caption_width(cr,node->sockets[j].label);
      return (dir==RRUI_WIRE_WEST||dir==RRUI_WIRE_EAST)?
         MAX(24.,width+22.):MAX(24.,width>90.?40.:28.);
   }
   return 24.;
}
/* Conventional paper-schematic wire jump: the newer DIFFERENT net
 * hops over a continuous earlier wire. Same-net crossings are never
 * bridged, and only explicit electrical junctions receive a filled dot.
 * One Cairo path is used for the on-screen view and SVG export. */
void rrui_schematic_wire_with_bridges(cairo_t *cr,const rrui_wire_route_t *route,
      const rrui_wire_route_t *prior,const rrui_schematic_edge_t *edges,unsigned index) {
   if (!cr || !route || (index && (!prior || !edges))) return;
   const double radius=5., clearance=7.;
   for (unsigned i=1;i<route->count;i++) {
      const rrui_wire_point_t a=route->p[i-1],b=route->p[i];
      const bool horizontal=fabs(a.y-b.y)<.01;
      const bool vertical=fabs(a.x-b.x)<.01;
      if (!horizontal && !vertical) continue;
      const double length=hypot(b.x-a.x,b.y-a.y);
      if (length<.01) continue;
      double crossings[64];unsigned crossing_count=0;
      for (unsigned j=0;j<index && crossing_count<G_N_ELEMENTS(crossings);j++) {
         if (schematic_same_net(&edges[index],&edges[j])) continue;
         for (unsigned k=1;k<prior[j].count && crossing_count<G_N_ELEMENTS(crossings);k++) {
            const rrui_wire_point_t c=prior[j].p[k-1],d=prior[j].p[k];
            double at=-1.;
            if (horizontal && fabs(c.x-d.x)<.01 &&
                c.x>fmin(a.x,b.x)+clearance && c.x<fmax(a.x,b.x)-clearance &&
                a.y>fmin(c.y,d.y)+3. && a.y<fmax(c.y,d.y)-3.)
               at=fabs(c.x-a.x);
            else if (vertical && fabs(c.y-d.y)<.01 &&
                     c.y>fmin(a.y,b.y)+clearance && c.y<fmax(a.y,b.y)-clearance &&
                     a.x>fmin(c.x,d.x)+3. && a.x<fmax(c.x,d.x)-3.)
               at=fabs(c.y-a.y);
            if (at>=clearance && at<=length-clearance)
               crossings[crossing_count++]=at;
         }
      }
      /* Sort and coalesce nearby crossings: two adjacent wires must not
       * create tangled or overlapping hops. One longer bridge is clearer. */
      for (unsigned x=1;x<crossing_count;x++) {
         const double key=crossings[x];unsigned y=x;
         while(y && crossings[y-1]>key) {crossings[y]=crossings[y-1];y--;}
         crossings[y]=key;
      }
      const double ux=(b.x-a.x)/length,uy=(b.y-a.y)/length;
      /* Always hop UP for a horizontal wire and RIGHT for a vertical
       * wire, independently of its travel direction. */
      const double nx=horizontal?0.:1.,ny=horizontal?-1.:0.;
      double cursor=0.;
      cairo_move_to(cr,a.x,a.y);
      for (unsigned k=0;k<crossing_count;) {
         const double first=crossings[k];
         double last=first;
         while (++k<crossing_count && crossings[k]-last<=2.*radius+2.)
            last=crossings[k];
         const double left=first-radius,right=last+radius;
         if (left<cursor+.01 || right>=length-.01) continue;
         cairo_line_to(cr,a.x+ux*left,a.y+uy*left);
         /* Two symmetric cubics form an open semicircular bridge.
          * Stays within the actual vector stroke, not a white mask
          * that might erase another net or a symbol during export. */
         const double mid=(left+right)*.5;
         const double lift=fmin(7.,5.+(last-first)*.10);
         cairo_curve_to(cr,
            a.x+ux*(left+(mid-left)*.45)+nx*lift,
            a.y+uy*(left+(mid-left)*.45)+ny*lift,
            a.x+ux*(mid-(mid-left)*.30)+nx*lift,
            a.y+uy*(mid-(mid-left)*.30)+ny*lift,
            a.x+ux*mid+nx*lift,a.y+uy*mid+ny*lift);
         cairo_curve_to(cr,
            a.x+ux*(mid+(right-mid)*.30)+nx*lift,
            a.y+uy*(mid+(right-mid)*.30)+ny*lift,
            a.x+ux*(right-(right-mid)*.45)+nx*lift,
            a.y+uy*(right-(right-mid)*.45)+ny*lift,
            a.x+ux*right,a.y+uy*right);
         cursor=right;
      }
      cairo_line_to(cr,b.x,b.y);
   }
   cairo_stroke(cr);
}
/* Find where two paths with a common terminal stop sharing a lead.
 * Walk both orthogonal paths together: one may have extra collinear
 * vertices. A crossing without a common prefix/suffix is not a splice. */
bool rrui_schematic_route_splice(const rrui_wire_route_t *a,
      const rrui_wire_route_t *b,bool reverse,rrui_wire_point_t *out) {
   if (!a || !b || !out || a->count<2 || b->count<2 ||
       a->count>RRUI_WIRE_MAX_POINTS || b->count>RRUI_WIRE_MAX_POINTS) {
      return false;
   }
   unsigned i=0,j=0;
   rrui_wire_point_t p=a->p[reverse?a->count-1:0];
   rrui_wire_point_t q=b->p[reverse?b->count-1:0];
   if (hypot(p.x-q.x,p.y-q.y)>.01) {
      return false;
   }
   bool shared=false;
   while (i+1<a->count && j+1<b->count) {
      rrui_wire_point_t u=a->p[reverse?a->count-2-i:i+1];
      rrui_wire_point_t v=b->p[reverse?b->count-2-j:j+1];
      double ax=u.x-p.x,ay=u.y-p.y,bx=v.x-p.x,by=v.y-p.y;
      double al=hypot(ax,ay),bl=hypot(bx,by);
      if (al<.01) {
         i++;
         continue;
      }
      if (bl<.01) {
         j++;
         continue;
      }
      if (fabs(ax/al-bx/bl)>.01 || fabs(ay/al-by/bl)>.01) {
         if (shared) {
            *out=p;
         }
         return shared;
      }
      /* Advance to the first vertex encountered along the shared lead. */
      p=al<=bl?u:v;
      shared=true;
      if (al<=bl+.01) {
         i++;
      }
      if (bl<=al+.01) {
         j++;
      }
   }
   return false; /* Identical paths or no distinct outgoing branch. */
}
static void schematic_splice_dots(cairo_t *cr,const rrui_wire_route_t *routes,
      const rrui_schematic_edge_t *edges,size_t count) {
   GArray *dots=g_array_new(FALSE,FALSE,sizeof(rrui_wire_point_t));
   for (size_t i=0;i<count;i++) {
      for (size_t j=0;j<i;j++) {
         const rrui_schematic_edge_t *a=&edges[i],*b=&edges[j];
         const bool fanout=a->source==b->source &&
            a->source_socket==b->source_socket && schematic_same_net(a,b);
         /* A shared mixer input is an explicit graph fan-in, not a
          * connection between otherwise unrelated source nets. */
         const bool fanin=a->target==b->target &&
            a->target_socket==b->target_socket && a->target_socket;
         for (unsigned reverse=0;reverse<2;reverse++) {
            rrui_wire_point_t p;
            if (!(reverse?fanin:fanout) ||
                !rrui_schematic_route_splice(&routes[i],&routes[j],reverse,&p)) {
               continue;
            }
            bool seen=false;
            for (guint k=0;k<dots->len;k++) {
               rrui_wire_point_t q=g_array_index(dots,rrui_wire_point_t,k);
               if (hypot(p.x-q.x,p.y-q.y)<.01) {
                  seen=true;
                  break;
               }
            }
            if (!seen) {
               g_array_append_val(dots,p);
            }
         }
      }
   }
   cairo_set_dash(cr,NULL,0,0.);
   cairo_set_source_rgb(cr,.12,.12,.12);
   for (guint i=0;i<dots->len;i++) {
      rrui_wire_point_t p=g_array_index(dots,rrui_wire_point_t,i);
      cairo_new_sub_path(cr);
      cairo_arc(cr,p.x,p.y,3.,0.,2.*G_PI);
      cairo_fill(cr);
   }
   g_array_unref(dots);
}
void rrui_gtk_schematic_draw(cairo_t *cr,const rrui_schematic_node_t *nodes,
    size_t count,const rrui_schematic_edge_t *edges,size_t edge_count,bool monochrome) {
   if (!cr || !nodes || (edge_count && !edges) || count>512) return;
   cairo_save(cr);
   cairo_set_line_width(cr,1.4);
   cairo_set_line_join(cr,CAIRO_LINE_JOIN_MITER);
   rrui_wire_obstacle_t *boxes=g_new(rrui_wire_obstacle_t,count);
   for (size_t i=0;i<count;i++) {
      rrui_shape_bounds_t b=nodes[i].bounds;
      boxes[i]=(rrui_wire_obstacle_t){b.x-4.,b.y-4.,b.x+b.w+4.,b.y+b.h+4.};
   }
   rrui_wire_route_t *routes=g_new0(rrui_wire_route_t,edge_count);
   for (size_t i=0;i<edge_count;i++) {
      const rrui_schematic_edge_t *e=&edges[i];
      if (e->source>=count || e->target>=count) continue;
      rrui_wire_point_t a,b;
      rrui_wire_direction_t sd,td;
      if (!rrui_schematic_terminal(&nodes[e->source],e->source_socket,&a,&sd) ||
          !rrui_schematic_terminal(&nodes[e->target],e->target_socket,&b,&td)) continue;
      const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
      double al=schematic_stub_length(cr,&nodes[e->source],e->source_socket,sd);
      double bl=schematic_stub_length(cr,&nodes[e->target],e->target_socket,td);
      rrui_wire_point_t start={a.x+al*dx[sd],a.y+al*dy[sd]};
      rrui_wire_point_t end={b.x+bl*dx[td],b.y+bl*dy[td]};
      /* The label-bearing lead cannot pass through another block. Shorten
       * only if necessary, then let the maze route around it. */
      for (int n=0;n<5 && !schematic_lead_clear(a,start,boxes,count,e->source);n++) {
         al=MAX(6.,al*.65);
         start=(rrui_wire_point_t){a.x+al*dx[sd],a.y+al*dy[sd]};
      }
      for (int n=0;n<5 && !schematic_lead_clear(b,end,boxes,count,e->target);n++) {
         bl=MAX(6.,bl*.65);
         end=(rrui_wire_point_t){b.x+bl*dx[td],b.y+bl*dy[td]};
      }
      if (!schematic_lead_clear(a,start,boxes,count,e->source) ||
          !schematic_lead_clear(b,end,boxes,count,e->target)) {
         /* Show a matching off-body wire reference rather than silently
          * omitting connectivity or drawing through an adjacent block. */
         char label[32];g_snprintf(label,sizeof(label),"W%zu",i+1);
         cairo_set_source_rgb(cr,.12,.12,.12);
         text_at(cr,label,a.x+12.*dx[sd],a.y+12.*dy[sd],true);
         text_at(cr,label,b.x+12.*dx[td],b.y+12.*dy[td],true);
         continue;
      }
      rrui_wire_route_t middle=rrui_schematic_simple_route(start,end,boxes,count);
      if (!middle.count)
         middle=rrui_wire_maze(start,sd,end,td,
            boxes,count,6.,20.,-100000.,-100000.,12000);
      if (!middle.count) {
         char label[32];g_snprintf(label,sizeof(label),"W%zu",i+1);
         cairo_set_source_rgb(cr,.12,.12,.12);
         text_at(cr,label,start.x+10.*dx[sd],start.y+10.*dy[sd],true);
         text_at(cr,label,end.x+10.*dx[td],end.y+10.*dy[td],true);
         continue;
      }
      rrui_wire_route_t original=schematic_full_route(a,middle,b);
      if (!original.count) {
         /* Unroutable orthogonal leads are explicit off-body references,
          * not invented diagonal connections through other symbols. */
         char label[32];g_snprintf(label,sizeof(label),"W%zu",i+1);
         cairo_set_source_rgb(cr,.12,.12,.12);
         text_at(cr,label,a.x+10.*dx[sd],a.y+10.*dy[sd],true);
         text_at(cr,label,b.x+10.*dx[td],b.y+10.*dy[td],true);
         continue;
      }
      rrui_schematic_route_simplify(&original,boxes,count);
      routes[i]=original;
      if (i && schematic_crossing_count(&original,routes,edges,i)) {
         /* Previously used wires are soft obstacles, not mandatory walls.
          * Accept the cleaner maze only if it is at most 30% longer and
          * under 100 drawing units of additional distance. */
         rrui_wire_obstacle_t *avoids=g_new(rrui_wire_obstacle_t,512);
         unsigned n=0;
         for (unsigned k=0;k<count;k++) avoids[n++]=boxes[k];
         for (unsigned j=0;j<i && n<510;j++) {
            if (schematic_same_net(e,&edges[j])) continue;
            for (unsigned k=1;k<routes[j].count && n<510;k++) {
               rrui_wire_point_t x=routes[j].p[k-1],y=routes[j].p[k];
               if (fabs(x.x-y.x)<.01 || fabs(x.y-y.y)<.01) {
                  /* Do not wall off the endpoint of the new route with
                   * a prior net's lead. Otherwise the router cannot even
                   * leave its own pin and falls back to the overlapping
                   * original corridor. The crossing check still penalizes
                   * any overlap left at these protected endpoints. */
                  rrui_wire_obstacle_t occupied={
                     fmin(x.x,y.x)-4.,fmin(x.y,y.y)-4.,
                     fmax(x.x,y.x)+4.,fmax(x.y,y.y)+4.};
                  const bool near_start =
                     start.x>=occupied.left-12. && start.x<=occupied.right+12. &&
                     start.y>=occupied.top-12. && start.y<=occupied.bottom+12.;
                  const bool near_end =
                     end.x>=occupied.left-12. && end.x<=occupied.right+12. &&
                     end.y>=occupied.top-12. && end.y<=occupied.bottom+12.;
                  if (!near_start && !near_end)
                     avoids[n++]=occupied;
               }
            }
         }
         if (n>count) {
            rrui_wire_route_t candidate=rrui_wire_maze(start,sd,end,td,
               avoids,n,6.,20.,-100000.,-100000.,12000);
            if (candidate.count) {
               rrui_wire_route_t cleaned=schematic_full_route(a,candidate,b);
               double oldlen=schematic_wire_length(&original);
               if (cleaned.count && cleaned.count<=RRUI_WIRE_MAX_POINTS) {
                  rrui_schematic_route_simplify(&cleaned,boxes,count);
                  const double cleanlen=schematic_wire_length(&cleaned);
                  const unsigned old_cross=schematic_crossing_count(&original,routes,edges,i);
                  const unsigned new_cross=schematic_crossing_count(&cleaned,routes,edges,i);
                  /* No huge loops merely to dodge a wire. A clean jump
                   * at an unrelated crossing is preferable to a detour
                   * longer than one modest symbol width. */
                  if (new_cross<old_cross &&
                      cleanlen<=oldlen*1.35+18. &&
                      cleanlen<=oldlen+96.)
                     routes[i]=cleaned;
               }
            }
         }
         g_free(avoids);
      }
      routes[i]=schematic_spaced_route(a,start,end,b,routes[i],boxes,count,
                                       routes,edges,(unsigned)i);
      cairo_set_source_rgb(cr,monochrome?.12:.13,monochrome?.12:.42,monochrome?.12:.30);
      const double dashed[]={5.,4.};
      cairo_set_dash(cr,e->inactive?dashed:NULL,e->inactive?2:0,0.);
      rrui_schematic_wire_with_bridges(cr,&routes[i],routes,edges,i);
   }
   schematic_splice_dots(cr,routes,edges,edge_count);
   g_free(routes);
   g_free(boxes);
   cairo_set_dash(cr,NULL,0,0.);
   /* Print each source's net label once. Junctions were drawn at the
    * actual route branch points, never beside the terminal by default. */
   for (size_t i=0;i<edge_count;i++) {
      const rrui_schematic_edge_t *e=&edges[i];
      if (!e->net_id || !*e->net_id || e->source>=count) continue;
      bool seen=false;
      for (size_t j=0;j<edge_count;j++) {
         const rrui_schematic_edge_t *other=&edges[j];
         if (!other->net_id || strcmp(e->net_id,other->net_id)) continue;
         if (other->source!=e->source || other->source_socket!=e->source_socket)
            continue;
         if (j<i) seen=true;
      }
      if (seen) continue;
      rrui_wire_point_t p;
      rrui_wire_direction_t direction;
      if (!rrui_schematic_terminal(&nodes[e->source],e->source_socket,&p,&direction)) continue;
      const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
      if (e->net_label && *e->net_label) {
         /* Do not print the output socket's caption a second time beside
          * its own stub. Extra net names go beyond the label-bearing lead. */
         bool duplicated=false;
         const rrui_schematic_node_t *source=&nodes[e->source];
         for (size_t j=0;j<source->socket_count;j++) {
            if (source->sockets[j].socket_id==e->source_socket &&
                !g_strcmp0(source->sockets[j].label,e->net_label)) {
               duplicated=true;
               break;
            }
         }
         if (!duplicated) {
            double stub=schematic_stub_length(cr,source,e->source_socket,direction);
            cairo_set_source_rgb(cr,.12,.12,.12);
            text_at(cr,e->net_label,p.x+(stub+20.)*dx[direction],
                    p.y+(stub+20.)*dy[direction]-10.,true);
         }
      }
   }
   for (size_t i=0;i<count;i++) {
      const rrui_schematic_node_t *n=&nodes[i];
      rrui_shape_bounds_t b=n->bounds;
      /* Body sits inside the terminal envelope, leaving lead space. */
      rrui_shape_bounds_t body={b.x+10.,b.y+10.,b.w-20.,b.h-20.};
      cairo_set_source_rgb(cr,.12,.12,.12);
      cairo_save(cr);
      if (n->quarter_turns%4) {
         /* Rotate in normalized envelope coordinates: terminals remain
          * attached to the expected side, even on non-square symbols. */
         cairo_translate(cr,b.x+b.w*.5,b.y+b.h*.5);
         cairo_scale(cr,b.w,b.h);
         cairo_rotate(cr,(n->quarter_turns%4)*G_PI/2.);
         cairo_scale(cr,1./b.w,1./b.h);
         cairo_translate(cr,-b.x-b.w*.5,-b.y-b.h*.5);
      }
      if (!rrui_schematic_spec_path(n->spec,body,false,schematic_path,cr))
         rrui_schematic_symbol_path("builtin:box",body,false,schematic_path,cr);
      cairo_stroke(cr);
      rrui_schematic_spec_path(n->spec,body,true,schematic_path,cr);
      cairo_stroke(cr);
      cairo_restore(cr);
      /* Names are document annotations. Leave their backgrounds transparent
       * so the editor's grid remains visible through the label, matching the
       * paper-schematic treatment of terminal captions. */
      PangoLayout *name=pango_cairo_create_layout(cr);
      PangoFontDescription *title_font=schematic_scaled_font("Sans Bold 9");
      pango_layout_set_font_description(name,title_font);
      pango_layout_set_width(name,(int)MAX(30.,body.w-24.)*PANGO_SCALE);
      pango_layout_set_wrap(name,PANGO_WRAP_WORD_CHAR);
      pango_layout_set_alignment(name,PANGO_ALIGN_CENTER);
      pango_layout_set_text(name,n->label?n->label:(n->id?n->id:""),-1);
      const double title_y=body.y+7.;
      cairo_save(cr);
      cairo_set_source_rgb(cr,.12,.12,.12);
      cairo_move_to(cr,body.x+12.,title_y);
      pango_cairo_show_layout(cr,name);
      cairo_restore(cr);
      pango_font_description_free(title_font);
      g_object_unref(name);
      for (size_t j=0;j<n->socket_count;j++) {
         rrui_wire_point_t p;
         rrui_wire_direction_t d;
         if (!rrui_schematic_terminal(n,n->sockets[j].socket_id,&p,&d)) continue;
         terminal_stub(cr,p,d,terminal_length(n,body,p,d));
         const char *label=n->sockets[j].label;
         if (label && *label) {
            /* Fit the complete caption along the outgoing straight lead,
             * above the wire for E/W terminals. Never truncate port IDs. */
            const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
            double lead=schematic_stub_length(cr,n,n->sockets[j].socket_id,d);
            if (d==RRUI_WIRE_EAST || d==RRUI_WIRE_WEST)
               text_at(cr,label,p.x+dx[d]*lead*.5,p.y-10.,true);
            else
               text_at(cr,label,p.x+13.,p.y+dy[d]*lead*.5,false);
         }
         /* Small hollow terminal marks; not electrical junctions. */
         /* Keep the terminal circle separate from any prior caption path. */
         cairo_new_sub_path(cr);
         cairo_arc(cr,p.x,p.y,1.8,0.,2.*G_PI);
         cairo_stroke(cr);
      }
      if (n->selected) {
         const double dash[]={3.,3.};
         cairo_set_dash(cr,dash,2,0.);
         cairo_rectangle(cr,b.x-3.,b.y-3.,b.w+6.,b.h+6.);
         cairo_stroke(cr);
         cairo_set_dash(cr,NULL,0,0.);
      }
   }
   cairo_restore(cr);
}
