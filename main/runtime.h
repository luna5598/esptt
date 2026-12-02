#pragma once

#include "device_state.h"

void device_init(void);
void device_bus_report(mo_driver_diagnostic status);
void device_mic_report(mo_driver_diagnostic status);
void device_bus_fault(void);
void device_observe(unsigned slot, const limb_poll_result *poll);
void device_snapshot_read(device_snapshot *out);
int device_course_action(enum mo_action action, uint64_t boot, unsigned slot, uint32_t gen, uint32_t run);
