/**
 * @file tm_usbdev.c
 * @brief TinyUSB 复合 HID 设备（按目标构建不同 USB 身份）
 *
 * Android：触摸屏 + 鼠标 + 键盘（3 接口）
 * iOS 混合：触摸屏（5/10 点）+ 鼠标 + 键盘（3 接口）
 *
 * 说明：只使用标准 HID，不冒充 Apple/其他厂商 VID。
 * iOS 的绝对多点触控依赖系统“辅助功能 → 缩放”开关开启；这是
 * iOS 辅助功能的实际行为，不是 Apple 公开的 HID API，需按机型实测。
 * iPhone 的原生鼠标指针还需要“辅助触控 → 设备”连接鼠标；iPad 原生支持。
 * USB 描述符在启动时固定，切换目标/触点数后需要重启。
 */
#include "tm_usbdev.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "tinyusb.h"
#include "class/hid/hid_device.h"
#include <string.h>
#include <stdio.h>

#define TAG "tm_usbdev"

/* ------------------------------------------------------------------ */
/* HID Report Descriptors                                             */
/* ------------------------------------------------------------------ */

/* 单个手指的 6 字节描述，构建函数重复 10 次。 */
static const uint8_t s_finger_desc[] = {
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x07, 0x95, 0x01, 0x81, 0x03,
    0x09, 0x51, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x81, 0x02,
    0xC0,
};

/* Android 手指：额外带 Contact Width/Height，每指 8 字节。
 * iOS 的触摸报告保持 6 字节，避免影响已验证的 iOS 路径。 */
static const uint8_t s_finger_desc_size[] = {
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x07, 0x95, 0x01, 0x81, 0x03,
    0x09, 0x51, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x31, 0x81, 0x02,
    0x05, 0x0D, 0x09, 0x48, 0x15, 0x00, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x09, 0x49, 0x81, 0x02,
    0xC0,
};

/* 鼠标：6 字节，无 Report ID，报告协议
 * buttons(8) + X(16) + Y(16) + wheel(8) = 48 bit = 6 字节 */
static const uint8_t s_desc_mouse[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,
    0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x05, 0x81, 0x02,
    0x95, 0x03, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
    0x16, 0x01, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x06,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,
    0xC0, 0xC0
};

/* 键盘：8 字节，无 Report ID，标准 6KRO */
static const uint8_t s_desc_keyboard[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x15, 0x00, 0x25, 0x65,
    0x75, 0x08, 0x95, 0x06, 0x81, 0x00,
    0xC0
};

static uint8_t s_desc_touch_full[768];
static uint16_t s_desc_touch_len;
static uint8_t s_touch_contacts = TM_MAX_CONTACTS;
static bool s_touch_has_size;
static bool s_release_pending;
static int8_t s_touch_itf = 0;
static int8_t s_mouse_itf = 1;
static int8_t s_kb_itf = 2;
static uint8_t s_profile = TM_USB_PROFILE_ANDROID;

static uint8_t clamp_contacts(uint8_t n)
{
    if (n < 1) n = 1;
    if (n > TM_MAX_CONTACTS) n = TM_MAX_CONTACTS;
    return n;
}

static void build_touch_desc(uint8_t contacts)
{
    /* 面积字段在 iOS/Android 上都会影响触摸解析，恢复为原来的 6 字节
     * 手指报告；Android 恢复 10 点。 */
    s_touch_has_size = false;
    contacts = clamp_contacts(contacts);
    s_touch_contacts = contacts;
    const uint8_t *finger = s_touch_has_size ? s_finger_desc_size : s_finger_desc;
    uint16_t finger_len = s_touch_has_size ? sizeof(s_finger_desc_size) : sizeof(s_finger_desc);
    uint16_t n = 0;
    /* 头部到第一个 collection 开始 */
    const uint8_t head[] = {
        0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01,
        0x09, 0x54, 0x15, 0x00, 0x25, contacts, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    };
    memcpy(s_desc_touch_full + n, head, sizeof(head)); n += sizeof(head);
    for (int i = 0; i < contacts; i++) {
        memcpy(s_desc_touch_full + n, finger, finger_len);
        n += finger_len;
    }
    /* Feature Report ID 2：Contact Count Maximum */
    const uint8_t feat[] = {
        0x85, 0x02, 0x05, 0x0D, 0x09, 0x55, 0x15, 0x00, 0x25, contacts,
        0x75, 0x08, 0x95, 0x01, 0xB1, 0x02, 0xC0
    };
    memcpy(s_desc_touch_full + n, feat, sizeof(feat)); n += sizeof(feat);
    s_desc_touch_len = n;
}

