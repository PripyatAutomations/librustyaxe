// SPDX-License-Identifier: MIT
#ifndef RRCLIENT_AUDIO_LOGIC_H
#define RRCLIENT_AUDIO_LOGIC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <float.h>
/* Boolean control plane primitives, intentionally independent of audio/GTK.
 * Gate evaluation never authorizes PTT: the downstream interlock remains
 * the sole authority for transmitter keying. */
typedef enum { RR_GATE_AND, RR_GATE_OR, RR_GATE_XOR, RR_GATE_NOT, RR_GATE_NAND, RR_GATE_NOR, RR_GATE_XNOR } rr_gate_kind_t;
typedef struct {
   rr_gate_kind_t kind;
   unsigned inputs;  /* 1 for NOT, 2..32 otherwise */
   unsigned present; /* bitmask of connected and fresh inputs */
   unsigned high;    /* bitmask of asserted inputs */
} rr_gate_state_t;
/* Missing or stale inputs are NOT treated as logical zero; evaluation
 * returns false and forces output low (fail closed). */
bool rr_gate_evaluate(const rr_gate_state_t *gate, bool *output);
/* One pin may receive any number of boolean wires. A pin is asserted if
 * ANY attached wire is high (wired-OR); a gate then applies its operation
 * across its *pins*. Unconnected pins or stale/invalid wire values make
 * the whole evaluation unavailable and force output low, including NOT,
 * NAND and NOR. PTT is ordinary boolean signal data here.
 *
 * The caller owns wires and is responsible for validating pin indexes,
 * preventing combinational feedback cycles and enforcing TX authorization
 * at the eventual physical sink.
 */
typedef struct {
   unsigned pin; /* 0 .. gate.inputs-1 */
   bool valid;   /* false = disconnected/stale/unavailable */
   bool high;
} rr_gate_wire_t;
bool rr_gate_evaluate_wires(rr_gate_kind_t kind, unsigned inputs, const rr_gate_wire_t *wires, size_t wire_count, bool *output);

const char *rr_gate_kind_name(rr_gate_kind_t kind);
bool rr_gate_kind_parse(const char *name, rr_gate_kind_t *out);
/* Numeric threshold/comparator. Boundaries are inclusive: min <= value <= max.
 * Each numeric pin may override its configured constant. Unconnected min
 * defaults to 0; unconnected max defaults to +INFINITY (no upper bound).
 * The optional boolean signal pin enables comparison (unconnected = true).
 * Connected pins whose data is stale/invalid fail LOW, even for NOT/NAND-like
 * downstream logic. The validity return indicates whether output is usable. */
typedef struct {
   double value, min, max;
   bool value_valid; /* The numeric INPUT pin is required. */
   bool min_connected, min_valid;
   bool max_connected, max_valid;
   bool signal_connected, signal_valid, signal_high;
   bool invert;                                      /* Property default; XORed with active INVERT pin. */
   bool invert_connected, invert_valid, invert_high; /* Optional boolean input. */
} rr_threshold_state_t;
/* Constant TRUE/FALSE outputs for reusable control blocks; independent
 * of a comparator's own input validity. */
bool rr_logic_constant(bool high);
rr_threshold_state_t rr_threshold_default(void);
bool rr_threshold_evaluate(const rr_threshold_state_t *state, bool *output);
/* Virtual electrical signal convention. Existing arbitrary-unit NUMBER pins
 * (Hz, dB, etc.) are NOT voltages until explicitly converted by their owner.
 * A constant is held without allocating a PCM buffer. Sample streams are
 * synchronous with the consumer's clock; the host handles resampling.
 * All storage is borrowed for the duration of processing. */
#define RR_VOLTAGE_LOW 0.0
#define RR_VOLTAGE_HIGH 10.0
#define RR_VOLTAGE_LOGIC_THRESHOLD 5.0

typedef struct {
   bool valid;
   double constant;
   const float *samples;
   size_t sample_count;
   double scale; /* sample value * scale = virtual volts */
} rr_voltage_signal_t;

