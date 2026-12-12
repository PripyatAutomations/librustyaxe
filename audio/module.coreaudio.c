/* Native CoreAudio S16 interleaved host module.
 * Client/server share this backend; no GTK or Objective-C dependency.
 * SPDX-License-Identifier: MIT */
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <librustyaxe/audio.host.h>
#include <pthread.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUFFERS 4
#define RING_FRAMES 32768u
typedef struct {
   AudioQueueRef queue;
   pthread_mutex_t lock;
   pthread_cond_t ready;
   unsigned char *ring;
   size_t capacity, head, tail, used, stride;
   int input, stopped;
} stream_t;

static size_t put(stream_t *s,const unsigned char *src,size_t n) {
   if(n>s->capacity-s->used)n=s->capacity-s->used;
   n-=n%s->stride;
   for(size_t i=0;i<n;i++)s->ring[(s->head+i)%s->capacity]=src[i];
   s->head=(s->head+n)%s->capacity;s->used+=n;return n;
}
static size_t get(stream_t *s,unsigned char *dst,size_t n) {
   if(n>s->used)n=s->used;
   n-=n%s->stride;
   for(size_t i=0;i<n;i++)dst[i]=s->ring[(s->tail+i)%s->capacity];
   s->tail=(s->tail+n)%s->capacity;s->used-=n;return n;
}
static void captured(void *user,AudioQueueRef q,AudioQueueBufferRef b,
                      const AudioTimeStamp *t,UInt32 count,
                      const AudioStreamPacketDescription *packets) {
   (void)t;(void)count;(void)packets;
   stream_t *s=user;
   pthread_mutex_lock(&s->lock);
   int active=!s->stopped;
   if(active) {
      const unsigned char *p=b->mAudioData;
      size_t n=b->mAudioDataByteSize;
      /* Audio callbacks never block: discard oldest complete frames. */
      if(n>s->capacity){p+=n-s->capacity;n=s->capacity;}
      n-=n%s->stride;
      if(n>s->capacity-s->used) {
         size_t drop=n-(s->capacity-s->used);
         s->tail=(s->tail+drop)%s->capacity;s->used-=drop;
      }
      put(s,p,n);
      pthread_cond_broadcast(&s->ready);
   }
   pthread_mutex_unlock(&s->lock);
   if(active)(void)AudioQueueEnqueueBuffer(q,b,0,NULL);
}
static void rendered(void *user,AudioQueueRef q,AudioQueueBufferRef b) {
   stream_t *s=user;
   pthread_mutex_lock(&s->lock);
   int active=!s->stopped;
   if(active) {
      size_t n=get(s,b->mAudioData,b->mAudioDataBytesCapacity);
      if(n<b->mAudioDataBytesCapacity)
         memset((unsigned char *)b->mAudioData+n,0,b->mAudioDataBytesCapacity-n);
      b->mAudioDataByteSize=b->mAudioDataBytesCapacity;
      pthread_cond_broadcast(&s->ready);
   }
   pthread_mutex_unlock(&s->lock);
   if(active)(void)AudioQueueEnqueueBuffer(q,b,0,NULL);
}
static void interrupt_stream(void *opaque) {
   stream_t *s=opaque;
   if(!s)return;
   pthread_mutex_lock(&s->lock);
   s->stopped=1;
   pthread_cond_broadcast(&s->ready);
   pthread_mutex_unlock(&s->lock);
}
static void close_stream(void *opaque) {
   stream_t *s=opaque;
   if(!s)return;
   interrupt_stream(s);
   if(s->queue) {
      (void)AudioQueueStop(s->queue,true);
      (void)AudioQueueDispose(s->queue,true);
   }
   pthread_cond_destroy(&s->ready);
   pthread_mutex_destroy(&s->lock);
   free(s->ring);free(s);
}
static void *open_stream(const char *device,rr_audio_host_direction_t direction,
                         const rr_audio_host_pcm_format_t *fmt) {
   if(!fmt || fmt->sample_rate<8000 || fmt->sample_rate>192000 ||
      fmt->channels<1 || fmt->channels>8 ||
      (direction!=RR_AUDIO_HOST_CAPTURE && direction!=RR_AUDIO_HOST_PLAYBACK))return NULL;
   stream_t *s=calloc(1,sizeof(*s));
   if(!s)return NULL;
   s->input=direction==RR_AUDIO_HOST_CAPTURE;
   s->stride=fmt->channels*2u;
   s->capacity=RING_FRAMES*s->stride;
   s->ring=calloc(1,s->capacity);
   if(!s->ring){free(s);return NULL;}
   if(pthread_mutex_init(&s->lock,NULL)){free(s->ring);free(s);return NULL;}
   if(pthread_cond_init(&s->ready,NULL)){
      pthread_mutex_destroy(&s->lock);free(s->ring);free(s);return NULL;
   }
   AudioStreamBasicDescription desc={0};
   desc.mSampleRate=fmt->sample_rate;
   desc.mFormatID=kAudioFormatLinearPCM;
   desc.mFormatFlags=kLinearPCMFormatFlagIsSignedInteger|kLinearPCMFormatFlagIsPacked;
   desc.mBitsPerChannel=16;
   desc.mChannelsPerFrame=fmt->channels;
   desc.mFramesPerPacket=1;
   desc.mBytesPerFrame=(UInt32)s->stride;
   desc.mBytesPerPacket=desc.mBytesPerFrame;
   OSStatus err=s->input?
      AudioQueueNewInput(&desc,captured,s,NULL,NULL,0,&s->queue):
      AudioQueueNewOutput(&desc,rendered,s,NULL,NULL,0,&s->queue);
   if(err||!s->queue)goto failed;
   if(device && *device && strcmp(device,"default")) {
      CFStringRef uid=CFStringCreateWithCString(kCFAllocatorDefault,device,kCFStringEncodingUTF8);
      if(!uid)goto failed;
      err=AudioQueueSetProperty(s->queue,kAudioQueueProperty_CurrentDevice,&uid,sizeof(uid));
      CFRelease(uid);
      if(err)goto failed;
   }
   UInt32 bytes=(fmt->sample_rate/50u)*desc.mBytesPerFrame;
   if(bytes<desc.mBytesPerFrame*64u)bytes=desc.mBytesPerFrame*64u;
   for(unsigned i=0;i<BUFFERS;i++) {
      AudioQueueBufferRef b=NULL;
      if(AudioQueueAllocateBuffer(s->queue,bytes,&b)!=noErr)goto failed;
      if(!s->input) {
         memset(b->mAudioData,0,bytes);
         b->mAudioDataByteSize=bytes;
      }
      if(AudioQueueEnqueueBuffer(s->queue,b,0,NULL)!=noErr)goto failed;
   }
   if(AudioQueueStart(s->queue,NULL)!=noErr)goto failed;
   return s;
failed:
   close_stream(s);
   return NULL;
}
static long transfer_stream(void *opaque,void *pcm,size_t frames,bool capture) {
   stream_t *s=opaque;
   if(!s || !pcm || capture!=!!s->input || !frames)return -1;
   if(frames>RING_FRAMES)frames=RING_FRAMES;
   pthread_mutex_lock(&s->lock);
   if(!s->stopped && (capture?s->used==0:s->used==s->capacity)) {
      struct timespec end;
      clock_gettime(CLOCK_REALTIME,&end);
      end.tv_nsec+=20000000L;
      if(end.tv_nsec>=1000000000L){end.tv_sec++;end.tv_nsec-=1000000000L;}
      (void)pthread_cond_timedwait(&s->ready,&s->lock,&end);
   }
   if(s->stopped){pthread_mutex_unlock(&s->lock);return -1;}
   size_t n=capture?get(s,pcm,frames*s->stride):put(s,pcm,frames*s->stride);
   pthread_mutex_unlock(&s->lock);
   return (long)(n/s->stride);
}
static void utf8(CFStringRef s,char *dst,size_t cap) {
   if(!cap)return;
   dst[0]=0;
   if(s)(void)CFStringGetCString(s,dst,(CFIndex)cap,kCFStringEncodingUTF8);
}
static void device_row(AudioObjectID id,AudioObjectPropertyScope scope,
                       const char *direction,rr_audio_host_visit_fn cb,void *user) {
   AudioObjectPropertyAddress streams={kAudioDevicePropertyStreams,scope,kAudioObjectPropertyElementMain};
   UInt32 bytes=0;
   if(AudioObjectGetPropertyDataSize(id,&streams,0,NULL,&bytes)!=noErr || !bytes)return;
   rr_audio_host_device_t row={0};
   snprintf(row.backend,sizeof(row.backend),"coreaudio");
   snprintf(row.direction,sizeof(row.direction),"%s",direction);
   snprintf(row.state,sizeof(row.state),"available");
   AudioObjectPropertyAddress address={kAudioDevicePropertyDeviceUID,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
   CFStringRef name=NULL;bytes=sizeof(name);
   if(AudioObjectGetPropertyData(id,&address,0,NULL,&bytes,&name)!=noErr)return;
   utf8(name,row.name,sizeof(row.name));
   if(name)CFRelease(name);
   if(!row.name[0])return;
   address.mSelector=kAudioObjectPropertyName;name=NULL;bytes=sizeof(name);
   if(AudioObjectGetPropertyData(id,&address,0,NULL,&bytes,&name)==noErr) {
      utf8(name,row.description,sizeof(row.description));
      if(name)CFRelease(name);
   }
   if(!row.description[0])snprintf(row.description,sizeof(row.description),"%s",row.name);
   cb(&row,user);
}
static void enumerate(rr_audio_host_visit_fn cb,void *user) {
   if(!cb)return;
   AudioObjectPropertyAddress all={kAudioHardwarePropertyDevices,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
   UInt32 bytes=0;
   if(AudioObjectGetPropertyDataSize(kAudioObjectSystemObject,&all,0,NULL,&bytes)!=noErr)return;
   UInt32 count=bytes/sizeof(AudioObjectID);
   if(!count || count>4096)return;
   AudioObjectID *ids=calloc(count,sizeof(*ids));
   if(!ids)return;
   if(AudioObjectGetPropertyData(kAudioObjectSystemObject,&all,0,NULL,&bytes,ids)==noErr) {
      for(UInt32 i=0;i<count;i++) {
         device_row(ids[i],kAudioObjectPropertyScopeInput,"capture",cb,user);
         device_row(ids[i],kAudioObjectPropertyScopeOutput,"playback",cb,user);
      }
   }
   free(ids);
}
static const rr_audio_host_backend_t backend={
   .abi_version=RR_AUDIO_HOST_ABI,.name="coreaudio",
   .enumerate=enumerate,.open=open_stream,.transfer=transfer_stream,
   .close=close_stream,.interrupt=interrupt_stream
};
bool rr_module_init(void){return rr_audio_host_register(&backend);}
void rr_module_shutdown(void){rr_audio_host_unregister(&backend);}
bool rr_module_can_unload(void){return rr_audio_host_can_unload("coreaudio");}
