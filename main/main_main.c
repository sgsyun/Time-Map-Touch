/**
 * @file main_main.c
 * @brief 主控板 main：链路接收 -> 映射引擎 -> USB HID -> 手机
 */
#include "sdkconfig.h"
#include <string.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "driver/gpio.h"

#include "tm_core.h"
#include "tm_link.h"
#include "tm_engine.h"
#include "tm_store.h"
#include "tm_usbdev.h"
#include "tm_web.h"

#define TAG "tm_main"

static tm_engine_t s_engine;
static tm_config_t s_cfg;
static tm_profile_t s_profile;

static void on_link_frame(const tm_frame_t *f, void *user)
{
    (void)user;
    switch (f->type) {
    case TM_FRAME_KEY:
        if (f->len >= 2) tm_engine_key(&s_engine, f->payload[0], f->payload[1] != 0);
        break;
    case TM_FRAME_MOUSE:
        if (f->len >= 6) {
            int16_t dx = (int16_t)((uint16_t)f->payload[0] | ((uint16_t)f->payload[1] << 8));
            int16_t dy = (int16_t)((uint16_t)f->payload[2] | ((uint16_t)f->payload[3] << 8));
            tm_engine_mouse_buttons(&s_engine, f->payload[4]);
            tm_engine_mouse_move(&s_engine, dx, dy);
            tm_engine_wheel(&s_engine, (int8_t)f->payload[5]);
        }
        break;
    case TM_FRAME_CMD:
        if (f->len >= 1) {
            if (f->payload[0] == TM_CMD_TOGGLE_PAUSE) tm_engine_toggle_pause(&s_engine);
            else if (f->payload[0] == TM_CMD_RESET_TOUCH) tm_engine_reset(&s_engine);
        }
        break;
    case TM_FRAME_HEARTBEAT:
    case TM_FRAME_PONG:
    default:
        break;
    }
}

static void engine_task(void *arg)
{
    (void)arg;
    int64_t next_us = esp_timer_get_time();
    tm_report_t report;
    uint32_t last_rx_seen = 0;
    bool had_link = false;

    while (1) {
        int64_t now_us = esp_timer_get_time();
        if (now_us < next_us) {
            vTaskDelay(1);
            continue;
        }
        uint32_t interval_us = 1000000u / (s_cfg.polling_hz ? s_cfg.polling_hz : 500);
        if (interval_us < 1000) interval_us = 1000;
        next_us += interval_us;
        if (next_us < now_us) next_us = now_us + interval_us;

        uint32_t now_ms = (uint32_t)(now_us / 1000);
        tm_engine_tick(&s_engine, now_ms, &report);
        tm_usbdev_send(&report);

        /* 输入板掉线保护：超过 600ms 没有新帧，释放所有触点，避免粘键。 */
        tm_link_stats_t ls = tm_link_get_stats();
        if (ls.last_rx_ms != last_rx_seen) {
            last_rx_seen = ls.last_rx_ms;
            had_link = true;
        } else if (had_link && ls.last_rx_ms &&
                   (uint32_t)(now_ms - ls.last_rx_ms) > 600) {
            ESP_LOGW(TAG, "input link lost, releasing all touches");
            tm_engine_reset(&s_engine);
            tm_usbdev_release_all();
            had_link = false;
        }
    }
}

static void button_task(void *arg)
{
    (void)arg;
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << 0),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    int stable = 1;
    int64_t last_change = esp_timer_get_time();
    while (1) {
        int raw = gpio_get_level(GPIO_NUM_0);
        int64_t now = esp_timer_get_time();
        if (raw != stable) {
            if (now - last_change > 30000) {
                if (raw == 0) {
                    tm_engine_toggle_pause(&s_engine);
                    ESP_LOGW(TAG, "BOOT pressed: mapping %s",
                             "toggled");
                }
                stable = raw;
                last_change = now;
            }
        } else {
            last_change = now;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== 时光映射 TimeMapping %s / main ===", TM_VERSION);

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    if (tm_store_init() != ESP_OK) {
        ESP_LOGE(TAG, "storage init failed");
    }
    tm_store_get_config(&s_cfg);

    tm_engine_init(&s_engine);
    if (tm_store_load_profile(s_cfg.active_profile, &s_profile) != ESP_OK) {
        ESP_LOGW(TAG, "active profile '%s' missing, using built-in FPS default",
                 s_cfg.active_profile);
        tm_default_profile(&s_profile);
    }
    tm_engine_set_profile(&s_engine, &s_profile);
    tm_engine_set_target(&s_engine, s_cfg.target);
    tm_engine_set_ios(&s_engine, s_cfg.ios_native_cursor, s_cfg.ios_touch,
                      s_cfg.target == TM_TARGET_IOS ? s_cfg.ios_max_contacts : TM_MAX_CONTACTS,
                      s_cfg.ios_sensitivity);
    tm_engine_set_rate(&s_engine, s_cfg.polling_hz);
    tm_engine_set_pointer_key(&s_engine, s_cfg.pointer_toggle_key);

    ESP_LOGI(TAG, "view cfg c=%.3f,%.3f wh=%.3f,%.3f rot=%u screen=%ux%u",
             s_profile.view.center.x, s_profile.view.center.y,
             s_profile.view.width, s_profile.view.height, s_profile.rotation,
             s_profile.screen_w, s_profile.screen_h);
    ESP_LOGI(TAG, "target=%s profile='%s' bindings=%u polling=%uHz",
             s_cfg.target == TM_TARGET_IOS ? "iOS" : "Android",
             s_profile.name, s_profile.n_bindings, s_cfg.polling_hz);

    uint8_t usb_profile = TM_USB_PROFILE_ANDROID;
    uint8_t usb_contacts = TM_MAX_CONTACTS;  /* Android 10 点，6 字节/指 */
    if (s_cfg.target == TM_TARGET_IOS) {
        usb_profile = TM_USB_PROFILE_IOS_HYBRID;
        usb_contacts = s_cfg.ios_max_contacts;
    }
    if (tm_usbdev_init(usb_profile, usb_contacts) != 0) {
        ESP_LOGE(TAG, "USB device init failed");
    }

    err = tm_link_init(CONFIG_TM_LINK_UART_NUM, CONFIG_TM_LINK_TX_GPIO,
                       CONFIG_TM_LINK_RX_GPIO, CONFIG_TM_LINK_BAUD);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init failed");
    } else {
        tm_link_start_rx(on_link_frame, NULL);
    }

#ifdef CONFIG_TM_ENABLE_WEBUI
    tm_web_start(&s_engine, &s_cfg);
#endif

    xTaskCreatePinnedToCore(engine_task, "tm_engine", 6144, NULL, 9, NULL, 1);
    xTaskCreatePinnedToCore(button_task, "tm_button", 2560, NULL, 3, NULL, 0);

    ESP_LOGI(TAG, "=== main running ===");
}
