/**
 * @file tm_link.c
 * @brief UART 链路实现
 */
#include "tm_link.h"
#include "esp_log.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include <string.h>

#define TAG "tm_link"

static int s_uart = -1;
static SemaphoreHandle_t s_tx_lock;
static uint8_t s_seq;
static tm_link_stats_t s_stats;
static tm_link_frame_cb_t s_cb;
static void *s_cb_user;
static TaskHandle_t s_rx_task;

static int write_all(const uint8_t *data, size_t len)
{
    if (s_uart < 0) return -1;
    if (s_tx_lock) xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    int n = uart_write_bytes(s_uart, (const char *)data, len);
    if (s_tx_lock) xSemaphoreGive(s_tx_lock);
    return n;
}

esp_err_t tm_link_init(int uart_num, int tx_gpio, int rx_gpio, int baud)
{
    if (s_uart >= 0) return ESP_OK;

    const uart_config_t cfg = {
        .baud_rate = baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(uart_num, 4096, 2048, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install(%d) failed: %s", uart_num, esp_err_to_name(err));
        return err;
    }
    err = uart_param_config(uart_num, &cfg);
    if (err == ESP_OK) {
        err = uart_set_pin(uart_num, tx_gpio, rx_gpio, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart config failed: %s", esp_err_to_name(err));
        uart_driver_delete(uart_num);
        return err;
    }
    uart_flush_input(uart_num);
    s_uart = uart_num;
    s_tx_lock = xSemaphoreCreateMutex();
    memset(&s_stats, 0, sizeof(s_stats));
    s_seq = 0;
    ESP_LOGI(TAG, "link UART%d ready: TX=%d RX=%d %d 8N1", uart_num, tx_gpio, rx_gpio, baud);
    return ESP_OK;
}

int tm_link_send(uint8_t type, const void *payload, uint8_t len)
{
    if (s_uart < 0 || len > TM_LINK_PAYLOAD_LEN) return -1;
    if (len && !payload) return -1;

    uint8_t f[TM_LINK_FRAME_LEN];
    memset(f, 0, sizeof(f));
    f[0] = TM_LINK_MAGIC0;
    f[1] = TM_LINK_MAGIC1;
    f[2] = type;
    f[3] = (uint8_t)(s_seq++ & 0x0F);
    f[4] = len;
    if (len) memcpy(&f[5], payload, len);
    uint16_t crc = tm_crc16(f, 14);
    f[14] = (uint8_t)(crc & 0xFF);
    f[15] = (uint8_t)(crc >> 8);

    int n = write_all(f, sizeof(f));
    if (n == (int)sizeof(f)) {
        s_stats.tx_frames++;
        return n;
    }
    return n < 0 ? n : -1;
}

int tm_link_send_key(uint8_t usage, bool down)
{
    uint8_t p[2] = {usage, down ? 1 : 0};
    return tm_link_send(TM_FRAME_KEY, p, sizeof(p));
}

int tm_link_send_mouse(int16_t dx, int16_t dy, uint8_t buttons, int8_t wheel)
{
    uint8_t p[6] = {
        (uint8_t)(dx & 0xFF), (uint8_t)((uint16_t)dx >> 8),
        (uint8_t)(dy & 0xFF), (uint8_t)((uint16_t)dy >> 8),
        buttons, (uint8_t)wheel,
    };
    return tm_link_send(TM_FRAME_MOUSE, p, sizeof(p));
}

int tm_link_send_heartbeat(uint32_t uptime_ms, uint16_t events, uint16_t errors)
{
    uint8_t p[8] = {
        (uint8_t)(uptime_ms & 0xFF), (uint8_t)((uptime_ms >> 8) & 0xFF),
        (uint8_t)((uptime_ms >> 16) & 0xFF), (uint8_t)((uptime_ms >> 24) & 0xFF),
        (uint8_t)(events & 0xFF), (uint8_t)(events >> 8),
        (uint8_t)(errors & 0xFF), (uint8_t)(errors >> 8),
    };
    return tm_link_send(TM_FRAME_HEARTBEAT, p, sizeof(p));
}

int tm_link_send_cmd(uint8_t cmd, uint8_t arg)
{
    uint8_t p[2] = {cmd, arg};
    return tm_link_send(TM_FRAME_CMD, p, sizeof(p));
}

void tm_link_decoder_init(tm_link_decoder_t *dec)
{
    if (!dec) return;
    memset(dec, 0, sizeof(*dec));
}

bool tm_link_decode_byte(tm_link_decoder_t *dec, uint8_t byte, tm_frame_t *out)
{
    if (!dec) return false;

    if (dec->n == 0) {
        if (byte == TM_LINK_MAGIC0) dec->n = 1;
        return false;
    }
    if (dec->n == 1) {
        if (byte == TM_LINK_MAGIC1) {
            dec->buf[0] = TM_LINK_MAGIC0;
            dec->buf[1] = TM_LINK_MAGIC1;
            dec->n = 2;
        } else if (byte == TM_LINK_MAGIC0) {
            dec->n = 1;
        } else {
            dec->n = 0;
        }
        return false;
    }

    dec->buf[dec->n++] = byte;
    if (dec->n < TM_LINK_FRAME_LEN) return false;

    bool ok = false;
    uint8_t len = dec->buf[4];
    if (len <= TM_LINK_PAYLOAD_LEN) {
        uint16_t want = (uint16_t)dec->buf[14] | ((uint16_t)dec->buf[15] << 8);
        uint16_t got = tm_crc16(dec->buf, 14);
        if (want == got) {
            if (out) {
                out->type = dec->buf[2];
                out->seq = dec->buf[3];
                out->len = len;
                memset(out->payload, 0, sizeof(out->payload));
                memcpy(out->payload, &dec->buf[5], len);
            }
            dec->frames_ok++;
            s_stats.rx_frames++;
            s_stats.last_rx_ms = (uint32_t)(esp_timer_get_time() / 1000);
            ok = true;
        } else {
            dec->crc_errors++;
            s_stats.crc_errors++;
        }
    } else {
        dec->frames_bad++;
        s_stats.bad_frames++;
    }

    if (!ok) {
        /* 从本帧第 2 个字节继续找下一次帧头；保留末尾孤立的 0xA5，
         * 这样下一字节是 0x5A 时仍能重新同步。 */
        uint8_t tmp[TM_LINK_FRAME_LEN];
        memcpy(tmp, dec->buf, sizeof(tmp));
        dec->n = 0;
        for (int i = 1; i < TM_LINK_FRAME_LEN; i++) {
            if (tmp[i] == TM_LINK_MAGIC0) {
                memmove(dec->buf, &tmp[i], TM_LINK_FRAME_LEN - i);
                dec->n = (uint8_t)(TM_LINK_FRAME_LEN - i);
                break;
            }
        }
        dec->resyncs++;
        return false;
    }

    dec->n = 0;
    return true;
}

static void rx_task(void *arg)
{
    (void)arg;
    uint8_t buf[128];
    tm_link_decoder_t dec;
    tm_link_decoder_init(&dec);

    while (1) {
        int n = uart_read_bytes(s_uart, buf, sizeof(buf), pdMS_TO_TICKS(20));
        if (n <= 0) continue;
        for (int i = 0; i < n; i++) {
            tm_frame_t f;
            if (tm_link_decode_byte(&dec, buf[i], &f) && s_cb) {
                s_cb(&f, s_cb_user);
            }
        }
    }
}

esp_err_t tm_link_start_rx(tm_link_frame_cb_t cb, void *user)
{
    if (s_uart < 0) return ESP_ERR_INVALID_STATE;
    if (s_rx_task) return ESP_OK;
    s_cb = cb;
    s_cb_user = user;
    BaseType_t ok = xTaskCreatePinnedToCore(rx_task, "tm_link_rx", 4096, NULL, 7, &s_rx_task, 0);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

tm_link_stats_t tm_link_get_stats(void)
{
    tm_link_stats_t st = s_stats;
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    st.online = st.last_rx_ms != 0 && (now - st.last_rx_ms) < 1500;
    return st;
}
