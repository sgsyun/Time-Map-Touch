# ESP32-S3 / IDF 5.4.1 USB 双角色集成审查笔记

范围：输入板 USB Host（`usb_host` + `usb_host_hid`）与主板 USB Device（`esp_tinyusb` 三 HID 复合）。依据 IDF 5.4.1 源码/示例、组件 1.7.6 与 1.2.1 头文件及官方文档；未上板处标 **[待验证]**。

## 1. 版本与组件依赖

| 角色 | 组件 | 建议版本 | 关键约束 |
|---|---|---|---|
| Device | `espressif/esp_tinyusb` | **1.7.6（精确锁定）** | IDF ≥5.0；依赖 `espressif/tinyusb` ≥0.14.2（public） |
| Host | `espressif/usb_host_hid` | **1.2.1** | IDF ≥5.0；IDF <6.0 用内置 `usb` 组件，IDF ≥6.0 才拉 `espressif/usb` |

1.7.6 仍属 1.x，`tinyusb_config_t` 仍是纯描述符配置；2.0.0 起改为运行时 `phy/task/descriptors` 配置并增加 device event callback，外部 PHY 不再自动初始化；3.0.0 要求 IDF ≥5.3、内置 TinyUSB 0.21、移除 DCD Slave 模式，并禁止应用再定义 `tud_suspend_cb()/tud_resume_cb()`。**不要照抄 2.x/3.x 示例到 1.7.6。**

`usb_host_hid` 1.1.0 增加挂起/恢复与 2048 字节报告描述符上限；1.2.0 增加 remote wakeup/ESP32-S31；1.2.1 修复断开清理链。1.0.1 与 1.2.1 的 `hid_host_driver_config_t`/`hid_host_dev_params_t` 字段相同，旧示例通常可直接编译；差异集中在 1.1/1.2 新增能力与 1.2.1 修复。1.2.1 发布日期晚于 IDF 5.4.1，虽 manifest 声明 IDF ≥5.0，仍建议先在空工程编译验证 **[待验证]**。IDF 5.4.1 未定义 `USB_HOST_LIB_EVENT_FLAGS_AUTO_SUSPEND` 与 `REMOTE_WAKE_HAL_SUPPORTED`，因此 1.2.1 的 `HID_HOST_INTERFACE_EVENT_SUSPENDED/RESUMED`、`hid_host_enable_remote_wakeup()` 在 5.4.1 上会被宏裁掉，**不要依赖**。

`main/idf_component.yml`（两个工程各自独立）：

```yaml
# device/main/idf_component.yml
dependencies:
  idf: ">=5.4"
  espressif/esp_tinyusb: "1.7.6"
```

```yaml
# host/main/idf_component.yml
dependencies:
  idf: ">=5.4"
  espressif/usb_host_hid: "1.2.1"
```

CMake：

```cmake
# device/main/CMakeLists.txt
idf_component_register(SRCS "main.c" "usb_desc.c" INCLUDE_DIRS "." REQUIRES esp_tinyusb)
```

```cmake
# host/main/CMakeLists.txt
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES usb_host_hid)
```

`esp_tinyusb` 内部 `PRIV_REQUIRES usb`、`REQUIRES fatfs vfs`；`tinyusb` 作为 public 依赖传递头文件。`usb_host_hid` 在 IDF<6 时 `REQUIRES usb`，所以 `usb/usb_host.h` 可用；**5.4.1 不要再手动加 `espressif/usb`**。1.7.6 只约束 `tinyusb >=0.14.2`，当前可能解析到 0.21.x；0.18 的 HID digitizer 枚举不完整，下面触摸描述符特意用数字 Usage，以兼容 0.18–0.21。若锁 `espressif/tinyusb: "0.18.0~1"`，仍需全量重建验证 **[待验证]**。

## 2. esp_tinyusb 1.7.6 的配置与描述符

`tinyusb_config_t` 精确字段（S3 为 Full-Speed，`TUD_OPT_HIGH_SPEED=0`）：

