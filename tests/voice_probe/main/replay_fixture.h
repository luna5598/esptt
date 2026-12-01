#pragma once

#include "mo_voice_session.h"

enum replay_initial { REPLAY_IDLE, REPLAY_WAITING, REPLAY_RUNNING };
typedef struct {
    mo_voice_session session;
    uint64_t now;
    unsigned event_count;
} replay_fixture;

bool replay_init(replay_fixture *fixture, enum replay_initial initial);
void replay_wake(replay_fixture *fixture);
int replay_command(replay_fixture *fixture, int id, enum mo_action *action);