/* ------------------------------------------------------------------ */
/* Descriptors                                                        */
/* ------------------------------------------------------------------ */
static uint8_t s_config[128];
static uint16_t s_config_len;

static uint16_t cfg_add(uint16_t n, const uint8_t *d, uint16_t len)
{
    if (n + len > sizeof(s_config)) return n;
    memcpy(s_config + n, d, len);
    return (uint16_t)(n + len);
}

static void build_config_desc(void)
{
    uint16_t n = 0;
    uint8_t total_placeholder[9] = {
        0x09, 0x02, 0x00, 0x00, 0x03, 0x01, 0x00, 0x80, 0xFA
    };
    n = cfg_add(n, total_placeholder, sizeof(total_placeholder));

    typedef struct {
        int8_t itf;
        uint8_t sub, proto, ep;
        uint16_t desc_len;
        const uint8_t *desc;
    } iface_desc_t;
    iface_desc_t ifs[3];
    int count = 0;
    s_touch_itf = s_mouse_itf = s_kb_itf = -1;

    if (s_profile == TM_USB_PROFILE_ANDROID || s_profile == TM_USB_PROFILE_IOS_HYBRID) {
        s_touch_itf = (int8_t)count;
        ifs[count++] = (iface_desc_t){s_touch_itf, 0, 0, 0x81, s_desc_touch_len, s_desc_touch_full};
    }
    if (s_profile == TM_USB_PROFILE_ANDROID || s_profile == TM_USB_PROFILE_IOS_HYBRID) {
        s_mouse_itf = (int8_t)count;
        ifs[count++] = (iface_desc_t){s_mouse_itf, 0, 0, 0x82, sizeof(s_desc_mouse), s_desc_mouse};
    }
    s_kb_itf = (int8_t)count;
    ifs[count++] = (iface_desc_t){s_kb_itf, 1, 1, 0x83, sizeof(s_desc_keyboard), s_desc_keyboard};

    s_config[4] = (uint8_t)count;

    for (int i = 0; i < count; i++) {
        uint8_t itf[] = {
            0x09, 0x04, (uint8_t)ifs[i].itf, 0x00, 0x01, 0x03, ifs[i].sub, ifs[i].proto, 0x00
        };
        n = cfg_add(n, itf, sizeof(itf));
        uint8_t hid[] = {
            0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22,
            (uint8_t)(ifs[i].desc_len & 0xFF), (uint8_t)(ifs[i].desc_len >> 8)
        };
        n = cfg_add(n, hid, sizeof(hid));
        uint8_t ep[] = {
            0x07, 0x05, ifs[i].ep, 0x03, 0x40, 0x00, 0x01
        };
        n = cfg_add(n, ep, sizeof(ep));
    }

    s_config[2] = (uint8_t)(n & 0xFF);
    s_config[3] = (uint8_t)(n >> 8);
    s_config_len = n;
}

static const tusb_desc_device_t s_device_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0,
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = 64,
    .idVendor = 0x303A,
    .idProduct = 0x8361,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static char s_lang[2] = {0x09, 0x04};
static char s_man[] = "TimeMapping";
static char s_prod[] = "TimeMapping Composite HID";
static char s_serial[13] = "000000000000";
static const char *s_strings[] = {s_lang, s_man, s_prod, s_serial};

/* ------------------------------------------------------------------ */
/* 状态与锁                                                           */
/* ------------------------------------------------------------------ */
static tm_usbdev_stats_t s_stats;
static bool s_inited;
static bool s_mounted;
static SemaphoreHandle_t s_lock;
static uint8_t s_prev_touch[TM_MAX_CONTACTS * 8 + 1];
static uint8_t s_prev_touch_len;
static uint8_t s_prev_kb[8];
static uint8_t s_prev_buttons;
static bool s_touch_dirty = true;
static bool s_kb_dirty = true;
static int64_t s_last_touch_send_us;
static int16_t s_pending_dx, s_pending_dy;