```c
typedef struct {
    const tusb_desc_device_t *device_descriptor; // NULL 用 Kconfig 默认
    const char **string_descriptor;              // 索引 0 必须是 LANGID
    int string_descriptor_count;                 // 必须显式给，最大 8
    bool external_phy;                           // S3 内部 PHY 填 false
    const uint8_t *configuration_descriptor;     // 完整 FS 配置描述符
    bool self_powered;                           // 总线供电填 false
    int vbus_monitor_io;                         // 非自供电填 -1
} tinyusb_config_t;
```

S3 只有 `configuration_descriptor`；不要写 `fs_configuration_descriptor`/`hs_configuration_descriptor`/`qualifier_descriptor`，它们在 `TUD_OPT_HIGH_SPEED=0` 时不存在，会编译失败。`esp_tinyusb` **只保存指针，不复制**描述符，数组必须是 `const`（仅本文件使用可加 `static`；需跨文件引用时不要加 `static`）且建议 `__attribute__((aligned(4)))`；字符串数组同样要永久有效。

`string_descriptor_count` 若为 0，1.7.6 会按 8 复制指针，短数组会越界；必须给真实数量。字符串只支持 ASCII→UTF-16，单串最多 31 字符。`device_descriptor` 建议自定义：`bLength=18`、`bDescriptorType=1`、`bcdUSB=0x0200`、`bDeviceClass/SubClass/Protocol=0`、`bMaxPacketSize0=64`、`bNumConfigurations=1`，`iManufacturer/iProduct/iSerialNumber` 必须在字符串数量范围内。HID 复合**不需要 IAD**，不要照抄 CDC 的 IAD。

`CONFIG_TINYUSB_HID_COUNT` **必须设为 3**：它直接映射 `CFG_TUD_HID`，范围 0–4。若为 0，`tud_hid_*` 与 HID 类驱动不编译/不绑定；若小于 3，第三个接口不会被 HID 驱动接管。设置方式：

```ini
# sdkconfig.defaults（仅首次生成 sdkconfig 时生效；已有 sdkconfig 用 menuconfig）
CONFIG_TINYUSB_HID_COUNT=3
```

路径：`Component config → TinyUSB Stack → Human Interface Device Class (HID) → TinyUSB HID interfaces count`。另注意：当 `CFG_TUD_HID>0` 且 `configuration_descriptor==NULL` 时，1.7.6 会直接返回 `ESP_ERR_INVALID_ARG`（HID 没有默认复合配置），所以必须提供完整配置描述符。

任务配置在 Kconfig，不在 `tinyusb_config_t`：`CONFIG_TINYUSB_TASK_PRIORITY`（默认 5）、`CONFIG_TINYUSB_TASK_STACK_SIZE`（默认 4096）、`CONFIG_TINYUSB_TASK_AFFINITY`（默认 CPU1）。若设 `CONFIG_TINYUSB_NO_DEFAULT_TASK=y`，需自行循环 `tud_task()`（`tinyusb_driver_install()` 仍会调用 `tusb_init()`）。

## 3. 三接口 HID 回调与坑

TinyUSB 侧签名（`class/hid/hid_device.h`）：

```c
uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance);
bool tud_hid_n_ready(uint8_t instance);
bool tud_hid_n_report(uint8_t instance, uint8_t report_id, void const *report, uint16_t len);
bool tud_hid_n_keyboard_report(uint8_t instance, uint8_t report_id, uint8_t modifier, const uint8_t keycode[6]);
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type,
                           uint8_t const *buffer, uint16_t bufsize);
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type,
                               uint8_t *buffer, uint16_t reqlen);
void tud_mount_cb(void);
void tud_umount_cb(void);
```

建议布局（3 个 HID 接口，各 1 个 IN 端点）：

| itf | 用途 | subclass/proto | EP | EP size | bInterval |
|---|---|---|---|---|---|
| 0 | 绝对多点触摸 | 0 / 0 | 0x81 | 16 | 1 |
| 1 | 相对鼠标（boot） | 1 / 2 | 0x82 | 8 | 1 |
| 2 | boot 键盘 | 1 / 1 | 0x83 | 8 | 8 |

`TUD_HID_DESC_LEN=25`，`TUD_CONFIG_DESC_LEN=9`，总长 `84`（`9+3*25`）。配置描述符 `bNumInterfaces=3`、`bConfigurationValue=1`、`bmAttributes` 用总线供电 `0x80`、`bMaxPower=50`（即 100 mA；`TUD_CONFIG_DESCRIPTOR` 参数单位是 mA，内部除以 2）。手机供电有限，先申请 100 mA；需要更大电流再改 250（500 mA）。FS 下 `bInterval` 单位是 1 ms 帧。

