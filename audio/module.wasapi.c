/* Native Windows WASAPI audio backend for the shared RustyAxe host ABI.
 * Shared-mode, S16 interleaved PCM with Windows' system resampling.
 * SPDX-License-Identifier: MIT */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
/* MinGW does not ship the Core Audio GUID definitions in libuuid. */
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <librustyaxe/audio.host.h>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

typedef struct {
   IMMDevice *device;
   IAudioClient *client;
   IAudioCaptureClient *capture;
   IAudioRenderClient *render;
   HANDLE wake;
   UINT32 buffer_frames;
   unsigned channels;
   rr_audio_host_direction_t direction;
   volatile LONG stop;
   int com_initialized;
   BYTE *pending;
   UINT32 pending_frames;
   UINT32 pending_offset;
} wasapi_stream_t;

static wchar_t *wide(const char *s) {
   if (!s || !*s) return NULL;
   int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
   if (!n) return NULL;
   wchar_t *out = calloc((size_t)n, sizeof(*out));
   if (out && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, n)) {
      free(out);
      return NULL;
   }
   return out;
}
static void utf8(char *out, size_t len, const wchar_t *s) {
   if (!out || !len) return;
   out[0] = 0;
   if (!s) return;
   int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
   if (n <= 0 || (size_t)n > len) return;
   WideCharToMultiByte(CP_UTF8, 0, s, -1, out, (int)len, NULL, NULL);
}
static void enumerate_flow(IMMDeviceEnumerator *e, EDataFlow flow,
                           const char *direction, rr_audio_host_visit_fn visit, void *user) {
   IMMDeviceCollection *list = NULL;
   if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(e, flow, DEVICE_STATE_ACTIVE, &list))) return;
   UINT count = 0;
   IMMDeviceCollection_GetCount(list, &count);
   if (count > 256) count = 256;
   for (UINT i = 0; i < count; i++) {
      IMMDevice *dev = NULL;
      LPWSTR id = NULL;
      IPropertyStore *props = NULL;
      PROPVARIANT name;
      PropVariantInit(&name);
      if (FAILED(IMMDeviceCollection_Item(list, i, &dev))) continue;
      rr_audio_host_device_t row = {0};
      snprintf(row.backend, sizeof(row.backend), "wasapi");
      snprintf(row.direction, sizeof(row.direction), "%s", direction);
      snprintf(row.state, sizeof(row.state), "available");
      if (SUCCEEDED(IMMDevice_GetId(dev, &id))) utf8(row.name, sizeof(row.name), id);
      if (SUCCEEDED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &props)) &&
          SUCCEEDED(IPropertyStore_GetValue(props, &PKEY_Device_FriendlyName, &name)) &&
          name.vt == VT_LPWSTR)
         utf8(row.description, sizeof(row.description), name.pwszVal);
      if (!row.description[0]) snprintf(row.description, sizeof(row.description), "%s", row.name);
      if (row.name[0]) visit(&row, user);
      PropVariantClear(&name);
      if (props) IPropertyStore_Release(props);
      if (id) CoTaskMemFree(id);
      IMMDevice_Release(dev);
   }
   IMMDeviceCollection_Release(list);
}
static void wasapi_enumerate(rr_audio_host_visit_fn visit, void *user) {
   if (!visit) return;
   HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
   if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return;
   IMMDeviceEnumerator *e = NULL;
   if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                   &IID_IMMDeviceEnumerator, (void **)&e))) {
      enumerate_flow(e, eCapture, "capture", visit, user);
      enumerate_flow(e, eRender, "playback", visit, user);
      IMMDeviceEnumerator_Release(e);
   }
   if (SUCCEEDED(hr)) CoUninitialize();
}
static void wasapi_close(void *opaque) {
   wasapi_stream_t *s = opaque;
   if (!s) return;
   InterlockedExchange(&s->stop, 1);
   if (s->client) IAudioClient_Stop(s->client);
   if (s->capture) IAudioCaptureClient_Release(s->capture);
   if (s->render) IAudioRenderClient_Release(s->render);
   if (s->client) IAudioClient_Release(s->client);
   if (s->device) IMMDevice_Release(s->device);
   if (s->wake) CloseHandle(s->wake);
   free(s->pending);
   if (s->com_initialized) CoUninitialize();
   free(s);
}
static void *wasapi_open(const char *id, rr_audio_host_direction_t direction,
                         const rr_audio_host_pcm_format_t *fmt) {
   if (!fmt || fmt->sample_rate < 8000 || fmt->sample_rate > 192000 ||
       fmt->channels < 1 || fmt->channels > 8) return NULL;
   wasapi_stream_t *s = calloc(1, sizeof(*s));
   if (!s) return NULL;
   s->direction = direction;
   s->channels = fmt->channels;
   HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
   if (FAILED(hr)) { free(s); return NULL; }
   s->com_initialized = 1;
   IMMDeviceEnumerator *e = NULL;
   if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                               &IID_IMMDeviceEnumerator, (void **)&e))) goto fail;
   EDataFlow flow = direction == RR_AUDIO_HOST_CAPTURE ? eCapture : eRender;
   if (!id || !*id || !strcmp(id, "default")) {
      hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, flow, eConsole, &s->device);
   } else {
      wchar_t *name = wide(id);
      hr = name ? IMMDeviceEnumerator_GetDevice(e, name, &s->device) : E_INVALIDARG;
      free(name);
   }
   IMMDeviceEnumerator_Release(e);
   if (FAILED(hr)) goto fail;
   hr = IMMDevice_Activate(s->device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&s->client);
   if (FAILED(hr)) goto fail;
   WAVEFORMATEX wave = {0};
   wave.wFormatTag = WAVE_FORMAT_PCM;
   wave.nChannels = (WORD)fmt->channels;
   wave.nSamplesPerSec = fmt->sample_rate;
   wave.wBitsPerSample = 16;
   wave.nBlockAlign = (WORD)(fmt->channels * 2);
   wave.nAvgBytesPerSec = fmt->sample_rate * wave.nBlockAlign;
   hr = IAudioClient_Initialize(s->client, AUDCLNT_SHAREMODE_SHARED,
      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
      1000000, 0, &wave, NULL);
   if (FAILED(hr)) goto fail;
   if (FAILED(IAudioClient_GetBufferSize(s->client, &s->buffer_frames))) goto fail;
   hr = direction == RR_AUDIO_HOST_CAPTURE ?
      IAudioClient_GetService(s->client, &IID_IAudioCaptureClient, (void **)&s->capture) :
      IAudioClient_GetService(s->client, &IID_IAudioRenderClient, (void **)&s->render);
   if (FAILED(hr) || FAILED(IAudioClient_Start(s->client))) goto fail;
   s->wake = CreateEventA(NULL, TRUE, FALSE, NULL);
   return s;
