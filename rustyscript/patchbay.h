/* SPDX-License-Identifier: MIT */
#ifndef RRS_PATCHBAY_H
#define RRS_PATCHBAY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* C owns topology. UI clients and scripts operate on the same graph handle.
 * Signal identifiers are application-defined and must be nonzero. */
#define RRS_PATCH_NAME_MAX 64
#define RRS_PATCH_MAX_NODES 128
#define RRS_PATCH_MAX_PORTS 32
#define RRS_PATCH_MAX_LINKS 512
#define RRS_PATCH_MAX_PAGES 64
#define RRS_PATCH_PAGE_TITLE_MAX 80
#define RRS_PATCH_PAGE_DESCRIPTION_MAX 256
#define RRS_PATCH_TRUNK_LABEL_MAX 96
typedef enum { RRS_PATCH_INPUT, RRS_PATCH_OUTPUT, RRS_PATCH_UNBOUND } rrs_patch_direction_t;
typedef struct {
   char id[RRS_PATCH_NAME_MAX]; /* Opaque endpoint key, never display text. */
   char label[RRS_PATCH_NAME_MAX]; /* May change or be duplicated. */
   uint32_t socket_id; /* Nonzero module-defined ID for numeric socket API. */
   uint32_t type;
   rrs_patch_direction_t direction;
   /* Semantic role (PTT/COS/ordinary), display units, and optional range.
    * These describe the socket; they never affect payload representation. */
   uint32_t role;
   char unit[16];
   double minimum, maximum;
   bool has_range;
} rrs_patch_port_t;
typedef struct {
   char id[RRS_PATCH_NAME_MAX];
   double x, y;
   uint32_t page_id; /* Stable partition ID. Legacy nodes default to 1. */
   char trunk_label[RRS_PATCH_TRUNK_LABEL_MAX]; /* Pair-wide label; only trunks use it. */
   size_t port_count;
   rrs_patch_port_t ports[RRS_PATCH_MAX_PORTS];
} rrs_patch_node_t;
/* A face control is a VIEW of a pre-existing control by stable ID.
 * Its live value, range, writable state and authorization come from the
 * original provider; this record never creates an independent control. */
#define RRS_PATCH_COMPOUND_MAX_CONTROLS 16
typedef enum {
   RRS_PATCH_FACE_KNOB=0, RRS_PATCH_FACE_SLIDER, RRS_PATCH_FACE_TOGGLE,
   RRS_PATCH_FACE_METER, RRS_PATCH_FACE_LED, RRS_PATCH_FACE_TEXT
} rrs_patch_compound_control_kind_t;
typedef struct {
   char id[RRS_PATCH_NAME_MAX];
   char label[RRS_PATCH_NAME_MAX];
   rrs_patch_compound_control_kind_t kind;
   double x,y; /* face-local position in graph units, never pixels */
} rrs_patch_compound_face_control_t;
typedef struct {
   uint32_t id;
   char title[RRS_PATCH_PAGE_TITLE_MAX]; /* Empty means Page N. */
   char description[RRS_PATCH_PAGE_DESCRIPTION_MAX];
   /* A compound page remains a normal page with a trunk-pair boundary.
    * The A end is the parent-facing IC, B is the child-page glue.
    * Zero parent means an ordinary page; no duplicated DSP topology. */
   uint32_t compound_parent_page;
   char compound_trunk_a[RRS_PATCH_NAME_MAX];
   uint32_t compound_shape; /* persisted outside silhouette; 0 = rectangular IC */
   unsigned compound_control_count;
   rrs_patch_compound_face_control_t compound_controls[RRS_PATCH_COMPOUND_MAX_CONTROLS];
} rrs_patch_page_t;
typedef struct {
   char from[RRS_PATCH_NAME_MAX], out[RRS_PATCH_NAME_MAX];
   char to[RRS_PATCH_NAME_MAX], in[RRS_PATCH_NAME_MAX];
   bool muted; /* Cable-specific bypass, not a block-wide disconnection. */
   uint64_t wire_id; /* Stable graph-local identity; never an array index. */
   uint32_t source_socket, destination_socket; /* Module-local stable IDs, or 0 for legacy named ports. */
   uint32_t signal_type; /* Resolved concrete type; independent of labels/roles. */
} rrs_patch_link_t;
/* Delivery is synchronous and borrowed: consumers copy or consume data
 * before returning. Execution stays in C and never depends on a GUI. */
typedef struct {
   uint32_t type;
   bool valid;
   const void *data;
   size_t bytes;
} rrs_patch_value_t;
typedef bool (*rrs_patch_receive_fn)(const rrs_patch_link_t *link, rrs_patch_value_t value, void *user);
typedef struct rrs_patch_graph rrs_patch_graph_t;
/* Inspection is a snapshot of the current topology, not a live sample.
 * A host can combine it with its real-time telemetry (PCM, PTT, etc.). */
