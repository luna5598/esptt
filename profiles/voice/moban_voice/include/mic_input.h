#pragma once

#include "voice_engine.h"
#include "mo_driver_diagnostic.h"

esp_err_t mic_input_start(voice_callback callback, void *context);

typedef void (*mic_status_callback)(mo_driver_diagnostic status);

/* STARTING transfers reporting to the audio task; its callback may already
 * have run when this function returns. All other returns are final. */
mo_driver_diagnostic mic_input_start_monitored(voice_callback callback, void *context, mic_status_callback report);
