#include "web_state.h"
#include "agent_network.h"
#include "runtime.h"

static bool send_chunk(void *req, const char *chunk)
{
    return httpd_resp_sendstr_chunk(req, chunk) == ESP_OK;
}

esp_err_t web_send_state(httpd_req_t *req)
{
    device_snapshot state;
    device_snapshot_read(&state);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (!device_state_write(&state, agent_network_configured(), send_chunk, req)) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, NULL);
}
