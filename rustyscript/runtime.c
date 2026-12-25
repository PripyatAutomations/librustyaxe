/* Small, strict RustyScript interpreter foundation. SPDX-License-Identifier: MIT */
#include "runtime.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct array_item {
   rrs_value_t *value;
   struct array_item *next;
} array_item_t;
typedef struct field {
   char *name;
   rrs_value_t *value;
   struct field *next;
} field_t;
struct rrs_value {
   rrs_type_t type;
   union {
      int64_t integer;
      double real;
      bool boolean;
      char character;
      char *string;
      field_t *fields;
      struct {
         array_item_t *head, *tail;
         size_t length;
      } array;
   } as;
};
typedef struct native {
   char *name;
   rrs_native_fn call;
   void *user;
   struct native *next;
} native_t;
typedef struct function_def {
   char *name, *body, *signature, *return_type;
   unsigned line;
} function_def_t;
typedef struct binding {
   rrscript_binding_t info;
   char *name;
   char *body;
   char *description;
   unsigned body_line;
} binding_t;
struct rrs_vm {
   native_t *native;
   binding_t *bindings;
   size_t count;
   function_def_t *functions;
   size_t function_count;
   unsigned call_depth;
   unsigned while_limit; /* Per-loop cap; zero means the 1000-iteration default. */
   size_t live_cells, peak_cells, cell_allocations, cell_releases, reference_bindings, gc_collections;
   size_t peak_bytes;
   struct value_cell *cells;
   char error[512];
   const char *active_body;
   size_t active_offset;
   unsigned active_line;
   const char *loading_source;
   struct variable *console_vars;
   bool debug_trace_enabled;
   unsigned *debug_breakpoints;
   size_t debug_breakpoint_count;
   rrs_debug_trace_t debug_trace[256];
   size_t debug_trace_next, debug_trace_size;
   rrs_debug_statement_hook_t debug_statement_hook;
   void *debug_statement_user;
};
typedef struct value_cell {
   rrs_value_t *value;
   size_t owners;
   rrs_vm_t *vm;
   struct value_cell *next;
} value_cell_t;
typedef struct variable {
   char *name;
   struct value_cell *cell;
   bool read_only;
   struct variable *next;
} variable_t;
typedef struct {
   const char *text;
   size_t pos;
   unsigned line;
   rrs_vm_t *vm;
   variable_t *vars;
   bool returning;
   unsigned loop_depth;
   unsigned switch_depth;
   enum { RRS_FLOW_NONE, RRS_FLOW_BREAK, RRS_FLOW_CONTINUE } flow;
   bool in_function;
   bool property_separators;
   unsigned dictionary_depth;
   rrs_value_t *return_value;
   int depth;
} eval_t;

static rrs_value_t *val(rrs_type_t type) {
   rrs_value_t *v = calloc(1, sizeof(*v));
   if (v) {
      v->type = type;
   }
   return v;
}
rrs_value_t *rrs_null(void) {
   return val(RRS_NULL);
}
rrs_value_t *rrs_integer(int64_t n) {
   rrs_value_t *v = val(RRS_INT);
   if (v) {
      v->as.integer = n;
   }
   return v;
}
rrs_value_t *rrs_floating(double n) {
   rrs_value_t *v = val(RRS_FLOAT);
   if (v) {
      v->as.real = n;
   }
   return v;
}
rrs_value_t *rrs_boolean(bool n) {
   rrs_value_t *v = val(RRS_BOOL);
   if (v) {
      v->as.boolean = n;
   }
   return v;
}
rrs_value_t *rrs_string(const char *s) {
   rrs_value_t *v = val(RRS_STRING);
   if (v && !(v->as.string = strdup(s ? s : ""))) {
      free(v);
      return NULL;
   }
   return v;
}
rrs_value_t *rrs_widget(const char *id) {
   rrs_value_t *v = rrs_string(id);
   if (v) v->type = RRS_WIDGET;
   return v;
}
const char *rrs_widget_id(const rrs_value_t *value) {
   return value && value->type == RRS_WIDGET ? value->as.string : NULL;
}
rrs_value_t *rrs_dictionary(void) {
   return val(RRS_DICT);
}
rrs_value_t *rrs_array(void) {
   return val(RRS_ARRAY);
}
bool rrs_array_append(rrs_value_t *array, const rrs_value_t *value) {
   if (!array || array->type != RRS_ARRAY) {
      return false;
   }
   array_item_t *item = calloc(1, sizeof(*item));
   if (!item) {
      return false;
   }
   item->value = rrs_value_copy(value);
   if (!item->value) {
      free(item);
      return false;
   }
   if (array->as.array.tail) {
      array->as.array.tail->next = item;
   } else {
      array->as.array.head = item;
   }
   array->as.array.tail = item;
   array->as.array.length++;
   return true;
}
size_t rrs_array_length(const rrs_value_t *v) {
   return v && v->type == RRS_ARRAY ? v->as.array.length : 0;
}
const rrs_value_t *rrs_array_get(const rrs_value_t *v, size_t index) {
   if (!v || v->type != RRS_ARRAY || index >= v->as.array.length) {
      return NULL;
   }
   array_item_t *item = v->as.array.head;
   while (index--) {
      item = item->next;
   }
   return item->value;
}
rrs_type_t rrs_value_type(const rrs_value_t *v) {
   return v ? v->type : RRS_NULL;
}
int64_t rrs_value_int(const rrs_value_t *v) {
   return v && v->type == RRS_INT ? v->as.integer : 0;
}
double rrs_value_float(const rrs_value_t *v) {
   return v && v->type == RRS_FLOAT ? v->as.real : 0;
}
bool rrs_value_bool(const rrs_value_t *v) {
   if (!v) {
      return false;
   }
   switch (v->type) {
      case RRS_BOOL:
         return v->as.boolean;
      case RRS_INT:
         return v->as.integer != 0;
      case RRS_FLOAT:
         return v->as.real != 0;
      case RRS_STRING:
      case RRS_WIDGET:
         return *v->as.string != 0;
      case RRS_NULL:
         return false;
      default:
         return true;
   }
}
const char *rrs_value_string(const rrs_value_t *v) {
   return v && (v->type == RRS_STRING || v->type == RRS_WIDGET) ? v->as.string : NULL;
}
void rrs_value_free(rrs_value_t *v) {
   if (!v) {
      return;
   }
   if (v->type == RRS_STRING || v->type == RRS_WIDGET) {
      free(v->as.string);
   }
   if (v->type == RRS_ARRAY) {
      array_item_t *item = v->as.array.head;
      while (item) {
         array_item_t *next = item->next;
         rrs_value_free(item->value);
         free(item);
         item = next;
      }
   }
   if (v->type == RRS_DICT) {
      field_t *f = v->as.fields;
      while (f) {
         field_t *next = f->next;
         free(f->name);
         rrs_value_free(f->value);
         free(f);
         f = next;
      }
   }
   free(v);
}
const rrs_value_t *rrs_value_field(const rrs_value_t *v, const char *name) {
   if (!v || v->type != RRS_DICT || !name) {
      return NULL;
   }
   for (field_t *f = v->as.fields; f; f = f->next) {
      if (!strcmp(f->name, name)) {
         return f->value;
      }
   }
   return NULL;
}
size_t rrs_dict_length(const rrs_value_t *value) {
   if(!value || value->type != RRS_DICT) return 0;
   size_t count=0;
   for(const field_t *f=value->as.fields;f;f=f->next) count++;
   return count;
}
bool rrs_dict_entry(const rrs_value_t *value,size_t index,
   const char **name,const rrs_value_t **field) {
   if(name) *name=NULL;
   if(field) *field=NULL;
   if(!value || value->type!=RRS_DICT || !name || !field) return false;
   for(const field_t *f=value->as.fields;f;f=f->next)
      if(!index--) {*name=f->name;*field=f->value;return true;}
   return false;
}
rrs_value_t *rrs_value_copy(const rrs_value_t *v) {
   if (!v) {
      return rrs_null();
   }
   rrs_value_t *c = val(v->type);
   if (!c) {
      return NULL;
   }
   if (v->type == RRS_STRING || v->type == RRS_WIDGET) {
      c->as.string = strdup(v->as.string);
      if (!c->as.string) {
         free(c);
         return NULL;
      }
   } else if (v->type == RRS_ARRAY) {
      for (array_item_t *item = v->as.array.head; item; item = item->next) {
         if (!rrs_array_append(c, item->value)) {
            rrs_value_free(c);
            return NULL;
         }
      }
   } else if (v->type == RRS_DICT) {
      for (field_t *f = v->as.fields; f; f = f->next) {
         if (!rrs_dict_put(c, f->name, f->value)) {
            rrs_value_free(c);
            return NULL;
         }
      }
   } else {
      c->as = v->as;
   }
   return c;
}
bool rrs_dict_put(rrs_value_t *v, const char *key, const rrs_value_t *value) {
   if (!v || v->type != RRS_DICT || !key) {
      return false;
   }
   rrs_value_t *copy = rrs_value_copy(value);
   if (!copy) {
      return false;
   }
   for (field_t *f = v->as.fields; f; f = f->next) {
      if (!strcmp(f->name, key)) {
         rrs_value_free(f->value);
         f->value = copy;
         return true;
      }
   }
   field_t *f = calloc(1, sizeof(*f));
   if (!f) {
      rrs_value_free(copy);
      return false;
   }
   f->name = strdup(key);
   if (!f->name) {
      free(f);
      rrs_value_free(copy);
      return false;
   }
   f->value = copy;
   f->next = v->as.fields;
   v->as.fields = f;
   return true;
}
/* Recursive, bounded representation of values for the interactive console. */
typedef struct {
   char *data;
   size_t length, capacity;
} repr_buf_t;
static bool repr_add(repr_buf_t *b, const char *text, size_t n) {
   if (n > 65536 || b->length > 65536 - n) {
      return false;
   }
   size_t needed = b->length + n + 1;
   if (needed > b->capacity) {
      size_t capacity = b->capacity ? b->capacity : 64;
      while (capacity < needed) {
         capacity *= 2;
      }
      char *new_data = realloc(b->data, capacity);
      if (!new_data) {
         return false;
      }
      b->data = new_data;
      b->capacity = capacity;
   }
   memcpy(b->data + b->length, text, n);
   b->length += n;
   b->data[b->length] = 0;
   return true;
}
static bool repr_str(repr_buf_t *b, const char *s) {
   return repr_add(b, s, strlen(s));
}
static bool repr_quote(repr_buf_t *b, const char *text) {
   if (!repr_str(b, "\"")) {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) {
      char buf[8];
      if (*p == '"' || *p == '\\') {
         buf[0] = '\\';
         buf[1] = (char)*p;
         buf[2] = 0;
      } else if (*p == '\n') {
         strcpy(buf, "\\n");
      } else if (*p == '\r') {
         strcpy(buf, "\\r");
      } else if (*p == '\t') {
         strcpy(buf, "\\t");
      } else if (*p < 32) {
         snprintf(buf, sizeof(buf), "\\u%04x", *p);
      } else {
         buf[0] = (char)*p;
         buf[1] = 0;
      }
      if (!repr_str(b, buf)) {
         return false;
      }
   }
   return repr_str(b, "\"");
}
static bool repr_inner(repr_buf_t *b, const rrs_value_t *v, int depth) {
   if (depth > 12) {
      return repr_str(b, "\"<depth limit>\"");
   }
   if (!v || v->type == RRS_NULL) {
      return repr_str(b, "null");
   }
   char number[96];
   switch (v->type) {
      case RRS_BOOL:
         return repr_str(b, v->as.boolean ? "true" : "false");
      case RRS_INT:
         snprintf(number, sizeof(number), "%lld", (long long)v->as.integer);
         return repr_str(b, number);
      case RRS_FLOAT:
         snprintf(number, sizeof(number), "%.17g", v->as.real);
         return repr_str(b, number);
      case RRS_CHAR: {
         char chars[2] = {v->as.character, 0};
         return repr_quote(b, chars);
      }
      case RRS_STRING:
         return repr_quote(b, v->as.string);
      case RRS_WIDGET:
         return repr_str(b, "widget(") && repr_quote(b, v->as.string) && repr_str(b, ")");
      case RRS_ARRAY:
         if (!repr_str(b, "[")) {
            return false;
         }
         for (array_item_t *item = v->as.array.head; item; item = item->next) {
            if (item != v->as.array.head && !repr_str(b, ", ")) {
               return false;
            }
            if (!repr_inner(b, item->value, depth + 1)) {
               return false;
            }
         }
         return repr_str(b, "]");
      case RRS_DICT:
         if (!repr_str(b, "{")) {
            return false;
         }
         for (field_t *item = v->as.fields; item; item = item->next) {
            if (item != v->as.fields && !repr_str(b, ", ")) {
               return false;
            }
            if (!repr_quote(b, item->name) || !repr_str(b, ": ") || !repr_inner(b, item->value, depth + 1)) {
               return false;
            }
         }
         return repr_str(b, "}");
      default:
         return repr_str(b, "null");
   }
}
char *rrs_value_repr(const rrs_value_t *value) {
   repr_buf_t output = {0};
   if (!repr_inner(&output, value, 0)) {
      free(output.data);
      return strdup("<value too large>");
   }
   return output.data ? output.data : strdup("null");
}

