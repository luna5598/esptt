#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "voice_engine.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef MOBAN_PROBE_HAS_PCM
extern const uint8_t start[] asm("_binary_probe_pcm_start");
extern const uint8_t end[] asm("_binary_probe_pcm_end");
#endif

static esp_err_t run_pcm(const uint8_t *input, size_t length, voice_callback callback, void *context)
{
    if (length % sizeof(int16_t)) return ESP_ERR_INVALID_SIZE;
    voice_engine *engine = NULL;
    esp_err_t err = voice_engine_open(&engine, callback, context);
    if (err != ESP_OK) return err;
    size_t frame = voice_frame_samples(engine);
    int16_t *pcm = calloc(frame, sizeof(*pcm));
    if (!pcm) {
        voice_engine_close(engine);
        return ESP_ERR_NO_MEM;
    }
    size_t remaining = length / sizeof(*pcm);
    /* Drain the AFE and the five-second command window after each clip. */
    size_t trailing = 6 * 16000u;
    TickType_t deadline = xTaskGetTickCount();
    uint32_t tick_remainder = 0;
    while (remaining || trailing) {
        size_t n = remaining < frame ? remaining : frame;
        memset(pcm, 0, frame * sizeof(*pcm));
        if (n) {
            memcpy(pcm, input, n * sizeof(*pcm));
            input += n * sizeof(*pcm);
            remaining -= n;
        } else {
            trailing -= trailing < frame ? trailing : frame;
        }
        err = voice_feed(engine, pcm, frame);
        if (err != ESP_OK) break;
        tick_remainder += (uint32_t)frame * configTICK_RATE_HZ;
        TickType_t ticks = tick_remainder / 16000;
        tick_remainder %= 16000;
        if (ticks) xTaskDelayUntil(&deadline, ticks);
    }
    free(pcm);
    voice_engine_close(engine);
    return err;
}

#ifdef MOBAN_PROBE_SUITE
#include "esp_timer.h"
#include "replay_fixture.h"

typedef struct {
    const char *name;
    size_t offset, length;
    enum replay_initial initial;
} replay_case;
#include "cases.inc"

static void suite_event(void *context, voice_event event, int id)
{
    replay_fixture *fixture = context;
    ++fixture->event_count;
    fixture->now = (uint64_t)esp_timer_get_time() / 1000u;
    if (event == VOICE_WAKE) {
        replay_wake(fixture);
        ESP_LOGI("probe", "MO_REPLAY wake");
    } else if (event == VOICE_COMMAND) {
        enum mo_action action;
        int rc = replay_command(fixture, id, &action);
        ESP_LOGI("probe", "MO_REPLAY command %d %d %d", id, (int)action, rc);
    } else {
        fixture->session.armed = false;
        ESP_LOGI("probe", "MO_REPLAY timeout");
    }
}

static esp_err_t run_suite(void)
{
    size_t size = (size_t)((uintptr_t)end - (uintptr_t)start);
    ESP_LOGI("probe", "MO_REPLAY begin %s", REPLAY_DIGEST);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const replay_case *c = &cases[i];
        replay_fixture fixture;
        if (c->offset > size || c->length > size - c->offset) return ESP_ERR_INVALID_SIZE;
        if (!replay_init(&fixture, c->initial)) return ESP_ERR_INVALID_STATE;
        ESP_LOGI("probe", "MO_REPLAY case %s", c->name);
        esp_err_t err = run_pcm(start + c->offset, c->length, suite_event, &fixture);
        if (err != ESP_OK) return err;
        const mo_course_view *course = mo_course();
        ESP_LOGI("probe", "MO_REPLAY end %u %u %u %u", fixture.event_count, (unsigned)course->phase,
                 (unsigned)course->slot, (unsigned)course->run_id);
    }
    ESP_LOGI("probe", "MO_REPLAY complete");
    return ESP_OK;
}
#else
static void log_event(void *ctx, voice_event event, int id)
{
    (void)ctx;
    ESP_LOGI("probe", "event=%d command=%d", (int)event, id);
}
#endif

void app_main(void)
{
#ifdef MOBAN_PROBE_SUITE
    esp_err_t err = run_suite();
#elif defined(MOBAN_PROBE_HAS_PCM)
    esp_err_t err = run_pcm(start, (size_t)((uintptr_t)end - (uintptr_t)start), log_event, NULL);
#else
    esp_err_t err = run_pcm(NULL, 0, log_event, NULL);
#endif
    if (err != ESP_OK) ESP_LOGE("probe", "PCM replay failed: %s", esp_err_to_name(err));
    ESP_LOGI("probe", "PSRAM low-water=%u bytes, largest internal DMA block=%u bytes",
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
}