static inline void usb_lock(void)   { if (s_lock) xSemaphoreTakeRecursive(s_lock, portMAX_DELAY); }
static inline void usb_unlock(void) { if (s_lock) xSemaphoreGiveRecursive(s_lock); }

/* ------------------------------------------------------------------ */
/* TinyUSB callbacks                                                  */
/* ------------------------------------------------------------------ */
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    if (instance == (uint8_t)s_touch_itf) return s_desc_touch_full;
    if (instance == (uint8_t)s_mouse_itf) return s_desc_mouse;
    if (instance == (uint8_t)s_kb_itf) return s_desc_keyboard;
    return NULL;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen)
{
    (void)report_type;
    if (instance == (uint8_t)s_touch_itf && report_id == 2 && buffer && reqlen >= 1) {
        buffer[0] = s_touch_contacts;
        return 1;
    }
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)bufsize;
}

void tud_mount_cb(void)
{
    s_mounted = true;
    ESP_LOGI(TAG, "USB mounted");
}

void tud_umount_cb(void)
{
    s_mounted = false;
    ESP_LOGW(TAG, "USB unmounted");
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    s_mounted = false;
}

void tud_resume_cb(void)
{
    s_mounted = true;
}

/* ------------------------------------------------------------------ */
/* 发送                                                               */
/* ------------------------------------------------------------------ */
static uint16_t build_touch_payload(const tm_report_t *r, uint8_t *buf)
{
    uint16_t n = 0;
    uint8_t count = r->touch_count > s_touch_contacts ? s_touch_contacts : r->touch_count;
    buf[n++] = count;
    for (int i = 0; i < s_touch_contacts; i++) {
        int per = s_touch_has_size ? 8 : 6;
        if (i < count) {
            buf[n++] = 0x01;  /* tip switch only */
            buf[n++] = r->touches[i].id;
            buf[n++] = (uint8_t)(r->touches[i].x & 0xFF);
            buf[n++] = (uint8_t)(r->touches[i].x >> 8);
            buf[n++] = (uint8_t)(r->touches[i].y & 0xFF);
            buf[n++] = (uint8_t)(r->touches[i].y >> 8);
            if (s_touch_has_size) {
                buf[n++] = (uint8_t)(r->touches[i].width & 0xFF);
                buf[n++] = (uint8_t)(r->touches[i].width >> 8);
                buf[n++] = (uint8_t)(r->touches[i].height & 0xFF);
                buf[n++] = (uint8_t)(r->touches[i].height >> 8);
            }
        } else {
            /* 未激活槽不要填 0,0：iOS 会把它当成一个滑到左上角的触点。
             * 保留上一帧的位置/面积，只把 Tip/Switch 清 0。 */
            int off = 1 + i * per;
            if (s_prev_touch_len == s_touch_contacts * per + 1) {
                buf[n++] = 0x00;
                for (int k = 1; k < per; k++) buf[n++] = s_prev_touch[off + k];
            } else {
                for (int k = 0; k < per; k++) buf[n++] = 0;
            }
        }
    }
    return n;
}

