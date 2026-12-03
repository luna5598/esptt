#pragma once

/* A nonzero error is the original driver result for the indicated stage. */
enum mo_driver_stage {
    MO_HW_DISABLED, MO_HW_UNCONFIGURED, MO_HW_STARTING, MO_HW_READY, MO_HW_SIMULATED,
    MO_HW_PINS, MO_HW_RESET, MO_HW_I2C, MO_HW_MUX, MO_HW_NODE, MO_HW_POWER,
    MO_HW_TASK, MO_HW_MEMORY, MO_HW_I2S, MO_HW_MODEL, MO_HW_READ, MO_HW_FEED
};

typedef struct {
    enum mo_driver_stage stage;
    int error;
} mo_driver_diagnostic;

typedef struct {
    mo_driver_diagnostic limb_bus, microphone;
} mo_board_diagnostics;
