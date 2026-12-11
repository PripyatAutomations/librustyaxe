// SPDX-License-Identifier: MIT
/* Native UCRT64 process scheduling. Never misrepresent HIGH as POSIX RT. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <errno.h>
#include <string.h>
#include <librustyaxe/scheduler.h>

static HANDLE task_open(pid_t pid) {
   return pid == 0 ? GetCurrentProcess() :
      OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION, FALSE, (DWORD)pid);
}
static void task_close(pid_t pid, HANDLE h) {
   if (pid != 0 && h) CloseHandle(h);
}
static DWORD windows_class(ra_sched_class_t policy) {
   switch (policy) {
   case RA_SCHED_NORMAL: return NORMAL_PRIORITY_CLASS;
   case RA_SCHED_BATCH: return BELOW_NORMAL_PRIORITY_CLASS;
   case RA_SCHED_IDLE: return IDLE_PRIORITY_CLASS;
   default: return 0; /* Win32 classes cannot guarantee FIFO/RR. */
   }
}
int ra_sched_apply(pid_t pid, const ra_sched_options_t *options) {
   if (!options || pid < 0 || (options->set_nice &&
       (options->nice < -20 || options->nice > 19))) {
      errno = EINVAL;
      return -1;
   }
   DWORD priority = windows_class(options->policy);
   if (!priority) {
      errno = ENOTSUP;
      return -1;
   }
   if (options->set_nice && options->nice > 0) priority = BELOW_NORMAL_PRIORITY_CLASS;
   if (options->set_nice && options->nice < 0) priority = ABOVE_NORMAL_PRIORITY_CLASS;
   HANDLE task = task_open(pid);
   if (!task) {
      errno = ESRCH;
      return -1;
   }
   BOOL result = SetPriorityClass(task, priority);
   task_close(pid, task);
   if (!result) {
      errno = EACCES;
      return -1;
   }
   return 0;
}
int ra_sched_query(pid_t pid, ra_sched_options_t *options) {
   if (!options || pid < 0) {
      errno = EINVAL;
      return -1;
   }
   HANDLE task = task_open(pid);
   if (!task) {
      errno = ESRCH;
      return -1;
   }
   DWORD priority = GetPriorityClass(task);
   task_close(pid, task);
   if (!priority) {
      errno = EACCES;
      return -1;
   }
   *options = (ra_sched_options_t){.policy = priority == IDLE_PRIORITY_CLASS ? RA_SCHED_IDLE :
                                  priority == BELOW_NORMAL_PRIORITY_CLASS ? RA_SCHED_BATCH : RA_SCHED_NORMAL,
                                  .nice = priority == IDLE_PRIORITY_CLASS ? 10 :
                                          priority == BELOW_NORMAL_PRIORITY_CLASS ? 5 :
                                          priority == ABOVE_NORMAL_PRIORITY_CLASS ? -2 : 0,
                                  .set_nice = true};
   return 0;
}
int ra_sched_drop_rt(pid_t pid, int nice_value) {
   ra_sched_options_t options = {.policy = RA_SCHED_NORMAL,
                                 .set_nice = true, .nice = nice_value};
   return ra_sched_apply(pid, &options);
}
const char *ra_sched_class_name(ra_sched_class_t policy) {
   switch (policy) {
   case RA_SCHED_NORMAL: return "normal";
   case RA_SCHED_BATCH: return "batch";
   case RA_SCHED_IDLE: return "idle";
   case RA_SCHED_FIFO: return "fifo";
   case RA_SCHED_RR: return "rr";
   default: return "unknown";
   }
}
int ra_sched_apply_profile(pid_t pid, const char *name) {
   ra_sched_options_t options = {.policy = RA_SCHED_NORMAL};
   if (!name || !*name || !strcmp(name, "normal")) {
      return ra_sched_apply(pid, &options);
   }
   if (!strcmp(name, "background")) {
      options.policy = RA_SCHED_BATCH;
   } else if (!strcmp(name, "idle")) {
      options.policy = RA_SCHED_IDLE;
   } else if (!strcmp(name, "interactive")) {
      options.set_nice = true;
      options.nice = -2;
   } else if (!strcmp(name, "realtime-audio")) {
      errno = ENOTSUP;
      return -1; /* Do not silently grant unsafe Windows real-time class. */
   } else {
      errno = EINVAL;
      return -1;
   }
   return ra_sched_apply(pid, &options);
}
#endif
