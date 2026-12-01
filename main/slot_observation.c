#include "slot_observation.h"

static const char *const link_names[] = {"offline","empty","pending","unsupported",
    "foreign_binding","bad_frame","link_fault","invalid_sample","unchanged","sample","channel_fault","bus_unavailable","power_cycling"};

const char *mo_link_name(enum limb_result result)
{
    return link_names[result];
}

static void record_fault(slot_recovery *r, unsigned slot, uint64_t now, enum limb_result cause)
{
    if (r->tip != MO_NO_TIP && !r->complete) {
        r->has_reply = false;
        return;
    }
    const mo_slot_view *previous = mo_slot(slot);
    if (previous->sample_count) {
        *r = (slot_recovery){.tip = (enum mo_tip)previous->tip, .cause = cause, .detected_ms = now};
    }
}

void mo_observe_bus_fault(limb_observations *obs, uint64_t now)
{
    obs->bus_ready = false;
    obs->bus_fault = true;
    /* No slot identity can be confirmed during an upstream outage. Retire the
     * old action targets and pause an active course until the user resumes it. */
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) {
        record_fault(&obs->recovery[i], i, now, LIMB_BUS_UNAVAILABLE);
        mo_set_tip(i, MO_NO_TIP, now);
        obs->status[i] = LIMB_BUS_UNAVAILABLE;
    }
}

void mo_observe_slot(limb_observations *obs, uint64_t boot, unsigned slot, uint64_t now,
                     const limb_poll_result *poll)
{
    if (slot >= MO_SLOT_COUNT) return;
    obs->bus_ready = true;
    obs->bus_fault = false;
    obs->status[slot] = poll->result;
    slot_recovery *r = &obs->recovery[slot];
    if (poll->replaced) {
        *r = (slot_recovery){0};
        mo_set_tip(slot, MO_NO_TIP, now);
    }
    bool present = poll->result == LIMB_NEW_SAMPLE || poll->result == LIMB_UNCHANGED ||
                   poll->result == LIMB_NO_SAMPLE;
    enum mo_tip tip = MO_NO_TIP;
    if (present) {
        switch (poll->sample.type) {
        case LIMB_TEMP_HUM: tip = MO_THERMOMETER; break;
        case LIMB_DISTANCE: tip = MO_RANGEFINDER; break;
        }
    }
    if (poll->result == LIMB_LINK_FAULT || poll->result == LIMB_CHANNEL_FAULT ||
        poll->result == LIMB_BAD_FRAME) {
        record_fault(r, slot, now, poll->result);
    } else if (r->tip != MO_NO_TIP && r->tip != tip) {
        /* An empty, re-probing, foreign or different accessory ends attribution. */
        *r = (slot_recovery){0};
    } else if (r->tip != MO_NO_TIP && !r->complete && !r->has_reply) {
        r->has_reply = true;
        r->reply_ms = now;
    }
    if (mo_set_tip(slot, tip, now) != MO_OK || tip == MO_NO_TIP) return;
    if (poll->result == LIMB_UNCHANGED) return;
    uint16_t age = poll->sample.age_ms;
    if (poll->result == LIMB_NO_SAMPLE || age > now || age > mo_max_sample_age(tip)) {
        mo_invalidate(slot);
        return;
    }
    uint32_t gen = mo_slot(slot)->generation;
    int rc;
    if (tip == MO_RANGEFINDER)
        rc = mo_distance_sample(boot, slot, gen, now - age, poll->sample.a);
    else
        rc = mo_sample(boot, slot, gen, now - age, poll->sample.a, (uint32_t)poll->sample.b);
    if (rc == MO_OK && r->has_reply && !r->complete) {
        r->completed_ms = now;
        r->complete = true;
    }
}
