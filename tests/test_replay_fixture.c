#undef NDEBUG
#include <assert.h>
#include "replay_fixture.h"

int main(void)
{
    const struct {
        int command;
        enum replay_initial initial;
        unsigned slot;
        enum mo_phase phase;
    } cases[] = {
        {MO_START_TEMP, REPLAY_IDLE, 0, MO_RUNNING},
        {MO_START_DISTANCE, REPLAY_IDLE, 2, MO_RUNNING},
        {MO_RESUME_COURSE, REPLAY_WAITING, 2, MO_RUNNING},
        {MO_STOP_COURSE, REPLAY_RUNNING, 2, MO_STOPPED}
    };
    replay_fixture fixture;
    enum mo_action action;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        assert(replay_init(&fixture, cases[i].initial));
        fixture.now = 1000;
        assert(replay_command(&fixture, cases[i].command, &action) == -1);
        replay_wake(&fixture);
        fixture.now += 800;
        assert(replay_command(&fixture, cases[i].command, &action) == MO_OK);
        assert((int)action == cases[i].command);
        assert(mo_course()->slot == cases[i].slot && mo_course()->phase == cases[i].phase);
        assert(mo_course()->run_id == 1);
        assert(replay_command(&fixture, cases[i].command, &action) == -1);
    }
    assert(replay_init(&fixture, REPLAY_IDLE));
    replay_wake(&fixture);
    fixture.now += MO_VOICE_WINDOW_MS;
    assert(replay_command(&fixture, MO_START_DISTANCE, &action) == -1);
    assert(mo_course()->phase == MO_IDLE);
    replay_wake(&fixture);
    mo_set_tip(2, MO_NO_TIP, fixture.now);
    mo_set_tip(2, MO_RANGEFINDER, fixture.now);
    assert(replay_command(&fixture, MO_START_DISTANCE, &action) == MO_OLD_TARGET);
    assert(mo_course()->phase == MO_IDLE);
    return 0;
}
