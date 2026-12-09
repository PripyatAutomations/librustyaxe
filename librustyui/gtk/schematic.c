/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.schematic.h>
#include <glib.h>
#include <pango/pangocairo.h>
#include <math.h>
#include <string.h>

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
   PangoFontDescription *font=pango_font_description_from_string("Sans 9");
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
static double terminal_length(const rrui_schematic_spec_t *spec,rrui_shape_bounds_t body,
    rrui_wire_point_t p,rrui_wire_direction_t d) {
   cairo_surface_t *surface=cairo_recording_surface_create(CAIRO_CONTENT_ALPHA,NULL);
   cairo_t *cr=cairo_create(surface);
   if (!rrui_schematic_spec_path(spec,body,false,schematic_path,cr))
      rrui_schematic_symbol_path("builtin:box",body,false,schematic_path,cr);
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
   for (size_t i=0;i<edge_count;i++) {
      const rrui_schematic_edge_t *e=&edges[i];
      if (e->source>=count || e->target>=count) continue;
      rrui_wire_point_t a,b;
      rrui_wire_direction_t sd,td;
      if (!rrui_schematic_terminal(&nodes[e->source],e->source_socket,&a,&sd) ||
          !rrui_schematic_terminal(&nodes[e->target],e->target_socket,&b,&td)) continue;
      /* Start and end outside the clearance rectangles. The tiny
       * external leads are drawn explicitly; the maze includes all bodies. */
      const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
      rrui_wire_point_t start={a.x+5.*dx[sd],a.y+5.*dy[sd]};
      rrui_wire_point_t end={b.x+5.*dx[td],b.y+5.*dy[td]};
      rrui_wire_route_t route=rrui_wire_maze(start,sd,end,td,boxes,count,6.,20.,-100000.,-100000.,12000);
      cairo_set_source_rgb(cr,monochrome?.12:.13,monochrome?.12:.42,monochrome?.12:.30);
      const double dashed[]={5.,4.};
      cairo_set_dash(cr,e->inactive?dashed:NULL,e->inactive?2:0,0.);
      if (route.count) {
         cairo_move_to(cr,a.x,a.y);
         for (unsigned j=0;j<route.count;j++) {
            cairo_line_to(cr,route.p[j].x,route.p[j].y);
         }
         cairo_line_to(cr,b.x,b.y);
         cairo_stroke(cr);
      } else {
         /* Never draw a misleading through-body path on a schematic.
          * Matching edge references show an unresolved graphical route. */
         char label[32];
         g_snprintf(label,sizeof(label),"W%zu",i+1);
         text_at(cr,label,start.x+10.*dx[sd],start.y+10.*dy[sd],true);
         text_at(cr,label,end.x+10.*dx[td],end.y+10.*dy[td],true);
      }
   }
   g_free(boxes);
   cairo_set_dash(cr,NULL,0,0.);
   /* Fanout junctions are meaningful only for the SAME net and same
    * physical terminal. Cable crossings never create connectivity.
    * A host may omit net IDs: in that case no junction is inferred. */
   for (size_t i=0;i<edge_count;i++) {
      const rrui_schematic_edge_t *e=&edges[i];
      if (!e->net_id || !*e->net_id || e->source>=count) continue;
      bool seen=false;
      size_t siblings=0;
      for (size_t j=0;j<edge_count;j++) {
         const rrui_schematic_edge_t *other=&edges[j];
         if (!other->net_id || strcmp(e->net_id,other->net_id)) continue;
         if (other->source!=e->source || other->source_socket!=e->source_socket)
            continue;
         if (j<i) seen=true;
         siblings++;
      }
      if (seen) continue;
      rrui_wire_point_t p;
      rrui_wire_direction_t direction;
      if (!rrui_schematic_terminal(&nodes[e->source],e->source_socket,&p,&direction)) continue;
      const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
      if (siblings>1) {
         cairo_set_source_rgb(cr,.12,.12,.12);
         cairo_arc(cr,p.x+5.*dx[direction],p.y+5.*dy[direction],3.,0.,2.*G_PI);
         cairo_fill(cr);
      }
      if (e->net_label && *e->net_label) {
         cairo_set_source_rgb(cr,.12,.12,.12);
         text_at(cr,e->net_label,p.x+16.*dx[direction],
                 p.y+16.*dy[direction]-10.,true);
      }
   }
   for (size_t i=0;i<count;i++) {
      const rrui_schematic_node_t *n=&nodes[i];
      rrui_shape_bounds_t b=n->bounds;
      const char *ref=n->spec?n->spec->symbol_ref:NULL;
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
      text_at(cr,n->label?n->label:n->id,b.x+b.w*.5,b.y-10.,true);
      for (size_t j=0;j<n->socket_count;j++) {
         rrui_wire_point_t p;
         rrui_wire_direction_t d;
         if (!rrui_schematic_terminal(n,n->sockets[j].socket_id,&p,&d)) continue;
         terminal_stub(cr,p,d,n->quarter_turns%4 ? 10. : terminal_length(n->spec,body,p,d));
         const char *label=n->sockets[j].label;
         if (label && *label) {
            /* Place socket captions just outside the envelope, offset
             * from the wire centerline. No connection semantics here. */
            if (d==RRUI_WIRE_EAST || d==RRUI_WIRE_WEST)
               text_at(cr,label,p.x+(d==RRUI_WIRE_EAST?14.:-14.),p.y-10.,true);
            else
               text_at(cr,label,p.x+14.,p.y+(d==RRUI_WIRE_SOUTH?12.:-12.),false);
         }
         /* Small hollow terminal marks; not electrical junctions. */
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
