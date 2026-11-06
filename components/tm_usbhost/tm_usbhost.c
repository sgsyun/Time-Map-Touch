/**
 * @file tm_usbhost.c
 * @brief 输入板 USB Host 实现
 *
 * MVP 只接管 boot subclass 键盘/鼠标（bInterfaceSubClass=1），
 * 对设备发 SET_PROTOCOL(BOOT)，因此不需要解析任意 report descriptor。
 * 这是兼容性最好、代码量最小的路径；NKRO/自定义 HID 可后续扩展。
 */
#include "tm_usbhost.h"
#include "tm_link.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "usb/usb_host.h"
#include "usb/hid_host.h"
#include <string.h>

#define TAG "tm_usbhost"
#define MAX_DEV 4

typedef struct {
    bool used;
    hid_host_device_handle_t handle;
    uint8_t type;       /* 1=keyboard 2=mouse */
    uint8_t prev_mods;
    uint8_t prev_keys[6];
    uint8_t prev_buttons;
} dev_slot_t;

static dev_slot_t s_devs[MAX_DEV];
static tm_usbhost_stats_t s_stats;
static SemaphoreHandle_t s_ready;
static TaskHandle_t s_usb_task;

static int slot_find(hid_host_device_handle_t h)
{
    for (int i = 0; i < MAX_DEV; i++) {
        if (s_devs[i].used && s_devs[i].handle == h) return i;
    }
    return -1;
}

static int slot_alloc(hid_host_device_handle_t h, uint8_t type)
{
    for (int i = 0; i < MAX_DEV; i++) {
        if (!s_devs[i].used) {
            memset(&s_devs[i], 0, sizeof(s_devs[i]));
            s_devs[i].used = true;
            s_devs[i].handle = h;
            s_devs[i].type = type;
            s_stats.active++;
            s_stats.connect_count++;
            return i;
        }
    }
    return -1;
}

static void slot_free(hid_host_device_handle_t h)
{
    int i = slot_find(h);
    if (i < 0) return;
    s_devs[i].used = false;
    if (s_stats.active) s_stats.active--;
    s_stats.disconnect_count++;
}

static bool key_in_list(const uint8_t *list, uint8_t key)
{
    for (int i = 0; i < 6; i++) if (list[i] == key) return true;
    return false;
}

static void handle_keyboard(int slot, const uint8_t *data, size_t len)
{
    if (len < 8) { s_stats.parse_errors++; return; }
    uint8_t mods = data[0];
    uint8_t keys[6];
    memcpy(keys, &data[2], 6);

    uint8_t changed_mods = mods ^ s_devs[slot].prev_mods;
    for (int bit = 0; bit < 8; bit++) {
        if (changed_mods & (1u << bit)) {
            tm_link_send_key((uint8_t)(0xE0 + bit), (mods >> bit) & 1u);
        }
    }

    ESP_LOGI(TAG, "kb report mods=%02X keys=%02X %02X %02X %02X %02X %02X",
             mods, keys[0], keys[1], keys[2], keys[3], keys[4], keys[5]);

    for (int i = 0; i < 6; i++) {
        uint8_t k = s_devs[slot].prev_keys[i];
        if (k >= 4 && !key_in_list(keys, k)) {
            tm_link_send_key(k, false);
            if (k == 0x1A || k == 0x16 || k == 0x04 || k == 0x07)
                ESP_LOGI(TAG, "key %02X up", k);
        }
    }
    for (int i = 0; i < 6; i++) {
        uint8_t k = keys[i];
        if (k >= 4 && !key_in_list(s_devs[slot].prev_keys, k)) {
            tm_link_send_key(k, true);
            if (k == 0x1A || k == 0x16 || k == 0x04 || k == 0x07)
                ESP_LOGI(TAG, "key %02X down", k);
        }
    }

    s_devs[slot].prev_mods = mods;
    memcpy(s_devs[slot].prev_keys, keys, 6);
    s_stats.reports++;
}

static void handle_mouse(int slot, const uint8_t *data, size_t len)
{
    if (len < 3) { s_stats.parse_errors++; return; }
    uint8_t buttons = data[0];
    int16_t dx = (int8_t)data[1];
    int16_t dy = (int8_t)data[2];
    int8_t wheel = len >= 4 ? (int8_t)data[3] : 0;

    bool changed = dx || dy || wheel || buttons != s_devs[slot].prev_buttons;
    if (changed) {
        tm_link_send_mouse(dx, dy, buttons, wheel);
        s_devs[slot].prev_buttons = buttons;
        s_stats.reports++;
    }
}

