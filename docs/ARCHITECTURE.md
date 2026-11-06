# 架构与数据流

## 1. 总览

```
┌────────────── input 板 ──────────────┐        ┌────────────── main 板 ──────────────┐
│ USB Host (GPIO19/20)                 │        │ WiFi SoftAP + WebUI + REST API       │
│  键盘 / 鼠标 / Hub                   │        │                                      │
│        │ boot HID report             │        │  UART RX ──> tm_link decoder         │
│        ▼                             │ UART   │        │                             │
│  HID 解析 + 归一化事件                │ 16B帧  │        ▼                             │
│        │                             │───────>│  tm_engine（映射/轮盘/视角/连点）     │
│        ▼                             │ 921600 │        │                             │
│  tm_link TX（KEY/MOUSE/HEARTBEAT）    │        │        ▼                             │
└──────────────────────────────────────┘        │  tm_usbdev（TinyUSB HID，按目标构建）    │
                                                 │        │                             │
                                                 │        ▼                             │
                                                 │  手机（Android/iOS 触摸，或 iOS 光标） │
                                                 └──────────────────────────────────────┘
```

## 2. 组件职责

| 组件 | 职责 | 依赖 |
|---|---|---|
| `tm_core` | 类型、HID usage、键名解析、CRC、默认 config/profile | IDF timer |
| `tm_link` | 16 字节帧编解码、UART 初始化、RX 任务、统计 | tm_core, UART |
| `tm_engine` | 映射状态机、profile JSON、触点预算、输出完整 HID 状态 | tm_core, cJSON |
| `tm_store` | SPIFFS 挂载、config/profile 原子读写、目录列表 | tm_engine, SPIFFS |
| `tm_usbdev` | TinyUSB HID：Android 触摸 10+鼠标+键盘；iOS 触摸 5/10+鼠标+键盘 | tm_core, esp_tinyusb |
| `tm_usbhost` | 输入板 USB Host + boot HID 解析 | tm_core, tm_link, usb_host_hid |
| `tm_web` | WiFi AP、HTTP 服务器、REST API、内嵌 WebUI | tm_engine, tm_store, esp_http_server |
| `main` | 角色入口、任务创建、引擎/链路/Web 装配 | 以上全部 |

## 3. 线程模型

### 主控板

| 任务 | 优先级 | 核心 | 说明 |
|---|---:|---:|---|
| TinyUSB | 5（Kconfig） | 1 | esp_tinyusb 内部任务，处理 USB 中断/枚举/IN 端点 |
| HTTP server | 默认 | 任意 | esp_http_server 任务；调用引擎/存储接口 |
| `tm_link_rx` | 7 | 0 | UART 读取/解码，调用引擎输入接口 |
| `tm_engine` | 9 | 1 | 500Hz/1000Hz tick，生成 report，发送 HID |
| `tm_button` | 3 | 0 | BOOT 键暂停/恢复 |
| WiFi | IDF | 0 | AP 协议栈 |

引擎公开接口内部使用递归互斥锁，所以链路任务、HTTP 任务和 tick 任务可以并发调用。USB 设备层另有自己的递归锁，串行化多任务发送。

### 输入板

| 任务 | 优先级 | 核心 | 说明 |
|---|---:|---:|---|
| USB Host lib | 5 | 0 | `usb_host_lib_handle_events` |
| HID host | 6（后台） | 0 | HID 客户端事件、报告回调 |
| `tm_hb` | 3 | 0 | 200ms 心跳 |
| `tm_button` | 2 | 0 | BOOT 键发送暂停命令 |

## 4. 一次按键的生命周期

1. 键盘通过 USB 中断 IN 报告发送 8 字节 boot report。
2. `tm_usbhost` 对比上一次 modifiers/keys，产生 KEY 帧（按下/松开）。
3. UART 921600 发送 16 字节帧；主控 `tm_link_rx` 校验 CRC。
4. `tm_engine_key` 更新 256 bit 物理键位图。
5. 下一个 tick：
   - 如果该键在 `profile.keys[]` 且目标 Android：申请一个触点槽，按 `mode/holdMs/repeatMs` 维护；
   - 如果该键是 WASD/Shift：更新轮盘触点；
   - 如果该键未被消费：进入 6KRO 键盘报文。
6. `tm_usbdev_send` 组装完整触摸/鼠标/键盘状态，只有变化时才通过 TinyUSB 发送。
7. 手机收到 HID 报文；Android/iOS 混合模式在视角状态发触摸，在指针状态发鼠标。F8 只切引擎输出，不改变 USB 身份。

## 5. 坐标与旋转

- Profile 内部坐标统一为 `[0,1]`，x 右、y 下。
- WebUI 画布与固件使用同一套归一化坐标。
- `profile.rotation` 在输出前应用：
  - 0：不变
  - 90：`(x,y) -> (y, 1-x)`
  - 180：`(x,y) -> (1-x, 1-y)`
  - 270：`(x,y) -> (1-y, x)`
- 触摸 HID 输出为 `uint16 [0,32767]`；鼠标为相对 `int16`。

## 6. 触点预算

- 固件启动时按 `target/iosMaxContacts` 构建 HID 描述符和接口数量；Android 10 点，iOS 5/10 点，两者都是“触摸+鼠标+键盘”。切换后需重启。
- 每个持续按住的控制占一个 owner：轮盘、视角、按键/鼠标绑定。
- 新触点无空槽时：
  - 找优先级最低的受害者；
  - 新优先级更高 -> 淘汰；否则抑制。
- 默认优先级（引擎内部 = 20 + profile.priority）：
  - 开火 100、轮盘 70、视角 60、跳跃 55、副技能 45、动作 35–44。
- 视角触点被淘汰后会在下一 tick 重新申请；绑定/轮盘按自身状态恢复。

## 7. 掉线安全

- 输入板每 200ms 发心跳。
- 主控引擎任务检查 `last_rx_ms`；超过 600ms 没有新帧：
  1. `tm_engine_reset()` 清空按键/鼠标/触点状态；
  2. `tm_usbdev_release_all()` 发送空触摸/键盘/鼠标状态；
  3. 等输入板恢复后重新接收事件。
- 这样拔掉输入板不会留下“按住”的触点或键盘键。

## 8. 存储

```
/spiffs/config.json           全局配置（target、polling、WiFi、activeProfile）
/spiffs/profiles/<name>.json  每个方案
```

- 写入流程：`.tmp` -> fsync -> 旧文件 `.bak` -> rename -> 删除 `.bak`。
- 配置/方案都经过 cJSON 解析和范围校验后再落盘。
- SPIFFS 分区 1.875 MiB（16 MiB 布局）；8 MiB 布局为 896 KiB。
- 方案名是文件名，限制 31 字符，不允许 `/ \ ..`。

## 9. 为什么不把映射放输入板

- 输入板只做 USB Host，实时性要求高，不应被 WiFi/HTTP/JSON 干扰。
- 映射算法和 WebUI 都在主控板，输入板可以做成很小的固件（当前 282 KiB）。
- 链路只传归一化事件，未来可以替换成 BLE/PC 透传而不改引擎。
