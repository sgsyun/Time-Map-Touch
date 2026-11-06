/**
 * @file tm_profile.h
 * @brief profile / config 的 JSON 编解码
 */
#ifndef TM_PROFILE_H
#define TM_PROFILE_H

#include "tm_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 解析 profile JSON。成功返回 0；失败返回 -1 并写入 err。 */
int tm_profile_from_json(const char *json, size_t len, tm_profile_t *out,
                         char *err, size_t err_len);

/** 序列化 profile，返回 malloc 的字符串（调用者 free）。 */
char *tm_profile_to_json(const tm_profile_t *p);

/** 校验 profile 的语义范围；返回 0 或 -1。 */
int tm_profile_validate(const tm_profile_t *p, char *err, size_t err_len);

/** config JSON。 */
int tm_config_from_json(const char *json, size_t len, tm_config_t *out,
                        char *err, size_t err_len);
char *tm_config_to_json(const tm_config_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* TM_PROFILE_H */
