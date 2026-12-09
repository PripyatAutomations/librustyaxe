/* SPDX-License-Identifier: GPL-2.0-only */
#include <librustyui/patchbay.wire.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>

/* Each state is an intersection plus its arrival direction. Including
 * direction in the state makes bend penalties part of the actual search,
 * rather than an unreliable post-processing heuristic. */
typedef struct {
   double g, f;
   unsigned parent, heap_pos;
   unsigned char closed;
} maze_state_t;
typedef struct {
   unsigned *ids, count;
   maze_state_t *states;
} maze_heap_t;
static int compare_double(const void *a, const void *b) {
   double x=*(const double *)a, y=*(const double *)b;
   return (x>y)-(x<y);
}
static unsigned unique_coordinates(double *v, unsigned n) {
   qsort(v,n,sizeof(*v),compare_double);
   unsigned out=0;
   for (unsigned i=0;i<n;i++) {
      if (!out || v[i]!=v[out-1]) v[out++]=v[i];
   }
   return out;
}
static unsigned coordinate_index(const double *v,unsigned n,double x) {
   for (unsigned i=0;i<n;i++) {
      if (v[i]==x) return i;
   }
   return UINT_MAX;
}
static int earlier(const maze_heap_t *h,unsigned a,unsigned b) {
   const maze_state_t *x=&h->states[a], *y=&h->states[b];
   if (x->f!=y->f) return x->f<y->f;
   if (x->g!=y->g) return x->g>y->g;
   return a<b;
}
static void heap_swap(maze_heap_t *h,unsigned a,unsigned b) {
   unsigned tmp=h->ids[a];
   h->ids[a]=h->ids[b];
   h->ids[b]=tmp;
   h->states[h->ids[a]].heap_pos=a;
   h->states[h->ids[b]].heap_pos=b;
}
static void heap_update(maze_heap_t *h,unsigned id) {
   unsigned i=h->states[id].heap_pos;
   if (i==UINT_MAX) {
      i=h->count++;
      h->ids[i]=id;
      h->states[id].heap_pos=i;
   }
   while (i) {
      unsigned parent=(i-1)/2;
      if (!earlier(h,h->ids[i],h->ids[parent])) break;
      heap_swap(h,i,parent);
      i=parent;
   }
}
static unsigned heap_pop(maze_heap_t *h) {
   unsigned id=h->ids[0];
   h->states[id].heap_pos=UINT_MAX;
   if (--h->count) {
      h->ids[0]=h->ids[h->count];
      h->states[h->ids[0]].heap_pos=0;
      unsigned i=0;
      for (;;) {
         unsigned child=2*i+1;
         if (child>=h->count) break;
         if (child+1<h->count && earlier(h,h->ids[child+1],h->ids[child])) child++;
         if (!earlier(h,h->ids[child],h->ids[i])) break;
         heap_swap(h,i,child);
         i=child;
      }
   }
   return id;
}
static rrui_wire_point_t offset(rrui_wire_point_t p,rrui_wire_direction_t dir,double lead) {
   static const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
   p.x+=dx[dir]*lead;
   p.y+=dy[dir]*lead;
   return p;
}
static int append_point(rrui_wire_route_t *r,rrui_wire_point_t p) {
   if (r->count) {
      rrui_wire_point_t last=r->p[r->count-1];
      if (last.x==p.x && last.y==p.y) return 1;
      if (r->count>1) {
         rrui_wire_point_t prev=r->p[r->count-2];
         if ((prev.x==last.x && last.x==p.x && (last.y-prev.y)*(p.y-last.y)>=0.) ||
             (prev.y==last.y && last.y==p.y && (last.x-prev.x)*(p.x-last.x)>=0.)) {
            r->p[r->count-1]=p;
            return 1;
         }
      }
   }
   if (r->count==RRUI_WIRE_MAX_POINTS) return 0;
   r->p[r->count++]=p;
   return 1;
}
rrui_wire_route_t rrui_wire_maze(rrui_wire_point_t start,rrui_wire_direction_t source,
    rrui_wire_point_t end,rrui_wire_direction_t target,
    const rrui_wire_obstacle_t *boxes,unsigned count,
    double lead,double bend_cost,double min_x,double min_y,unsigned budget) {
   rrui_wire_route_t result={0};
   if ((unsigned)source>3 || (unsigned)target>3 || count>512 || (count && !boxes) ||
       !isfinite(start.x) || !isfinite(start.y) || !isfinite(end.x) || !isfinite(end.y) ||
       !isfinite(lead) || lead<=0. || !isfinite(bend_cost) || bend_cost<0. ||
       !isfinite(min_x) || !isfinite(min_y) || !budget) return result;
   rrui_wire_point_t a=offset(start,source,lead), b=offset(end,target,lead);
   if (start.x<min_x || end.x<min_x || start.y<min_y || end.y<min_y ||
       a.x<min_x || b.x<min_x || a.y<min_y || b.y<min_y ||
       !rrui_wire_segment_clear(start,a,boxes,count) ||
       !rrui_wire_segment_clear(b,end,boxes,count)) return result;
   unsigned cap=2*count+4;
   double *xs=malloc(cap*sizeof(*xs)), *ys=malloc(cap*sizeof(*ys));
   maze_state_t *states=NULL;
   unsigned *ids=NULL;
   if (!xs || !ys) goto cleanup;
   unsigned nx=0,ny=0;
   xs[nx++]=a.x;xs[nx++]=b.x;xs[nx++]=min_x;
   ys[ny++]=a.y;ys[ny++]=b.y;ys[ny++]=min_y;
   for (unsigned i=0;i<count;i++) {
      const rrui_wire_obstacle_t *o=&boxes[i];
      if (!isfinite(o->left)||!isfinite(o->right)||!isfinite(o->top)||!isfinite(o->bottom)||
          o->left>o->right||o->top>o->bottom) goto cleanup;
      if (o->left>=min_x) xs[nx++]=o->left;
      if (o->right>=min_x) xs[nx++]=o->right;
      if (o->top>=min_y) ys[ny++]=o->top;
      if (o->bottom>=min_y) ys[ny++]=o->bottom;
   }
   nx=unique_coordinates(xs,nx);
   ny=unique_coordinates(ys,ny);
   /* Bound scratch memory independently from the expansion budget. */
   if ((size_t)nx*ny*4>262144) goto cleanup;
   unsigned total=nx*ny*4;
   states=malloc(total*sizeof(*states));
   ids=malloc(total*sizeof(*ids));
   if (!states || !ids) goto cleanup;
   for (unsigned i=0;i<total;i++) {
      states[i]=(maze_state_t){.g=HUGE_VAL,.f=HUGE_VAL,.parent=UINT_MAX,.heap_pos=UINT_MAX};
   }
   unsigned sx=coordinate_index(xs,nx,a.x),sy=coordinate_index(ys,ny,a.y);
   unsigned tx=coordinate_index(xs,nx,b.x),ty=coordinate_index(ys,ny,b.y);
   unsigned first=(sy*nx+sx)*4+source;
   unsigned goal=(ty*nx+tx)*4+((target+2)%4);
   /* Arrival at the target lead must face into the terminal. A virtual
    * goal cost accounts for the final elbow without forcing extra travel. */
   unsigned found=UINT_MAX;
   double best=HUGE_VAL;
   maze_heap_t heap={.ids=ids,.states=states};
   states[first].g=0.;
   states[first].f=fabs(a.x-b.x)+fabs(a.y-b.y);
   heap_update(&heap,first);
   static const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
   while (heap.count && budget--) {
      unsigned id=heap_pop(&heap), dir=id%4, ix=(id/4)%nx, iy=(id/4)/nx;
      maze_state_t *cur=&states[id];
      if (cur->f>=best) break;
      cur->closed=1;
      if (ix==tx && iy==ty) {
         unsigned arrival=goal%4;
         if (dir!=(arrival+2)%4) {
            double score=cur->g+(dir==arrival?0.:bend_cost);
            if (score<best) {
               best=score;
               found=id;
            }
         }
      }
      for (unsigned d=0;d<4;d++) {
         if (d==(dir+2)%4) continue;
         int xx=(int)ix+dx[d],yy=(int)iy+dy[d];
         if (xx<0||yy<0||xx>=(int)nx||yy>=(int)ny) continue;
         unsigned next=((unsigned)yy*nx+(unsigned)xx)*4+d;
         maze_state_t *n=&states[next];
         if (n->closed) continue;
         rrui_wire_point_t p={xs[ix],ys[iy]},q={xs[xx],ys[yy]};
         if (!rrui_wire_segment_clear(p,q,boxes,count)) continue;
         double g=cur->g+fabs(q.x-p.x)+fabs(q.y-p.y)+(dir==d?0.:bend_cost);
         if (g>=n->g) continue;
         n->g=g;
         n->f=g+fabs(q.x-b.x)+fabs(q.y-b.y);
         n->parent=id;
         heap_update(&heap,next);
      }
   }
   if (found!=UINT_MAX) {
      /* Reconstruct backwards, simplifying collinear segments as we go. */
      if (!append_point(&result,end)) goto failed;
      for (unsigned id=found;id!=UINT_MAX;id=states[id].parent) {
         rrui_wire_point_t p={xs[(id/4)%nx],ys[(id/4)/nx]};
         if (!append_point(&result,p)) goto failed;
      }
      if (!append_point(&result,start)) goto failed;
      for (unsigned i=0;i<result.count/2;i++) {
         rrui_wire_point_t p=result.p[i];
         result.p[i]=result.p[result.count-1-i];
         result.p[result.count-1-i]=p;
      }
      goto cleanup;
   }
failed:
   result.count=0;
cleanup:
   free(ids);free(states);free(ys);free(xs);
   return result;
}
