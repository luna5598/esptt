#include "course_rules.h"

enum { RECORD_INTERVAL_MS = 1000 };

void mo_temperature_record(mo_course_view *course, uint64_t now, int32_t temp)
{
    uint32_t n = course->count;
    if (n && (now <= course->time_ms[n - 1] || now - course->time_ms[n - 1] < RECORD_INTERVAL_MS))
        return;
    course->temp_centi[n] = temp;
    course->time_ms[n] = now;
    if (++course->count == MO_GOAL) course->phase = MO_DONE;
}