fail:
   wasapi_close(s);
   return NULL;
}
static long wasapi_transfer(void *opaque, void *pcm, size_t frames, bool capture) {
   wasapi_stream_t *s = opaque;
   if (!s || !pcm || !frames || capture != (s->direction == RR_AUDIO_HOST_CAPTURE) ||
       InterlockedCompareExchange(&s->stop, 0, 0)) return -1;
   if (frames > s->buffer_frames) frames = s->buffer_frames;
   DWORD deadline = GetTickCount() + 40;
   if (capture) {
      for (;;) {
         if (s->pending_offset < s->pending_frames) {
            UINT32 n = s->pending_frames - s->pending_offset;
            if (n > frames) n = (UINT32)frames;
            memcpy(pcm, s->pending + (size_t)s->pending_offset * s->channels * 2,
                   (size_t)n * s->channels * 2);
            s->pending_offset += n;
            return n;
         }
         UINT32 packet = 0;
         if (FAILED(IAudioCaptureClient_GetNextPacketSize(s->capture, &packet))) return -1;
         if (packet) {
            BYTE *data = NULL;
            UINT32 length = 0;
            DWORD flags = 0;
            if (FAILED(IAudioCaptureClient_GetBuffer(s->capture, &data, &length, &flags, NULL, NULL))) return -1;
            size_t size = (size_t)length * s->channels * 2;
            BYTE *copy = realloc(s->pending, size);
            if (!copy) {
               IAudioCaptureClient_ReleaseBuffer(s->capture, length);
               return -1;
            }
            s->pending = copy;
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) memset(copy, 0, size);
            else memcpy(copy, data, size);
            s->pending_frames = length;
            s->pending_offset = 0;
            IAudioCaptureClient_ReleaseBuffer(s->capture, length);
            continue;
         }
         if (GetTickCount() >= deadline || InterlockedCompareExchange(&s->stop, 0, 0)) return 0;
         WaitForSingleObject(s->wake, 5);
      }
   }
   for (;;) {
      UINT32 padding = 0;
      if (FAILED(IAudioClient_GetCurrentPadding(s->client, &padding))) return -1;
      UINT32 free_frames = s->buffer_frames > padding ? s->buffer_frames - padding : 0;
      if (free_frames) {
         UINT32 n = free_frames < frames ? free_frames : (UINT32)frames;
         BYTE *target = NULL;
         if (FAILED(IAudioRenderClient_GetBuffer(s->render, n, &target))) return -1;
         memcpy(target, pcm, (size_t)n * s->channels * 2);
         if (FAILED(IAudioRenderClient_ReleaseBuffer(s->render, n, 0))) return -1;
         return n;
      }
      if (GetTickCount() >= deadline || InterlockedCompareExchange(&s->stop, 0, 0)) return 0;
      WaitForSingleObject(s->wake, 5);
   }
}
static void wasapi_interrupt(void *opaque) {
   wasapi_stream_t *s = opaque;
   if (s) {
      InterlockedExchange(&s->stop, 1);
      if (s->wake) SetEvent(s->wake);
   }
}
static const rr_audio_host_backend_t backend = {
   .abi_version = RR_AUDIO_HOST_ABI, .name = "wasapi",
   .enumerate = wasapi_enumerate, .open = wasapi_open,
   .transfer = wasapi_transfer, .close = wasapi_close,
   .interrupt = wasapi_interrupt
};
bool rr_module_init(void) { return rr_audio_host_register(&backend); }
void rr_module_shutdown(void) { rr_audio_host_unregister(&backend); }
bool rr_module_can_unload(void) { return rr_audio_host_can_unload("wasapi"); }
