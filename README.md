# 时光映射 TimeMapping

**版本：0.0.1bate**

双 ESP32-S3 键鼠映射方案：**input 板**接键盘/鼠标，**main 板**通过原生 USB 接 Android 手机或 iPhone/iPad；两块板用 UART 连接。main 板自带 WiFi 热点和板载 WebUI，可在手机上可视化调整映射、上传画布截图、保存方案。

本项目是在工作区内参考大鸟王座、wzrz 等产品的**功能形态与交互**后独立实现的源码，不复用其固件、客户端代码或私有协议。

---

## 功能

- **双板链路**：16 字节定长帧、CRC16、序号、心跳、断线检测，921600 8N1。
- **输入板 USB Host**：标准 boot 协议 USB 键盘/鼠标，支持 Hub。
- **手机输出**：TinyUSB 复合 HID；Android 为 10 点触摸 + 鼠标 + 键盘。
- **iOS 混合模式**：触摸屏（iPhone 5 点 / iPad 10 点）+ 鼠标 + 键盘；同一 USB 身份下按 **F8** 或 WebUI“鼠标模式”切换指针/视角。
- **WASD 轮盘**：W/A/S/D 按住产生轮盘触点，支持 Shift 加速。
- **FPS 视角**：鼠标相对位移驱动视角区触点；到边界夹住，不抬指、不回中。
- **按键映射**：A/B/C/D 及任意键，可配置坐标、点按/按住、脉冲时长、重复间隔、优先级。
- **WebUI**：概览、可视化映射编辑器、方案库、WiFi/设备设置、画布宽高/背景截图、点选添键、REST API。
- **安全兜底**：输入板掉线超过 600ms，主控自动释放所有触点，避免粘键。
- **未映射键不透传**：映射模式下只有轮盘、视角和已添加按键进入触摸。

---

## 硬件

| 部件 | 说明 |
|---|---|
| main 板 | ESP32-S3-DevKitC-1，16 MiB Flash（本批为 XMC 兼容片） |
| input 板 | ESP32-S3-DevKitC-1，接键盘/鼠标 |
| 手机 | Android 或 iPhone/iPad，原生 USB 数据线 |
| 连接 | input GPIO1(TX) → main GPIO2(RX)；input GPIO2(RX) ← main GPIO1(TX)；GND 共地 |

默认引脚：

```text
LINK_TX_GPIO = 1
LINK_RX_GPIO = 2
LINK_BAUD    = 921600
```

USB：

- input 板原生 USB 口接键盘/鼠标（需要 OTG 转接/Hub）。
- main 板原生 USB 口接手机。
- 两块板的 UART 调试口分别接 PC 的 COM 口，便于看日志/测试。

> 本批 16 MiB XMC Flash 过不了 ESP-IDF 5.4.1 的严格 XMC 启动检查，**构建必须加 `-XmcFix`**。8 MiB 板不要使用本仓库的 16 MiB 镜像。

---

## 构建

环境：ESP-IDF 5.4.1、ESP32-S3、Windows PowerShell。

```powershell
Set-Location D:\ccccccccccccccccc\TimeMapping

# main 板
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\tools\build_windows.ps1 -Role main -Fresh -XmcFix

# input 板
powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File .\tools\build_windows.ps1 -Role input -Fresh -XmcFix
```

产物：

```text
build-main/TimeMapping.bin
build-input/TimeMapping.bin
dist/TimeMapping-main-factory.bin
dist/TimeMapping-input-factory.bin
```

`-XmcFix` 会调用 `tools/patch_bootloader_xmc.py`，按 ELF 符号修补 bootloader，跳过严格 XMC 启动检查并把 chip_size 设为 16 MiB。

### 烧录

```powershell
# main（0x0 整片工厂镜像）
python -m esptool --chip esp32s3 --port COM3 --baud 460800 `
  write_flash 0x0 .\dist\TimeMapping-main-factory.bin

# input
python -m esptool --chip esp32s3 --port COM4 --baud 460800 `
  write_flash 0x0 .\dist\TimeMapping-input-factory.bin
```

> 不要在这批 XMC 板上用普通 `idf.py flash` 覆盖 bootloader；会触发 XMC 启动失败/只识别 2 MiB。

---

## 使用

1. main 板上电，手机搜索 WiFi：

   ```text
   SSID:     TimeMapping-XXXX
   密码:     shiguang123
   地址:     http://192.168.4.1/
   ```

2. 在 WebUI“映射”页选择目标：
   - **Android**：触摸 10 点 + 鼠标 + 键盘；
   - **iOS**：触摸 + 鼠标 + 键盘混合身份。

