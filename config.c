//
// librustyaxe/config.c: Flexible configuration handling inspired by ini files
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
//
// Features:
// defconfig:  Default configuration values stored in one place
// load/save:  Can save configuration from memory
// extendible: Register load/save callbacks
// variable expansion: Support for %{key} expansion in _exp() versions
// reload events: Dispatch events to your callback if reloaded
//
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef _WIN32
/* Configuration callbacks use '*' and '?' globs with fnmatch flags=0.
 * GLib's byte-oriented simple matcher is available in native UCRT64. */
#include <glib.h>
static int cfg_fnmatch(const char *pattern, const char *name, int flags) {
   (void)flags;
   return g_pattern_match_simple(pattern, name) ? 0 : 1;
}
#else
#include <fnmatch.h>
#define cfg_fnmatch fnmatch
#endif
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <limits.h>
#include <libgen.h>
#include <librustyaxe/time.compat.h>
#include <librustyaxe/core.h>
#include <librustyaxe/util.file.h>
#ifndef LIBRUSTYAXE_STANDALONE
#include <librrprotocol/rrprotocol.h>
#endif

/* ELF can resolve an application's optional defcfg as a weak symbol.
 * PE DLLs and Mach-O dylibs instead register defaults explicitly; the
 * shared library must not import application-owned symbols to load. */
#if defined(_WIN32) || defined(__APPLE__)
static defconfig_t *registered_defcfg;
#elif defined(__GNUC__) || defined(__clang__)
extern defconfig_t defcfg[] __attribute__((weak));
#else
extern defconfig_t defcfg[];
#endif

/* Routine parser tracing is opt-in. Real parse failures remain visible. */
static bool cfg_parser_verbose(void) {
#ifdef CFG_TRACE_PARSER

   return true;
#else
   const char *value = getenv("RUSTYAXE_CFG_VERBOSE");

   return value && *value && strcmp(value, "0") && strcasecmp(value, "false");
#endif
}

/* Shared configurations may contain sections owned by other components. Ignore unregistered sections by default; a registered callback that rejects its input
 * is still a genuine parsing error. */
static bool cfg_ignore_unknown_sections = true;
void cfg_set_ignore_unknown_sections(bool ignore) {
   cfg_ignore_unknown_sections = ignore;
}

const char *config_file = NULL;
dict *cfg = NULL;
dict *default_cfg = NULL; // Hard-coded defaults (defcfg.c)
cfg_cb_list_t *cfg_callbacks = NULL;

bool cfg_set_default(dict *d, const char *key, const char *val) {
   if (!key || !d) {
      Log(LOG_CRIT, "cfg", "cfg_set_default: dict:<%p> key:<%p> is not valid", d, key);

      return false;
   }

   Log(LOG_CRAZY, "cfg", "Setting default for dict:<%p>/%s", d, key);

   if (dict_add(d, key, (char *)val) != 0) {
      Log(LOG_CRIT, "cfg", "defcfg dict:<%p> failed to set key |%s|", d, key);

      return false;
   }

   return true;
}

bool cfg_set_defaults(dict *d, defconfig_t *defaults) {
   if (!d) {
      Log(LOG_CRIT, "cfg", "cfg_set_defaults: NULL dict");

      return false;
   }

   if (!defaults) {
      Log(LOG_CRIT, "cfg", "cfg_set_defaults: NULL input");

      return false;
   }

#if defined(_WIN32) || defined(__APPLE__)
   if (!registered_defcfg) registered_defcfg = defaults;
#endif
   if (cfg_parser_verbose()) {
      Log(LOG_DEBUG, "cfg", "cfg_set_defaults: Loading defaults from <%p>", defaults);
   }

   int i = 0;
   int warnings = 0;
   while (defaults[i].key) {
      if (!defaults[i].val) {
         Log(LOG_CRAZY, "cfg", "cfg_set_defaults: Skipping key |%s| as its empty", defaults[i].key);
         i++;
         continue;
      }

      Log(LOG_CRAZY, "cfg", "cfg_set_defaults: |%s|", defaults[i].key);

      if (!cfg_set_default(d, defaults[i].key, defaults[i].val)) {
         Log(LOG_WARN, "cfg", "cfg_set_defaults: Failed to set key: |%s|", defaults[i].key);
         warnings++;
      }
      i++;
   }

   if (warnings || cfg_parser_verbose()) {
      Log(warnings ? LOG_WARN : LOG_DEBUG, "cfg", "Imported %d default settings with %d warnings", i, warnings);
   }

   return true;
}

const defconfig_t *cfg_defconfig_find(const char *key) {
#if defined(_WIN32) || defined(__APPLE__)
   const defconfig_t *defaults = registered_defcfg;
#else
   const defconfig_t *defaults = defcfg;
#endif
   if (!key || !defaults) {
      return NULL;
   }

   for (size_t i = 0; defaults[i].key; i++) {
      if (strcasecmp(defaults[i].key, key) == 0) {
         return &defaults[i];
      }
   }

   return NULL;
}

bool cfg_set_value(const char *key, const char *value) {
   const defconfig_t *def = cfg_defconfig_find(key);

   if (!cfg || !def || !value) {
      return false;
   }

   char canonical[128];
   const char *stored = value;
   char *end = NULL;
   errno = 0;

   switch (def->type) {
      case DEFCONFIG_BOOL: {
         bool b;

         if (!strcasecmp(value, "true") || !strcasecmp(value, "yes") || !strcasecmp(value, "on") || !strcmp(value, "1")) {
            b = true;
         } else if (!strcasecmp(value, "false") || !strcasecmp(value, "no") || !strcasecmp(value, "off") || !strcmp(value, "0")) {
            b = false;
         } else {
            return false;
         }
         snprintf(canonical, sizeof(canonical), "%s", b ? "true" : "false");
         stored = canonical;
         break;
      }
      case DEFCONFIG_INT: {
         long n = strtol(value, &end, 10);

         if (errno || end == value || *end) {
            return false;
         }
         snprintf(canonical, sizeof(canonical), "%ld", n);
         stored = canonical;
         break;
      }
      case DEFCONFIG_UINT: {
         if (*value == '-') {
            return false;
         }

         unsigned long n = strtoul(value, &end, 10);

         if (errno || end == value || *end) {
            return false;
         }
         snprintf(canonical, sizeof(canonical), "%lu", n);
         stored = canonical;
         break;
      }
      case DEFCONFIG_FLOAT: {
         double n = strtod(value, &end);

         if (errno || end == value || *end) {
            return false;
         }
         snprintf(canonical, sizeof(canonical), "%.9g", n);
         stored = canonical;
         break;
      }
      case DEFCONFIG_ENUM: {
         if (def->choices && *def->choices) {
            char *choices = strdup(def->choices);
            bool found = false;
            char *save = NULL;

            for (char *p = strtok_r(choices, "|", &save); p; p = strtok_r(NULL, "|", &save)) {
               if (!strcasecmp(p, value)) {
                  found = true;
                  break;
               }
            }

            free(choices);

            if (!found) {
               return false;
            }
         }
         break;
      }

      default: {
         break;
      }
   }

   if (dict_add(cfg, key, stored) != 0) {
      return false;
   }
   reload_event_run(key);
   /* Programmatic settings changes (for example /set in a client) should refresh the same cached runtime values as a file reload. */
   reload_event_run(NULL);

   return true;
}

