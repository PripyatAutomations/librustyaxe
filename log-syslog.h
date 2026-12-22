/* SPDX-License-Identifier: MIT */
#ifndef RA_LOG_SYSLOG_H
#define RA_LOG_SYSLOG_H
#include <time.h>
#include <librustyaxe/logger.h>
void ra_syslog_start(const char *uri, const char *hostname, const char *app);
void ra_syslog_stop(void);
bool ra_syslog_enabled(void);
void ra_syslog_submit(logpriority_t priority, const char *subsystem, const char *message,
                      const struct timespec *submitted, bool protected);
#endif
