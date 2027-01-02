/* SPDX-License-Identifier: MIT */
/* Optional GTK3 patchbay renderer (library header, no RustyRig dependencies).
 * Node/port view structures, layout and hit-testing are host-independent.
 * Graph execution, persistence, permissions and actual signal routing stay
 * with the embedding application. Implementation:
 *    #include <librustyui/gtk.patchbay.render-impl.h>
 * from exactly one translation unit, or use the packaged GTK renderer object.
 */
#ifndef RRUI_GTK_PATCHBAY_RENDER_H
#define RRUI_GTK_PATCHBAY_RENDER_H
#include <gtk/gtk.h>
#include <math.h>
#include <librustyui/patchbay.trunk.h>
#include <librustyui/patchbay.wire.h>
#include <librustyui/patchbay.style.h>
#include <string.h>
#include <librustyui/schematic.h>
void rr_gtk_graph_set_wire_style(gboolean rackbay, rrui_wire_style_t style);
rrui_wire_style_t rr_gtk_graph_wire_style(gboolean rackbay);
/* Aesthetic cable droop in logical canvas units, not part of DSP routing. */
void rr_gtk_graph_set_wire_sag(double sag);
double rr_gtk_graph_wire_sag(void);
/* Shadows are canvas-only. Block size is the soft-edge radius; wire size scales the cable
 * stroke; offset translates BOTH x and y down/right in logical pixels.
 * Size 0 disables that shadow; neither setting changes hit testing. */
void rr_gtk_graph_set_shadows(double block_size, double block_offset,
                              double wire_size, double wire_offset);
void rr_gtk_graph_get_shadows(double *block_size, double *block_offset,
                              double *wire_size, double *wire_offset);
/* Global runtime switch for every GTK patchbay view. Disabling shadows
 * preserves the saved size/offset controls and never alters graph state. */
void rr_gtk_graph_set_shadows_enabled(gboolean enabled);
gboolean rr_gtk_graph_shadows_enabled(void);
/* Optional Eurorack-inspired faceplates. Purely visual: same graph ports,
 * hit testing, signal colors and permissions as the regular patchbay. */
void rr_gtk_graph_set_rackbay_style(gboolean enabled);
gboolean rr_gtk_graph_rackbay_style(void);
/* Shared six-unit row rails, with five-unit mounting area.
 * Width and height are logical canvas dimensions. */
void rr_gtk_graph_rack_rails(cairo_t *cr, double width, double height,
                              double first_row_y);
/* Caller-supplied appearance settings; RustyUI does not read a host config.
 * NULL selects the standard hybrid theme and normal decoration strength.
 * Call on the GTK owner thread before rendering, when host settings change. */
void rr_gtk_graph_set_appearance(const char *block_style, const char *decoration_level);
/* Presentation-only typography: independent of canvas zoom and graph state.
 * Shared by Local and Remote; valid values are 0.75..1.50 in 0.05 steps.
 * The host owns persistence; never serialize this into routing documents. */
void rr_gtk_graph_set_text_scale(double scale);
double rr_gtk_graph_text_scale(void);
/* Canvas theme is explicit and independent of GTK's global CSS theme. */
void rr_gtk_graph_set_rackbay_label_theme(const char *font, const char *tape_hex, const char *ink_hex);
typedef enum {
   RR_GTK_GRAPH_NORMAL,
   RR_GTK_GRAPH_BYPASS,
   RR_GTK_GRAPH_CONTROL,
   RR_GTK_GRAPH_COS,   /* carrier/synchronization indication, not PTT */
   RR_GTK_GRAPH_NUMBER /* numeric modulation/control input */
} rr_gtk_graph_edge_kind_t;
typedef enum { RR_GTK_GRAPH_IO_BOTH = 0, RR_GTK_GRAPH_IO_SOURCE, RR_GTK_GRAPH_IO_SINK } rr_gtk_graph_io_t;
/* Node silhouette, separate from signal type or the application's backend.
 * Defaults to RECT for zero-initialized nodes. Gate polarity is represented
 * with a visual bubble, without changing the red boolean signal type. */
typedef enum {
   RR_GTK_GRAPH_SHAPE_RECT = 0,
   RR_GTK_GRAPH_SHAPE_AND,
   RR_GTK_GRAPH_SHAPE_NAND,
   RR_GTK_GRAPH_SHAPE_OR,
   RR_GTK_GRAPH_SHAPE_NOR,
   RR_GTK_GRAPH_SHAPE_XOR,
   RR_GTK_GRAPH_SHAPE_XNOR,
   RR_GTK_GRAPH_SHAPE_NOT,
   RR_GTK_GRAPH_SHAPE_THRESHOLD,
   RR_GTK_GRAPH_SHAPE_UTILITY,
   RR_GTK_GRAPH_SHAPE_CAPSULE,
   RR_GTK_GRAPH_SHAPE_MODEM
} rr_gtk_graph_shape_t;

/* Named pin placement for forthcoming typed control nodes. The legacy
 * audio pin coordinates are unchanged; keep routing/hit testing in sync. */