关键坑：

- **instance 不是 bInterfaceNumber**：`hidd_open()` 按枚举顺序分配 0/1/2，只有接口号连续为 0/1/2 时才与接口号一致；不要用接口号硬算。
- `tud_hid_descriptor_report_cb(instance)` 必须对每个 instance 返回**非 NULL**且长度与 HID 描述符里的 `wDescriptorLength` 完全一致；返回 NULL 会让 GET_DESCRIPTOR STALL。
- 报告 ID：boot 键盘/鼠标必须用 **report_id=0**（boot 协议没有报告 ID）；触摸用 1。`tud_hid_n_report()` 会在 `report_id!=0` 时自动把 ID 加到首字节，**传入的 buffer 不能再包含 ID**，否则整体错位。
- `tud_hid_n_ready()` 当前实现直接索引 `_hidd_itf[instance]`，没有越界检查；发送前保证 `instance < 3`，并先判断 ready，失败则丢帧/保留最新值，不要阻塞 TinyUSB 任务。
- 键盘 LED 输出用控制传输即可，不需要 OUT 端点；`TUD_HID_DESCRIPTOR` 是单 IN 端点模板。`tud_hid_set_report_cb` 里处理 `HID_REPORT_TYPE_OUTPUT` 的 LED 字节。
- 端点上限：S3 文档为 **6 个端点（5 个 IN/OUT + 1 个 IN）**。三路 HID 各 1 IN 占 3 个，安全；若三路都加 OUT，会超过 5 个 IN/OUT 的上限，**不要三路 IN+OUT**。
- 配置描述符 `wTotalLength` 必须精确等于数组字节数，末尾不能有 padding；`bNumInterfaces`、每个 HID 的 `wDescriptorLength`、端点地址/大小/间隔都要自洽。`bMaxPower` 单位是 2 mA。
- 字符串：索引 0 是 `{0x09,0x04}`，数量最多 8（含 LANGID）；`iProduct` 等索引越界会让枚举异常。
- `tud_mount_cb` 在 SET_CONFIGURATION 后触发，`tud_umount_cb` 在断开/复位时触发；回调里不要卸载驱动。1.7.6 可定义 `tud_suspend_cb(bool)/tud_resume_cb(void)`，3.0 起禁止。

## 4. usb_host_hid 1.2.1 精确用法

```c
typedef struct {
    uint8_t addr;        // USB 地址
    uint8_t iface_num;   // HID 接口号
    uint8_t sub_class;   // HID_SUBCLASS_BOOT_INTERFACE=1
    uint8_t proto;       // HID_PROTOCOL_KEYBOARD=1 / MOUSE=2
} hid_host_dev_params_t;

typedef struct {
    bool create_background_task;
    size_t task_priority;
    size_t stack_size;
    BaseType_t core_id;
    hid_host_driver_event_cb_t callback;
    void *callback_arg;
} hid_host_driver_config_t;

typedef struct {
    hid_host_interface_event_cb_t callback;
    void *callback_arg;
} hid_host_device_config_t;
```

流程：`usb_host_install()` → `hid_host_install()` → 收到 `HID_HOST_DRIVER_EVENT_CONNECTED` → `hid_host_device_get_params()` → `hid_host_device_open()` → 对 boot 接口 `hid_class_request_set_protocol(h, HID_REPORT_PROTOCOL_BOOT)` → 键盘再 `hid_class_request_set_idle(h, 0, 0)` → `hid_host_device_start()`。之后在 `HID_HOST_INTERFACE_EVENT_INPUT_REPORT` 中调用 `hid_host_device_get_raw_input_report_data(h, buf, 64, &len)`；该函数只在事件回调内取“最新报告”。断开时 `hid_host_device_close(h)`，且只 close 一次。