static void send_touch_locked(const tm_report_t *r)
{
    if (s_touch_itf < 0) return;
    int64_t now_us = esp_timer_get_time();
    if (now_us - s_last_touch_send_us > 100000) s_touch_dirty = true;

    uint8_t prev_count = s_prev_touch_len ? s_prev_touch[0] : 0;

    /* 两段式抬起：先发一帧“Contact Count 不变、Tip=0”，再发 count=0。
     * iOS 对直接 count 0 的释放偶尔不处理，会造成触点卡在边缘。 */
    if (r->touch_count == 0 && prev_count > 0 && !s_release_pending) {
        if (!s_mounted || !tud_hid_n_ready((uint8_t)s_touch_itf)) {
            s_touch_dirty = true;
            return;
        }
        uint8_t rel[TM_MAX_CONTACTS * 8 + 1];
        memcpy(rel, s_prev_touch, s_prev_touch_len);
        rel[0] = prev_count;
        int per = s_touch_has_size ? 8 : 6;
        for (int i = 0; i < prev_count; i++) rel[1 + i * per] = 0x00;
        if (tud_hid_n_report((uint8_t)s_touch_itf, 1, rel, s_prev_touch_len)) {
            memcpy(s_prev_touch, rel, s_prev_touch_len);
            s_release_pending = true;
            s_touch_dirty = true;
        } else {
            s_touch_dirty = true;
        }
        return;
    }
    if (r->touch_count > 0) s_release_pending = false;

    uint8_t payload[TM_MAX_CONTACTS * 8 + 1];
    uint16_t len = build_touch_payload(r, payload);
    bool changed = (len != s_prev_touch_len) || memcmp(payload, s_prev_touch, len) != 0;
    if (!changed && !s_touch_dirty) return;
    if (!s_mounted || !tud_hid_n_ready((uint8_t)s_touch_itf)) {
        s_touch_dirty = true;
        return;
    }
    if (tud_hid_n_report((uint8_t)s_touch_itf, 1, payload, len)) {
        memcpy(s_prev_touch, payload, len);
        s_prev_touch_len = (uint8_t)len;
        s_touch_dirty = false;
        s_last_touch_send_us = now_us;
        s_stats.touch_reports++;
        s_stats.last_touch_count = r->touch_count;
    } else {
        s_stats.send_errors++;
        s_touch_dirty = true;
    }
}

static void send_mouse_locked(int16_t dx, int16_t dy, uint8_t buttons, int8_t wheel)
{
    if (s_mouse_itf < 0) return;
    if (!s_mounted || !tud_hid_n_ready((uint8_t)s_mouse_itf)) {
        s_pending_dx = (int16_t)tm_clampi(s_pending_dx + dx, -32000, 32000);
        s_pending_dy = (int16_t)tm_clampi(s_pending_dy + dy, -32000, 32000);
        return;
    }
    int16_t mx = (int16_t)tm_clampi(s_pending_dx + dx, -32000, 32000);
    int16_t my = (int16_t)tm_clampi(s_pending_dy + dy, -32000, 32000);
    bool changed = mx || my || wheel || buttons != s_prev_buttons;
    if (!changed) return;
    uint8_t buf[6] = {
        buttons,
        (uint8_t)(mx & 0xFF), (uint8_t)((uint16_t)mx >> 8),
        (uint8_t)(my & 0xFF), (uint8_t)((uint16_t)my >> 8),
        (uint8_t)wheel,
    };
    if (tud_hid_n_report((uint8_t)s_mouse_itf, 0, buf, sizeof(buf))) {
        s_pending_dx = s_pending_dy = 0;
        s_prev_buttons = buttons;
        s_stats.mouse_reports++;
    } else {
        s_stats.send_errors++;
        s_pending_dx = (int16_t)tm_clampi(s_pending_dx + dx, -32000, 32000);
        s_pending_dy = (int16_t)tm_clampi(s_pending_dy + dy, -32000, 32000);
    }
}

static void send_keyboard_locked(const uint8_t kb[8])
{
    if (s_kb_itf < 0) return;
    bool changed = memcmp(kb, s_prev_kb, 8) != 0;
    if (!changed && !s_kb_dirty) return;
    if (!s_mounted || !tud_hid_n_ready((uint8_t)s_kb_itf)) {
        s_kb_dirty = true;
        return;
    }
    if (tud_hid_n_report((uint8_t)s_kb_itf, 0, kb, 8)) {
        memcpy(s_prev_kb, kb, 8);
        s_kb_dirty = false;
        s_stats.keyboard_reports++;
    } else {
        s_stats.send_errors++;
        s_kb_dirty = true;
    }
}

void tm_usbdev_send(const tm_report_t *rpt)
{
    if (!s_inited || !rpt) return;
    usb_lock();
    send_touch_locked(rpt);
    send_mouse_locked(rpt->mouse_dx, rpt->mouse_dy, rpt->mouse_buttons, rpt->wheel);
    send_keyboard_locked(rpt->keyboard);
    usb_unlock();
}

