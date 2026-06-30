#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include "esp_http_server.h"

/**
 * Start the 2.0tft control webserver.
 * Returns the server handle or NULL on failure.
 */
httpd_handle_t webserver_2tft_start(void);

/**
 * Stop the webserver.
 */
void webserver_2tft_stop(httpd_handle_t server);

#ifdef __cplusplus
}
#endif
