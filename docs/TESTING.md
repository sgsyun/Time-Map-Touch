# 测试与验收

## 1. 已完成的自动化检查

```bash
cd TimeMapping
python tests/test_protocol_hid.py
node --check components/tm_web/www/app.js
python tools/web_preview.py --port 8765
```

覆盖：

- 16 字节帧编码/解码、CRC、随机噪声恢复、拆包读取；
- 触摸/鼠标/键盘报告长度和端点上界；
- 默认 profile 的坐标/半径/优先级；
- WebUI 资源引用、无外链、画布 touch-action。

## 2. 编译验收

```powershell
.\tools\build_windows.ps1 -Role main -Fresh -XmcFix
.\tools\build_windows.ps1 -Role input -Fresh -XmcFix
```
> 本批 16 MiB 板子的 XMC 兼容 Flash 的 JEDEC ID 不被 ESP-IDF 5.4 的严格 XMC 启动流程识别，直接烧官方 bootloader 可能启动失败或只认 2 MiB。`-XmcFix` 会按符号给 bootloader 打补丁（跳过严格 XMC 检查并把 chip_size 设为 16 MiB），再重新生成带校验的 `bootloader.bin`。普通 16 MiB 板也可以带这个参数；8 MiB 板不要用。


本工作区已在 ESP-IDF 5.4.1 + xtensa-esp-elf 14.2.0 上完成两套构建（2026-11-05）：

| 角色 | 产物 | 大小 | 分区余量 |
|---|---|---:|---:|
| main | `build-main/TimeMapping.bin` | 992,976 B（0xF26D0） | 77% |
| input | `build-input/TimeMapping.bin` | 329,696 B（0x507E0） | 93% |

- 无 `-Werror` 失败、无编译警告；
- `CONFIG_TINYUSB_HID_COUNT=3`、`CONFIG_USB_HOST_HUBS_SUPPORTED=y`、`CONFIG_USB_HOST_EXT_PORT_SUPPORT_LS=y` 均已生效；
- 已生成并校验 `dist/TimeMapping-main-factory.bin`、`dist/TimeMapping-input-factory.bin`（16 MiB，应用区偏移 0x200000 与应用 bin 逐字节一致）。

## 3. 上板验收（按顺序）

### 3.1 单板上电

1. 只给主控板上电，UART0 日志应出现 `=== 时光映射 ... main ===`。
2. 日志应出现 `USB composite HID ready`、`softAP 'TimeMapping-XXXX' ready`。
3. 手机连主控原生 USB，系统应出现键盘/鼠标设备；日志出现 `USB mounted`。
4. 电脑/手机连接 WiFi，打开 `http://192.168.4.1/`，概览应显示“手机已连接”。

### 3.2 输入板

1. 只给输入板上电，接键鼠，日志应出现 `USB HID host ready` 和 `HID keyboard/mouse connected`。
2. 按键盘，主控概览的 RX 帧数应增长；输入板在线变绿。
3. 若键鼠不识别：
   - 换带供电 Hub；
   - 直连一个设备测试；
   - 确认设备是 boot 协议（普通有线/2.4G 键鼠通常可以）；
   - 检查 `CONFIG_USB_HOST_HUBS_SUPPORTED`。

### 3.3 链路

1. 按第 2 节接好 GPIO1/2/GND。
2. 主控概览应显示输入板在线，CRC 错误保持 0。
3. 拔掉输入板，1.5s 内应显示离线；主控应在 600ms 内释放所有触点（可看活动触点数归零）。
4. 重新插上，应自动恢复，无需重启。

### 3.4 Android 触摸

1. 手机接主控，WebUI 目标选 Android。
2. 概览点“测试中心触点”，手机屏幕中心应出现一次短触摸。
3. 进游戏/画图 App，按 W/A/S/D，观察轮盘触点；按 B/C/E/Q 观察动作触点。
4. 移动鼠标，观察视角区触点；如果视角不动，调整视角区位置/灵敏度/激活方式。
5. 触点位置偏移时：
   - 确认游戏横屏；
   - 调整 `rotation`；
   - 重新拖动坐标；
   - 确认手机分辨率/游戏 UI 没有改布局。

### 3.5 iOS 混合模式