static inline rr_voltage_signal_t rr_voltage_constant(bool valid, double volts) {
   return (rr_voltage_signal_t){.valid = valid && isfinite(volts), .constant = isfinite(volts) ? volts : 0.0, .scale = 1.0};
}
static inline rr_voltage_signal_t rr_voltage_boolean(bool valid, bool high) {
   return rr_voltage_constant(valid, valid && high ? RR_VOLTAGE_HIGH : RR_VOLTAGE_LOW);
}
/* Explicit mono lane, not an interleaved PCM frame array. */
static inline rr_voltage_signal_t rr_voltage_samples(const float *samples, size_t count, double scale) {
   return (rr_voltage_signal_t){.valid = samples && count && isfinite(scale), .samples = samples, .sample_count = count, .scale = scale};
}
static inline rr_voltage_signal_t rr_voltage_pcm(const float *samples, size_t count) {
   return rr_voltage_samples(samples, count, RR_VOLTAGE_HIGH);
}
static inline bool rr_voltage_read(const rr_voltage_signal_t *signal, size_t index, double *volts) {
   if (!volts) {
      return false;
   }
   *volts = RR_VOLTAGE_LOW;
   if (!signal || !signal->valid || (signal->samples && index >= signal->sample_count)) {
      return false;
   }
   double value = signal->samples ? signal->samples[index] * signal->scale : signal->constant;
   if (!isfinite(value)) {
      return false;
   }
   *volts = value;
   return true;
}
/* Invalid input explicitly deasserts, even when a previous state was high.
 * For ordinary gates use identical on/off thresholds; a Schmitt input can
 * retain its state between distinct boundaries. This is not TX authorization. */
static inline bool rr_voltage_logic(double volts, bool valid, double off, double on, bool *high) {
   if (!high) {
      return false;
   }
   if (!valid || !isfinite(volts) || !isfinite(off) || !isfinite(on) || off > on) {
      *high = false;
      return false;
   }
   if (volts >= on) {
      *high = true;
   } else if (volts <= off) {
      *high = false;
   }
   return true;
}
typedef struct {
   unsigned pin;
   rr_voltage_signal_t signal;
} rr_voltage_wire_t;

/* Sample-accurate AND/OR/XOR/NOT/NAND/NOR/XNOR, with the same wired-OR
 * multiplicity and missing-input rules as the scalar graph. Constant-only
 * patches return one constant; sampled inputs use caller-provided scratch.
 * Scratch must not overlap any input. On failure the result is invalid low;
 * scratch (if supplied) is silenced. No allocation, locks or hardware I/O. */
