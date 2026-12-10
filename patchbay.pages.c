/* SPDX-License-Identifier: MIT */
#include "patchbay.pages.h"
#include <glib.h>
#include <string.h>
typedef struct {
   char id[RR_PAGES_NODE_MAX];
   uint32_t page;
} placement_t;
struct rr_pages {
   GArray *pages; /* rr_page_info_t */
   GArray *nodes; /* placement_t */
   uint32_t next_id;
};
static int page_idx(const rr_pages_t *p, uint32_t id) {
   if (!p) {
      return -1;
   }
   for (guint i = 0; i < p->pages->len; i++) {
      if (g_array_index(p->pages, rr_page_info_t, i).id == id) {
         return (int)i;
      }
   }
   return -1;
}
static int node_idx(const rr_pages_t *p, const char *id) {
   if (!p || !id) {
      return -1;
   }
   for (guint i = 0; i < p->nodes->len; i++) {
      if (!strcmp(g_array_index(p->nodes, placement_t, i).id, id)) {
         return (int)i;
      }
   }
   return -1;
}
static bool valid_text(const char *s, size_t max) {
   return s && strlen(s) < max && g_utf8_validate(s, -1, NULL) && !strchr(s, '\n') && !strchr(s, '\r');
}
static bool valid_id(const char *id) {
   if (!id || !*id || strlen(id) >= RR_PAGES_NODE_MAX) {
      return false;
   }
   for (const unsigned char *s = (const unsigned char *)id; *s; s++) {
      if (!g_ascii_isalnum(*s) && *s != '.' && *s != '_' && *s != '-') {
         return false;
      }
   }
   return true;
}
rr_pages_t *rr_pages_new(void) {
   rr_pages_t *p = g_new0(rr_pages_t, 1);
   p->pages = g_array_new(FALSE, FALSE, sizeof(rr_page_info_t));
   p->nodes = g_array_new(FALSE, FALSE, sizeof(placement_t));
   p->next_id = 2;
   rr_page_info_t first = {.id = 1};
   g_array_append_val(p->pages, first);
   return p;
}
void rr_pages_free(rr_pages_t *p) {
   if (!p) {
      return;
   }
   g_array_unref(p->pages);
   g_array_unref(p->nodes);
   g_free(p);
}
bool rr_pages_add(rr_pages_t *p, uint32_t *id) {
   if (!p || p->pages->len >= RR_PAGES_MAX || !p->next_id) {
      return false;
   }
   rr_page_info_t page = {.id = p->next_id++};
   g_array_append_val(p->pages, page);
   if (id) {
      *id = page.id;
   }
   return true;
}
bool rr_pages_update(rr_pages_t *p, uint32_t id, const char *name, const char *description) {
   int i = page_idx(p, id);
   if (i < 0 || !valid_text(name, RR_PAGES_NAME_MAX) || !valid_text(description, RR_PAGES_DESC_MAX)) {
      return false;
   }
   rr_page_info_t *pg = &g_array_index(p->pages, rr_page_info_t, i);
   g_strlcpy(pg->name, name, sizeof(pg->name));
   g_strlcpy(pg->description, description, sizeof(pg->description));
   return true;
}
bool rr_pages_get(const rr_pages_t *p, uint32_t id, rr_page_info_t *out) {
   int i = page_idx(p, id);
   if (i < 0 || !out) {
      return false;
   }
   *out = g_array_index(p->pages, rr_page_info_t, i);
   return true;
}
size_t rr_pages_count(const rr_pages_t *p) {
   return p ? p->pages->len : 0;
}
bool rr_pages_at(const rr_pages_t *p, size_t index, rr_page_info_t *out) {
   if (!p || index >= p->pages->len || !out) {
      return false;
   }
   *out = g_array_index(p->pages, rr_page_info_t, index);
   return true;
}
bool rr_pages_reorder(rr_pages_t *p, const uint32_t *ids, size_t count) {
   if (!p || !ids || count != p->pages->len || count > RR_PAGES_MAX) {
      return false;
   }
   rr_page_info_t ordered[RR_PAGES_MAX];
   bool seen[RR_PAGES_MAX] = {false};
   for (size_t i = 0; i < count; i++) {
      int index = page_idx(p, ids[i]);
      if (index < 0 || seen[index]) {
         return false;
      }
      seen[index] = true;
      ordered[i] = g_array_index(p->pages, rr_page_info_t, index);
   }
   memcpy(p->pages->data, ordered, count * sizeof(ordered[0]));
   return true;
}
bool rr_pages_page_empty(const rr_pages_t *p, uint32_t id) {
   if (!p || page_idx(p, id) < 0) return false;
   for (guint i = 0; i < p->nodes->len; i++)
      if (g_array_index(p->nodes, placement_t, i).page == id) return false;
   return true;
}
bool rr_pages_remove(rr_pages_t *p, uint32_t id) {
   int i = page_idx(p, id);
   if (i < 0 || id == 1) {
      return false;
   }
   for (guint j = 0; j < p->nodes->len;) {
      if (g_array_index(p->nodes, placement_t, j).page == id) {
         g_array_remove_index(p->nodes, j);
      } else {
         j++;
      }
   }
   g_array_remove_index(p->pages, i);
   return true;
}
bool rr_pages_move(rr_pages_t *p, const char *id, uint32_t page_id) {
   if (!p || !valid_id(id) || page_idx(p, page_id) < 0) {
      return false;
   }
   int i = node_idx(p, id);
   if (page_id == 1) {
      if (i >= 0) {
         g_array_remove_index(p->nodes, i);
      }
      return true;
   }
   if (i >= 0) {
      g_array_index(p->nodes, placement_t, i).page = page_id;
   } else {
      placement_t n = {.page = page_id};
      g_strlcpy(n.id, id, sizeof(n.id));
      g_array_append_val(p->nodes, n);
   }
   return true;
}
uint32_t rr_pages_node(const rr_pages_t *p, const char *id) {
   int i = node_idx(p, id);
   return i < 0 ? 1 : g_array_index(p->nodes, placement_t, i).page;
}
bool rr_pages_wire_allowed(const rr_pages_t *p, const char *from, const char *to) {
   return p && valid_id(from) && valid_id(to) && rr_pages_node(p, from) == rr_pages_node(p, to);
}
char *rr_pages_export(const rr_pages_t *p) {
   if (!p) {
      return NULL;
   }
   GKeyFile *kf = g_key_file_new();
   g_key_file_set_integer(kf, "pages", "version", 1);
   g_key_file_set_uint64(kf, "pages", "next-id", p->next_id);
   for (guint i = 0; i < p->pages->len; i++) {
      const rr_page_info_t *pg = &g_array_index(p->pages, rr_page_info_t, i);
      char *section = g_strdup_printf("page.%u", pg->id);
      g_key_file_set_string(kf, section, "name", pg->name);
      g_key_file_set_string(kf, section, "description", pg->description);
      g_free(section);
   }
   for (guint i = 0; i < p->nodes->len; i++) {
      const placement_t *pl = &g_array_index(p->nodes, placement_t, i);
      char *section = g_strdup_printf("node.%u", i);
      g_key_file_set_string(kf, section, "id", pl->id);
      g_key_file_set_uint64(kf, section, "page", pl->page);
      g_free(section);
   }
   char *out = g_key_file_to_data(kf, NULL, NULL);
   g_key_file_unref(kf);
   return out;
}
rr_pages_t *rr_pages_import(const char *serialized) {
   if (!serialized || strlen(serialized) > 262144) {
      return NULL;
   }
   GKeyFile *kf = g_key_file_new();
   GError *error = NULL;
   if (!g_key_file_load_from_data(kf, serialized, -1, G_KEY_FILE_NONE, &error)) {
      goto fail;
   }
   if (g_key_file_get_integer(kf, "pages", "version", &error) != 1 || error) {
      goto fail;
   }
   guint64 next = g_key_file_get_uint64(kf, "pages", "next-id", &error);
   if (error || next < 2 || next > UINT32_MAX) {
      goto fail;
   }
   gsize count = 0;
   char **groups = g_key_file_get_groups(kf, &count);
   rr_pages_t *p = rr_pages_new();
   uint32_t highest = 1;
   bool valid = count <= RR_PAGES_MAX + 1 + 65536;
   uint32_t order[RR_PAGES_MAX];
   size_t order_count = 0;
   /* Import pages first, then node placements. */
   for (gsize i = 0; i < count && valid; i++) {
      if (!g_str_has_prefix(groups[i], "page.")) {
         continue;
      }
      const char *num = groups[i] + 5;
      char *end = NULL;
      guint64 id = g_ascii_strtoull(num, &end, 10);
      if (!*num || *end || id < 1 || id >= UINT32_MAX || (page_idx(p, (uint32_t)id) >= 0 && id != 1)) {
         valid = false;
         break;
      }
      char *name = g_key_file_get_string(kf, groups[i], "name", &error);
      char *desc = error ? NULL : g_key_file_get_string(kf, groups[i], "description", &error);
      if (error || !valid_text(name, RR_PAGES_NAME_MAX) || !valid_text(desc, RR_PAGES_DESC_MAX)) {
         valid = false;
      }
      if (valid) {
         if (id != 1) {
            if (p->pages->len >= RR_PAGES_MAX) {
               valid = false;
            } else {
               rr_page_info_t pg = {.id = (uint32_t)id};
               g_array_append_val(p->pages, pg);
            }
         }
         if (valid) {
            valid = rr_pages_update(p, (uint32_t)id, name, desc);
            if (valid && order_count < RR_PAGES_MAX) {
               order[order_count++] = (uint32_t)id;
            } else {
               valid = false;
            }
         }
         if (id > highest) {
            highest = (uint32_t)id;
         }
      }
      g_free(name);
      g_free(desc);
   }
   if (valid && order_count == p->pages->len) {
      valid = rr_pages_reorder(p, order, order_count);
   }
   if (valid && next <= highest) {
      valid = false;
   }
   for (gsize i = 0; i < count && valid; i++) {
      if (!g_str_has_prefix(groups[i], "node.")) {
         continue;
      }
      char *id = g_key_file_get_string(kf, groups[i], "id", &error);
      guint64 page = error ? 0 : g_key_file_get_uint64(kf, groups[i], "page", &error);
      if (error || !id || !valid_id(id) || page > UINT32_MAX || page_idx(p, (uint32_t)page) < 0 || node_idx(p, id) >= 0 || p->nodes->len >= 65536) {
         valid = false;
      } else {
         valid = rr_pages_move(p, id, (uint32_t)page);
      }
      g_free(id);
   }
   if (valid) {
      p->next_id = (uint32_t)next;
   }
   g_strfreev(groups);
   g_key_file_unref(kf);
   if (valid) {
      return p;
   }
   rr_pages_free(p);
   return NULL;
fail:
   g_clear_error(&error);
   g_key_file_unref(kf);
   return NULL;
}
