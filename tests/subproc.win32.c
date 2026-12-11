/* SPDX-License-Identifier: MIT */
/* Native UCRT64 integration: verify CRT fd 3 survives CreateProcessW,
 * separate stdin/stdout/stderr, and child reaping. No POSIX runtime. */
#ifdef _WIN32
#include <assert.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <glib.h>
#include <librustyaxe/subproc.h>

static const unsigned char control_packet[8] =
   {0x00, 0x0d, 0x0a, 0x1a, 0xff, 0x80, 0x42, 0x00};
static const unsigned char output_packet[6] =
   {0x0d, 0x0a, 0x1a, 0x00, 0xff, 0x7f};

static bool read_exact(int fd, char *out, unsigned amount) {
   intptr_t raw = _get_osfhandle(fd);
   for (unsigned tries = 0; tries < 400; tries++) {
      DWORD ready = 0;
      if (!PeekNamedPipe((HANDLE)raw, NULL, 0, NULL, &ready, NULL)) {
         return false;
      }
      if (ready >= amount) {
         return _read(fd, out, amount) == (int)amount;
      }
      Sleep(5);
   }
   return false;
}
int main(int argc, char **argv) {
   if (argc > 1 && !strcmp(argv[1], "--child")) {
      /* fwdsp explicitly selects binary mode for UCRT fd 0-3. */
      for (int fd = 0; fd <= 3; fd++) {
         if (_setmode(fd, _O_BINARY) < 0) {
            return 10;
         }
      }
      unsigned char input[8] = {0};
      if (_read(3, input, 8) != 8 || memcmp(input, control_packet, 8)) {
         return 11;
      }
      if (_write(1, output_packet, 6) != 6 || _write(2, output_packet, 6) != 6) {
         return 12;
      }
      return 7;
   }

   int in[2], out[2], err[2], ctl[2];
   assert(!_pipe(in, 4096, _O_BINARY | _O_NOINHERIT));
   assert(!_pipe(out, 4096, _O_BINARY | _O_NOINHERIT));
   assert(!_pipe(err, 4096, _O_BINARY | _O_NOINHERIT));
   assert(!_pipe(ctl, 4096, _O_BINARY | _O_NOINHERIT));

   wchar_t module[32768];
   DWORD length = GetModuleFileNameW(NULL, module, G_N_ELEMENTS(module));
   assert(length && length < G_N_ELEMENTS(module));
   char *program = g_utf16_to_utf8((const gunichar2 *)module, -1, NULL, NULL, NULL);
   assert(program);
   const char *child_argv[] = {program, "--child", NULL};
   subproc_fd_t map[] = {{in[0], 0}, {out[1], 1}, {err[1], 2}, {ctl[0], 3}};
   subproc_t child = SUBPROC_INIT;
   assert(subproc_spawn_fds(&child, program, child_argv, map, G_N_ELEMENTS(map), NULL, 0));
   assert(child.pid > 0 && child.running && child.native_handle);
   /* Child inherits only its explicitly mapped duplicate HANDLEs. */
   _close(in[0]); _close(out[1]); _close(err[1]); _close(ctl[0]);
   assert(_write(ctl[1], control_packet, 8) == 8);
   char buffer[8] = {0};
   assert(read_exact(out[0], buffer, 6) && !memcmp(buffer, output_packet, 6));
   assert(read_exact(err[0], buffer, 6) && !memcmp(buffer, output_packet, 6));
   _close(in[1]); _close(out[0]); _close(err[0]); _close(ctl[1]);
   int status = 0;
   bool exited = false;
   for (unsigned i = 0; i < 400; i++) {
      if (subproc_reap(&child, &status)) {
         exited = true;
         break;
      }
      Sleep(5);
   }
   assert(exited && (status >> 8) == 7);
   assert(subproc_stop(&child, 0));
   assert(!child.native_handle && child.pid == -1);
   g_free(program);
   puts("PASS: native UCRT64 fd 0/1/2/3 inheritance, binary IPC and child lifecycle");
   return 0;
}
#endif
