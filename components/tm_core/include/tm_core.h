/**
 * @file tm_core.h
 * @brief 时光映射公共类型与常量
 *
 * 所有坐标均为归一化 [0,1]，x 向右、y 向下。
 * 该头文件不依赖 ESP-IDF，方便在 PC 上做静态检查。
 */
#ifndef TM_CORE_H
#define TM_CORE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TM_VERSION              "0.0.2bate"
#define TM_NAME_LEN             32
#define TM_PATH_LEN             96
#define TM_MAX_BINDINGS         32
#define TM_MAX_CONTACTS         10
#define TM_MAX_PROFILE_NAME     32

/* 键盘 HID usage（USB HID Usage Tables, Keyboard/Keypad page 0x07） */
#define TM_KEY_NONE             0x00
#define TM_KEY_A                0x04
#define TM_KEY_B                0x05
#define TM_KEY_C                0x06
#define TM_KEY_D                0x07
#define TM_KEY_E                0x08
#define TM_KEY_F                0x09
#define TM_KEY_G                0x0A
#define TM_KEY_H                0x0B
#define TM_KEY_I                0x0C
#define TM_KEY_J                0x0D
#define TM_KEY_K                0x0E
#define TM_KEY_L                0x0F
#define TM_KEY_M                0x10
#define TM_KEY_N                0x11
#define TM_KEY_O                0x12
#define TM_KEY_P                0x13
#define TM_KEY_Q                0x14
#define TM_KEY_R                0x15
#define TM_KEY_S                0x16
#define TM_KEY_T                0x17
#define TM_KEY_U                0x18
#define TM_KEY_V                0x19
#define TM_KEY_W                0x1A
#define TM_KEY_X                0x1B
#define TM_KEY_Y                0x1C
#define TM_KEY_Z                0x1D
#define TM_KEY_1                0x1E
#define TM_KEY_0                0x27
#define TM_KEY_ENTER            0x28
#define TM_KEY_ESC              0x29
#define TM_KEY_BACKSPACE        0x2A
#define TM_KEY_TAB              0x2B
#define TM_KEY_SPACE            0x2C
#define TM_KEY_MINUS            0x2D
#define TM_KEY_EQUAL            0x2E
#define TM_KEY_LBRACKET         0x2F
#define TM_KEY_RBRACKET         0x30
#define TM_KEY_BACKSLASH        0x31
#define TM_KEY_SEMICOLON        0x33
#define TM_KEY_QUOTE            0x34
#define TM_KEY_GRAVE            0x35
#define TM_KEY_COMMA            0x36
#define TM_KEY_PERIOD           0x37
#define TM_KEY_SLASH            0x38
#define TM_KEY_CAPSLOCK         0x39
#define TM_KEY_F1               0x3A
#define TM_KEY_F12              0x45
#define TM_KEY_RIGHT            0x4F
#define TM_KEY_LEFT             0x50
#define TM_KEY_DOWN             0x51
#define TM_KEY_UP               0x52
#define TM_KEY_NUMLOCK          0x53
#define TM_KEY_LCTRL            0xE0
#define TM_KEY_LSHIFT           0xE1
#define TM_KEY_LALT             0xE2
#define TM_KEY_LGUI             0xE3
#define TM_KEY_RCTRL            0xE4
#define TM_KEY_RSHIFT           0xE5
#define TM_KEY_RALT             0xE6
#define TM_KEY_RGUI             0xE7

/* 鼠标按钮索引（用于 profile 绑定） */
#define TM_BTN_LEFT             0
#define TM_BTN_RIGHT            1
#define TM_BTN_MIDDLE           2
#define TM_BTN_SIDE1            3
#define TM_BTN_SIDE2            4
#define TM_BTN_COUNT            5

typedef enum {
    TM_TARGET_ANDROID = 0,   /* 绝对多点触摸 */
    TM_TARGET_IOS     = 1,   /* USB HID 鼠标/键盘，iOS 原生光标 */
} tm_target_t;

typedef enum {
    TM_SRC_KEY   = 0,
    TM_SRC_MOUSE = 1,
} tm_binding_src_t;

typedef enum {
    TM_MODE_TAP  = 0,        /* 按下后自动抬起 */
    TM_MODE_HOLD = 1,        /* 按住持续，松开抬起 */
} tm_binding_mode_t;

typedef enum {
    TM_VIEW_ALWAYS = 0,      /* 鼠标移动始终控制视角 */
    TM_VIEW_BUTTON = 1,      /* 按住某个鼠标键/键盘键才控制视角 */
} tm_view_activate_t;

typedef struct {
    float x;
    float y;
} tm_point_t;