static size_t managed_value_bytes(const rrs_value_t *v, int depth) {
   if (!v || depth > 64) {
      return 0;
   }
   size_t bytes = sizeof(*v);
   if (v->type == RRS_STRING) {
      bytes += strlen(v->as.string) + 1;
   } else if (v->type == RRS_ARRAY) {
      for (array_item_t *a = v->as.array.head; a; a = a->next) {
         bytes += sizeof(*a) + managed_value_bytes(a->value, depth + 1);
      }
   } else if (v->type == RRS_DICT) {
      for (field_t *f = v->as.fields; f; f = f->next) {
         bytes += sizeof(*f) + strlen(f->name) + 1 + managed_value_bytes(f->value, depth + 1);
      }
   }
   return bytes;
}
static size_t managed_bytes(const rrs_vm_t *vm) {
   if (!vm) {
      return 0;
   }
   size_t bytes = 0;
   for (const value_cell_t *c = vm->cells; c; c = c->next) {
      bytes += sizeof(*c) + managed_value_bytes(c->value, 0);
   }
   return bytes;
}
static void update_peak_bytes(rrs_vm_t *vm) {
   size_t bytes = managed_bytes(vm);
   if (bytes > vm->peak_bytes) {
      vm->peak_bytes = bytes;
   }
}
rrs_vm_t *rrs_vm_new(void) {
   return calloc(1, sizeof(rrs_vm_t));
}
void rrs_vm_memory_stats(const rrs_vm_t *vm, rrs_memory_stats_t *stats) {
   if (!stats) {
      return;
   }
   memset(stats, 0, sizeof(*stats));
   if (!vm) {
      return;
   }
   stats->used_bytes = managed_bytes(vm);
   stats->peak_bytes = vm->peak_bytes;
   stats->live_cells = vm->live_cells;
   stats->peak_cells = vm->peak_cells;
   stats->cell_allocations = vm->cell_allocations;
   stats->cell_releases = vm->cell_releases;
   stats->reference_bindings = vm->reference_bindings;
   stats->collection_requests = vm->gc_collections;
}
size_t rrs_vm_gc_collect(rrs_vm_t *vm) {
   if (!vm) {
      return 0;
   }
   vm->gc_collections++;
   /* Variable cells cannot contain references to other cells yet, so
    * reference counting reclaims every unreachable cell immediately. */
   return 0;
}

static void free_functions(function_def_t *f, size_t n) {
   for (size_t i = 0; i < n; i++) {
      free(f[i].name);
      free(f[i].body);
      free(f[i].signature);
      free(f[i].return_type);
   }
   free(f);
}
static void free_bindings(binding_t *b, size_t n) {
   for (size_t i = 0; i < n; i++) {
      free(b[i].name);
      free(b[i].body);
      free(b[i].description);
   }
   free(b);
}
static void free_vars(variable_t *v);
void rrs_vm_free(rrs_vm_t *vm) {
   if (!vm) {
      return;
   }
   free_bindings(vm->bindings, vm->count);
   free_functions(vm->functions, vm->function_count);
   free_vars(vm->console_vars);
   free(vm->debug_breakpoints);
   native_t *n = vm->native;
   while (n) {
      native_t *next = n->next;
      free(n->name);
      free(n);
      n = next;
   }
   free(vm);
}
bool rrs_vm_register_native(rrs_vm_t *vm, const char *name, rrs_native_fn fn, void *user) {
   if (!vm || !name || !*name || !fn) {
      return false;
   }
   for (native_t *n = vm->native; n; n = n->next) {
      if (!strcmp(n->name, name)) {
         n->call = fn;
         n->user = user;
         return true;
      }
   }
   native_t *n = calloc(1, sizeof(*n));
   if (!n) {
      return false;
   }
   n->name = strdup(name);
   if (!n->name) {
      free(n);
      return false;
   }
   n->call = fn;
   n->user = user;
   n->next = vm->native;
   vm->native = n;
   return true;
}
void rrs_vm_raise(rrs_vm_t *vm, const char *message) {
   /* Preserve the primary failure. Secondary parser unwinding errors such as
    * "expected )" must not conceal the actual missing property or bad native. */
   if (vm && !vm->error[0]) {
      if (vm->active_body) {
         unsigned column = 1;
         for (size_t i = vm->active_offset; i > 0 && vm->active_body[i - 1] != '\n'; i--) {
            column++;
         }
         snprintf(vm->error, sizeof(vm->error), "line %u:%u: %s", vm->active_line, column, message ? message : "runtime error");
      } else {
         snprintf(vm->error, sizeof(vm->error), "%s", message ? message : "runtime error");
      }
   }
}
const char *rrs_vm_error(const rrs_vm_t *vm) {
   return vm ? vm->error : "invalid VM";
}
void rrs_vm_position(const rrs_vm_t *vm, unsigned *line, unsigned *column) {
   if (line) {
      *line = vm && vm->active_body ? vm->active_line : 0;
   }
   if (column) {
      unsigned col = 1;
      if (vm && vm->active_body) {
         for (size_t i = vm->active_offset; i > 0 && vm->active_body[i - 1] != '\n'; i--) {
            col++;
         }
      } else {
         col = 0;
      }
      *column = col;
   }
}

static int collect(const rrscript_binding_t *b, void *arg) {
   rrs_vm_t *v = arg;
   if (b->kind == RRSCRIPT_FUNCTION) {
      for (size_t i = 0; i < v->function_count; i++) {
         if (strlen(v->functions[i].name) == b->name_length && !strncmp(v->functions[i].name, b->name, b->name_length)) {
            return -1;
         }
      }
      function_def_t *grown = realloc(v->functions, (v->function_count + 1) * sizeof(*grown));
      if (!grown) {
         return -1;
      }
      v->functions = grown;
      function_def_t *fn = &v->functions[v->function_count];
      memset(fn, 0, sizeof(*fn));
      fn->name = strndup(b->name, b->name_length);
      fn->body = strndup(b->body, b->body_length);
      fn->signature = strndup(b->params ? b->params : "", b->params_length);
      fn->return_type = strndup(b->return_type, b->return_type_length);
      fn->line = b->line;
      if (!fn->name || !fn->body || !fn->signature || !fn->return_type) {
         return -1;
      }
      v->function_count++;
      return 0;
   }
   binding_t *grown = realloc(v->bindings, (v->count + 1) * sizeof(*grown));
   if (!grown) {
      return -1;
   }
   v->bindings = grown;
   binding_t *dst = &v->bindings[v->count];
   memset(dst, 0, sizeof(*dst));
   dst->name = strndup(b->name, b->name_length);
   dst->body = strndup(b->body, b->body_length);
   if (b->description) {
      dst->description = strndup(b->description, b->description_length);
   }
   if (!dst->name || !dst->body || (b->description && !dst->description)) {
      free(dst->name);
      free(dst->body);
      free(dst->description);
      return -1;
   }
   dst->body_line = b->line;
   if (v->loading_source && b->body >= v->loading_source) {
      dst->body_line = 1;
      for (const char *p = v->loading_source; p < b->body; p++) {
         if (*p == '\n') {
            dst->body_line++;
         }
      }
   }
   dst->info = *b;
   dst->info.name = dst->name;
   dst->info.body = dst->body;
   dst->info.description = dst->description;
   dst->info.name_length = strlen(dst->name);
   dst->info.body_length = strlen(dst->body);
   v->count++;
   return 0;
}
/* A header comment is deliberately used for interpreter options: existing
 * script registries and the ordinary RustyScript grammar remain unchanged.
 * Accepted before the first executable line:
 *     // rustyscript: while_limit=5000
 *     # rustyscript: while_limit=5000
 */