typedef struct {
   rrs_patch_port_t port;
   size_t cables;
   bool connected, muted;         /* muted means all attached cables are muted. */
   char peer[RRS_PATCH_NAME_MAX]; /* other trunk end, if any */
} rrs_patch_port_info_t;
rrs_patch_graph_t *rrs_patch_graph_new(void);
void rrs_patch_graph_free(rrs_patch_graph_t *graph);
/* An owned copy is suitable for undo/redo snapshots or staging edits.
 * Restore revalidates nothing because the source graph is already valid;
 * a successful restore advances the destination revision. */
rrs_patch_graph_t *rrs_patch_graph_copy(const rrs_patch_graph_t *graph);
bool rrs_patch_graph_restore(rrs_patch_graph_t *destination, const rrs_patch_graph_t *snapshot);
bool rrs_patch_node_add(rrs_patch_graph_t *graph, const char *id, double x, double y);
/* Common first-class pin layouts for signal-processing blocks. A/B data
 * sockets share one concrete type; SELECT accepts Boolean or numeric values.
 * Runtime processing uses rr_signal_ab_select/rr_noise_gate_pcm16. */
bool rrs_patch_ab_switch_add(rrs_patch_graph_t *graph, const char *id, double x, double y, uint32_t payload_type, uint32_t selector_type);
bool rrs_patch_noise_gate_add(rrs_patch_graph_t *graph, const char *id, double x, double y);

/* Trunks are paired nodes with independently directed, dynamically typed
 * circuits. An unbound port has type zero and direction UNBOUND. At least
 * one completely free circuit is maintained while capacity permits.
 * The final slot remains spare; binding it without room for a successor fails.
 * Either end may be connected first. Two unbound ports cannot infer a type.
 * Removing either node removes both; individual trunk ports are managed
 * internally. Peer IDs and node pointers are borrowed until the next edit. */
bool rrs_patch_trunk_add(rrs_patch_graph_t *graph, const char *a, double ax, double ay, const char *b, double bx, double by);
const char *rrs_patch_trunk_peer(const rrs_patch_graph_t *graph, const char *id);
/* True only for the first-created endpoint (A), independent of its name. */
bool rrs_patch_trunk_is_a(const rrs_patch_graph_t *graph, const char *id);
/* One editable description for BOTH ends, saved with graph snapshots.
 * Empty clears the label; a failed edit changes neither end. */
const char *rrs_patch_trunk_label(const rrs_patch_graph_t *graph, const char *id);
bool rrs_patch_trunk_set_label(rrs_patch_graph_t *graph, const char *id, const char *label);
/* UI label for an assigned channel, e.g. "A>B" or "B>A".
 * A and B refer to creation order, not physical position or page.
 * A spare is labelled "SPARE". Caller provides at least 6 bytes.
 * Returns false for a nonexistent pin or a non-trunk node. */
bool rrs_patch_trunk_pin_label(const rrs_patch_graph_t *graph, const char *node, const char *pin, char label[6]);
/* Page operations are graph edits with the same revision/undo semantics as
 * nodes. Cross-page physical cables are rejected; a paired trunk may bridge
 * two pages because its ends are distinct local nodes. */
size_t rrs_patch_page_count(const rrs_patch_graph_t *graph);
const rrs_patch_page_t *rrs_patch_page_at(const rrs_patch_graph_t *graph, size_t index);
bool rrs_patch_page_add(rrs_patch_graph_t *graph, const char *title, const char *description, uint32_t *page_id);
/* Mirror a page ID from an existing owner (e.g. GTK logic pages), including
 * gaps after deletion, without inventing filler pages. Existing IDs retain
 * their compound metadata and receive only title/description updates. */
bool rrs_patch_page_ensure_id(rrs_patch_graph_t *graph,uint32_t page_id,
                              const char *title,const char *description);
bool rrs_patch_page_update(rrs_patch_graph_t *graph, uint32_t page_id, const char *title, const char *description);
bool rrs_patch_page_remove(rrs_patch_graph_t *graph, uint32_t page_id);
/* Convert/unconvert a page into an IC-like compound with an existing
 * paired trunk. The A end must be on parent, B on child. Reject cycles,
 * missing peers and conflicting claims without mutating the graph.
 * Calling with parent_page=0 and trunk_a=NULL removes only the compound
 * presentation; the paired trunk and its physical cables remain intact.
 * This is a single undoable graph edit. */
bool rrs_patch_page_set_compound(rrs_patch_graph_t *graph,
   uint32_t page_id, uint32_t parent_page, const char *trunk_a);
const rrs_patch_page_t *rrs_patch_page_find(const rrs_patch_graph_t *graph,
   uint32_t page_id);
/* Faceplate configuration is definition/page metadata, never an executable
 * signal graph. The host resolves control IDs using the normal provider
 * descriptors and enforces permissions when a user operates the control. */
