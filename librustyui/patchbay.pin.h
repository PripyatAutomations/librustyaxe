/* SPDX-License-Identifier: MIT */
#ifndef RRUI_PATCHBAY_PIN_H
#define RRUI_PATCHBAY_PIN_H
/* Headless pin metadata shared by GTK, TUI and server inspectors.
 * This header never approves a connection: call rr_signal_contract_resolve
 * and then the host graph's authorization/execution check. */
#include <rustyscript/signal.gate.h>
#include <stddef.h>
#include <stdint.h>

static inline const char *rrui_patch_pin_type_name(rr_signal_type_t type) {
   switch (type) {
      case RR_SIGNAL_BOOL: return "BOOL";
      case RR_SIGNAL_NUMBER: return "CV";
      case RR_SIGNAL_PCM: return "PCM";
      case RR_SIGNAL_SERIAL: return "SERIAL";
      case RR_SIGNAL_SPECTRUM: return "SPECTRUM";
      case RR_SIGNAL_STRING: return "TEXT";
      case RR_SIGNAL_IQ: return "IQ";
      case RR_SIGNAL_REAL: return "REAL";
      case RR_SIGNAL_MIDI: return "MIDI";
      default: return "UNBOUND";
   }
}
/* Deterministic accepted-type caption, e.g. [PCM|MIDI].
 * Returns false on invalid contracts or insufficient buffer; never truncates.
 * An invalid/unspecified ANY contract is not presented as connectable. */
static inline bool rrui_patch_pin_types_caption(
   const rr_signal_port_contract_t *contract, char *dest, size_t capacity) {
   const uint32_t mask = rr_signal_contract_types(contract);
   if (!mask || !dest) return false;
   /* Size first: insufficient space must not leave a partial caption. */
   size_t needed = 3; /* '[' + ']' + NUL */
   unsigned count = 0;
   for (unsigned type = RR_SIGNAL_BOOL; type <= RR_SIGNAL_MIDI; ++type) {
      if (!(mask & RR_SIGNAL_TYPE_BIT(type))) continue;
      if (count++) needed++;
      for (const char *p = rrui_patch_pin_type_name((rr_signal_type_t)type);
           *p; ++p) needed++;
   }
   if (needed > capacity) return false;
   size_t used = 0;
   dest[used++] = '[';
   count = 0;
   for (unsigned type = RR_SIGNAL_BOOL; type <= RR_SIGNAL_MIDI; ++type) {
      if (!(mask & RR_SIGNAL_TYPE_BIT(type))) continue;
      if (count++) dest[used++] = '|';
      for (const char *p = rrui_patch_pin_type_name((rr_signal_type_t)type);
           *p; ++p) dest[used++] = *p;
   }
   dest[used++] = ']';
   dest[used] = 0;
   return true;
}
#endif
