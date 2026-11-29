#undef NDEBUG
#include <assert.h>
#include "slot_observation.h"

static void check_recovery_timing(void)
{
    limb_observations obs = {0};
    slot_recovery *r = &obs.recovery[2];
    const uint64_t start = (uint64_t)UINT32_MAX + 1000;
    const limb_poll_result good = {.result=LIMB_NEW_SAMPLE, .sample={.type=LIMB_DISTANCE, .a=410}};
    const limb_poll_result fault = {.result=LIMB_LINK_FAULT};
    limb_poll_result reply = good;
    mo_init(17);
    mo_observe_slot(&obs, 17, 2, start - 1, &good);
    mo_observe_slot(&obs, 17, 2, start, &fault);
    assert(r->cause == LIMB_LINK_FAULT && r->detected_ms == start && !r->has_reply);
    mo_observe_bus_fault(&obs, start + 500);
    assert(!obs.bus_ready && obs.bus_fault && r->detected_ms == start);
    assert(obs.recovery[0].tip == MO_NO_TIP);

    reply.result = LIMB_UNCHANGED; /* Recovered register access, same baseline. */
    mo_observe_slot(&obs, 17, 2, start + 600, &reply);
    assert(obs.bus_ready && r->has_reply && r->reply_ms == start + 600 && !r->complete);
    mo_observe_slot(&obs, 17, 2, start + 650, &fault);
    assert(!r->has_reply && r->detected_ms == start);
    reply.result = LIMB_NO_SAMPLE;
    mo_observe_slot(&obs, 17, 2, start + 1200, &reply);
    reply.result = LIMB_NEW_SAMPLE;
    reply.sample.age_ms = MO_DISTANCE_FRESH_MS + 1;
    mo_observe_slot(&obs, 17, 2, start + 1260, &reply);
    assert(r->reply_ms == start + 1200 && !r->complete);
    mo_observe_slot(&obs, 18, 2, start + 1270, &good); /* Core rejected the boot ID. */
    assert(!r->complete);
    mo_observe_slot(&obs, 17, 2, start + 1280, &good);
    mo_observe_slot(&obs, 17, 2, start + 1400, &good);
    assert(r->complete && r->completed_ms - r->detected_ms == 1280);
    assert(r->completed_ms - r->reply_ms == 80);

    mo_observe_bus_fault(&obs, start + 1500);
    assert(r->cause == LIMB_BUS_UNAVAILABLE && r->detected_ms == start + 1500 && !r->complete);
    reply = good;
    reply.replaced = true;
    mo_observe_slot(&obs, 17, 2, start + 1600, &reply);
    assert(r->tip == MO_NO_TIP && mo_slot(2)->has_sample);
    mo_observe_slot(&obs, 17, 2, start + 1700, &fault);
    reply = (limb_poll_result){.result=LIMB_EMPTY_SLOT};
    mo_observe_slot(&obs, 17, 2, start + 1750, &reply);
    assert(r->tip == MO_NO_TIP);
}

int main(void)
{
    limb_observations obs = {0};
    mo_init(17);
    limb_poll_result poll = {.result = LIMB_NEW_SAMPLE,
        .sample = {.type = LIMB_DISTANCE, .a = 90, .age_ms = MO_DISTANCE_FRESH_MS}};
    mo_observe_slot(&obs, 17, 0, 1000, &poll);
    const mo_slot_view *s = mo_slot(0);
    assert(s->tip == MO_RANGEFINDER && s->sampled_ms == 750 && mo_sample_fresh(s, 1000));
    uint32_t gen = s->generation;
    poll.result = LIMB_UNCHANGED;
    mo_observe_slot(&obs, 17, 0, 1001, &poll);
    assert(s->sample_count == 1 && !mo_sample_fresh(s, 1001));

    poll.result = LIMB_NEW_SAMPLE;
    poll.sample.age_ms++;
    mo_observe_slot(&obs, 17, 0, 1200, &poll);
    assert(!s->has_sample && s->generation == gen);
    poll.sample.type = 254;
    mo_observe_slot(&obs, 17, 0, 1201, &poll);
    assert(!s->present && s->tip == MO_NO_TIP);

    poll.sample.type = LIMB_TEMP_HUM;
    poll.sample.age_ms = MO_FRESH_MS;
    mo_observe_slot(&obs, 17, 0, 2000, &poll);
    assert(s->tip == MO_THERMOMETER && !s->has_sample); /* Earlier than boot. */
    mo_observe_slot(&obs, 17, 0, 3000, &poll);
    assert(s->sampled_ms == 500 && mo_sample_fresh(s, 3000));
    check_recovery_timing();
    return 0;
}