#define RRS_WHILE_DEFAULT 1000u
#define RRS_WHILE_MAX 1000000u
static bool script_while_limit(const char *source, unsigned *limit, char *error, size_t cap) {
   *limit = RRS_WHILE_DEFAULT;
   bool seen = false;
   bool block_comment = false;
   const char *p = source;
   unsigned line = 0;
   while (*p) {
      const char *end = strchr(p, '\n');
      if (!end) {
         end = p + strlen(p);
      }
      line++;
      const char *start = p;
      while (start < end && (*start == ' ' || *start == '\t' || *start == '\r')) {
         start++;
      }
      if (block_comment) {
         const char *close = NULL;
         for (const char *q = start; q + 1 < end; q++) {
            if (q[0] == '*' && q[1] == '/') {
               close = q + 2;
               break;
            }
         }
         if (!close) {
            goto next_line;
         }
         block_comment = false;
         start = close;
         while (start < end && (*start == ' ' || *start == '\t')) {
            start++;
         }
      }
      if (start == end) {
         goto next_line;
      }
      if (end - start >= 2 && start[0] == '/' && start[1] == '*') {
         block_comment = true;
         goto next_line;
      }
      const char *comment = NULL;
      if (end - start >= 2 && start[0] == '/' && start[1] == '/') {
         comment = start + 2;
      } else if (*start == '#') {
         comment = start + 1;
      } else {
         break;
      } /* An option after actual script code has no effect. */
      while (comment < end && (*comment == ' ' || *comment == '\t')) {
         comment++;
      }
      const char *tag = "rustyscript:";
      size_t taglen = strlen(tag);
      if ((size_t)(end - comment) < taglen || strncmp(comment, tag, taglen)) {
         goto next_line;
      }
      comment += taglen;
      while (comment < end && (*comment == ' ' || *comment == '\t')) {
         comment++;
      }
      const char *key = "while_limit";
      size_t keylen = strlen(key);
      if ((size_t)(end - comment) < keylen || strncmp(comment, key, keylen)) {
         snprintf(error, cap, "line %u: unknown rustyscript directive", line);
         return false;
      }
      comment += keylen;
      while (comment < end && (*comment == ' ' || *comment == '\t')) {
         comment++;
      }
      if (comment == end || *comment != '=') {
         snprintf(error, cap, "line %u: expected while_limit=NUMBER", line);
         return false;
      }
      comment++;
      while (comment < end && (*comment == ' ' || *comment == '\t')) {
         comment++;
      }
      unsigned value = 0;
      const char *number = comment;
      while (comment < end && *comment >= '0' && *comment <= '9') {
         unsigned digit = (unsigned)(*comment - '0');
         if (value > RRS_WHILE_MAX / 10u || (value == RRS_WHILE_MAX / 10u && digit > RRS_WHILE_MAX % 10u)) {
            snprintf(error, cap, "line %u: while_limit must be 1..1000000", line);
            return false;
         }
         value = value * 10u + digit;
         comment++;
      }
      while (comment < end && (*comment == ' ' || *comment == '\t' || *comment == '\r')) {
         comment++;
      }
      if (comment == number || comment != end || value == 0 || seen) {
         snprintf(error, cap, "line %u: invalid or duplicate while_limit (expected 1..1000000)", line);
         return false;
      }
      *limit = value;
      seen = true;
   next_line:
      p = *end ? end + 1 : end;
   }
   return true;
}
bool rrs_vm_load(rrs_vm_t *vm, const char *source) {
   if (!vm) {
      return false;
   }
   vm->error[0] = 0;
   if (!source) {
      snprintf(vm->error, sizeof(vm->error), "null source");
      return false;
   }
   unsigned while_limit = RRS_WHILE_DEFAULT;
   if (!script_while_limit(source, &while_limit, vm->error, sizeof(vm->error))) {
      return false;
   }
   rrs_vm_t candidate = {.loading_source = source};
   rrscript_error_t err;
   if (rrscript_parse_registrations(source, collect, &candidate, &err)) {
      free_bindings(candidate.bindings, candidate.count);
      free_functions(candidate.functions, candidate.function_count);
      snprintf(vm->error, sizeof(vm->error), "line %u:%u: %.150s", err.line, err.column, err.message);
      return false;
   }
   free_bindings(vm->bindings, vm->count);
   free_functions(vm->functions, vm->function_count);
   vm->bindings = candidate.bindings;
   vm->count = candidate.count;
   vm->functions = candidate.functions;
   vm->function_count = candidate.function_count;
   vm->while_limit = while_limit;
   return true;
}
size_t rrs_vm_binding_count(const rrs_vm_t *vm) {
   return vm ? vm->count : 0;
}
const rrscript_binding_t *rrs_vm_binding(const rrs_vm_t *vm, size_t i) {
   return vm && i < vm->count ? &vm->bindings[i].info : NULL;
}
const char *rrs_vm_binding_description(const rrs_vm_t *vm, size_t i) {
   if (!vm || i >= vm->count || vm->bindings[i].info.kind != RRSCRIPT_COMMAND) {
      return NULL;
   }
   return vm->bindings[i].description;
}
static void release_cell(value_cell_t *c) {
   if (!c) {
      return;
   }
   if (c->vm && c->vm->reference_bindings) {
      c->vm->reference_bindings--;
   }
   if (--c->owners == 0) {
      if (c->vm && c->vm->live_cells) {
         value_cell_t **link = &c->vm->cells;
         while (*link && *link != c) {
            link = &(*link)->next;
         }
         if (*link) {
            *link = c->next;
         }
         c->vm->live_cells--;
         c->vm->cell_releases++;
      }
      rrs_value_free(c->value);
      free(c);
   }
}
static value_cell_t *new_cell(rrs_vm_t *vm, const rrs_value_t *value) {
   value_cell_t *c = calloc(1, sizeof(*c));
   if (!c) {
      return NULL;
   }
   c->value = rrs_value_copy(value);
   if (!c->value) {
      free(c);
      return NULL;
   }
   c->owners = 1;
   c->vm = vm;
   c->next = vm->cells;
   vm->cells = c;
   vm->live_cells++;
   vm->cell_allocations++;
   vm->reference_bindings++;
   if (vm->live_cells > vm->peak_cells) {
      vm->peak_cells = vm->live_cells;
   }
   update_peak_bytes(vm);
   return c;
}
static void free_vars(variable_t *v) {
   while (v) {
      variable_t *next = v->next;
      free(v->name);
      release_cell(v->cell);
      free(v);
      v = next;
   }
}
static variable_t *find_var(eval_t *e, const char *name) {
   for (variable_t *v = e->vars; v; v = v->next) {
      if (!strcmp(v->name, name)) {
         return v;
      }
   }
   return NULL;
}
static bool set_var(eval_t *e, const char *name, const rrs_value_t *value, bool declare) {
   variable_t *v = find_var(e, name);
   if (declare && v) {
      rrs_vm_raise(e->vm, "duplicate declaration");
      return false;
   }
   if (!v && !declare) {
      rrs_vm_raise(e->vm, "assignment to undeclared variable");
      return false;
   }
   if (v && v->read_only) {
      rrs_vm_raise(e->vm, "assignment to const variable");
      return false;
   }
   rrs_value_t *copy = rrs_value_copy(value);
   if (!copy) {
      return false;
   }
   if (!v) {
      v = calloc(1, sizeof(*v));
      if (!v) {
         rrs_value_free(copy);
         return false;
      }
      v->name = strdup(name);
      v->cell = new_cell(e->vm, value);
      if (!v->name || !v->cell) {
         free(v->name);
         release_cell(v->cell);
         free(v);
         rrs_value_free(copy);
         return false;
      }
      v->next = e->vars;
      e->vars = v;
   }
   rrs_value_free(v->cell->value);
   v->cell->value = copy;
   update_peak_bytes(e->vm);
   return true;
}
static bool bind_var(eval_t *e, const char *name, const char *target, bool declare, bool read_only) {
   variable_t *src = find_var(e, target), *dst = find_var(e, name);
   if (!src) {
      rrs_vm_raise(e->vm, "reference requires an existing variable");
      return false;
   }
   if (src->read_only && !read_only) {
      rrs_vm_raise(e->vm, "cannot bind mutable reference to const");
      return false;
   }
   if (declare && dst) {
      rrs_vm_raise(e->vm, "duplicate declaration");
      return false;
   }
   if (!declare && !dst) {
      rrs_vm_raise(e->vm, "reference assignment to undeclared variable");
      return false;
   }
   if (dst && dst->read_only) {
      rrs_vm_raise(e->vm, "cannot rebind const");
      return false;
   }
   if (!dst) {
      dst = calloc(1, sizeof(*dst));
      if (!dst) {
         return false;
      }
      dst->name = strdup(name);
      if (!dst->name) {
         free(dst);
         return false;
      }
      dst->next = e->vars;
      e->vars = dst;
   }
   src->cell->owners++;
   e->vm->reference_bindings++;
   release_cell(dst->cell);
   dst->cell = src->cell;
   dst->read_only = read_only;
   return true;
}
static char ep(eval_t *e) {
   return e->text[e->pos];
}
static char advance(eval_t *e) {
   char c = ep(e);
   if (c) {
      e->pos++;
      if (c == '\n') {
         e->line++;
      }
   }
   e->vm->active_offset = e->pos;
   e->vm->active_line = e->line;
   return c;
}
static void ws(eval_t *e) {
   for (;;) {
      while (isspace((unsigned char)ep(e)) || (!e->property_separators && ep(e) == ';')) {
         advance(e);
      }
      if (ep(e) == '#' || (ep(e) == '/' && e->text[e->pos + 1] == '/')) {
         while (ep(e) && ep(e) != '\n') {
            advance(e);
         }
      } else if (ep(e) == '/' && e->text[e->pos + 1] == '*') {
         advance(e);
         advance(e);
         while (ep(e) && !(ep(e) == '*' && e->text[e->pos + 1] == '/')) {
            advance(e);
         }
         if (ep(e)) {
            advance(e);
            advance(e);
         }
      } else {
         break;
      }
   }
}
static bool match(eval_t *e, char ch) {
   ws(e);
   if (ep(e) == ch) {
      advance(e);
      return true;
   }
   return false;
}
static bool keyword(eval_t *e, const char *name) {
   ws(e);
   size_t n = strlen(name);
   if (strncmp(e->text + e->pos, name, n)) {
      return false;
   }
   char c = e->text[e->pos + n];
   if (isalnum((unsigned char)c) || c == '_') {
      return false;
   }
   for (size_t i = 0; i < n; i++) {
      advance(e);
   }
   return true;
}
static bool ident(eval_t *e, char *buf, size_t cap) {
   ws(e);
   if (!(isalpha((unsigned char)ep(e)) || ep(e) == '_')) {
      return false;
   }
   size_t i = 0;
   while (isalnum((unsigned char)ep(e)) || ep(e) == '_') {
      if (i + 1 >= cap) {
         rrs_vm_raise(e->vm, "identifier too long");
         return false;
      }
      buf[i++] = advance(e);
   }
   buf[i] = 0;
   return true;
}
static rrs_value_t *expression(eval_t *e);
static rrs_value_t *typed_dictionary(eval_t *e);
static bool property_block(eval_t *e, rrs_value_t *target, unsigned depth, bool literal);
static void debug_call(rrs_vm_t *vm, const char *name, unsigned line, unsigned depth);
/* A prior arm of an if/elsif chain already ran: consume later
 * conditions without evaluating expressions or triggering side effects. */
