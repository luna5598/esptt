#pragma once

#include "esp_http_server.h"

esp_err_t web_register_routes(httpd_handle_t server);
esp_err_t web_start(void);
