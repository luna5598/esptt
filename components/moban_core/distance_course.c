#include "course_rules.h"
#include <string.h>

enum { NEAR_MIN_MM = 60, NEAR_MAX_MM = 120, REARM_MM = 180, HOLD_MS = 500 };

uint64_t mo_distance_elapsed(const mo_course_view *course, uint64_t now)
{
    if (course->phase == MO_RUNNING && !course->timer_paused && now >= course->timer_since_ms)
        return course->elapsed_ms + (now - course->timer_since_ms);
    return course->elapsed_ms;
}

void mo_distance_record(mo_course_view *course, mo_distance_gesture *gesture,
                        uint64_t now, int32_t mm, bool consecutive)
{
    if (!consecutive || mm < NEAR_MIN_MM || mm > NEAR_MAX_MM) gesture->holding = false;
    if (mm > REARM_MM) gesture->latched = false;
    if (gesture->latched || mm < NEAR_MIN_MM || mm > NEAR_MAX_MM) return;
    if (!gesture->holding) {
        gesture->near_since_ms = now;
        gesture->holding = true;
    }
    if (now - gesture->near_since_ms < HOLD_MS) return;
    gesture->holding = false;
    gesture->latched = true;
    course->elapsed_ms = mo_distance_elapsed(course, now);
    course->timer_paused = !course->timer_paused;
    course->timer_since_ms = now;
    if (course->count == MO_GOAL) {
        memmove(course->distance_mm, course->distance_mm + 1, (MO_GOAL-1) * sizeof(course->distance_mm[0]));
        memmove(course->time_ms, course->time_ms + 1, (MO_GOAL-1) * sizeof(course->time_ms[0]));
        course->count--;
    }
    course->distance_mm[course->count] = mm;
    course->time_ms[course->count++] = now;
    if (course->events < UINT32_MAX) course->events++;
}