typedef enum {
   RR_GTK_GRAPH_SIGNAL_AUDIO,
   RR_GTK_GRAPH_SIGNAL_NUMBER,
   RR_GTK_GRAPH_SIGNAL_BOOLEAN,
   RR_GTK_GRAPH_SIGNAL_IQ, /* complex sample stream, never PCM */
   RR_GTK_GRAPH_SIGNAL_SERIAL,
   RR_GTK_GRAPH_SIGNAL_SPECTRUM,
   RR_GTK_GRAPH_SIGNAL_TEXT,
   RR_GTK_GRAPH_SIGNAL_REAL,
   RR_GTK_GRAPH_SIGNAL_MESSAGE /* addressed event, not PCM/serial/text */
} rr_gtk_graph_signal_t;
/* Graph/trunk signal catalog IDs are wire-neutral, not DSP payloads.
 * Keep these numeric values aligned with rr_signal_type_t (checked by CI).
 * The renderer must not include or link the RustyScript runtime. */
typedef enum {
   RRUI_GTK_SIGNAL_ANY = 0,
   RRUI_GTK_SIGNAL_BOOL = 1,
   RRUI_GTK_SIGNAL_NUMBER = 2,
   RRUI_GTK_SIGNAL_PCM = 3,
   RRUI_GTK_SIGNAL_SERIAL = 4,
   RRUI_GTK_SIGNAL_SPECTRUM = 5,
   RRUI_GTK_SIGNAL_STRING = 6,
   RRUI_GTK_SIGNAL_IQ = 7,
   RRUI_GTK_SIGNAL_REAL = 8,
   RRUI_GTK_SIGNAL_MIDI = 9,
   RRUI_GTK_SIGNAL_MESSAGE = 0x10
} rrui_gtk_trunk_signal_t;
/* Renderer-only semantic role values. The stable numeric IDs match the
 * control-signal schema but the painter need not include the script runtime. */
typedef enum {
   RRUI_GTK_PORT_ROLE_GENERIC = 0,
   RRUI_GTK_PORT_ROLE_PTT = 1,
   RRUI_GTK_PORT_ROLE_COS = 2
} rrui_gtk_port_role_t;
typedef enum {
   RR_GTK_GRAPH_PORT_COLOR_DEFAULT = 0,
   RR_GTK_GRAPH_PORT_COLOR_I,
   RR_GTK_GRAPH_PORT_COLOR_Q
} rr_gtk_graph_port_color_t;
static inline rr_gtk_graph_port_color_t rr_gtk_graph_port_color_variant(rr_gtk_graph_signal_t signal, const char *name) {
   if (signal != RR_GTK_GRAPH_SIGNAL_REAL || !name) {
      return RR_GTK_GRAPH_PORT_COLOR_DEFAULT;
   }
   if (!g_ascii_strcasecmp(name, "I")) {
      return RR_GTK_GRAPH_PORT_COLOR_I;
   }
   if (!g_ascii_strcasecmp(name, "Q")) {
      return RR_GTK_GRAPH_PORT_COLOR_Q;
   }
   return RR_GTK_GRAPH_PORT_COLOR_DEFAULT;
}
typedef struct {
   const char *name;
   rr_gtk_graph_signal_t signal;
   gboolean output;
   double x, y;       /* offsets from node's top-left; use shared node geometry */
   gboolean disabled; /* Grey socket; patchable if allow_inactive_patch is set.
                       * Appended to preserve existing positional initializers. */
   gboolean unbound;  /* Trunk spare: neutral but wire-hit-testable. */
   guint role;        /* Semantic signal role; COS must not look like PTT. */
   guint32 socket_id; /* Stable typed socket identity, 0 for legacy ports. */
   /* Optional live Boolean observation, independent of the socket's
    * name, role, compatibility, and disabled flag. */
   gboolean show_boolean_state, boolean_valid, boolean_high;
   gboolean gain_slider; /* Explicit slider-bearing socket gets tall strip. */
   gboolean allow_inactive_patch; /* Permanently wired socket; grey while source unavailable. */
   rr_gtk_graph_port_color_t color_variant; /* Visual-only I/Q component identity; signal remains REAL. */
   char value_text[24]; /* Optional host-supplied live numeric readback; never a socket ID. */
   /* Optional headless rr_signal_port_contract_t.accepted_types projection.
    * Bit N represents RR_SIGNAL_* type N; zero means an ordinary fixed
    * type. An orange rim marks multiple advertised types but grants no
    * wiring permission. Host validation owns per-wire negotiation. */
   uint32_t accepted_types;
   /* Optional visual PCM lane for trunk proxies whose printed caption is
    * a remote block:pin rather than literally L/R. 0=derive from caption,
    * 1=left, 2=right; never changes the signal or connector contract. */
   guint8 pcm_lane;
} rr_gtk_graph_port_t;

/* Shared visual classification, not a connection authorization decision.
 * Do not infer a PTT command from ordinary Boolean/status/control pins. */
