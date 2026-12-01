#pragma once

#include "limb_reader.h"
#include "moban_core.h"

/* One polling owner drives both the S31 and desktop versions of this policy.
 * recover must use the independent reset pin and verify the isolated mux.
 * poll returns false for transport errors; node-reported faults live in out. */
typedef struct {
    void *ctx;
    bool (*select)(void *ctx, unsigned slot);
    bool (*recover)(void *ctx);
    bool (*poll)(void *ctx, unsigned slot, limb_reader *reader, limb_poll_result *out);
    /* Optional. Return true only after the requested EN level was applied. */
    bool (*set_power)(void *ctx, unsigned slot, bool on);
} limb_scan_io;

typedef struct {
    limb_reader readers[MO_SLOT_COUNT];
    uint64_t slot_retry_ms[MO_SLOT_COUNT];
    uint64_t bus_retry_ms;
    bool powered_off[MO_SLOT_COUNT];
} limb_scan;

enum scan_event { SCAN_SKIP, SCAN_OBSERVED, SCAN_BUS_DOWN };

/* Record a successful power cut, including the one performed at board startup. */
void limb_scan_powered_off(limb_scan *scan, unsigned slot, uint64_t restore_at_ms);

enum scan_event limb_scan_slot(limb_scan *scan, const limb_scan_io *io, unsigned slot,
                               uint64_t now, limb_poll_result *out);
