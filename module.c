//
// module.c: Loadable module support
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
/*
 * support logging to a a few places Targets: syslog console flash (file)
 */
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define RTLD_NOW 0
#define RTLD_GLOBAL 0
#define RR_DYNLIB_SUFFIX "dll"
static void *rr_dlopen(const char *path, int flags) {
   (void)flags;
   return (void *)LoadLibraryA(path);
}
static void *rr_dlsym(void *module, const char *name) {
   return (void *)GetProcAddress((HMODULE)module, name);
}
static int rr_dlclose(void *module) {
   return FreeLibrary((HMODULE)module) ? 0 : -1;
}
static const char *rr_dlerror(void) {
   static char message[64];
   snprintf(message, sizeof(message), "Windows loader error %lu",
            (unsigned long)GetLastError());
   return message;
}
#else
#include <dlfcn.h>
#define RR_DYNLIB_SUFFIX "so"
#define rr_dlopen dlopen
#define rr_dlsym dlsym
#define rr_dlclose dlclose
#define rr_dlerror dlerror
#endif
#include <limits.h>
#include <librustyaxe/core.h>
#include <librustyaxe/cfg.modules.h>
/* The parent-tree build historically exposed protocol declarations here. The standalone utility library must not depend on librrprotocol. */
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

//
// Here we deal with loading and unloading modules
//
#define RUSTY_MODULE_API_VER 100

rr_module_t *modules = NULL;

char *concat_path(const char *dir, const char *file, const char *suffix) {
   char *tmp = malloc(PATH_MAX + 1);

   if (tmp == NULL) {
      abort();
   }
   memset(tmp, 0, PATH_MAX + 1);

   if (suffix) {
      snprintf(tmp, PATH_MAX, "%s/%s.%s", dir, file, suffix);
   } else {
      snprintf(tmp, PATH_MAX, "%s/%s", dir, file);
   }

   return tmp;
}

char *rr_find_module(const char *name) {
   // Try to find mod path and return it in an allocated string

   char *cpath = cfg_get_path("path.modules");
   char *tmp = NULL;
   /* HTTP providers are separate from audio and application modules. */
   if (name && !strncmp(name, "librustyaxe-http-", 17)) {
      char *configured = cfg_get_path("path.http-modules");
      if (configured && *configured) {
         char *candidate = concat_path(configured, name,
                                     strstr(name, "." RR_DYNLIB_SUFFIX) ? NULL : RR_DYNLIB_SUFFIX);
         if (access(candidate, R_OK) == 0) {
            free(cpath);
            free(configured);
            return candidate;
         }
         free(candidate);
      }
      free(configured);
#ifdef _WIN32
      /* Packaged UCRT64 clients and independent rrbridge workers both place
       * optional DLLs beside their .exe. Never resolve them from an arbitrary
       * working directory: launcher shortcuts do not guarantee cwd. */
      char exe[MAX_PATH];
      DWORD n = GetModuleFileNameA(NULL, exe, sizeof(exe));
      if (n > 0 && n < sizeof(exe)) {
         char *slash = strrchr(exe, '\\');
         char *forward = strrchr(exe, '/');
         if (forward && (!slash || forward > slash)) slash = forward;
         if (slash) {
            *slash = 0;
            char *candidate = concat_path(exe, name,
                                           strstr(name, "." RR_DYNLIB_SUFFIX) ? NULL : RR_DYNLIB_SUFFIX);
            if (access(candidate, R_OK) == 0) {
               free(cpath);
               return candidate;
            }
            free(candidate);
         }
      }
#endif
      char *standard = concat_path("/usr/lib/rustyrig/modules/http", name,
                                   strstr(name, "." RR_DYNLIB_SUFFIX) ? NULL : RR_DYNLIB_SUFFIX);
      if (access(standard, R_OK) == 0) {
         free(cpath);
         return standard;
      }
      free(standard);
   }
   /* Shared audio backends are not UI/server plugins. The same installed
    * modules are reusable by either process, with a separate trusted dir. */
   if (name && !strncmp(name, "librustyaxe-", 12)) {
      char *shared = cfg_get_path("path.audio-modules");
      if (shared && *shared) {
         char *candidate = concat_path(shared, name, strstr(name, "." RR_DYNLIB_SUFFIX) ? NULL : RR_DYNLIB_SUFFIX);
         if (access(candidate, R_OK) == 0) {
            free(cpath);
            free(shared);
            return candidate;
         }
         free(candidate);
      }
      free(shared);
      /* The standard RustyAxe audio module directory is separate from
       * rrserver/rrclient plugin directories. An older executable or
       * incomplete default config may not define path.audio-modules yet.
       * Look at the installed location before falling back to path.modules. */
      char *standard=concat_path("/usr/lib/rustyrig/modules/audio",name,
                                 strstr(name,"." RR_DYNLIB_SUFFIX) ? NULL : RR_DYNLIB_SUFFIX);
      if (access(standard,R_OK)==0) {
         free(cpath);
         return standard;
      }
      free(standard);
   }

   if (cpath) {
      // rr_dlopen() does not append .so to paths containing a slash, so add
      // the suffix unless the caller already included one.
      if (strstr(name, "." RR_DYNLIB_SUFFIX)) {
         tmp = concat_path(cpath, name, NULL);
      } else {
         tmp = concat_path(cpath, name, RR_DYNLIB_SUFFIX);
      }
      free(cpath);
   }

   return tmp;
}

