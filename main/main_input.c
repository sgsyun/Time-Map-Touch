/**
 * @file main_input.c
 * @brief 输入板 input：USB Host 键鼠 -> UART 链路
 *
 * 不启用 WiFi，UART0 保留日志，UART1 GPIO1/2 与主控板相连。
 */
#include "sdkconfig.h"
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include <stdio.h>
#include <stdlib.h>

#include "tm_core.h"
#include "tm_link.h"
#include "tm_usbhost.h"

#define TAG "tm_input"

static void heartbeat_task(void *arg)
{
    (void)arg;
    while (1) {
        tm_usbhost_stats_t us = tm_usbhost_get_stats();
        tm_link_stats_t ls = tm_link_get_stats();
        tm_link_send_heartbeat((uint32_t)(esp_timer_get_time() / 1000),
                               (uint16_t)(us.reports & 0xFFFF),
                               (uint16_t)((us.parse_errors + ls.crc_errors) & 0xFFFF));
        vTaskDelay(pdMS_TO_TICKS(200));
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
    int64_t last = esp_timer_get_time();
    while (1) {
        int raw = gpio_get_level(GPIO_NUM_0);
        int64_t now = esp_timer_get_time();
        if (raw != stable) {
            if (now - last > 30000) {
                if (raw == 0) {
                    tm_link_send_cmd(TM_CMD_TOGGLE_PAUSE, 0);
                    ESP_LOGI(TAG, "BOOT pressed -> toggle pause sent");
                }
                stable = raw;
                last = now;
            }
        } else {
            last = now;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void serial_test_line(char *line)
{
    int a = 0, b = 0, c = 0, d = 0;
    char cmd = line[0];
    if (cmd == 'K' || cmd == 'k') {
        if (sscanf(line + 1, "%d %d", &a, &b) == 2 && a >= 0 && a <= 255) {
            ESP_LOGI(TAG, "serial K %d %d", a, b);
            tm_link_send_key((uint8_t)a, b != 0);
        }
    } else if (cmd == 'M' || cmd == 'm') {
        int n = sscanf(line + 1, "%d %d %d %d", &a, &b, &c, &d);
        if (n >= 2) {
            if (a < -32768) a = -32768;
            if (a > 32767) a = 32767;
            if (b < -32768) b = -32768;
            if (b > 32767) b = 32767;
            tm_link_send_mouse((int16_t)a, (int16_t)b, (uint8_t)c, (int8_t)d);
        }
    } else if (cmd == 'B' || cmd == 'b') {
        if (sscanf(line + 1, "%d", &a) == 1) {
            tm_link_send_mouse(0, 0, (uint8_t)a, 0);
        }
    } else if (cmd == 'R' || cmd == 'r') {
        tm_link_send_mouse(0, 0, 0, 0);
    }
}

/* PC COM4 -> 输入板 UART0；生成与 USB Host 相同的链路帧，便于无 Hub 测试。 */
static void serial_test_task(void *arg)
{
    (void)arg;
    if (!uart_is_driver_installed(UART_NUM_0)) {
        uart_driver_install(UART_NUM_0, 1024, 0, 0, NULL, 0);
    }
    const uart_config_t cfg = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(UART_NUM_0, &cfg);

    char line[96];
    size_t n = 0;
    ESP_LOGI(TAG, "serial test ready: K <usage> <0|1>, M <dx> <dy> [buttons] [wheel], R");
    while (1) {
        uint8_t ch;
        int r = uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(100));
        if (r != 1) continue;
        if (ch == '\r' || ch == '\n') {
            if (n) {
                line[n] = 0;
                serial_test_line(line);
                n = 0;
            }
        } else if (n < sizeof(line) - 1) {
            line[n++] = (char)ch;
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== 时光映射 TimeMapping %s / input ===", TM_VERSION);

    esp_err_t err = tm_link_init(CONFIG_TM_LINK_UART_NUM, CONFIG_TM_LINK_TX_GPIO,
                                 CONFIG_TM_LINK_RX_GPIO, CONFIG_TM_LINK_BAUD);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init failed");
    }

    if (tm_usbhost_init() != ESP_OK) {
        ESP_LOGE(TAG, "USB host init failed");
    }

    xTaskCreatePinnedToCore(heartbeat_task, "tm_hb", 3072, NULL, 3, NULL, 0);
    xTaskCreatePinnedToCore(button_task, "tm_button", 2560, NULL, 2, NULL, 0);
    xTaskCreatePinnedToCore(serial_test_task, "tm_serial", 4096, NULL, 2, NULL, 0);

    ESP_LOGI(TAG, "=== input running: GPIO%d(TX) <-> main, GPIO%d(RX) ===",
             CONFIG_TM_LINK_TX_GPIO, CONFIG_TM_LINK_RX_GPIO);
}