`create_background_task=true` 只创建 HID 客户端任务；**USB Host Library 的库事件仍需另一个任务**调用 `usb_host_lib_handle_events(portMAX_DELAY,&flags)`。若设 `false`，应用还必须周期性调用 `hid_host_handle_events(timeout_ticks)`；不要在同一个任务里同时阻塞这两个 handler。`NO_CLIENTS` 时调用 `usb_host_device_free_all()`，等 `ALL_FREE` 后再 `usb_host_uninstall()`；顺序必须是 `hid_host_uninstall()` → `usb_host_uninstall()`。

要点/坑：

- 复合键盘+鼠标会按**接口**各报一次 CONNECTED，得到两个 handle；同一 `addr`、不同 `iface_num`，必须分别 open/start。
- `SET_PROTOCOL` 仅对 `sub_class==HID_SUBCLASS_BOOT_INTERFACE` 调用；`SET_IDLE` 可能被设备 STALL，**不要 `ESP_ERROR_CHECK` 直接崩**，记录后继续。
- 报告用 `hid_keyboard_input_report_boot_t`/`hid_mouse_input_report_boot_t` 解析；键盘 8 字节，鼠标 boot 3 字节。回调里不要阻塞，拷贝到队列交给应用任务。
- `CONFIG_USB_HOST_HUBS_SUPPORTED=y` 才能用外部 Hub（默认 n）；`CONFIG_USB_HOST_HUB_MULTI_LEVEL` 可选。S3 只有 **8 个 host channel**，Hub+键鼠一般够用，但多设备要核算。
- **IDF 5.4.1 的外部 Hub 只支持与上游同速的设备**：FS Hub 后面的 LS 键鼠默认不工作；`CONFIG_USB_HOST_EXT_PORT_SUPPORT_LS` 仍是 experimental。大量 boot 键鼠是 LS，务必先实测；不行就直连或换 FS 键鼠 **[待验证]**。
- 若 root port 需要软件控电，`usb_host_config_t.root_port_unpowered=true` 后必须调用 `usb_host_lib_set_root_port_power(true)`。

## 5. ESP32-S3 硬件约束

- 原生 USB：D- = GPIO19，D+ = GPIO20，固定不可改；内部 PHY，`external_phy=false`。
- S3 只有一套 USB PHY，**USB-OTG 与 USB Serial/JTAG 共用 GPIO19/20，不能同时工作**。Device 角色用 OTG 时，USB Serial/JTAG 控制台会消失；调试请用 UART0（GPIO43/44）或仅在烧录时用 Serial/JTAG。`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG` 与 OTG 不能共存。
- Host 角色必须给 VBUS 供 5V：用带外部电源的 Hub 或 5V 升压/限流开关；S3 的 3.3V 不能给 Hub/键鼠供电，数据线仍是 3.3V FS，共地。不要向 S3 的 5V 引脚倒灌。
- Device 角色由手机供 5V；若主板同时有外部电源，`self_powered=true` 时必须做 VBUS 检测（分压/比较器）并设 `vbus_monitor_io`，否则不要置 self-powered。
- 端点：3 个 HID IN + 可选 1 个键盘 OUT 在 6 端点预算内；三路都做 IN+OUT 会超限。HID FS 端点最大 64 字节。

## 6. IDF 5.4.1 构建/环境坑

- **`ESP_ROM_ELF_DIR`**：由 `export.ps1`/`export.sh` 通过 `tools.json` 的 `esp-rom-elfs` 导出；5.4.1 对应版本 `20241011`。未 export 时 CMake 生成 gdbinit 会失败并打印 `Error while generating esp_rom gdbinit`，**通常不阻断编译**，但 `idf.py gdb`/monitor 的 ROM 符号不可用。手动设置到 `%IDF_TOOLS_PATH%\tools\esp-rom-elfs\20241011\`（末尾带斜杠）。
- **Python 子进程**：`idf.py` 用 `sys.executable` 启动子进程，但 `tools/cmake/gdbinit.cmake` 里是裸 `python`；PATH 必须优先指向 IDF venv。不要用 Microsoft Store 的 python 别名。5.4.1 只要求 Python ≥3.8，但 3.13/3.14 可能因 `pkg_resources`/`distutils` 移除而出问题，建议用安装脚本建的 3.11/3.12 venv；中文日志可设 `PYTHONUTF8=1`。
- 不要从 MSYS/Git Bash 跑 `idf.py`（会提示 MSys/Mingw 不再支持）；用 PowerShell/cmd。
- 改 `idf_component.yml` 后若 `dependencies.lock` 仍锁旧版，执行 `idf.py update-dependencies` 或删 lock 再 `idf.py reconfigure`；`managed_components/` 不要手改。
- `sdkconfig.defaults` 只在没有 `sdkconfig` 时生效；已有配置用 `idf.py menuconfig` 改 `CONFIG_TINYUSB_HID_COUNT`，改完必须重新 configure/build。
- 路径含空格/中文/OneDrive 同步会导致 Ninja/CMake 随机失败；工程放短 ASCII 路径。CMake ≥3.16、Ninja 必须与 IDF 版本匹配。
- `usb_host_hid` 1.2.1 的清单只在 `idf_version>=6.0` 时拉 `espressif/usb`；5.4.1 上若额外加该组件，可能与内置 `usb` 冲突。

## 7. 可套用骨架

### 7.1 Device 描述符（`usb_desc.c`）

```c
#include "tinyusb.h"
#include "class/hid/hid_device.h"

