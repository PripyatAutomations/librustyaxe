/* SPDX-License-Identifier: MIT
 * Reusable monotonic-clock control operators. No audio, GTK or PTT access.
 * Event counters are monotonic and avoid losing triggers between UI frames.
 */
#ifndef RUSTYAXE_CONTROL_SEQUENCE_H
#define RUSTYAXE_CONTROL_SEQUENCE_H
#include <stdbool.h>
#include <stdint.h>
typedef enum {
   RR_SEQ_EDGE=1, RR_SEQ_DELAY_STRETCH, RR_SEQ_ONESHOT,
   RR_SEQ_WATCHDOG, RR_SEQ_LATCH, RR_SEQ_PULSE
} rr_seq_kind_t;
typedef enum {
   RR_SEQ_IGNORE=0, RR_SEQ_RESTART, RR_SEQ_EXTEND
} rr_seq_retrigger_t;
typedef struct {
   rr_seq_kind_t kind;
   uint32_t on_delay_ms,off_delay_ms,min_on_ms,debounce_ms;
   uint32_t duration_ms,timeout_ms;
   rr_seq_retrigger_t retrigger;
   bool trigger_on_fall; /* DELAY_STRETCH: trigger on falling OUT instead */
} rr_seq_config_t;
typedef struct {
   bool valid,level;
   uint64_t rising,falling,changed,done,expired;
} rr_seq_state_t;
typedef struct {
   rr_seq_config_t config;
   rr_seq_state_t output;
   uint64_t now_ms,deadline_ms,on_since_ms,input_since_ms;
   bool input_seen,input_valid,input_level,raw_valid,raw_level;
   bool pending,active;
} rr_seq_logic_t;
/* A missing/invalid input cannot create a false falling edge. */
bool rr_seq_logic_init(rr_seq_logic_t *node,const rr_seq_config_t *config);
void rr_seq_logic_reset(rr_seq_logic_t *node);
bool rr_seq_logic_configure(rr_seq_logic_t *node,const rr_seq_config_t *config);
/* BOOL input drives EDGE/DELAY_STRETCH. EVENT input drives the remaining
 * operators: trigger = SET/ARM, cancel = RESET/CANCEL, kick = WATCHDOG KICK.
 * No operation may go backwards in monotonic time. */
bool rr_seq_logic_step(rr_seq_logic_t *node,uint64_t now_ms,
                        bool valid,bool level,
                        bool trigger,bool cancel,bool kick);
rr_seq_state_t rr_seq_logic_state(const rr_seq_logic_t *node);
#endif
