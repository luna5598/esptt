#ifndef MOBAN_SLOT_OBSERVATION_H
#define MOBAN_SLOT_OBSERVATION_H

#include "limb_reader.h"
#include "moban_core.h"

/* Monotonic host timestamps. A nonempty tip identifies a timed outage.
 * reply_ms begins with the first verified reply after the latest interruption. */
typedef struct {
    uint64_t detected_ms, reply_ms, completed_ms;
    enum mo_tip tip;
    enum limb_result cause;
    bool has_reply, complete;
} slot_recovery;

typedef struct {
    enum limb_result status[MO_SLOT_COUNT];
    slot_recovery recovery[MO_SLOT_COUNT];
    bool bus_ready, bus_fault;
} limb_observations;

void mo_observe_slot(limb_observations *obs, uint64_t boot, unsigned slot, uint64_t now,
                     const limb_poll_result *poll);
void mo_observe_bus_fault(limb_observations *obs, uint64_t now);
const char *mo_link_name(enum limb_result result);

#endif