#define ITF_TOUCH 0
#define ITF_MOUSE 1
#define ITF_KBD   2

const uint8_t touch_report_desc[] = {
    HID_USAGE_PAGE(HID_USAGE_PAGE_DIGITIZER),
    HID_USAGE(0x04),                 /* Touch Screen：0.18 无此枚举名 */
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
        HID_REPORT_ID(1),
        HID_USAGE(0x54),             /* Contact Count */
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(10),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(1),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
        HID_USAGE(0x51),             /* Contact Identifier */
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(9),
        HID_REPORT_SIZE(8), HID_REPORT_COUNT(1),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
        HID_USAGE(0x42),             /* Tip Switch */
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_SIZE(1), HID_REPORT_COUNT(1),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
        HID_REPORT_SIZE(7), HID_REPORT_COUNT(1),
        HID_INPUT(HID_CONSTANT | HID_ARRAY | HID_ABSOLUTE),
        HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
        HID_USAGE(HID_USAGE_DESKTOP_X),
        HID_USAGE(HID_USAGE_DESKTOP_Y),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX_N(32767, 2),
        HID_REPORT_SIZE(16), HID_REPORT_COUNT(2),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_COLLECTION_END
};

/* boot 鼠标：3 字节，不要 Report ID */
const uint8_t mouse_report_desc[] = {
    HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
    HID_USAGE(HID_USAGE_DESKTOP_MOUSE),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
      HID_USAGE(HID_USAGE_DESKTOP_POINTER),
      HID_COLLECTION(HID_COLLECTION_PHYSICAL),
        HID_USAGE_PAGE(HID_USAGE_PAGE_BUTTON),
        HID_USAGE_MIN(1), HID_USAGE_MAX(3),
        HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1),
        HID_REPORT_COUNT(3), HID_REPORT_SIZE(1),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
        HID_REPORT_COUNT(1), HID_REPORT_SIZE(5),
        HID_INPUT(HID_CONSTANT | HID_ARRAY | HID_ABSOLUTE),
        HID_USAGE_PAGE(HID_USAGE_PAGE_DESKTOP),
        HID_USAGE(HID_USAGE_DESKTOP_X), HID_USAGE(HID_USAGE_DESKTOP_Y),
        HID_LOGICAL_MIN(0x81), HID_LOGICAL_MAX(0x7f),
        HID_REPORT_COUNT(2), HID_REPORT_SIZE(8),
        HID_INPUT(HID_DATA | HID_VARIABLE | HID_RELATIVE),
      HID_COLLECTION_END,
    HID_COLLECTION_END
};

const uint8_t kbd_report_desc[] = { TUD_HID_REPORT_DESC_KEYBOARD() };

