/* SPDX-License-Identifier: MIT */
#include <librustyui/action.h>
#include <string.h>

#define RECORD_LIMIT (1024u * 1024u)

typedef struct {
   char *id, *inverse_id;
   GVariant *args, *inverse_args;
   gint64 timestamp;
} change_t;

struct rrui_actions {
   GPtrArray *registry, *history;
   guint current, limit;
   gboolean busy, recording, paused, incomplete;
   GString *source;
};

static gboolean fail(GError **error, const char *message) {
   g_set_error_literal(error, g_quark_from_static_string("rrui-action"), 1, message);
   return FALSE;
}
static void desc_free(gpointer p) {
   rrui_action_desc_t *d = p;
   if (d->destroy) {
      d->destroy(d->user);
   }
   g_free((char *)d->id);
   g_free((char *)d->description);
   g_free((char *)d->signature);
   g_free(d);
}
static void change_free(gpointer p) {
   change_t *c = p;
   g_free(c->id);
   g_free(c->inverse_id);
   g_variant_unref(c->args);
   g_variant_unref(c->inverse_args);
   g_free(c);
}
rrui_actions_t *rrui_actions_new(guint limit) {
   rrui_actions_t *a = g_new0(rrui_actions_t, 1);
   a->registry = g_ptr_array_new_with_free_func(desc_free);
   a->history = g_ptr_array_new_with_free_func(change_free);
   a->limit = MAX(1u, limit);
   return a;
}
void rrui_actions_free(rrui_actions_t *a) {
   if (!a || a->busy) {
      return;
   }
   if (a->source) {
      g_string_free(a->source, TRUE);
   }
   g_ptr_array_unref(a->history);
   g_ptr_array_unref(a->registry);
   g_free(a);
}
const rrui_action_desc_t *rrui_actions_find(const rrui_actions_t *a, const char *id) {
   if (!a || !id) {
      return NULL;
   }
   for (guint i = 0; i < a->registry->len; ++i) {
      const rrui_action_desc_t *d = g_ptr_array_index(a->registry, i);
      if (!strcmp(d->id, id)) {
         return d;
      }
   }
   return NULL;
}
gboolean rrui_actions_register(rrui_actions_t *a, const rrui_action_desc_t *d, GError **error) {
   const unsigned allowed = RRUI_ACTION_READ_ONLY | RRUI_ACTION_RECORD | RRUI_ACTION_REVERSIBLE;
   if (!a || a->busy || !d || !d->id || !*d->id ||
       strlen(d->id) > 127 || strspn(d->id, "abcdefghijklmnopqrstuvwxyz0123456789._-") != strlen(d->id) ||
       !d->description || !g_utf8_validate(d->description, -1, NULL) ||
       !d->signature || !g_variant_type_string_is_valid(d->signature) ||
       !g_variant_type_is_tuple(G_VARIANT_TYPE(d->signature)) ||
       !g_variant_type_is_definite(G_VARIANT_TYPE(d->signature)) ||
       !d->apply || (d->flags & ~allowed) ||
       ((d->flags & RRUI_ACTION_READ_ONLY) && (d->flags & (RRUI_ACTION_REVERSIBLE | RRUI_ACTION_RECORD))) ||
       rrui_actions_find(a, d->id)) {
      return fail(error, "Invalid or duplicate action descriptor");
   }
   rrui_action_desc_t *copy = g_new(rrui_action_desc_t, 1);
   *copy = *d;
   copy->id = g_strdup(d->id);
   copy->description = g_strdup(d->description);
   copy->signature = g_strdup(d->signature);
   g_ptr_array_add(a->registry, copy);
   return TRUE;
}
void rrui_actions_invalidate_history(rrui_actions_t *a) {
   if (!a || a->busy) {
      return;
   }
   g_ptr_array_set_size(a->history, 0);
   a->current = 0;
   if (a->recording && !a->paused) {
      a->incomplete = TRUE;
   }
}
gboolean rrui_actions_unregister(rrui_actions_t *a, const char *id) {
   if (!a || a->busy) {
      return FALSE;
   }
   const rrui_action_desc_t *d = rrui_actions_find(a, id);
   if (!d) {
      return FALSE;
   }
   rrui_actions_invalidate_history(a);
   a->busy = TRUE;
   gboolean removed = g_ptr_array_remove(a->registry, (gpointer)d);
   a->busy = FALSE;
   return removed;
}
GVariant *rrui_actions_list(const rrui_actions_t *a) {
   GVariantBuilder b;
   g_variant_builder_init(&b, G_VARIANT_TYPE("a(sssu)"));
   for (guint i = 0; a && i < a->registry->len; ++i) {
      const rrui_action_desc_t *d = g_ptr_array_index(a->registry, i);
      g_variant_builder_add(&b, "(sssu)", d->id, d->description, d->signature, d->flags);
   }
   return g_variant_ref_sink(g_variant_builder_end(&b));
}
static gboolean valid_args(const rrui_action_desc_t *d, GVariant *args) {
   return d && args && g_variant_is_of_type(args, G_VARIANT_TYPE(d->signature));
}
static void quote(GString *s, const char *text) {
   g_string_append_c(s, '"');
   for (const char *p = text; *p; ++p) {
      switch (*p) {
         case '\\': case '"':
            g_string_append_c(s, '\\');
            g_string_append_c(s, *p);
            break;
         case '\n':
            g_string_append(s, "\\n");
            break;
         case '\t':
            g_string_append(s, "\\t");
            break;
         default:
            g_string_append_c(s, *p);
            break;
      }
   }
   g_string_append_c(s, '"');
}
static void record(rrui_actions_t *a, const rrui_action_desc_t *d, GVariant *args) {
   if (!a->recording || a->paused || a->incomplete || (d->flags & RRUI_ACTION_READ_ONLY)) {
      return;
   }
   if (!(d->flags & RRUI_ACTION_RECORD) || g_variant_get_size(args) > RECORD_LIMIT) {
      a->incomplete = TRUE;
      return;
   }
   char *text = g_variant_print(args, TRUE);
   GString *line = g_string_new("    action.invoke(");
   quote(line, d->id);
   g_string_append(line, ", ");
   quote(line, text);
   g_string_append(line, ");\n");
   g_free(text);
   if (a->source->len + line->len > RECORD_LIMIT) {
      a->incomplete = TRUE;
   } else {
      g_string_append_len(a->source, line->str, line->len);
   }
   g_string_free(line, TRUE);
}
static gboolean apply(rrui_actions_t *a, const rrui_action_desc_t *d, GVariant *args,
      char **inverse_id, GVariant **inverse_args, GError **error) {
   if (!valid_args(d, args)) {
      return fail(error, "Unknown action or argument signature mismatch");
   }
   a->busy = TRUE;
   gboolean ok = d->apply(args, inverse_id, inverse_args, error, d->user);
   a->busy = FALSE;
   if (*inverse_args) {
      *inverse_args = g_variant_take_ref(*inverse_args);
   }
   if (!ok && error && !*error) {
      fail(error, "Action rejected");
   }
   return ok;
}
static void remember(rrui_actions_t *a, const rrui_action_desc_t *d, GVariant *args,
      const char *inverse_id, GVariant *inverse_args) {
   record(a, d, args);
   if (d->flags & RRUI_ACTION_READ_ONLY) {
      return;
   }
   const rrui_action_desc_t *inverse = rrui_actions_find(a, inverse_id);
   if ((d->flags & RRUI_ACTION_REVERSIBLE) && valid_args(inverse, inverse_args) &&
       (inverse->flags & RRUI_ACTION_REVERSIBLE)) {
      g_ptr_array_set_size(a->history, a->current);
      if (a->history->len >= a->limit) {
         g_ptr_array_remove_index(a->history, 0);
      }
      change_t *c = g_new0(change_t, 1);
      c->id = g_strdup(d->id);
      c->args = g_variant_ref(args);
      c->inverse_id = g_strdup(inverse_id);
      c->inverse_args = g_variant_ref(inverse_args);
      c->timestamp = g_get_real_time();
      g_ptr_array_add(a->history, c);
      a->current = a->history->len;
   } else {
      /* A committed non-reversible mutation is a history boundary. */
      g_ptr_array_set_size(a->history, 0);
      a->current = 0;
   }
}

