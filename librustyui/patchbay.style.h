/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_STYLE_H
#define RRUI_PATCHBAY_STYLE_H
/* Shared, toolkit-neutral Hybrid patchbay visual language.
 * Shape means component kind; direction sets the I/O strip; signal type
 * determines the pin/chevron background AND cable color. */
#include <stdbool.h>
#include <math.h>
typedef struct {
   double r, g, b;
} rrui_patch_rgb_t;
typedef enum {
   RRUI_PATCH_AUDIO_L,
   RRUI_PATCH_AUDIO_R,
   RRUI_PATCH_PTT,
   RRUI_PATCH_COS,
   RRUI_PATCH_NUMBER,
   RRUI_PATCH_IQ,
   RRUI_PATCH_BYPASS,
   RRUI_PATCH_DISABLED,
   RRUI_PATCH_SERIAL,
   RRUI_PATCH_SPECTRUM,
   RRUI_PATCH_TEXT,
   RRUI_PATCH_REAL, /* generic sampled real stream, not CV */
   RRUI_PATCH_I,
   RRUI_PATCH_Q,
   RRUI_PATCH_MESSAGE
} rrui_patch_signal_t;
static inline rrui_patch_rgb_t rrui_patch_signal_rgb(rrui_patch_signal_t type) {
   switch (type) {
      case RRUI_PATCH_AUDIO_L:
         return (rrui_patch_rgb_t){.34, .78, .93};
      case RRUI_PATCH_AUDIO_R:
         return (rrui_patch_rgb_t){.73, .48, 1.};
      case RRUI_PATCH_PTT:
         return (rrui_patch_rgb_t){.96, .20, .20};
      case RRUI_PATCH_COS:
         return (rrui_patch_rgb_t){1., .87, .13};
      case RRUI_PATCH_NUMBER:
         return (rrui_patch_rgb_t){.29, .84, .46};
      case RRUI_PATCH_IQ:
         return (rrui_patch_rgb_t){.48, .51, .55};
      case RRUI_PATCH_REAL:
         return (rrui_patch_rgb_t){.18, .76, .72};
      case RRUI_PATCH_I:
         return (rrui_patch_rgb_t){.38, .68, .75};
      case RRUI_PATCH_Q:
         return (rrui_patch_rgb_t){.68, .53, .72};
      case RRUI_PATCH_BYPASS:
         return (rrui_patch_rgb_t){.96, .65, .27};
      case RRUI_PATCH_SERIAL:
         return (rrui_patch_rgb_t){.98, .64, .32};
      case RRUI_PATCH_SPECTRUM:
         return (rrui_patch_rgb_t){.71, .51, .96};
      case RRUI_PATCH_TEXT:
         return (rrui_patch_rgb_t){.70, .83, .86};
      case RRUI_PATCH_MESSAGE:
         return (rrui_patch_rgb_t){.91, .66, .23};
      default:
         return (rrui_patch_rgb_t){.43, .45, .48};
   }
}
static inline rrui_patch_rgb_t rrui_patch_direction_rgb(bool output) {
   return output ? (rrui_patch_rgb_t){.13, .31, .66} : (rrui_patch_rgb_t){.08, .39, .35};
}

/* Toolkit-neutral bounds; clip to the actual component silhouette in a
 * renderer. A GTK, curses, web or other backend can share these dimensions. */
typedef struct {
   double x, y, w, h;
} rrui_patch_rect_t;
static inline rrui_patch_rect_t rrui_patch_io_band(double x, double y, double width, double height, bool output) {
   if (!isfinite(width) || width < 0.) {
      width = 0.;
   }
   if (!isfinite(height) || height < 0.) {
      height = 0.;
   }
   double half = width * .5;
   return (rrui_patch_rect_t){x + (output ? half : 0.), y + height * .52, half, height * .48};
}
/* Uniform port tabs: label text may be measured with Pango, Cairo, DOM,
 * or terminal backends; all placement remains renderer-independent. */