static inline guint rr_gtk_graph_port_role(const rr_gtk_graph_port_t *p) {
   if (!p || p->signal != RR_GTK_GRAPH_SIGNAL_BOOLEAN) {
      return RRUI_GTK_PORT_ROLE_GENERIC;
   }
   if (p->role || !p->name) {
      return p->role;
   }
   if (!g_ascii_strcasecmp(p->name, "COS")) {
      return RRUI_GTK_PORT_ROLE_COS;
   }
   if (!g_ascii_strcasecmp(p->name, "PTT") ||
       !g_ascii_strcasecmp(p->name, "PTT IN") ||
       !g_ascii_strcasecmp(p->name, "PTT OUT") ||
       !g_ascii_strcasecmp(p->name, "PTT INPUT") ||
       !g_ascii_strcasecmp(p->name, "PTT OUTPUT") ||
       !g_ascii_strcasecmp(p->name, "AUTHORIZED")) {
      return RRUI_GTK_PORT_ROLE_PTT;
   }
   return RRUI_GTK_PORT_ROLE_GENERIC;
}
static inline rrui_patch_signal_t rr_gtk_graph_port_style(const rr_gtk_graph_port_t *p) {
   if (!p || p->unbound || p->disabled) {
      return RRUI_PATCH_DISABLED;
   }
   switch (p->signal) {
      case RR_GTK_GRAPH_SIGNAL_BOOLEAN:
         return rr_gtk_graph_port_role(p) == RRUI_GTK_PORT_ROLE_COS ? RRUI_PATCH_COS :
                rr_gtk_graph_port_role(p) == RRUI_GTK_PORT_ROLE_PTT ? RRUI_PATCH_PTT : RRUI_PATCH_NUMBER;
      case RR_GTK_GRAPH_SIGNAL_NUMBER: return RRUI_PATCH_NUMBER;
      case RR_GTK_GRAPH_SIGNAL_SERIAL: return RRUI_PATCH_SERIAL;
      case RR_GTK_GRAPH_SIGNAL_SPECTRUM: return RRUI_PATCH_SPECTRUM;
      case RR_GTK_GRAPH_SIGNAL_TEXT: return RRUI_PATCH_TEXT;
      case RR_GTK_GRAPH_SIGNAL_MESSAGE: return RRUI_PATCH_MESSAGE;
      case RR_GTK_GRAPH_SIGNAL_IQ: return RRUI_PATCH_IQ;
      case RR_GTK_GRAPH_SIGNAL_REAL:
         return p->color_variant == RR_GTK_GRAPH_PORT_COLOR_I ? RRUI_PATCH_I :
                p->color_variant == RR_GTK_GRAPH_PORT_COLOR_Q ? RRUI_PATCH_Q : RRUI_PATCH_REAL;
      case RR_GTK_GRAPH_SIGNAL_AUDIO: {
         if (p->pcm_lane)
            return p->pcm_lane == 2 ? RRUI_PATCH_AUDIO_R : RRUI_PATCH_AUDIO_L;
         /* Trunk captions include the peer block ID (block:pin).
          * Color by the actual remote socket, not the block-name prefix. */
         const char *name = p->name ? p->name : "";
         const char *pin = strrchr(name, ':');
         pin = pin ? pin + 1 : name;
         return !g_ascii_strcasecmp(pin,"R") ||
                !g_ascii_strcasecmp(pin,"R IN") ||
                !g_ascii_strcasecmp(pin,"R OUT") ||
                !g_ascii_strcasecmp(pin,"RIGHT") ||
                !g_ascii_strcasecmp(pin,"FR") ||
                !g_ascii_strcasecmp(pin,"SR") ?
                RRUI_PATCH_AUDIO_R : RRUI_PATCH_AUDIO_L;
      }
   }
   return RRUI_PATCH_DISABLED;
}

/* Shared semantic pin spacing: reserve one row per socket on each side,
 * irrespective of pin type, and let node_height() grow around the final
 * coordinates. Call before drawing AND hit-testing on the same inventory. */
static inline void rr_gtk_graph_ports_space_evenly(rr_gtk_graph_port_t *ports,
                                                   guint count,double first_y,double gap) {
   if(!ports || !isfinite(first_y) || !isfinite(gap) || gap<=0.) return;
   guint inputs=0,outputs=0;
   for(guint i=0;i<count;i++) {
      /* Disabled sockets still occupy their stable row: a live health/
       * codec transition must never move other pins or their cables. */
      ports[i].y=first_y+gap*(ports[i].output ? outputs++ : inputs++);
   }
}

/* Script-authored Rackbay face controls. Metadata only until a typed
 * property adapter supplies readback and authorized writes. */
