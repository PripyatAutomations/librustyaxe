// SPDX-License-Identifier: MIT
/* Deterministic pacing checks: force only the monotonic deadline to expire.
 * No sleep(), network I/O or GTK event loop is needed. */
#include "../internal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
   unsigned joins, manual, fail_next;
   char last[256];
} capture_t;

static bool send_wire(void *arg, const char *line, size_t len) {
   capture_t *c = arg;
   if (len >= 5 && !memcmp(line, "JOIN ", 5)) {
      if (c->fail_next) {
         c->fail_next--;
         return false;
      }
      c->joins++;
      snprintf(c->last, sizeof(c->last), "%.*s", (int)(len - 2), line);
      if (!strcmp(c->last, "JOIN #manual")) {
         c->manual++;
      }
   }
   return true;
}
static void event(void *user, irc_conn_t *c, const char *name, const char *data) {
   (void)user;
   (void)c;
   (void)name;
   (void)data;
}
static void welcome(irc_conn_t *c) {
   const char msg[] = ":irc.test 001 tester :Welcome\r\n";
   assert(rustyirc_connection_feed(c, msg, sizeof(msg) - 1));
}
static void due(irc_conn_t *c) {
   c->autojoin_due_ms = 0;
}

int main(void) {
   capture_t first = {0}, second = {0};
   irc_conn_t *a = rustyirc_connection_new(-1, &(rustyirc_callbacks_t){.send = send_wire, .context = &first, .on_event = event});
   irc_conn_t *b = rustyirc_connection_new(-1, &(rustyirc_callbacks_t){.send = send_wire, .context = &second, .on_event = event});
   assert(a && b);
   assert(rustyirc_connection_set_nick(a, "tester"));
   assert(rustyirc_connection_set_nick(b, "tester"));
   assert(rustyirc_connection_set_autojoin(a, "#one, #two\t#three"));
   assert(rustyirc_connection_set_autojoin(b, "#other, #other2"));
   rustyirc_connection_poll(a);
   assert(first.joins == 0); /* registration has not finished */
   welcome(a);
   welcome(b);
   rustyirc_connection_poll(a);
   assert(first.joins == 1 && !strcmp(first.last, "JOIN #one"));
   const uint64_t after_first = (uint64_t)mono_ms();
   assert(a->autojoin_due_ms >= after_first + 2000 && a->autojoin_due_ms <= after_first + 3000);
   rustyirc_connection_poll(a);
   assert(first.joins == 1); /* same tick must never burst */
   /* Same config is idempotent while parsing IRC traffic. */
   assert(rustyirc_connection_set_autojoin(a, "#one, #two\t#three"));
   rustyirc_connection_poll(a);
   assert(first.joins == 1);
   rustyirc_connection_poll(b);
   assert(second.joins == 1 && !strcmp(second.last, "JOIN #other"));
   assert(rustyirc_send(a, "JOIN #manual"));
   assert(first.manual == 1 && first.joins == 2); /* manual joins are immediate */
   first.fail_next = 1;
   due(a);
   rustyirc_connection_poll(a);
   assert(first.joins == 2 && a->autojoin_active); /* retry backpressure */
   due(a);
   rustyirc_connection_poll(a);
   assert(first.joins == 3 && !strcmp(first.last, "JOIN #two"));
   due(a);
   rustyirc_connection_poll(a);
   assert(first.joins == 4 && !strcmp(first.last, "JOIN #three"));
   assert(!a->autojoin_active);
   due(b);
   rustyirc_connection_poll(b);
   assert(second.joins == 2 && !strcmp(second.last, "JOIN #other2"));
   rustyirc_connection_reset(a);
   rustyirc_connection_poll(a);
   assert(first.joins == 4); /* no stale joins across disconnect */
   welcome(a);
   rustyirc_connection_poll(a);
   assert(first.joins == 5 && !strcmp(first.last, "JOIN #one"));
   rustyirc_connection_free(a);
   rustyirc_connection_free(b);
   puts("PASS: paced IRC auto-joins, reconnect reset, separate queues and manual JOIN");
   return 0;
}
