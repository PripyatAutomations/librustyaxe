// SPDX-License-Identifier: MIT
/* Optional PulseAudio/PipeWire-Pulse backend: bounded read-only inventory.
 * A system/service account must never autospawn a private audio daemon. */
#include <librustyaxe/audio.host.h>
#include <pulse/pulseaudio.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
typedef struct {
   rr_audio_host_visit_fn visit;
   void *user;
   unsigned pending,emitted;
} scan_t;
static void emit_device(scan_t *scan,const char *direction,const char *name,
                        const char *description,const char *state) {
   if(!scan->visit || !name || !*name || scan->emitted>=512)return;
   rr_audio_host_device_t device={0};
   snprintf(device.backend,sizeof(device.backend),"pulse");
   snprintf(device.direction,sizeof(device.direction),"%s",direction);
   snprintf(device.name,sizeof(device.name),"%s",name);
   snprintf(device.description,sizeof(device.description),"%s",
      description?description:name);
   snprintf(device.state,sizeof(device.state),"%s",state);
   scan->visit(&device,scan->user);
   scan->emitted++;
}
static void on_source(pa_context *ctx,const pa_source_info *info,int eol,
                      void *user) {
   (void)ctx;
   scan_t *scan=user;
   if(eol) {if(scan->pending)scan->pending--;return;}
   if(!info || info->monitor_of_sink!=PA_INVALID_INDEX)return;
   emit_device(scan,"capture",info->name,info->description,
      info->state==PA_SOURCE_RUNNING?"running":
      info->state==PA_SOURCE_SUSPENDED?"suspended":"idle");
}
static void on_sink(pa_context *ctx,const pa_sink_info *info,int eol,
                    void *user) {
   (void)ctx;
   scan_t *scan=user;
   if(eol) {if(scan->pending)scan->pending--;return;}
   if(!info)return;
   emit_device(scan,"playback",info->name,info->description,
      info->state==PA_SINK_RUNNING?"running":
      info->state==PA_SINK_SUSPENDED?"suspended":"idle");
}
static void on_card(pa_context *ctx,const pa_card_info *info,int eol,
                    void *user) {
   (void)ctx;
   scan_t *scan=user;
   if(eol) {if(scan->pending)scan->pending--;return;}
   if(!info)return;
   const char *description=info->proplist?
      pa_proplist_gets(info->proplist,PA_PROP_DEVICE_DESCRIPTION):NULL;
   emit_device(scan,"card",info->name,description,"available");
}
static long long milliseconds(void) {
   struct timespec t={0};
   clock_gettime(CLOCK_MONOTONIC,&t);
   return (long long)t.tv_sec*1000+t.tv_nsec/1000000;
}
static void enumerate_pulse(rr_audio_host_visit_fn visit,void *user) {
   if(!visit)return;
   pa_mainloop *loop=pa_mainloop_new();
   if(!loop)return;
   pa_context *ctx=pa_context_new(pa_mainloop_get_api(loop),
                                  "RustyAxe audio device discovery");
   if(!ctx) {pa_mainloop_free(loop);return;}
   if(pa_context_connect(ctx,NULL,PA_CONTEXT_NOAUTOSPAWN,NULL)>=0) {
      long long deadline=milliseconds()+800;
      while(milliseconds()<deadline) {
         if(pa_mainloop_iterate(loop,0,NULL)<0)break;
         pa_context_state_t s=pa_context_get_state(ctx);
         if(s==PA_CONTEXT_READY) {
            scan_t scan={.visit=visit,.user=user};
            pa_operation *ops[3]={
               pa_context_get_source_info_list(ctx,on_source,&scan),
               pa_context_get_sink_info_list(ctx,on_sink,&scan),
               pa_context_get_card_info_list(ctx,on_card,&scan)
            };
            for(unsigned i=0;i<3;i++)
               if(ops[i]) {scan.pending++;pa_operation_unref(ops[i]);}
            deadline=milliseconds()+1200;
            while(scan.pending && milliseconds()<deadline) {
               if(pa_mainloop_iterate(loop,0,NULL)<0)break;
               if(pa_context_get_state(ctx)!=PA_CONTEXT_READY)break;
               usleep(10000);
            }
            /* Disconnect before scan's stack storage is released. */
            break;
         }
         if(s==PA_CONTEXT_FAILED || s==PA_CONTEXT_TERMINATED)break;
         usleep(10000);
      }
   }
   pa_context_disconnect(ctx);
   pa_context_unref(ctx);
   pa_mainloop_free(loop);
}
static const rr_audio_host_backend_t backend={
   .abi_version=RR_AUDIO_HOST_ABI,.name="pulse",.enumerate=enumerate_pulse
};
bool rr_module_init(void) {return rr_audio_host_register(&backend);}
void rr_module_shutdown(void) {rr_audio_host_unregister(&backend);}