gboolean rrui_actions_observe(rrui_actions_t *a, const char *id, GVariant *args,
      const char *inverse_id, GVariant *inverse_args, GError **error) {
   if (!a || a->busy) {
      return fail(error, "Action registry busy or unavailable");
   }
   const rrui_action_desc_t *d = rrui_actions_find(a, id);
   const rrui_action_desc_t *inverse = rrui_actions_find(a, inverse_id);
   if (!valid_args(d, args) || !(d->flags & RRUI_ACTION_REVERSIBLE) ||
       !valid_args(inverse, inverse_args) || !(inverse->flags & RRUI_ACTION_REVERSIBLE)) {
      return fail(error, "Observed action or inverse signature mismatch");
   }
   remember(a, d, args, inverse_id, inverse_args);
   return TRUE;
}

gboolean rrui_actions_observe_applied(rrui_actions_t *a, const char *id,
      GVariant *args, GError **error) {
   if (!a || a->busy) {
      return fail(error, "Action registry busy or unavailable");
   }
   const rrui_action_desc_t *d = rrui_actions_find(a, id);
   if (!valid_args(d, args) || (d->flags & RRUI_ACTION_READ_ONLY)) {
      return fail(error, "Observed action or argument signature mismatch");
   }
   /* The host's authoritative commit has already happened. Never call the
    * handler again. Do not retain invalid inverses after an external edit.
    * Recording rejects operations not explicitly declared replay-safe. */
   g_ptr_array_set_size(a->history, 0);
   a->current = 0;
   record(a, d, args);
   return TRUE;
}

