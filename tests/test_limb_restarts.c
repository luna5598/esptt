#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "limb_scan.h"
#include "slot_observation.h"
#include "temperature_node.h"

typedef struct {
    temperature_node node[MO_SLOT_COUNT];
    bool powered[MO_SLOT_COUNT], has_en[MO_SLOT_COUNT];
    bool fail_next_power_on;
    unsigned cuts[MO_SLOT_COUNT], polls[MO_SLOT_COUNT];
    int selected;
    uint32_t session;
    uint64_t boot;
    limb_scan scan;
    limb_observations obs;
} fixture;

static void start_node(fixture *f, unsigned slot)
{
    f->node[slot] = (temperature_node){0};
    temperature_node_set_tip(&f->node[slot], LIMB_DISTANCE);
    f->powered[slot] = true;
}

static bool set_power(void *ctx, unsigned slot, bool on)
{
    fixture *f = ctx;
    if (!f->has_en[slot]) return false;
    if (on) {
        if (f->fail_next_power_on) {
            f->fail_next_power_on = false;
            return false;
        }
        start_node(f, slot);
    } else {
        assert(f->selected != (int)slot);
        ++f->cuts[slot];
        f->powered[slot] = false;
    }
    return true;
}

static bool select_slot(void *ctx, unsigned slot)
{
    fixture *f = ctx;
    assert(f->powered[slot]);
    f->selected = (int)slot;
    return true;
}

static bool isolate(void *ctx)
{
    fixture *f = ctx;
    f->selected = -1;
    return true;
}

static bool read_node(void *ctx, uint8_t reg, uint8_t *p, size_t n)
{
    return temperature_node_read(ctx, reg, p, n);
}

static bool write_node(void *ctx, const uint8_t *p, size_t n)
{
    return temperature_node_write(ctx, p, n);
}

static bool poll_node(void *ctx, unsigned slot, limb_reader *reader, limb_poll_result *out)
{
    fixture *f = ctx;
    assert(f->selected == (int)slot && f->powered[slot]);
    const limb_transport transport = {&f->node[slot], read_node, write_node};
    ++f->polls[slot];
    *out = limb_poll(reader, &transport, ++f->session);
    return true;
}

static void start_body(fixture *f, uint64_t boot)
{
    f->boot = boot;
    f->scan = (limb_scan){0};
    f->obs = (limb_observations){0};
    f->selected = -1;
    f->session = (uint32_t)boot * 1000;
    mo_init(boot);
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) {
        if (set_power(f, i, false)) limb_scan_powered_off(&f->scan, i, 100);
    }
}

static int distance(unsigned slot, unsigned now)
{
    return (int)(300 + slot + now);
}

static void tick(fixture *f, unsigned now)
{
    const limb_scan_io io = {.ctx=f, .select=select_slot, .recover=isolate,
                             .poll=poll_node, .set_power=set_power};
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) {
        temperature_node *node = &f->node[i];
        if (f->powered[i])
            assert(limb_node_receive_range(node, node->generation, distance(i, now), true, 0));
        limb_poll_result result;
        enum scan_event event = limb_scan_slot(&f->scan, &io, i, now, &result);
        assert(event != SCAN_BUS_DOWN);
        if (event == SCAN_OBSERVED) mo_observe_slot(&f->obs, f->boot, i, now, &result);
    }
}

static void check_new_sample(fixture *f, unsigned slot, unsigned now)
{
    const mo_slot_view *v = mo_slot(slot);
    assert(f->obs.status[slot] == LIMB_NEW_SAMPLE && mo_sample_fresh(v, now));
    assert(v->distance_mm == distance(slot, now) && v->sampled_ms == now);
}

static void init(fixture *f)
{
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) start_node(f, i);
    start_body(f, 1);
    tick(f, 10);
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) check_new_sample(f, i, 10);
}

/* Body-only restart: three switched nodes get a startup power cycle. One
 * externally powered node keeps its old session and requires a manual reset. */
