/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_SCHEMATIC_H
#define RRUI_GTK_SCHEMATIC_H
#include <cairo.h>
#include <librustyui/schematic.h>
#include <librustyui/patchbay.wire.h>
typedef struct {
   unsigned socket_id;
   const char *label;
   rrui_pin_direction_t direction;
   unsigned signal_type;
} rrui_schematic_socket_t;
typedef struct {
   const char *id, *label;
   rrui_shape_bounds_t bounds;
   const rrui_schematic_spec_t *spec;
   const rrui_schematic_socket_t *sockets;
   size_t socket_count;
   bool selected;
   unsigned quarter_turns; /* Visual-only clockwise rotations (0..3). */
} rrui_schematic_node_t;
typedef struct {
   size_t source, target;
   unsigned source_socket, target_socket;
   bool inactive;
   /* Optional stable net identity and human-facing name. Crossing paths
    * are never implicitly joined. Both are borrowed from the host. */
   const char *net_id, *net_label;
} rrui_schematic_edge_t;
/* Pure, deterministic print-wire geometry shared by GTK display and
 * SVG export. A clear short orthogonal path wins over a large loop
 * chosen solely to avoid an unrelated crossing. */
rrui_wire_route_t rrui_schematic_simple_route(rrui_wire_point_t start,
   rrui_wire_point_t end,const rrui_wire_obstacle_t *boxes,size_t count);
void rrui_schematic_route_simplify(rrui_wire_route_t *route,
   const rrui_wire_obstacle_t *boxes,size_t count);
/* Schematic crossover stroke: drawn above a different net; never
 * changes graph connectivity or creates an electrical junction. */
void rrui_schematic_wire_with_bridges(cairo_t *cr,
   const rrui_wire_route_t *route,const rrui_wire_route_t *prior,
   const rrui_schematic_edge_t *edges,unsigned index);
/* True only at a real split of a shared lead; reverse finds a fan-in. */
bool rrui_schematic_route_splice(const rrui_wire_route_t *a,
   const rrui_wire_route_t *b,bool reverse,rrui_wire_point_t *out);
/* Independent, purely visual typography scale for the schematic renderer.
 * Keep in sync with the host patchbay preference; no graph serialization. */
void rrui_gtk_schematic_set_text_scale(double scale);
double rrui_gtk_schematic_text_scale(void);
/* Caller owns topology and layout. This API never mutates either. */
bool rrui_schematic_terminal(const rrui_schematic_node_t *node, unsigned socket_id,
   rrui_wire_point_t *point, rrui_wire_direction_t *direction);
void rrui_gtk_schematic_draw(cairo_t *cr, const rrui_schematic_node_t *nodes,
   size_t count, const rrui_schematic_edge_t *edges, size_t edge_count,
   bool monochrome);
#endif
