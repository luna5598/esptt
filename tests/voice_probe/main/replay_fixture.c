#include "replay_fixture.h"

enum { TEMP_SLOT = 0, RANGE_SLOT = 2, TEST_BOOT = 1 };

static void fresh_samples(uint64_t now)
{
    mo_sample(TEST_BOOT, TEMP_SLOT, mo_slot(TEMP_SLOT)->generation, now, 2250, 5100);
    mo_distance_sample(TEST_BOOT, RANGE_SLOT, mo_slot(RANGE_SLOT)->generation, now, 300);
}

bool replay_init(replay_fixture *fixture, enum replay_initial initial)
{
    *fixture = (replay_fixture){.now = 1};
    mo_init(TEST_BOOT);
    mo_set_tip(TEMP_SLOT, MO_THERMOMETER, 0);
    mo_set_tip(RANGE_SLOT, MO_RANGEFINDER, 0);
    fresh_samples(0);
    if (initial == REPLAY_IDLE) return true;
    if (mo_dispatch(MO_START_DISTANCE, TEST_BOOT, RANGE_SLOT, mo_slot(RANGE_SLOT)->generation,
                    0, 0) != MO_OK) return false;
    if (initial == REPLAY_RUNNING) return true;
    mo_set_tip(RANGE_SLOT, MO_NO_TIP, 1);
    mo_set_tip(RANGE_SLOT, MO_RANGEFINDER, 1);
    return initial == REPLAY_WAITING && mo_course()->phase == MO_WAITING;
}

void replay_wake(replay_fixture *fixture)
{
    mo_slot_view slots[MO_SLOT_COUNT];
    for (unsigned i = 0; i < MO_SLOT_COUNT; ++i) slots[i] = *mo_slot(i);
    mo_voice_arm(&fixture->session, TEST_BOOT, fixture->now, slots, mo_course(), TEMP_SLOT);
}

int replay_command(replay_fixture *fixture, int id, enum mo_action *action)
{
    mo_voice_target target;
    *action = 0;
    if (!mo_voice_take(&fixture->session, id, fixture->now, action, &target)) return -1;
    fresh_samples(fixture->now);
    return mo_dispatch(*action, TEST_BOOT, target.slot, target.generation, fixture->now,
                       fixture->session.run);
}
