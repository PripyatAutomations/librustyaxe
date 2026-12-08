/* SPDX-License-Identifier: MIT */
#include <librustyui/action.h>
#include <runtime.h>

static rrs_value_t *action_raise(rrs_vm_t *vm, GError *error) {
   rrs_vm_raise(vm, error ? error->message : "Action failed");
   g_clear_error(&error);
   return rrs_null();
}
static void field(rrs_value_t *dict, const char *key, rrs_value_t *v) {
   rrs_dict_put(dict, key, v);
   rrs_value_free(v);
}
static rrs_value_t *list(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   (void)argv;
   if (argc) {
      rrs_vm_raise(vm, "action.list expects no arguments");
      return rrs_null();
   }
   GVariant *v = rrui_actions_list(user);
   GVariantIter iter;
   const char *id, *description, *signature;
   guint flags;
   rrs_value_t *out = rrs_array();
   g_variant_iter_init(&iter, v);
   while (g_variant_iter_next(&iter, "(&s&s&su)", &id, &description, &signature, &flags)) {
      rrs_value_t *d = rrs_dictionary();
      field(d, "id", rrs_string(id));
      field(d, "description", rrs_string(description));
      field(d, "signature", rrs_string(signature));
      field(d, "flags", rrs_integer(flags));
      rrs_array_append(out, d);
      rrs_value_free(d);
   }
   g_variant_unref(v);
   return out;
}
static rrs_value_t *invoke(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   if (argc != 2 || rrs_value_type(argv[0]) != RRS_STRING || rrs_value_type(argv[1]) != RRS_STRING) {
      rrs_vm_raise(vm, "action.invoke expects an action ID and argument tuple string");
      return rrs_null();
   }
   const char *id = rrs_value_string(argv[0]);
   const rrui_action_desc_t *d = rrui_actions_find(user, id);
   if (!d) {
      rrs_vm_raise(vm, "Unknown action");
      return rrs_null();
   }
   GError *error = NULL;
   GVariant *args = g_variant_parse(G_VARIANT_TYPE(d->signature), rrs_value_string(argv[1]), NULL, NULL, &error);
   if (!args) {
      return action_raise(vm, error);
   }
   gboolean ok = rrui_actions_invoke(user, id, args, &error);
   g_variant_unref(args);
   if (!ok) {
      return action_raise(vm, error);
   }
   return rrs_boolean(true);
}
static rrs_value_t *history(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   (void)argv;
   if (argc) {
      rrs_vm_raise(vm, "action.history.list expects no arguments");
      return rrs_null();
   }
   GVariant *v = rrui_actions_history(user);
   GVariantIter iter;
   const char *id;
   gint64 time;
   gboolean applied;
   rrs_value_t *out = rrs_array();
   g_variant_iter_init(&iter, v);
   while (g_variant_iter_next(&iter, "(&sxb)", &id, &time, &applied)) {
      rrs_value_t *d = rrs_dictionary();
      field(d, "id", rrs_string(id));
      field(d, "timestamp_us", rrs_integer(time));
      field(d, "applied", rrs_boolean(applied));
      rrs_array_append(out, d);
      rrs_value_free(d);
   }
   g_variant_unref(v);
   return out;
}
#define NO_ARGS() do { \
   (void)argv; \
   if (argc) { \
      rrs_vm_raise(vm, "Action operation expects no arguments"); \
      return rrs_null(); \
   } \
} while (0)
#define BOOL_BIND(name, call) \
static rrs_value_t *name(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) { \
   NO_ARGS(); \
   GError *error = NULL; \
   if (!(call)) { \
      return action_raise(vm, error); \
   } \
   return rrs_boolean(true); \
}
BOOL_BIND(undo, rrui_actions_step(user, FALSE, &error))
BOOL_BIND(redo, rrui_actions_step(user, TRUE, &error))
BOOL_BIND(start, rrui_actions_record_start(user, &error))
BOOL_BIND(pause, rrui_actions_record_pause(user, TRUE, &error))
BOOL_BIND(resume, rrui_actions_record_pause(user, FALSE, &error))
static rrs_value_t *clear(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   NO_ARGS();
   rrui_actions_invalidate_history(user);
   return rrs_boolean(true);
}
static rrs_value_t *stop(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   NO_ARGS();
   GError *error = NULL;
   char *source = rrui_actions_record_stop(user, &error);
   if (!source) {
      return action_raise(vm, error);
   }
   rrs_value_t *out = rrs_string(source);
   g_free(source);
   return out;
}
gboolean rrui_actions_bind(rrui_actions_t *a, rrs_vm_t *vm) {
   if (!a || !vm) {
      return FALSE;
   }
   const struct { const char *id; rrs_native_fn fn; } functions[] = {
      {"action.invoke", invoke}, {"action.list", list},
      {"action.history.list", history}, {"action.history.undo", undo},
      {"action.history.redo", redo}, {"action.history.clear", clear},
      {"action.macro.start", start}, {"action.macro.pause", pause},
      {"action.macro.resume", resume}, {"action.macro.stop", stop}
   };
   for (guint i = 0; i < G_N_ELEMENTS(functions); ++i) {
      if (!rrs_vm_register_native(vm, functions[i].id, functions[i].fn, a)) {
         return FALSE;
      }
   }
   return TRUE;
}