/** 一个"物理输入 -> 屏幕触点"的绑定 */
typedef struct {
    uint8_t src;             /* tm_binding_src_t */
    uint8_t code;            /* HID usage 或 TM_BTN_* */
    char    name[24];        /* 规范键名，如 "B" / "LMB" */
    tm_point_t pos;
    float   radius;          /* 仅 UI 预览用 */
    uint8_t mode;            /* tm_binding_mode_t */
    uint16_t hold_ms;        /* tap 脉冲时长，默认 45ms */
    uint16_t repeat_ms;      /* >0 时按住重复点按 */
    uint8_t priority;        /* 触点预算优先级，越大越重要 */
} tm_binding_t;

typedef struct {
    bool enabled;
    tm_point_t center;
    float radius;            /* 行走半径 */
    float sprint_radius;     /* 加速半径 */
    uint8_t up, down, left, right, sprint;
    uint8_t sprint_mode;     /* 0=hold 1=toggle */
} tm_wheel_cfg_t;

typedef struct {
    bool enabled;
    tm_point_t center;
    float width, height;     /* 归一化尺寸 */
    float sens_x, sens_y;    /* 鼠标 counts -> 屏幕比例 */
    uint16_t release_ms;     /* 静止多久后释放视角触点 */
    uint8_t activate;        /* tm_view_activate_t */
    uint8_t activate_src;    /* 激活方式为 BUTTON 时有效 */
    uint8_t activate_code;
} tm_view_cfg_t;

typedef struct {
    bool enabled;
    uint8_t toggle_src;
    uint8_t toggle_code;
    uint16_t interval_ms;
    uint16_t press_ms;
} tm_rapid_cfg_t;

typedef struct {
    bool enabled;
    uint8_t hold_src;
    uint8_t hold_code;
    float strength;          /* 每秒向下的归一化位移 */
} tm_recoil_cfg_t;

typedef struct {
    uint8_t schema;          /* = 1 */
    char name[TM_MAX_PROFILE_NAME];
    uint16_t rotation;       /* 0/90/180/270 */
    uint16_t screen_w, screen_h; /* 手机物理分辨率，用于轮盘做等长补偿 */
    tm_wheel_cfg_t wheel;
    tm_view_cfg_t view;
    uint8_t n_bindings;
    tm_binding_t bindings[TM_MAX_BINDINGS];
    tm_rapid_cfg_t rapid;
    tm_recoil_cfg_t recoil;
} tm_profile_t;

/** 全机配置（与具体方案无关） */
typedef struct {
    uint8_t schema;
    uint8_t target;          /* tm_target_t */
    uint16_t polling_hz;     /* 250/500/1000 */
    uint8_t pointer_toggle_key; /* HID usage，默认 F8 */
    char active_profile[TM_MAX_PROFILE_NAME];
    char wifi_ssid[33];
    char wifi_password[65];
    uint8_t wifi_channel;
    bool ios_native_cursor;
    bool ios_touch;          /* iOS 触屏映射（需要系统“缩放”辅助功能） */
    uint8_t ios_max_contacts;/* iPhone 5 / iPad 10 */
    float ios_sensitivity;
} tm_config_t;

/** 一帧完整输出状态。设备层按需比较并发送 HID 报文。 */
typedef struct {
    uint8_t touch_count;
    struct {
        uint8_t id;
        uint16_t x;          /* 0..32767 */
        uint16_t y;
        uint16_t width;      /* Android Contact Width，0=未设置 */
        uint16_t height;     /* Android Contact Height */
    } touches[TM_MAX_CONTACTS];
    int16_t mouse_dx;
    int16_t mouse_dy;
    int8_t  wheel;
    uint8_t mouse_buttons;
    uint8_t keyboard[8];     /* 标准 6KRO：mods, reserved, key[6] */
} tm_report_t;

/** 输入板 -> 主控板事件 */
typedef enum {
    TM_EV_KEY = 0,
    TM_EV_MOUSE,
    TM_EV_HEARTBEAT,
    TM_EV_PONG,
} tm_event_type_t;

/** 板间链路统计 */
typedef struct {
    uint32_t rx_frames;
    uint32_t tx_frames;
    uint32_t crc_errors;
    uint32_t bad_frames;
    uint32_t last_rx_ms;
    bool online;
} tm_link_stats_t;

/* ---------- 通用工具 ---------- */
static inline float tm_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int tm_clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline bool tm_in_rect(float x, float y, float cx, float cy, float w, float h)
{
    return x >= cx - w * 0.5f && x <= cx + w * 0.5f &&
           y >= cy - h * 0.5f && y <= cy + h * 0.5f;
}

/* ---------- 键名解析（tm_keys.c） ---------- */
uint8_t tm_key_from_name(const char *name);
const char *tm_key_name(uint8_t usage);
uint8_t tm_mouse_from_name(const char *name);
const char *tm_mouse_name(uint8_t btn);
bool tm_key_is_modifier(uint8_t usage);
uint8_t tm_key_modifier_mask(uint8_t usage);
bool tm_parse_binding_name(const char *name, uint8_t *src, uint8_t *code);

void tm_default_config(tm_config_t *cfg);
void tm_default_profile(tm_profile_t *p);

/* ---------- CRC ---------- */
uint16_t tm_crc16(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TM_CORE_H */
