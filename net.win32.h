/* SPDX-License-Identifier: MIT
 * Native UCRT64 socket adapter for the legacy int-descriptor transport API.
 * Never truncate an unrepresentable WinSock SOCKET: reject it until the
 * transport ABI is widened to uintptr_t on Windows.
 */
#ifndef RUSTYAXE_NET_WIN32_H
#define RUSTYAXE_NET_WIN32_H
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define MSG_NOSIGNAL 0
#define SOCK_NONBLOCK 0
#define SOCK_CLOEXEC 0
#define pollfd WSAPOLLFD
#define strcasecmp _stricmp
#define strncasecmp _strnicmp

static BOOL CALLBACK rr_win_start_winsock(PINIT_ONCE once, PVOID data, PVOID *context) {
   (void)once; (void)data; (void)context;
   WSADATA state;
   return WSAStartup(MAKEWORD(2, 2), &state) == 0;
}
static inline int rr_win_socket_init(void) {
   static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
   if (!InitOnceExecuteOnce(&once, rr_win_start_winsock, NULL, NULL)) {
      errno = ENETDOWN;
      return -1;
   }
   return 0;
}
static inline void rr_win_set_error(int wsa) {
   switch (wsa) {
   case WSAEWOULDBLOCK: errno = EAGAIN; break;
   case WSAEINPROGRESS: errno = EINPROGRESS; break;
   case WSAECONNREFUSED: errno = ECONNREFUSED; break;
   case WSAETIMEDOUT: errno = ETIMEDOUT; break;
   case WSAECONNRESET: errno = ECONNRESET; break;
   case WSAENETUNREACH: errno = ENETUNREACH; break;
   case WSAEHOSTUNREACH: errno = EHOSTUNREACH; break;
   case WSAEINTR: errno = EINTR; break;
   default: errno = EIO; break;
   }
}
static inline int rr_win_checked_socket(SOCKET socket) {
   if (socket == INVALID_SOCKET) {
      rr_win_set_error(WSAGetLastError());
      return -1;
   }
   if (socket > INT_MAX) {
      closesocket(socket);
      errno = EOVERFLOW;
      return -1;
   }
   return (int)socket;
}
static inline SOCKET rr_win_create_native(int family, int type, int protocol) {
   return WSASocketA(family, type, protocol, NULL, 0, WSA_FLAG_NO_HANDLE_INHERIT);
}
static inline int rr_win_socket(int family, int type, int protocol) {
   if (rr_win_socket_init() < 0) return -1;
   int fd = rr_win_checked_socket(rr_win_create_native(family, type, protocol));
   if (fd < 0) return -1;
   u_long nonblocking = 1;
   if (ioctlsocket((SOCKET)fd, FIONBIO, &nonblocking) == SOCKET_ERROR) {
      rr_win_set_error(WSAGetLastError());
      closesocket((SOCKET)fd);
      return -1;
   }
   return fd;
}
static inline int rr_win_close(int fd) {
   if (fd < 0) return 0;
   int result = closesocket((SOCKET)fd);
   if (result == SOCKET_ERROR) rr_win_set_error(WSAGetLastError());
   return result;
}
static inline int rr_win_connect(int fd, const struct sockaddr *addr, int length) {
   int result = connect((SOCKET)fd, addr, length);
   if (result == SOCKET_ERROR) {
      int code = WSAGetLastError();
      rr_win_set_error(code);
      if (code == WSAEWOULDBLOCK) errno = EINPROGRESS;
   }
   return result;
}
static inline int rr_win_poll(struct pollfd *fds, unsigned count, int timeout) {
   int result = WSAPoll(fds, (ULONG)count, timeout);
   if (result == SOCKET_ERROR) rr_win_set_error(WSAGetLastError());
   return result;
}
static inline ssize_t rr_win_send(int fd, const void *data, size_t length, int flags) {
   int count = (int)(length > INT_MAX ? INT_MAX : length);
   int n = send((SOCKET)fd, (const char *)data, count, flags & ~MSG_NOSIGNAL);
   if (n == SOCKET_ERROR) rr_win_set_error(WSAGetLastError());
   return n;
}
static inline ssize_t rr_win_recv(int fd, void *data, size_t length, int flags) {
   int count = (int)(length > INT_MAX ? INT_MAX : length);
   int n = recv((SOCKET)fd, (char *)data, count, flags);
   if (n == SOCKET_ERROR) rr_win_set_error(WSAGetLastError());
   return n;
}
static inline int rr_win_getsockopt(int fd, int level, int option, void *value, void *length) {
   int size = *(int *)length;
   int result = getsockopt((SOCKET)fd, level, option, (char *)value, &size);
   *(int *)length = size;
   if (result == SOCKET_ERROR) rr_win_set_error(WSAGetLastError());
   return result;
}
/* A pair of connected UDP loopback sockets provides the datagram semantics
 * used solely for resolver-worker notifications, without Unix socketpair(). */
static inline int rr_win_socketpair(int family, int kind, int protocol, int result[2]) {
   (void)family; (void)kind; (void)protocol;
   if (!result || rr_win_socket_init() < 0) return -1;
   result[0] = result[1] = -1;
   SOCKET a = rr_win_create_native(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
   SOCKET b = rr_win_create_native(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
   if (a == INVALID_SOCKET || b == INVALID_SOCKET || a > INT_MAX || b > INT_MAX) {
      if (a != INVALID_SOCKET) closesocket(a);
      if (b != INVALID_SOCKET) closesocket(b);
      errno = EOVERFLOW;
      return -1;
   }
   struct sockaddr_in address_a = {0}, address_b = {0};
   address_a.sin_family = address_b.sin_family = AF_INET;
   address_a.sin_addr.s_addr = address_b.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   int n = sizeof(address_a);
   if (bind(a, (const struct sockaddr *)&address_a, n) == SOCKET_ERROR ||
       bind(b, (const struct sockaddr *)&address_b, n) == SOCKET_ERROR ||
       getsockname(a, (struct sockaddr *)&address_a, &n) == SOCKET_ERROR ||
       getsockname(b, (struct sockaddr *)&address_b, &n) == SOCKET_ERROR ||
       connect(a, (const struct sockaddr *)&address_b, sizeof(address_b)) == SOCKET_ERROR ||
       connect(b, (const struct sockaddr *)&address_a, sizeof(address_a)) == SOCKET_ERROR) {
      rr_win_set_error(WSAGetLastError());
      closesocket(a);
      closesocket(b);
      return -1;
   }
   result[0] = (int)a;
   result[1] = (int)b;
   return 0;
}
/* Translate only socket calls in the transport translation units, after
 * all system headers have been included. Do not macro-override CRT files. */
#define socket(family, type, protocol) rr_win_socket((family), (type), (protocol))
#define socketpair(family, type, protocol, result) rr_win_socketpair((family), (type), (protocol), (result))
#define close(fd) rr_win_close(fd)
#define connect(fd, addr, length) rr_win_connect((fd), (addr), (length))
#define poll(fds, count, timeout) rr_win_poll((fds), (count), (timeout))
#define send(fd, data, length, flags) rr_win_send((fd), (data), (length), (flags))
#define recv(fd, data, length, flags) rr_win_recv((fd), (data), (length), (flags))
#define getsockopt(fd, level, option, value, length) rr_win_getsockopt((fd), (level), (option), (value), (length))
#endif
#endif