static bool skip_if_condition(eval_t *e) {
   unsigned depth = 1;
   char quote = 0;
   while (ep(e)) {
      char c = advance(e);
      if (quote) {
         if (c == '\\' && ep(e)) {
            advance(e);
         } else if (c == quote) {
            quote = 0;
         }
      } else if (c == '"' || c == '\'') {
         quote = c;
      } else if (c == '#' || (c == '/' && ep(e) == '/')) {
         while (ep(e) && ep(e) != '\n') {
            advance(e);
         }
      } else if (c == '/' && ep(e) == '*') {
         advance(e);
         while (ep(e) && !(ep(e) == '*' && e->text[e->pos + 1] == '/')) {
            advance(e);
         }
         if (!ep(e)) {
            break;
         }
         advance(e);
         advance(e);
      } else if (c == '(') {
         depth++;
      } else if (c == ')' && !--depth) {
         return true;
      }
   }
   rrs_vm_raise(e->vm, "unclosed if condition");
   return false;
}
static bool statements(eval_t *e, bool stop_on_brace);
static rrs_value_t *call_script(eval_t *caller, function_def_t *fn, int argc, const rrs_value_t *const args[], variable_t *origins[]) {
   if (caller->vm->call_depth >= 64) {
      rrs_vm_raise(caller->vm, "maximum function call depth exceeded");
      return NULL;
   }
   eval_t signature = {.text = fn->signature, .line = fn->line, .vm = caller->vm};
   eval_t execution = {.text = fn->body, .line = fn->line, .vm = caller->vm, .in_function = true};
   int index = 0;
   ws(&signature);
   while (ep(&signature)) {
      bool read_only = keyword(&signature, "const");
      char type[64], name[192];
      if (!ident(&signature, type, sizeof(type))) {
         rrs_vm_raise(caller->vm, "expected parameter type");
         break;
      }
      ws(&signature);
      if (!strcmp(type, "void") && index == 0 && !ep(&signature)) {
         break;
      }
      if (strcmp(type, "int") && strcmp(type, "float") && strcmp(type, "bool") && strcmp(type, "char") && strcmp(type, "dict") && strcmp(type, "string") && strcmp(type, "widget") && strcmp(type, "auto")) {
         rrs_vm_raise(caller->vm, "unknown parameter type");
         break;
      }
      for (int dim = 0; dim < 2 && match(&signature, '['); dim++) {
         if (!match(&signature, ']')) {
            rrs_vm_raise(caller->vm, "invalid array parameter");
            break;
         }
      }
      if (caller->vm->error[0]) {
         break;
      }
      if (!ident(&signature, name, sizeof(name))) {
         rrs_vm_raise(caller->vm, "expected parameter name");
         break;
      }
      for (int dim = 0; dim < 2 && match(&signature, '['); dim++) {
         if (!match(&signature, ']')) {
            rrs_vm_raise(caller->vm, "invalid array parameter");
            break;
         }
      }
      if (caller->vm->error[0]) {
         break;
      }
      if (index >= argc) {
         rrs_vm_raise(caller->vm, "too few function arguments");
         break;
      }
      variable_t *arg = calloc(1, sizeof(*arg));
      if (!arg) {
         rrs_vm_raise(caller->vm, "parameter allocation failed");
         break;
      }
      arg->name = strdup(name);
      arg->read_only = read_only;
      if (origins[index]) {
         if (origins[index]->read_only && !read_only) {
            free(arg->name);
            free(arg);
            rrs_vm_raise(caller->vm, "cannot pass const variable to mutable parameter");
            break;
         }
         arg->cell = origins[index]->cell;
         arg->cell->owners++;
         caller->vm->reference_bindings++;
      } else {
         arg->cell = new_cell(caller->vm, args[index]);
      }
      if (!arg->name || !arg->cell) {
         free(arg->name);
         release_cell(arg->cell);
         free(arg);
         rrs_vm_raise(caller->vm, "parameter allocation failed");
         break;
      }
      for (variable_t *v = execution.vars; v; v = v->next) {
         if (!strcmp(v->name, name)) {
            rrs_vm_raise(caller->vm, "duplicate parameter");
            break;
         }
      }
      if (caller->vm->error[0]) {
         free(arg->name);
         release_cell(arg->cell);
         free(arg);
         break;
      }
      arg->next = execution.vars;
      execution.vars = arg;
      index++;
      if (!match(&signature, ',')) {
         ws(&signature);
         if (ep(&signature)) {
            rrs_vm_raise(caller->vm, "expected comma in parameters");
         }
         break;
      }
   }
   if (!caller->vm->error[0] && index != argc) {
      rrs_vm_raise(caller->vm, "wrong function argument count");
   }
   const char *old_body = caller->vm->active_body;
   size_t old_offset = caller->vm->active_offset;
   unsigned old_line = caller->vm->active_line;
   if (!caller->vm->error[0]) {
      caller->vm->call_depth++;
      debug_call(caller->vm, fn->name, fn->line, caller->vm->call_depth);
      caller->vm->active_body = execution.text;
      caller->vm->active_offset = 0;
      caller->vm->active_line = execution.line;
      statements(&execution, false);
      caller->vm->call_depth--;
      if (!caller->vm->error[0] && !strcmp(fn->return_type, "void") && execution.return_value && execution.return_value->type != RRS_NULL) {
         rrs_vm_raise(caller->vm, "void function returned a value");
      }
      if (!caller->vm->error[0] && strcmp(fn->return_type, "void") && !execution.returning) {
         rrs_vm_raise(caller->vm, "function missing return");
      }
   }
   caller->vm->active_body = old_body;
   caller->vm->active_offset = old_offset;
   caller->vm->active_line = old_line;
   free_vars(execution.vars);
   if (caller->vm->error[0]) {
      rrs_value_free(execution.return_value);
      return NULL;
   }
   return execution.return_value ? execution.return_value : rrs_null();
}
static bool memory_field(rrs_value_t *d, const char *name, size_t number) {
   rrs_value_t *v = rrs_integer((int64_t)number);
   if (!v) {
      return false;
   }
   bool ok = rrs_dict_put(d, name, v);
   rrs_value_free(v);
   return ok;
}
static rrs_value_t *memory_value(rrs_vm_t *vm) {
   rrs_value_t *d = rrs_dictionary(), *gc = rrs_dictionary();
   if (!d || !gc) {
      rrs_value_free(d);
      rrs_value_free(gc);
      return NULL;
   }
   bool ok = memory_field(d, "used", managed_bytes(vm)) && memory_field(d, "peak", vm->peak_bytes) && memory_field(d, "objects", vm->live_cells) &&
             memory_field(d, "live_cells", vm->live_cells) && memory_field(d, "peak_cells", vm->peak_cells) &&
             memory_field(d, "allocations", vm->cell_allocations) && memory_field(d, "releases", vm->cell_releases) &&
             memory_field(d, "references", vm->reference_bindings) && memory_field(gc, "collections", 0) && memory_field(gc, "requests", vm->gc_collections) &&
             memory_field(gc, "reclaimed", vm->cell_releases);
   if (ok) {
      ok = rrs_dict_put(d, "gc", gc);
   }
   rrs_value_free(gc);
   if (!ok) {
      rrs_value_free(d);
      return NULL;
   }
   return d;
}
static rrs_value_t *primary(eval_t *e) {
   ws(e);
   if (keyword(e, "dict")) {
      return typed_dictionary(e);
   }
   if (match(e, '(')) {
      rrs_value_t *v = expression(e);
      if (!match(e, ')')) {
         rrs_vm_raise(e->vm, "expected )");
      }
      return v;
   }
   if (ep(e) == '"') {
      advance(e);
      size_t capacity = 32, n = 0;
      char *str = malloc(capacity);
      if (!str) {
         return NULL;
      }
      while (ep(e) && ep(e) != '"') {
         char c = advance(e);
         if (c == '\\') {
            c = advance(e);
            if (!c) {
               rrs_vm_raise(e->vm, "unterminated escape");
               break;
            }
            if (c == 'n') {
               c = '\n';
            } else if (c == 't') {
               c = '\t';
            }
         }
         if (n + 2 > capacity) {
            capacity *= 2;
            char *newstr = realloc(str, capacity);
            if (!newstr) {
               free(str);
               return NULL;
            }
            str = newstr;
         }
         str[n++] = c;
      }
      if (!match(e, '"')) {
         rrs_vm_raise(e->vm, "unterminated string");
      }
      str[n] = 0;
      rrs_value_t *v = rrs_string(str);
      free(str);
      return v;
   }
   if (ep(e) == '\'') {
      advance(e);
      char c = advance(e);
      if (!c || !match(e, '\'')) {
         rrs_vm_raise(e->vm, "invalid character");
         return NULL;
      }
      char text[2] = {c, 0};
      return rrs_string(text);
   }
   if (isdigit((unsigned char)ep(e))) {
      const char *start = e->text + e->pos;
      char *end = NULL;
      errno = 0;
      int64_t integer = strtoll(start, &end, 0);
      bool floating = false;
      if (*end == '.' || *end == 'e' || *end == 'E') {
         floating = true;
      }
      if (floating) {
         double d = strtod(start, &end);
         while (e->text + e->pos < end) {
            advance(e);
         }
         return rrs_floating(d);
      }
      while (e->text + e->pos < end) {
         advance(e);
      }
      if (errno == ERANGE) {
         rrs_vm_raise(e->vm, "integer literal out of range");
      }
      return rrs_integer(integer);
   }
   if (match(e, '[')) {
      rrs_value_t *array = rrs_array();
      if (!array) {
         return NULL;
      }
      while (!match(e, ']')) {
         if (rrs_array_length(array) >= 256) {
            rrs_vm_raise(e->vm, "array has too many entries");
            break;
         }
         rrs_value_t *item = expression(e);
         if (!item) {
            rrs_vm_raise(e->vm, "invalid array element");
            break;
         }
         bool ok = rrs_array_append(array, item);
         rrs_value_free(item);
         if (!ok) {
            rrs_vm_raise(e->vm, "array allocation failed");
            break;
         }
         if (match(e, ']')) {
            return array;
         }
         if (!match(e, ',')) {
            rrs_vm_raise(e->vm, "expected , or ]");
            break;
         }
      }
      if (!e->vm->error[0]) {
         return array;
      }
      rrs_value_free(array);
      return NULL;
   }
   if (match(e, '{')) {
      rrs_value_t *d = rrs_dictionary();
      if (!d) {
         return NULL;
      }
      while (!match(e, '}')) {
         char key[128];
         ws(e);
         if (ep(e) == '"') {
            rrs_value_t *k = primary(e);
            const char *p = rrs_value_string(k);
            if (!p || strlen(p) >= sizeof(key)) {
               rrs_value_free(k);
               rrs_vm_raise(e->vm, "invalid dictionary key");
               break;
            }
            strcpy(key, p);
            rrs_value_free(k);
         } else if (!ident(e, key, sizeof(key))) {
            rrs_vm_raise(e->vm, "expected dictionary key");
            break;
         }
         if (!match(e, ':')) {
            rrs_vm_raise(e->vm, "expected :");
            break;
         }
         rrs_value_t *v = expression(e);
         if (!v) {
            rrs_vm_raise(e->vm, "invalid dictionary value");
            break;
         }
         bool ok = rrs_dict_put(d, key, v);
         rrs_value_free(v);
         if (!ok) {
            rrs_vm_raise(e->vm, "dictionary insertion failed");
            break;
         }
         if (match(e, '}')) {
            return d;
         }
         if (!match(e, ',')) {
            rrs_vm_raise(e->vm, "expected , or }");
            break;
         }
      }
      if (!e->vm->error[0]) {
         return d;
      }
      rrs_value_free(d);
      return NULL;
   }
   if (keyword(e, "true")) {
      return rrs_boolean(true);
   }
   if (keyword(e, "false")) {
      return rrs_boolean(false);
   }
   if (keyword(e, "null") || keyword(e, "NULL") || keyword(e, "nul") || keyword(e, "NUL")) {
      return rrs_null();
   }
   char name[192];
   if (!ident(e, name, sizeof(name))) {
      rrs_vm_raise(e->vm, "expected expression");
      return NULL;
   }
   while (match(e, '.')) {
      size_t len = strlen(name);
      if (len + 1 >= sizeof(name)) {
         rrs_vm_raise(e->vm, "name too long");
         return NULL;
      }
      name[len] = '.';
      name[len + 1] = 0;
      if (!ident(e, name + len + 1, sizeof(name) - len - 1)) {
         rrs_vm_raise(e->vm, "expected name after .");
         return NULL;
      }
   }
   if (match(e, '(')) {
      const rrs_value_t *args[16] = {0};
      variable_t *origins[16] = {0};
      int argc = 0;
      /* widget.show(), widget.hide(), widget.pack(child,options), etc.
       * Are rewritten to the same frontend-neutral natives used by ui.*. */
      char *dot = strrchr(name, '.');
      if (dot) {
         char receiver_name[192];
         size_t prefix_len = (size_t)(dot - name);
         if (prefix_len < sizeof(receiver_name)) {
            memcpy(receiver_name, name, prefix_len);
            receiver_name[prefix_len] = 0;
            variable_t *receiver = find_var(e, receiver_name);
            const char *method = dot + 1;
            if (receiver && rrs_value_type(receiver->cell->value) == RRS_WIDGET) {
               const char *native = !strcmp(method, "show") ? "ui.show" :
                                    !strcmp(method, "hide") ? "ui.hide" :
                                    !strcmp(method, "destroy") ? "ui.destroy" :
                                    !strcmp(method, "set") ? "ui.set" :
                                    !strcmp(method, "val") ? "ui.val" :
                                    !strcmp(method, "pack") ? "ui.pack" : NULL;
               if (!native) {
                  rrs_vm_raise(e->vm, "unknown widget method");
                  return NULL;
               }
               args[argc++] = rrs_value_copy(receiver->cell->value);
               snprintf(name, sizeof(name), "%s", native);
            }
         }
      }
      while (!match(e, ')')) {
         if (argc >= 16) {
            rrs_vm_raise(e->vm, "too many arguments");
            break;
         }
         eval_t probe = *e;
         char source_name[192];
         if (ident(&probe, source_name, sizeof(source_name))) {
            ws(&probe);
            if (ep(&probe) == ',' || ep(&probe) == ')') {
               origins[argc] = find_var(e, source_name);
            }
         }
         args[argc] = expression(e);
         if (!args[argc]) {
            break;
         }
         argc++;
         if (match(e, ')')) {
            break;
         }
         if (!match(e, ',')) {
            rrs_vm_raise(e->vm, "expected , or )");
            break;
         }
      }
      rrs_value_t *result = NULL;
      if (!e->vm->error[0]) {
         function_def_t *fn = NULL;
         for (size_t i = 0; i < e->vm->function_count; i++) {
            if (!strcmp(e->vm->functions[i].name, name)) {
               fn = &e->vm->functions[i];
               break;
            }
         }
         if (fn) {
            result = call_script(e, fn, argc, args, origins);
         } else if (!strcmp(name, "runtime.memory") && argc == 0) {
            result = memory_value(e->vm);
         } else if (!strcmp(name, "runtime.gc.collect") && argc == 0) {
            result = rrs_integer((int64_t)rrs_vm_gc_collect(e->vm));
         } else {
            native_t *n = e->vm->native;
            while (n && strcmp(n->name, name)) {
               n = n->next;
            }
            if (!n) {
               rrs_vm_raise(e->vm, "unknown function");
            } else {
               result = n->call(e->vm, argc, args, n->user);
            }
         }
      }
      for (int i = 0; i < argc; i++) {
         rrs_value_free((rrs_value_t *)args[i]);
      }
      if (e->vm->error[0]) {
         rrs_value_free(result);
         return NULL;
      }
      return result ? result : rrs_null();
   }
   /* Reading widget.id is a stable identifier, never an exposed GUI pointer. */
   char *property_dot = strrchr(name, '.');
   if (property_dot) {
      char receiver_name[192];
      size_t n = (size_t)(property_dot - name);
      memcpy(receiver_name, name, n);
      receiver_name[n] = 0;
      variable_t *receiver = find_var(e, receiver_name);
      if (receiver && rrs_value_type(receiver->cell->value) == RRS_WIDGET) {
         const char *property = property_dot + 1;
         if (!strcmp(property, "id"))
            return rrs_string(rrs_widget_id(receiver->cell->value));
         if (!strcmp(property, "value") || !strcmp(property, "text")) {
            native_t *native = e->vm->native;
            while (native && strcmp(native->name, "ui.val")) native = native->next;
            if (!native) {
               rrs_vm_raise(e->vm, "widget value requires ui.val");
               return NULL;
            }
            const rrs_value_t *args[] = {receiver->cell->value};
            return native->call(e->vm, 1, args, native->user);
         }
      }
   }
   variable_t *v = find_var(e, name);
   if (v) {
      return rrs_value_copy(v->cell->value);
   }
   /* Dot paths traverse nested objects first, then flatten from longest prefix. */
   for (size_t len = strlen(name); len > 0; len--) {
      if (len != strlen(name) && name[len] != '.') {
         continue;
      }
      char prefix[192];
      memcpy(prefix, name, len);
      prefix[len] = 0;
      variable_t *root = find_var(e, prefix);
      if (!root) {
         continue;
      }
      const rrs_value_t *value = root->cell->value;
      const char *tail = name + len;
      if (*tail == '.') {
         tail++;
      }
      while (*tail && value) {
         const rrs_value_t *exact = rrs_value_field(value, tail);
         if (exact) {
            value = exact;
            break;
         }
         const char *dot = strchr(tail, '.');
         if (!dot) {
            value = rrs_value_field(value, tail);
            break;
         }
         char key[192];
         size_t n = (size_t)(dot - tail);
         if (n >= sizeof(key)) {
            value = NULL;
            break;
         }
         memcpy(key, tail, n);
         key[n] = 0;
         value = rrs_value_field(value, key);
         tail = dot + 1;
      }
      if (value) {
         return rrs_value_copy(value);
      }
   }
   rrs_vm_raise(e->vm, "unknown variable");
   return NULL;
}
static bool numeric(const rrs_value_t *v) {
   return v && (v->type == RRS_INT || v->type == RRS_FLOAT);
}
static double number(const rrs_value_t *v) {
   return v->type == RRS_FLOAT ? v->as.real : (double)v->as.integer;
}
static rrs_value_t *binary(eval_t *e, rrs_value_t *lhs, rrs_value_t *rhs, const char *op) {
   if (!lhs || !rhs) {
      rrs_value_free(lhs);
      rrs_value_free(rhs);
      return NULL;
   }
   rrs_value_t *res = NULL;
   if (!strcmp(op, "==") || !strcmp(op, "!=")) {
      bool eq = false;
      if (lhs->type == rhs->type) {
         switch (lhs->type) {
            case RRS_NULL:
               eq = true;
               break;
            case RRS_STRING:
            case RRS_WIDGET:
               eq = !strcmp(lhs->as.string, rhs->as.string);
               break;
            case RRS_BOOL:
               eq = lhs->as.boolean == rhs->as.boolean;
               break;
            case RRS_INT:
               eq = lhs->as.integer == rhs->as.integer;
               break;
            case RRS_FLOAT:
               eq = lhs->as.real == rhs->as.real;
               break;
            case RRS_CHAR:
               eq = lhs->as.character == rhs->as.character;
               break;
            default:
               eq = lhs == rhs;
               break;
         }
      } else if ((lhs->type == RRS_WIDGET && rhs->type == RRS_STRING) ||
                 (lhs->type == RRS_STRING && rhs->type == RRS_WIDGET)) {
         eq = !strcmp(lhs->as.string, rhs->as.string);
      } else if (numeric(lhs) && numeric(rhs)) {
         eq = number(lhs) == number(rhs);
      }
      res = rrs_boolean(!strcmp(op, "==") ? eq : !eq);
   } else if (!strcmp(op, "&&") || !strcmp(op, "||")) {
      res = rrs_boolean(!strcmp(op, "&&") ? rrs_value_bool(lhs) && rrs_value_bool(rhs) : rrs_value_bool(lhs) || rrs_value_bool(rhs));
   } else if (numeric(lhs) && numeric(rhs)) {
      double a = number(lhs), b = number(rhs);
      if (!strcmp(op, "<")) {
         res = rrs_boolean(a < b);
      } else if (!strcmp(op, ">")) {
         res = rrs_boolean(a > b);
      } else if (!strcmp(op, "<=")) {
         res = rrs_boolean(a <= b);
      } else if (!strcmp(op, ">=")) {
         res = rrs_boolean(a >= b);
      } else if (!strcmp(op, "/") && b == 0) {
         rrs_vm_raise(e->vm, "division by zero");
      } else if (!strcmp(op, "+")) {
         res = lhs->type == RRS_INT && rhs->type == RRS_INT ? rrs_integer(lhs->as.integer + rhs->as.integer) : rrs_floating(a + b);
      } else if (!strcmp(op, "-")) {
         res = lhs->type == RRS_INT && rhs->type == RRS_INT ? rrs_integer(lhs->as.integer - rhs->as.integer) : rrs_floating(a - b);
      } else if (!strcmp(op, "*")) {
         res = lhs->type == RRS_INT && rhs->type == RRS_INT ? rrs_integer(lhs->as.integer * rhs->as.integer) : rrs_floating(a * b);
      } else if (!strcmp(op, "/")) {
         res = rrs_floating(a / b);
      }
   } else if (!strcmp(op, "+") && lhs->type == RRS_STRING && rhs->type == RRS_STRING) {
      size_t n = strlen(lhs->as.string), m = strlen(rhs->as.string);
      char *s = malloc(n + m + 1);
      if (s) {
         memcpy(s, lhs->as.string, n);
         memcpy(s + n, rhs->as.string, m + 1);
         res = rrs_string(s);
         free(s);
      }
   }
   if (!res && !e->vm->error[0]) {
      rrs_vm_raise(e->vm, "invalid operand types");
   }
   rrs_value_free(lhs);
   rrs_value_free(rhs);
   return res;
}
static const char *operators[] = {"||", "&&", "==", "!=", "<=", ">=", "<", ">", "+", "-", "*", "/", NULL};
static int precedence(const char *op) {
   if (!strcmp(op, "||")) {
      return 1;
   }
   if (!strcmp(op, "&&")) {
      return 2;
   }
   if (!strcmp(op, "==") || !strcmp(op, "!=")) {
      return 3;
   }
   if (!strcmp(op, "<") || !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=")) {
      return 4;
   }
   if (!strcmp(op, "+") || !strcmp(op, "-")) {
      return 5;
   }
   return 6;
}
static bool increment_assign(eval_t *e, const char *name, char sign);
static rrs_value_t *expr_prec(eval_t *e, int min) {
   ws(e);
   rrs_value_t *lhs = NULL;
   /* Expression prefix/postfix forms are valid only on named variables.
    * Prefix returns the new value; postfix returns a copy of the old one. */
   if ((ep(e) == '+' || ep(e) == '-') && e->text[e->pos + 1] == ep(e)) {
      char sign = advance(e);
      advance(e);
      char name[192];
      if (!ident(e, name, sizeof(name))) {
         rrs_vm_raise(e->vm, "increment requires variable");
         return NULL;
      }
      if (!increment_assign(e, name, sign)) {
         return NULL;
      }
      variable_t *v = find_var(e, name);
      lhs = v ? rrs_value_copy(v->cell->value) : NULL;
   }
   eval_t probe = *e;
   char variable_name[192];
   if (!lhs && ident(&probe, variable_name, sizeof(variable_name))) {
      ws(&probe);
      if ((ep(&probe) == '+' || ep(&probe) == '-') && probe.text[probe.pos + 1] == ep(&probe)) {
         variable_t *v = find_var(e, variable_name);
         if (!v || !v->cell || !v->cell->value) {
            rrs_vm_raise(e->vm, "increment requires variable");
            return NULL;
         }
         lhs = rrs_value_copy(v->cell->value);
         e->pos = probe.pos;
         e->line = probe.line;
         char sign = advance(e);
         advance(e);
         if (!increment_assign(e, variable_name, sign)) {
            rrs_value_free(lhs);
            return NULL;
         }
      }
   }
   if (!lhs && ep(e) == '!' && e->text[e->pos + 1] != '=') {
      advance(e);
      rrs_value_t *v = expr_prec(e, 7);
      if (v) {
         lhs = rrs_boolean(!rrs_value_bool(v));
         rrs_value_free(v);
      }
   } else if (!lhs && (ep(e) == '-' || ep(e) == '+') && e->text[e->pos + 1] != ep(e)) {
      /* Unary signs apply to literals as well as expressions. The old
       * digit exclusion made rackbay.control(..., -60, 12) fail to parse. */
      char sign = advance(e);
      rrs_value_t *v = expr_prec(e, 7);
      if (v && numeric(v)) {
         if (sign == '+') {
            lhs = rrs_value_copy(v);
         } else if (v->type == RRS_INT && v->as.integer != INT64_MIN) {
            lhs = rrs_integer(-v->as.integer);
         } else {
            lhs = rrs_floating(v->type == RRS_INT ? -(double)v->as.integer : -v->as.real);
         }
      } else if (v && !e->vm->error[0]) {
         rrs_vm_raise(e->vm, "unary sign requires numeric operand");
      }
      if (v) {
         rrs_value_free(v);
      }
   } else if (!lhs) {
      lhs = primary(e);
   }
   while (lhs && !e->vm->error[0]) {
      ws(e);
      const char *op = NULL;
      for (int i = 0; operators[i]; i++) {
         if (precedence(operators[i]) >= min && !strncmp(e->text + e->pos, operators[i], strlen(operators[i]))) {
            op = operators[i];
            break;
         }
      }
      if (!op) {
         break;
      }
      for (size_t i = 0; i < strlen(op); i++) {
         advance(e);
      }
      rrs_value_t *rhs = expr_prec(e, precedence(op) + 1);
      lhs = binary(e, lhs, rhs, op);
   }
   return lhs;
}
static rrs_value_t *expression(eval_t *e) {
   return expr_prec(e, 1);
}
static bool skip_block(eval_t *e) {
   ws(e);
   if (ep(e) != '{') {
      rrs_vm_raise(e->vm, "expected mandatory {");
      return false;
   }
   int depth = 0;
   char quote = 0;
   do {
      char c = advance(e);
      if (!c) {
         rrs_vm_raise(e->vm, "unclosed control block");
         return false;
      }
      if (quote) {
         if (c == '\\' && ep(e)) {
            advance(e);
         } else if (c == quote) {
            quote = 0;
         }
      } else if (c == '"' || c == '\'') {
         quote = c;
      } else if (c == '#' || (c == '/' && ep(e) == '/')) {
         while (ep(e) && ep(e) != '\n') {
            advance(e);
         }
      } else if (c == '/' && ep(e) == '*') {
         advance(e);
         while (ep(e) && !(ep(e) == '*' && e->text[e->pos + 1] == '/')) {
            advance(e);
         }
         if (!ep(e)) {
            rrs_vm_raise(e->vm, "unterminated block comment");
            return false;
         }
         advance(e);
         advance(e);
      } else if (c == '{') {
         depth++;
      } else if (c == '}') {
         depth--;
      }
   } while (depth);
   return true;
}
static bool statements(eval_t *e, bool stop_on_brace);
static bool execute_block(eval_t *e, bool run) {
   ws(e);
   if (ep(e) != '{') {
      rrs_vm_raise(e->vm, "expected mandatory {");
      return false;
   }
   if (!run) {
      return skip_block(e);
   }
   advance(e);
   bool result = statements(e, true);
   return result;
}
/* Apply to a private copy, publishing only after the entire block succeeds.
 * Expressions use ordinary lexical scope; nested blocks require dictionaries. */
