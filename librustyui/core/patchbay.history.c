/* SPDX-License-Identifier: MIT */
#include <librustyui/patchbay.history.h>
#include <string.h>
void rrui_patch_history_init(rrui_patch_history_t *h, guint limit) {
   if (!h) return;
   h->states = g_ptr_array_new_with_free_func(g_free);
   h->labels = g_ptr_array_new_with_free_func(g_free);
   h->rejections = g_ptr_array_new_with_free_func(g_free);
   h->warnings = g_ptr_array_new_with_free_func(g_free);
   h->delivery = g_array_new(FALSE, FALSE, sizeof(rrui_history_delivery_t));
   h->timestamps = g_array_new(FALSE, FALSE, sizeof(gint64));
   h->revision = 1;
   h->current = 0;
   h->limit = MAX(2u, limit);
}
void rrui_patch_history_clear(rrui_patch_history_t *h) {
   if (!h) return;
   g_clear_pointer(&h->states, g_ptr_array_unref);
   g_clear_pointer(&h->labels, g_ptr_array_unref);
   g_clear_pointer(&h->rejections, g_ptr_array_unref);
   g_clear_pointer(&h->warnings, g_ptr_array_unref);
   g_clear_pointer(&h->delivery, g_array_unref);
   g_clear_pointer(&h->timestamps, g_array_unref);
   h->current = h->limit = 0;
   ++h->revision;
}
void rrui_patch_history_reset(rrui_patch_history_t *h, const char *state) {
   if (!h || !h->states) return;
   g_ptr_array_set_size(h->states, 0);
   g_ptr_array_set_size(h->labels, 0);
   g_ptr_array_set_size(h->rejections, 0);
   g_ptr_array_set_size(h->warnings, 0);
   g_array_set_size(h->delivery, 0);
   g_array_set_size(h->timestamps, 0);
   h->current = 0;
   if (state) {
      gint64 now = g_get_real_time();
      g_ptr_array_add(h->states, g_strdup(state));
      g_ptr_array_add(h->labels, g_strdup("Initial snapshot"));
      g_ptr_array_add(h->rejections, NULL);
      g_ptr_array_add(h->warnings, NULL);
      rrui_history_delivery_t delivery = RRUI_HISTORY_DELIVERY_NONE;
      g_array_append_val(h->delivery, delivery);
      g_array_append_val(h->timestamps, now);
   }
   ++h->revision;
}
gboolean rrui_patch_history_capture(rrui_patch_history_t *h, const char *state) {
   return rrui_patch_history_capture_labeled(h, state, NULL);
}
gboolean rrui_patch_history_capture_labeled(rrui_patch_history_t *h, const char *state,
                                            const char *operation) {
   if (!h || !h->states || !state) return FALSE;
   if (h->states->len &&
       !strcmp(g_ptr_array_index(h->states, h->current), state)) return FALSE;
   if (h->states->len) {
      g_ptr_array_set_size(h->states, h->current + 1);
      g_ptr_array_set_size(h->labels, h->current + 1);
      g_ptr_array_set_size(h->rejections, h->current + 1);
      g_ptr_array_set_size(h->warnings, h->current + 1);
      g_array_set_size(h->delivery, h->current + 1);
      g_array_set_size(h->timestamps, h->current + 1);
   }
   if (h->states->len >= h->limit) {
      g_ptr_array_remove_index(h->states, 0);
      g_ptr_array_remove_index(h->labels, 0);
      g_ptr_array_remove_index(h->rejections, 0);
      g_ptr_array_remove_index(h->warnings, 0);
      g_array_remove_index(h->delivery, 0);
      g_array_remove_index(h->timestamps, 0);
      if (h->current) --h->current;
   }
   g_ptr_array_add(h->states, g_strdup(state));
   g_ptr_array_add(h->labels, g_strdup(operation && *operation ? operation : "Graph change"));
   g_ptr_array_add(h->rejections, NULL);
   g_ptr_array_add(h->warnings, NULL);
   rrui_history_delivery_t delivery = RRUI_HISTORY_DELIVERY_NONE;
   g_array_append_val(h->delivery, delivery);
   gint64 now = g_get_real_time();
   g_array_append_val(h->timestamps, now);
   h->current = h->states->len - 1;
   ++h->revision;
   return TRUE;
}
const char *rrui_patch_history_label(const rrui_patch_history_t *h, guint index) {
   return h && h->labels && index < h->labels->len ?
      g_ptr_array_index(h->labels, index) : NULL;
}
const char *rrui_patch_history_rejection(const rrui_patch_history_t *h, guint index) {
   return h && h->rejections && index < h->rejections->len ?
      g_ptr_array_index(h->rejections, index) : NULL;
}
void rrui_patch_history_set_rejection(rrui_patch_history_t *h, guint index,
                                      const char *reason) {
   if (!h || !h->rejections || index >= h->rejections->len) return;
   char *old = g_ptr_array_index(h->rejections, index);
   if (!g_strcmp0(old, reason)) return;
   g_free(old);
   g_ptr_array_index(h->rejections, index) = reason && *reason ? g_strdup(reason) : NULL;
   ++h->revision;
}
const char *rrui_patch_history_warning(const rrui_patch_history_t *h, guint index) {
   return h && h->warnings && index < h->warnings->len ?
      g_ptr_array_index(h->warnings, index) : NULL;
}
void rrui_patch_history_set_warning(rrui_patch_history_t *h, guint index,
                                    const char *reason) {
   if (!h || !h->warnings || index >= h->warnings->len) return;
   char *old = g_ptr_array_index(h->warnings, index);
   if (!g_strcmp0(old, reason)) return;
   g_free(old);
   g_ptr_array_index(h->warnings, index) = reason && *reason ? g_strdup(reason) : NULL;
   ++h->revision;
}
rrui_history_delivery_t rrui_patch_history_delivery(const rrui_patch_history_t *h,
                                                     guint index) {
   return h && h->delivery && index < h->delivery->len ?
      g_array_index(h->delivery, rrui_history_delivery_t, index) :
      RRUI_HISTORY_DELIVERY_NONE;
}
void rrui_patch_history_set_delivery(rrui_patch_history_t *h, guint index,
                                     rrui_history_delivery_t delivery) {
   if (!h || !h->delivery || index >= h->delivery->len ||
       delivery > RRUI_HISTORY_DELIVERY_PARTIAL) return;
   rrui_history_delivery_t *current = &g_array_index(h->delivery, rrui_history_delivery_t, index);
   if (*current == delivery) return;
   *current = delivery;
   ++h->revision;
}
gboolean rrui_patch_history_can_step(const rrui_patch_history_t *h, gboolean redo) {
   return h && h->states && h->states->len &&
      (redo ? h->current + 1 < h->states->len : h->current > 0);
}
const char *rrui_patch_history_candidate(const rrui_patch_history_t *h, gboolean redo) {
   if (!rrui_patch_history_can_step(h, redo)) return NULL;
   return g_ptr_array_index(h->states, redo ? h->current + 1 : h->current - 1);
}
gboolean rrui_patch_history_commit_step(rrui_patch_history_t *h, gboolean redo) {
   if (!rrui_patch_history_can_step(h, redo)) return FALSE;
   return rrui_patch_history_commit_index(h, redo ? h->current + 1 : h->current - 1);
}
const char *rrui_patch_history_at(const rrui_patch_history_t *h, guint index) {
   if (!h || !h->states || index >= h->states->len) {
      return NULL;
   }
   return g_ptr_array_index(h->states, index);
}
gint64 rrui_patch_history_timestamp(const rrui_patch_history_t *h, guint index) {
   if (!h || !h->timestamps || index >= h->timestamps->len) {
      return 0;
   }
   return g_array_index(h->timestamps, gint64, index);
}
gboolean rrui_patch_history_commit_index(rrui_patch_history_t *h, guint index) {
   if (!rrui_patch_history_at(h, index) || index == h->current) {
      return FALSE;
   }
   h->current = index;
   ++h->revision;
   return TRUE;
}