typedef enum { RR_GTK_RACK_KNOB, RR_GTK_RACK_SLIDER, RR_GTK_RACK_METER, RR_GTK_RACK_SWITCH, RR_GTK_RACK_LED, RR_GTK_RACK_TEXT } rr_gtk_rack_control_kind_t;
typedef struct {
   const char *label, *property;
   rr_gtk_rack_control_kind_t kind;
   double minimum, maximum;
   double value; /* Live graph snapshot value. */
   gboolean bound, writable;
} rr_gtk_rack_control_t;
typedef struct {
   double x, y;
   const char *title, *subtitle, *detail;
   gboolean selected, failed, stale, deleted, bypass_pins, hidden; /* View-only filtering. */
   gboolean network_transport; /* Host-classified remote/network boundary; visual only. */
   gboolean notch_status;  /* Draw the Auto-notch LED/measurement face, not a generic LED. */
   gboolean notch_active;
   double notch_center_hz, notch_width_hz;
   guint notch_count;
   struct { double hz, width_hz; guint mode, hold_ms; gboolean active, observed; } notch_tracks[6];
   gboolean stereo_pins, fwdsp, gain_pins;
   gboolean ports_only;         /* Additional backend endpoint on an existing visual block. */
   gboolean ptt_pin, ptt_input; /* Digital control pins, distinct from PCM. */
   gboolean cos_pin, cos_input; /* Yellow COS outputs and compatible control inputs. */
   rr_gtk_graph_io_t io;
   rr_gtk_graph_shape_t shape;       /* Optional: zero preserves old rectangle. */
   const rr_gtk_graph_port_t *ports; /* Optional borrowed port array. */
   guint port_count;
   guint8 rack_finish;                         /* 0 slate, 1 silver, 2 copper, 3 blue; view only. */
   const rr_gtk_rack_control_t *rack_controls; /* Borrowed per-draw metadata. */
   guint rack_control_count;
   guint trunk_rows; /* Zero for ordinary blocks; dynamic height for trunks. */
   /* Runtime observation, never a routing/edit permission. Zero means that
    * the host has no observation; do not imply readiness from a saved wire. */
   guint8 runtime_led; /* 0 unknown, 1 ready, 2 opening, 3 failed, 4 idle/off */
   /* Header icon to the left of the block name: 0 unknown, 1 healthy
    * green check, 2 degraded/undesirable conversion yellow !,
    * 3 failed/excessive latency red !, 4 inactive neutral, 5 waiting green check.
    * Hosts classify telemetry; the renderer never guesses PCM health. */
   guint8 health_icon;
   const rrui_schematic_spec_t *schematic; /* Borrowed symbol/pin metadata; optional. */
   const char *label_tape; /* Optional user label; stable routing ID remains title. */
   /* Optional host-provided PCM observation. Shared UI footer is reserved
    * even for processors/sinks without gain sliders or generic PCM sockets. */
   gboolean pcm_stats, pcm_stats_known; /* Known zero errors remain numeric. */
   gboolean pcm_direct; /* Direct worker delivery, not a mixer queue. */
   gboolean pcm_input_frames_known, pcm_output_frames_known;
   guint64 pcm_input_frames, pcm_output_frames; /* Actual PCM frames, not network packets. */
   /* Encoded media frames accepted by the network TX path; not PCM samples,
    * not transport ACKs. Only display when the host measured the count. */
   gboolean network_frames_sent_known;
   guint64 network_frames_sent;
   gboolean network_frames_received_known;
   guint64 network_frames_received;
   guint32 pcm_queue_ms;
   guint64 pcm_dropped_frames, pcm_underruns;
   /* Host-observed queue envelope, measured over snapshot updates. No
    * extra buffering or DSP scheduling changes are implied by this UI. */
   gboolean pcm_queue_range_known;
   guint32 pcm_queue_min_ms, pcm_queue_max_ms;

   /* A compound/IC symbol is a presentation type, not a separate stream
    * processor. Its real external pins come from the ordinary typed ports. */
   gboolean compound_symbol;
   double compound_height; /* Minimum face height for supplemental controls/ports. */
   const rrs_patch_compound_face_control_t *face_controls; /* borrowed */
   guint face_control_count;
   double face_values[RRS_PATCH_COMPOUND_MAX_CONTROLS];
   gboolean face_bound[RRS_PATCH_COMPOUND_MAX_CONTROLS];
   /* Borrowed stable identity for virtual sockets painted on one faceplate. */
   const char *route_group;
} rr_gtk_graph_node_t;
typedef enum { RR_GTK_GRAPH_PIN_DEFAULT, RR_GTK_GRAPH_PIN_LEFT, RR_GTK_GRAPH_PIN_RIGHT } rr_gtk_graph_pin_t;
typedef struct {
   unsigned from, to;
   rr_gtk_graph_edge_kind_t kind;
   rr_gtk_graph_pin_t src_pin, dst_pin;
   guint8 control_pin;   /* RR_GTK_GRAPH_NUMBER: oscillator property input 0..2 */
   gboolean exact_ports; /* Both named socket indexes are exact. */
   guint16 from_port, to_port;
   gboolean exact_from, exact_to; /* One-sided exact port, e.g. a trunk. */
   gboolean trunk_pair; /* Visual-only thick A/B link; never an executable cable. */
   gboolean pending; /* Requested cable not confirmed by the live graph. */
} rr_gtk_graph_edge_t;
rrui_wire_route_t rr_gtk_graph_wire_route(const rr_gtk_graph_node_t *nodes, guint count, const rr_gtk_graph_edge_t *edges, guint edge_count, guint index);
/* Observe the exact painted, undashed centerline in canvas coordinates.
 * The callback may copy the path; it must not retain the Cairo context.
 * Signal type and backend ownership are deliberately irrelevant to picking. */
typedef void (*rr_gtk_graph_wire_path_fn)(guint index, cairo_t *cr, gpointer user);
double rr_gtk_graph_wire_path_distance(const cairo_path_t *flat, double x, double y);
void rr_gtk_graph_draw_foreground_observe(cairo_t *cr, const rr_gtk_graph_node_t *nodes,
   guint count, const rr_gtk_graph_edge_t *edges, guint edge_count,
   rr_gtk_graph_wire_path_fn observe, gpointer user);
void rr_gtk_graph_draw_cables_observe(cairo_t *cr, const rr_gtk_graph_node_t *nodes,
   guint count, const rr_gtk_graph_edge_t *edges, guint edge_count,
   rr_gtk_graph_wire_path_fn observe, gpointer user);
gint rr_gtk_graph_pick_wire(const rr_gtk_graph_node_t *nodes, guint count,
   const rr_gtk_graph_edge_t *edges, guint edge_count, const gboolean *eligible,
   double x, double y, double tolerance);
