// SPDX-License-Identifier: MIT
#include <librustyaxe/audio.host.h>
#include <stdlib.h>
#include <string.h>
#define RR_AUDIO_MAX_BACKENDS 8
struct rr_audio_host_stream {
   const rr_audio_host_backend_t *backend;
   void *driver_stream;
   bool capture;
};
static const rr_audio_host_backend_t *backends[RR_AUDIO_MAX_BACKENDS];
static unsigned live_streams[RR_AUDIO_MAX_BACKENDS];
static unsigned live_virtuals[RR_AUDIO_MAX_BACKENDS];
static int backend_index(const char *name) {
   if(!name)return -1;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i]&&!strcmp(backends[i]->name,name))return (int)i;
   return -1;
}
bool rr_audio_host_register(const rr_audio_host_backend_t *backend) {
   if(!backend || backend->abi_version!=RR_AUDIO_HOST_ABI ||
      !backend->name || !*backend->name || !backend->enumerate ||
      !backend->open || !backend->transfer || !backend->close ||
      backend_index(backend->name)>=0)return false;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(!backends[i]) {backends[i]=backend;live_streams[i]=0;live_virtuals[i]=0;return true;}
   return false;
}
void rr_audio_host_unregister(const rr_audio_host_backend_t *backend) {
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i]==backend && !live_streams[i] && !live_virtuals[i])backends[i]=NULL;
}
bool rr_audio_host_available(const char *name) {
   return backend_index(name)>=0;
}
bool rr_audio_host_can_unload(const char *name) {
   int i=backend_index(name);
   return i<0 || (!live_streams[i] && !live_virtuals[i]);
}
void rr_audio_host_enumerate(rr_audio_host_visit_fn visit,void *user) {
   if(!visit)return;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i])backends[i]->enumerate(visit,user);
}
void rr_audio_host_profiles(const char *name,const char *card,
                            rr_audio_host_profile_visit_fn visit,void *user) {
   int i=backend_index(name);
   if(i>=0 && backends[i]->profiles && visit)
      backends[i]->profiles(card,visit,user);
}
bool rr_audio_host_set_profile(const char *name,const char *card,
                               const char *profile) {
   int i=backend_index(name);
   return i>=0 && card && *card && profile && *profile &&
      backends[i]->set_profile && backends[i]->set_profile(card,profile);
}
rr_audio_host_stream_t *rr_audio_host_open(const char *name,const char *device,
                  rr_audio_host_direction_t direction,
                  const rr_audio_host_pcm_format_t *format) {
   int i=backend_index(name);
   if(i<0 || !format || !format->sample_rate ||
      !format->channels || format->channels>2 ||
      (direction!=RR_AUDIO_HOST_CAPTURE && direction!=RR_AUDIO_HOST_PLAYBACK))
      return NULL;
   rr_audio_host_stream_t *s=calloc(1,sizeof(*s));
   if(!s)return NULL;
   s->driver_stream=backends[i]->open(device,direction,format);
   if(!s->driver_stream){free(s);return NULL;}
   s->backend=backends[i];
   s->capture=direction==RR_AUDIO_HOST_CAPTURE;
   live_streams[i]++;
   return s;
}
long rr_audio_host_transfer(rr_audio_host_stream_t *s,void *pcm,size_t frames) {
   if(!s || !pcm || !frames)return -1;
   return s->backend->transfer(s->driver_stream,pcm,frames,s->capture);
}
void rr_audio_host_close(rr_audio_host_stream_t *s) {
   if(!s)return;
   int i=backend_index(s->backend->name);
   s->backend->close(s->driver_stream);
   if(i>=0 && live_streams[i])live_streams[i]--;
   free(s);
}

bool rr_audio_host_load_virtual(const char *name,const char *module,
                                const char *arguments,uint32_t *index) {
   int i=backend_index(name);
   if(index)*index=UINT32_MAX;
   if(i<0 || !module || !*module || !index ||
      !backends[i]->load_virtual)return false;
   if(!backends[i]->load_virtual(module,arguments?arguments:"",index))
      return false;
   if(*index==UINT32_MAX)return false;
   live_virtuals[i]++;
   return true;
}
bool rr_audio_host_unload_virtual(const char *name,uint32_t index) {
   int i=backend_index(name);
   if(i<0 || index==UINT32_MAX || !backends[i]->unload_virtual ||
      !live_virtuals[i])return false;
   if(!backends[i]->unload_virtual(index))return false;
   live_virtuals[i]--;
   return true;
}
