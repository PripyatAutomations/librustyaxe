/* SPDX-License-Identifier: MIT */
#ifndef RUSTYUI_CONFIRM_H
#define RUSTYUI_CONFIRM_H
#include <stdbool.h>
#include <stddef.h>
/* Frontend-neutral specification for an explicit privileged-operation prompt.
 * This is NOT authentication, an authorization grant or a sudo substitute.
 * The server must check roles again before executing the operation.
 * No callback is invoked by this library: UI handles user consent locally. */
typedef enum {
   RRUI_CONFIRM_CAUTION=1,
   RRUI_CONFIRM_DISRUPTIVE=2,
   RRUI_CONFIRM_PRIVILEGED=3
} rrui_confirm_severity_t;
typedef struct {
   const char *title;
   const char *summary;
   const char *impact;
   const char *target;
   const char *required_role;
   const char *confirmation; /* Exact phrase to type, NULL for button-only. */
   rrui_confirm_severity_t severity;
} rrui_confirm_spec_t;
/* Fails closed on empty labels or unsupported severity. */
bool rrui_confirm_valid(const rrui_confirm_spec_t *spec);
/* The caller must always ask the human; this only validates their answer.
 * Nonempty challenge phrases are case-sensitive, with no trimming. */
bool rrui_confirm_response(const rrui_confirm_spec_t *spec,
                           bool accepted,const char *typed);
#endif
