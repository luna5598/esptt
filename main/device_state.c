#include "device_state.h"
#include "slot_observation.h"
#include <inttypes.h>
#include <stdio.h>

static const char *const slot_names[] = {"左手","右手","左脚","右脚"};
static const char *const phases[] = {"idle","running","waiting","done","stopped"};

void device_state_capture(device_snapshot *out, uint64_t boot, uint64_t now,
                          const limb_observations *obs, const mo_board_diagnostics *startup)
{
    out->startup = *startup;
    out->boot = boot;
    out->now = now;
    out->bus_ready = obs->bus_ready;
    out->bus_fault = obs->bus_fault;
    out->course = *mo_course();
    out->elapsed_ms = mo_elapsed_ms(out->now);
    for (unsigned i = 0; i < MO_SLOT_COUNT; i++) {
        out->slots[i] = *mo_slot(i);
        out->status[i] = obs->status[i];
        out->recovery[i] = obs->recovery[i];
    }
}

static void format_recovery(const slot_recovery *r, uint64_t now, char *out, size_t capacity)
{
    if (r->tip == MO_NO_TIP) {
        snprintf(out, capacity, "null");
        return;
    }
    uint64_t end = r->complete ? r->completed_ms : now;
    char reply[24] = "null";
    if (r->has_reply) snprintf(reply, sizeof(reply), "%" PRIu64, end - r->reply_ms);
    snprintf(out, capacity,
             "{\"cause\":\"%s\",\"complete\":%s,\"elapsed_ms\":%" PRIu64 ",\"after_reply_ms\":%s}",
             mo_link_name(r->cause), r->complete ? "true" : "false", end - r->detected_ms, reply);
}

static const char *stage_name(enum mo_driver_stage stage)
{
    static const char *const names[] = {
        [MO_HW_DISABLED]="disabled", [MO_HW_UNCONFIGURED]="unconfigured", [MO_HW_STARTING]="starting",
        [MO_HW_READY]="ready", [MO_HW_SIMULATED]="simulated", [MO_HW_PINS]="pins", [MO_HW_RESET]="reset",
        [MO_HW_I2C]="i2c", [MO_HW_MUX]="mux", [MO_HW_NODE]="node", [MO_HW_POWER]="power",
        [MO_HW_TASK]="task", [MO_HW_MEMORY]="memory", [MO_HW_I2S]="i2s", [MO_HW_MODEL]="model",
        [MO_HW_READ]="read", [MO_HW_FEED]="feed"
    };
    return (unsigned)stage < sizeof(names)/sizeof(names[0]) ? names[stage] : "unknown";
}

bool device_state_write(const device_snapshot *s, bool agent_enabled, state_write_fn write, void *ctx)
{
    char part[384];
    snprintf(part,sizeof(part),"{\"boot\":\"%016" PRIx64 "\",\"bus_ready\":%s,\"bus_fault\":%s,\"agent_enabled\":%s,",
             s->boot,s->bus_ready?"true":"false",s->bus_fault?"true":"false",agent_enabled?"true":"false");
    if (!write(ctx, part)) return false;
    const mo_board_diagnostics *d = &s->startup;
    snprintf(part, sizeof(part),
             "\"startup\":{\"limb_bus\":{\"stage\":\"%s\",\"error\":%d},"
             "\"microphone\":{\"stage\":\"%s\",\"error\":%d}},\"slots\":[",
             stage_name(d->limb_bus.stage), d->limb_bus.error,
             stage_name(d->microphone.stage), d->microphone.error);
    if (!write(ctx, part)) return false;
    for (unsigned i=0;i<MO_SLOT_COUNT;i++) {
        const mo_slot_view *v=&s->slots[i];
        bool fresh=mo_sample_fresh(v, s->now);
        char temp[16]="null", humidity[16]="null", distance[16]="null";
        if (v->has_sample && v->tip == MO_THERMOMETER) {
            snprintf(temp,sizeof(temp),"%" PRId32,v->temp_centi);
            snprintf(humidity,sizeof(humidity),"%" PRIu32,v->humidity_centi);
        } else if (v->has_sample && v->tip == MO_RANGEFINDER) {
            snprintf(distance,sizeof(distance),"%" PRId32,v->distance_mm);
        }
        char recovery[128];
        format_recovery(&s->recovery[i], s->now, recovery, sizeof(recovery));
        int length = snprintf(part,sizeof(part),
                 "%s{\"name\":\"%s\",\"generation\":%" PRIu32 ",\"status\":\"%s\","
                 "\"present\":%s,\"fresh\":%s,\"tip\":%" PRIu32 ",\"temp_centi\":%s,"
                 "\"humidity_centi\":%s,\"distance_mm\":%s,\"recovery\":%s}",
                 i?",":"",slot_names[i],v->generation,mo_link_name(s->status[i]),
                 v->present?"true":"false",fresh?"true":"false",v->tip,temp,humidity,distance,recovery);
        if (length < 0 || (size_t)length >= sizeof(part) || !write(ctx, part)) return false;
    }
    const mo_course_view *c=&s->course;
    snprintf(part,sizeof(part),"],\"course\":{\"run\":%" PRIu32 ",\"phase\":\"%s\","
             "\"slot\":%" PRIu32 ",\"goal\":%u,\"tip\":%" PRIu32 ",\"events\":%" PRIu32
             ",\"timer_paused\":%s,\"elapsed_ms\":%" PRIu64 ",\"samples\":[",
             c->run_id,phases[c->phase],c->slot,MO_GOAL,c->tip,c->events,
             c->timer_paused?"true":"false",s->elapsed_ms);
    if (!write(ctx, part)) return false;
    for (uint32_t i=0;i<c->count;i++) {
        bool range = c->tip == MO_RANGEFINDER;
        snprintf(part,sizeof(part),"%s{\"ms\":%" PRIu64 ",\"%s\":%" PRId32 "}",
                 i?",":"",c->time_ms[i],range?"distance_mm":"temp_centi",
                 range?c->distance_mm[i]:c->temp_centi[i]);
        if (!write(ctx, part)) return false;
    }
    return write(ctx, "]}}");
}
