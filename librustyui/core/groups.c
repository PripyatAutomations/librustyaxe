/* SPDX-License-Identifier: MIT */
#include <librustyui/groups.h>
#include <glib.h>
#include <string.h>
struct rrui_groups { GHashTable *names; };
bool rrui_group_name_valid(const char *name, size_t max_bytes) {
   if (!name || !*name || !max_bytes || strlen(name) >= max_bytes ||
       !g_utf8_validate(name, -1, NULL)) return false;
   if (g_ascii_isspace(name[0]) || g_ascii_isspace(name[strlen(name)-1]))
      return false;
   for (const unsigned char *p=(const unsigned char *)name; *p; p++)
      if (*p < 32 || *p == 127) return false;
   return true;
}
rrui_groups_t *rrui_groups_new(void) {
   rrui_groups_t *groups = g_new0(rrui_groups_t, 1);
   groups->names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
   return groups;
}
void rrui_groups_free(rrui_groups_t *groups) {
   if (groups) { g_hash_table_destroy(groups->names); g_free(groups); }
}
static char *group_key(const char *name) { return g_utf8_casefold(name, -1); }
bool rrui_groups_contains(const rrui_groups_t *groups, const char *name) {
   if (!groups || !name) return false;
   char *key = group_key(name);
   bool found = g_hash_table_contains(groups->names, key);
   g_free(key);
   return found;
}
bool rrui_groups_add(rrui_groups_t *groups, const char *name) {
   if (!groups || !rrui_group_name_valid(name, 256) || rrui_groups_contains(groups,name)) return false;
   g_hash_table_add(groups->names, group_key(name));
   return true;
}
bool rrui_groups_rename(rrui_groups_t *groups, const char *old_name, const char *new_name) {
   if (!groups || !rrui_groups_contains(groups,old_name) ||
       !rrui_group_name_valid(new_name, 256) || rrui_groups_contains(groups,new_name)) return false;
   char *old_key = group_key(old_name);
   g_hash_table_remove(groups->names, old_key);
   g_free(old_key);
   return rrui_groups_add(groups,new_name);
}
bool rrui_groups_remove(rrui_groups_t *groups, const char *name) {
   if (!groups || !name) return false;
   char *key=group_key(name);
   bool ok=g_hash_table_remove(groups->names,key);
   g_free(key);
   return ok;
}