bool cfg_detect_and_load(const char *configs[], int num_configs) {
   const char *homedir = getenv("HOME");

   // Find and load the configuration file
   char *fullpath = find_file_by_list(configs, num_configs);

   if (!default_cfg) {
      default_cfg = dict_new();
   }

   if (fullpath) {
      // save the path for later use
      if ((config_file = strdup(fullpath)) == NULL) {
         abort();
      }

      if (!(cfg = cfg_load(fullpath))) {
         Log(LOG_CRIT, "cfg", "Couldn't load config \"%s\", using defaults instead", fullpath);
         cfg = default_cfg;
      } else {
         Log(LOG_DEBUG, "cfg", "Loaded config from '%s'", fullpath);
      }
      free(fullpath);
   } else {
      // Use default settings and save it to default
      cfg = default_cfg;
      Log(LOG_CRIT, "cfg", "No config file found, saving defaults");
   }

   return true;
}

bool cfg_add_callback(const char *path, const char *section, cfg_section_cb_t cb) {
   if (!section || !cb) {
      return false;
   }

   cfg_cb_list_t *new_cb = malloc(sizeof(cfg_cb_list_t));

   if (new_cb == NULL) {
      abort();
   }

   memset(new_cb, 0, sizeof(cfg_cb_list_t));

   if (!new_cb) {
      Log(LOG_CRIT, "cfg", "OOM in cfg_add_callback");

      return false;
   }

   if (path) {
      if ((new_cb->path = strdup(path)) == NULL) {
         abort();
      }
   }

   if (section) {
      if ((new_cb->section = strdup(section)) == NULL) {
         abort();
      }
   }
   new_cb->callback = cb;

   // store our new callback
   if (!cfg_callbacks) {
      cfg_callbacks = new_cb;
   } else {
      // Find the end of the list
      cfg_cb_list_t *cbp = cfg_callbacks;

      while (cbp) {
         if (!cbp->next) {
            cbp->next = new_cb;
            break;
         }
         cbp = cbp->next;
      }
   }

   if (cfg_parser_verbose()) {
      Log(LOG_DEBUG, "cfg", "Stored config callback cb:<%p> for section:|%s| path:|%s|", cb, section, path);
   }

   return true;
}

/* Section callbacks return true on success, false on failure. Return false for an unhandled section or failed callback. */
static bool cfg_dispatch_callback(const char *path, int line, const char *section, const char *buf) {
   if (!path || !section || !buf) {
      return false;
   }
   bool matched = false;

   for (cfg_cb_list_t *cbp = cfg_callbacks; cbp; cbp = cbp->next) {
      if (!cbp->section || cfg_fnmatch(cbp->section, section, 0) != 0 || (cbp->path && cfg_fnmatch(cbp->path, path, 0) != 0)) {
         continue;
      }
      matched = true;

      if (!cbp->callback || !cbp->callback(path, line, section, buf)) {
         Log(LOG_CRIT, "cfg", "Section callback failed for [%s] at %s:%d", section, path, line);

         return false;
      }
   }

   return matched;
}

static dict *cfg_load_depth(const char *path, unsigned depth);
static bool cfg_formatting_key(const char *key) {
   return !strncmp(key, "theme.", 6) || !strncmp(key, "ui.theme.", 9) || !strcmp(key, "tui.status-line") || !strcmp(key, "tui.room-status-line");
}

static void cfg_expand_format_escapes(char *value) {
   const char *src = value;
   char *dst = value;
   while (*src) {
      if (*src == '\\' && src[1]) {
         if (src[1] == '\\') {
            *dst++ = '\\';
            src += 2;
            continue;
         }
         unsigned char control = 0;

         switch (src[1]) {
            case 'B': {
               control = 0x02;
               break;
            }
            case 'C': {
               control = 0x03;
               break;
            }
            case 'I': {
               control = 0x1d;
               break;
            }
            case 'O': {
               control = 0x0f;
               break;
            }
            case 'R': {
               control = 0x16;
               break;
            }
            case 'S': {
               control = 0x1e;
               break;
            }
            case 'U': {
               control = 0x1f;
               break;
            }
            case 'M': {
               control = 0x11;
               break;
            }
         }

         if (control) {
            *dst++ = (char)control;
            src += 2;

            if (control == 0x03) {
               for (int digit = 0; digit < 2 && isdigit((unsigned char)*src); digit++) {
                  *dst++ = *src++;
               }

               if (*src == ',' && isdigit((unsigned char)src[1])) {
                  *dst++ = *src++;

                  for (int digit = 0; digit < 2 && isdigit((unsigned char)*src); digit++) {
                     *dst++ = *src++;
                  }
               }
            }
            continue;
         }
      }
      *dst++ = *src++;
   }
   *dst = '\0';
}

static dict *cfg_load_depth(const char *path, unsigned depth);

static bool cfg_merge_dict(dict *dst, dict *src) {
   // dict_merge copies each entry with its original value type, rather
   // than converting non-string values to NULL through dict_enumerate().
   if (dict_merge(dst, src) != 0) {
      Log(LOG_WARN, "cfg", "Unable to merge included configuration dictionary");

      return true;
   }

   return false;
}