#define CFG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + 3 * TUD_HID_DESC_LEN)
static const uint8_t cfg_desc[] __attribute__((aligned(4))) = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, CFG_TOTAL_LEN, 0, 100), /* 100 mA */
    TUD_HID_DESCRIPTOR(ITF_TOUCH, 4, HID_ITF_PROTOCOL_NONE, sizeof(touch_report_desc), 0x81, 16, 1),
    TUD_HID_DESCRIPTOR(ITF_MOUSE, 5, HID_ITF_PROTOCOL_MOUSE, sizeof(mouse_report_desc), 0x82, 8, 1),
    TUD_HID_DESCRIPTOR(ITF_KBD,   6, HID_ITF_PROTOCOL_KEYBOARD, sizeof(kbd_report_desc), 0x83, 8, 8),
};
_Static_assert(sizeof(cfg_desc) == CFG_TOTAL_LEN, "config descriptor length");

static const char langid[] = { 0x09, 0x04 };
static const char *str_desc[] = { langid, "Acme", "TouchBridge", "0001", "Touch", "Mouse", "Keyboard" };
static const tusb_desc_device_t dev_desc = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200, .bDeviceClass = 0, .bDeviceSubClass = 0, .bDeviceProtocol = 0,
    .bMaxPacketSize0 = 64, .idVendor = 0x303A, .idProduct = 0x4001, .bcdDevice = 0x0100,
    .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1,
};

void usb_device_init(void) {
    const tinyusb_config_t cfg = {
        .device_descriptor = &dev_desc,
        .string_descriptor = str_desc,
        .string_descriptor_count = sizeof(str_desc) / sizeof(str_desc[0]),
        .external_phy = false,
        .configuration_descriptor = cfg_desc,
        .self_powered = false,
        .vbus_monitor_io = -1,
    };
    ESP_ERROR_CHECK(tinyusb_driver_install(&cfg));
}
```

### 7.2 Device 回调与发送（`main.c`）

```c
#include <stdbool.h>
#include "tinyusb.h"
#include "class/hid/hid_device.h"

/* 7.1 中已去掉 static，跨文件引用 */
extern const uint8_t touch_report_desc[];
extern const uint8_t mouse_report_desc[];
extern const uint8_t kbd_report_desc[];

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    switch (instance) {
    case 0: return touch_report_desc;
    case 1: return mouse_report_desc;
    case 2: return kbd_report_desc;
    default: return NULL;
    }
}

uint16_t tud_hid_get_report_cb(uint8_t i, uint8_t id, hid_report_type_t t, uint8_t *b, uint16_t n) {
    (void)i; (void)id; (void)t; (void)b; (void)n;
    return 0; /* STALL 不支持的 GET_REPORT */
}

void tud_hid_set_report_cb(uint8_t i, uint8_t id, hid_report_type_t t, uint8_t const *b, uint16_t n) {
    if (i == 2 && t == HID_REPORT_TYPE_OUTPUT && n >= 1) {
        /* b[0] 为键盘 LED 位图 */
    }
}

void tud_mount_cb(void)   { /* 可通知应用 */ }
void tud_umount_cb(void)  { /* 停发、清状态 */ }

/* 触摸：report ID 1，buffer 不含 ID，7 字节 */
void touch_send(uint8_t contact, uint16_t x, uint16_t y, bool down) {
    uint8_t r[7] = { 1, contact, (uint8_t)(down ? 1 : 0),
                     (uint8_t)x, (uint8_t)(x >> 8), (uint8_t)y, (uint8_t)(y >> 8) };
    if (tud_hid_n_ready(0)) (void)tud_hid_n_report(0, 1, r, sizeof(r));
}

/* 鼠标：boot，report ID 0，3 字节 */
void mouse_send(uint8_t buttons, int8_t dx, int8_t dy) {
    uint8_t r[3] = { buttons, (uint8_t)dx, (uint8_t)dy };
    if (tud_hid_n_ready(1)) (void)tud_hid_n_report(1, 0, r, sizeof(r));
}

/* 键盘：boot，8 字节 */
void kbd_send(uint8_t modifier, const uint8_t keys[6]) {
    if (tud_hid_n_ready(2)) (void)tud_hid_n_keyboard_report(2, 0, modifier, keys);
}
```

### 7.3 Host 骨架（`host_main.c`）

```c
#include "usb/usb_host.h"
#include "usb/hid_host.h"

