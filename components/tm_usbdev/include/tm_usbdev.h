/**
 * @file tm_usbdev.h
 * @brief 主控板 USB Device：按目标构建 HID（触摸/鼠标/键盘）
 */
#ifndef TM_USBDEV_H
#define TM_USBDEV_H

#include "tm_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TM_USB_PROFILE_ANDROID = 0,   /* Touch 10 + mouse + keyboard */
    TM_USB_PROFILE_IOS_HYBRID,    /* Touch 5/10 + mouse + keyboard */
} tm_usbdev_profile_t;

typedef struct {
    bool mounted;
    uint32_t touch_reports;
    uint32_t mouse_reports;
    uint32_t keyboard_reports;
    uint32_t send_errors;
    uint32_t touch_drops;
    uint8_t last_touch_count;
} tm_usbdev_stats_t;

/**
 * @brief 按目标设备构建 USB 身份。
 * @param profile       TM_USB_PROFILE_ANDROID / IOS_HYBRID
 * @param touch_contacts iOS 触屏触点上限（Android 固定 10）
 *
 * USB 描述符在启动时固定；WebUI 切换目标/触点数后需重启开发板。
 */
int tm_usbdev_init(uint8_t profile, uint8_t touch_contacts);
void tm_usbdev_send(const tm_report_t *rpt);
bool tm_usbdev_mounted(void);
tm_usbdev_stats_t tm_usbdev_get_stats(void);

/** WebUI 调试：在指定归一化坐标发送一次短触摸。 */
void tm_usbdev_test_touch(float x, float y, uint16_t ms);
/** WebUI 调试：发送一次相对鼠标移动。 */
void tm_usbdev_test_mouse(int16_t dx, int16_t dy);
/** 强制发送空触摸报文（重置触点）。 */
void tm_usbdev_release_all(void);

#ifdef __cplusplus
}
#endif

#endif /* TM_USBDEV_H */
