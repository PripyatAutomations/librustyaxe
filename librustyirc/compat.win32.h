/* SPDX-License-Identifier: MIT */
#ifndef RUSTYIRC_COMPAT_WIN32_H
#define RUSTYIRC_COMPAT_WIN32_H
#ifdef _WIN32
#include <glib.h>
#include <string.h>
/* IRC protocol commands are ASCII; UCRT does not supply GNU strcasestr(). */
static inline const char *rr_irc_strcasestr(const char *haystack, const char *needle) {
   if (!haystack || !needle) return NULL;
   if (!*needle) return haystack;
   size_t length = strlen(needle);
   for (const char *p = haystack; *p; p++) {
      if (g_ascii_strncasecmp(p, needle, length) == 0) return p;
   }
   return NULL;
}
#define strcasestr rr_irc_strcasestr
#endif
#endif