void tm_usbdev_release_all(void)
{
    if (!s_inited) return;
    tm_report_t r;
    memset(&r, 0, sizeof(r));
    tm_usbdev_send(&r);
    s_touch_dirty = true;
}

/* ------------------------------------------------------------------ */
/* 初始化                                                             */
/* ------------------------------------------------------------------ */
int tm_usbdev_init(uint8_t profile, uint8_t touch_contacts)
{
    if (s_inited) return 0;
    s_profile = profile;
    if (s_profile != TM_USB_PROFILE_ANDROID && s_profile != TM_USB_PROFILE_IOS_HYBRID) {
        s_profile = TM_USB_PROFILE_ANDROID;
    }
    touch_contacts = clamp_contacts(touch_contacts);
    build_touch_desc(touch_contacts);
    build_config_desc();

    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    s_lock = xSemaphoreCreateRecursiveMutex();
    memset(&s_stats, 0, sizeof(s_stats));
    s_release_pending = false;
    memset(s_prev_touch, 0, sizeof(s_prev_touch));
    s_prev_touch_len = (uint8_t)(s_touch_contacts * (s_touch_has_size ? 8 : 6) + 1);
    memset(s_prev_kb, 0, sizeof(s_prev_kb));
    s_prev_buttons = 0;

    const tinyusb_config_t cfg = {
        .device_descriptor = &s_device_desc,
        .string_descriptor = s_strings,
        .string_descriptor_count = sizeof(s_strings) / sizeof(s_strings[0]),
        .external_phy = false,
        .configuration_descriptor = s_config,
    };

    esp_err_t err = tinyusb_driver_install(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_driver_install failed: %s", esp_err_to_name(err));
        return -1;
    }
    s_inited = true;
    ESP_LOGI(TAG, "USB HID ready: profile=%u contacts=%u itf(t/m/k)=%d/%d/%d config=%u touchdesc=%u",
             s_profile, s_touch_contacts, s_touch_itf, s_mouse_itf, s_kb_itf,
             s_config_len, s_desc_touch_len);
    return 0;
}

bool tm_usbdev_mounted(void)
{
    return s_mounted;
}

tm_usbdev_stats_t tm_usbdev_get_stats(void)
{
    usb_lock();
    tm_usbdev_stats_t s = s_stats;
    s.mounted = s_mounted;
    usb_unlock();
    return s;
}

/* ------------------------------------------------------------------ */
/* 测试                                                               */
/* ------------------------------------------------------------------ */
static void test_touch_task(void *arg)
{
    float *p = (float *)arg;
    float x = p[0], y = p[1];
    uint16_t ms = (uint16_t)p[2];
    vPortFree(p);

    tm_report_t r;
    memset(&r, 0, sizeof(r));
    r.touch_count = 1;
    r.touches[0].id = 0x7F;
    r.touches[0].x = (uint16_t)(tm_clampf(x, 0, 1) * 32767.0f);
    r.touches[0].y = (uint16_t)(tm_clampf(y, 0, 1) * 32767.0f);

    usb_lock();
    send_touch_locked(&r);
    usb_unlock();
    vTaskDelay(pdMS_TO_TICKS(ms));
    tm_usbdev_release_all();
    vTaskDelete(NULL);
}

void tm_usbdev_test_touch(float x, float y, uint16_t ms)
{
    if (!s_inited || s_touch_itf < 0) return;
    if (ms < 30) ms = 30;
    if (ms > 2000) ms = 2000;
    float *p = (float *)pvPortMalloc(3 * sizeof(float));
    if (!p) return;
    p[0] = x; p[1] = y; p[2] = (float)ms;
    if (xTaskCreate(test_touch_task, "tm_test_touch", 3072, p, 6, NULL) != pdPASS) {
        vPortFree(p);
    }
}

void tm_usbdev_test_mouse(int16_t dx, int16_t dy)
{
    if (!s_inited || s_mouse_itf < 0) return;
    usb_lock();
    send_mouse_locked(dx, dy, s_prev_buttons, 0);
    usb_unlock();
}