static dict *cfg_load_depth(const char *path, unsigned depth) {
   int line = 0, errors = 0;
   char buf[32768];
   char *end, *skip, *key, *val;
   char this_section[128];

   memset(this_section, 0, sizeof(this_section));

   if (!file_exists(path)) {
      Log(LOG_CRIT, "cfg", "Can't find config file %s", path);

      return NULL;
   }

   dict *newcfg = dict_new();

   if (!newcfg) {
      fprintf(stderr, "OOM in cfg_load?!\n");
      exit(EXIT_FAILURE);
   }
   // Temporarily point the global cfg at the dict being built so section
   // callbacks (which dict_add() into cfg) write into the dict we will
   // return. We must restore the previous value before returning -- callers
   // like cfg_reload() rely on cfg still being the live config dict, and
   // dict_free()ing newcfg would otherwise leave cfg dangling.
   dict *saved_cfg = cfg;
   cfg = newcfg;

   FILE *fp = fopen(path, "r");

   if (!fp) {
      free(newcfg);
      cfg = saved_cfg;
      fprintf(stderr, "Failed to open config %s: %d:%s\n", path, errno, strerror(errno));

      return NULL;
   }

   fseek(fp, 0, SEEK_SET);

   bool in_comment = false;
   while (true) {
      memset(buf, 0, sizeof(buf));

      if (!fgets(buf, sizeof(buf) - 1, fp)) {
         break;
      }
      line++;

      // skip leading spaces
      skip = buf;
      while (*skip && isspace((unsigned char)*skip)) {
         skip++;
      }
      // trim trailing newlines and whitespace
      end = buf + strlen(buf) - 1;
      while (end >= buf && (*end == '\r' || *end == '\n' || *end == ' ' || *end == '\t')) {
         *end-- = '\0';
      }

      if (!*skip && !in_comment) {
         continue;
      }
      // Handle line continuations
      while (1) {
         // Trim trailing newlines / carriage returns
         while (end >= buf && (*end == '\r' || *end == '\n')) {
            *end-- = '\0';
         }
         // Trim trailing spaces/tabs before checking for '\'
         while (end >= buf && (*end == ' ' || *end == '\t')) {
            *end-- = '\0';
         }

         if (end < buf || *end != '\\') {
            // No continuation
            break;
         }
         // Check if space before '\'
         bool space_before = (end > buf && *(end - 1) == ' ');

         // Remove the backslash
         *end = '\0';
         end--;

         // Also remove trailing spaces before backslash if any remain
         while (end >= buf && (*end == ' ' || *end == '\t')) {
            *end-- = '\0';
         }
         // Read continuation line
         char contbuf[sizeof(buf)];

         if (!fgets(contbuf, sizeof(contbuf), fp)) {
            break; // EOF or error
         }
         line++;

         // Trim leading whitespace on continuation line.  This keeps the
         // indentation used by cfg_save() out of the value.
         char *cont = contbuf;
         while (*cont && isspace((unsigned char)*cont)) {
            cont++;
         }
         // Trim trailing whitespace/newlines on continuation line without
         // forming a pointer before the buffer when the line is empty.
         size_t cont_len = strlen(cont);
         while (cont_len > 0 && isspace((unsigned char)cont[cont_len - 1])) {
            cont[--cont_len] = '\0';
         }

         // Append a space if needed
         if (space_before && strlen(buf) > 0) {
            strncat(buf, " ", sizeof(buf) - strlen(buf) - 1);
         }
         // Append continuation content
         strncat(buf, cont, sizeof(buf) - strlen(buf) - 1);

         // Update end pointer for next loop iteration
         end = buf + strlen(buf) - 1;
      }
      /////////////////////////////
      // parse the line contents //
      /////////////////////////////
      // A leading '\' escapes the comment characters (#, ;, //) so e.g.
      // CSS selectors like '#chat-view' can be used in config sections.
      // We unescape in place here, before any comment processing.
      bool escaped_comment = false;

      if (*skip == '\\' && (skip[1] == '#' || skip[1] == ';' || (skip[1] == '/' && skip[2] == '/') || skip[1] == '\\')) {
         escaped_comment = true;
         memmove(skip, skip + 1, strlen(skip)); // shift left incl. NUL

         // Unescape any further occurrences in the line (e.g. 'a \# b \# c')
         for (char *p = skip; *p; p++) {
            if (*p == '\\' && (p[1] == '#' || p[1] == ';' || p[1] == '\\')) {
               memmove(p, p + 1, strlen(p));
            }
         }

         // recompute end pointer after the shifts
         end = buf + strlen(buf) - 1;
      }
      /* Continuation/escaping can change the logical line's indentation. Reposition the scanner before stripping block comments. */
      skip = buf;
      while (*skip && isspace((unsigned char)*skip)) {
         skip++;
      }

      /* A whole-line //, # or ; comment must be recognized BEFORE the block scanner. Its text may mention block-comment delimiters. */
      if (!in_comment && !escaped_comment && ((*skip == '/' && skip[1] == '/') || *skip == '#' || *skip == ';')) {
         continue;
      }
      // Remove C-style comments, including inline and multiline blocks.
      // Keep quoted strings intact, and retain the existing leading #, ;,
      // and // comment conventions.
      char *src = skip, *dst = skip;
      char quote = 0;
      while (*src) {
         if (in_comment) {
            if (src[0] == '*' && src[1] == '/') {
               in_comment = false;
               src += 2;
            } else {
               src++;
            }
            continue;
         }

         if (quote) {
            if (*src == '\\' && src[1]) {
               *dst++ = *src++;
               *dst++ = *src++;
               continue;
            }

            if (*src == quote) {
               quote = 0;
            }
            *dst++ = *src++;
            continue;
         }

         if (*src == '"' || *src == '\'') {
            quote = *src;
            *dst++ = *src++;
            continue;
         }

         if (src[0] == '/' && src[1] == '*') {
            in_comment = true;
            src += 2;
            continue;
         }
         *dst++ = *src++;
      }
      *dst = '\0';
      while (dst > skip && isspace((unsigned char)dst[-1])) {
         *--dst = '\0';
      }
      end = dst > skip ? dst - 1 : skip;

      if (!*skip) {
         continue;
      }

      /* C-style documentation headers sometimes contain a literal close delimiter in their explanatory text. Treat orphaned star-prefixed documentation lines
       * as comments rather than invalid INI settings. Do not interfere with values inside a section. */
      if (!this_section[0] && *skip == '*' && (skip[1] == '/' || isspace((unsigned char)skip[1]))) {
         continue;
      }

      if (!escaped_comment && ((*skip == '/' && skip[1] == '/') || *skip == '#' || *skip == ';')) {
         continue;
      }
      // Includes are processed inline. Values from the included file are
      // copied into the current dictionary, so entries later in this file
      // retain normal last-value-wins behavior. A leading ! makes an include
      // optional; a missing mandatory include is a fatal configuration error.
      bool optional_include = (*skip == '!' && strncasecmp(skip + 1, "include", 7) == 0);
      bool mandatory_include = (*skip == '.' && strncasecmp(skip + 1, "include", 7) == 0);

      if ((optional_include || mandatory_include) && (skip[8] == '\0' || skip[8] == ' ' || skip[8] == '\t' || skip[8] == '=')) {
         bool optional = optional_include;
         char *include_path = skip + 8;
         while (*include_path == ' ' || *include_path == '\t' || *include_path == '=') {
            include_path++;
         }

         if (*include_path == '"' || *include_path == '\'') {
            char quote = *include_path++;
            char *close = strrchr(include_path, quote);

            if (close) {
               *close = '\0';
            }
         }

         if (!*include_path) {
            if (optional) {
               Log(LOG_INFO, "cfg", "Empty optional !include at %s:%d", path, line);
            } else {
               Log(LOG_CRIT, "cfg", "Empty mandatory .include at %s:%d", path, line);
               exit(EXIT_FAILURE);
            }
            errors++;
            continue;
         }

         if (depth >= 4) {
            if (optional) {
               Log(LOG_INFO, "cfg", "Maximum !include depth reached at %s:%d (limit 4)", path, line);
            } else {
               Log(LOG_CRIT, "cfg", "Maximum .include depth reached at %s:%d (limit 4)", path, line);
               exit(EXIT_FAILURE);
            }
            errors++;
            continue;
         }

         char resolved[PATH_MAX];

         if (include_path[0] == '/') {
            snprintf(resolved, sizeof(resolved), "%s", include_path);
         } else {
            char parent[PATH_MAX];
            snprintf(parent, sizeof(parent), "%s", path);
            char *dir = dirname(parent);
            snprintf(resolved, sizeof(resolved), "%s/%s", dir, include_path);
         }

         if (!file_exists(resolved)) {
            if (optional) {
               Log(LOG_INFO, "cfg", "Optional include file not found: %s (from %s:%d)", resolved, path, line);
               continue;
            }
            Log(LOG_CRIT, "cfg", "Mandatory include file not found: %s (from %s:%d)", resolved, path, line);
            exit(EXIT_FAILURE);
         }
         dict *included = cfg_load_depth(resolved, depth + 1);

         if (!included) {
            if (optional) {
               Log(LOG_INFO, "cfg", "Optional include file not found: %s (from %s:%d)", resolved, path, line);
            } else {
               Log(LOG_CRIT, "cfg", "Mandatory include file not found: %s (from %s:%d)", resolved, path, line);
               exit(EXIT_FAILURE);
            }
            errors++;
         } else {
            if (cfg_merge_dict(newcfg, included)) {
               if (!optional) {
                  Log(LOG_CRIT, "cfg", "Unable to merge mandatory include %s", resolved);
                  dict_free(included);
                  exit(EXIT_FAILURE);
               }
               Log(LOG_INFO, "cfg", "Unable to merge optional include %s", resolved);
               errors++;
            }
            dict_free(included);
         }
         continue;
      }

      if (*skip == '[' && *end == ']') {
         size_t section_len = sizeof(this_section);
         size_t skip_len = strlen(skip);
         // Copy only the text between the opening and closing brackets.
         // The previous -1 length copied the closing ']' into section names,
         // producing keys such as server:localhost].server.url.
         size_t copy_len = skip_len > 2 ? skip_len - 2 : 0;

         if (copy_len >= section_len) {
            copy_len = section_len - 1;
         }
         memset(this_section, 0, section_len);
         memcpy(this_section, skip + 1, copy_len);
         this_section[copy_len] = '\0';
         continue;
      }

      if (this_section[0] == '\0') {
         Log(LOG_WARN, "cfg", "Config %s has content outside a section at line %d: %s", path, line, buf);
         errors++;
         continue;
      }

      if (strcasecmp(this_section, "general") == 0) {
         key = NULL;
         val = NULL;
         char *eq = strchr(skip, '=');

         if (eq) {
            *eq = '\0';
            key = skip;
            val = eq + 1;
            while (*val == ' ' || *val == '\t') {
               val++;
            }
         }

         if (!key) {
            continue;
         }
         char *key_end = key + strlen(key) - 1;
         while (key_end >= key && (*key_end == ' ' || *key_end == '\t')) {
            *key_end-- = '\0';
         }

         if (!key && !val) {
            continue;
         }

         if (val && cfg_formatting_key(key)) {
            cfg_expand_format_escapes(val);
         }

         if (dict_add(newcfg, key, val) != 0) {
            Log(LOG_CRIT, "cfg", "Failed to store key %s at %s:%d", key, path, line);
            errors++;
         }
      } else if (strncasecmp(this_section, "server:", 7) == 0 || strncasecmp(this_section, "theme:", 6) == 0) {
         key = NULL;
         val = NULL;
         char *eq = strchr(skip, '=');
         char fullkey[256];

         if (eq) {
            *eq = '\0';
            key = skip;
            val = eq + 1;
            while (*val == ' ' || *val == '\t') {
               val++;
            }
            bool theme = strncasecmp(this_section, "theme:", 6) == 0;
            strlcpy(fullkey, theme ? "theme:" : "server:", sizeof(fullkey));
            strlcat(fullkey, this_section + (theme ? 6 : 7), sizeof(fullkey));
            strlcat(fullkey, ".", sizeof(fullkey));
            strlcat(fullkey, key, sizeof(fullkey));
            dict_add(newcfg, fullkey, val);
         } else {
            Log(LOG_CRIT, "cfg", "Malformed line parsing |%s| at %s:%d", buf, path, line);
         }
      } else if (strncasecmp(this_section, "callsign-lookup", 15) == 0 && this_section[15] == '\0') {
         key = NULL;
         val = NULL;
         char *eq = strchr(skip, '=');
         char fullkey[256];

         if (eq) {
            *eq = '\0';
            key = skip;
            val = eq + 1;
            while (*val == ' ' || *val == '\t') {
               val++;
            }
            while (*key && (key[strlen(key) - 1] == ' ' || key[strlen(key) - 1] == '\t')) {
               key[strlen(key) - 1] = '\0';
            }

            if (*key) {
               strlcpy(fullkey, "callsign-lookup:", sizeof(fullkey));
               strlcat(fullkey, key, sizeof(fullkey));
               dict_add(newcfg, fullkey, val);
            }
         } else {
            Log(LOG_CRIT, "cfg", "Malformed line parsing |%s| at %s:%d", buf, path, line);
         }
      } else if (strncasecmp(this_section, "site", 4) == 0 && this_section[4] == '\0') {
         key = NULL;
         val = NULL;
         char *eq = strchr(skip, '=');
         char fullkey[256];

         if (eq) {
            *eq = '\0';
            key = skip;
            val = eq + 1;
            while (*val == ' ' || *val == '\t') {
               val++;
            }
            while (*key && (key[strlen(key) - 1] == ' ' || key[strlen(key) - 1] == '\t')) {
               key[strlen(key) - 1] = '\0';
            }

            if (*key) {
               strlcpy(fullkey, "site:", sizeof(fullkey));
               strlcat(fullkey, key, sizeof(fullkey));
               dict_add(newcfg, fullkey, val);
            }
         } else {
            Log(LOG_CRIT, "cfg", "Malformed line parsing |%s| at %s:%d", buf, path, line);
         }
      } else {
         bool registered = false;

         for (cfg_cb_list_t *cbp = cfg_callbacks; cbp; cbp = cbp->next) {
            if (cbp->section && cfg_fnmatch(cbp->section, this_section, 0) == 0 && (!cbp->path || cfg_fnmatch(cbp->path, path, 0) == 0)) {
               registered = true;
               break;
            }
         }

         /* Unknown sections are normal when a helper reads the server's shared config. Registered-but-failed sections are always errors. */
         bool invalid = registered ? !cfg_dispatch_callback(path, line, this_section, buf) : !cfg_ignore_unknown_sections;

         if (invalid) {
            if (cfg_parser_verbose()) {
               Log(LOG_DEBUG, "cfg", "Unhandled or invalid section |%s| at %s:%d", this_section, path, line);
            }
            errors++;
         }
      }
   }

   if (errors > 0) {
      Log(LOG_INFO, "cfg", "cfg loaded %d lines from %s with %d warnings/errors", line, path, errors);
   } else {
      if (cfg_parser_verbose()) {
         Log(LOG_DEBUG, "cfg", "cfg loaded %d lines from %s with no errors", line, path);
      }
   }

   if (fp) {
      fclose(fp);
   }
   // Restore the global cfg pointer. Callers decide what to do with newcfg:
   // initial load takes ownership of it, cfg_reload() merges it into the
   // live cfg and frees it.
   cfg = saved_cfg;

   return newcfg;
}

