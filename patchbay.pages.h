/* SPDX-License-Identifier: MIT
 * Host-neutral patchbay page placement and same-page wire validation.
 * Pages are presentation partitions; they never alter signal execution.
 */
#ifndef RR_PATCHBAY_PAGES_H
#define RR_PATCHBAY_PAGES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define RR_PAGES_MAX 64u
#define RR_PAGES_NAME_MAX 80u
#define RR_PAGES_DESC_MAX 256u
#define RR_PAGES_NODE_MAX 128u
typedef struct rr_pages rr_pages_t;
typedef struct {
   uint32_t id;
   char name[RR_PAGES_NAME_MAX]; /* Empty means "Page N". */
   char description[RR_PAGES_DESC_MAX];
} rr_page_info_t;
/* Page 1 always exists. Its ID never changes. */
rr_pages_t *rr_pages_new(void);
void rr_pages_free(rr_pages_t *pages);
bool rr_pages_add(rr_pages_t *pages, uint32_t *id);
bool rr_pages_update(rr_pages_t *pages, uint32_t id, const char *name, const char *description);
bool rr_pages_get(const rr_pages_t *pages, uint32_t id, rr_page_info_t *out);
size_t rr_pages_count(const rr_pages_t *pages);
/* Reorder by stable ID; reject incomplete or duplicate permutations. */
bool rr_pages_reorder(rr_pages_t *pages, const uint32_t *ids, size_t count);
bool rr_pages_at(const rr_pages_t *pages, size_t position, rr_page_info_t *out);
/* Removing a page migrates any placements to page 1. */
bool rr_pages_remove(rr_pages_t *pages, uint32_t id);
/* Empty means no assigned nodes; do not confuse this with a hidden page. */
bool rr_pages_page_empty(const rr_pages_t *pages, uint32_t id);
/* Node IDs are opaque graph-owned stable IDs; all unassigned nodes live on 1. */
bool rr_pages_move(rr_pages_t *pages, const char *node_id, uint32_t page_id);
uint32_t rr_pages_node(const rr_pages_t *pages, const char *node_id);
/* Physical wires are valid only if both physical endpoints share a page.
 * A trunk uses distinct local end blocks on each page; pairing those ends
 * is NOT a wire and is validated by the routing core separately. */
bool rr_pages_wire_allowed(const rr_pages_t *pages, const char *from, const char *to);
/* Roundtrip metadata without relying on GTK or server-specific storage. */
char *rr_pages_export(const rr_pages_t *pages);
rr_pages_t *rr_pages_import(const char *serialized);
#endif
