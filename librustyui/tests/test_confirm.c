/* SPDX-License-Identifier: MIT */
#include <librustyui/confirm.h>
#include <assert.h>
#include <stdio.h>
int main(void) {
   rrui_confirm_spec_t spec = {.title = "Apply server routing",
                               .summary = "Change live PCM cables",
                               .impact = "Active listeners may lose audio",
                               .target = "node-a",
                               .required_role = "owner or superadmin",
                               .confirmation = "APPLY",
                               .severity = RRUI_CONFIRM_PRIVILEGED};
   assert(rrui_confirm_valid(&spec));
   assert(!rrui_confirm_response(&spec, false, "APPLY"));
   assert(!rrui_confirm_response(&spec, true, NULL));
   assert(!rrui_confirm_response(&spec, true, "apply"));
   assert(rrui_confirm_response(&spec, true, "APPLY"));
   spec.confirmation = NULL;
   assert(rrui_confirm_response(&spec, true, NULL));
   spec.impact = "";
   assert(!rrui_confirm_valid(&spec));
   assert(!rrui_confirm_response(&spec, true, NULL));
   puts("PASS: backend-neutral privileged action confirmation fails closed");
   return 0;
}
