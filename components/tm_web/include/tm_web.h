/**
 * @file tm_web.h
 * @brief 主控板 WiFi AP + WebUI + REST API
 */
#ifndef TM_WEB_H
#define TM_WEB_H

#include "tm_engine.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t tm_web_start(tm_engine_t *engine, tm_config_t *cfg);
void tm_web_stop(void);
const char *tm_web_ip(void);

#ifdef __cplusplus
}
#endif

#endif /* TM_WEB_H */
