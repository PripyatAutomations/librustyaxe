//      This is part of rustyrig-fw. https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
#include "reactor.glib.h"
#ifndef _WIN32
#include <glib-unix.h>
#else
#include <winsock2.h>
#include <windows.h>
#include <io.h>
#include <stdint.h>
#endif
#include <stdlib.h>

struct rr_reactor_watch {
   GSource *source;
   rr_reactor_ready_fn callback;
   void *context;
#ifdef _WIN32
   gint fd;
#endif
};

#ifdef _WIN32
static gboolean rr_reactor_fd_cb(GIOChannel *channel, GIOCondition events, gpointer arg) {
   (void)channel;
   rr_reactor_watch_t *watch = arg;
   return watch->callback(watch->fd, events, watch->context) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* GLib's Win32 socket GIOChannel does not accept CRT pipe descriptors.
 * fwdsp stdin/stdout/stderr use ordinary inherited Windows pipes: probe
 * those with PeekNamedPipe before calling the shared readiness callback.
 * Never issue a blocking read on a quiet audio worker. */
static gboolean rr_reactor_pipe_cb(gpointer arg) {
   rr_reactor_watch_t *watch = arg;
   intptr_t raw = _get_osfhandle(watch->fd);
   if (raw == -1) {
      return watch->callback(watch->fd, G_IO_NVAL, watch->context) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
   }
   DWORD available = 0;
   if (!PeekNamedPipe((HANDLE)raw, NULL, 0, NULL, &available, NULL)) {
      DWORD error = GetLastError();
      GIOCondition event = error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED ||
                           error == ERROR_HANDLE_EOF ? G_IO_HUP : G_IO_ERR;
      return watch->callback(watch->fd, event, watch->context) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
   }
   if (!available) {
      return G_SOURCE_CONTINUE;
   }
   return watch->callback(watch->fd, G_IO_IN, watch->context) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}
#else
static gboolean rr_reactor_fd_cb(gint fd, GIOCondition events, gpointer arg) {
   rr_reactor_watch_t *watch = arg;

   return watch->callback(fd, events, watch->context) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}
#endif

rr_reactor_watch_t *rr_reactor_watch_fd(GMainContext *loop, int fd, GIOCondition interests, rr_reactor_ready_fn callback, void *context) {
   if (fd < 0 || !callback || !(interests & (G_IO_IN | G_IO_OUT))) {
      return NULL;
   }
   rr_reactor_watch_t *watch = calloc(1, sizeof(*watch));

   if (!watch) {
      return NULL;
   }
   watch->callback = callback;
   watch->context = context;
#ifdef _WIN32
   watch->fd = fd;
   intptr_t raw = _get_osfhandle(fd);
   bool pipe = raw != -1 && GetFileType((HANDLE)raw) == FILE_TYPE_PIPE;
   if (pipe && (interests & G_IO_IN) && !(interests & G_IO_OUT)) {
      watch->source = g_timeout_source_new(10);
   } else {
      /* Native socket descriptors retain the GLib socket event backend. */
      GIOChannel *channel = g_io_channel_win32_new_socket(fd);
      watch->source = channel ? g_io_create_watch(channel,
                          interests | G_IO_ERR | G_IO_HUP | G_IO_NVAL) : NULL;
      if (channel) {
         g_io_channel_unref(channel);
      }
   }
#else
   watch->source = g_unix_fd_source_new(fd, interests | G_IO_ERR | G_IO_HUP | G_IO_NVAL);
#endif

   if (!watch->source) {
      free(watch);

      return NULL;
   }
#ifdef _WIN32
   if (pipe && (interests & G_IO_IN) && !(interests & G_IO_OUT)) {
      g_source_set_callback(watch->source, rr_reactor_pipe_cb, watch, free);
   } else {
      g_source_set_callback(watch->source, (GSourceFunc)(void (*)(void))rr_reactor_fd_cb, watch, free);
   }
#else
   g_source_set_callback(watch->source, (GSourceFunc)(void (*)(void))rr_reactor_fd_cb, watch, free);
#endif

   if (!g_source_attach(watch->source, loop)) {
      g_source_destroy(watch->source);
      g_source_unref(watch->source);

      return NULL;
   }
   g_source_unref(watch->source);

   return watch;
}

/* Calling cancel during a live callback is supported. Once the callback returns false or cancel is called, the watch pointer must not be reused. */
void rr_reactor_watch_cancel(rr_reactor_watch_t *watch) {
   if (watch) {
      g_source_destroy(watch->source);
   }
}

void rr_reactor_dispatch_ready(GMainContext *loop) {
   GMainContext *ctx = loop ? loop : g_main_context_default();

   /* Bound dispatch so a busy mesh socket cannot starve the client loop. */
   for (unsigned i = 0; i < 64 && g_main_context_pending(ctx); ++i) {
      g_main_context_iteration(ctx, FALSE);
   }
}
