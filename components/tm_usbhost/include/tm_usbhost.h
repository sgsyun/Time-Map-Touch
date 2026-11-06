/**
 * @file tm_usbhost.h
 * @brief 输入板 USB Host：读取标准 boot 键盘/鼠标
 */
#ifndef TM_USBHOST_H
#define TM_USBHOST_H

#include "tm_core.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t connect_count;
    uint32_t disconnect_count;
    uint32_t reports;
    uint32_t parse_errors;
    uint8_t  active;
} tm_usbhost_stats_t;

esp_err_t tm_usbhost_init(void);
tm_usbhost_stats_t tm_usbhost_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* TM_USBHOST_H */