bool rrs_patch_page_compound_shape_set(rrs_patch_graph_t *graph,
   uint32_t page_id, uint32_t shape);
bool rrs_patch_page_compound_control_put(rrs_patch_graph_t *graph,
   uint32_t page_id, const rrs_patch_compound_face_control_t *control);
bool rrs_patch_page_compound_control_remove(rrs_patch_graph_t *graph,
   uint32_t page_id, const char *control_id);


bool rrs_patch_node_set_page(rrs_patch_graph_t *graph, const char *id, uint32_t page_id);
/* Move a connected selection in ONE transaction. Every connected terminal
 * must land on the same page; paired trunk peers are exempt from that
 * restriction, since the trunk itself is the inter-page connection.
 * On rejection, *blocking_node identifies a connected block omitted from
 * the selection (borrowed until graph mutation); may be NULL. */
bool rrs_patch_nodes_set_page_many(rrs_patch_graph_t *graph, const char *const *ids, size_t count, uint32_t page_id, const char **blocking_node);

bool rrs_patch_node_move(rrs_patch_graph_t *graph, const char *id, double x, double y);
bool rrs_patch_node_remove(rrs_patch_graph_t *graph, const char *id);
bool rrs_patch_port_add(rrs_patch_graph_t *graph, const char *node, const char *port, uint32_t type, rrs_patch_direction_t direction);
/* Module-defined socket IDs are stable independently of label and array order.
 * Existing string-key adapters remain available during graph migration.
 * Numeric IDs are local to a node, not globally allocated. */
bool rrs_patch_socket_add(rrs_patch_graph_t *graph, const char *node, uint32_t socket_id, uint32_t type,
                          rrs_patch_direction_t direction, const char *label);
const rrs_patch_port_t *rrs_patch_socket_find(const rrs_patch_graph_t *graph, const char *node, uint32_t socket_id);
bool rrs_patch_socket_set_label(rrs_patch_graph_t *graph, const char *node, uint32_t socket_id, const char *label);
bool rrs_patch_socket_connect(rrs_patch_graph_t *graph, const char *from, uint32_t output, const char *to, uint32_t input);
bool rrs_patch_socket_disconnect(rrs_patch_graph_t *graph, const char *from, uint32_t output, const char *to, uint32_t input);
bool rrs_patch_port_remove(rrs_patch_graph_t *graph, const char *node, const char *port);
bool rrs_patch_port_metadata(rrs_patch_graph_t *graph, const char *node, const char *port, uint32_t role, const char *unit, bool has_range, double minimum,
                             double maximum);
bool rrs_patch_port_inspect(const rrs_patch_graph_t *graph, const char *node, const char *port, rrs_patch_port_info_t *out);
bool rrs_patch_connect(rrs_patch_graph_t *graph, const char *from, const char *out, const char *to, const char *in);
bool rrs_patch_disconnect(rrs_patch_graph_t *graph, const char *from, const char *out, const char *to, const char *in);
/* Return false when the exact cable does not exist. */
bool rrs_patch_link_set_muted(rrs_patch_graph_t *graph, const char *from, const char *out, const char *to, const char *in, bool muted);
/* First-class cables can be selected, disconnected, and muted by ID after
 * node/port list reordering. IDs survive graph copy, undo, and restore.
 * IDs are scoped to one graph and are never reused within that graph. */
const rrs_patch_link_t *rrs_patch_link_find_id(const rrs_patch_graph_t *graph, uint64_t wire_id);
bool rrs_patch_link_disconnect_id(rrs_patch_graph_t *graph, uint64_t wire_id);
bool rrs_patch_link_set_muted_id(rrs_patch_graph_t *graph, uint64_t wire_id, bool muted);

size_t rrs_patch_node_count(const rrs_patch_graph_t *graph);
size_t rrs_patch_link_count(const rrs_patch_graph_t *graph);
const rrs_patch_node_t *rrs_patch_node_at(const rrs_patch_graph_t *graph, size_t index);
const rrs_patch_node_t *rrs_patch_node_find(const rrs_patch_graph_t *graph, const char *id);
const rrs_patch_link_t *rrs_patch_link_at(const rrs_patch_graph_t *graph, size_t index);
/* Revision increments only on successful structural or placement edits. */
uint64_t rrs_patch_revision(const rrs_patch_graph_t *graph);
/* Deliver a typed value across the fanout of a real connected output pin.
 * Returns the number of successful recipients; failures stop delivery.
 * Trunk circuits are transparent: only terminal consumers are called.
 * The callback receives the final external cable. A source value's type
 * must match its declared port, even if invalid. Callbacks must not edit
 * the graph during delivery. */
size_t rrs_patch_emit(const rrs_patch_graph_t *graph, const char *from, const char *out, rrs_patch_value_t value, rrs_patch_receive_fn receive, void *user);
#endif
