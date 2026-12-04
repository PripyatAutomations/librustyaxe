// SPDX-License-Identifier: MIT
/* Optional native ALSA catalog backend; no ALSA dependency in libaxe core. */
#include <librustyaxe/audio.host.h>
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <string.h>
static void enumerate_alsa(rr_audio_host_visit_fn visit,void *user) {
   if(!visit)return;
   void **hints=NULL;
   if(snd_device_name_hint(-1,"pcm",&hints)<0 || !hints)return;
   unsigned total=0;
   for(void **it=hints;*it && total<512;it++) {
      char *name=snd_device_name_get_hint(*it,"NAME");
      char *description=snd_device_name_get_hint(*it,"DESC");
      char *direction=snd_device_name_get_hint(*it,"IOID");
      if(name && *name) {
         rr_audio_host_device_t device={0};
         snprintf(device.backend,sizeof(device.backend),"alsa");
         snprintf(device.name,sizeof(device.name),"%s",name);
         snprintf(device.description,sizeof(device.description),"%s",
                  description?description:name);
         snprintf(device.state,sizeof(device.state),"available");
         if(!direction || !strcmp(direction,"Input")) {
            snprintf(device.direction,sizeof(device.direction),"capture");
            visit(&device,user);
            total++;
         }
         if((!direction || !strcmp(direction,"Output")) && total<512) {
            snprintf(device.direction,sizeof(device.direction),"playback");
            visit(&device,user);
            total++;
         }
      }
      free(name);free(description);free(direction);
   }
   snd_device_name_free_hint(hints);
}
static const rr_audio_host_backend_t backend={
   .abi_version=RR_AUDIO_HOST_ABI,.name="alsa",.enumerate=enumerate_alsa
};
bool rr_module_init(void) {return rr_audio_host_register(&backend);}
void rr_module_shutdown(void) {rr_audio_host_unregister(&backend);}
