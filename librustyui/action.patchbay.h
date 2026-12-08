/* SPDX-License-Identifier: MIT */
#ifndef RRUI_ACTION_PATCHBAY_H
#define RRUI_ACTION_PATCHBAY_H
#include <librustyui/action.h>
typedef struct rrs_patch_graph rrs_patch_graph_t;
/* Register an action adapter for the existing backend-neutral graph, with
 * explicit node identities and numeric socket IDs. The graph outlives the
 * registry. All edits on the graph's owner context; no hardware operations.
 *
 * Initial reversible construction subset: add/move nodes, add/rename
 * sockets, connect ordinary sockets, mute a link. Removal inverses are
 * restricted to the last unused node/socket/cable so ordering is exact.
 * Trunk and destructive removals need full graph transactions.
 * If a host directly edits the graph, subsequent actions reject until
 * resync() explicitly discards old history and the active recording. */
gboolean rrui_patch_actions_register(rrui_actions_t *, rrs_patch_graph_t *, GError **);
gboolean rrui_patch_actions_resync(rrui_actions_t *);
#endif