typedef struct {
   rrui_patch_rect_t bounds;
   rrui_patch_rgb_t signal_color, direction_color;
   double label_x, label_y, chevron_x, chevron_y, label_width;
   bool output;
} rrui_patch_port_layout_t;
static inline rrui_patch_port_layout_t rrui_patch_port_layout(double socket_x, double socket_y, double label_advance, rrui_patch_signal_t signal, bool output) {
   if (!isfinite(label_advance) || label_advance < 0.) {
      label_advance = 0.;
   }
   double width = fmax(43., fmin(78., label_advance + 29.));
   double height = 19.;
   double x = socket_x + (output ? -width + 3. : -3.);
   double y = socket_y - height * .5;
   return (rrui_patch_port_layout_t){.bounds = {x, y, width, height},
                                     .signal_color = rrui_patch_signal_rgb(signal),
                                     .direction_color = rrui_patch_direction_rgb(output),
                                     .label_x = output ? x + 4. : x + 20.,
                                     .label_y = y + 3.,
                                     .chevron_x = output ? x + width - 20. : x + 3.,
                                     .chevron_y = y + 13.,
                                     .label_width = width - 26.,
                                     .output = output};
}
/* The wire joins the exact socket center, without visual-only offsets. */
static inline void rrui_patch_wire_mate(double node_x, double node_y, double port_x, double port_y, double *wire_x, double *wire_y) {
   if (wire_x) {
      *wire_x = node_x + port_x;
   }
   if (wire_y) {
      *wire_y = node_y + port_y;
   }
}
/* Geometry shared by drawing and cable hit-testing. */
static inline void rrui_patch_wire_bezier(double x0, double y0, double x1, double y1, double sag, double *cx, double *cy0, double *cy1) {
   if (!isfinite(sag) || sag < 0.) {
      sag = 0.;
   }
   if (sag > 240.) {
      sag = 240.;
   }
   if (cx) {
      *cx = (x0 + x1) * .5;
   }
   if (cy0) {
      *cy0 = y0 + sag;
   }
   if (cy1) {
      *cy1 = y1 + sag;
   }
}
/* Three rightward cable chevrons. Output direction is +1; inputs can
 * mirror them with -1. Return a V-shaped polyline per index (0..2).
 * This is presentation geometry only, never a connection offset. */
static inline void rrui_patch_chevron_points(double x, double y, int direction, unsigned index, double points[6]) {
   double dir = direction < 0 ? -1. : 1.;
   double tip = x - dir * (3. + index * 5.);
   double tail = tip - dir * 4.;
   points[0] = tail;
   points[1] = y - 3.;
   points[2] = tip;
   points[3] = y;
   points[4] = tail;
   points[5] = y + 3.;
}
/* One authoritative connector style, used for BOTH named ports and
 * legacy gain/PCM sockets. The three symbol strokes are separate from
 * the colored tab bounds, hitbox, and wire mating coordinate. The outer
 * stroke protrudes 1/3 of the 8.6-unit glyph beyond the socket edge. */
#define RRUI_PATCH_CONNECTOR_GLYPH_WIDTH 8.6
/* Direction comes from the signal flow through the socket:
 * inputs face into the block, outputs away from it. A left-edge input
 * and a right-edge output both point right; a right-edge input and
 * a left-edge output point left. Never infer direction from side alone. */
static inline int rrui_patch_socket_flow_direction(bool output, bool right_edge) {
   return (output == right_edge) ? 1 : -1;
}
static inline void rrui_patch_connector_chevron_points(double socket_x, double socket_y, bool output, bool right_edge, unsigned index, double points[6]) {
   double direction = (double)rrui_patch_socket_flow_direction(output, right_edge);
   /* The ENTIRE glyph gets only one-third of its width outside
    * either wall. Input-left and output-right may point the same way,
    * but their starting tips must be on different sides of the socket. */
   double inside_tip = right_edge ? RRUI_PATCH_CONNECTOR_GLYPH_WIDTH / 3. : RRUI_PATCH_CONNECTOR_GLYPH_WIDTH * 2. / 3.;
   if (direction < 0.) {
      inside_tip = right_edge ? RRUI_PATCH_CONNECTOR_GLYPH_WIDTH * 2. / 3. : RRUI_PATCH_CONNECTOR_GLYPH_WIDTH / 3.;
   }
   double tip = socket_x + direction * (inside_tip - (double)index * 2.8);
   points[0] = tip - direction * 3.;
   points[1] = socket_y - 3.5;
   points[2] = tip;
   points[3] = socket_y;
   points[4] = tip - direction * 3.;
   points[5] = socket_y + 3.5;
}
/* A wire has exactly ONE endpoint marker, not three. The tip stops
 * beside the connector body so the two symbols do not collide. The
 * direction describes the direction of approach to the destination. */
