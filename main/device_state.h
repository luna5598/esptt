#pragma once

#include "slot_observation.h"
#include "mo_driver_diagnostic.h"

typedef struct {
    uint64_t boot, now;
    mo_slot_view slots[MO_SLOT_COUNT];
    enum limb_result status[MO_SLOT_COUNT];
    slot_recovery recovery[MO_SLOT_COUNT];
    mo_course_view course;
    uint64_t elapsed_ms;
    bool bus_ready, bus_fault;
    mo_board_diagnostics startup;
} device_snapshot;

/* Capture while holding the device lock, then format outside it. */
void device_state_capture(device_snapshot *out, uint64_t boot, uint64_t now,
                          const limb_observations *obs, const mo_board_diagnostics *startup);

typedef bool (*state_write_fn)(void *ctx, const char *chunk);
bool device_state_write(const device_snapshot *state, bool agent_enabled,
                        state_write_fn write, void *ctx);