static void iface_cb(hid_host_device_handle_t h, const hid_host_interface_event_t ev, void *arg) {
    hid_host_dev_params_t p;
    if (hid_host_device_get_params(h, &p) != ESP_OK) return;
    if (ev == HID_HOST_INTERFACE_EVENT_INPUT_REPORT) {
        uint8_t buf[64]; size_t len = 0;
        if (hid_host_device_get_raw_input_report_data(h, buf, sizeof(buf), &len) == ESP_OK) {
            if (p.sub_class == HID_SUBCLASS_BOOT_INTERFACE && p.proto == HID_PROTOCOL_KEYBOARD) {
                /* 解析 buf[0] modifier, buf[2..7] keys */
            } else if (p.sub_class == HID_SUBCLASS_BOOT_INTERFACE && p.proto == HID_PROTOCOL_MOUSE) {
                /* 解析 buf[0] buttons, buf[1] dx, buf[2] dy */
            }
        }
    } else if (ev == HID_HOST_INTERFACE_EVENT_DISCONNECTED) {
        (void)hid_host_device_close(h);
    }
}

static void dev_cb(hid_host_device_handle_t h, const hid_host_driver_event_t ev, void *arg) {
    if (ev != HID_HOST_DRIVER_EVENT_CONNECTED) return;
    hid_host_dev_params_t p;
    if (hid_host_device_get_params(h, &p) != ESP_OK) return;
    const hid_host_device_config_t cfg = { .callback = iface_cb, .callback_arg = NULL };
    if (hid_host_device_open(h, &cfg) != ESP_OK) return;
    if (p.sub_class == HID_SUBCLASS_BOOT_INTERFACE) {
        (void)hid_class_request_set_protocol(h, HID_REPORT_PROTOCOL_BOOT);
        if (p.proto == HID_PROTOCOL_KEYBOARD) (void)hid_class_request_set_idle(h, 0, 0);
    }
    ESP_ERROR_CHECK(hid_host_device_start(h));
}

static void usb_lib_task(void *arg) {
    const usb_host_config_t host_cfg = {
        .skip_phy_setup = false, .root_port_unpowered = false, .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    ESP_ERROR_CHECK(usb_host_install(&host_cfg));
    const hid_host_driver_config_t hid_cfg = {
        .create_background_task = true, .task_priority = 5, .stack_size = 4096, .core_id = 0,
        .callback = dev_cb, .callback_arg = NULL,
    };
    ESP_ERROR_CHECK(hid_host_install(&hid_cfg));
    while (1) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) (void)usb_host_device_free_all();
        if (flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) break;
    }
    /* 先 hid_host_uninstall()，再 usb_host_uninstall() */
}
```

## 8. 最小验证清单

1. 用锁定的 1.7.6/1.2.1 各做一次干净构建；确认 `CONFIG_TINYUSB_HID_COUNT=3` 且 map 中有 `tud_hid_n_report`/`hidd_open`。
2. Android：`getevent -l`/USB HID 测试应用确认 3 个接口、触摸绝对坐标与多指 Contact ID；iPhone：确认鼠标接口枚举与光标移动 **[待验证]**。
3. 用目标 Hub 实测 LS 键鼠（重点）；不行则直连或换 FS 设备。
4. 用 USB 电流表确认手机供电/枚举电流不超过 `bMaxPower`，并检查拔插/休眠后的重新枚举。
5. 同时启用 WiFi SoftAP + HTTP server 时，观察 TinyUSB 任务（CPU1，优先级 5）是否被 WiFi 饿死；必要时提高优先级/栈。

> 不确定项：iPhone 对第三方 USB HID 鼠标的原生光标支持随 iOS 版本/辅助功能设置而变化；Android 对单报告单 Contact 的多点触摸解析也需目标机验证。以上为固件侧可编译建议，不保证所有手机行为一致。

参考：
[esp_tinyusb 1.7.6](https://components.espressif.com/components/espressif/esp_tinyusb/versions/1.7.6) ·
[usb_host_hid 1.2.1](https://components.espressif.com/components/espressif/usb_host_hid/versions/1.2.1) ·
[IDF 5.4.1 USB Device](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-reference/peripherals/usb_device.html) ·
[IDF 5.4.1 USB Host](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-reference/peripherals/usb_host.html) ·
[USB Serial/JTAG Console](https://docs.espressif.com/projects/esp-idf/en/v5.4.1/esp32s3/api-guides/usb-serial-jtag-console.html)

