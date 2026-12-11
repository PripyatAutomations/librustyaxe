//
// util.file.c
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <limits.h>
#include <sys/stat.h>
#include <fcntl.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#endif
#include <librustyaxe/core.h>
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

bool file_exists(const char *path) {
   // Support for posix hosts
   struct stat sb;
   int rv = stat(path, &sb);

   // Skip file not found and only show other errors
   if (rv != 0) {
      Log(LOG_CRAZY, "core", "file_exists: %s returned %d (%s)", path, errno, strerror(errno));

      return false;
   } else {
      return true;
   }
}

bool is_dir(const char *path) {
   // Support for posix hosts
   struct stat sb;
   int rv = stat(path, &sb);

   // Skip file not found and only show other errors
   if (rv != 0) {
      Log(LOG_CRAZY, "core", "is_dir: %s returned %d (%s)", path, errno, strerror(errno));

      return false;
   } else {
      if ((sb.st_mode & S_IFMT) == S_IFDIR) {
         return true;
      }
   }

   return false;
}

bool is_link(const char *path) {
#ifdef _WIN32
   /* UCRT stat() follows symlinks and has no S_ISLNK. Reparse points
    * include directory junctions as well as native file symlinks. */
   if (!path) return false;
   DWORD attrs = GetFileAttributesA(path);
   return attrs != INVALID_FILE_ATTRIBUTES &&
      (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
   struct stat sb;
   return path && lstat(path, &sb) == 0 && S_ISLNK(sb.st_mode);
#endif
}

bool is_fifo(const char *path) {
   struct stat sb;

   if (stat(path, &sb) != 0) {
      return false;
   }

   if (S_ISFIFO(sb.st_mode)) {
      return true;
   }

   return false;
}

bool is_file(const char *path) {
   struct stat sb;

   if (stat(path, &sb) != 0) {
      return false;
   }

   if (S_ISREG(sb.st_mode)) {
      return true;
   }

   return false;
}

bool mkdir_p(const char *path) {
   if (!path || !*path) {
      errno = EINVAL;

      return false;
   }

   char *work = strdup(path);

   if (!work) {
      errno = ENOMEM;

      return false;
   }

   for (char *p = work;; p++) {
      bool separator = (*p == '/' || *p == '\\');

      if (*p != '\0' && !separator) {
         continue;
      }

      char saved = *p;
      *p = '\0';

      if (*work && strcmp(work, ".") != 0) {
#ifdef _WIN32
         int rv = _mkdir(work);
#else
         int rv = mkdir(work, 0755);
#endif

         if (rv != 0 && (errno != EEXIST || !is_dir(work))) {
            *p = saved;
            free(work);

            return false;
         }
      }
      *p = saved;

      if (saved == '\0') {
         break;
      }
   }

   free(work);

   return true;
}

char *expand_path(const char *path) {
   if (!path || path[0] == '\0') {
      return NULL;
   }
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

   const char *home = getenv("USERPROFILE");

   if (!home || !*home) {
      home = ".";
   }

   if (!home || strlen(home) > 1024) {
      return NULL;
   }
   int home_allocated = 0;
   const char *drive = NULL;
   const char *path_part = NULL;

   // Handle '~' expansion
   if (path[0] == '~') {
      if (!home) {
         drive = getenv("HOMEDRIVE");
         path_part = getenv("HOMEPATH");

         if (drive && path_part) {
            size_t drive_len = strlen(drive);
            size_t path_len = strlen(path_part);
            char *temp_home = malloc(drive_len + path_len + 1);

            if (!temp_home) {
               return NULL;
            }
            snprintf(temp_home, sizeof(temp_home), "%s%s", drive, path_part);
            home = temp_home;
            home_allocated = 1;
         } else {
            return NULL;
         }
      }
      // Skip '~' and optional slash
      const char *suffix = (path[1] == '/' || path[1] == '\\') ? path + 2 : path + 1;

      size_t len = strlen(home) + strlen(suffix) + 2;
      char *expanded = malloc(len);

      if (!expanded) {
         if (home_allocated) {
            free((void *)home);
         }

         return NULL;
      }
      snprintf(expanded, len, "%s\\%s", home, suffix);

      if (home_allocated) {
         free((void *)home);
      }

      return expanded;
   }
   // Handle %VAR% expansion
   char tmp[MAX_PATH];
   DWORD n = ExpandEnvironmentStringsA(path, tmp, MAX_PATH);

   if (n == 0 || n > MAX_PATH) {
      return NULL;
   }

   return strdup(tmp);
#else

   /* Resolve relative paths against the user's home, never the process CWD. Services may start in /, a package build directory or an arbitrary supervisor
    * working directory. HOME must resolve to an absolute path. */
   const char *home = getenv("HOME");
   const char *suffix = NULL;
   bool needs_home = false;

   if (path[0] == '~' && (path[1] == '\0' || path[1] == '/')) {
      suffix = path + (path[1] == '/' ? 2 : 1);
      needs_home = true;
   } else if (strncmp(path, "$HOME", 5) == 0 && (path[5] == '\0' || path[5] == '/')) {
      suffix = path + (path[5] == '/' ? 6 : 5);
      needs_home = true;
   } else if (strncmp(path, "${HOME}", 7) == 0 && (path[7] == '\0' || path[7] == '/')) {
      suffix = path + (path[7] == '/' ? 8 : 7);
      needs_home = true;
   } else if (path[0] != '/') {
      suffix = path;
      while (suffix[0] == '.' && suffix[1] == '/') {
         suffix += 2;
      }
      needs_home = true;
   }

   if (!needs_home) {
      return strdup(path);
   }

   if (!home || home[0] != '/') {
      Log(LOG_WARN, "path", "Cannot resolve relative path %s: HOME is unset or not absolute", path);

      return NULL;
   }
   size_t len = strlen(home) + strlen(suffix) + 2;
   char *expanded = malloc(len);

   if (!expanded) {
      return NULL;
   }

   if (*suffix) {
      snprintf(expanded, len, "%s/%s", home, suffix);
   } else {
      snprintf(expanded, len, "%s", home);
   }

   return expanded;
#endif
}

// You MUST free this when done with it
char *find_file_by_list(const char *files[], int file_count) {
   Log(LOG_CRAZY, "core", "%s: We have %d entries in set", __FUNCTION__, file_count);

   for (int i = 0; i < file_count; i++) {
      if (files[i]) {
         char *fullpath = expand_path(files[i]);

         if (!fullpath) {
            continue;
         }
         Log(LOG_CRAZY, "core", "%s: Trying %s", __FUNCTION__, fullpath);

         if (file_exists(fullpath)) {
            Log(LOG_CRAZY, "core", "%s: Returning \"%s\"", __FUNCTION__, fullpath);

            return fullpath;
         } else {
            Log(LOG_CRAZY, "core", "%s: file_exists(%s) returns false", __FUNCTION__, fullpath);
            free(fullpath);
            continue;
         }
      } else {
         Log(LOG_WARN, "core", "%s: :( files[%d] is NULL in loop", __FUNCTION__, i);
      }
   }

   Log(LOG_CRIT, "core", "%s: Couldn't find a suitable file", __FUNCTION__);

   return NULL;
}
