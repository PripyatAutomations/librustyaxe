//
// logger.h
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
#if !defined(__rr_common_logger_h)
#define __rr_common_logger_h
#include <stdarg.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <glib.h>
#include <librustyaxe/config.h>

enum LogPriority {
   LOG_NONE = -1,
   LOG_CRIT,  // Auditing events
   LOG_AUDIT, // Critical problems
   LOG_WARN,  // Warnings
   LOG_INFO,  // Useful information of a non-important nature
   LOG_DEBUG, // Most commonly useful for debugging problems,
   // a balance of verbosity and speed
   LOG_CRAZY, // Many usually useless messages, which can aid
   // with debugging but too noisy for typical
   // debugging use
   LOG_BLITZKREIG // unmanagably noisy and will slow the program
   // greatly - for debugging only!
};

struct log_priority {
   enum LogPriority prio;
   const char *msg;
};
typedef enum LogPriority logpriority_t;

enum log_callback_policy { LOG_CALLBACK_RAW = 0, LOG_CALLBACK_FILTERED = 1 };

struct log_callback {
   enum LogPriority prio;
   const char *msg;
   bool (*callback)(logpriority_t priority, const char *subsys, const char *fmt, va_list ap);
   enum log_callback_policy policy;
   struct log_callback *next;
};

struct log_event_data {
   logpriority_t priority;
   char subsys[64];
   char message[1024];
};

extern FILE *logfp;
extern int log_level;
extern void Log(logpriority_t priority, const char *subsys, const char *fmt, ...);
void logger_init(const char *logfile, bool tui_mode);
/* Core/owner-thread operation: open first, replace destination only on
 * success; preserves callbacks, filters, and asynchronous logging. */
bool logger_reopen(const char *path);
/* Update terminal output policy if GUI startup falls back to TUI. */
void logger_set_tui_mode(bool tui_mode);
/* Migrate the worker log drain to a specific GLib context; NULL selects default. */
void logger_set_drain_context(GMainContext *context);
/* Override the configured timestamp policy for embedded/subprocess logs. */
void logger_set_show_timestamp(bool enabled);
/* Server policy: auth/audit namespaces at INFO or higher survive local filters. */
void logger_set_security_floor(bool enabled);
/* Mirror a directly persisted, attributed audit event without calling Log()
 * or its raw audit callback again. No-op if syslog is disabled. */
void logger_syslog_audit(const char *subsystem, const char *message);
extern void hash_to_hex(char *dest, const uint8_t *hash, size_t len);
extern char latest_timestamp[64];
extern int update_timestamp(void);
extern enum LogPriority log_priority_from_str(const char *priority);
extern const char *log_priority_to_str(logpriority_t priority);
extern void logger_end(void);

/* Every subscriber explicitly selects raw delivery or output-filtered delivery. Filtered callbacks respect verbosity and rate limiting; raw callbacks receive
 * original events regardless of console/logfile settings. */
extern struct log_callback *log_add_callback_token(bool (*callback)(logpriority_t, const char *, const char *, va_list), enum log_callback_policy policy);
extern bool log_add_callback(bool (*callback)(logpriority_t, const char *, const char *, va_list), enum log_callback_policy policy);
extern bool log_remove_callback(struct log_callback *log_callback);

// Filters
extern bool log_add_filter(const char *pattern, logpriority_t level);
extern void log_clear_filters(void);
extern bool debug_filter(const char *subsys, logpriority_t msg_level);
/* Server-owned temporary diagnostic verbosity. Raises selected INFO/DEBUG
 * visibility only; never changes persistent filters or AUDIT delivery.
 * Patterns are restricted to non-security diagnostic namespaces and expire
 * against a monotonic clock even without a client connection. Zero duration
 * and empty spec clear the override. */
bool logger_diagnostic_override_set(const char *spec, unsigned seconds);
unsigned logger_diagnostic_override_remaining(void);


#endif // !defined(__rr_common_logger_h)