static inline bool rr_gate_evaluate_voltage_block(rr_gate_kind_t kind, unsigned inputs,
                                                   const rr_voltage_wire_t *wires, size_t wire_count,
                                                   double threshold, size_t frames, float *scratch,
                                                   rr_voltage_signal_t *result) {
   if (!result) {
      return false;
   }
   *result = rr_voltage_boolean(false, false);
   if ((unsigned)kind > RR_GATE_XNOR || (kind == RR_GATE_NOT ? inputs != 1 : inputs < 2 || inputs > 32) ||
       !isfinite(threshold) || !frames || !wires || !wire_count) {
      goto fail;
   }
   bool sampled = false;
   unsigned present = 0;
   for (size_t w = 0; w < wire_count; w++) {
      const rr_voltage_signal_t *signal = &wires[w].signal;
      if (wires[w].pin >= inputs || !signal->valid ||
          (signal->samples && (signal->sample_count < frames || !isfinite(signal->scale)))) {
         goto fail;
      }
      present |= 1u << wires[w].pin;
      sampled |= signal->samples != NULL;
   }
   const unsigned expected = inputs == 32 ? ~0u : (1u << inputs) - 1u;
   if (present != expected || (sampled && !scratch)) {
      goto fail;
   }
   /* NOT doubles as the unipolar CV inverter. For a shared input,
    * take the highest voltage (the analogue equivalent of wired OR).
    * Clamp at the CV rails; missing/invalid input still fails low.
    * The Boolean evaluator below is unchanged for the other gates. */
   if (kind == RR_GATE_NOT) {
      double inverted = RR_VOLTAGE_LOW;
      for (size_t i = 0; i < (sampled ? frames : 1); i++) {
         double input = RR_VOLTAGE_LOW;
         for (size_t w = 0; w < wire_count; w++) {
            double value;
            if (!rr_voltage_read(&wires[w].signal, i, &value)) {
               goto fail;
            }
            input = fmax(input, value);
         }
         inverted = RR_VOLTAGE_HIGH - fmin(input, RR_VOLTAGE_HIGH);
         if (sampled) {
            scratch[i] = (float)inverted;
         }
      }
      *result = sampled ? rr_voltage_samples(scratch, frames, 1.0) : rr_voltage_constant(true, inverted);
      return true;
   }
   bool high = false;
   for (size_t i = 0; i < (sampled ? frames : 1); i++) {
      rr_gate_state_t gate = {.kind = kind, .inputs = inputs, .present = present};
      for (size_t w = 0; w < wire_count; w++) {
         double value;
         if (!rr_voltage_read(&wires[w].signal, i, &value)) {
            goto fail;
         }
         if (value >= threshold) {
            gate.high |= 1u << wires[w].pin;
         }
      }
      if (!rr_gate_evaluate(&gate, &high)) {
         goto fail;
      }
      if (sampled) {
         scratch[i] = high ? RR_VOLTAGE_HIGH : RR_VOLTAGE_LOW;
      }
   }
   *result = sampled ? rr_voltage_samples(scratch, frames, 1.0) : rr_voltage_boolean(true, high);
   return true;
fail:
   if (scratch) {
      for (size_t i = 0; i < frames; i++) {
         scratch[i] = 0.0f;
      }
   }
   return false;
}

/* Shared sample-rate multiplication. Unipolar mode is a VCA (0..10 V),
 * bipolar mode is a ring modulator (-10..10 V). Control is clamped to the
 * selected range. Invalid control data mutes the entire block; nonfinite
 * carrier samples are silenced individually. Caller supplies interleaved normalized PCM; in-place is allowed
 * except that control.samples must not alias output. */
static inline bool rr_voltage_modulate(const rr_voltage_signal_t *control, const float *input,
                                       float *output, size_t frames, unsigned channels, bool bipolar) {
   if (!output || !channels || frames > SIZE_MAX / sizeof(float) / channels) {
      return false;
   }
   bool valid = input && control && control->valid &&
                (!control->samples || control->sample_count >= frames);
   for (size_t i = 0; valid && i < frames; i++) {
      double volts;
      valid = rr_voltage_read(control, i, &volts);
      if (!valid) {
         break;
      }
      const double minimum = bipolar ? -RR_VOLTAGE_HIGH : RR_VOLTAGE_LOW;
      float gain = volts <= minimum ? (bipolar ? -1.0f : 0.0f) :
                   volts >= RR_VOLTAGE_HIGH ? 1.0f : (float)(volts / RR_VOLTAGE_HIGH);
      for (unsigned ch = 0; ch < channels; ch++) {
         const float sample = input[i * channels + ch];
         output[i * channels + ch] = gain && isfinite(sample) ? sample * gain : 0.0f;
      }
   }
   if (!valid) {
      for (size_t i = 0; i < frames * channels; i++) {
         output[i] = 0.0f;
      }
   }
   return valid;
}

static inline bool rr_voltage_vca(const rr_voltage_signal_t *control, const float *input,
                                  float *output, size_t frames, unsigned channels) {
   return rr_voltage_modulate(control, input, output, frames, channels, false);
}

