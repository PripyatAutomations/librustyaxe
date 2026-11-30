/* SPDX-License-Identifier: MIT */
#include <librustyui/confirm.h>
#include <string.h>
static bool nonempty(const char *s) {
   return s && *s;
}
bool rrui_confirm_valid(const rrui_confirm_spec_t *spec) {
   if(!spec || !nonempty(spec->title) ||
      !nonempty(spec->summary) || !nonempty(spec->impact) ||
      !nonempty(spec->target) || !nonempty(spec->required_role) ||
      spec->severity<RRUI_CONFIRM_CAUTION ||
      spec->severity>RRUI_CONFIRM_PRIVILEGED) {
      return false;
   }
   if(spec->confirmation && !*spec->confirmation) { return false; }
   return true;
}
bool rrui_confirm_response(const rrui_confirm_spec_t *spec,
                           bool accepted,const char *typed) {
   if(!accepted || !rrui_confirm_valid(spec)) { return false; }
   return !spec->confirmation ||
      (typed && !strcmp(spec->confirmation,typed));
}
