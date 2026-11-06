# 板间链路协议（TM-LINK v1）

两块 ESP32-S3 使用 UART，默认 **921600 8N1**，TX/RX 交叉，GND 共地。协议是固定 16 字节、带 CRC16 的二进制帧，适合 500–1000Hz 鼠标事件。

## 1. 帧格式

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 1 | magic0 | `0xA5` |
| 1 | 1 | magic1 | `0x5A` |
| 2 | 1 | type | 见下表 |
| 3 | 1 | seq | 0..15 循环 |
| 4 | 1 | len | payload 长度 0..8 |
| 5 | 8 | payload | 小端；不足补 0 |
| 13 | 1 | flags | 保留，当前 0 |
| 14 | 2 | crc16 | CRC16-CCITT(0x1021, init 0xFFFF)，覆盖 byte 0..13，小端 |

一帧 16 字节，921600 下约 **174µs**（含 UART 起止位约 174µs），理论可承载 >5000 帧/秒。

## 2. 帧类型

| type | 名称 | payload | 方向 |
|---:|---|---|---|
| 0x01 | HELLO | version, caps, ... | input → main（预留） |
| 0x02 | KEY | usage, down | input → main |
| 0x03 | MOUSE | dx i16, dy i16, buttons u8, wheel i8 | input → main |
| 0x04 | HEARTBEAT | uptime u32, events u16, errors u16 | input → main |
| 0x05 | CMD | cmd u8, arg u8 | 双向，当前 input → main |
| 0x06 | PING | 可选 | main → input（预留） |
| 0x07 | PONG | 可选 | input → main（预留） |

### KEY

- `usage`：USB HID Keyboard/Keypad usage（0x04 = A，0x1C = Y，0xE1 = 左 Shift）。
- `down`：1 按下，0 松开。
- 输入板把键盘修饰键也转成独立 KEY 帧，主控板维护 256 bit 位图。

### MOUSE

```
byte 0-1: dx, int16 little-endian（相对位移）
byte 2-3: dy, int16 little-endian
byte 4  : buttons 位图（bit0 左，bit1 右，bit2 中，bit3 侧1，bit4 侧2）
byte 5  : wheel, int8
```

输入板仅在 dx/dy/wheel 非零或按钮变化时发送。1000Hz 鼠标满载约 16 KB/s，远低于 UART 带宽。

### HEARTBEAT

- `uptime`：输入板 `esp_timer_get_time()/1000`。
- `events`：已处理的 HID 报告数低 16 位。
- `errors`：HID 解析错误 + 链路 CRC 错误低 16 位。
- 每 200ms 发送一次。

主控板 `tm_link_get_stats()` 用 `last_rx_ms` 判断在线；主控引擎在 600ms 无新帧时执行 `tm_engine_reset()` + 释放所有触点，避免输入板掉线后出现粘键/粘触点。

## 3. 解码与重同步

接收端逐字节状态机：

1. 等待 `0xA5`；
2. 等待 `0x5A`；
3. 收满 16 字节；
4. 检查 `len <= 8` 和 CRC；
5. 成功则输出，失败则从缓冲区中寻找下一个 `A5 5A` 继续。

输入的随机噪声、半帧、错误 CRC 不会导致死锁；压力测试见 `tests/test_protocol_hid.py`。

## 4. 线程与缓冲

- 输入板：USB HID 回调里直接组帧并 `uart_write_bytes`；UART 驱动 TX 环形缓冲 2048 字节。心跳任务与 HID 回调通过互斥锁串行化 16 字节写入。
- 主控板：UART RX 环形缓冲 4096 字节；独立任务读串口、解码、把事件写入引擎（引擎接口内部有递归锁）。
- 主控板不要求输入板 ACK；心跳丢失由主控板单方面检测。

## 5. 扩展

- 需要多指绝对触摸透传时，新增 `TOUCH` 帧（contact id/state/x/y），payload 8 字节。
- 需要 NKRO 时，新增 `NKRO` 帧（offset + 4 字节位图）。
- 任何新增类型必须保持 16 字节帧长和 CRC 覆盖范围，避免破坏现有解码器。
- 版本协商可通过 HELLO caps 字段实现；当前 MVP 固定 v1。