static void body_restart(unsigned retained)
{
    fixture f = {0};
    init(&f);
    uint32_t original = mo_slot(retained)->generation;
    uint32_t session = f.node[retained].session;
    assert(mo_dispatch(MO_START_DISTANCE, 1, retained, original, 10, 0) == MO_OK);
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) f.has_en[i] = i != retained;
    start_body(&f, 2);
    tick(&f, 0);
    tick(&f, 100);  /* Ramp up three rails, without polling them. */
    assert(!strcmp(mo_link_name(f.obs.status[retained]), "foreign_binding"));
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i)
        if (i != retained) assert(f.polls[i] == 1 && f.cuts[i] == 1);
    for (unsigned now = 250; now <= 12250; now += 50) {
        tick(&f, now);
        assert(f.obs.status[retained] == LIMB_FOREIGN_BINDING);
        assert(!mo_slot(retained)->present && !mo_slot(retained)->has_sample);
        assert(f.node[retained].session == session && f.cuts[retained] == 0);
        for (unsigned i = 0; i < MO_SLOT_COUNT; ++i)
            if (i != retained) check_new_sample(&f, i, now);
    }
    assert(f.polls[retained] >= 13);
    start_node(&f, retained);
    tick(&f, 13250);
    check_new_sample(&f, retained, 13250);
    assert(f.node[retained].session != session && mo_course()->phase == MO_IDLE);
    uint32_t gen = mo_slot(retained)->generation;
    assert(mo_dispatch(MO_START_DISTANCE, 1, retained, gen, 13250, 0) == MO_OLD_BOOT);
    assert(mo_dispatch(MO_START_DISTANCE, 2, retained, gen, 13250, 0) == MO_OK);
}

static void node_restart(unsigned slot, bool has_en)
{
    fixture f = {0};
    init(&f);
    f.has_en[slot] = has_en;
    uint32_t generation = mo_slot(slot)->generation;
    uint32_t session = f.node[slot].session;
    assert(mo_dispatch(MO_START_DISTANCE, 1, slot, generation, 10, 0) == MO_OK);
    start_node(&f, slot);  /* Reboot with the same accessory type and tip counter. */
    tick(&f, 20);
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) check_new_sample(&f, i, 20);
    assert(f.node[slot].session != session && f.cuts[slot] == 0);
    assert(mo_course()->phase == MO_WAITING && mo_slot(slot)->generation != generation);
    assert(mo_dispatch(MO_RESUME_COURSE, 1, slot, generation, 20, 1) == MO_OLD_TARGET);
    assert(mo_dispatch(MO_RESUME_COURSE, 1, slot, mo_slot(slot)->generation, 20, 1) == MO_OK);
}

/* An already-bound node arrives during operation. Exercise the same EN
 * policy as the firmware, including a failed first attempt to power it on. */
static void managed_foreign_node(unsigned slot)
{
    fixture f = {0};
    init(&f);
    f.has_en[slot] = true;
    uint32_t old = mo_slot(slot)->generation;
    start_node(&f, slot);
    uint8_t bind[LIMB_BIND_FRAME_BYTES];
    assert(limb_bind_frame(LIMB_BIND, f.node[slot].generation, 9000, bind));
    assert(temperature_node_write(&f.node[slot], bind, sizeof(bind)));
    tick(&f, 20);
    assert(f.obs.status[slot] == LIMB_POWER_CYCLING && !f.powered[slot]);
    assert(!strcmp(mo_link_name(f.obs.status[slot]), "power_cycling"));
    assert(f.cuts[slot] == 1 && !mo_slot(slot)->has_sample);
    unsigned polls = f.polls[slot];
    f.fail_next_power_on = true;
    for (unsigned now = 70; now < 1320; now += 50) {
        tick(&f, now);
        assert(f.powered[slot] == (now >= 1170));
        assert(f.polls[slot] == polls && f.cuts[slot] == 1);
        for (unsigned i = 0; i < MO_SLOT_COUNT; ++i)
            if (i != slot) check_new_sample(&f, i, now);
    }
    tick(&f, 1320);
    check_new_sample(&f, slot, 1320);
    assert(f.node[slot].session != 9000);
    assert(mo_dispatch(MO_START_DISTANCE, 1, slot, old, 1320, 0) == MO_OLD_TARGET);
    assert(mo_dispatch(MO_START_DISTANCE, 1, slot, mo_slot(slot)->generation, 1320, 0) == MO_OK);
}

int main(void)
{
    for (unsigned slot = 0; slot < MO_SLOT_COUNT; ++slot) {
        body_restart(slot);
        node_restart(slot, false);
        node_restart(slot, true);
        managed_foreign_node(slot);
    }
    return 0;
}