/* Four-quadrant multiplier (ring modulator): +/-10 V gives +/-unity.
 * Use rr_voltage_pcm() for a normalized mono modulating audio stream.
 * 0 V silences, negative voltage reverses polarity. Stereo carrier channels
 * share the same modulator; no rectification or DC offset is applied.
 * Streams must already share a clock and frame origin. No stale-buffer
 * reuse, resampling or allocation occurs here. Same aliasing rules as VCA. */
static inline bool rr_voltage_ringmod(const rr_voltage_signal_t *modulator, const float *carrier,
                                      float *output, size_t frames, unsigned channels) {
   return rr_voltage_modulate(modulator, carrier, output, frames, channels, true);
}

/* Render a mono virtual voltage signal into normalized PCM. Explicit affine
 * mapping allows 0/10 V logic to remain unipolar (offset 0, gain 1) or to
 * become a bipolar square wave (offset -1, gain 2). Offset is in normalized
 * PCM units, applied after scaling. Invalid input mutes the entire output.
 * Source samples and output must not overlap except for exact in-place use. */
static inline bool rr_voltage_render_pcm(const rr_voltage_signal_t *signal, float *output,
                                         size_t frames, double gain, double offset) {
   if (!output || frames > SIZE_MAX / sizeof(*output)) {
      return false;
   }
   bool valid = isfinite(gain) && isfinite(offset) && signal && signal->valid &&
                (!signal->samples || signal->sample_count >= frames);
   for (size_t i = 0; valid && i < frames; i++) {
      double volts;
      valid = rr_voltage_read(signal, i, &volts);
      if (!valid) {
         break;
      }
      const double value = (volts / RR_VOLTAGE_HIGH) * gain + offset;
      if (!isfinite(value)) {
         valid = false;
         break;
      }
      output[i] = value < -1.0 ? -1.0f : value > 1.0 ? 1.0f : (float)value;
   }
   if (!valid) {
      for (size_t i = 0; i < frames; i++) {
         output[i] = 0.0f;
      }
   }
   return valid;
}

/* A polymorphic electrical socket carries Boolean (0/10 V), scalar CV,
 * or sampled voltage. Audio promotion depends on the negotiated clock,
 * NOT on whether the current buffer happens to be valid or present.
 * A nonzero clock_id identifies a scheduler clock domain, not a pin name.
 * Equal sample rates alone do not imply synchronization. */
typedef struct {
   uint32_t rate_hz;       /* zero for an unclocked scalar */
   uint64_t clock_id;
   uint64_t first_frame;   /* frame origin in this clock domain */
} rr_voltage_clock_t;

typedef struct {
   rr_voltage_clock_t clock;
   rr_voltage_signal_t signal;
} rr_voltage_stream_t;

static inline bool rr_voltage_clock_merge(rr_voltage_clock_t *out, rr_voltage_clock_t input) {
   if (!out || (input.rate_hz == 0) != (input.clock_id == 0) ||
       (out->rate_hz == 0) != (out->clock_id == 0)) {
      return false;
   }
   if (!input.rate_hz) {
      return true;
   }
   if (!out->rate_hz) {
      *out = input;
      return true;
   }
   return out->rate_hz == input.rate_hz && out->clock_id == input.clock_id &&
          out->first_frame == input.first_frame;
}

static inline bool rr_voltage_stream_has_data(const rr_voltage_stream_t *stream, size_t frames) {
   return stream && stream->signal.valid &&
          (stream->clock.rate_hz ? stream->signal.samples && stream->signal.sample_count >= frames
                                 : !stream->signal.samples);
}

typedef struct {
   unsigned pin;
   rr_voltage_stream_t stream;
} rr_voltage_stream_wire_t;

#define RR_VOLTAGE_STREAM_MAX_WIRES 128u

/* Common gate executor for scalar and audio-rate sockets. Scalar wires
 * broadcast across the block; any clocked wire promotes the output.
 * Even a constant result from clocked inputs remains a sampled stream.
 * A missing buffer invalidates output without demoting its clock.
 * Mismatched clocks/origins must be resolved by the host, never by
 * reusing a previous buffer. Scratch has frames entries and no aliases. */
