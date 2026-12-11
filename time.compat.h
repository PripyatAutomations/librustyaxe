// SPDX-License-Identifier: MIT
#ifndef LIBRUSTYAXE_TIME_COMPAT_H
#define LIBRUSTYAXE_TIME_COMPAT_H
#include <time.h>
#include <stddef.h>
/* UCRT's *_s functions return errno_t with reversed parameters. */
static inline struct tm *rr_localtime_r(const time_t *timep, struct tm *out) {
#ifdef _WIN32
   return localtime_s(out, timep) == 0 ? out : NULL;
#else
   return localtime_r(timep, out);
#endif
}
static inline struct tm *rr_gmtime_r(const time_t *timep, struct tm *out) {
#ifdef _WIN32
   return gmtime_s(out, timep) == 0 ? out : NULL;
#else
   return gmtime_r(timep, out);
#endif
}
#endif
