// SPDX-License-Identifier: MIT
#include <librustyaxe/geojson.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
typedef struct {unsigned rings,features,holes;double west;} seen_t;
static bool visit(void *ctx,size_t f,size_t polygon,size_t ring,
                  const axe_geojson_position_t *points,size_t n) {
   seen_t *s=ctx;
   assert(n==5);
   assert(f<3 && polygon<3 && ring<2);
   if(ring) s->holes++;
   s->rings++;
   s->features|=1u<<f;
   s->west=points[0].longitude;
   return true;
}
static bool reject(void *ctx,size_t f,size_t p,size_t r,
                   const axe_geojson_position_t *v,size_t n) {
   (void)ctx;(void)f;(void)p;(void)r;(void)v;(void)n;
   return false;
}
int main(void) {
   const char *ring="[[[-75,40],[-74,40],[-74,41],[-75,41],[-75,40]]]";
   const char *raw="{\"type\":\"Polygon\",\"coordinates\":[[[-75,40],[-74,40],[-74,41],[-75,41],[-75,40]]]}";
   seen_t s={0};
   assert(axe_geojson_visit_polygons(raw,strlen(raw),visit,&s));
   assert(s.rings==1 && s.west==-75);
   const char *collection=
     "{\"type\":\"FeatureCollection\",\"features\":["
     "{\"type\":\"Feature\",\"properties\":{\"event\":\"Storm\"},"
     "\"geometry\":{\"type\":\"MultiPolygon\",\"coordinates\":["
     "[[[-75,40],[-74,40],[-74,41],[-75,41],[-75,40]]],"
     "[[[-73,40],[-72,40],[-72,41],[-73,41],[-73,40]]]]}},"
     "{\"type\":\"Feature\",\"geometry\":null},"
     "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[0,0]}}]}";
   s=(seen_t){0};
   assert(axe_geojson_visit_polygons(collection,strlen(collection),visit,&s));
   assert(s.rings==2 && s.features==1);
   const char *with_hole=
      "{\"type\":\"Polygon\",\"coordinates\":["
      "[[-80,30],[-70,30],[-70,40],[-80,40],[-80,30]],"
      "[[-78,32],[-72,32],[-72,38],[-78,38],[-78,32]]]}";
   s=(seen_t){0};
   assert(axe_geojson_visit_polygons(with_hole,strlen(with_hole),visit,&s));
   assert(s.rings==2 && s.holes==1);
   assert(!axe_geojson_visit_polygons(raw,strlen(raw),reject,NULL));
   const char *bad[]={
     "{\"type\":\"Polygon\",\"coordinates\":[[[181,0],[1,0],[1,1],[181,0]]]}",
     "{\"type\":\"Polygon\",\"coordinates\":[[[0,0],[1,0],[1,1],[0,1]]]}",
     "{\"type\":\"Polygon\",\"coordinates\":[[[0,0],[1,0],[1,\"x\"],[0,0]]]}",
     "{\"type\":\"Polygon\",\"coordinates\":[]}",
     "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[]}}]}",
     "{\"type\":\"Polygon\",\"coordinates\":[[[0,0], [0,1]]]}",
     "{\"type\":\"Polygon\",\"coordinates\":[[[0,0],[1,0],[1,1],[0,0]]]} trailing"
   };
   for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);i++)
      assert(!axe_geojson_visit_polygons(bad[i],strlen(bad[i]),visit,&s));
   assert(!axe_geojson_visit_polygons(raw,strlen(raw)-1,visit,&s));
   (void)ring;
   puts("PASS: native GeoJSON polygons, multipolygons, null geometry, invalid bounds");
   return 0;
}
