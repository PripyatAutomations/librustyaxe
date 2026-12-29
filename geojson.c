// SPDX-License-Identifier: MIT
#include <librustyaxe/geojson.h>
#include <librustyaxe/json.h>
#include <librustyaxe/dict.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#define AXE_GEOJSON_MAX_BYTES (2u*1024u*1024u)
#define AXE_GEOJSON_MAX_FEATURES 512u
#define AXE_GEOJSON_MAX_RINGS 512u
#define AXE_GEOJSON_MAX_POINTS 65536u

static bool string_is(dict *d,const char *key,const char *expected) {
   const char *v=dict_get(d,key,NULL);
   return v && !strcmp(v,expected);
}
static bool coordinate(dict *d,const char *key,double *number) {
   val_type_t type=dict_get_type(d,key);
   if(type!=VAL_DOUBLE && type!=VAL_FLOAT && type!=VAL_INT &&
      type!=VAL_UINT && type!=VAL_LONG && type!=VAL_ULONG &&
      type!=VAL_LLONG && type!=VAL_ULLONG) return false;
   const char *v=dict_get(d,key,NULL);
   if(!v)return false;
   char *end=NULL;
   double n=strtod(v,&end);
   if(end==v || !end || *end || !isfinite(n))return false;
   *number=n;
   return true;
}
static bool ring(dict *d,const char *base,size_t feature,size_t polygon,
                 size_t ring_id,axe_geojson_ring_fn cb,void *user,
                 size_t *total) {
   axe_geojson_position_t *points=NULL;
   size_t n=0,capacity=0;
   bool ok=false;
   for(;n<AXE_GEOJSON_MAX_POINTS;n++) {
      char key[256];
      double lon,lat;
      snprintf(key,sizeof(key),"%s[%zu][0]",base,n);
      if(dict_get_type(d,key)==VAL_END)break;
      if(!coordinate(d,key,&lon))goto done;
      snprintf(key,sizeof(key),"%s[%zu][1]",base,n);
      if(!coordinate(d,key,&lat) || lon < -180. || lon > 180. ||
         lat < -90. || lat > 90.)goto done;
      /* GeoJSON positions may include altitude; ignore the optional
       * third element but reject arbitrary additional elements. */
      snprintf(key,sizeof(key),"%s[%zu][3]",base,n);
      if(dict_get_type(d,key)!=VAL_END)goto done;
      if(n==capacity) {
         size_t next=capacity?capacity*2:16;
         axe_geojson_position_t *tmp=realloc(points,next*sizeof(*tmp));
         if(!tmp)goto done;
         points=tmp;capacity=next;
      }
      points[n]=(axe_geojson_position_t){lon,lat};
   }
   if(n<4 || n==AXE_GEOJSON_MAX_POINTS ||
      *total > AXE_GEOJSON_MAX_POINTS-n)goto done;
   if(points[0].longitude!=points[n-1].longitude ||
      points[0].latitude!=points[n-1].latitude)goto done;
   *total+=n;
   ok=cb(user,feature,polygon,ring_id,points,n);
done:
   free(points);
   return ok;
}
static bool polygon(dict *d,const char *base,size_t feature,size_t index,
                    axe_geojson_ring_fn cb,void *user,size_t *total) {
   size_t r=0;
   for(;r<AXE_GEOJSON_MAX_RINGS;r++) {
      char key[256];
      snprintf(key,sizeof(key),"%s[%zu][0][0]",base,r);
      if(dict_get_type(d,key)==VAL_END)break;
      snprintf(key,sizeof(key),"%s[%zu]",base,r);
      if(!ring(d,key,feature,index,r,cb,user,total))return false;
   }
   return r>0 && r<AXE_GEOJSON_MAX_RINGS;
}
static bool geometry(dict *d,const char *base,size_t feature,
                     axe_geojson_ring_fn cb,void *user,size_t *total) {
   char type[256],path[256];
   snprintf(type,sizeof(type),"%s.type",base);
   snprintf(path,sizeof(path),"%s.coordinates",base);
   if(string_is(d,type,"Polygon"))
      return polygon(d,path,feature,0,cb,user,total);
   if(string_is(d,type,"MultiPolygon")) {
      size_t p=0;
      for(;p<AXE_GEOJSON_MAX_RINGS;p++) {
         char test[256],nested[256];
         snprintf(test,sizeof(test),"%s[%zu][0][0][0]",path,p);
         if(dict_get_type(d,test)==VAL_END)break;
         snprintf(nested,sizeof(nested),"%s[%zu]",path,p);
         if(!polygon(d,nested,feature,p,cb,user,total))return false;
      }
      return p>0 && p<AXE_GEOJSON_MAX_RINGS;
   }
   return false;
}
bool axe_geojson_visit_polygons(const char *input,size_t length,
                                axe_geojson_ring_fn cb,void *user) {
   if(!input || !cb || !length || length>AXE_GEOJSON_MAX_BYTES ||
      memchr(input,0,length))return false;
   char *copy=malloc(length+1);
   if(!copy)return false;
   memcpy(copy,input,length);copy[length]=0;
   dict *d=json2dict(copy);
   free(copy);
   if(!d)return false;
   bool ok=false;
   size_t total=0;
   if(string_is(d,"type","Polygon") ||
      string_is(d,"type","MultiPolygon")) {
      ok=geometry(d,"",0,cb,user,&total);
   } else if(string_is(d,"type","Feature")) {
      ok=geometry(d,"geometry",0,cb,user,&total);
   } else if(string_is(d,"type","FeatureCollection")) {
      ok=true;
      size_t f=0;
      for(;f<AXE_GEOJSON_MAX_FEATURES;f++) {
         char prefix[128],type[160],nullkey[160];
         snprintf(prefix,sizeof(prefix),"features[%zu]",f);
         snprintf(type,sizeof(type),"%s.type",prefix);
         if(dict_get_type(d,type)==VAL_END)break;
         if(!string_is(d,type,"Feature")){ok=false;break;}
         snprintf(nullkey,sizeof(nullkey),"%s.geometry",prefix);
         if(dict_get_type(d,nullkey)==VAL_NULL)continue;
         char geometry_path[180];
         snprintf(geometry_path,sizeof(geometry_path),"%s.geometry",prefix);
         if(!geometry(d,geometry_path,f,cb,user,&total)) {
            /* Point/LineString alerts may have no polygons; skip them.
             * Bad Polygon/MultiPolygon geometry remains a hard error. */
            char geometry_type[200];
            snprintf(geometry_type,sizeof(geometry_type),"%s.type",geometry_path);
            if(string_is(d,geometry_type,"Polygon") ||
               string_is(d,geometry_type,"MultiPolygon")){ok=false;break;}
         }
      }
      if(f==AXE_GEOJSON_MAX_FEATURES)ok=false;
   }
   dict_free(d);
   return ok;
}
