/* SPDX-License-Identifier: MIT */
#include "../runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
   int calls;
   int64_t last;
} fixture_t;
static rrs_value_t *record(rrs_vm_t *vm, int argc, const rrs_value_t *const args[], void *user) {
   fixture_t *f = user;
   if (argc != 1 || rrs_value_type(args[0]) != RRS_INT) {
      rrs_vm_raise(vm, "record expects one integer");
      return NULL;
   }
   f->calls++;
   f->last = rrs_value_int(args[0]);
   return rrs_null();
}
static void syntax_and_invocation(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   fixture_t f = {0};
   assert(rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm, "script(\"/test\", \"test command\", { int x = 2; test.record(x + 3) });\n"
                          "hotkey _&^X { test.record(7); }\n"
                          "event irc.privmsg { if (event.count == 12) { test.record(42); } else { test.record(1); } }\n"));
   assert(rrs_vm_binding_count(vm) == 3);
   const rrscript_binding_t *command = rrs_vm_binding(vm, 0);
   assert(command && command->kind == RRSCRIPT_COMMAND);
   assert(command->description && !strcmp(command->description, "test command"));
   assert(command->description_length == strlen("test command"));
   assert(f.calls == 0);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/test", NULL));
   assert(f.calls == 1 && f.last == 5);
   assert(rrs_vm_invoke(vm, RRSCRIPT_HOTKEY, "_&^X", NULL));
   assert(f.calls == 2 && f.last == 7);
   rrs_value_t *ev = rrs_dictionary();
   rrs_value_t *v = rrs_integer(12);
   assert(rrs_dict_put(ev, "count", v));
   rrs_value_free(v);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "irc.privmsg", ev));
   assert(f.calls == 3 && f.last == 42);
   rrs_value_free(ev);
   assert(!rrs_vm_load(vm, "event wrong { print(1)"));
   assert(!rrs_vm_load(vm, "script(\"/undocumented\", { })"));
   /* Failed replacement does not evict earlier documented commands. */
   assert(rrs_vm_binding_count(vm) == 3);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/test", NULL));
   assert(f.calls == 4);
   assert(!rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/missing", NULL));
   rrs_vm_free(vm);
}
static void signed_literals(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t f = {0};
   assert(vm && rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm, "event script.init {\n"
                          " test.record(-60)\n"
                          " test.record(+12)\n"
                          " test.record(-(1 + 2))\n"
                          " test.record(- -4)\n"
                          "}\n"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "script.init", NULL));
   assert(f.calls == 4 && f.last == 4);
   rrs_vm_free(vm);
}
static void comment_forms(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t f = {0};
   assert(vm && rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm, "# file header\n"
                          "script(\"/comments\", \"comments command\", {\n"
                          "  // single-line comment }\n"
                          "  /* multiline comment {\n"
                          "     still inside comment } */\n"
                          "  # hash comment }\n"
                          "  if (false) { # } ignored while skipping branch\n"
                          "    /* } */ test.record(99)\n"
                          "  } else { test.record(7) }\n"
                          "  if (true) { test.record(8) } else {\n"
                          "    // } in an unexecuted branch\n"
                          "    /* } inside comment */\n"
                          "    test.record(99) # }\n"
                          "  }\n"
                          "  test.record(9) # inline trailing comment\n"
                          "}) # end registration\n"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/comments", NULL));
   assert(f.calls == 3 && f.last == 9);
   rrs_vm_free(vm);
}
static void repeated_events(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t f = {0};
   assert(rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm, "event sample.update { test.record(1) }\n"
                          "event sample.update { test.record(2) }\n"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "sample.update", NULL));
   assert(f.calls == 2 && f.last == 2);
   rrs_vm_free(vm);
}
static rrs_value_t *fake_find(rrs_vm_t *vm, int argc, const rrs_value_t *const args[], void *user) {
   (void)vm;
   (void)user;
   assert(argc == 2);
   assert(!strcmp(rrs_value_string(args[0]), "Spectrum"));
   assert(!strcmp(rrs_value_string(args[1]), "W"));
   rrs_value_t *d = rrs_dictionary();
   rrs_value_t *v = rrs_string("rf-spectrum");
   assert(rrs_dict_put(d, "id", v));
   rrs_value_free(v);
   return d;
}
static rrs_value_t *fake_move(rrs_vm_t *vm, int argc, const rrs_value_t *const args[], void *user) {
   (void)vm;
   fixture_t *state = user;
   assert(argc == 2 || argc == 4);
   assert(!strcmp(rrs_value_string(args[0]), "rf-spectrum"));
   assert(!strcmp(rrs_value_string(args[1]), "E"));
   if (argc == 4) {
      assert(rrs_value_int(args[2]) == 20);
      assert(rrs_value_int(args[3]) == 40);
   }
   state->calls++;
   return rrs_boolean(true);
}
static void panel_script(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t state = {0};
   assert(rrs_vm_register_native(vm, "window.find", fake_find, NULL));
   assert(rrs_vm_register_native(vm, "window.move", fake_move, &state));
   assert(rrs_vm_load(vm, "script(\"/dock\", \"dock command\", {\n"
                          "  dict w = window.find(\"Spectrum\", \"W\")\n"
                          "  if (w != null) {\n"
                          "    window.move(w.id, \"E\", 20, 40)\n"
                          "  }\n"
                          "});\n"
                          "script(\"/dock-restore\", \"dock-restore command\", {\n"
                          "  dict w = window.find(\"Spectrum\", \"W\")\n"
                          "  window.move(w.id, \"E\")\n"
                          "});\n"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/dock", NULL));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/dock-restore", NULL));
   assert(state.calls == 2);
   rrs_vm_free(vm);
}
static void original_parser_error(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   assert(rrs_vm_load(vm, "event irc.privmsg { if (event.room == \"#room\") { } }"));
   rrs_value_t *event = rrs_dictionary(); /* Missing room must be identified. */
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "irc.privmsg", event));
   assert(strstr(rrs_vm_error(vm), "unknown variable"));
   assert(strstr(rrs_vm_error(vm), "line "));
   rrs_value_free(event);
   rrs_vm_free(vm);
}
static void arrays(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   rrs_value_t *value = NULL;
   assert(rrs_vm_eval(vm, "char[][] rooms = [\"#hamradio-test@efnet\", \"#ops@rustyrig\"]", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "rooms", &value));
   assert(rrs_value_type(value) == RRS_ARRAY && rrs_array_length(value) == 2);
   assert(!strcmp(rrs_value_string(rrs_array_get(value, 0)), "#hamradio-test@efnet"));
   assert(!strcmp(rrs_value_string(rrs_array_get(value, 1)), "#ops@rustyrig"));
   rrs_value_t *copy = rrs_value_copy(value);
   assert(copy && rrs_array_length(copy) == 2);
   char *repr = rrs_value_repr(copy);
   assert(repr && strstr(repr, "#ops@rustyrig"));
   free(repr);
   rrs_value_free(copy);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "[]", &value));
   assert(rrs_array_length(value) == 0);
   rrs_value_free(value);
   rrs_vm_free(vm);
}
static void console_evaluation(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   rrs_value_t *value = NULL;
   assert(rrs_vm_eval(vm, "int count = 7", &value));
   assert(rrs_value_type(value) == RRS_NULL);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "count", &value));
   assert(rrs_value_int(value) == 7);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "count = count + 2\ncount = count + 3", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "count", &value));
   assert(rrs_value_int(value) == 12);
   char *shown = rrs_value_repr(value);
   assert(shown && !strcmp(shown, "12"));
   free(shown);
   rrs_value_free(value);
   assert(!rrs_vm_eval(vm, "missing", &value));
   assert(strstr(rrs_vm_error(vm), "line "));
   rrs_value_t *dict = rrs_dictionary();
   rrs_value_t *nested = rrs_dictionary();
   value = rrs_string("hello\nworld");
   assert(rrs_dict_put(nested, "message", value));
   rrs_value_free(value);
   assert(rrs_dict_put(dict, "nested", nested));
   rrs_value_free(nested);
   shown = rrs_value_repr(dict);
   assert(shown && strstr(shown, "\"nested\"") && strstr(shown, "\"message\"") && strstr(shown, "hello\\nworld"));
   free(shown);
   rrs_value_free(dict);
   rrs_vm_free(vm);
}
static void values(void) {
   rrs_value_t *d = rrs_dictionary();
   rrs_value_t *n = rrs_integer(9);
   assert(rrs_dict_put(d, "a.b", n));
   rrs_value_free(n);
   rrs_value_t *copy = rrs_value_copy(d);
   assert(rrs_value_int(rrs_value_field(copy, "a.b")) == 9);
   n = rrs_integer(10);
   assert(rrs_dict_put(copy, "a.b", n));
   assert(rrs_value_int(rrs_value_field(d, "a.b")) == 9);
   rrs_value_free(n);
   rrs_value_free(copy);
   rrs_value_free(d);
}
static void references_and_const(void) {
   rrs_vm_t *vm = rrs_vm_new();
   rrs_value_t *value = NULL;
   assert(vm);
   assert(rrs_vm_eval(vm, "int a = 10; int b = a; int c := a; b = 20; c = 30", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "a", &value) && rrs_value_int(value) == 30);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "b", &value) && rrs_value_int(value) == 20);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "int other = 100; c := other; c = 200", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "other", &value) && rrs_value_int(value) == 200);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "const int frozen = 4", &value));
   rrs_value_free(value);
   assert(!rrs_vm_eval(vm, "frozen = 5", &value));
   assert(strstr(rrs_vm_error(vm), "const"));
   assert(!rrs_vm_eval(vm, "int escaped := frozen", &value));
   assert(strstr(rrs_vm_error(vm), "const"));
   assert(rrs_vm_eval(vm, "const int view := a", &value));
   rrs_value_free(value);
   assert(!rrs_vm_eval(vm, "view = 6", &value));
   assert(!rrs_vm_eval(vm, "view := other", &value));
   assert(rrs_vm_eval(vm, "char rooms[][] = [\"one\", \"two\"]", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "rooms", &value) && rrs_array_length(value) == 2);
   rrs_value_free(value);
   rrs_vm_free(vm);
}
static void functions_and_memory(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   assert(rrs_vm_load(vm, "int increment(int value) { value++; return value; }\n"
                          "int read(const int value) { return value; }\n"
                          "int fact(int n) { if (n <= 1) { return 1; } else { return n * fact(n - 1); } }\n"
                          "void change(int value) { value = 73; }\n"
                          "script(\"/function-test\", \"function-test command\", { int x = 4; increment(x); if (x == 5) { change(x); } })\n"));
   assert(rrs_vm_binding_count(vm) == 1);
   rrs_value_t *value = NULL;
   assert(rrs_vm_eval(vm, "int number = 5", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "increment(number)", &value));
   assert(rrs_value_int(value) == 6);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "number", &value));
   assert(rrs_value_int(value) == 6);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "fact(5)", &value));
   assert(rrs_value_int(value) == 120);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "const int fixed = 10", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "read(fixed)", &value));
   assert(rrs_value_int(value) == 10);
   rrs_value_free(value);
   assert(!rrs_vm_eval(vm, "increment(fixed)", &value));
   assert(strstr(rrs_vm_error(vm), "const"));
   assert(rrs_vm_eval(vm, "increment(9)", &value));
   assert(rrs_value_int(value) == 10);
   rrs_value_free(value);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/function-test", NULL));
   rrs_memory_stats_t stats;
   rrs_vm_memory_stats(vm, &stats);
   assert(stats.live_cells >= 2);
   assert(stats.reference_bindings >= stats.live_cells);
   assert(stats.peak_cells >= stats.live_cells);
   assert(stats.cell_allocations >= stats.live_cells);
   assert(rrs_vm_gc_collect(vm) == 0);
   rrs_vm_memory_stats(vm, &stats);
   assert(stats.collection_requests == 1);
   assert(rrs_vm_eval(vm, "runtime.memory()", &value));
   assert(rrs_value_type(value) == RRS_DICT);
   assert(rrs_value_int(rrs_value_field(value, "live_cells")) >= 2);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "runtime.gc.collect()", &value));
   assert(rrs_value_int(value) == 0);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "runtime.memory()", &value));
   const rrs_value_t *gc = rrs_value_field(value, "gc");
   assert(rrs_value_type(gc) == RRS_DICT);
   assert(rrs_value_int(rrs_value_field(gc, "requests")) == 2);
   assert(rrs_value_int(rrs_value_field(gc, "collections")) == 0);
   assert(rrs_value_int(rrs_value_field(value, "used")) > 0);
   assert(rrs_value_int(rrs_value_field(value, "peak")) >= rrs_value_int(rrs_value_field(value, "used")));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "'A' == \"A\"", &value));
   assert(rrs_value_bool(value));
   rrs_value_free(value);
   rrs_vm_free(vm);
}
static void property_blocks(void) {
   rrs_vm_t *vm = rrs_vm_new();
   rrs_value_t *v = NULL;
   assert(vm);
   assert(rrs_vm_eval(vm, "dict w = {keep: 7, layout: {spacing: 1}}; dict alias := w; dict copy = w;", &v));
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "alias .= { a = 1, b = 200; c = false; layout .= { padding = 3, }; };", &v));
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "w", &v));
   assert(rrs_value_int(rrs_value_field(v, "a")) == 1);
   assert(rrs_value_int(rrs_value_field(v, "b")) == 200);
   assert(rrs_value_type(rrs_value_field(v, "c")) == RRS_BOOL);
   assert(!rrs_value_bool(rrs_value_field(v, "c")));
   assert(rrs_value_int(rrs_value_field(v, "keep")) == 7);
   assert(rrs_value_int(rrs_value_field(rrs_value_field(v, "layout"), "spacing")) == 1);
   assert(rrs_value_int(rrs_value_field(rrs_value_field(v, "layout"), "padding")) == 3);
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "copy", &v));
   assert(!rrs_value_field(v, "a"));
   rrs_value_free(v);
   assert(!rrs_vm_eval(vm, "w .= { a = 99; b = missing; };", &v));
   assert(!rrs_vm_eval(vm, "w .= { a = 99 b = 2 };", &v));
   assert(rrs_vm_eval(vm, "w.a", &v) && rrs_value_int(v) == 1);
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "const dict frozen := w", &v));
   rrs_value_free(v);
   assert(!rrs_vm_eval(vm, "frozen .= { a = 9 };", &v));
   assert(rrs_vm_eval(vm, "w .= { a = 2, b = 3 }", &v));
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "w .= { a = 4; b = 5; }", &v));
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "w .= {}", &v));
   rrs_value_free(v);
   rrs_vm_free(vm);
}
static rrs_value_t *echo_dict(rrs_vm_t *vm, int argc, const rrs_value_t *const argv[], void *user) {
   (void)vm;
   (void)user;
   assert(argc == 1 && rrs_value_type(argv[0]) == RRS_DICT);
   return rrs_value_copy(argv[0]);
}
static void anonymous_dicts(void) {
   rrs_vm_t *vm = rrs_vm_new();
   rrs_value_t *v = NULL;
   assert(vm && rrs_vm_register_native(vm, "test.echo", echo_dict, NULL));
   assert(rrs_vm_eval(vm, "test.echo(dict { kind = \"entry\"; id: \"host\", dict validation { required = true; max_length = 255; }; })", &v));
   assert(!strcmp(rrs_value_string(rrs_value_field(v, "id")), "host"));
   assert(rrs_value_bool(rrs_value_field(rrs_value_field(v, "validation"), "required")));
   assert(rrs_value_int(rrs_value_field(rrs_value_field(v, "validation"), "max_length")) == 255);
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "dict { a = 1; nested = dict { b = 2, }; }", &v));
   assert(rrs_value_int(rrs_value_field(rrs_value_field(v, "nested"), "b")) == 2);
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "dict saved = dict { list = [dict {}, dict { n = 3; }]; };", &v));
   rrs_value_free(v);
   assert(rrs_vm_eval(vm, "saved", &v));
   assert(rrs_array_length(rrs_value_field(v, "list")) == 2);
   rrs_value_free(v);
   assert(!rrs_vm_eval(vm, "dict { a = 1 b = 2; }", &v));
   assert(!rrs_vm_eval(vm, "dict { dict broken { a = 1; }", &v));
   assert(!rrs_vm_eval(vm, "dict { a == 1; }", &v));
   assert(rrs_vm_eval(vm, "dict {}", &v) && rrs_value_type(v) == RRS_DICT);
   rrs_value_free(v);
   assert(rrs_vm_load(vm, "dict make() { return dict { answer = 42; }; }"));
   assert(rrs_vm_eval(vm, "make()", &v));
   assert(rrs_value_int(rrs_value_field(v, "answer")) == 42);
   rrs_value_free(v);
   rrs_vm_free(vm);
}
static void compound_assignment(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   rrs_value_t *value = NULL;
   assert(rrs_vm_eval(vm, "int slot = 1; slot++; ++slot; slot += 3; slot -= 2; slot *= 4; slot /= 2", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "slot", &value));
   assert(rrs_value_type(value) == RRS_FLOAT);
   assert(rrs_value_float(value) == 8.);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "(slot++ + ++slot)", &value));
   assert(rrs_value_float(value) == 18.);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "slot", &value));
   assert(rrs_value_float(value) == 10.);
   rrs_value_free(value);

   assert(rrs_vm_eval(vm, "int count = 10; int alias := count; alias--; --count; alias += 5", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "count", &value));
   assert(rrs_value_int(value) == 13);
   rrs_value_free(value);

   assert(rrs_vm_eval(vm, "float scale = 1.5; scale++; ++scale; scale *= 2; scale /= 5", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "scale", &value));
   assert(rrs_value_float(value) == 1.4);
   rrs_value_free(value);

   assert(rrs_vm_eval(vm, "const int fixed = 4", &value));
   rrs_value_free(value);
   assert(!rrs_vm_eval(vm, "fixed += 2", &value));
   assert(strstr(rrs_vm_error(vm), "const"));
   assert(!rrs_vm_eval(vm, "fixed++", &value));
   assert(strstr(rrs_vm_error(vm), "const"));
   assert(!rrs_vm_eval(vm, "count /= 0", &value));
   assert(strstr(rrs_vm_error(vm), "division by zero"));
   assert(rrs_vm_eval(vm, "count", &value));
   assert(rrs_value_int(value) == 13);
   rrs_value_free(value);
   rrs_vm_free(vm);
}
static void while_loops(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   rrs_value_t *value = NULL;
   assert(rrs_vm_eval(vm,
                      "int n = 0; int total = 0; "
                      "while (n < 5) { total += n; n++; }",
                      &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "total", &value));
   assert(rrs_value_int(value) == 10);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm,
                      "int outer = 0; int inner = 0; int pairs = 0; "
                      "while (outer < 3) { "
                      "  inner = 0; "
                      "  while (inner < 2) { pairs++; inner++; } "
                      "  outer++; "
                      "}",
                      &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "pairs", &value));
   assert(rrs_value_int(value) == 6);
   rrs_value_free(value);
   /* A wizard creates a fresh widget and descriptor in every iteration.
    * Repeated declarations must not survive the preceding iteration. */
   assert(rrs_vm_eval(vm,
                      "int row = 0; int sum = 0;"
                      "while (row < 7) {"
                      "  int local = row; auto page = dict { value=local; };"
                      "  row++; if (local == 1) { continue; }"
                      "  sum += page.value;"
                      "}",
                      &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "sum", &value));
   assert(rrs_value_int(value) == 20);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "int local = 42;", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm,
                      "int each_sum = 0;"
                      "foreach (x in [1,2,3]) { int item = x; each_sum += item; }"
                      "foreach (k, v in dict { a=4; b=5; }) { int item = v; each_sum += item; }",
                      &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "each_sum", &value));
   assert(rrs_value_int(value) == 15);
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "while (false) { total += 100; }", &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "total", &value));
   assert(rrs_value_int(value) == 10);
   rrs_value_free(value);
   assert(rrs_vm_load(vm, "int stop_at(int n) { "
                          "  while (n > 0) { if (n == 3) { return n; } n--; } "
                          "  return 0; "
                          "} "
                          "script(\"/loop\", \"loop command\", { int x = 0; while (x < 4) { x++; } })"));
   assert(rrs_vm_eval(vm, "stop_at(5)", &value));
   assert(rrs_value_int(value) == 3);
   rrs_value_free(value);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/loop", NULL));
   assert(!rrs_vm_eval(vm, "while (true) { }", &value));
   assert(strstr(rrs_vm_error(vm), "1000 iterations"));
   rrs_vm_free(vm);
}
static void while_limits_and_control(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   rrs_value_t *value = NULL;
   /* Without a header, a loop stops after 1000 iterations. */
   assert(!rrs_vm_eval(vm, "int i = 0; while (i < 1001) { i++; }", &value));
   assert(strstr(rrs_vm_error(vm), "1000 iterations"));
   assert(rrs_vm_load(vm, "// rustyscript: while_limit=3000\n"
                          "script(\"/many\", \"many command\", { int n = 0; while (n < 2000) { n++; } })"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/many", NULL));
   /* Bad limits must not replace the previously working script. */
   assert(!rrs_vm_load(vm, "// rustyscript: while_limit=1000001\n"
                           "script(\"/new\", \"new command\", { })"));
   assert(strstr(rrs_vm_error(vm), "while_limit"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/many", NULL));
   assert(!rrs_vm_load(vm, "// rustyscript: while_limit=0\n"
                           "script(\"/new\", \"new command\", { })"));
   assert(!rrs_vm_load(vm, "// rustyscript: while_limit=2500\n"
                           "# rustyscript: while_limit=2501\n"
                           "script(\"/new\", \"new command\", { })"));
   assert(rrs_vm_load(vm, "# rustyscript: while_limit=1500\n"
                          "script(\"/control\", \"control command\", {"
                          "  int i = 0; int hits = 0;"
                          "  while (i < 10) {"
                          "    i++;"
                          "    if (i == 3) { continue; }"
                          "    if (i == 7) { break; }"
                          "    hits++;"
                          "  }"
                          "  test.record(hits);"
                          "})"));
   fixture_t fixture = {0};
   assert(rrs_vm_register_native(vm, "test.record", record, &fixture));
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/control", NULL));
   assert(fixture.calls == 1 && fixture.last == 5);
   assert(rrs_vm_load(vm, "// rustyscript: while_limit=2\n"
                          "script(\"/small\", \"small command\", { int i=0; while (i < 3) { i++; } })"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/small", NULL));
   assert(strstr(rrs_vm_error(vm), "2 iterations"));
   assert(!rrs_vm_eval(vm, "break", &value));
   assert(strstr(rrs_vm_error(vm), "outside while"));
   assert(!rrs_vm_eval(vm, "continue", &value));
   assert(strstr(rrs_vm_error(vm), "outside while"));
   /* The /small script set a per-loop cap of 2. Restore the default
    * before checking an outer loop that legitimately runs three times. */
   assert(rrs_vm_load(vm, "script(\"/nested\", \"nested command\", { })"));
   /* Inner break must leave the outer while running. */
   assert(rrs_vm_eval(vm,
                      "int outer2 = 0; int inner2 = 0; int total2 = 0;"
                      "while (outer2 < 3) {"
                      "  inner2 = 0;"
                      "  while (inner2 < 5) { inner2++; if (inner2 == 2) { break; } }"
                      "  total2 += inner2; outer2++;"
                      "}",
                      &value));
   rrs_value_free(value);
   assert(rrs_vm_eval(vm, "total2", &value));
   assert(rrs_value_int(value) == 6);
   rrs_value_free(value);
   rrs_vm_free(vm);
}
static bool debugger_hook(rrs_vm_t *vm, unsigned line, unsigned column, unsigned depth, bool hit, const char *message, void *user) {
   (void)vm;
   (void)line;
   (void)column;
   (void)depth;
   int *count = user;
   if (hit && message && !strcmp(message, "hello")) {
      (*count)++;
   }
   return true;
}
static bool debugger_stop_hook(rrs_vm_t *vm, unsigned line, unsigned column, unsigned depth, bool hit, const char *message, void *user) {
   (void)vm;
   (void)line;
   (void)column;
   (void)depth;
   (void)message;
   (void)user;
   return !hit;
}
static rrs_value_t *test_breakpoint(rrs_vm_t *vm, int argc, const rrs_value_t *const args[], void *user) {
   (void)user;
   if (argc != 1 || rrs_value_type(args[0]) != RRS_STRING || !rrs_vm_debug_trigger(vm, rrs_value_string(args[0]))) {
      return NULL;
   }
   return rrs_null();
}
static void debugger_explicit_breakpoint(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   int hit = 0;
   assert(rrs_vm_register_native(vm, "breakpoint", test_breakpoint, NULL));
   assert(rrs_vm_load(vm, "script(\"/debug\", \"debug command\", { breakpoint(\"hello\"); int a = 1; })"));
   /* Debugger detached: explicit breakpoint is a no-op. */
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/debug", NULL));
   rrs_vm_debug_set_statement_hook(vm, debugger_hook, &hit);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/debug", NULL));
   assert(hit == 1);
   /* Stop this invocation only; another VM still dispatches normally. */
   rrs_vm_debug_set_statement_hook(vm, debugger_stop_hook, NULL);
   assert(!rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/debug", NULL));
   assert(strstr(rrs_vm_error(vm), "stopped by debugger"));
   rrs_vm_t *other = rrs_vm_new();
   assert(other && rrs_vm_load(other, "script(\"/other\", \"other command\", { int x=42; })"));
   assert(rrs_vm_invoke(other, RRSCRIPT_COMMAND, "/other", NULL));
   rrs_vm_free(other);
   rrs_vm_free(vm);
}
static void debugger_call_trace(void) {
   rrs_vm_t *vm = rrs_vm_new();
   assert(vm);
   assert(rrs_vm_load(vm, "void helper() { int a = 3; }\n"
                          "script(\"/trace\", \"trace command\", { helper(); helper(); })\n"));
   rrs_vm_debug_trace_enable(vm, true);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/trace", NULL));
   assert(rrs_vm_debug_trace_count(vm) == 3);
   rrs_debug_trace_t t = {0};
   assert(rrs_vm_debug_trace_get(vm, 0, &t));
   assert(!strcmp(t.name, "/trace") && !t.breakpoint);
   assert(rrs_vm_debug_trace_get(vm, 1, &t));
   assert(!strcmp(t.name, "helper") && t.depth == 1);
   assert(rrs_vm_debug_trace_get(vm, 2, &t));
   assert(!strcmp(t.name, "helper"));
   rrs_vm_debug_trace_enable(vm, false);
   assert(rrs_vm_invoke(vm, RRSCRIPT_COMMAND, "/trace", NULL));
   assert(rrs_vm_debug_trace_count(vm) == 3);
   rrs_vm_debug_trace_clear(vm);
   assert(rrs_vm_debug_trace_count(vm) == 0);
   rrs_vm_free(vm);
}
typedef struct {
   unsigned packed, shown, updated, hidden;
} widget_fixture_t;
static rrs_value_t *mock_widget_create(rrs_vm_t *vm, int argc,
                                       const rrs_value_t *const args[], void *user) {
   (void)vm;
   (void)user;
   assert(argc == 2);
   assert(!strcmp(rrs_value_string(args[0]), "main"));
   assert(!strcmp(rrs_value_string(args[1]), "Apply"));
   return rrs_widget("apply");
}
static rrs_value_t *mock_widget_show(rrs_vm_t *vm, int argc,
                                     const rrs_value_t *const args[], void *user) {
   (void)vm;
   widget_fixture_t *f = user;
   assert(argc == 1 && rrs_value_type(args[0]) == RRS_WIDGET);
   assert(!strcmp(rrs_widget_id(args[0]), "apply"));
   f->shown++;
   return rrs_boolean(true);
}
static rrs_value_t *mock_widget_hide(rrs_vm_t *vm, int argc,
                                     const rrs_value_t *const args[], void *user) {
   (void)vm;
   widget_fixture_t *f = user;
   assert(argc == 1 && rrs_value_type(args[0]) == RRS_WIDGET);
   f->hidden++;
   return rrs_boolean(true);
}
static rrs_value_t *mock_widget_set(rrs_vm_t *vm, int argc,
                                    const rrs_value_t *const args[], void *user) {
   (void)vm;
   widget_fixture_t *f = user;
   assert(argc == 2 && rrs_value_type(args[0]) == RRS_WIDGET);
   assert(!strcmp(rrs_value_string(args[1]), "Save"));
   f->updated++;
   return rrs_boolean(true);
}
static rrs_value_t *mock_widget_pack(rrs_vm_t *vm, int argc,
                                     const rrs_value_t *const args[], void *user) {
   (void)vm;
   widget_fixture_t *f = user;
   assert(argc == 3);
   assert(!strcmp(rrs_value_string(args[0]), "panel"));
   assert(!strcmp(rrs_widget_id(args[1]), "apply"));
   assert(rrs_value_bool(rrs_value_field(args[2], "expand")));
   assert(rrs_value_bool(rrs_value_field(args[2], "fill")));
   f->packed++;
   return rrs_boolean(true);
}
static rrs_value_t *mock_widget_get(rrs_vm_t *vm, int argc,
                                    const rrs_value_t *const args[], void *user);
static void widget_value_and_methods(void) {
   rrs_vm_t *vm = rrs_vm_new();
   widget_fixture_t fixture = {0};
   assert(vm);
   assert(rrs_vm_register_native(vm, "ui.button.create", mock_widget_create, NULL));
   assert(rrs_vm_register_native(vm, "ui.show", mock_widget_show, &fixture));
   assert(rrs_vm_register_native(vm, "ui.hide", mock_widget_hide, &fixture));
   assert(rrs_vm_register_native(vm, "ui.set", mock_widget_set, &fixture));
   assert(rrs_vm_register_native(vm, "ui.pack", mock_widget_pack, &fixture));
   assert(rrs_vm_load(vm, "event script.init {\n"
      " widget apply = ui.button.create(\"main\", \"Apply\")\n"
      " widget panel = ui.widget.get(\"panel\")\n"
      " apply.text = \"Save\"\n"
      " panel.pack(apply, dict { expand=true; fill=true; })\n"
      " if (apply == \"apply\" && apply.id == \"apply\") { apply.show() }\n"
      " apply.hide()\n"
      "}\n"));
   assert(rrs_vm_register_native(vm, "ui.widget.get", mock_widget_get, NULL));
   if (!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "script.init", NULL)) {
      fprintf(stderr, "widget VM: %s\n", rrs_vm_error(vm));
      abort();
   }
   assert(fixture.packed == 1 && fixture.shown == 1 &&
          fixture.updated == 1 && fixture.hidden == 1);
   rrs_vm_free(vm);
}
static rrs_value_t *mock_widget_get(rrs_vm_t *vm, int argc,
                                    const rrs_value_t *const args[], void *user) {
   (void)vm;
   (void)user;
   assert(argc == 1 && !strcmp(rrs_value_string(args[0]), "panel"));
   return rrs_widget("panel");
}
static void elseif_chains(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t f = {0};
   assert(vm && rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm,
      "event test.first { if (true) { test.record(1) } else if (missing.value) { test.record(9) } elsif (missing.value) { test.record(9) } else { test.record(9) } }\n"
      "event test.second { if (false) { test.record(9) } else if (true) { test.record(2) } elsif (missing.value) { test.record(9) } else { test.record(9) } }\n"
      "event test.third { if (false) { test.record(9) } elsif (false) { test.record(9) } elsif (true) { test.record(3) } else { test.record(9) } }\n"
      "event test.fourth { if (false) { test.record(9) } else if (false) { test.record(9) } else { test.record(4) } }\n"
      "event test.fifth { if (false) { test.record(9) } elsif ((1 + (2)) == 3) { test.record(5) } }\n"
      "event test.comments { if (true) { test.record(6) } elsif (broken(/* ( nested ) */ invalid.value)) { test.record(9) } }\n"));
   const char *events[] = {"test.first", "test.second", "test.third",
                           "test.fourth", "test.fifth", "test.comments"};
   for (unsigned i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
      assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, events[i], NULL));
      assert(f.calls == (int)i + 1 && f.last == (int64_t)i + 1);
   }
   /* Both forms require braces; there is no C-style single statement arm. */
   assert(rrs_vm_load(vm, "event test.bad { if (false) { } else if (true) test.record(1) }"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.bad", NULL));
   assert(strstr(rrs_vm_error(vm), "expected mandatory {"));
   assert(rrs_vm_load(vm, "event test.bad2 { if (false) { } elsif (true) test.record(1) }"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.bad2", NULL));
   assert(strstr(rrs_vm_error(vm), "expected mandatory {"));
   assert(rrs_vm_load(vm, "event test.bad3 { if (false) test.record(1) else { } }"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.bad3", NULL));
   assert(strstr(rrs_vm_error(vm), "expected mandatory {"));
   rrs_vm_free(vm);
}

static void switch_foreach(void) {
   rrs_vm_t *vm = rrs_vm_new();
   fixture_t f = {0};
   assert(vm && rrs_vm_register_native(vm, "test.record", record, &f));
   assert(rrs_vm_load(vm,
      "event test.switch { "
      "switch (2) { case 1 { test.record(99) } case 2, 3 { test.record(10) } default { test.record(99) } } "
      "switch (\"b\") { case \"a\" { test.record(99) } case \"b\" { test.record(11); break; test.record(99) } default { test.record(99) } } "
      "switch (true) { case 1 { test.record(99) } default { test.record(12) } } "
      "}\n"
      "event test.array { auto a = [1, 2, 3]; foreach (x in a) { test.record(x); if (x == 2) { continue; } } }\n"
      "event test.dict { dict d = dict { a=4; b=5; }; int count=0; "
      "foreach (k, v in d) { test.record(v); count++; } test.record(count); }\n"
      "event test.nested { int i=0; while (i < 3) { i++; switch(i) { case 2 { continue; } default { test.record(i) } } } }\n"
      "event test.break { foreach (x in [4,5]) { switch (x) { case 4 { break; } } test.record(x) } }\n"
      "event test.empty { foreach (x in []) { test.record(99) } switch (8) { case 1 { test.record(99) } } }\n"));
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.switch", NULL));
   assert(f.calls == 3 && f.last == 12);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.array", NULL));
   assert(f.calls == 6 && f.last == 3);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.dict", NULL));
   assert(f.calls == 9 && f.last == 2);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.nested", NULL));
   assert(f.calls == 11 && f.last == 3);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.break", NULL));
   assert(f.calls == 13 && f.last == 5);
   assert(rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.empty", NULL));
   assert(f.calls == 13);

   assert(rrs_vm_load(vm, "event test.bad { switch (2) { case 2 test.record(3) } }"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.bad", NULL));
   assert(strstr(rrs_vm_error(vm), "mandatory {"));
   assert(rrs_vm_load(vm, "event test.bad { foreach (x in [1]) test.record(3) }"));
   assert(!rrs_vm_invoke(vm, RRSCRIPT_EVENT, "test.bad", NULL));
   assert(strstr(rrs_vm_error(vm), "mandatory {"));
   rrs_vm_free(vm);
}

static void dictionary_iteration_native_api(void) {
   rrs_value_t *d=rrs_dictionary();
   rrs_value_t *a=rrs_integer(17),*b=rrs_string("radio");
   assert(d && a && b);
   assert(rrs_dict_put(d,"frequency",a));
   assert(rrs_dict_put(d,"mode",b));
   assert(rrs_dict_length(d)==2);
   const char *name=NULL;
   const rrs_value_t *value=NULL;
   bool frequency=false,mode=false;
   for(size_t i=0;i<rrs_dict_length(d);i++) {
      assert(rrs_dict_entry(d,i,&name,&value));
      if(!strcmp(name,"frequency")) {
         assert(rrs_value_type(value)==RRS_INT && rrs_value_int(value)==17);
         frequency=true;
      } else if(!strcmp(name,"mode")) {
         assert(rrs_value_type(value)==RRS_STRING &&
                !strcmp(rrs_value_string(value),"radio"));
         mode=true;
      } else assert(0 && "unexpected dictionary key");
   }
   assert(frequency && mode);
   assert(!rrs_dict_entry(d,2,&name,&value));
   assert(!name && !value);
   assert(!rrs_dict_entry(a,0,&name,&value));
   assert(rrs_dict_length(a)==0);
   rrs_value_free(a);rrs_value_free(b);rrs_value_free(d);
}
int main(void) {
   dictionary_iteration_native_api();
   switch_foreach();
   elseif_chains();
   widget_value_and_methods();
   debugger_call_trace();
   debugger_explicit_breakpoint();
   while_limits_and_control();
   while_loops();
   compound_assignment();
   anonymous_dicts();
   property_blocks();
   syntax_and_invocation();
   signed_literals();
   comment_forms();
   repeated_events();
   panel_script();
   original_parser_error();
   console_evaluation();
   arrays();
   references_and_const();
   functions_and_memory();
   values();
   puts("RustyScript runtime tests passed");
   return 0;
}
