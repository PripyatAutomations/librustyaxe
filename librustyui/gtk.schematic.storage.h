/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_SCHEMATIC_STORAGE_H
#define RRUI_GTK_SCHEMATIC_STORAGE_H
/* Common scoped presentation preferences for standalone and embedded
 * schematic editors. The application owns the backing store and memory
 * returned by get(); this adapter owns no global state. */
#include <glib.h>
#include <math.h>
#include <stdbool.h>
#include <librustyui/gtk.schematic.viewer.h>

typedef struct {
   char *(*get)(const char *key,void *user); /* Caller frees result. */
   void (*set)(const char *key,const char *value,void *user);
   void *user;
} rrui_schematic_storage_t;

static inline char *rrui_schematic_storage_key(const char *scope,const char *id,
                                               const char *suffix) {
   if (!scope || !id || !*scope || !*id) return NULL;
   char *joined=g_strdup_printf("%s/%s",scope,id);
   char *hash=g_compute_checksum_for_string(G_CHECKSUM_SHA256,joined,-1);
   char *key=g_strdup_printf("ui.schematic.layout.%s%s",hash,suffix?suffix:"");
   g_free(hash);
   g_free(joined);
   return key;
}

static inline bool rrui_schematic_storage_load(const char *scope,const char *id,
                                              double *x,double *y,void *user) {
   const rrui_schematic_storage_t *store=user;
   if (!store || !store->get || !x || !y) return false;
   char *key=rrui_schematic_storage_key(scope,id,NULL);
   if (!key) return false;
   char *value=store->get(key,store->user);
   g_free(key);
   if (!value) return false;
   char *end=NULL;
   double a=g_ascii_strtod(value,&end);
   bool ok=false;
   if (end!=value && *end==',') {
      char *second=end+1;
      double b=g_ascii_strtod(second,&end);
      if (end!=second && !*end && isfinite(a) && isfinite(b) &&
          a>=0. && b>=0. && a<=100000. && b<=100000.) {
         *x=a;
         *y=b;
         ok=true;
      }
   }
   g_free(value);
   return ok;
}

static inline void rrui_schematic_storage_save(const char *scope,const char *id,
                                               double x,double y,void *user) {
   const rrui_schematic_storage_t *store=user;
   if (!store || !store->set || !isfinite(x) || !isfinite(y) ||
       x<0. || y<0. || x>100000. || y>100000.) return;
   char *key=rrui_schematic_storage_key(scope,id,NULL);
   if (!key) return;
   char a[G_ASCII_DTOSTR_BUF_SIZE],b[G_ASCII_DTOSTR_BUF_SIZE];
   g_ascii_dtostr(a,sizeof(a),x);
   g_ascii_dtostr(b,sizeof(b),y);
   char *value=g_strdup_printf("%s,%s",a,b);
   store->set(key,value,store->user);
   g_free(value);
   g_free(key);
}

static inline unsigned rrui_schematic_storage_rotation_load(const char *scope,
                                                            const char *id,void *user) {
   const rrui_schematic_storage_t *store=user;
   if (!store || !store->get) return 0;
   char *key=rrui_schematic_storage_key(scope,id,".rotation");
   if (!key) return 0;
   char *value=store->get(key,store->user);
   g_free(key);
   unsigned rotation=0;
   if (value && value[0]>='0' && value[0]<='3' && value[1]=='\0')
      rotation=(unsigned)(value[0]-'0');
   g_free(value);
   return rotation;
}

static inline void rrui_schematic_storage_rotation_save(const char *scope,
                                                        const char *id,unsigned turns,void *user) {
   const rrui_schematic_storage_t *store=user;
   if (!store || !store->set) return;
   char *key=rrui_schematic_storage_key(scope,id,".rotation");
   if (!key) return;
   char value[2]={(char)('0'+turns%4),0};
   store->set(key,value,store->user);
   g_free(key);
}
#endif
