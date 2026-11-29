#pragma once

#include "moban_core.h"

typedef struct {
    bool holding, latched;
    uint64_t near_since_ms;
} mo_distance_gesture;

void mo_temperature_record(mo_course_view *course, uint64_t now, int32_t temp);
void mo_distance_record(mo_course_view *course, mo_distance_gesture *gesture,
                        uint64_t now, int32_t mm, bool consecutive);
uint64_t mo_distance_elapsed(const mo_course_view *course, uint64_t now);