static inline bool rr_voltage_stream_gate(rr_gate_kind_t kind, unsigned inputs,
                                           const rr_voltage_stream_wire_t *wires, size_t wire_count,
                                           double threshold, size_t frames, float *scratch,
                                           rr_voltage_stream_t *out) {
   if (!out) {
      return false;
   }
   *out = (rr_voltage_stream_t){.signal = rr_voltage_boolean(false, false)};
   bool valid = wires && wire_count && wire_count <= RR_VOLTAGE_STREAM_MAX_WIRES && frames;
   rr_voltage_wire_t values[RR_VOLTAGE_STREAM_MAX_WIRES];
   if (!valid) {
      goto fail;
   }
   for (size_t i = 0; i < wire_count; i++) {
      if (!rr_voltage_clock_merge(&out->clock, wires[i].stream.clock)) {
         goto fail;
      }
      valid &= rr_voltage_stream_has_data(&wires[i].stream, frames);
      values[i] = (rr_voltage_wire_t){.pin = wires[i].pin, .signal = wires[i].stream.signal};
   }
   if (!valid) {
      goto fail;
   }
   return rr_gate_evaluate_voltage_block(kind, inputs, values, wire_count, threshold, frames, scratch, &out->signal);
fail:
   if (scratch && frames <= SIZE_MAX / sizeof(*scratch)) {
      for (size_t i = 0; i < frames; i++) {
         scratch[i] = 0.f;
      }
   }
   return false;
}

typedef enum {
   RR_VOLTAGE_ADD, RR_VOLTAGE_SUBTRACT, RR_VOLTAGE_MULTIPLY
} rr_voltage_math_t;

/* Shared CV arithmetic / audio modulation. Multiplication is normalized
 * by 10 V (10 V is unity, -10 V is inverted unity), preserving the
 * virtual voltage scale. No implicit clipping: only the eventual PCM
 * conversion saturates. Both scalar and sampled inputs are supported.
 * Out scratch contains raw volts and must not alias either input. */
static inline bool rr_voltage_stream_math(rr_voltage_math_t operation,
                                           const rr_voltage_stream_t *a, const rr_voltage_stream_t *b,
                                           size_t frames, float *scratch, rr_voltage_stream_t *out) {
   if (!out) {
      return false;
   }
   *out = (rr_voltage_stream_t){.signal = rr_voltage_constant(false, 0.)};
   if (!a || !b || !rr_voltage_clock_merge(&out->clock, a->clock) ||
       !rr_voltage_clock_merge(&out->clock, b->clock) || !frames ||
       (unsigned)operation > RR_VOLTAGE_MULTIPLY ||
       !rr_voltage_stream_has_data(a, frames) || !rr_voltage_stream_has_data(b, frames) ||
       (out->clock.rate_hz && !scratch)) {
      goto fail;
   }
   size_t count = out->clock.rate_hz ? frames : 1;
   for (size_t i = 0; i < count; i++) {
      double av, bv;
      if (!rr_voltage_read(&a->signal, i, &av) || !rr_voltage_read(&b->signal, i, &bv)) {
         goto fail;
      }
      double value = operation == RR_VOLTAGE_ADD ? av + bv :
                     operation == RR_VOLTAGE_SUBTRACT ? av - bv : (av / RR_VOLTAGE_HIGH) * bv;
      if (!isfinite(value) || (out->clock.rate_hz && fabs(value) > FLT_MAX)) {
         goto fail;
      }
      if (out->clock.rate_hz) {
         scratch[i] = (float)value;
      } else {
         out->signal = rr_voltage_constant(true, value);
      }
   }
   if (out->clock.rate_hz) {
      out->signal = rr_voltage_samples(scratch, frames, 1.);
   }
   return true;
fail:
   if (scratch && frames <= SIZE_MAX / sizeof(*scratch)) {
      for (size_t i = 0; i < frames; i++) {
         scratch[i] = 0.f;
      }
   }
   return false;
}
#endif