/* Generous shared faceplate dimensions. Paint, hit-testing, auto-layout
 * and wire geometry all use the same logical bounds. */
/* Rackbay modules occupy integral 40px rack units; a 5U faceplate
 * leaves 1U between the repeating 6U mounting rails. */
#define RRUI_GTK_RACK_UNIT_H 40.
#define RRUI_GTK_RACK_ROW_H (6. * RRUI_GTK_RACK_UNIT_H)
static inline double rrui_gtk_rack_snap_y(double y, double origin) {
   return origin + round((y - origin) / RRUI_GTK_RACK_UNIT_H) * RRUI_GTK_RACK_UNIT_H;
}
#define RR_GTK_GRAPH_NODE_W RRUI_TRUNK_BLOCK_WIDTH
/* The standard faceplate has more breathing room. LV2, PTT-bearing,
 * multi-port and telemetry-heavy blocks grow beyond this baseline. */
#define RR_GTK_GRAPH_NODE_H 184
#define RR_GTK_GRAPH_COMPACT_H 168
/* Panel layout follows the final typed socket, never a fixed location.
 * Shared between height, paint and canvas bounds for every host frontend. */
static inline double rr_gtk_graph_status_panel_y(const rr_gtk_graph_node_t *node) {
   double y = 132.;
   if (node && node->ports) {
      for (guint i = 0; i < node->port_count && i < 256; i++) {
         const rr_gtk_graph_port_t *port = &node->ports[i];
         if ((port->disabled && !port->allow_inactive_patch) ||
             !isfinite(port->y) || port->y < 0. || port->y > 2048.)
            continue;
         y = MAX(y, port->y + 28.);
      }
   }
   return y;
}
/* Ordinary rectangular modules can wrap captions without shifting sockets.
 * Keep specialized panels, mounted controls and PTT bottom pins on their
 * existing layout contracts. Use the same test for painting and bounds. */
static inline double rr_gtk_graph_caption_header_end(const rr_gtk_graph_node_t *node) {
   double end = 67.;
   if (node && node->ports && node->port_count) {
      end = 76.;
      for (guint i = 0; i < node->port_count && i < 256; i++) {
         const rr_gtk_graph_port_t *p = &node->ports[i];
         if (isfinite(p->y) && p->y >= 0. && p->y < 2048.) {
            end = MIN(end, p->y - (p->gain_slider ? 17. : 9.5) - 3.);
         }
      }
   }
   return end;
}
static inline gboolean rr_gtk_graph_wrap_captions(const rr_gtk_graph_node_t *node) {
   return node && node->shape == RR_GTK_GRAPH_SHAPE_RECT &&
          !node->trunk_rows && !node->notch_status && !node->ptt_pin &&
          !node->ptt_input && !rr_gtk_graph_rackbay_style() &&
          !(node->title && g_str_has_prefix(node->title, "proc.lv2.")) &&
          rr_gtk_graph_caption_header_end(node) >= 56.;
}
/* Small PCM modules use one compact telemetry line. This includes
 * both explicit typed-port blocks and legacy implicit L/R faceplates. */
static inline gboolean rr_gtk_graph_compact_pcm_face(const rr_gtk_graph_node_t *node) {
   return node && node->shape == RR_GTK_GRAPH_SHAPE_RECT &&
      !node->fwdsp && !node->notch_status && !node->ptt_pin &&
      !node->ptt_input && !node->trunk_rows &&
      (node->gain_pins || (node->ports && node->port_count)) &&
      !rr_gtk_graph_rackbay_style() &&
      !(node->label_tape && *node->label_tape);
}
#define RR_GTK_GRAPH_PIN_L_Y 80.
#define RR_GTK_GRAPH_PIN_R_Y 116.
#define RR_GTK_GRAPH_PIN_MONO_Y 98.
/* Height follows the equipment's actual face controls. LV2 processors
 * reserve a bottom parameter lane; PCM telemetry and additional ports
 * expand the body rather than squeezing labels into existing rows. */
