/* SPDX-License-Identifier: MIT */
#ifndef RRS_SCRIPT_BLOCK_H
#define RRS_SCRIPT_BLOCK_H
#include "runtime.h"
#include "patchbay.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* One VM and one pin namespace per graph block instance. All methods must be
 * called on the script execution context, never from the audio callback. */
typedef struct rrs_script_block rrs_script_block_t;
typedef enum { RRS_SCRIPT_PIN_INPUT=1, RRS_SCRIPT_PIN_OUTPUT=2 } rrs_script_pin_dir_t;
typedef struct {
   const char *name;
   rrs_script_pin_dir_t direction;
   rrs_type_t type; /* BOOL, INT, FLOAT only for control pins */
   uint32_t port_id; /* Explicit stable module-local ID; 0 for legacy names. */
   const char *label; /* Display text, independent of the routing key. */
} rrs_script_pin_t;
/* An output is delivered through the host's graph routing queue. Borrowed
 * value remains valid only for this callback. No implicit PTT or TX access. */
typedef void (*rrs_script_block_output_fn)(const char *instance, const char *pin,
                                          const rrs_value_t *value, void *user);
rrs_script_block_t *rrs_script_block_new(const char *instance, const char *source,
                                       rrs_script_block_output_fn output, void *user);
void rrs_script_block_free(rrs_script_block_t *block);
const char *rrs_script_block_id(const rrs_script_block_t *block);
size_t rrs_script_block_pin_count(const rrs_script_block_t *block);
bool rrs_script_block_pin(const rrs_script_block_t *block, size_t index, rrs_script_pin_t *pin);
bool rrs_script_block_input(rrs_script_block_t *block, const char *pin, const rrs_value_t *value);
const rrs_value_t *rrs_script_block_value(const rrs_script_block_t *block, const char *pin);
const char *rrs_script_block_error(const rrs_script_block_t *block);
/* Attach instance-defined pins as a regular graph node. This is an atomic
 * topology edit: failures remove the partially-created node. It does not
 * start the VM or forward PCM on an audio thread. */
bool rrs_script_block_attach(rrs_patch_graph_t *graph, const char *id,
                             const rrs_script_block_t *block, double x, double y);
/* Convert a delivered graph control value into one isolated block.pin event.
 * The host supplies only matching destination-node cables to this function. */
bool rrs_script_block_receive(rrs_script_block_t *block,
                              const rrs_patch_link_t *link, rrs_patch_value_t value);

#endif