bool rr_autoload_optional_module(const char *name) {
   if (!name || !*name || strncmp(name, "librustyaxe-", 12)) {
      return false;
   }
   const char *option = cfg_modules_options(name);
   if (option && (!strcmp(option, "noload") || !strcmp(option, "off") || !strcmp(option, "disabled"))) {
      Log(LOG_INFO, "module", "Optional backend %s disabled by [modules]", name);
      return false;
   }
   char *path = rr_find_module(name);
   bool available = path && access(path, R_OK) == 0;
   free(path);
   if (!available) {
      Log(LOG_WARN,"module","Optional backend %s not found at resolved module search path; "
          "set the relevant module path or install its Debian runtime package",name);
      return false;
   }
   const bool loaded=rr_load_module(name);
   if (!loaded)
      Log(LOG_WARN,"module","Optional backend %s is present but loading or registration failed; "
          "review the preceding dlopen/ABI error",name);
   return loaded;
}

bool rr_load_module(const char *name) {
   if (!name) {
      return false;
   }

   // Already loaded?
   if (rr_find_loaded_module(name)) {
      Log(LOG_WARN, "module", "rr_load_module: %s is already loaded", name);

      return true;
   }
   // Does the module exist?
   char *mod_path = rr_find_module(name);

   if (!mod_path) {
      // Display an error that the module wasn't found
      Log(LOG_WARN, "module", "rr_load_module: Couldn't find module %s (is path.modules set?): File not found.", name);

      return false;
   }
   // Try to load the module
   void *dp = rr_dlopen(mod_path, RTLD_NOW | RTLD_GLOBAL);

   if (!dp) {
      Log(LOG_WARN, "module", "rr_load_module: Failed opening module %s: %s", mod_path, rr_dlerror());
      free(mod_path);

      return false;
   }
   Log(LOG_DEBUG, "module", "rr_load_module: Module %s opened from %s at <%p>", name, mod_path, dp);
   rr_module_t *mp = calloc(1, sizeof(rr_module_t));

   if (mp == NULL) {
      Log(LOG_CRIT, "librustyaxe", "OOM in rr_load_module!");
      rr_dlclose(dp);
      free(mod_path);

      return false;
   }

   mp->dlptr = dp;

   if ((mp->mod_path = strdup(mod_path)) == NULL) {
      abort();
   }

   if ((mp->mod_name = strdup(name)) == NULL) {
      abort();
   }
   // Optional module init hook; runs before the module is registered so a
   // failed init leaves no half-initialized module behind.
   bool (*mod_init)(void) = rr_dlsym(mp->dlptr, "rr_module_init");

   if (mod_init && !mod_init()) {
      Log(LOG_CRIT, "module", "rr_load_module: init failed for %s", mod_path);
      rr_dlclose(mp->dlptr);
      free((void *)mp->mod_name);
      free((void *)mp->mod_path);
      free(mp);
      free(mod_path);

      return false;
   }
   // Look for export list
   rr_module_event_t *mep = rr_dlsym(mp->dlptr, "modexports");

   if (mep) {
      mp->mod_events = mep;
   } else {
      /* Optional providers and frontend modules may register themselves
       * during init without exporting event handlers. Not an error. */
      Log(LOG_DEBUG, "module", "Module %s has no modexports event list (normal for self-registering providers)", name);
   }

   // Add to module's list
   if (!modules) {
      modules = mp;
   } else {
      rr_module_t *lp = modules;
      while (lp->next) {
         lp = lp->next;
      }
      lp->next = mp;
   }
   Log(LOG_INFO, "module", "rr_load_module: Module %s loaded from %s", name, mod_path);
   free(mod_path);

   return true;
}

void *rr_find_loaded_module(const char *name) {
   if (!name) {
      return NULL;
   }

   for (rr_module_t *mp = modules; mp; mp = mp->next) {
      if (mp->mod_name && !strcmp(mp->mod_name, name)) {
         return mp;
      }
   }

   return NULL;
}

bool rr_unload_module(const char *name) {
   if (!name) {
      return false;
   }
   rr_module_t **link = &modules;
   while (*link && strcmp((*link)->mod_name ? (*link)->mod_name : "", name) != 0) {
      link = &(*link)->next;
   }

   if (!*link) {
      Log(LOG_WARN, "module", "rr_unload_module: %s not loaded", name);

      return false;
   }
   rr_module_t *mp = *link;

   bool (*can_unload)(void) = rr_dlsym(mp->dlptr, "rr_module_can_unload");

   if (can_unload && !can_unload()) {
      Log(LOG_WARN, "module", "Module %s is still in use; refusing to unload", name);

      return false;
   }
   // Give the module a chance to unregister events, cancel timers, and
   // invalidate pointers it handed out before its code is unmapped.
   void (*mod_shutdown)(void) = rr_dlsym(mp->dlptr, "rr_module_shutdown");

   if (mod_shutdown) {
      mod_shutdown();
   }
   *link = mp->next;
   bool failed = rr_dlclose(mp->dlptr) != 0;

   if (failed) {
      Log(LOG_CRIT, "module", "rr_unload_module: rr_dlclose(%s) failed: %s", name, rr_dlerror());
   } else {
      Log(LOG_INFO, "module", "rr_unload_module: Module %s unloaded", name);
   }
   free((void *)mp->mod_name);
   free((void *)mp->mod_path);
   free(mp);

   return !failed;
}