static inline double rr_gtk_graph_node_height(const rr_gtk_graph_node_t *node) {
   if (node && node->trunk_rows) {
      double height = RRUI_TRUNK_HEADER_HEIGHT + node->trunk_rows * RRUI_TRUNK_ROW_HEIGHT + RRUI_TRUNK_FOOTER_HEIGHT;
      if(node->compound_height>height) height=node->compound_height;
      return rr_gtk_graph_rackbay_style()
         ? ceil(height / RRUI_GTK_RACK_UNIT_H) * RRUI_GTK_RACK_UNIT_H : height;
   }
   /* Auto-notch has two PCM/control socket rows PLUS live measurement and
    * LED readouts. Keep the base face at the normal expanded height, then
    * let its status panel and telemetry determine any additional space. */
   double height = node && node->notch_status ? (double)RR_GTK_GRAPH_NODE_H : node && ((node->title &&
                   (g_str_has_prefix(node->title, "proc.lv2.") || (!g_strcmp0(node->title, "A/B Switch") || !g_strcmp0(node->title, "Switch, A/B, Audio")))) ||
                   node->notch_status)
                      ? RR_GTK_GRAPH_NODE_H : RR_GTK_GRAPH_COMPACT_H;
   /* Ordinary named-port faceplates do not need the legacy fixed-height
    * control envelope. Preserve specialized and shaped modules, and let
    * the actual socket rows and footer establish the minimum height. */
   const gboolean compact_ports = rr_gtk_graph_compact_pcm_face(node) &&
      height == RR_GTK_GRAPH_COMPACT_H;
   if (compact_ports) {
      height = 120.;
   }
   /* A physical multichannel card may expose up to eight playback lanes.
    * Grow its face to fit the final socket row; the normal stereo blocks
    * remain 168px high. Drawing, picking and wire endpoints share this. */
   gboolean mute_input = FALSE;
   double lowest_input = 0., lowest_port = 0.;
   for (guint i = 0; node && node->ports && i < node->port_count && i < 256; i++) {
      const rr_gtk_graph_port_t *port = &node->ports[i];
      const double y = port->y;
      if (y > 0. && y < 2048. && y + 23. > height)
         height = y + 23.;
      if (y > 0. && y < 2048.) lowest_port = MAX(lowest_port,y);
      if (!port->output && y > 0. && y < 2048.)
         lowest_input = MAX(lowest_input, y);
      if (!port->output && port->signal == RR_GTK_GRAPH_SIGNAL_BOOLEAN &&
          port->name && !g_ascii_strcasecmp(port->name, "MUTE"))
         mute_input = TRUE;
   }
   /* Status panels are ordinary content below all sockets. The same
    * height is consumed by paint, hit tests, layout and selection. */
   if (node && node->notch_status)
      height = MAX(height, rr_gtk_graph_status_panel_y(node) + 86.);
   /* PTT sockets occupy the lower control lane. Keep the face tall enough
    * that the renderer's bottom pin and the editor's hit geometry agree. */
   if (node && (node->ptt_pin || node->ptt_input)) {
      height = MAX(height, (double)RR_GTK_GRAPH_NODE_H);
      /* PCM statistics occupy the final three footer rows. Give the
       * independent PTT socket its own row above them instead of painting
       * the red PTT tab over queue/frame telemetry. */
      if (node->pcm_stats)
         height = MAX(height, (double)RR_GTK_GRAPH_NODE_H + 32.);
   }
   /* PCM diagnostics occupy their own footer row, below all typed sockets
    * and any additional status panel. Geometry is common to painting, cable
    * endpoints, selection and placement. */
   if (node && node->pcm_stats) {
      double occupied = node->notch_status
         ? rr_gtk_graph_status_panel_y(node) + 86.
         : lowest_port + 23.;
      if (compact_ports) {
         if ((!node->ports || !node->port_count) && node->gain_pins) {
            lowest_port = node->stereo_pins ? RR_GTK_GRAPH_PIN_R_Y :
                                             RR_GTK_GRAPH_PIN_MONO_Y;
         }
         /* One compact telemetry line sits below the socket face. */
         occupied = lowest_port + 35.;
         height = MAX(height, occupied);
      } else {
         /* Larger modules retain the two-line diagnostic footer. */
         height = MAX(height, occupied + 31.);
      }
   }
   /* MUTE-bearing sources need a clear header, control row and bottom
    * metadata lane. The same height is used for hits, wires and drawing. */
   if (mute_input) {
      height = MAX(height, compact_ports ? lowest_input + 52. :
                   MAX((double)RR_GTK_GRAPH_NODE_H, lowest_input + 52.));
   }
   /* A bounded two-line description lane below the final socket. Reserve
    * it from geometry, not live strings: status updates never resize faces.
    * Gain readbacks on legacy PCM faces extend below the implicit pins. */
   if (rr_gtk_graph_wrap_captions(node) &&
       ((node->ports && node->port_count) || node->pcm_stats)) {
      const double content_bottom = node->ports && node->port_count
         ? lowest_port + 23. : 142.;
      /* A sufficiently deep header already has room for three short
       * caption rows. Do not reserve a second description lane by default. */
      /* Compact named-port blocks keep their description in the header
       * when that lane is available. Do not reserve another full detail
       * panel below the sockets; it makes simple playback/decoder faces
       * disproportionately tall. The painter omits detail if no lane fits. */
      const gboolean reserve_detail = !compact_ports;
      if (reserve_detail) {
         height = MAX(height, content_bottom + 32. + (node->pcm_stats ? 40. : 8.));
      }
   }
   /* Some faces project additional sockets through supplemental nodes
    * (e.g. output switches). Honor their minimum height for ordinary
    * blocks too, before text scaling, telemetry and rack rounding. */
   if (node && node->compound_height > height)
      height = node->compound_height;
   /* Enlarged wrapped captions can use a second bottom text lane without
    * moving saved sockets. Height is common to painting, picking, cabling,
    * collision avoidance and automatic layout. Geometry is view-only. */
   if (node && rr_gtk_graph_wrap_captions(node) &&
       rr_gtk_graph_text_scale() > 1.) {
      height += ceil((rr_gtk_graph_text_scale() - 1.) * 64.);
   }
   /* Reserve a separate frame-count lane even before the first measured
    * frame. A telemetry update must never move the pins or resize a block. */
   if (node && node->pcm_stats) {
      height += compact_ports ? 24. : 12.;
   }
   /* Height must agree between drawing, hit testing and wire geometry. */
   if (rr_gtk_graph_rackbay_style())
      height = ceil(height / RRUI_GTK_RACK_UNIT_H) * RRUI_GTK_RACK_UNIT_H;
   return height;
}
/* Drag bounds must reserve the tallest visible face, not merely the common
 * baseline. This covers notch panels and blocks with many typed ports. */