static inline void rrui_patch_wire_endpoint_points(double socket_x, double socket_y, bool receiving_on_right_edge, double points[6]) {
   /* The wire enters the destination, regardless of its source position.
    * From the left wall it flows right, from the right wall it flows left. */
   double direction = receiving_on_right_edge ? -1. : 1.;
   double tip = socket_x - direction * 3.;
   points[0] = tip - direction * 5.;
   points[1] = socket_y - 3.;
   points[2] = tip;
   points[3] = socket_y;
   points[4] = tip - direction * 5.;
   points[5] = socket_y + 3.;
}
/* One outgoing arrow where a cable leaves its source socket.
 * Unlike the named connector's triple chevrons, this is a single
 * wire-end glyph, facing AWAY from the source block. */
static inline void rrui_patch_wire_source_points(double socket_x, double socket_y, bool source_on_right_edge, double points[6]) {
   double direction = source_on_right_edge ? 1. : -1.;
   double tip = socket_x + direction * 6.;
   points[0] = tip - direction * 5.;
   points[1] = socket_y - 3.;
   points[2] = tip;
   points[3] = socket_y;
   points[4] = tip - direction * 5.;
   points[5] = socket_y + 3.;
}
/* Host-audio blocks have two distinct resource semantics. Physical means
 * an existing device that this process opens; virtual means an exported
 * sink/source this process owns. This classification is toolkit-neutral:
 * GTK, TUI and web editors may all render the same block catalog. */
typedef enum {
   RRUI_PATCH_AUDIO_PHYSICAL = 0,
   RRUI_PATCH_AUDIO_VIRTUAL = 1
} rrui_patch_audio_device_kind_t;
static inline const char *rrui_patch_audio_device_label(rrui_patch_audio_device_kind_t kind) {
   return kind == RRUI_PATCH_AUDIO_VIRTUAL ? "Virtual Device" : "Physical Device";
}
/* Inactive resource visibility is a VIEW policy shared by every
 * patchbay host (GTK client, remote editor, TUI, and embedders).
 * Filtering must never delete the underlying nodes or disconnect wires.
 * A caller can classify "remembered offline" as stale and explicit
 * runtime failures as failed, but both use the same setting. */
#define RRUI_PATCH_SHOW_INACTIVE_LABEL "Show inactive blocks?"
#define RRUI_PATCH_SHOW_INACTIVE_HELP "Show remembered offline/failed blocks with red borders and dashed cables; hiding affects only this view"
static inline bool rrui_patch_block_visible(bool show_inactive, bool stale, bool failed) {
   return show_inactive || (!stale && !failed);
}
/* Shared faceplate tab widths. Measure text but clamp to a single
 * column so opposite socket strips never meet. The 240-unit face has
 * 196.8 units between inset sockets and 240 between outer sockets. */
static inline rrui_patch_port_layout_t rrui_patch_face_port_layout(double socket_x, double socket_y, double label_advance, rrui_patch_signal_t signal,
                                                                   bool output, bool inset, bool full_height) {
   rrui_patch_port_layout_t tab = rrui_patch_port_layout(socket_x, socket_y, label_advance, signal, output);
   const double advance = isfinite(label_advance) ? fmax(0., label_advance) : 0.;
   const double width = inset ? fmax(88., fmin(94., advance + 30.)) :
                                fmax(108., fmin(114., advance + 30.));
   if (inset || tab.bounds.w < width) {
      tab.bounds.x = output ? socket_x - width : socket_x;
      tab.bounds.w = width;
      tab.label_x = tab.bounds.x + (output ? 8. : 23.);
      tab.label_width = width - (output ? 30. : 29.);
      if (output) {
         tab.chevron_x = socket_x - 9.;
      }
   }
   /* Standard PCM faceplates use the same 34px socket strip as the
    * gain-backed UI; crowded controls retain their compact 19px lanes. */
   if (!inset && full_height) {
      tab.bounds.h = 34.;
      tab.bounds.y = socket_y - tab.bounds.h * .5;
      tab.label_y = tab.bounds.y + 10.;
      tab.chevron_y = tab.bounds.y + 20.;
   }
   return tab;
}
/* Input chevrons face inward and output chevrons face outward,
 * whatever side the port occupies. The wire-end arrow points into its
 * destination input. None of these glyphs moves the logical socket. */
#define RRUI_PATCH_CHEVRONS "»»»"
#endif
