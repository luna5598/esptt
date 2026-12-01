set(moban_main "${CMAKE_CURRENT_LIST_DIR}/../../../main")
idf_component_register(SRCS "fixture.c" "${moban_main}/web.c" "${moban_main}/agent_core.c" "${moban_main}/agent_sensors.c"
                       "${moban_main}/agent_web.c" "${moban_main}/web_state.c"
                       "${moban_main}/device_state.c" "${moban_main}/slot_observation.c"
    INCLUDE_DIRS "${moban_main}"
    PRIV_REQUIRES claw_core claw_cap moban_core limb_reader esp_http_server esp_http_client esp_netif esp_event esp_timer
    EMBED_TXTFILES "${moban_main}/index.html")
# Shorten the question deadline while leaving the real model transport timeout intact.
target_compile_definitions(${COMPONENT_LIB} PRIVATE MOBAN_AGENT_ANSWER_TIMEOUT_MS=4000)