static inline double rr_gtk_graph_max_node_height(const rr_gtk_graph_node_t *nodes,
                                                   guint count) {
   double height = RR_GTK_GRAPH_NODE_H;
   for (guint i = 0; nodes && i < count; i++) {
      if (!nodes[i].hidden) {
         height = MAX(height, rr_gtk_graph_node_height(&nodes[i]));
      }
   }
   return height;
}
/* Raised port rows for shaped/utility blocks. Leave a readable header
 * above the first socket even on a 5-input comparator. */
/* Match the 23%-77% straight side of the Utility silhouette:
 * legacy rows 20..92 map to 38..116 within the 168px face. */
#define RR_GTK_GRAPH_PORT_Y(legacy_y) (38. + ((legacy_y) - 20.) * 1.08)
/* Adapt the shared librustyui trunk snapshot to normal GTK graph nodes.
 * Caller retains both snapshot and ports through the draw/hit pass. */
gboolean rr_gtk_graph_trunk_node(const rrui_trunk_block_t *trunk, rr_gtk_graph_node_t *node, rr_gtk_graph_port_t *ports, guint capacity);
/* One reusable GTK properties dialog for either end of a paired trunk.
 * Host owns persistence and handles the resulting value through its graph
 * model; no RustyRig-specific code lives in the dialog. */
gboolean rr_gtk_graph_trunk_label_edit(GtkWindow *parent, const char *label,
                                       char output[RRS_PATCH_TRUNK_LABEL_MAX]);
/* Draw a shape-independent block silhouette and reusable typed pins.
 * Shape helpers do not infer wiring or mutate processing/control state. */
void rr_gtk_graph_shape_path(cairo_t *cr, rr_gtk_graph_shape_t shape, double x, double y, double width, double height);
gboolean rr_gtk_graph_shape_contains(rr_gtk_graph_shape_t shape, double local_x, double local_y);
/* Return standard geometry for a comparator (five input, two output pins).
 * Caller owns the returned pointer only as a borrowed, static reference. */
const rr_gtk_graph_port_t *rr_gtk_graph_threshold_ports(guint *count);
/* Shared soundboard pin geometry for painting and pointer hit testing. */
const rr_gtk_graph_port_t *rr_gtk_graph_soundboard_ports(guint *count);
const rr_gtk_graph_port_t *rr_gtk_graph_utility_ports(char kind, guint *count);
const rr_gtk_graph_port_t *rr_gtk_graph_find_port(const rr_gtk_graph_port_t *ports, guint count, gboolean output, rr_gtk_graph_signal_t signal,
                                                  unsigned ordinal);
/* Generic patchbay compatibility predicate for app- and plugin-supplied
 * ports. Exact types only: NUMBER->BOOL requires an explicit threshold
 * adapter; SERIAL/TEXT/IQ never silently turn into audio or GPIO. Role PTT
 * additionally requires an authorized host-defined connection policy.
 * This is a UI preflight, not an authorization or execution decision. */
gboolean rr_gtk_graph_ports_compatible(const rr_gtk_graph_port_t *source,
                                       const rr_gtk_graph_port_t *target);
/* Visual-only drag affordance, never a routing plan or an authorization
 * decision. A local/remote editor supplies the node index, pin direction
 * and direction-relative pin ordinal used by the normal hit tester.
 * Modes: 0 off, 1 candidate socket halo, 2 dashed ghost cables, 3 both. */
void rr_gtk_graph_draw_pin_suggestions(cairo_t *cr,
                                      const rr_gtk_graph_node_t *nodes,
                                      guint node_count,
                                      guint origin_index,
                                      gboolean origin_output,
                                      guint origin_ordinal,
                                      guint mode);


void rr_gtk_graph_typed_port_draw(cairo_t *cr, double x, double y, rr_gtk_graph_signal_t signal, gboolean output);
/* A named chevron socket whose logical terminal is exactly (x,y).
 * Useful for standalone sign/PTT blocks without a graph-node wrapper. */
void rr_gtk_graph_named_port_draw(cairo_t *cr, double x, double y, rr_gtk_graph_signal_t signal, gboolean output, const char *name);

/* Identical wrapping action/drawing toolbar for both patchbays.
 * The caller supplies the actions and handlers, never custom flowbox CSS. */
GtkWidget *rr_gtk_graph_toolbar_new(void);
/* Shared Add > Annotations palette. Actions 0..6 select a drawing tool,
 * 7 edits the pen color, 8 edits the stroke width. */
GtkWidget *rr_gtk_graph_annotations_menu(GtkWidget *parent, GCallback activate, gpointer user);
/* One annotation toolbox UI and gestures for both routing editors.
 * Handlers operate on each editor's own marks/model. */
void rr_gtk_graph_annotation_toolbar(GtkFlowBox *flow, const GdkRGBA *color, double width, GCallback tool_changed, GCallback color_changed,
                                     GCallback width_changed, GPtrArray *children);
/* Both patchbays use the same rectangular/titled node and cable painter;
 * graph topology and its persistent ownership remain client/server-specific. */
/* Shared GTK menu construction for Client and Srv Routing Add menus.
 * The application chooses actions; menu construction stays identical. */
