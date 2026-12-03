#include "sdkconfig.h"
#if CONFIG_MOBAN_OFFLINE_VOICE
#include "mic_input.h"
#include "mo_voice_session.h"
#include "runtime.h"
#include "esp_log.h"
#include "esp_timer.h"

static mo_voice_session wake;

static void on_voice(void *ctx, voice_event event, int command_id)
{
    mo_voice_session *session = ctx;
    if (event == VOICE_WAKE) {
        device_snapshot snapshot;
        device_snapshot_read(&snapshot);
        mo_voice_arm(session, snapshot.boot, snapshot.now, snapshot.slots, &snapshot.course,
                     CONFIG_MOBAN_VOICE_SLOT);
    } else if (event == VOICE_COMMAND) {
        enum mo_action action;
        mo_voice_target target;
        uint64_t now = (uint64_t)esp_timer_get_time() / 1000u;
        if (mo_voice_take(session, command_id, now, &action, &target)) {
            int rc = device_course_action(action, session->boot, target.slot, target.generation, session->run);
            ESP_LOGI("voice", "Command %d, slot %u, result %d", command_id, (unsigned)target.slot, rc);
        }
    } else {
        session->armed = false;
    }
}

static void report_microphone(mo_driver_diagnostic status)
{
    device_mic_report(status);
    if (status.error) ESP_LOGE("voice", "Microphone unavailable: %s", esp_err_to_name(status.error));
    else if (status.stage == MO_HW_UNCONFIGURED) ESP_LOGI("voice", "Microphone GPIOs are not configured");
}

void device_voice_start(void)
{
    mo_driver_diagnostic status = mic_input_start_monitored(on_voice, &wake, report_microphone);
    if (status.stage != MO_HW_STARTING) report_microphone(status);
}
#endif
