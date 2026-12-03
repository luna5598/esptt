#include <stdlib.h>
#include "runtime.h"
#include "sdkconfig.h"
#include "slot_observation.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t lock;
static uint64_t boot;
static limb_observations observations;
static mo_board_diagnostics startup = {
#if CONFIG_MOBAN_OFFLINE_VOICE
    .microphone = {MO_HW_STARTING, 0},
#endif
    .limb_bus = {MO_HW_STARTING, 0}
};

static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time() / 1000; }

void device_init(void)
{
    lock = xSemaphoreCreateMutex();
    if (!lock) abort();
    do { esp_fill_random(&boot, sizeof(boot)); } while (!boot);
    mo_init(boot);
}

void device_bus_report(mo_driver_diagnostic status)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    startup.limb_bus = status;
    xSemaphoreGive(lock);
}

void device_mic_report(mo_driver_diagnostic status)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    startup.microphone = status;
    xSemaphoreGive(lock);
}

void device_bus_fault(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    mo_observe_bus_fault(&observations, now_ms());
    xSemaphoreGive(lock);
}

void device_observe(unsigned slot, const limb_poll_result *poll)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    mo_observe_slot(&observations, boot, slot, now_ms(), poll);
    xSemaphoreGive(lock);
}

void device_snapshot_read(device_snapshot *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    device_state_capture(out, boot, now_ms(), &observations, &startup);
    xSemaphoreGive(lock);
}

int device_course_action(enum mo_action action, uint64_t requested_boot, unsigned slot, uint32_t gen, uint32_t run)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    int rc = mo_dispatch(action, requested_boot, slot, gen, now_ms(), run);
    xSemaphoreGive(lock);
    return rc;
}
