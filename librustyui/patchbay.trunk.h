/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_TRUNK_H
#define RRUI_PATCHBAY_TRUNK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Prefer this checkout's matching RustyScript API while building the
 * toolkit. Otherwise a previously installed librustyscript/patchbay.h
 * can silently shadow newly added trunk declarations and break builds. */
#if defined(__has_include) && __has_include(<rustyscript/patchbay.h>)
#include <rustyscript/patchbay.h>
#else
#include <librustyscript/patchbay.h>
#endif

/* Shared GTK/TUI/web adapter for the authoritative paired trunk graph.
 * One source of truth for creation, page movement, labels and row geometry.
 * Editors must use the same graph for actual signal delivery; these helpers
 * never synthesize a cable or grant PTT permissions. */
#define RRUI_TRUNK_BLOCK_WIDTH 240
#define RRUI_TRUNK_HEADER_HEIGHT 78.
#define RRUI_TRUNK_ROW_HEIGHT 34.
#define RRUI_TRUNK_FOOTER_HEIGHT 13.
typedef struct {
   char id[RRS_PATCH_NAME_MAX];
   char label[RRS_PATCH_NAME_MAX + 8]; /* Source socket caption and direction. */
   uint32_t type, role;
   rrs_patch_direction_t direction;
   double x, y; /* Local socket center in block coordinates */
   bool spare;
} rrui_trunk_pin_t;
typedef struct {
   char id[RRS_PATCH_NAME_MAX], peer[RRS_PATCH_NAME_MAX];
   char label[RRS_PATCH_TRUNK_LABEL_MAX]; /* Pair-wide, script-editable. */
   bool is_a;
   uint32_t page_id, peer_page_id;
   double x, y, width, height;
   size_t count;
   rrui_trunk_pin_t pins[RRS_PATCH_MAX_PORTS];
   /* Specialized A/B trunk presentation for compound pages.
    * A is the parent-facing IC (no spare), B remains inside (spare).
    * The underlying graph and circuit IDs are unchanged. */
   bool compound, outside;
   uint32_t compound_page_id;
   char compound_title[RRS_PATCH_PAGE_TITLE_MAX];
   uint32_t compound_shape;
   size_t face_control_count;
   rrs_patch_compound_face_control_t face_controls[RRS_PATCH_COMPOUND_MAX_CONTROLS];
} rrui_trunk_block_t;

/* Choose stable pair names trunk.N.A / trunk.N.B. Both start on page_id.
 * Distinct coordinates avoid visually stacking the new blocks. */
bool rrui_trunk_create(rrs_patch_graph_t *graph, uint32_t page_id, double x, double y, char a[RRS_PATCH_NAME_MAX], char b[RRS_PATCH_NAME_MAX]);
/* Move exactly ONE end; its peer remains on the original page. The model
 * rejects moves which strand ordinary physical cables across pages. */
bool rrui_trunk_send_to_page(rrs_patch_graph_t *graph, const char *id, uint32_t destination);
/* Attach a physical terminal to either end. The very first cable
 * establishes signal type and the A>B / B>A direction on BOTH ends.
 * An additional neutral spare pair is maintained automatically.
 * Failed attempts are rolled back without changing graph topology. */
bool rrui_trunk_attach_terminal(rrs_patch_graph_t *graph, const char *trunk_id, const char *trunk_pin, const char *terminal_id, const char *terminal_pin,
                                uint32_t signal, uint32_t role, bool terminal_is_output, uint32_t terminal_page);
/* Disconnect one physical terminal; paired trunk channels collapse to
 * the next available spare only when both local cables are released. */
bool rrui_trunk_detach_terminal(rrs_patch_graph_t *graph, const char *trunk_id, const char *trunk_pin, const char *terminal_id, const char *terminal_pin,
                                bool terminal_is_output);

/* A snapshot ready for a GTK, curses, or other renderer. Pin direction
 * determines left/right placement, never whether the end is A or B. */
bool rrui_trunk_block(const rrs_patch_graph_t *graph, const char *id, rrui_trunk_block_t *out);
/* Convert an already populated page into a compound in place.
 * Creates a fresh A/B trunk pair transactionally: A appears on parent,
 * B on child. No existing blocks or cables are moved or deleted. */
/* Full create-and-move conversion: the source page stays in place, a
 * named child page is created, and selected blocks move there. Any wires
 * crossing the selection boundary are re-plumbed through newly assigned
 * channels in the A(parent)/B(child) trunk. Already-internal connections
 * remain; failures leave all pages, wires and revisions untouched.
 * Use every eligible ID on a page to convert its entire contents. */
bool rrui_trunk_compound_selection(rrs_patch_graph_t *graph,
   uint32_t source_page, const char *title,
   const char *const *selected, size_t count,
   double outside_x,double outside_y,
   uint32_t *new_page_id, char outside_id[RRS_PATCH_NAME_MAX],
   char *error,size_t error_capacity);
/* Variant for hosts with an existing authoritative page catalog: the host
 * creates the child page first and passes its stable ID here. This never
 * creates an extra page or assumes two editors allocate identical IDs. */
bool rrui_trunk_compound_into_page(rrs_patch_graph_t *graph,
   uint32_t source_page, uint32_t new_child_page,
   const char *const *selected, size_t count,
   double outside_x,double outside_y,
   char outside_id[RRS_PATCH_NAME_MAX],
   char *error,size_t error_capacity);

bool rrui_trunk_compound_page(rrs_patch_graph_t *graph,
   uint32_t child_page, uint32_t parent_page,
   double outside_x, double outside_y, double inside_x, double inside_y,
   char outer_id[RRS_PATCH_NAME_MAX]);

/* Remove the paired IC interface but retain the inside page and every
 * ordinary block/wire. Refuse wired interfaces: the host must enumerate
 * external IC instances and obtain deletion consent separately. */
bool rrui_trunk_uncompound_page(rrs_patch_graph_t *graph,
   uint32_t child_page,char *error,size_t error_capacity);
/* Reusable validation for labels on client and server trunk pairs. */
bool rrui_trunk_label_valid(const char *label);
#endif