GtkWidget *rr_gtk_graph_menu_category(GtkWidget *parent, const char *label);
GtkWidget *rr_gtk_graph_menu_item(GtkWidget *parent, const char *label, GCallback callback, gpointer user);
/* Shared pointer hit testing for interactive client and server patchbays.
 * Pins are picked before block bodies. This uses exactly the named port
 * coordinates rendered by rr_gtk_graph_draw, avoiding UI-specific hitboxes. */
typedef struct {
   guint node, port;
   gboolean on_port;
} rr_gtk_graph_hit_t;
gboolean rr_gtk_graph_hit(const rr_gtk_graph_node_t *nodes, guint count, double x, double y, double radius, rr_gtk_graph_hit_t *hit);
/* Normalize either drag direction before handing it to a host adapter.
 * A spare trunk socket borrows its direction from the concrete peer;
 * the host still validates page, route and authorization. */
gboolean rr_gtk_graph_wire_pair(const rr_gtk_graph_node_t *nodes, guint count,
   rr_gtk_graph_hit_t a, rr_gtk_graph_hit_t b,
   rr_gtk_graph_hit_t *source, rr_gtk_graph_hit_t *destination);
/* Common nearest terminal geometry. A competing socket can win even
 * if the host ultimately rejects its signal type; never snap through it. */
static inline double rr_gtk_graph_port_distance(double node_x, double node_y,
   const rr_gtk_graph_port_t *port, double x, double y) {
   if (!port || (port->disabled && !port->allow_inactive_patch)) return INFINITY;
   return hypot(node_x + port->x - x, node_y + port->y - y);
}
/* Pick the actual nearest socket, before checking its type. At low zoom
 * the snap circles overlap; first-match selection can choose PCM over Q
 * or PTT over another Boolean. Direction ordinals count all sockets,
 * including temporarily disabled ones, so their identity never shifts. */
static inline gint rr_gtk_graph_nearest_port(const rr_gtk_graph_port_t *ports, guint count,
   double node_x, double node_y, double x, double y, double radius,
   guint *ordinal, double *distance) {
   gint hit = -1;
   double best = radius;
   for (guint i = 0; ports && i < count; i++) {
      const double d = rr_gtk_graph_port_distance(node_x, node_y, &ports[i], x, y);
      if (isfinite(d) && d <= best && (hit < 0 || d < best)) {
         hit = (gint)i;
         best = d;
      }
   }
   if (hit >= 0) {
      if (ordinal) {
         *ordinal = 0;
         for (gint i = 0; i < hit; i++) {
            if (ports[i].output == ports[hit].output) {
               (*ordinal)++;
            }
         }
      }
      if (distance) {
         *distance = best;
      }
   }
   return hit;
}
/* Transactional block shove: selected boxes translate as a rigid group.
 * Collisions displace neighbors recursively in the drag direction.
 * On failure (wall/invalid geometry), no box is changed. This is a pure
 * geometry operation: callers own persistence and audio graph wiring. */
typedef struct {
   double x, y, w, h;
   gboolean selected, hidden;
} rr_gtk_graph_shove_box_t;
gboolean rr_gtk_graph_shove(rr_gtk_graph_shove_box_t *boxes, guint count, double dx, double dy, double gap, double limit_x, double limit_y);
/* Layout is shared by local and remote patchbays. Arrange connected
 * components in left-to-right layers with clear aisles for patch cords.
 * Hidden nodes do not consume space. View coordinates only; the caller
 * decides when and how to persist them. */
void rr_gtk_graph_auto_layout(rr_gtk_graph_node_t *nodes, guint node_count, const rr_gtk_graph_edge_t *edges, guint edge_count, double column_gap,
                              double row_gap);
/* Compatibility for old custom wire painters. Endpoint lettering belongs
 * exclusively in hover information, never on the canvas. */
static inline void rr_gtk_graph_wire_az_mark(cairo_t *cr, double x, double y,
                                             const char *letter, gboolean inactive) {
   (void)cr; (void)x; (void)y; (void)letter; (void)inactive;
}
static inline void rr_gtk_graph_wire_az(cairo_t *cr, double ax, double ay,
                                         double zx, double zy, gboolean inactive) {
   (void)cr; (void)ax; (void)ay; (void)zx; (void)zy; (void)inactive;
}
/* Pointer-free view objects make it safe to render snapshots produced by other domains. Call on GTK's owning thread only. */
void rr_gtk_graph_draw(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
/* Foreground cable order for the server patchbay: nodes, then cables, then sockets. */
void rr_gtk_graph_draw_highlight(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
void rr_gtk_graph_draw_highlight_indices(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes,
                                         const rr_gtk_graph_edge_t *edges, guint n_edges,
                                         const guint *indices, guint n_indices);
/* Composite hosts paint all shadows once before any foreground modules. */
/* Wire-only shadow pass for supplemental cables in a composite view. */
void rr_gtk_graph_draw_wire_shadow_layer(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
void rr_gtk_graph_draw_shadow_layer(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
void rr_gtk_graph_draw_foreground(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
/* Paint only live cables atop an existing graph without repainting blocks.
 * Supports one exact named-port endpoint and one legacy PCM socket. */
void rr_gtk_graph_draw_cables(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
/* Identical audio-graph blocks with top-input / bottom-output signal flow. */
void rr_gtk_graph_draw_vertical(cairo_t *cr, const rr_gtk_graph_node_t *nodes, guint n_nodes, const rr_gtk_graph_edge_t *edges, guint n_edges);
#endif
