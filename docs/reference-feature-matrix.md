> **重要更正（2026-11-04）**：后续确认 iOS 在开启「设置 → 辅助功能 → 缩放」后可以接收外接 HID 触摸屏的多点触控；参考产品 WebUI 也要求开启该开关。本文中“iOS 只能单指指针、不能触控”的旧结论已过时，以 [IOS.md](IOS.md) 为准。

# 时光映射（TimeMapping）参考功能矩阵与 MVP 建议

> 只读分析大鸟王座双 S3 单机版、BigBirdTouch PC 版、wzrz；只研究行为、schema、UX 与限制，不复制代码。标注“推断”的语义来自字段、UI 文案或固件字符串，未做逆向验证。

## 0. 结论

MVP 做 **Android + iOS 混合模式（触摸+鼠标+键盘，触摸需开启“缩放”）**；F8 切换指针/视角。参考实现的强项是组件化配置、按键录制/冲突检测、截图校准；弱项是键名承载语义、字段命名不一致、iOS 需独立 USB 身份。现有 `tm_profile_t` 已覆盖约八成，优先补三件事：**A/D 硬校验、触点优先级、掉线复位**。

## 1. 参考 schema：字段与语义

| 参考字段（实测/推断） | 语义 | 我们的对应 | 差距/阶段 |
|---|---|---|---|
| `rotation:90`、`uiReferenceWidth/Height:2400×1080` | 坐标归一化；半径以屏高为基准；90° 是横屏坐标空间 | `rotation`（默认 0）、[0,1] 坐标 | 缺 `refW/refH`，只影响预览/圆形校正；P2 |
| `keyMap`：键名→`{x,y,radius,repeatTapIntervalMs}`；可带 `#BAGMAP`、`#EXITVEHICLE`、`_1` | 一键一触点；背包=点击+切一次模式，上下车=点击+视角复位；重复间隔 100ms | `keys[]:{key,x,y,radius,mode,holdMs,repeatMs,priority}` | 主体已有；缺背包/上下车/按住显示鼠标；P2。**别学键名即 ID** |
| `movementWheel`：center/radius/walkRadius/四向键/修饰键/mode/trigger/speedScale/curveStrength/driftScale/landingTangentialScale/freeWheel* | 摇杆模拟；修饰键切静步/奔跑；自由轮盘在矩形内随机出现 | `wheel{center,radius,sprintRadius,up/down/left/right,sprint,sprintMode}` | 主体已有；曲线/漂移/自由轮盘 P2 |
| `viewArea`：center/width/height/viewStart/button/holdMouseKey/xSensitivity/ySensitivity/autoReleaseTimeMs/limitToViewArea；另有 `cursorSpawn{x,y}` | 区域内拖拽转视角；viewStart 为起手锚点；自动抬起；切鼠标/射击模式；cursorSpawn 为光标出现位置 | `view{center,w,h,sensX,sensY,releaseMs,activate,activateKey}` | 缺锚点/区域限制/按住显示鼠标/cursorSpawn；P2 |
| `mouseWheels` + `discardKeys` | 长按开轮盘拖动；鼠标模式下从光标滑向丢弃点；iOS 隐藏丢弃 | 无 | P2 `radials`/`dragOut`（仅 Android） |
| `rapidFire` + `recoil` | 连点 100/40ms、随机 15ms；压枪 15 档、20/100ms | `rapid`、`recoil`（简化） | 已有；随机化/档位/方向 P2 |
| `macros`：id/name/triggerKey/triggerMode/steps | click/slide/wait/key_down/key_up/loop/enter_shoot_mode/enter_mouse_mode；按下/松开/按住 | 无 | P3 |
| `touchProfiles` + `activeTouchProfile` + F6 | 手机面/HDMI 采集面两套触控映射；iOS 锁手机面 | 无 | P3；MVP 只手机面 |
| `antiCheat`：randomOffsetRange/.004、microMoveRange/.006、microMoveSpeed/.05、microMoveDelayMs/900、drift* | 微动/漂移拟人 | 无 | 不做，归入风险 |
| `targetDevice`/`touchLink`/`cursorOutputMode`/`maxConcurrentTouches`/`pollingRate` | 目标/链路/光标路径/触点上限/回报率 | `target`、`pollingHz`、`iosNativeCursor`；固定 USB | 已有 target/polling；链路/光标/触点数 P2；别照搬三套重叠光标字段 |

可用的参考默认值：500Hz、发送 2ms、视角灵敏度 0.5、自动抬起 50ms、LMB 半径 0.055、轮盘半径 0.083–0.324、背包切模式延迟 180ms [R1][R2][R3][R4]。