static bool property_block(eval_t *e, rrs_value_t *target, unsigned depth, bool literal) {
   if (depth >= 64 || !match(e, '{')) {
      rrs_vm_raise(e->vm, "expected property block or maximum depth exceeded");
      return false;
   }
   while (!match(e, '}')) {
      char key[192];
      if (!ident(e, key, sizeof(key))) {
         rrs_vm_raise(e->vm, "expected property name");
         return false;
      }
      ws(e);
      rrs_value_t *value = NULL;
      if (literal && !strcmp(key, "dict") && (isalpha((unsigned char)ep(e)) || ep(e) == '_')) {
         if (!ident(e, key, sizeof(key))) {
            return false;
         }
         value = typed_dictionary(e);
      } else if (ep(e) == '.' && e->text[e->pos + 1] == '=') {
         advance(e);
         advance(e);
         const rrs_value_t *old = rrs_value_field(target, key);
         if (!old || old->type != RRS_DICT) {
            rrs_vm_raise(e->vm, "nested property block requires dictionary");
            return false;
         }
         value = rrs_value_copy(old);
         if (!value || !property_block(e, value, depth + 1, literal)) {
            rrs_value_free(value);
            return false;
         }
      } else {
         if ((ep(e) != '=' || e->text[e->pos + 1] == '=') && !(literal && ep(e) == ':')) {
            rrs_vm_raise(e->vm, "expected property assignment");
            return false;
         }
         advance(e);
         value = expression(e);
      }
      bool ok = value && !e->vm->error[0] && rrs_dict_put(target, key, value);
      rrs_value_free(value);
      if (!ok) {
         return false;
      }
      ws(e);
      if (ep(e) == '}') {
         continue;
      }
      if (ep(e) != ',' && ep(e) != ';') {
         rrs_vm_raise(e->vm, "expected property separator");
         return false;
      }
      advance(e);
   }
   return true;
}
static rrs_value_t *typed_dictionary(eval_t *e) {
   if (e->dictionary_depth >= 64) {
      rrs_vm_raise(e->vm, "maximum dictionary depth exceeded");
      return NULL;
   }
   rrs_value_t *d = rrs_dictionary();
   if (!d) {
      return NULL;
   }
   bool previous = e->property_separators;
   e->property_separators = true;
   e->dictionary_depth++;
   bool ok = property_block(e, d, 0, true);
   e->dictionary_depth--;
   e->property_separators = previous;
   if (!ok || e->vm->error[0]) {
      rrs_value_free(d);
      return NULL;
   }
   return d;
}
static bool update_properties(eval_t *e, const char *name) {
   variable_t *v = find_var(e, name);
   if (!v || v->read_only || v->cell->value->type != RRS_DICT) {
      rrs_vm_raise(e->vm, "property assignment requires mutable dictionary (not const)");
      return false;
   }
   rrs_value_t *copy = rrs_value_copy(v->cell->value);
   if (!copy) {
      return false;
   }
   bool previous = e->property_separators;
   e->property_separators = true;
   bool ok = property_block(e, copy, 0, false);
   e->property_separators = previous;
   if (ok && !e->vm->error[0]) {
      ok = set_var(e, name, copy, false);
   }
   rrs_value_free(copy);
   return ok;
}
/* Compound writes use the ordinary assignment path so managed aliases,
 * const bindings and memory accounting retain their existing semantics. */
