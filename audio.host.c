// SPDX-License-Identifier: MIT
#include <librustyaxe/audio.host.h>
#include <string.h>
/* Registration is owned by the host event thread. Backends must unregister
 * during rr_module_shutdown before dlclose can unmap their callbacks. */
#define RR_AUDIO_MAX_BACKENDS 8
static const rr_audio_host_backend_t *backends[RR_AUDIO_MAX_BACKENDS];
bool rr_audio_host_register(const rr_audio_host_backend_t *backend) {
   if(!backend || backend->abi_version!=RR_AUDIO_HOST_ABI ||
      !backend->name || !*backend->name || !backend->enumerate)return false;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i] && !strcmp(backends[i]->name,backend->name))return false;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(!backends[i]) {backends[i]=backend;return true;}
   return false;
}
void rr_audio_host_unregister(const rr_audio_host_backend_t *backend) {
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i]==backend)backends[i]=NULL;
}
bool rr_audio_host_available(const char *name) {
   if(!name)return false;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i] && !strcmp(backends[i]->name,name))return true;
   return false;
}
void rr_audio_host_enumerate(rr_audio_host_visit_fn visit,void *user) {
   if(!visit)return;
   for(unsigned i=0;i<RR_AUDIO_MAX_BACKENDS;i++)
      if(backends[i])backends[i]->enumerate(visit,user);
}