## 2. 我们的 schema 与默认值

| 字段 | 默认 | 说明 |
|---|---|---|
| `schema/name` | 1 / “FPS 默认” | 方案名 ≤31 字符 |
| `rotation` | 0 | 按实际方向校准 0/90/180/270；参考的 90 是它的横屏空间，别盲抄；预览与输出同一变换 |
| `wheel.center` | (0.18, 0.72) | 左手拇指区 |
| `wheel.radius/sprintRadius` | 0.075/0.145 | 行走环/加速环，按屏高归一化 |
| `wheel.up/down/left/right` | W/S/A/D | 轮盘独占四键 |
| `wheel.sprint/sprintMode` | LSHIFT/hold | FPS 默认按住 |
| `view.center/w/h` | (0.74, 0.44)/0.34/0.46 | 右侧拖拽区，避开开火 |
| `view.sensX/sensY` | 1.0/1.0 | 进游戏后再微调 |
| `view.releaseMs` | 90 | 静止自动抬起，防粘手 |
| `view.activate/activateKey` | always/RMB | 也可 button 模式 |
| `cursorSpawn`（P2） | (0.5, 0.5) | 仅光标/鼠标模式使用；MVP 无鼠标模式，暂不落盘 |
| `keys[]` 公共 | `mode:tap/hold`、`holdMs:45`、`repeatMs:0`、`priority` | 点击脉冲 45ms |
| 开火键 | LMB (0.91,0.80) r=.052 hold，priority 60 | 固定开火，禁止改键/重复绑定 |
| A/B/C/D 动作 | 示例物理键 B/C/E/Q，r≈.036–.040，tap，priority 20 | **A/D/W/S 禁用**；槽位用 `role`/`id` 表示，不用物理键名当 ID |
| 跳跃/副技能 | SPACE (0.82,0.90) r=.045 hold，priority 35；RMB (0.94,0.39) r=.045 hold，priority 25 | 与开火分开，避免抢触点 |
| `rapid`/`recoil` | off；90/35ms、V；.08、RMB | 先默认关，合规 |
| `pollingHz` | 500（250/500/1000） | USB 足够 |
| `TM_MAX_CONTACTS` | 10 | 低端机按 5 点实测 |
| `iosNativeCursor/iosSensitivity` | true/1.0 | 仅 iOS；UI 标“仅指针” |
| WiFi AP | `TimeMapping-XXXX`、ch6、密码 ≥8 | 改后重启 |

**优先级要显式分档**：引擎对绑定用 `20+priority`，轮盘固定 70、视角固定 60；当前默认 `20+i` 让 LMB 只有约 46，触点满时会被视角/轮盘挤掉。建议开火 60（→80）、跳跃 35（→55）、副技能 25（→45）、动作 20（→40）、功能 10（→30），保证“开火>轮盘>视角>跳跃>副技能>动作>功能”。另建议绑定加可选 `role`（fire/view/move/act_a…d），物理键仍用 `key`。

`radius` 目前只影响 UI 预览（HID 报文不带接触面积）；画正圆需按 `rx = r×refH/refW`，或存 `refW/refH`。参考里 `uiReferenceHeight || 2400` 与保存值 1080 不一致会造成 2.2 倍半径差，必须避免 [R2][R7]。

## 3. 板载 WebUI

| 屏幕 | 内容 | 手机要点 | 阶段 |
|---|---|---|---|
| 概览 | 目标切换、输入板/手机状态、暂停、复位、测试触点/鼠标、统计 | 颜色+文字双表达；单屏不横滚 | 已有 |
| 映射画布 | 选择/拖动、添加按键、WASD/FPS/按键/高级/JSON | 横屏；双指 1–4×缩放/平移；手柄≥24px、命中≥44px；`touch-action:none` | 已有主体，补缩放/冲突提示 |
| 方案 | 列表、新建、复制、重命名、删除、导入导出、激活 | 3 个（P2 10 个）；滑动+确认 | 已有 |
| 设置 | WiFi、设备信息、重启、iOS 帮助 | AP 二维码；改 WiFi/目标后提示重启 | 已有，补二维码 |
| 按键录制 | 全屏 overlay，按下即录，空白/Esc 取消 | 大字；冲突红字即时报 | 已有 overlay |
| 保存 | 未保存徽标、重载、保存并应用 | 单一主 CTA；失败留草稿 | 已有 |
| 诊断 | 五点触控、链路统计、日志 | 一屏完成 | P2 |

