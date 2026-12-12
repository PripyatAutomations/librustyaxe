/* SPDX-License-Identifier: MIT */
#include <librustyui/action.h>
#include <runtime.h>
#include <assert.h>
#include <string.h>

static gboolean set(GVariant *args, char **inverse_id, GVariant **inverse_args, GError **error, void *user) {
   char **value = user;
   const char *next = NULL;
   g_variant_get(args, "(&s)", &next);
   if (!strcmp(next, "reject")) {
      g_set_error_literal(error, g_quark_from_static_string("test"), 1, "rejected");
      return FALSE;
   }
   *inverse_id = g_strdup("test.set");
   *inverse_args = g_variant_new("(s)", *value);
   g_free(*value);
   *value = g_strdup(next);
   return TRUE;
}
static gboolean invoke(rrui_actions_t *a, const char *id, const char *value) {
   GVariant *v = g_variant_ref_sink(g_variant_new("(s)", value));
   gboolean ok = rrui_actions_invoke(a, id, v, NULL);
   g_variant_unref(v);
   return ok;
}
int main(void) {
   char *value = g_strdup("initial");
   rrui_actions_t *a = rrui_actions_new(3);
   rrui_action_desc_t d = {"test.set", "Set text", "(s)", RRUI_ACTION_REVERSIBLE | RRUI_ACTION_RECORD, set, &value, NULL};
   assert(rrui_actions_register(a, &d, NULL));
   assert(!rrui_actions_register(a, &d, NULL));
   GVariant *bad = g_variant_ref_sink(g_variant_new("(i)", 1));
   assert(!rrui_actions_invoke(a, d.id, bad, NULL));
   g_variant_unref(bad);
   assert(rrui_actions_record_start(a, NULL));
   assert(invoke(a, d.id, "quote \" slash \\ newline\n tab\t"));
   assert(!invoke(a, d.id, "reject"));
   assert(invoke(a, d.id, "second"));
   assert(rrui_actions_step(a, FALSE, NULL));
   assert(!strcmp(value, "quote \" slash \\ newline\n tab\t"));
   assert(rrui_actions_step(a, TRUE, NULL));
   assert(!strcmp(value, "second"));
   assert(rrui_actions_step(a, FALSE, NULL));
   char *source = rrui_actions_record_stop(a, NULL);
   assert(source && !strstr(source, "reject"));
   rrs_vm_t *vm = rrs_vm_new();
   assert(rrui_actions_bind(a, vm));
   assert(rrs_vm_load(vm, source));
   g_free(source);
   assert(invoke(a, d.id, "reset"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/recorded-macro", NULL));
   assert(!strcmp(value, "quote \" slash \\ newline\n tab\t"));
   GVariant *history = rrui_actions_history(a);
   assert(g_variant_n_children(history) == 3);
   g_variant_unref(history);
   assert(rrui_actions_step(a, FALSE, NULL));
   assert(invoke(a, d.id, "new branch"));
   assert(!rrui_actions_step(a, TRUE, NULL));
   assert(rrui_actions_record_start(a, NULL));
   rrui_actions_invalidate_history(a);
   assert(!rrui_actions_record_stop(a, NULL));
   assert(!rrui_actions_step(a, FALSE, NULL));
   /* An already committed UI transaction is adopted without executing its
    * handler again. Undo/redo still dispatch normal semantic actions. */
   assert(rrui_actions_record_state(a) == RRUI_RECORD_IDLE);
   assert(rrui_actions_record_start(a, NULL));
   assert(rrui_actions_record_state(a) == RRUI_RECORD_ACTIVE);
   GVariant *before = g_variant_ref_sink(g_variant_new("(s)", value));
   GVariant *after = g_variant_ref_sink(g_variant_new("(s)", "committed"));
   g_free(value);
   value = g_strdup("committed");
   assert(!rrui_actions_observe(a, d.id, before, "missing", after, NULL));
   assert(rrui_actions_observe(a, d.id, after, d.id, before, NULL));
   assert(rrui_actions_record_pause(a, TRUE, NULL));
   assert(rrui_actions_record_state(a) == RRUI_RECORD_PAUSED);
   assert(rrui_actions_step(a, FALSE, NULL));
   assert(!strcmp(value, "new branch"));
   assert(rrui_actions_step(a, TRUE, NULL));
   assert(!strcmp(value, "committed"));
   g_variant_unref(before);
   g_variant_unref(after);
   source = rrui_actions_record_stop(a, NULL);
   assert(source && strstr(source, "committed"));
   g_free(source);
   /* External asynchronous commit: record once after confirmation,
    * never run apply twice and never preserve an invalid inverse history. */
   rrui_action_desc_t ext = {"test.external", "Confirmed external mutation", "(s)",
      RRUI_ACTION_RECORD, set, &value, NULL};
   assert(rrui_actions_register(a, &ext, NULL));
   assert(rrui_actions_record_start(a, NULL));
   GVariant *confirmed = g_variant_ref_sink(g_variant_new("(s)", "external"));
   assert(rrui_actions_observe_applied(a, ext.id, confirmed, NULL));
   /* Observing must not invoke an action (the external host already did). */
   assert(strcmp(value, "external") != 0);
   history = rrui_actions_history(a);
   assert(g_variant_n_children(history) == 0);
   g_variant_unref(history);
   source = rrui_actions_record_stop(a, NULL);
   assert(source && strstr(source, "test.external"));
   rrs_vm_t *replay = rrs_vm_new();
   assert(rrui_actions_bind(a, replay));
   assert(rrs_vm_load(replay, source));
   assert(rrs_vm_invoke(replay, RRSCRIPT_COMMAND, "/recorded-macro", NULL));
   assert(!strcmp(value, "external"));
   rrs_vm_free(replay);
   g_free(source);
   GVariant *invalid = g_variant_ref_sink(g_variant_new("(i)", 17));
   assert(!rrui_actions_observe_applied(a, ext.id, invalid, NULL));
   g_variant_unref(invalid);
   g_variant_unref(confirmed);
   assert(rrui_actions_unregister(a, ext.id));
   assert(rrui_actions_unregister(a, d.id));
   assert(!invoke(a, d.id, "missing"));
   rrs_vm_free(vm);
   rrui_actions_free(a);
   g_free(value);
   return 0;
}
