/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_LEGEND_H
#define RRUI_PATCHBAY_LEGEND_H
#include <librustyui/shape.h>
#include <librustyui/patchbay.style.h>
/* UI-independent help labels. Frontends may translate/reformat them.
 * All examples must use the same silhouettes and colors as real graphs. */
typedef struct {
   rrui_shape_t shape;
   const char *name;
   const char *examples;
} rrui_patch_shape_legend_t;
typedef struct {
   rrui_patch_signal_t signal;
   const char *name;
} rrui_patch_signal_legend_t;
static const rrui_patch_shape_legend_t rrui_patch_shape_legend[] = {
   {RRUI_SHAPE_RECT, "Processor / DSP", "Mixers, resamplers, filters"},       {RRUI_SHAPE_CAPSULE, "Source / Sink", "Devices, transports, audio I/O"},
   {RRUI_SHAPE_MODEM, "Modem / Decoder", "FT8, APRS, WEFAX and other modes"}, {RRUI_SHAPE_UTILITY, "Utility", "Meters, probes, script tools"},
   {RRUI_SHAPE_AND, "Logic / control", "AND, OR, NOT, thresholds"},           {RRUI_SHAPE_THRESHOLD, "Threshold", "Comparators and level gates"}};
static const rrui_patch_signal_legend_t rrui_patch_signal_legend[] = {
   {RRUI_PATCH_AUDIO_L, "Audio left"},       {RRUI_PATCH_AUDIO_R, "Audio right"}, {RRUI_PATCH_PTT, "PTT / boolean"}, {RRUI_PATCH_COS, "COS / carrier"},
   {RRUI_PATCH_NUMBER, "Numeric / control"}, {RRUI_PATCH_IQ, "IQ samples"}, {RRUI_PATCH_REAL, "I or Q samples"}, {RRUI_PATCH_BYPASS, "Bypass"}};
#define RRUI_PATCH_SHAPE_LEGEND_COUNT (sizeof(rrui_patch_shape_legend) / sizeof(rrui_patch_shape_legend[0]))
#define RRUI_PATCH_SIGNAL_LEGEND_COUNT (sizeof(rrui_patch_signal_legend) / sizeof(rrui_patch_signal_legend[0]))
#endif