static void hid_iface_cb(hid_host_device_handle_t h,
                         const hid_host_interface_event_t event,
                         void *arg)
{
    (void)arg;
    int slot = slot_find(h);
    if (slot < 0) return;

    switch (event) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
        uint8_t data[64] = {0};
        size_t len = 0;
        if (hid_host_device_get_raw_input_report_data(h, data, sizeof(data), &len) != ESP_OK) {
            s_stats.parse_errors++;
            return;
        }
        if (s_devs[slot].type == 1) handle_keyboard(slot, data, len);
        else if (s_devs[slot].type == 2) handle_mouse(slot, data, len);
        break;
    }
    case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
        s_stats.parse_errors++;
        ESP_LOGW(TAG, "transfer error");
        break;
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        hid_host_device_close(h);
        slot_free(h);
        ESP_LOGI(TAG, "HID disconnected");
        break;
    default:
        break;
    }
}

static void hid_dev_cb(hid_host_device_handle_t h,
                       const hid_host_driver_event_t event,
                       void *arg)
{
    (void)arg;
    if (event != HID_HOST_DRIVER_EVENT_CONNECTED) return;

    hid_host_dev_params_t params;
    if (hid_host_device_get_params(h, &params) != ESP_OK) {
        ESP_LOGW(TAG, "get_params failed");
        return;
    }

    uint8_t type = 0;
    if (params.sub_class == HID_SUBCLASS_BOOT_INTERFACE) {
        if (params.proto == HID_PROTOCOL_KEYBOARD) type = 1;
        else if (params.proto == HID_PROTOCOL_MOUSE) type = 2;
    }
    if (type == 0) {
        ESP_LOGW(TAG, "skip non-boot HID iface=%u subclass=%u proto=%u",
                 params.iface_num, params.sub_class, params.proto);
        return;
    }

    int slot = slot_alloc(h, type);
    if (slot < 0) {
        ESP_LOGW(TAG, "device table full");
        return;
    }

    const hid_host_device_config_t cfg = {
        .callback = hid_iface_cb,
        .callback_arg = NULL,
    };
    esp_err_t err = hid_host_device_open(h, &cfg);
    if (err == ESP_OK) {
        hid_class_request_set_protocol(h, HID_REPORT_PROTOCOL_BOOT);
        if (type == 1) hid_class_request_set_idle(h, 0, 0);
        err = hid_host_device_start(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "open/start failed: %s", esp_err_to_name(err));
        hid_host_device_close(h);
        slot_free(h);
        return;
    }
    ESP_LOGI(TAG, "HID %s connected (iface=%u addr=%u)",
             type == 1 ? "keyboard" : "mouse", params.iface_num, params.addr);
}

static void usb_lib_task(void *arg)
{
    (void)arg;
    const usb_host_config_t host_config = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    esp_err_t err = usb_host_install(&host_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "usb_host_install failed: %s", esp_err_to_name(err));
        xSemaphoreGive(s_ready);
        vTaskDelete(NULL);
        return;
    }
    xSemaphoreGive(s_ready);

    while (1) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
            /* HID 驱动仍持有 client；正常运行时不会走到这里。 */
        }
    }
}

esp_err_t tm_usbhost_init(void)
{
    s_ready = xSemaphoreCreateBinary();
    if (!s_ready) return ESP_ERR_NO_MEM;

    BaseType_t ok = xTaskCreatePinnedToCore(usb_lib_task, "tm_usb_lib", 4096,
                                            NULL, 5, &s_usb_task, 0);
    if (ok != pdPASS) return ESP_ERR_NO_MEM;
    if (xSemaphoreTake(s_ready, pdMS_TO_TICKS(3000)) != pdTRUE) {
        ESP_LOGE(TAG, "USB host install timeout");
        return ESP_ERR_TIMEOUT;
    }

    const hid_host_driver_config_t hid_cfg = {
        .create_background_task = true,
        .task_priority = 6,
        .stack_size = 4096,
        .core_id = 0,
        .callback = hid_dev_cb,
        .callback_arg = NULL,
    };
    esp_err_t err = hid_host_install(&hid_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hid_host_install failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "USB HID host ready (boot keyboard/mouse only)");
    return ESP_OK;
}

tm_usbhost_stats_t tm_usbhost_get_stats(void)
{
    return s_stats;
}