/* A routing document's GKeyFile is an immutable snapshot, not an event log.
 * Compute stable, readable descriptions from changed sections/keys instead
 * of requiring every editor gesture to supply its own special-case label. */
static GPtrArray *rrui_history_names(GKeyFile *a, GKeyFile *b, const char *group) {
   GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
   GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
   for (unsigned side = 0; side < 2; ++side) {
      GKeyFile *file = side ? b : a;
      gsize len = 0;
      char **items = group ? g_key_file_get_keys(file, group, &len, NULL) :
                             g_key_file_get_groups(file, &len);
      for (gsize i = 0; items && i < len; ++i) {
         if (!g_hash_table_contains(seen, items[i])) {
            g_hash_table_add(seen, g_strdup(items[i]));
            g_ptr_array_add(names, g_strdup(items[i]));
         }
      }
      g_strfreev(items);
   }
   g_hash_table_unref(seen);
   return names;
}
static char *rrui_history_value(GKeyFile *file, const char *group, const char *key) {
   return g_key_file_has_group(file, group) &&
          g_key_file_has_key(file, group, key, NULL) ?
          g_key_file_get_value(file, group, key, NULL) : NULL;
}
static gboolean rrui_history_group_equal(GKeyFile *a, GKeyFile *b, const char *group) {
   if (g_key_file_has_group(a, group) != g_key_file_has_group(b, group)) return FALSE;
   GPtrArray *keys = rrui_history_names(a, b, group);
   gboolean equal = TRUE;
   for (guint i = 0; i < keys->len; ++i) {
      const char *key = g_ptr_array_index(keys, i);
      char *old = rrui_history_value(a, group, key);
      char *now = rrui_history_value(b, group, key);
      if (g_strcmp0(old, now)) equal = FALSE;
      g_free(old);
      g_free(now);
      if (!equal) break;
   }
   g_ptr_array_unref(keys);
   return equal;
}
static GKeyFile *rrui_history_parse_keyfile(const char *text) {
   if (!text) return NULL;
   GKeyFile *file = g_key_file_new();
   if (!g_key_file_load_from_data(file, text, -1, G_KEY_FILE_NONE, NULL)) {
      g_key_file_unref(file);
      return NULL;
   }
   return file;
}
static gchar *rrui_history_identity(GKeyFile *a, GKeyFile *b, const char *group) {
   const char *key = "id";
   if (g_str_has_prefix(group, "placement.")) key = "block";
   else if (g_str_has_prefix(group, "page.")) key = "title";
   else if (g_str_has_prefix(group, "sink.") || g_str_has_prefix(group, "capture.") ||
            g_str_has_prefix(group, "sdr.") || g_str_has_prefix(group, "modem.")) key = "name";
   GKeyFile *src = g_key_file_has_group(b, group) ? b : a;
   gchar *identity = g_key_file_get_string(src, group, key, NULL);
   if (!identity || !*identity) {
      g_free(identity);
      return g_strdup(group);
   }
   return identity;
}
static gboolean rrui_history_is_position(const char *key) {
   return (key[0] == 'x' || key[0] == 'y') &&
          (!key[1] || g_ascii_isdigit(key[1]));
}
static gchar *rrui_history_describe_group(GKeyFile *a, GKeyFile *b, const char *group) {
   gboolean added = !g_key_file_has_group(a, group);
   gboolean removed = !g_key_file_has_group(b, group);
   gboolean moved = !added && !removed;
   gboolean page = g_str_has_prefix(group, "page.");
   gboolean placement = g_str_has_prefix(group, "placement.");
   gboolean wire = g_str_has_prefix(group, "trunk-wire.") ||
                   g_str_has_prefix(group, "sink-edge.") ||
                   g_str_has_prefix(group, "capture-edge.") ||
                   g_str_has_prefix(group, "wire.");
   GPtrArray *keys = rrui_history_names(a, b, group);
   for (guint i = 0; i < keys->len; ++i) {
      const char *key = g_ptr_array_index(keys, i);
      char *old = rrui_history_value(a, group, key);
      char *now = rrui_history_value(b, group, key);
      if (g_strcmp0(old, now) && !rrui_history_is_position(key)) moved = FALSE;
      if (g_strcmp0(old, now) && (g_str_has_prefix(key, "edge") ||
         !strcmp(key, "source") || !strcmp(key, "destination") ||
         !strcmp(key, "key_source"))) wire = TRUE;
      g_free(old);
      g_free(now);
   }
   g_ptr_array_unref(keys);
   gchar *id = rrui_history_identity(a, b, group);
   gchar *label;
   if (wire) {
      GKeyFile *src = removed ? a : b;
      const char *verb = removed ? "Remove" : added ? "Add" : "Edit";
      if (g_str_has_prefix(group, "sink-edge.")) {
         char *rig = g_key_file_get_string(src, group, "rig_uuid", NULL);
         gint sink_index = g_key_file_get_integer(src, group, "sink_index", NULL);
         gint input = g_key_file_get_integer(src, group, "source_channel", NULL);
         gint output = g_key_file_get_integer(src, group, "sink_channel", NULL);
         char *sink_group = g_strdup_printf("sink.%d", sink_index);
         char *sink = g_key_file_get_string(src, sink_group, "name", NULL);
         label = g_strdup_printf("%s wire: rig.%s.mix.tx.hq[%d] > %s[%d] (PCM)",
                                 verb, rig ? rig : "?", input,
                                 sink ? sink : sink_group, output);
         g_free(rig); g_free(sink); g_free(sink_group);
      } else if (g_str_has_prefix(group, "capture-edge.")) {
         char *rig = g_key_file_get_string(src, group, "rig_uuid", NULL);
         gint capture_index = g_key_file_get_integer(src, group, "capture_index", NULL);
         gint input = g_key_file_get_integer(src, group, "source_channel", NULL);
         gint output = g_key_file_get_integer(src, group, "target_channel", NULL);
         char *capture_group = g_strdup_printf("capture.%d", capture_index);
         char *capture = g_key_file_get_string(src, capture_group, "name", NULL);
         label = g_strdup_printf("%s wire: %s[%d] > rig.%s.mix.rx.hq[%d] (PCM)",
                                 verb, capture ? capture : capture_group, input,
                                 rig ? rig : "?", output);
         g_free(rig); g_free(capture); g_free(capture_group);
      } else {
         gchar *from = g_key_file_get_string(src, group, "source", NULL);
         gchar *to = g_key_file_get_string(src, group, "destination", NULL);
         gchar *type = g_key_file_get_string(src, group, "type", NULL);
         if (!from) from = g_key_file_get_string(src, group, "from", NULL);
         if (!to) to = g_key_file_get_string(src, group, "to", NULL);
         if (from && *from && to && *to) {
            gboolean source_numbered = g_key_file_has_key(src, group, "source_pin", NULL);
            gboolean destination_numbered = g_key_file_has_key(src, group, "destination_pin", NULL);
            gchar *from_port = g_key_file_get_string(src, group, "from_port", NULL);
            gchar *to_port = g_key_file_get_string(src, group, "to_port", NULL);
            if (!from_port && source_numbered)
               from_port = g_key_file_get_string(src, group, "source_pin", NULL);
            if (!to_port && destination_numbered)
               to_port = g_key_file_get_string(src, group, "destination_pin", NULL);
            gchar *source = from_port ? g_strdup_printf(source_numbered ? "%s[%s]" : "%s.%s", from, from_port) : g_strdup(from);
            gchar *destination = to_port ? g_strdup_printf(destination_numbered ? "%s[%s]" : "%s.%s", to, to_port) : g_strdup(to);
            label = g_strdup_printf("%s wire: %s > %s (%s)", verb,
                                    source, destination, type && *type ? type : "control");
            g_free(source); g_free(destination); g_free(from_port); g_free(to_port);
         } else label = g_strdup_printf("%s wiring: %s", verb, id);
         g_free(from); g_free(to); g_free(type);
      }
   } else if (page) label = g_strdup_printf("%s page: %s", added ? "Add" : removed ? "Delete" : "Edit", id);
   else if (placement) label = g_strdup_printf("%s block page: %s", removed ? "Remove" : "Move", id);
   else if (moved) label = g_strdup_printf("Move block: %s", id);
   else label = g_strdup_printf("%s block: %s", added ? "Add" : removed ? "Remove" : "Edit", id);
   g_free(id);
   return label;
}
char *rrui_patch_history_describe_keyfile_diff(const char *before, const char *after) {
   GKeyFile *a = rrui_history_parse_keyfile(before);
   GKeyFile *b = rrui_history_parse_keyfile(after);
   if (!a || !b) {
      if (a) g_key_file_unref(a);
      if (b) g_key_file_unref(b);
      return g_strdup("Edit graph");
   }
   GPtrArray *groups = rrui_history_names(a, b, NULL);
   GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
   gboolean detailed = FALSE;
   for (guint i = 0; i < groups->len; ++i) {
      const char *group = g_ptr_array_index(groups, i);
      if (!rrui_history_group_equal(a, b, group) &&
          strcmp(group, "control") && strcmp(group, "audio-routing"))
         detailed = TRUE;
   }
   for (guint i = 0; i < groups->len; ++i) {
      const char *group = g_ptr_array_index(groups, i);
      if (detailed && (!strcmp(group, "control") || !strcmp(group, "audio-routing")))
         continue; /* count/serial/page-ID metadata is not a separate gesture */
      if (!rrui_history_group_equal(a, b, group))
         g_ptr_array_add(labels, rrui_history_describe_group(a, b, group));
   }
   char *result;
   if (labels->len > 1)
      result = g_strdup_printf("%u changes: %s; %s%s", labels->len,
                               (char *)g_ptr_array_index(labels, 0),
                               (char *)g_ptr_array_index(labels, 1),
                               labels->len > 2 ? "; …" : "");
   else if (labels->len == 1) result = g_strdup(g_ptr_array_index(labels, 0));
   else result = g_strdup("Edit graph");
   g_ptr_array_unref(labels);
   g_ptr_array_unref(groups);
   g_key_file_unref(a);
   g_key_file_unref(b);
   return result;
}
/* Revert one historical delta *against the current draft*. Later edits to
 * unrelated keys survive. Later edits touching the same keys cause a conflict
 * instead of being silently overwritten. For added/removed sections, later
 * edits anywhere inside that section are conflicts. The caller must parse and
 * validate the resulting graph before staging; this never applies live. */