参考 WebUI 是 6MiB 资源分区、16 个 JS 模块的 PWA，带横屏门禁、捏合 1–4×、8px 手柄、ETag 与分步保存 [R7]。交互可学，**规模别学**：MVP 三文件（index/app.css/app.js）嵌入即可，目标 <100KB，无 CDN。手机端用 `inputmode="decimal"`、步进器/滑杆、底部抽屉、≥44px 按钮、无 hover；画布拖动禁止页面滚动；首启给“连接→目标→校准→轮盘/视角/开火→测试→保存”引导。保存前硬校验 A/D/W/S 冲突、同键重复、LMB 被非开火占用、范围越界；现在只有提示，引擎会**静默跳过**冲突绑定 [B2][B4]。

## 4. iOS vs Android

| 字段/模式 | 参考含义（推断） | 能力/限制 | 我们的决策 |
|---|---|---|---|
| `targetDevice` | android/iphone/ipad | 触点上限：iPhone 5、iPad 10/7、Android 10/6（USB/BLE）；iOS 锁手机面、隐藏丢弃；BigBirdTouch 固件分目标 | 保留 android/ios；iOS=原生光标 |
| `touchLink` | usb/ble | USB 最高 1000Hz；BLE 约 100Hz；iOS 切 BLE 需重配 | MVP 只 USB |
| `cursorOutputMode` | off/esp_usb_vendor/direct_udp/ble_relay（另有 serial/AOA relay 值） | Android 鼠标：USB HID、UDP（手机 App）、BLE 中继；两个旧布尔是其派生 | 不引入；P2 合并为 `cursorMode` |
| `androidUsbCursor` | 旧布尔=esp_usb_vendor | 相对指针，不是触摸；很多手游不响应 | 不做 |
| `iosNativeCursor` | HID 鼠标/键盘+系统指针 | 仅指针/点击，无多点、无拖视角；iPhone 开辅助触控，iPad 原生 | 已有；文案标“仅指针” |
| `iosGhostMode` | 0 固定/1 动态，“兼容模式” | 仅 iOS；提示用于和平精英视角异常；语义未公开 | 不复刻 |
| `ios_coredevice_hid` | Apple CoreDevice 触控 | 需 iOS 18+、开发者模式、Apple 驱动；参考 PC 版另带 `bbt_ios_sidecar.exe`；单机固件是否自实现未验证 | P3 预研，不承诺 |

**iOS 更新结论（后续实测信息）**：iOS 并非完全不能接收外接多点触控；但必须打开「设置 → 辅助功能 → 缩放」，系统才会正常接收外设模拟的屏幕多点触控。参考产品的 WebUI 也明确要求开启缩放，并按 iPhone 5 点 / iPad 10 点设置触点预算。iPhone 的鼠标指针另需“辅助触控”。因此 iOS 可以是“触屏映射 + 可选原生光标”，不是只有单指指针；早先“iOS 只能指针”的结论已过时。CoreDevice/DDI 仍是另一条 PC 侧路径。

## 5. MVP 与路线

P2 为第二阶段，P3 为后续预研；表中“✓”即 MVP。

| 能力 | MVP | P2 | P3 |
|---|---|---|---|
| 双板链路（16B/921600、心跳+CRC） | ✓ | | |
| WASD 轮盘（双环、hold 加速） | ✓ | | |
| A/B/C/D 动作（B/C/E/Q，禁 A/D/W/S） | ✓ | | |
| FPS 视角（右侧、90ms 自动抬起） | ✓ | | |
| WebUI（4 页+画布+录制+保存） | ✓ | | |
| 方案数 3（P2 10） | ✓ | | |
| Android USB 触控（10 点） | ✓ | | |
| 连点/压枪 | | ✓ | |
| 鼠标轮盘/丢弃/滑动 | | ✓ | |
| iOS 原生光标 | | ✓ | |
| BLE 链路（100Hz，非 FPS） | | ✓ | |
| 宏、iOS 触控、HDMI 面、OTA、P4 | | | ✓ |
| 拟人化/anti-cheat、AI/kmbox | 不做/排除 | | |

验收目标：1kHz 输入、500Hz 上报；5 触点稳定（10 点不崩）；3 方案保存/切换 <1s；WebUI <100KB；保存零静默冲突；掉线 300–500ms 内复位所有触点。双板角色/烧录对应关系见 [R10]；wzrz 的 8 字节帧/921600 是链路起点 [R8]。

## 6. 约束与坑

