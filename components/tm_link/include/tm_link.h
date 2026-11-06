/**
 * @file tm_link.h
 * @brief 主控板 <-> 输入板 UART 链路协议
 *
 * 帧格式（固定 16 字节）：
 *   [0]   0xA5
 *   [1]   0x5A
 *   [2]   type
 *   [3]   seq (0..15)
 *   [4]   payload length (0..8)
 *   [5..12] payload
 *   [13]  flags / reserved
 *   [14..15] CRC16-CCITT over bytes 0..13, little endian
 *
 * 921600 8N1 下一帧约 174µs，可承载 1000Hz 鼠标事件。
 */
#ifndef TM_LINK_H
#define TM_LINK_H

#include "tm_core.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TM_LINK_MAGIC0       0xA5
#define TM_LINK_MAGIC1       0x5A
#define TM_LINK_FRAME_LEN    16
#define TM_LINK_PAYLOAD_LEN  8

typedef enum {
    TM_FRAME_HELLO     = 0x01,
    TM_FRAME_KEY       = 0x02,  /* usage, down */
    TM_FRAME_MOUSE     = 0x03,  /* dx i16, dy i16, buttons u8, wheel i8 */
    TM_FRAME_HEARTBEAT = 0x04,  /* uptime u32, events u16, errors u16 */
    TM_FRAME_CMD       = 0x05,  /* cmd u8, arg u8 */
    TM_FRAME_PING      = 0x06,
    TM_FRAME_PONG      = 0x07,
} tm_frame_type_t;

typedef enum {
    TM_CMD_TOGGLE_PAUSE = 0x01,
    TM_CMD_RESET_TOUCH  = 0x02,
    TM_CMD_PING         = 0x03,
} tm_link_cmd_t;

typedef struct {
    uint8_t type;
    uint8_t seq;
    uint8_t len;
    uint8_t payload[TM_LINK_PAYLOAD_LEN];
} tm_frame_t;

typedef struct {
    uint8_t  buf[TM_LINK_FRAME_LEN];
    uint8_t  n;
    uint32_t frames_ok;
    uint32_t frames_bad;
    uint32_t crc_errors;
    uint32_t resyncs;
} tm_link_decoder_t;

typedef void (*tm_link_frame_cb_t)(const tm_frame_t *frame, void *user);

/** 初始化 UART（角色无关）。返回 ESP_OK 成功。 */
esp_err_t tm_link_init(int uart_num, int tx_gpio, int rx_gpio, int baud);

/** 发送一个帧。线程安全，内部有互斥锁。 */
int tm_link_send(uint8_t type, const void *payload, uint8_t len);

int tm_link_send_key(uint8_t usage, bool down);
int tm_link_send_mouse(int16_t dx, int16_t dy, uint8_t buttons, int8_t wheel);
int tm_link_send_heartbeat(uint32_t uptime_ms, uint16_t events, uint16_t errors);
int tm_link_send_cmd(uint8_t cmd, uint8_t arg);

/** 启动接收任务（主控板）。回调在接收任务上下文执行。 */
esp_err_t tm_link_start_rx(tm_link_frame_cb_t cb, void *user);

tm_link_stats_t tm_link_get_stats(void);

void tm_link_decoder_init(tm_link_decoder_t *dec);
bool tm_link_decode_byte(tm_link_decoder_t *dec, uint8_t byte, tm_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TM_LINK_H */
