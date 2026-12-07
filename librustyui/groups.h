/* SPDX-License-Identifier: MIT */
#ifndef RUSTYUI_GROUPS_H
#define RUSTYUI_GROUPS_H
#include <stdbool.h>
#include <stddef.h>
typedef struct rrui_groups rrui_groups_t;
/* Reusable backend-neutral group model for GTK/TUI folder editors.
 * Storage and confirmation UX are supplied by the application. */
bool rrui_group_name_valid(const char *name, size_t max_bytes);
rrui_groups_t *rrui_groups_new(void);
void rrui_groups_free(rrui_groups_t *);
bool rrui_groups_add(rrui_groups_t *, const char *name);
bool rrui_groups_contains(const rrui_groups_t *, const char *name);
bool rrui_groups_rename(rrui_groups_t *, const char *old_name, const char *new_name);
bool rrui_groups_remove(rrui_groups_t *, const char *name);
#endif
