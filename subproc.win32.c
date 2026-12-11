// SPDX-License-Identifier: MIT
/* Native Windows child processes with explicitly inherited stdio handles.
 * Arbitrary Unix fd mappings need a separate Win32 transport backend. */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <glib.h>
#include <librustyaxe/subproc.h>

static void proc_reset(subproc_t *process) {
   process->pid = -1;
   process->input = NULL;
   process->output = NULL;
   process->error_fd = -1;
   process->running = false;
   process->native_handle = NULL;
}
static void close_handle(HANDLE handle) {
   if (handle && handle != INVALID_HANDLE_VALUE) {
      CloseHandle(handle);
   }
}
static void append_backslashes(GString *text, size_t count) {
   for (size_t i = 0; i < count; i++) {
      g_string_append_c(text, '\\');
   }
}
/* Follow the Microsoft CRT argv quoting rules, including trailing slashes. */
static char *proc_command_line(const char *const argv[]) {
   GString *line = g_string_new(NULL);
   for (unsigned i = 0; argv[i]; i++) {
      if (i) {
         g_string_append_c(line, ' ');
      }
      g_string_append_c(line, '"');
      const char *p = argv[i];
      while (*p) {
         size_t slashes = 0;
         while (*p == '\\') {
            slashes++;
            p++;
         }
         if (*p == '"') {
            append_backslashes(line, slashes * 2 + 1);
            g_string_append_c(line, '"');
            p++;
         } else if (!*p) {
            append_backslashes(line, slashes * 2);
         } else {
            append_backslashes(line, slashes);
            g_string_append_c(line, *p++);
         }
      }
      g_string_append_c(line, '"');
   }
   return g_string_free(line, FALSE);
}
static bool proc_spawn(subproc_t *process, const char *path,
                       const char *const argv[], bool merge_stderr, bool group) {
   if (!process || process->pid > 0 || !path || !*path || !argv || !argv[0]) {
      errno = EINVAL;
      return false;
   }
   proc_reset(process);
   SECURITY_ATTRIBUTES sa = {.nLength = sizeof(sa), .bInheritHandle = TRUE};
   HANDLE input_read = NULL, input_write = NULL;
   HANDLE output_read = NULL, output_write = NULL;
   HANDLE error_read = NULL, error_write = NULL;
   HANDLE child = NULL;
   LPPROC_THREAD_ATTRIBUTE_LIST attributes = NULL;
   SIZE_T attributes_size = 0;
   char *command = NULL;
   if (!CreatePipe(&input_read, &input_write, &sa, 0) ||
       !CreatePipe(&output_read, &output_write, &sa, 0)) {
      goto failed;
   }
   if (!merge_stderr && !CreatePipe(&error_read, &error_write, &sa, 0)) {
      goto failed;
   }
   if (!SetHandleInformation(input_write, HANDLE_FLAG_INHERIT, 0) ||
       !SetHandleInformation(output_read, HANDLE_FLAG_INHERIT, 0) ||
       (error_read && !SetHandleInformation(error_read, HANDLE_FLAG_INHERIT, 0))) {
      goto failed;
   }
   HANDLE inherited[] = {input_read, output_write,
                          merge_stderr ? output_write : error_write};
   InitializeProcThreadAttributeList(NULL, 1, 0, &attributes_size);
   attributes = g_malloc0(attributes_size);
   if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributes_size)) {
      goto failed;
   }
   if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  inherited, sizeof(inherited), NULL, NULL)) {
      goto failed;
   }
   STARTUPINFOEXA startup = {0};
   startup.StartupInfo.cb = sizeof(startup);
   startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
   startup.StartupInfo.hStdInput = input_read;
   startup.StartupInfo.hStdOutput = output_write;
   startup.StartupInfo.hStdError = inherited[2];
   startup.lpAttributeList = attributes;
   PROCESS_INFORMATION info = {0};
   command = proc_command_line(argv);
   DWORD flags = EXTENDED_STARTUPINFO_PRESENT;
   if (group) {
      flags |= CREATE_NEW_PROCESS_GROUP;
   }
   if (!CreateProcessA(path, command, NULL, NULL, TRUE, flags,
                       NULL, NULL, &startup.StartupInfo, &info)) {
      goto failed;
   }
   child = info.hProcess;
   CloseHandle(info.hThread);
   close_handle(input_read);
   input_read = NULL;
   close_handle(output_write);
   output_write = NULL;
   close_handle(error_write);
   error_write = NULL;
   int fd_in = _open_osfhandle((intptr_t)input_write, _O_BINARY);
   if (fd_in < 0) {
      goto failed;
   }
   input_write = NULL; /* CRT owns it. */
   process->input = _fdopen(fd_in, "w");
   if (!process->input) {
      _close(fd_in);
      goto failed;
   }
   int fd_out = _open_osfhandle((intptr_t)output_read, _O_BINARY);
   if (fd_out < 0) {
      goto failed;
   }
   output_read = NULL;
   process->output = _fdopen(fd_out, "r");
   if (!process->output) {
      _close(fd_out);
      goto failed;
   }
   if (!merge_stderr) {
      process->error_fd = _open_osfhandle((intptr_t)error_read, _O_BINARY);
      if (process->error_fd < 0) {
         goto failed;
      }
      error_read = NULL;
   }
   process->native_handle = child;
   process->pid = (pid_t)info.dwProcessId;
   process->running = true;
   setvbuf(process->input, NULL, _IOLBF, 0);
   setvbuf(process->output, NULL, _IONBF, 0);
   DeleteProcThreadAttributeList(attributes);
   g_free(attributes);
   g_free(command);
   return true;
