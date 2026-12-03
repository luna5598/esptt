idf_component_register(SRCS "voice_engine.c" "mic_input.c" INCLUDE_DIRS "include"
                       REQUIRES moban_core
                       PRIV_REQUIRES esp_driver_gpio esp_driver_i2s)