static bool compound_assign(eval_t *e, const char *name, char op) {
   variable_t *v = find_var(e, name);
   if (!v || !v->cell || !v->cell->value) {
      rrs_vm_raise(e->vm, "compound assignment to undeclared variable");
      return false;
   }
   if (v->read_only) {
      rrs_vm_raise(e->vm, "assignment to const variable");
      return false;
   }
   rrs_value_t *rhs = expression(e);
   if (!rhs) {
      return false;
   }
   rrs_value_t *lhs = rrs_value_copy(v->cell->value);
   char operator_name[2] = {op, 0};
   rrs_value_t *value = binary(e, lhs, rhs, operator_name);
   if (!value) {
      return false;
   }
   bool ok = set_var(e, name, value, false);
   rrs_value_free(value);
   return ok;
}
static bool increment_assign(eval_t *e, const char *name, char sign) {
   variable_t *v = find_var(e, name);
   if (!v || !v->cell || !v->cell->value || !numeric(v->cell->value)) {
      rrs_vm_raise(e->vm, "increment requires numeric variable");
      return false;
   }
   if (v->read_only) {
      rrs_vm_raise(e->vm, "assignment to const variable");
      return false;
   }
   rrs_value_t *old = v->cell->value;
   rrs_value_t *next = NULL;
   if (old->type == RRS_INT) {
      int64_t value;
      if (__builtin_add_overflow(old->as.integer, sign == '+' ? 1 : -1, &value)) {
         rrs_vm_raise(e->vm, "integer increment overflow");
         return false;
      }
      next = rrs_integer(value);
   } else {
      next = rrs_floating(old->as.real + (sign == '+' ? 1. : -1.));
   }
   if (!next) {
      return false;
   }
   bool ok = set_var(e, name, next, false);
   rrs_value_free(next);
   return ok;
}