- **A/D 冲突（最高）**：轮盘占 W/A/S/D，引擎对同键绑定直接跳过 [B2]；页面只有提示。保存/应用必须硬拒绝，并给“改轮盘/停用轮盘/改动作键”三选。若坚持 A/B/C/D 物理键，只能改轮盘或加层；加层有延迟，MVP 不做。
- **触点预算**：每个按住控制占一槽；开火+视角+轮盘+两动作=5。Android 10 点够，低端机可能 5 点；`acquire_slot` 会按优先级驱逐，必须显式分档，松开/重按要释放旧槽。
- **坐标/宽高比**：x/y 与分辨率无关，但圆形半径在 20:9 与 16:9 上视觉变椭圆；`radius` 只影响预览/命中。补 `refW/refH` 或 `aspect`，按椭圆画，别用 2400 兜底 1080。
- **旋转只留一个来源**：参考同时有 profile、触控面、override 与 F7，容易双旋 [R4][R5]。我们只用 `profile.rotation`，预览与 `rotate_out` 同函数；每次改完重测四角。
- **iOS 边界**：iOS/Android 是两种形态；iOS 指针不支持丢弃键、鼠标模式、拖视角；BLE 切换后重配；别承诺一根线通吃。
- **看门狗**：主控目前只在 CMD 时复位，无心跳超时；输入板掉线会留“按住”触点。建议 300–500ms 无心跳即 `tm_engine_reset`+`release_all`，UI 显示离线。
- **配置一致性**：body/单方案上限 16KB；导入校验 schema/范围/键名；保存用临时文件+rename；方案名是文件名，限字符与长度。
- **WebUI 规模**：别复刻 6MiB PWA/16 模块/分步保存；横屏、无 hover、软键盘遮挡、iOS 全屏限制都要真机验证；截图校准提示宽高比，不拉伸。

## 7. 不支持 / 风险

- **iOS 触屏需要“缩放”辅助功能**：开启后可通过标准 HID 触摸屏做多点触控；不开启时触点不生效。该行为依赖 iOS 版本/机型，需实测。CoreDevice/DDI 是另一条 PC 侧路径。
- **Android USB 鼠标不是触摸**：相对指针，很多游戏不响应；AOA/UDP 光标依赖机型、系统、手机 App；网络发送仅 2.4GHz，干扰大。
- **BLE 100Hz 不适合 FPS**；USB 优先。
- **连点/压枪/拟人化有 ToS/封号风险**：默认关、显著提示；不把“防检测/随机身份/AI/kmbox”当功能。
- **参考的未公开语义**（`iosGhostMode` 固定/动态、`curveStrength`/`driftScale` 算法、`walkRadius` 含义）只能当线索，需实测后再定我们自己的算法。
- **固件分目标**：BigBirdTouch 的 S3/P4 固件资产均分 Android/iOS 镜像 [R9]；当前时光映射已用同一固件提供 Android/iOS 触屏目标，但 iOS 需按机型实测，不能把“未验证”当承诺。

## 参考文件

| 编号 | 路径 | 用途 |
|---|---|---|
| R1 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\config\profiles\config.json` | 基础字段/默认值 |
| R2 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\config\profiles\吃鸡类-手机-默认.json` | keyMap/轮盘/视角/连点/压枪 |
| R3 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\config\profiles\战术竞技类-手机-默认.json` | 第二套方案对照 |
| R4 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\config\profiles\搜打撤类-手机-默认.json` | 丢弃键/自由轮盘/鼠标轮盘 |
| R5 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\config\sender.json` | target/link/cursor/回报率/触控面 |
| R6 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\data\app.so` | iOS/触控上限/设备引导文案 |
| R7 | `D:\ccccccccccccccccc\【单机版】大鸟王座_V3.6.8\firmware\firmware_dual_s3_main.bin` | 内嵌 WebUI、REST API、默认配置/校验串 |
| R8 | `D:\ccccccccccccccccc\wzrz\sendinputxf\README.md`、`D:\ccccccccccccccccc\wzrz\sendinputxf\firmware\main.c` | 双板 UART/921600/8 字节帧 |
| R9 | `D:\ccccccccccccccccc\BigBirdTouch-3.6.8-windows-x64\data\flutter_assets\assets\firmware\manifest.json` | Android/iOS 固件分版 |
| R10 | `D:\ccccccccccccccccc\【单机版】大鸟王座_V3.6.8\README.md` | 主控/输入板烧录角色 |

本仓库基线：`D:\ccccccccccccccccc\TimeMapping\components\tm_core\include\tm_core.h`（B1）、`...\components\tm_engine\tm_engine.c`（B2）、`...\components\tm_engine\tm_profile_json.c`（B3）、`...\components\tm_web\www\index.html`（B4）。