3. 选择/编辑方案：
   - **FPS 默认**：WASD 轮盘 + FPS 视角 + 按键；
   - **ABCD 动作**：方向键轮盘 + A/B/C/D 四个点按触点（注意：这个方案不是 WASD 轮盘）。

4. 保存并应用。切换目标或 iPhone/iPad 触点数后需要重启主控，USB 描述符才会切换。

5. F8 或概览“鼠标模式”切换指针/视角：
   - **视角**：鼠标位移 → 视角区触点拖动；
   - **指针**：鼠标位移 → 系统光标，点击/滚轮直通。

### iOS 设置

- **触摸**：设置 → 辅助功能 → **缩放** 打开；画面放大时三指双击恢复。
- **iPhone 指针**：设置 → 辅助功能 → 触控 → **辅助触控** → 设备，连接 USB 鼠标。
- **iPad**：原生支持指针；建议关闭四指/五指多任务手势。
- iOS 混合身份下，F8 只切引擎输出，不需要重启；修改 iPhone/iPad 触点数才需要重启。

### WebUI 画布

- 右侧填写手机实际宽/高，画布比例自动变化；
- 可上传游戏截图作为本地背景，仅用于对位，不写入固件；
- 点击画布空白处，右侧出现“添加按键”，选择具体键后添加；
- 未映射键不会透传到手机。

---

## PC 串口键鼠测试

没有 OTG Hub 时，可用 PC 通过 input 板 UART0 模拟键鼠：

```powershell
Set-Location D:\ccccccccccccccccc\TimeMapping
python .\tools\pc_serial_hid_test.py --port COM4
```

- 默认 **250 Hz** 轮询键盘/鼠标，鼠标报文最多 250 包/秒，明显比旧的 60 Hz 顺滑；
- 需要调参时：
  ```powershell
  python .\tools\pc_serial_hid_test.py --port COM4 --poll-hz 500 --mouse-hz 250
  ```
- `--verbose` 打印键位变化，`--board-log` 同时打印输入板串口日志；
- F9 释放全部键，F12 退出；
- 该模式绕过 input 板 USB Host，只验证 UART/链路/main/手机。

> 这是无 Hub 时的测试通道，受 PC 定时器、115200 UART 和 Windows 鼠标采样限制。**实际用 OTG Hub 把 USB 鼠标直接接 input 板会更顺滑**：input 板 USB Host 直接按鼠标报告率采样，不经过 PC 和 115200 串口。

---

## 目录

```text
main/                     # main/input 两个 app_main
components/
  tm_core/                # 类型、键名、CRC、默认方案
  tm_link/                # UART 16 字节协议
  tm_engine/              # 映射引擎 + profile JSON
  tm_store/               # SPIFFS 配置/方案存储
  tm_usbdev/              # TinyUSB HID（Android/iOS 身份）
  tm_usbhost/             # input 板 USB Host HID
  tm_web/                 # WiFi AP + HTTP + 内嵌 WebUI
docs/                     # 硬件、协议、iOS、测试、参考分析
tools/                    # 构建、XMC 补丁、Web 预览、串口测试
tests/                    # Python 协议/模型测试
partitions.csv            # 16 MiB 分区表
partitions-8mb.csv        # 8 MiB 备用分区表
```

---

## 已知限制

- **iOS 触摸依赖“缩放”辅助功能**，不同 iOS 版本/机型需实测；不是 Apple 公开的标准 HID API。
- **iOS 混合身份**下鼠标/触摸同时枚举；若某些 iOS 版本表现异常，需要在固件中切换为独立触摸/指针 USB 身份。
- **输入板只支持 boot subclass 键盘/鼠标**；NKRO、自定义 report descriptor、部分游戏鼠标需后续扩展。
- **6KRO 键盘**；最多 6 个非修饰键。
- **没有 OTA 页面**；分区已预留双 OTA 槽。
- **没有宏编辑器 / BLE HID Host / PC 客户端**。
- 本批 XMC 16 MiB Flash 必须使用 `-XmcFix`；8 MiB 板不兼容。

---

## 版本

**0.0.1bate** — 首个可用的双 ESP32-S3 键鼠映射版本：

- Android/iOS 复合 HID；
- WASD 轮盘、FPS 视角、按键映射；
- WebUI 方案/画布/截图/添键；
- iOS 触摸释放、Contact ID 固定、视角保持按住等修复；
- 保存/激活走 `/api/profile`，避免中文方案名 404。
