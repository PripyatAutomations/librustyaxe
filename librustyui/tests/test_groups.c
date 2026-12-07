/* SPDX-License-Identifier: MIT */
#include <librustyui/groups.h>
#include <assert.h>
int main(void) {
   rrui_groups_t *groups=rrui_groups_new();
   assert(!rrui_group_name_valid(" ",64));
   assert(rrui_group_name_valid("CW QRP",64));
   assert(rrui_groups_add(groups,"CW QRP"));
   assert(!rrui_groups_add(groups,"cw qrp"));
   assert(rrui_groups_contains(groups,"CW QRP"));
   assert(rrui_groups_rename(groups,"CW QRP","SSTV"));
   assert(!rrui_groups_contains(groups,"CW QRP"));
   assert(rrui_groups_remove(groups,"sstv"));
   rrui_groups_free(groups);
   return 0;
}