/* Case comparisons are deliberately strict, without numeric coercion. */
static bool switch_equal(const rrs_value_t *a, const rrs_value_t *b) {
   if (!a || !b || a->type != b->type) {
      return false;
   }
   switch (a->type) {
      case RRS_NULL: return true;
      case RRS_BOOL: return a->as.boolean == b->as.boolean;
      case RRS_INT: return a->as.integer == b->as.integer;
      case RRS_FLOAT: return a->as.real == b->as.real;
      case RRS_CHAR: return a->as.character == b->as.character;
      case RRS_STRING:
      case RRS_WIDGET: return !strcmp(a->as.string, b->as.string);
      default: return false;
   }
}
/* Skip an unselected label without evaluating its expression. */
static bool skip_case_value(eval_t *e) {
   unsigned depth = 0;
   char quote = 0;
   ws(e);
   while (ep(e)) {
      char c = ep(e);
      if (!quote && !depth && (c == ',' || c == '{')) {
         return true;
      }
      c = advance(e);
      if (quote) {
         if (c == '\\' && ep(e)) advance(e);
         else if (c == quote) quote = 0;
      } else if (c == '"' || c == '\'') {
         quote = c;
      } else if (c == '(' || c == '[') {
         depth++;
      } else if ((c == ')' || c == ']') && depth) {
         depth--;
      } else if (c == '#' || (c == '/' && ep(e) == '/')) {
         while (ep(e) && ep(e) != '\n') advance(e);
      } else if (c == '/' && ep(e) == '*') {
         advance(e);
         while (ep(e) && !(ep(e) == '*' && e->text[e->pos + 1] == '/')) advance(e);
         if (!ep(e)) break;
         advance(e);
         advance(e);
      }
   }
   rrs_vm_raise(e->vm, "unclosed case value");
   return false;
}
static bool foreach_variable(eval_t *e, const char *name) {
   rrs_value_t *initial = rrs_null();
   variable_t *v = calloc(1, sizeof(*v));
   if (!initial || !v) {
      rrs_value_free(initial);
      free(v);
      return false;
   }
   v->name = strdup(name);
   v->cell = new_cell(e->vm, initial);
   rrs_value_free(initial);
   if (!v->name || !v->cell) {
      free(v->name);
      release_cell(v->cell);
      free(v);
      return false;
   }
   v->next = e->vars;
   e->vars = v;
   return true;
}
static void loop_cleanup(eval_t *e, variable_t *saved) {
   while (e->vars != saved) {
      variable_t *v = e->vars;
      e->vars = v->next;
      v->next = NULL;
      free_vars(v);
   }
}
static bool statement(eval_t *e) {
   if (keyword(e, "break")) {
      if (!e->loop_depth && !e->switch_depth) {
         rrs_vm_raise(e->vm, "break outside while loop or switch");
         return false;
      }
      e->flow = RRS_FLOW_BREAK;
      return true;
   }
   if (keyword(e, "continue")) {
      if (!e->loop_depth) {
         rrs_vm_raise(e->vm, "continue outside while loop");
         return false;
      }
      e->flow = RRS_FLOW_CONTINUE;
      return true;
   }
   if (keyword(e, "while")) {
      /* Retain the condition's source position. Reparse it on each pass,
       * so mutations in the body affect the next iteration. */
      size_t condition_pos = e->pos;
      unsigned condition_line = e->line;
      unsigned iterations = 0;
      for (;;) {
         e->pos = condition_pos;
         e->line = condition_line;
         if (!match(e, '(')) {
            rrs_vm_raise(e->vm, "expected ( after while");
            return false;
         }
         rrs_value_t *condition = expression(e);
         if (!condition) {
            return false;
         }
         bool run = rrs_value_bool(condition);
         rrs_value_free(condition);
         if (!match(e, ')')) {
            rrs_vm_raise(e->vm, "expected ) after while condition");
            return false;
         }
         if (!run) {
            return execute_block(e, false);
         }
         unsigned limit = e->vm->while_limit ? e->vm->while_limit : RRS_WHILE_DEFAULT;
         if (++iterations > limit) {
            char message[128];
            snprintf(message, sizeof(message), "while loop exceeded %u iterations", limit);
            rrs_vm_raise(e->vm, message);
            return false;
         }
         variable_t *iteration = e->vars;
         e->loop_depth++;
         bool ok = execute_block(e, true);
         e->loop_depth--;
         /* Each pass owns its new declarations. Keep mutations of outer
          * bindings, but retire locals even on break, continue or error. */
         loop_cleanup(e, iteration);
         if (!ok) {
            return false;
         }
         if (e->returning) {
            return true;
         }
         if (e->flow == RRS_FLOW_BREAK) {
            e->flow = RRS_FLOW_NONE;
            return true;
         }
         if (e->flow == RRS_FLOW_CONTINUE) {
            e->flow = RRS_FLOW_NONE;
            continue;
         }
      }
   }

   if (keyword(e, "switch")) {
      if (!match(e, '(')) {
         rrs_vm_raise(e->vm, "expected ( after switch");
         return false;
      }
      rrs_value_t *selector = expression(e);
      if (!selector) return false;
      if (!match(e, ')') || !match(e, '{')) {
         rrs_vm_raise(e->vm, "expected ) and { after switch");
         rrs_value_free(selector);
         return false;
      }
      bool matched = false, default_seen = false, ok = true;
      e->switch_depth++;
      while (ok) {
         ws(e);
         if (match(e, '}')) break;
         bool is_case = keyword(e, "case");
         if (!is_case && !keyword(e, "default")) {
            rrs_vm_raise(e->vm, "expected case or default");
            ok = false;
            break;
         }
         if (default_seen) {
            rrs_vm_raise(e->vm, "default must be last");
            ok = false;
            break;
         }
         bool run = false;
         if (!is_case) {
            default_seen = true;
            run = !matched;
         } else {
            do {
               if (matched || run) {
                  ok = skip_case_value(e);
               } else {
                  rrs_value_t *candidate = expression(e);
                  if (!candidate) {
                     ok = false;
                  } else {
                     run = switch_equal(selector, candidate);
                     rrs_value_free(candidate);
                  }
               }
               if (!ok) break;
            } while (match(e, ','));
         }
         if (!ok || !execute_block(e, run)) {
            ok = false;
            break;
         }
         matched = matched || run;
         if (e->flow == RRS_FLOW_BREAK) {
            e->flow = RRS_FLOW_NONE;
            matched = true;
         } else if (e->flow == RRS_FLOW_CONTINUE || e->returning) {
            /* An outer loop/function owns the control transfer. */
            matched = true;
         }
      }
      e->switch_depth--;
      rrs_value_free(selector);
      return ok;
   }
   if (keyword(e, "foreach")) {
      if (!match(e, '(')) {
         rrs_vm_raise(e->vm, "expected ( after foreach");
         return false;
      }
      char first[192], second[192] = "";
      if (!ident(e, first, sizeof(first))) {
         rrs_vm_raise(e->vm, "expected foreach variable");
         return false;
      }
      if (match(e, ',')) {
         if (!ident(e, second, sizeof(second)) || !strcmp(first, second)) {
            rrs_vm_raise(e->vm, "expected distinct foreach value variable");
            return false;
         }
      }
      if (!keyword(e, "in")) {
         rrs_vm_raise(e->vm, "expected in");
         return false;
      }
      rrs_value_t *collection = expression(e);
      if (!collection) return false;
      if (!match(e, ')')) {
         rrs_vm_raise(e->vm, "expected ) after foreach");
         rrs_value_free(collection);
         return false;
      }
      if ((collection->type != RRS_ARRAY && collection->type != RRS_DICT) ||
          (second[0] && collection->type != RRS_DICT)) {
         rrs_vm_raise(e->vm, "foreach requires array or dictionary; two variables require dictionary");
         rrs_value_free(collection);
         return false;
      }
      /* Copy keys AND values before entering the body. */
      rrs_value_t *snapshot = rrs_value_copy(collection);
      rrs_value_free(collection);
      if (!snapshot) return false;
      size_t body_pos = e->pos;
      unsigned body_line = e->line;
      if (!execute_block(e, false)) {
         rrs_value_free(snapshot);
         return false;
      }
      size_t after_pos = e->pos;
      unsigned after_line = e->line;
      variable_t *saved = e->vars;
      bool ok = foreach_variable(e, first);
      if (ok && second[0]) ok = foreach_variable(e, second);
      unsigned count = 0, limit = e->vm->while_limit ? e->vm->while_limit : RRS_WHILE_DEFAULT;
      for (array_item_t *item = snapshot->type == RRS_ARRAY ? snapshot->as.array.head : NULL;
           ok && item; item = item->next) {
         if (++count > limit) {
            rrs_vm_raise(e->vm, "foreach iteration limit exceeded");
            ok = false;
            break;
         }
         ok = set_var(e, first, item->value, false);
         e->pos = body_pos;
         e->line = body_line;
         if (ok) {
            variable_t *iteration = e->vars;
            e->loop_depth++;
            ok = execute_block(e, true);
            e->loop_depth--;
            loop_cleanup(e, iteration);
         }
         if (e->returning) break;
         if (e->flow == RRS_FLOW_BREAK) {
            e->flow = RRS_FLOW_NONE;
            break;
         }
         if (e->flow == RRS_FLOW_CONTINUE) e->flow = RRS_FLOW_NONE;
      }
      for (field_t *f = snapshot->type == RRS_DICT ? snapshot->as.fields : NULL;
           ok && f && !e->returning; f = f->next) {
         if (++count > limit) {
            rrs_vm_raise(e->vm, "foreach iteration limit exceeded");
            ok = false;
            break;
         }
         rrs_value_t *key = rrs_string(f->name);
         ok = key && set_var(e, first, key, false);
         rrs_value_free(key);
         if (ok && second[0]) ok = set_var(e, second, f->value, false);
         e->pos = body_pos;
         e->line = body_line;
         if (ok) {
            variable_t *iteration = e->vars;
            e->loop_depth++;
            ok = execute_block(e, true);
            e->loop_depth--;
            loop_cleanup(e, iteration);
         }
         if (e->returning) break;
         if (e->flow == RRS_FLOW_BREAK) {
            e->flow = RRS_FLOW_NONE;
            break;
         }
         if (e->flow == RRS_FLOW_CONTINUE) e->flow = RRS_FLOW_NONE;
      }
      loop_cleanup(e, saved);
      rrs_value_free(snapshot);
      e->pos = after_pos;
      e->line = after_line;
      return ok;
   }
   if (keyword(e, "if")) {
      bool taken = false;
      for (;;) {
         if (!match(e, '(')) {
            rrs_vm_raise(e->vm, "expected ( after if/elsif");
            return false;
         }
         bool run = false;
         if (taken) {
            if (!skip_if_condition(e)) {
               return false;
            }
         } else {
            rrs_value_t *condition = expression(e);
            if (!condition) {
               return false;
            }
            run = rrs_value_bool(condition);
            rrs_value_free(condition);
            if (!match(e, ')')) {
               rrs_vm_raise(e->vm, "expected ) after if/elsif condition");
               return false;
            }
         }
         if (!execute_block(e, run)) {
            return false;
         }
         taken = taken || run;
         /* Both spellings require a braced block after the condition. */
         if (keyword(e, "elsif")) {
            continue;
         }
         if (keyword(e, "else")) {
            if (keyword(e, "if")) {
               continue;
            }
            return execute_block(e, !taken);
         }
         return true;
      }
   }
   if (keyword(e, "return")) {
      ws(e);
      if (!e->in_function) {
         if (ep(e) && ep(e) != '}' && ep(e) != ';') {
            rrs_vm_raise(e->vm, "handler cannot return a value");
            return false;
         }
         e->returning = true;
         return true;
      }
      if (ep(e) == '}') {
         e->return_value = rrs_null();
      } else {
         e->return_value = expression(e);
      }
      if (!e->return_value) {
         return false;
      }
      e->returning = true;
      return true;
   }
   bool read_only = keyword(e, "const");
   bool declaration = false;
   if (keyword(e, "int") || keyword(e, "float") || keyword(e, "bool") || keyword(e, "char") || keyword(e, "dict") || keyword(e, "string") || keyword(e, "widget") || keyword(e, "auto")) {
      declaration = true;
   }
   if (read_only && !declaration) {
      rrs_vm_raise(e->vm, "const requires a type");
      return false;
   }
   if (declaration) {
      for (int i = 0; i < 2 && match(e, '['); i++) {
         if (!match(e, ']')) {
            rrs_vm_raise(e->vm, "expected ]");
            return false;
         }
      }
   }
   /* Prefix ++/-- are accepted as standalone mutation statements. */
   ws(e);
   char prefix = 0;
   if (!declaration && (ep(e) == '+' || ep(e) == '-') && e->text[e->pos + 1] == ep(e)) {
      prefix = advance(e);
      advance(e);
   }
   char name[192];
   if (!ident(e, name, sizeof(name))) {
      rrs_vm_raise(e->vm, "expected statement");
      return false;
   }
   if (prefix) {
      return increment_assign(e, name, prefix);
   }
   if (declaration) {
      for (int i = 0; i < 2 && match(e, '['); i++) {
         if (!match(e, ']')) {
            rrs_vm_raise(e->vm, "expected ]");
            return false;
         }
      }
   }
   ws(e);
   /* Property writes on widget handles route to frontend natives. */
   if (!declaration && ep(e) == '.') {
      eval_t peek = *e;
      advance(&peek);
      char property[64];
      if (ident(&peek, property, sizeof(property))) {
         ws(&peek);
         if (ep(&peek) == '=' && peek.text[peek.pos + 1] != '=') {
            variable_t *receiver = find_var(e, name);
            if (receiver && rrs_value_type(receiver->cell->value) == RRS_WIDGET) {
               e->pos = peek.pos;
               e->line = peek.line;
               advance(e);
               rrs_value_t *value = expression(e);
               if (!value) return false;
               const char *native_name = (!strcmp(property, "text") ||
                   !strcmp(property, "value")) ? "ui.set" : NULL;
               if (!native_name) {
                  rrs_value_free(value);
                  rrs_vm_raise(e->vm, "unsupported widget property");
                  return false;
               }
               native_t *native = e->vm->native;
               while (native && strcmp(native->name, native_name)) native = native->next;
               if (!native) {
                  rrs_value_free(value);
                  rrs_vm_raise(e->vm, "widget property requires ui.set");
                  return false;
               }
               const rrs_value_t *args[] = {receiver->cell->value, value};
               rrs_value_t *result = native->call(e->vm, 2, args, native->user);
               rrs_value_free(result);
               rrs_value_free(value);
               return !e->vm->error[0];
            }
         }
      }
   }
   if (!declaration && ((ep(e) == '+' && e->text[e->pos + 1] == '+') || (ep(e) == '-' && e->text[e->pos + 1] == '-'))) {
      char sign = advance(e);
      advance(e);
      return increment_assign(e, name, sign);
   }
   if (!declaration && (ep(e) == '+' || ep(e) == '-' || ep(e) == '*' || ep(e) == '/') && e->text[e->pos + 1] == '=') {
      char op = advance(e);
      advance(e);
      return compound_assign(e, name, op);
   }
   if (!declaration && ep(e) == '.' && e->text[e->pos + 1] == '=') {
      advance(e);
      advance(e);
      return update_properties(e, name);
   }
   if (ep(e) == ':' && e->text[e->pos + 1] == '=') {
      advance(e);
      advance(e);
      char target[192];
      if (!ident(e, target, sizeof(target))) {
         rrs_vm_raise(e->vm, "reference requires a variable");
         return false;
      }
      return bind_var(e, name, target, declaration, read_only);
   }
   if (ep(e) == '=' && e->text[e->pos + 1] != '=') {
      advance(e);
      rrs_value_t *value = expression(e);
      if (!value) {
         return false;
      }
      bool ok = set_var(e, name, value, declaration);
      if (ok && read_only) {
         find_var(e, name)->read_only = true;
      }
      rrs_value_free(value);
      return ok;
   }
   if (declaration) {
      if (read_only) {
         rrs_vm_raise(e->vm, "const requires an initializer");
         return false;
      }
      rrs_value_t *v = rrs_null();
      bool ok = set_var(e, name, v, true);
      rrs_value_free(v);
      return ok;
   }
   /* Function call: rewind and parse full expression */
   e->pos -= strlen(name);
   rrs_value_t *result = expression(e);
   if (!result) {
      return false;
   }
   rrs_value_free(result);
   return true;
}
/* Skip the unexecuted remainder of a block after return/break/continue.
 * Respect nested braces, quoted strings, and comments. */
static bool skip_block_tail(eval_t *e) {
   unsigned nesting = 0;
   char quote = 0;
   while (ep(e)) {
      char ch = advance(e);
      if (quote) {
         if (ch == '\\' && ep(e)) {
            advance(e);
         } else if (ch == quote) {
            quote = 0;
         }
         continue;
      }
      if (ch == '"' || ch == '\'') {
         quote = ch;
         continue;
      }
      if (ch == '/' && ep(e) == '/') {
         while (ep(e) && ep(e) != '\n') {
            advance(e);
         }
         continue;
      }
      if (ch == '#') {
         while (ep(e) && ep(e) != '\n') {
            advance(e);
         }
         continue;
      }
      if (ch == '/' && ep(e) == '*') {
         advance(e);
         while (ep(e) && !(ep(e) == '*' && e->text[e->pos + 1] == '/')) {
            advance(e);
         }
         if (!ep(e)) {
            break;
         }
         advance(e);
         advance(e);
         continue;
      }
      if (ch == '{') {
         nesting++;
      } else if (ch == '}') {
         if (!nesting) {
            return true;
         }
         nesting--;
      }
   }
   rrs_vm_raise(e->vm, "missing }");
   return false;
}
/* Tracing records function/handler calls, never statements or parameter values.
 * Fixed ring: no allocations on the enabled hot path, oldest calls are evicted. */