dict *cfg_load(const char *path) {
   return cfg_load_depth(path, 0);
}

/* Raw INI import deliberately has no dependency on live configuration state.
 * Section names and values are case-sensitive and values remain strings. */
static char *cfg_raw_trim(char *s) {
   while (isspace((unsigned char)*s)) s++;
   size_t n = strlen(s);
   while (n && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
   return s;
}

static dict *cfg_load_raw(const char *path, unsigned flags) {
   FILE *fp = fopen(path, "r");
   if (!fp) return NULL;
   dict *result = dict_new(), *counts = dict_new();
   char buf[32768], section[256] = "";
   unsigned line = 0;
   bool ok = result && counts;
   while (ok && fgets(buf, sizeof(buf), fp)) {
      line++;
      size_t len = strlen(buf);
      if (len == sizeof(buf) - 1 && buf[len - 1] != '\n') {
         ok = false;
         break;
      }
      char *s = cfg_raw_trim(buf);
      if (!*s || *s == ';' || *s == '#') continue;
      if (*s == '[') {
         char *end = strchr(s + 1, ']');
         if (!end || *cfg_raw_trim(end + 1)) {
            ok = false;
            break;
         }
         *end = '\0';
         char *name = cfg_raw_trim(s + 1);
         if (!*name || strchr(name, '.')) {
            ok = false;
            break;
         }
         int n;
         if (flags & CFG_LOAD_UNIQUE_SECTIONS) {
            unsigned count = dict_get_uint(counts, name, 0);
            if (count == UINT_MAX || dict_add_uint(counts, name, ++count)) {
               ok = false;
               break;
            }
            n = snprintf(section, sizeof(section), "%s:%04u", name, count);
         } else {
            n = snprintf(section, sizeof(section), "%s", name);
         }
         if (n < 0 || (size_t)n >= sizeof(section)) ok = false;
         continue;
      }
      char *eq = strchr(s, '=');
      if (!eq) {
         ok = false;
         break;
      }
      *eq = '\0';
      char *key = cfg_raw_trim(s), *value = cfg_raw_trim(eq + 1);
      /* Dot is the namespace separator. Reject ambiguous keys rather than
       * silently merging root keys with qualified section keys. */
      if (!*key || strchr(key, '.')) {
         ok = false;
         break;
      }
      char fullkey[sizeof(buf) + sizeof(section)];
      int n = snprintf(fullkey, sizeof(fullkey), "%s%s%s", section,
                       *section ? "." : "", key);
      if (n < 0 || (size_t)n >= sizeof(fullkey) ||
          dict_add(result, fullkey, value)) ok = false;
   }
   if (ferror(fp)) ok = false;
   fclose(fp);
   if (counts) dict_free(counts);
   if (!ok) {
      Log(LOG_WARN, "cfg", "Raw INI import failed at %s:%u", path, line);
      if (result) dict_free(result);
      return NULL;
   }
   return result;
}

dict *cfg_load_ex(const char *path, unsigned flags) {
   if (!path || (flags & ~(CFG_LOAD_RAW_SECTIONS | CFG_LOAD_UNIQUE_SECTIONS)) ||
       ((flags & CFG_LOAD_UNIQUE_SECTIONS) && !(flags & CFG_LOAD_RAW_SECTIONS))) {
      errno = EINVAL;
      return NULL;
   }
   return flags & CFG_LOAD_RAW_SECTIONS ? cfg_load_raw(path, flags) : cfg_load(path);
}


const char *cfg_get(const char *key) {
   if (!key) {
      Log(LOG_CRIT, "cfg", "got cfg_get with NULL key!");

      return NULL;
   }
   const char *p = dict_get(cfg, key, NULL);

   // nope! try default
   if (!p) {
      if (!default_cfg) {
         Log(LOG_CRAZY, "cfg", "defcfg not found looking for key |%s|", key);

         return NULL;
      }
      p = dict_get(default_cfg, key, NULL);
      Log(LOG_CRAZY, "cfg", "returning default for key |%s|", key);
   } else {
      Log(LOG_CRAZY, "cfg", "returning configured value for key |%s|", key);
   }

   return p;
}

bool cfg_get_bool(const char *key, bool def) {
   return dict_get_bool(cfg, key, def);
}

int cfg_get_int(const char *key, int def) {
   return dict_get_int(cfg, key, def);
}

unsigned int cfg_get_uint(const char *key, unsigned int def) {
   return dict_get_uint(cfg, key, def);
}

unsigned long cfg_get_ulong(const char *key, unsigned long def) {
   return dict_get_ulong(cfg, key, def);
}

// You *MUST* free the return value
const char *cfg_get_exp(const char *key) {
   return dict_get_exp(cfg, key);
}

char *cfg_get_path(const char *key) {
   const char *expanded = cfg_get_exp(key);

   if (!expanded) {
      return NULL;
   }
   char *path = expand_path(expanded);
   free((void *)expanded);

   return path;
}

// ---------------------------------------------------------------
// Config save callbacks
// ---------------------------------------------------------------
cfg_save_cb_entry_t *cfg_save_callbacks = NULL;

bool cfg_add_save_callback(const char *name, cfg_save_cb_t callback) {
   if (!callback) {
      Log(LOG_WARN, "cfg", "Attempt to add NULL save callback");

      return false;
   }

   for (cfg_save_cb_entry_t *cbp = cfg_save_callbacks; cbp; cbp = cbp->next) {
      if (cbp->callback == callback) {
         Log(LOG_WARN, "cfg", "Save callback |%s| already registered", name ? name : "unnamed");

         return false;
      }
   }

   cfg_save_cb_entry_t *cb = malloc(sizeof(cfg_save_cb_entry_t));

   if (!cb) {
      fprintf(stderr, "OOM in cfg_add_save_callback!\n");
      abort();
   }
   memset(cb, 0, sizeof(cfg_save_cb_entry_t));
   cb->name = name;
   cb->callback = callback;
   cb->owns_key = NULL;
   cb->next = NULL;

   if (!cfg_save_callbacks) {
      cfg_save_callbacks = cb;
   } else {
      cfg_save_cb_entry_t *p = cfg_save_callbacks;

      while (p->next) {
         p = p->next;
      }
      p->next = cb;
   }

   if (cfg_parser_verbose()) {
      Log(LOG_DEBUG, "cfg", "Registered save callback |%s| at <%p>", name ? name : "unnamed", callback);
   }

   return true;
}

bool cfg_add_owned_save_callback(const char *name, cfg_save_cb_t callback, bool (*owns_key)(const char *key)) {
   if (!owns_key || !cfg_add_save_callback(name, callback)) {
      return false;
   }

   for (cfg_save_cb_entry_t *entry = cfg_save_callbacks; entry; entry = entry->next) {
      if (entry->callback == callback) {
         entry->owns_key = owns_key;

         return true;
      }
   }

   return false;
}

bool cfg_remove_save_callback(cfg_save_cb_t callback) {
   if (!callback) {
      return false;
   }

   for (cfg_save_cb_entry_t *cbp = cfg_save_callbacks, *prev = NULL; cbp; prev = cbp, cbp = cbp->next) {
      if (cbp->callback == callback) {
         if (prev) {
            prev->next = cbp->next;
         } else {
            cfg_save_callbacks = cbp->next;
         }
         free(cbp);

         return true;
      }
   }

   Log(LOG_CRIT, "cfg", "Save callback at <%p> not found for removal", callback);

   return false;
}

// Returns true when all save callbacks succeed.
bool cfg_run_save_callbacks(FILE *fp, const char *path) {
   if (!fp || !path) {
      return false;
   }
   bool errors = false;

   for (cfg_save_cb_entry_t *cbp = cfg_save_callbacks; cbp; cbp = cbp->next) {
      Log(LOG_DEBUG, "cfg", "Running save callback |%s| at <%p>", cbp->name ? cbp->name : "unnamed", cbp->callback);

      if (!cbp->callback(fp, path)) {
         Log(LOG_CRIT, "cfg", "Save callback |%s| reported errors saving %s", cbp->name ? cbp->name : "unnamed", path);
         errors = true;
      }
   }

   return !errors;
}

static void cfg_write_wrapped(FILE *fp, const char *key, const char *value);

static void cfg_print_servers(dict *d, FILE *fp) {
   if (!d || !fp) {
      return;
   }

   const char *key;
   char *val;
   int rank = 0;
   dict *seen = dict_new();

   while ((rank = dict_enumerate(d, rank, &key, &val)) >= 0) {
      if (strncmp(key, "server:", 7) != 0) {
         continue;
      }
      const char *name_start = key + 7;
      const char *dot = strstr(name_start, ".server.");

      if (!dot) {
         size_t length = strlen(name_start);
         const char *suffixes[] = {".autojoin.rig", ".autojoin"};

         for (unsigned i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
            size_t suffix_length = strlen(suffixes[i]);

            if (length > suffix_length && !strcmp(name_start + length - suffix_length, suffixes[i])) {
               dot = name_start + length - suffix_length;
               break;
            }
         }
      }

      if (!dot) {
         dot = strchr(name_start, '.');
      }

      if (!dot) {
         continue;
      }
      size_t name_len = dot - name_start;
      char name[512];

      if (name_len >= sizeof(name)) {
         continue;
      }
      strlcpy(name, name_start, name_len + 1);
      name[name_len] = '\0';

      if (dict_get(seen, name, NULL)) {
         continue;
      }
      dict_add(seen, name, (char *)"1");

      fprintf(fp, "[server:%s]\n", name);

      int inner_rank = 0;
      const char *inner_key;
      char *inner_val;
      while ((inner_rank = dict_enumerate(d, inner_rank, &inner_key, &inner_val)) >= 0) {
         if (strncmp(inner_key, "server:", 7) == 0) {
            const char *inner_name = inner_key + 7;

            if (strncmp(inner_name, name, name_len) == 0 && inner_name[name_len] == '.') {
               cfg_write_wrapped(fp, inner_name + name_len + 1, inner_val);
            }
         }
      }
      fputc('\n', fp);
   }
   dict_free(seen);
}

typedef struct cfg_save_entry {
   const char *key;
   char *value;
} cfg_save_entry_t;

static bool cfg_save_entry_is_skipped(const char *key) {
   if (!key) {
      return true;
   }

   if (strncmp(key, "server:", 7) == 0) {
      return true;
   }

   if (strncmp(key, "network.", 8) == 0) {
      return true;
   }

   for (cfg_save_cb_entry_t *entry = cfg_save_callbacks; entry; entry = entry->next) {
      if (entry->owns_key && entry->owns_key(key)) {
         return true;
      }
   }

   /* Legacy scalar CSS setting: [gtk-css] is authoritative now. Do not copy the obsolete key back into a saved configuration. */
   if (strcmp(key, "ui.gtk.css") == 0) {
      return true;
   }

   return false;
}

static int cfg_save_entry_compare(const void *left, const void *right) {
   const cfg_save_entry_t *a = left;
   const cfg_save_entry_t *b = right;
   const char *a_colon = strchr(a->key, ':');
   const char *b_colon = strchr(b->key, ':');

   /* Keep ordinary [general] keys before section-qualified keys. */
   if (!a_colon && b_colon) {
      return -1;
   }

   if (a_colon && !b_colon) {
      return 1;
   }

   if (!a_colon && !b_colon) {
      return strcmp(a->key, b->key);
   }

   size_t a_section_len = (size_t)(a_colon - a->key);
   size_t b_section_len = (size_t)(b_colon - b->key);
   size_t common = a_section_len < b_section_len ? a_section_len : b_section_len;
   int section_cmp = strncmp(a->key, b->key, common);

   if (section_cmp != 0) {
      return section_cmp;
   }

   if (a_section_len != b_section_len) {
      return a_section_len < b_section_len ? -1 : 1;
   }

   return strcmp(a_colon + 1, b_colon + 1);
}

static bool cfg_save_entry_same_section(const cfg_save_entry_t *entry, const char *section, size_t section_len) {
   const char *colon = strchr(entry->key, ':');

   return colon && (size_t)(colon - entry->key) == section_len && strncmp(entry->key, section, section_len) == 0;
}

/* Keep generated configuration readable by wrapping long values at 80 columns. Continuation indentation is deliberately part of the syntax:
 * cfg_load() removes it before joining the fragments, so it does not become part of the stored value. */
static void cfg_write_wrapped(FILE *fp, const char *key, const char *value) {
   const size_t max_columns = 80;
   const char *text = value ? value : "";
   size_t indent = strlen(key) + 1; /* the characters through '=' */
   size_t capacity = indent < max_columns ? max_columns - indent : 1;
   bool first_line = true;

   while (true) {
      size_t remaining = strlen(text);
      size_t chunk = remaining;

      if (remaining > capacity) {
         /* Reserve one column for the continuation backslash. */
         chunk = capacity > 1 ? capacity - 1 : 1;
      }

      if (first_line) {
         fprintf(fp, "%s=", key);
         first_line = false;
      } else {
         for (size_t i = 0; i < indent; i++) {
            fputc(' ', fp);
         }
      }

      if (chunk > 0) {
         fwrite(text, 1, chunk, fp);
         text += chunk;
      }

      if (remaining > chunk) {
         fputs("\\\n", fp);
         continue;
      }
      fputc('\n', fp);
      break;
   }
}

static bool cfg_save_values(dict *d, const char *path, bool complete) {
   // Back up the existing config before overwriting it. Keep two-digit
   // sequence numbers so multiple saves on the same day remain distinct.
   if (file_exists(path)) {
      time_t now = time(NULL);
      struct tm tm_buf;
      if (!rr_localtime_r(&now, &tm_buf)) return false;
      char backup[PATH_MAX];
      bool backed_up = false;

      for (unsigned int sequence = 1; sequence <= 99; sequence++) {
         int written =
            snprintf(backup, sizeof(backup), "%s.%04d%02d%02d.%02u.cfg.old", path, tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday, sequence);

         if (written < 0 || (size_t)written >= sizeof(backup)) {
            Log(LOG_WARN, "cfg", "Config backup path is too long for '%s'", path);

            return false;
         }

         if (file_exists(backup)) {
            continue;
         }

         if (rename(path, backup) == 0) {
            Log(LOG_INFO, "cfg", "Saved previous config as '%s'", backup);
            backed_up = true;
         } else {
            Log(LOG_WARN, "cfg", "Failed to back up config '%s' to '%s': %d:%s", path, backup, errno, strerror(errno));
         }
         break;
      }

      if (!backed_up) {
         Log(LOG_CRIT, "cfg", "Unable to create a backup before saving '%s'", path);

         return false;
      }
   }

   FILE *fp = fopen(path, "w");

   if (!fp) {
      Log(LOG_CRIT, "cfg", "Failed to open save file: '%s': %d:%s", path, errno, strerror(errno));

      return false;
   }
   dict *merged = NULL;

   // Right-side argument overrides defaults
   merged = dict_merge_new(complete ? default_cfg : d, d);

   /* Collect entries once so the output is deterministic and section-qualified keys can be written back in the INI section form accepted by the loader. For
    * example, fwdsp:path becomes [fwdsp] path=... . */
   cfg_save_entry_t *entries = NULL;
   size_t entry_count = 0;
   size_t entry_capacity = 0;
   int rank = 0;
   const char *key;
   char *val;
   while ((rank = dict_enumerate(merged, rank, &key, &val)) >= 0) {
      if (cfg_save_entry_is_skipped(key)) {
         continue;
      }

      if (entry_count == entry_capacity) {
         size_t next = entry_capacity ? entry_capacity * 2 : 64;
         cfg_save_entry_t *grown = realloc(entries, next * sizeof(*entries));

         if (!grown) {
            Log(LOG_CRIT, "cfg", "Unable to allocate configuration save entries");
            free(entries);
            dict_free(merged);
            fclose(fp);

            return false;
         }
         entries = grown;
         entry_capacity = next;
      }
      entries[entry_count].key = key;
      entries[entry_count].value = val;
      entry_count++;
   }
   qsort(entries, entry_count, sizeof(*entries), cfg_save_entry_compare);

   fprintf(fp, "[general]\n");
   size_t i = 0;

   for (; i < entry_count; i++) {
      if (strchr(entries[i].key, ':')) {
         break;
      }
      cfg_write_wrapped(fp, entries[i].key, entries[i].value);
   }

   while (i < entry_count) {
      const char *colon = strchr(entries[i].key, ':');

      if (!colon) {
         i++;
         continue;
      }

      if (strncmp(entries[i].key, "theme:", 6) == 0) {
         const char *name = entries[i].key + 6;
         const char *dot = strchr(name, '.');

         if (!dot) {
            i++;
            continue;
         }
         size_t length = (size_t)(dot - entries[i].key) + 1;
         fprintf(fp, "\n[theme:%.*s]\n", (int)(dot - name), name);
         const char *group = entries[i].key;
         while (i < entry_count && !strncmp(entries[i].key, group, length)) {
            cfg_write_wrapped(fp, entries[i].key + length, entries[i].value);
            i++;
         }
         continue;
      }
      size_t section_len = (size_t)(colon - entries[i].key);
      const char *section_name = entries[i].key;

      if (section_len == 8 && strncmp(section_name, "pipeline", 8) == 0) {
         section_name = "pipelines";
      }
      fprintf(fp, "\n[%.*s]\n", (int)(section_name == entries[i].key ? section_len : 9), section_name);
      while (i < entry_count && cfg_save_entry_same_section(entries + i, entries[i].key, section_len)) {
         const char *entry_colon = strchr(entries[i].key, ':');
         cfg_write_wrapped(fp, entry_colon + 1, entries[i].value);
         i++;
      }
   }
   free(entries);
   dict_free(merged);

   // Print the server sections
   cfg_print_servers(d, fp);

   // Let registered modules emit their own sections (network:autojoin, etc)
   if (complete) {
      cfg_run_save_callbacks(fp, path);
   }

   fflush(fp);
   fclose(fp);

   return true;
}

bool cfg_save(dict *d, const char *path) {
   return cfg_save_values(d, path, true);
}

bool cfg_save_overrides(dict *d, const char *path) {
   return cfg_save_values(d, path, false);
}

/* PARITY: rustyrig-www/js/webui.config.js */
/* Presence must be checked independently of dict_get(): NULL is a valid value. */
static bool cfg_dict_has_key(dict *d, const char *wanted) {
   int rank = 0;
   const char *key;
   dict_value_t val;
   val_type_t type;

   while ((rank = dict_enumerate_typed(d, rank, &key, &val, &type)) >= 0) {
      if (strcmp(key, wanted) == 0) {
         return true;
      }
   }
   return false;
}

/* PARITY: rustyrig-www/js/webui.config.js */
bool cfg_apply_new(dict *oldcfg, dict *newcfg) {
   if (!cfg || !newcfg || newcfg == cfg) {
      Log(LOG_CRIT, "cfg", "cfg_apply_new: invalid live/new configuration");

      return false;
   }

   /* Capture changes before modifying the live dictionary. dict_diff() compares native types and values, including NULL and numeric values. */
   dict *changes = dict_diff(cfg, newcfg);

   if (!changes) {
      return false;
   }

   /* Prepare a complete replacement first, so an allocation failure cannot leave the live dictionary partially updated. */
   dict *staged = dict_clone(newcfg);

   if (!staged) {
      dict_free(changes);

      return false;
   }

   /* Preserve the stable address of cfg for modules holding its pointer. */
   dict old_contents = *cfg;
   *cfg = *staged;
   *staged = old_contents;

   int added = 0, changed = 0, removed = 0;
   int rank = 0;
   const char *key;
   dict_value_t value;
   val_type_t type;

   while ((rank = dict_enumerate_typed(changes, rank, &key, &value, &type)) >= 0) {
      bool exists_now = cfg_dict_has_key(cfg, key);
      bool existed = cfg_dict_has_key(staged, key);

      if (!exists_now) {
         removed++;
      } else if (existed) {
         changed++;
      } else {
         added++;
      }
      reload_event_run(key);
   }
   reload_event_run(NULL);

   Log(LOG_INFO, "cfg", "cfg_apply_new: %d added, %d changed, %d removed", added, changed, removed);
   dict_free(changes);
   dict_free(staged);

   if (oldcfg && oldcfg != cfg && oldcfg != newcfg) {
      dict_free(oldcfg);
   }
   dict_free(newcfg);

   return true;
}

/*
 * Reload a config file into the global cfg dict. The caller may pass a specific config file name; if NULL, the currently loaded config_file is re-read.
 */
bool cfg_reload(const char *filename) {
   const char *path = filename ? filename : config_file;

   if (!path) {
      Log(LOG_CRIT, "cfg", "cfg_reload: No config file to reload");

      return false;
   }

   Log(LOG_INFO, "cfg", "cfg_reload: Starting config reload from %s", path);

   dict *newcfg = cfg_load(path);

   if (!newcfg) {
      Log(LOG_CRIT, "cfg", "cfg_reload: Failed to load config from %s", path);

      return false;
   }

   cfg_apply_new(cfg, newcfg);
   Log(LOG_INFO, "cfg", "cfg_reload: Finished reloading config from %s", path);

   return true;
}

void cfg_fini(void) {
   cfg_cb_list_t *cb = cfg_callbacks;
   while (cb) {
      cfg_cb_list_t *next = cb->next;
      free((void *)cb->path);
      free((void *)cb->section);
      free(cb);
      cb = next;
   }
   cfg_callbacks = NULL;

   cfg_save_cb_entry_t *save_cb = cfg_save_callbacks;
   while (save_cb) {
      cfg_save_cb_entry_t *next = save_cb->next;
      free(save_cb);
      save_cb = next;
   }
   cfg_save_callbacks = NULL;

   reload_event_t *event = reload_events;
   while (event) {
      reload_event_t *next = event->next;
      free(event->key);
      free(event->note);
      free(event);
      event = next;
   }
   reload_events = NULL;

   if (cfg && cfg != default_cfg) {
      dict_free(cfg);
   }
   cfg = NULL;

   if (default_cfg) {
      dict_free(default_cfg);
      default_cfg = NULL;
   }

   free((void *)config_file);
   config_file = NULL;
}

///////////////////
// Reload Events //
///////////////////
// This facility allows us to notify modules when a configuration key is changed
reload_event_t *reload_events = NULL;

reload_event_t *reload_event_add(const char *key, cfg_reload_cb_t callback, const char *note) {
   /* A NULL key registers a callback for a completed configuration reload. */
   if (!callback) {
      return NULL;
   }
   reload_event_t *r = malloc(sizeof(reload_event_t));

   if (r == NULL) {
      fprintf(stderr, "OOM in reload_event_add!\n");

      return NULL;
   }
   memset(r, 0, sizeof(reload_event_t));

   if (key && (r->key = strdup(key)) == NULL) {
      abort();
   }
   r->callback = callback;

   if (note) {
      if ((r->note = strdup(note)) == NULL) {
         abort();
      }
   }

   // Find the end of the list and append it.  The first registration must
   // become the list head; losing it here silently disables every reload
   // callback until a later registration happens.
   if (!reload_events) {
      reload_events = r;
   } else {
      reload_event_t *ep = reload_events;
      while (ep->next) {
         ep = ep->next;
      }
      ep->next = r;
   }

   return r;
}

bool reload_event_list(const char *key) {
   if (!key) {
      return true;
   }
   reload_event_t *r = reload_events;

   Log(LOG_DEBUG, "cfg", "****** rel dump ******\n");
   r = reload_event_find(key, NULL);
   while (r) {
      Log(LOG_DEBUG, "cfg", "* %s has callback at <%p>: %s\n", r->key, r->callback, r->note ? r->note : "*** No note ***");
      r = r->next;
   }
   Log(LOG_DEBUG, "cfg", "**********************\n");

   return false;
}

// Find an event in the linked list
reload_event_t *reload_event_find(const char *key, cfg_reload_cb_t callback) {
   reload_event_t *r = reload_events;

   // one or both must be passed
   if (!key && !callback) {
      return NULL;
   }
   while (r) {
      bool match_key = false, match_cb = false;

      if ((!key && !r->key) || (key && r->key && strcasecmp(key, r->key) == 0)) {
         match_key = true;
      }

      if (callback && r->callback && callback == r->callback) {
         match_cb = true;
      }
      Log(LOG_DEBUG, "cfg", "reload_event_find matched entry at <%p>, key: %s <%p>, callback:%s <%p>", r, (match_key ? "true" : "false"), r->key,
          (match_cb ? "true" : "false"), r->callback);

      // If (no key or key matches) and (no callback or callback matches),
      // return the entry
      if ((!key || match_key) && (!callback || match_cb)) {
         return r;
      }
      r = r->next;
   }
   return NULL;
}

bool reload_event_run(const char *key) {
   if (!reload_events) {
      return false;
   }
   bool ran = false;

   for (reload_event_t *rl = reload_events; rl; rl = rl->next) {
      bool match = (!key && !rl->key) || (key && rl->key && strcasecmp(key, rl->key) == 0);

      if (match) {
         Log(LOG_DEBUG, "cfg", "reload: run callback at <%p> for key '%s'", rl->callback, key ? key : "<complete>");
         rl->callback(key);
         ran = true;
      }
   }

   return ran;
}

// Remove a reload event from the list
bool reload_event_remove(reload_event_t *evt) {
   if (!evt) {
      return false;
   }

   reload_event_t **link = &reload_events;
   while (*link && *link != evt) {
      link = &(*link)->next;
   }

   if (!*link) {
      return false;
   }

   *link = evt->next;
   free(evt->key);
   free(evt->note);
   free(evt);

   return true;
}