char *rrui_patch_history_exclude_keyfile_delta(const char *before, const char *selected,
                                                const char *current, char *error, gsize size) {
   if (error && size) error[0] = '\0';
   GKeyFile *a = rrui_history_parse_keyfile(before);
   GKeyFile *b = rrui_history_parse_keyfile(selected);
   GKeyFile *c = rrui_history_parse_keyfile(current);
   char *result = NULL;
   if (!a || !b || !c) {
      if (error && size) g_snprintf(error, size, "Cannot read one of the routing snapshots");
      goto done;
   }
   GPtrArray *groups = rrui_history_names(a, b, NULL);
   gboolean ok = TRUE;
   for (guint i = 0; i < groups->len && ok; ++i) {
      const char *group = g_ptr_array_index(groups, i);
      if (rrui_history_group_equal(a, b, group)) continue;
      if (g_key_file_has_group(b, group) != g_key_file_has_group(c, group)) {
         if (error && size) g_snprintf(error, size, "Later edit removed or replaced %s", group);
         ok = FALSE;
         break;
      }
      if (g_key_file_has_group(a, group) != g_key_file_has_group(b, group)) {
         if (!rrui_history_group_equal(b, c, group)) {
            if (error && size) g_snprintf(error, size, "Later changes depend on %s", group);
            ok = FALSE;
            break;
         }
         if (!g_key_file_has_group(a, group)) {
            g_key_file_remove_group(c, group, NULL);
         } else {
            GPtrArray *keys = rrui_history_names(a, a, group);
            for (guint k = 0; k < keys->len; ++k) {
               const char *key = g_ptr_array_index(keys, k);
               char *value = rrui_history_value(a, group, key);
               if (value) g_key_file_set_value(c, group, key, value);
               g_free(value);
            }
            g_ptr_array_unref(keys);
         }
         continue;
      }
      GPtrArray *keys = rrui_history_names(a, b, group);
      for (guint k = 0; k < keys->len; ++k) {
         const char *key = g_ptr_array_index(keys, k);
         char *old = rrui_history_value(a, group, key);
         char *then = rrui_history_value(b, group, key);
         if (g_strcmp0(old, then)) {
            char *now = rrui_history_value(c, group, key);
            if (g_strcmp0(now, then)) {
               if (error && size) g_snprintf(error, size, "Later edit conflicts with %s / %s", group, key);
               ok = FALSE;
            } else if (old) g_key_file_set_value(c, group, key, old);
            else g_key_file_remove_key(c, group, key, NULL);
            g_free(now);
         }
         g_free(old);
         g_free(then);
         if (!ok) break;
      }
      g_ptr_array_unref(keys);
   }
   if (ok) result = g_key_file_to_data(c, NULL, NULL);
   g_ptr_array_unref(groups);
done:
   if (a) g_key_file_unref(a);
   if (b) g_key_file_unref(b);
   if (c) g_key_file_unref(c);
   return result;
}
