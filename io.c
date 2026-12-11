//
// librustyaxe/io.c: Some io wrappers intended to smooth the porting to windows soon....
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
//
// IO abstraction
//    We use backends in socket.c, serial.c, and friends to support this
//
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <io.h>
#include <limits.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#endif
#include <librustyaxe/core.h>
/* The parent-tree build historically exposed protocol declarations here. The standalone utility library must not depend on librrprotocol. */
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

int rr_io_open(rr_io_context_t *ctx, rr_io_type_t type, const char *path, int port) {
   if (!ctx) {
      return -1;
   }
   ctx->type = type;

   switch (type) {
      case INPUT_SOCKET: {
#ifdef _WIN32
         if (!rr_io_init()) return -1;
#endif
         ctx->fd = socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
         if ((SOCKET)ctx->fd == INVALID_SOCKET) {
#else
         if (ctx->fd < 0) {
#endif
            return -1;
         }
         struct sockaddr_in server_addr;
         memset(&server_addr, 0, sizeof(server_addr));
         server_addr.sin_family = AF_INET;
         server_addr.sin_port = htons(port);

         if (inet_pton(AF_INET, path, &server_addr.sin_addr) <= 0) {
#ifdef _WIN32
            closesocket((SOCKET)ctx->fd);
#else
            close(ctx->fd);
#endif

            return -1;
         }

         if (connect(ctx->fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
#ifdef _WIN32
            closesocket((SOCKET)ctx->fd);
#else
            close(ctx->fd);
#endif

            return -1;
         }
         break;
      }
      case INPUT_DEVICE:
      case INPUT_PIPE: {
         ctx->fd = open(path, O_RDWR); // O_RDWR for read/write capability

         if (ctx->fd < 0) {
            return -1;
         }
         break;
      }
      default: {
         return -1;
      }
   }

   return 0;
}

ssize_t rr_io_read(rr_io_context_t *ctx, char *buffer, size_t len) {
   if (!ctx || ctx->fd < 0 || !buffer) {
      return -1;
   }

#ifdef _WIN32
   if (ctx->type == INPUT_SOCKET)
      return recv((SOCKET)ctx->fd, buffer, (int)(len > INT_MAX ? INT_MAX : len), 0);
   return _read((int)ctx->fd, buffer, (unsigned)(len > UINT_MAX ? UINT_MAX : len));
#else
   return read(ctx->fd, buffer, len);
#endif
}

ssize_t rr_io_write(rr_io_context_t *ctx, const char *buffer, size_t len) {
   if (!ctx || ctx->fd < 0) {
      return -1;
   }

#ifdef _WIN32
   if (ctx->type == INPUT_SOCKET)
      return send((SOCKET)ctx->fd, buffer, (int)(len > INT_MAX ? INT_MAX : len), 0);
   return _write((int)ctx->fd, buffer, (unsigned)(len > UINT_MAX ? UINT_MAX : len));
#else
   return write(ctx->fd, buffer, len);
#endif
}

void rr_io_close(rr_io_context_t *ctx) {
   if (ctx && ctx->fd >= 0) {
#ifdef _WIN32
      if (ctx->type == INPUT_SOCKET)
         closesocket((SOCKET)ctx->fd);
      else
         _close((int)ctx->fd);
#else
      close(ctx->fd);
#endif
      ctx->fd = -1;
   }
}

bool rr_io_init(void) {
#ifdef _WIN32
   WSADATA data;
   return WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
   return false;
#endif
}