void rrs_vm_debug_trace_enable(rrs_vm_t *vm, bool enabled) {
   if (vm) {
      vm->debug_trace_enabled = enabled;
   }
}
bool rrs_vm_debug_breakpoint(rrs_vm_t *vm, unsigned line, bool enabled) {
   if (!vm || !line) {
      return false;
   }
   size_t i = 0;
   while (i < vm->debug_breakpoint_count && vm->debug_breakpoints[i] != line) {
      i++;
   }
   if (!enabled) {
      if (i == vm->debug_breakpoint_count) {
         return true;
      }
      memmove(vm->debug_breakpoints + i, vm->debug_breakpoints + i + 1, (vm->debug_breakpoint_count - i - 1) * sizeof(unsigned));
      vm->debug_breakpoint_count--;
      return true;
   }
   if (i < vm->debug_breakpoint_count) {
      return true;
   }
   if (vm->debug_breakpoint_count >= 256) {
      return false;
   }
   unsigned *p = realloc(vm->debug_breakpoints, (vm->debug_breakpoint_count + 1) * sizeof(unsigned));
   if (!p) {
      return false;
   }
   vm->debug_breakpoints = p;
   p[vm->debug_breakpoint_count++] = line;
   return true;
}
void rrs_vm_debug_clear_breakpoints(rrs_vm_t *vm) {
   if (!vm) {
      return;
   }
   free(vm->debug_breakpoints);
   vm->debug_breakpoints = NULL;
   vm->debug_breakpoint_count = 0;
}
size_t rrs_vm_debug_trace_count(const rrs_vm_t *vm) {
   return vm ? vm->debug_trace_size : 0;
}
bool rrs_vm_debug_trace_get(const rrs_vm_t *vm, size_t index, rrs_debug_trace_t *out) {
   if (!vm || !out || index >= vm->debug_trace_size) {
      return false;
   }
   size_t start = (vm->debug_trace_next + 256 - vm->debug_trace_size) % 256;
   *out = vm->debug_trace[(start + index) % 256];
   return true;
}
void rrs_vm_debug_trace_clear(rrs_vm_t *vm) {
   if (vm) {
      vm->debug_trace_next = vm->debug_trace_size = 0;
   }
}
static void debug_call(rrs_vm_t *vm, const char *name, unsigned line, unsigned depth) {
   if (!vm || !vm->debug_trace_enabled) {
      return;
   }
   rrs_debug_trace_t *t = &vm->debug_trace[vm->debug_trace_next];
   memset(t, 0, sizeof(*t));
   t->line = line;
   t->column = 1;
   t->depth = depth;
   snprintf(t->name, sizeof(t->name), "%s", name ? name : "");
   vm->debug_trace_next = (vm->debug_trace_next + 1) % 256;
   if (vm->debug_trace_size < 256) {
      vm->debug_trace_size++;
   }
}
void rrs_vm_debug_set_statement_hook(rrs_vm_t *vm, rrs_debug_statement_hook_t hook, void *user) {
   if (!vm) {
      return;
   }
   vm->debug_statement_hook = hook;
   vm->debug_statement_user = user;
}
bool rrs_vm_debug_trigger(rrs_vm_t *vm, const char *message) {
   if (!vm) {
      return false;
   }
   if (!vm->debug_statement_hook) {
      return true;
   }
   unsigned line = 0, column = 0;
   rrs_vm_position(vm, &line, &column);
   if (vm->debug_statement_hook(vm, line, column, vm->call_depth, true, message ? message : "", vm->debug_statement_user)) {
      return true;
   }
   rrs_vm_raise(vm, "execution stopped by debugger");
   return false;
}
static bool debugger_probe(eval_t *e) {
   rrs_vm_t *vm = e->vm;
   if (!vm->debug_statement_hook) {
      return true;
   }
   unsigned column = 1;
   for (size_t i = e->pos; i > 0 && e->text[i - 1] != '\n'; i--) {
      column++;
   }
   bool hit = false;
   for (size_t i = 0; i < vm->debug_breakpoint_count; i++) {
      if (vm->debug_breakpoints[i] == e->line) {
         hit = true;
         break;
      }
   }
   if (vm->debug_statement_hook(vm, e->line, column, vm->call_depth + e->depth, hit, NULL, vm->debug_statement_user)) {
      return true;
   }
   rrs_vm_raise(vm, "execution stopped by debugger");
   return false;
}
static bool statements(eval_t *e, bool stop_on_brace) {
   if (++e->depth > 64) {
      rrs_vm_raise(e->vm, "maximum block depth exceeded");
      return false;
   }
   while (!e->vm->error[0] && !e->returning && e->flow == RRS_FLOW_NONE) {
      ws(e);
      if (!ep(e)) {
         e->depth--;
         if (stop_on_brace) {
            rrs_vm_raise(e->vm, "missing }");
            return false;
         }
         return true;
      }
      if (ep(e) == '}') {
         if (!stop_on_brace) {
            rrs_vm_raise(e->vm, "unexpected }");
            e->depth--;
            return false;
         }
         advance(e);
         e->depth--;
         return true;
      }
      size_t before = e->pos;
      if (!debugger_probe(e) || !statement(e)) {
         e->depth--;
         return false;
      }
      if (e->pos == before) {
         rrs_vm_raise(e->vm, "no parser progress");
         e->depth--;
         return false;
      }
   }
   /* Advance to this block's closing brace without executing other
    * statements after a return, break or continue. */
   if (stop_on_brace && !skip_block_tail(e)) {
      e->depth--;
      return false;
   }
   e->depth--;
   return !e->vm->error[0];
}
bool rrs_vm_invoke(rrs_vm_t *vm, rrscript_binding_kind_t kind, const char *name, const rrs_value_t *event) {
   if (!vm || !name) {
      return false;
   }
   vm->error[0] = 0;
   vm->active_body = NULL;
   bool found = false;
   for (size_t i = 0; i < vm->count; i++) {
      binding_t *b = &vm->bindings[i];
      if (b->info.kind != kind || strcmp(b->name, name)) {
         continue;
      }
      found = true;
      debug_call(vm, name, b->body_line, vm->call_depth);
      eval_t e = {.text = b->body, .line = b->body_line, .vm = vm};
      vm->active_body = e.text;
      vm->active_offset = 0;
      vm->active_line = e.line;
      rrs_value_t *input = event ? rrs_value_copy(event) : rrs_dictionary();
      if (!input || !set_var(&e, "event", input, true)) {
         rrs_value_free(input);
         free_vars(e.vars);
         rrs_vm_raise(vm, "unable to initialize event");
         return false;
      }
      rrs_value_free(input);
      bool ok = statements(&e, false);
      free_vars(e.vars);
      vm->active_body = NULL;
      if (!ok || vm->error[0]) {
         return false;
      }
      /* A name can have multiple event handlers. Command/hotkey names
       * are single dispatch points; the host resolves cross-file collisions. */
      if (kind != RRSCRIPT_EVENT) {
         return true;
      }
   }
   if (!found) {
      rrs_vm_raise(vm, "handler not registered");
   }
   return found;
}

/* Semicolons inside literals or function arguments are not statement breaks. */
static bool console_statements(const char *s) {
   unsigned depth = 0;
   char quote = 0;
   for (; *s; s++) {
      if (quote) {
         if (*s == '\\' && s[1]) {
            s++;
         } else if (*s == quote) {
            quote = 0;
         }
         continue;
      }
      if (*s == '"' || *s == '\'') {
         quote = *s;
         continue;
      }
      if (*s == '#' || (*s == '/' && s[1] == '/')) {
         while (*s && *s != '\n') {
            s++;
         }
         if (!*s) {
            break;
         }
      } else if (*s == '/' && s[1] == '*') {
         s += 2;
         while (*s && !(*s == '*' && s[1] == '/')) {
            s++;
         }
         if (!*s) {
            break;
         }
         s++;
         continue;
      }
      if (*s == '{' || *s == '[' || *s == '(') {
         depth++;
      } else if (*s == '}' || *s == ']' || *s == ')') {
         if (depth) {
            depth--;
         }
      } else if (!depth && (*s == ';' || *s == '\n')) {
         return true;
      }
   }
   return false;
}
/* Persistent console scope: statements and expressions share variables, but
 * never inherit a loaded script's handler locals. Each console VM is separate. */
bool rrs_vm_eval(rrs_vm_t *vm, const char *source, rrs_value_t **result) {
   if (result) {
      *result = NULL;
   }
   if (!vm || !source) {
      return false;
   }
   vm->error[0] = 0;
   eval_t e = {.text = source, .line = 1, .vm = vm, .vars = vm->console_vars};
   vm->active_body = source;
   vm->active_offset = 0;
   vm->active_line = 1;
   ws(&e);
   bool declaration = console_statements(source);
   const char *start = e.text + e.pos;
   if ((!strncmp(start, "if", 2) && (isspace((unsigned char)start[2]) || start[2] == '(')) ||
       (!strncmp(start, "while", 5) && (isspace((unsigned char)start[5]) || start[5] == '(')) ||
       (!strncmp(start, "break", 5) && (!start[5] || isspace((unsigned char)start[5]) || start[5] == ';')) ||
       (!strncmp(start, "continue", 8) && (!start[8] || isspace((unsigned char)start[8]) || start[8] == ';'))) {
      declaration = true;
   }
   const char *types[] = {"const", "int", "float", "bool", "char", "dict", "auto", NULL};
   for (int i = 0; types[i]; i++) {
      size_t n = strlen(types[i]);
      if (!strncmp(start, types[i], n) && (isspace((unsigned char)start[n]) || start[n] == '[')) {
         declaration = true;
         break;
      }
   }
   /* An anonymous typed dictionary is an expression, not a declaration. */
   eval_t dict_probe = e;
   if (keyword(&dict_probe, "dict")) {
      ws(&dict_probe);
      if (ep(&dict_probe) == '{') {
         declaration = false;
      }
   }
   /* Standalone prefix mutations are statements, too. */
   if (!declaration && (ep(&e) == '+' || ep(&e) == '-') && e.text[e.pos + 1] == ep(&e)) {
      declaration = true;
   }
   /* Assignment is a statement; everything else evaluates to a value. */
   if (!declaration) {
      eval_t probe = e;
      char name[192];
      if (ident(&probe, name, sizeof(name))) {
         ws(&probe);
         if ((ep(&probe) == '=' && probe.text[probe.pos + 1] != '=') ||
             ((ep(&probe) == ':' || ep(&probe) == '.' || ep(&probe) == '+' || ep(&probe) == '-' || ep(&probe) == '*' || ep(&probe) == '/') &&
              probe.text[probe.pos + 1] == '=') ||
             ((ep(&probe) == '+' || ep(&probe) == '-') && probe.text[probe.pos + 1] == ep(&probe))) {
            declaration = true;
         }
      }
      e.pos = 0;
      e.line = 1;
   }
   rrs_value_t *value = NULL;
   bool ok = true;
   if (declaration) {
      ok = statements(&e, false);
      value = rrs_null();
   } else {
      value = expression(&e);
      ws(&e);
      if (value && ep(&e)) {
         rrs_vm_raise(vm, "unexpected trailing input");
      }
      ok = value && !vm->error[0];
   }
   vm->console_vars = e.vars;
   vm->active_body = NULL;
   if (!ok || vm->error[0]) {
      rrs_value_free(value);
      return false;
   }
   if (result) {
      *result = value;
   } else {
      rrs_value_free(value);
   }
   return true;
}
