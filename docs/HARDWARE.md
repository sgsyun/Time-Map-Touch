# 硬件与接线

## 1. 角色

| 板子 | 角色 | 接什么 |
|---|---|---|
| input | USB Host + 链路发送 | 键盘、鼠标（通过带供电 Hub/拓展坞） |
| main | USB Device + 映射 + WiFi/WebUI | 手机（原生 USB）；外部 5V 供电 |

两块板都必须是 **ESP32-S3**，并且都有可用的原生 USB（GPIO19/20）。仅靠板载 USB-UART 口不能做 Host/Device。

## 2. 接线

```
input GPIO1 (TX) ──────────────> main GPIO2 (RX)
input GPIO2 (RX) <────────────── main GPIO1 (TX)
input GND       ───────────────  main GND
```

- 3.3V TTL，禁止接 5V。
- 交叉接线；TX 对 RX。
- 两块板必须共地，否则链路不稳定。
- 默认 921600；若线长 >20cm 或干扰大，改成 460800（两块板同时改）。
- 可在 `idf.py menuconfig → TimeMapping 配置` 修改 UART 编号/引脚/波特率。

## 3. USB

### 输入板

- 使用原生 USB 口（USB-OTG），通过 OTG 转接头/拓展坞接键鼠。
- 必须给 Hub/键鼠提供 5V。开发板在 Host 模式下通常不输出 5V；请用 **带外部电源的 USB Hub** 或 USB Y 线。
- 推荐把键盘和鼠标接在同一个 **全速（FS）Hub** 上；IDF 5.4.1 对外部 Hub 后的低速设备支持有限，固件已开启 `CONFIG_USB_HOST_HUBS_SUPPORTED` 与 `CONFIG_USB_HOST_EXT_PORT_SUPPORT_LS`，但仍建议实测。
- 如果键鼠是无线 2.4GHz 接收器，确认它在 Host 上枚举为 boot keyboard/mouse。

### 主控板

- 原生 USB 口接手机；手机作为 USB Host 给板子供电并枚举 HID。
- 另一路 USB/UART 口接电脑用于日志/烧录（UART0，115200）。
- 打开 WiFi 后电流会上升；若手机供电不足，使用外部 5V，数据线只保留 D+/D-/GND（或使用带供电的 USB-C 分线器）。
- 主控板的 USB Serial/JTAG 与 OTG 共用 PHY；固件已关闭 USB Serial/JTAG 副控制台，日志走 UART0。

## 4. 供电建议

```
          +5V 外部电源
            │
     ┌──────┴──────┐
     │  main 板     │──原生USB──> 手机
     │  (WiFi)      │
     └──────┬──────┘
            │ GND
     ┌──────┴──────┐
     │ input 板     │──原生USB──> 带供电 Hub ──> 键鼠
     └─────────────┘
```

- 两块板共地；UART 只连 TX/RX/GND。
- 不要用手机给输入板供电再反向给主控板供电，容易倒灌。
- 若用同一 5V 电源，确保电流 ≥2A，并加保险丝/限流。

## 5. 引脚占用

| 功能 | 默认 | 备注 |
|---|---|---|
| 板间 UART TX | GPIO1 | 可改 |
| 板间 UART RX | GPIO2 | 可改 |
| 日志 UART0 | GPIO43/44 | 默认控制台 |
| 原生 USB D-/D+ | GPIO19/20 | 固定，不可改 |
| BOOT 键 | GPIO0 | 输入板：切换暂停；主控：切换暂停 |
| RGB LED | 未使用 | 可后续加 |

避免使用 GPIO0/3/45/46 作为 UART，除非明确知道 strapping 影响。

## 6. 外壳/天线

- 主控板 WiFi 天线远离金属外壳和 USB 线；不要用全金属封闭外壳。
- 两块板叠放时，UART 线尽量短，远离 USB 高速线和电源。
- 如果使用排针，注意 3.3V/5V 不要接反。