failed:
   if (child) {
      TerminateProcess(child, 127);
      WaitForSingleObject(child, 1000);
      CloseHandle(child);
   }
   if (process->input) {
      fclose(process->input);
   }
   if (process->output) {
      fclose(process->output);
   }
   if (process->error_fd >= 0) {
      _close(process->error_fd);
   }
   close_handle(input_read);
   close_handle(input_write);
   close_handle(output_read);
   close_handle(output_write);
   close_handle(error_read);
   close_handle(error_write);
   if (attributes) {
      DeleteProcThreadAttributeList(attributes);
      g_free(attributes);
   }
   g_free(command);
   proc_reset(process);
   errno = EIO;
   return false;
}
bool subproc_spawn(subproc_t *p, const char *path, const char *const argv[], bool merge_stderr) {
   return proc_spawn(p, path, argv, merge_stderr, false);
}
bool subproc_spawn_group(subproc_t *p, const char *path, const char *const argv[], bool merge_stderr) {
   return proc_spawn(p, path, argv, merge_stderr, true);
}
bool subproc_spawn_fds(subproc_t *p, const char *path, const char *const argv[],
                       const subproc_fd_t *mappings, size_t count, const int *closed, size_t closed_count) {
   (void)p; (void)path; (void)argv; (void)mappings; (void)count; (void)closed; (void)closed_count;
   errno = ENOTSUP; /* Unix fd numbers cannot be inherited as Win32 handles. */
   return false;
}
bool subproc_spawn_fds_profile(subproc_t *p, const char *path, const char *const argv[],
                               const subproc_fd_t *mappings, size_t count,
                               const int *closed, size_t closed_count, const char *profile) {
   (void)profile;
   return subproc_spawn_fds(p, path, argv, mappings, count, closed, closed_count);
}
bool subproc_read_line(subproc_t *p, char *line, size_t length, int timeout_ms) {
   if (!p || !p->running || !p->output || !line || length < 2) {
      return false;
   }
   HANDLE pipe_handle = (HANDLE)_get_osfhandle(_fileno(p->output));
   DWORD started = GetTickCount();
   for (;;) {
      DWORD available = 0;
      if (!PeekNamedPipe(pipe_handle, NULL, 0, NULL, &available, NULL)) {
         return false;
      }
      if (available > 0) {
         return fgets(line, (int)length, p->output) != NULL;
      }
      if (timeout_ms == 0 || (timeout_ms > 0 &&
          (DWORD)(GetTickCount() - started) >= (DWORD)timeout_ms)) {
         return false;
      }
      Sleep(10);
   }
}
bool subproc_write_line(subproc_t *p, const char *line) {
   return p && p->running && p->input && line &&
      fprintf(p->input, "%s\n", line) >= 0 && fflush(p->input) == 0;
}
void subproc_close(subproc_t *p) {
   if (!p) {
      return;
   }
   if (p->input) {
      fclose(p->input);
   }
   if (p->output) {
      fclose(p->output);
   }
   if (p->error_fd >= 0) {
      _close(p->error_fd);
   }
   p->input = p->output = NULL;
   p->error_fd = -1;
}
bool subproc_reap(subproc_t *p, int *status) {
   if (!p || !p->native_handle || WaitForSingleObject(p->native_handle, 0) != WAIT_OBJECT_0) {
      return false;
   }
   DWORD code = 0;
   if (!GetExitCodeProcess(p->native_handle, &code)) {
      return false;
   }
   if (status) {
      *status = (int)(code & 255u) << 8; /* POSIX WEXITSTATUS-compatible. */
   }
   CloseHandle(p->native_handle);
   p->native_handle = NULL;
   p->pid = -1;
   p->running = false;
   return true;
}
bool subproc_stop(subproc_t *p, int signal_number) {
   (void)signal_number;
   if (!p) {
      return false;
   }
   subproc_close(p);
   if (p->native_handle) {
      TerminateProcess(p->native_handle, 1);
      WaitForSingleObject(p->native_handle, 1000);
      CloseHandle(p->native_handle);
   }
   proc_reset(p);
   return true;
}
#endif
