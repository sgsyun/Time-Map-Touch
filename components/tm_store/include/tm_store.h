/**
 * @file tm_store.h
 * @brief SPIFFS 配置与方案存储
 */
#ifndef TM_STORE_H
#define TM_STORE_H

#include "tm_core.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TM_MAX_PROFILES 24

esp_err_t tm_store_init(void);
void tm_store_get_config(tm_config_t *cfg);
esp_err_t tm_store_save_config(const tm_config_t *cfg);

esp_err_t tm_store_load_profile(const char *name, tm_profile_t *out);
esp_err_t tm_store_save_profile(const char *name, const tm_profile_t *p);
esp_err_t tm_store_delete_profile(const char *name);
bool tm_store_profile_exists(const char *name);
/** 返回方案数量；names 可为 NULL 用于计数。 */
int tm_store_list_profiles(char names[][TM_MAX_PROFILE_NAME], int max);
void tm_store_storage_info(uint32_t *total, uint32_t *used);

#ifdef __cplusplus
}
#endif

#endif /* TM_STORE_H */