1. iPhone/iPad：**设置 → 辅助功能 → 缩放 → 打开**（画面放大时三指双击恢复）。
2. iPad：关闭“设置 → 多任务与手势”中的四指/五指 App 切换和高效手势。
3. WebUI 目标选 iOS，iOS 设备选 iPhone（5 点）或 iPad（10 点），保存。
4. **重启开发板**（WebUI 会提示 rebootRequired），让 USB 身份/描述符生效。
5. 概览点“测试中心触点”，iOS 屏幕中心应出现一次短触摸；进游戏测 WASD/ABCD/视角区。
6. iPhone 指针：设置 → 辅助功能 → 触控 → 辅助触控 → 设备，连接 USB 鼠标。
7. 按 **F8** 或概览“鼠标模式”切换指针/视角：指针模式移动系统光标，视角模式鼠标转视角触点。
8. 若触点不生效：关闭再打开“缩放”，重新插拔 USB；不同 iOS 版本/游戏需实测。

### 3.6 无 Hub：COM4 串口测试

1. 输入板烧录带串口测试模式的固件，关闭占用 COM4 的串口工具。
2. PC 运行 `python tools\pc_serial_hid_test.py --port COM4`。
3. 全局捕获键盘/鼠标；WASD、视角、左右键应通过输入板链路到达主控。
4. F12 退出；该模式绕过 USB Host，只验证 UART/主控/手机链。

### 3.7 指针/视角切换（Android / iOS）

1. 目标选 Android 或 iOS，进入桌面/游戏。
2. 按键盘 **F8**，或 WebUI 概览点“鼠标模式”。
3. 指针模式：鼠标移动手机系统光标，滚轮滚动，鼠标按键点击；WASD/按键仍走触摸。
4. 再按 F8 回到视角模式：鼠标移动转成视角区触点，不发送 USB 鼠标位移。
5. iOS 指针模式还需要辅助触控（iPhone）或原生指针（iPad）；F8 只切引擎输出，不需重启。

### 3.8 WebUI 画布/添键

1. 进入映射，右侧“画布宽/高”填手机实际分辨率，比例会自动变化；宽>高为横屏，宽<高为竖屏。
2. “背景截图”上传游戏截图（仅本地保存，不会写入固件）；用于对位，不作为输出。
3. 点击画布空白处，右侧出现“添加按键”，选择具体键后点“添加到此位置”；不再按顺序自动选键。
4. 未映射键现在不会透传到手机；只有轮盘/视角/已添加按键会进入触摸映射。
5. A/D 被轮盘占用时不会作为键盘字符发出，这是预期。

### 3.9 WebUI

- 拖动轮盘中心/半径、视角框、按键点；
- 添加/删除按键，捕获键位；
- 修改灵敏度/释放时间/轮询率，保存后观察 tick 速率；
- 新建/复制/激活/删除方案；
- 导出 JSON，再导入；
- 修改 WiFi SSID/密码，重启后确认新热点；
- 刷新页面，配置应保留。

## 4. 性能验收

| 指标 | 目标 |
|---|---|
| 链路 | 921600，CRC 错误 0，500–1000Hz 输入 |
| 引擎 tick | 500Hz 默认，1000Hz 可选 |
| 触点 | 5 点稳定；10 点不崩；iOS 混合触摸需先开“缩放” |
| WebUI 首屏 | <1s（局域网） |
| 方案保存 | <500ms |
| 断链释放 | <1.5s |
| 主控空闲内存 | >80KB |

## 5. 故障注入

- 拔掉键鼠：输入板应记录 HID disconnect，不崩溃。
- 拔掉 UART：主控 600ms 释放触点；WebUI 显示离线；恢复后重新上线。
- 手机拔掉：USB unmounted；重新插入后应重新枚举。
- WebUI 连续刷新状态 10 分钟：无内存泄漏（看 freeHeap 趋势）。
- 方案 JSON 注入非法字段：API 返回 400，不应崩溃。
- 快速按 A/D/W/S + 鼠标 + 动作键：触点不超过 10，不出现永久按住。

## 6. 已知待实测项

- iPhone 对第三方 USB HID 鼠标的识别版本差异；
- Android 各厂商对 10 点触摸描述符的接受度（低端机可能 5 点）；
- IDF 5.4.1 外部 Hub 后低速键鼠的兼容性；
- 手机供电能力与 WiFi 峰值电流；
- 6KRO 是否足够目标游戏（不足则后续 NKRO）。
