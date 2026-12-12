/* SPDX-License-Identifier: MIT */
#ifndef RRUI_ACTION_H
#define RRUI_ACTION_H
#include <glib.h>
typedef struct rrs_vm rrs_vm_t;

/* Semantic actions belong to one execution context, never to a GTK widget.
 * All calls (including callbacks and VM bindings) run on that context.
 * The registry must outlive attached VMs. No callback may re-enter it. */
typedef struct rrui_actions rrui_actions_t;

typedef enum {
   RRUI_ACTION_READ_ONLY = 1u << 0,
   RRUI_ACTION_RECORD = 1u << 1,
   RRUI_ACTION_REVERSIBLE = 1u << 2
} rrui_action_flags_t;

/* A successful synchronous mutation supplies its inverse, when reversible.
 * The callback owns authorization, validation and atomic application. FALSE
 * must leave state unchanged. Queuing a request is NOT successful application.
 * Return owned inverse ID and variant; the registry frees both.
 * Prepare inverse before changing state. Args are borrowed and immutable. */
typedef gboolean (*rrui_action_apply_fn)(GVariant *args,
      char **inverse_id, GVariant **inverse_args, GError **error, void *user);

typedef struct {
   const char *id, *description, *signature; /* definite GVariant tuple type */
   unsigned flags;
   rrui_action_apply_fn apply;
   void *user;
   GDestroyNotify destroy;
} rrui_action_desc_t;

rrui_actions_t *rrui_actions_new(guint history_limit);
void rrui_actions_free(rrui_actions_t *);
gboolean rrui_actions_register(rrui_actions_t *, const rrui_action_desc_t *, GError **);
gboolean rrui_actions_unregister(rrui_actions_t *, const char *id);
/* Borrowed until unregister/free; descriptor strings copied at registration. */
const rrui_action_desc_t *rrui_actions_find(const rrui_actions_t *, const char *id);
/* Owned a(sssu): id, description, signature, flags, in registration order. */
GVariant *rrui_actions_list(const rrui_actions_t *);
gboolean rrui_actions_invoke(rrui_actions_t *, const char *id, GVariant *args, GError **);

/* Adopt an already committed, validated host transaction. Both tuples are
 * borrowed. No handler runs here; hosts must supply the exact inverse and
 * must invalidate history on an unsupported external mutation. Use this
 * for drag previews, or asynchronous acknowledgements, not queued work. */
gboolean rrui_actions_observe(rrui_actions_t *, const char *id, GVariant *args,
      const char *inverse_id, GVariant *inverse_args, GError **);

/* Adopt an already-confirmed, non-reversible host mutation. The action must
 * be registered with RRUI_ACTION_RECORD and have a safe replay handler.
 * This does not call the handler: the host must have fully applied and
 * validated the command, including any remote ACK. Recording appends the
 * semantic command; undo/redo history is invalidated. This is never for
 * queued requests, speculative GUI state, or ephemeral PTT/transmit state.
 * A registered but nonrecordable action marks an active recording incomplete.
 */
gboolean rrui_actions_observe_applied(rrui_actions_t *, const char *id,
      GVariant *args, GError **);

/* A history step succeeds only when the inverse/forward action succeeds.
 * On external changes, invalidate history unless the application can prove
 * stored inverses are still safe. Irreversible mutations invalidate history. */
gboolean rrui_actions_step(rrui_actions_t *, gboolean redo, GError **);
void rrui_actions_invalidate_history(rrui_actions_t *);
/* Owned a(sxb): action ID, Unix microseconds, applied (false = redo entry). */
GVariant *rrui_actions_history(const rrui_actions_t *);

/* Only explicitly recordable successful actions enter generated source.
 * Nonrecordable mutations while recording make the result incomplete and
 * stop() fails. No inverse data is exported. Pausing is an explicit omission.
 * Recordable handlers must never accept credentials or other private values. */
gboolean rrui_actions_record_start(rrui_actions_t *, GError **);
gboolean rrui_actions_record_pause(rrui_actions_t *, gboolean pause, GError **);
char *rrui_actions_record_stop(rrui_actions_t *, GError **);
typedef enum {
   RRUI_RECORD_IDLE, RRUI_RECORD_ACTIVE, RRUI_RECORD_PAUSED, RRUI_RECORD_INCOMPLETE
} rrui_record_state_t;
rrui_record_state_t rrui_actions_record_state(const rrui_actions_t *);


/* Register action.invoke/list, action.history.list/undo/redo/clear and
 * action.macro.start/pause/resume/stop. Errors raise RustyScript exceptions.
 * invoke(id, argument_tuple_text) uses the registered type to parse values.
 * Native bindings must use an application-authorized registry/context. */
gboolean rrui_actions_bind(rrui_actions_t *, rrs_vm_t *);
#endif