gboolean rrui_actions_invoke(rrui_actions_t *a, const char *id, GVariant *args, GError **error) {
   if (!a || a->busy) {
      return fail(error, "Action registry busy or unavailable");
   }
   const rrui_action_desc_t *d = rrui_actions_find(a, id);
   char *inverse_id = NULL;
   GVariant *inverse_args = NULL;
   gboolean ok = apply(a, d, args, &inverse_id, &inverse_args, error);
   if (ok) {
      remember(a, d, args, inverse_id, inverse_args);
   }
   g_free(inverse_id);
   g_clear_pointer(&inverse_args, g_variant_unref);
   return ok;
}
gboolean rrui_actions_step(rrui_actions_t *a, gboolean redo, GError **error) {
   if (!a || a->busy || (redo ? a->current >= a->history->len : !a->current)) {
      return fail(error, "No history step available");
   }
   change_t *c = g_ptr_array_index(a->history, redo ? a->current : a->current - 1);
   const rrui_action_desc_t *d = rrui_actions_find(a, redo ? c->id : c->inverse_id);
   GVariant *args = redo ? c->args : c->inverse_args;
   char *inverse_id = NULL;
   GVariant *inverse_args = NULL;
   gboolean ok = apply(a, d, args, &inverse_id, &inverse_args, error);
   if (ok) {
      if (redo) {
         ++a->current;
      } else {
         --a->current;
      }
      record(a, d, args);
   }
   g_free(inverse_id);
   g_clear_pointer(&inverse_args, g_variant_unref);
   return ok;
}
GVariant *rrui_actions_history(const rrui_actions_t *a) {
   GVariantBuilder b;
   g_variant_builder_init(&b, G_VARIANT_TYPE("a(sxb)"));
   for (guint i = 0; a && i < a->history->len; ++i) {
      const change_t *c = g_ptr_array_index(a->history, i);
      g_variant_builder_add(&b, "(sxb)", c->id, c->timestamp, i < a->current);
   }
   return g_variant_ref_sink(g_variant_builder_end(&b));
}
gboolean rrui_actions_record_start(rrui_actions_t *a, GError **error) {
   if (!a || a->busy || a->recording) {
      return fail(error, "Cannot start recording");
   }
   a->recording = TRUE;
   a->paused = a->incomplete = FALSE;
   a->source = g_string_new("// Recorded semantic actions; run explicitly.\n"
      "script(\"/recorded-macro\", \"Replay recorded macro\", {\n");
   return TRUE;
}
gboolean rrui_actions_record_pause(rrui_actions_t *a, gboolean pause, GError **error) {
   if (!a || a->busy || !a->recording) {
      return fail(error, "No active recording");
   }
   a->paused = pause;
   return TRUE;
}
char *rrui_actions_record_stop(rrui_actions_t *a, GError **error) {
   if (!a || a->busy || !a->recording) {
      fail(error, "No active recording");
      return NULL;
   }
   a->recording = a->paused = FALSE;
   GString *source = g_steal_pointer(&a->source);
   if (a->incomplete) {
      g_string_free(source, TRUE);
      fail(error, "Recording incomplete: unsupported mutation or size limit");
      return NULL;
   }
   g_string_append(source, "})\n");
   return g_string_free(source, FALSE);
}

rrui_record_state_t rrui_actions_record_state(const rrui_actions_t *a) {
   if (!a || !a->recording) {
      return RRUI_RECORD_IDLE;
   }
   if (a->incomplete) {
      return RRUI_RECORD_INCOMPLETE;
   }
   return a->paused ? RRUI_RECORD_PAUSED : RRUI_RECORD_ACTIVE;
}
