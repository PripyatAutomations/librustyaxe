/* SPDX-License-Identifier: GPL-2.0-only */
/* Internal GTK patchbay PCM cable-aisle layout. No graph mutations. */
#ifndef RRUI_GTK_PATCHBAY_ROUTE_AISLES_H
#define RRUI_GTK_PATCHBAY_ROUTE_AISLES_H

#include <librustyui/gtk.patchbay.render.h>
#include <math.h>

/*
 * Reserve a little horizontal breathing room between unrelated audio bundles
 * that happen to use the same gap between columns. The existing per-pin
 * fanout lanes keep L/R separated within a bundle; this shifts the whole
 * bundle toward its destination when it comes from above, or toward its
 * source when it comes from below. It never modifies graph connections.
 *
 * Only compare right-facing audio outputs with left-facing audio inputs:
 * reverse wires, control signals and other connector orientations retain
 * their original route policy.
 */
static gboolean graph_wire_forward_audio_midpoint(const rr_gtk_graph_node_t *nodes,
    guint count, const rr_gtk_graph_edge_t *edge, double *mid,
    double *begin, double *end) {
   if (!edge || edge->trunk_pair || edge->kind != RR_GTK_GRAPH_NORMAL ||
       edge->from >= count || edge->to >= count) {
      return FALSE;
   }

   const rr_gtk_graph_node_t *from = &nodes[edge->from];
   const rr_gtk_graph_node_t *to = &nodes[edge->to];
   if (from->hidden || to->hidden) {
      return FALSE;
   }

   const rr_gtk_graph_port_t *out = NULL, *in = NULL;
   if (edge->exact_ports || edge->exact_from) {
      if (!from->ports || edge->from_port >= from->port_count) {
         return FALSE;
      }
      out = &from->ports[edge->from_port];
   } else {
      out = rr_gtk_graph_find_port(from->ports, from->port_count, TRUE,
          RR_GTK_GRAPH_SIGNAL_AUDIO, edge->src_pin == RR_GTK_GRAPH_PIN_RIGHT);
   }
   if (edge->exact_ports || edge->exact_to) {
      if (!to->ports || edge->to_port >= to->port_count) {
         return FALSE;
      }
      in = &to->ports[edge->to_port];
   } else {
      in = rr_gtk_graph_find_port(to->ports, to->port_count, FALSE,
          RR_GTK_GRAPH_SIGNAL_AUDIO, edge->dst_pin == RR_GTK_GRAPH_PIN_RIGHT);
   }
   if (!out || !in || out->signal != RR_GTK_GRAPH_SIGNAL_AUDIO ||
       in->signal != RR_GTK_GRAPH_SIGNAL_AUDIO ||
       out->x < RR_GTK_GRAPH_NODE_W * .5 ||
       in->x >= RR_GTK_GRAPH_NODE_W * .5) {
      return FALSE;
   }

   const double x0 = from->x + out->x + 6.;
   const double x1 = to->x + in->x - 6.;
   if (x1 - x0 < 72.) {
      return FALSE;
   }
   *mid = (x0 + x1) * .5;
   if (begin) *begin = x0;
   if (end) *end = x1;
   return TRUE;
}

static double graph_wire_bundle_shift(const rr_gtk_graph_node_t *nodes, guint count,
    const rr_gtk_graph_edge_t *edges, guint edge_count, guint index, double midpoint) {
   const rr_gtk_graph_edge_t *edge = &edges[index];
   const rr_gtk_graph_node_t *from = &nodes[edge->from];
   const rr_gtk_graph_node_t *to = &nodes[edge->to];
   const double top = MIN(from->y, to->y);
   const double bottom = MAX(from->y + rr_gtk_graph_node_height(from),
                             to->y + rr_gtk_graph_node_height(to));
   int bias = 0;
   double begin = 0., end = 0., actual_mid = 0.;
   if (!graph_wire_forward_audio_midpoint(nodes, count, edge,
                                          &actual_mid, &begin, &end))
      return 0.;

   for (guint j = 0; j < edge_count; j++) {
      const rr_gtk_graph_edge_t *peer = &edges[j];
      if (j == index || peer->from == edge->from ||
          peer->from >= count || peer->to >= count ||
          peer->pending || nodes[peer->from].stale ||
          nodes[peer->from].failed || nodes[peer->to].stale ||
          nodes[peer->to].failed) {
         continue;
      }
      /* Inactive topology has separate dashed lanes and cannot displace
       * live cables. Stereo pairs contribute two bounded votes. */

      double peer_mid = 0., peer_begin = 0., peer_end = 0.;
      if (!graph_wire_forward_audio_midpoint(nodes, count, peer, &peer_mid,
                                             &peer_begin, &peer_end) ||
          /* Compare the corridors, not just their centers: two long
           * cables may overlap even with midpoints more than 38px apart.
           * Ignore remote intersections to avoid shifting unrelated nets. */
          fabs(midpoint - peer_mid) > 120. ||
          MIN(end, peer_end) - MAX(begin, peer_begin) < 40.) {
         continue;
      }
      const rr_gtk_graph_node_t *peer_from = &nodes[peer->from];
      const rr_gtk_graph_node_t *peer_to = &nodes[peer->to];
      const double peer_top = MIN(peer_from->y, peer_to->y);
      const double peer_bottom = MAX(
          peer_from->y + rr_gtk_graph_node_height(peer_from),
          peer_to->y + rr_gtk_graph_node_height(peer_to));
      if (MIN(bottom, peer_bottom) - MAX(top, peer_top) < 24.) {
         continue;
      }
      if (from->y < peer_from->y - 1.) {
         bias++;
      } else if (from->y > peer_from->y + 1.) {
         bias--;
      } else if (from->x < peer_from->x - 1.) {
         bias++;
      } else if (from->x > peer_from->x + 1.) {
         bias--;
      }
   }

   if (!bias) {
      return 0.;
   }
   /* Two competing bundles are enough for a clean two-sided aisle.
    * Bound the adjustment: short gaps still need their terminal leads. */
   return bias > 0 ? 22. : -22.;
}
#endif
