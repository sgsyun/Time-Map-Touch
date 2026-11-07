/**
 * @file tm_keys.c
 * @brief HID 键名 / 鼠标按钮名与规范名称互转。
 */
#include "tm_core.h"
#include <string.h>
#include <ctype.h>
#include <stdio.h>

typedef struct {
    const char *name;
    uint8_t usage;
} key_entry_t;

static const key_entry_t s_keys[] = {
    {"A",0x04},{"B",0x05},{"C",0x06},{"D",0x07},{"E",0x08},{"F",0x09},
    {"G",0x0A},{"H",0x0B},{"I",0x0C},{"J",0x0D},{"K",0x0E},{"L",0x0F},
    {"M",0x10},{"N",0x11},{"O",0x12},{"P",0x13},{"Q",0x14},{"R",0x15},
    {"S",0x16},{"T",0x17},{"U",0x18},{"V",0x19},{"W",0x1A},{"X",0x1B},
    {"Y",0x1C},{"Z",0x1D},
    {"1",0x1E},{"2",0x1F},{"3",0x20},{"4",0x21},{"5",0x22},{"6",0x23},
    {"7",0x24},{"8",0x25},{"9",0x26},{"0",0x27},
    {"ENTER",0x28},{"RETURN",0x28},{"ESC",0x29},{"ESCAPE",0x29},
    {"BACKSPACE",0x2A},{"TAB",0x2B},{"SPACE",0x2C},
    {"MINUS",0x2D},{"EQUAL",0x2E},{"LBRACKET",0x2F},{"RBRACKET",0x30},
    {"BACKSLASH",0x31},{"SEMICOLON",0x33},{"QUOTE",0x34},
    {"GRAVE",0x35},{"BACKTICK",0x35},{"COMMA",0x36},{"PERIOD",0x37},
    {"SLASH",0x38},{"CAPSLOCK",0x39},
    {"F1",0x3A},{"F2",0x3B},{"F3",0x3C},{"F4",0x3D},{"F5",0x3E},
    {"F6",0x3F},{"F7",0x40},{"F8",0x41},{"F9",0x42},{"F10",0x43},
    {"F11",0x44},{"F12",0x45},
    {"PRINTSCREEN",0x46},{"SCROLLLOCK",0x47},{"PAUSE",0x48},
    {"INSERT",0x49},{"HOME",0x4A},{"PAGEUP",0x4B},{"DELETE",0x4C},
    {"END",0x4D},{"PAGEDOWN",0x4E},
    {"RIGHT",0x4F},{"LEFT",0x50},{"DOWN",0x51},{"UP",0x52},
    {"NUMLOCK",0x53},{"NUMPAD_SLASH",0x54},{"NUMPAD_ASTERISK",0x55},
    {"NUMPAD_MINUS",0x56},{"NUMPAD_PLUS",0x57},{"NUMPAD_ENTER",0x58},
    {"NUMPAD1",0x59},{"NUMPAD2",0x5A},{"NUMPAD3",0x5B},{"NUMPAD4",0x5C},
    {"NUMPAD5",0x5D},{"NUMPAD6",0x5E},{"NUMPAD7",0x5F},{"NUMPAD8",0x60},
    {"NUMPAD9",0x61},{"NUMPAD0",0x62},{"NUMPAD_PERIOD",0x63},
    {"LCTRL",0xE0},{"LEFTCTRL",0xE0},{"CONTROL",0xE0},
    {"LSHIFT",0xE1},{"LEFTSHIFT",0xE1},{"SHIFT",0xE1},
    {"LALT",0xE2},{"LEFTALT",0xE2},{"ALT",0xE2},
    {"LGUI",0xE3},{"LWIN",0xE3},{"WIN",0xE3},{"CMD",0xE3},{"META",0xE3},
    {"RCTRL",0xE4},{"RSHIFT",0xE5},{"RALT",0xE6},{"RGUI",0xE7},
};

#define KEY_COUNT (sizeof(s_keys) / sizeof(s_keys[0]))

static int name_eq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = (char)toupper((unsigned char)*a++);
        char cb = (char)toupper((unsigned char)*b++);
        if (ca != cb) return 0;
    }
    return *a == '\0' && *b == '\0';
}

uint8_t tm_key_from_name(const char *name)
{
    if (!name || !*name) return TM_KEY_NONE;

    /* 兼容 KeyboardEvent.code */
    if (!strncmp(name, "Key", 3) && name[3] && !name[4]) {
        return tm_key_from_name((char[]){name[3], 0});
    }
    if (!strncmp(name, "Digit", 5) && name[5] && !name[6]) {
        return tm_key_from_name((char[]){name[5], 0});
    }

    for (size_t i = 0; i < KEY_COUNT; i++) {
        if (name_eq(name, s_keys[i].name)) return s_keys[i].usage;
    }

    /* 允许 0xNN / NN 数字写法，便于高级用户 */
    if (name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) {
        unsigned v = 0;
        if (sscanf(name + 2, "%x", &v) == 1 && v <= 0xFF) return (uint8_t)v;
    }
    return TM_KEY_NONE;
}

const char *tm_key_name(uint8_t usage)
{
    for (size_t i = 0; i < KEY_COUNT; i++) {
        if (s_keys[i].usage == usage) return s_keys[i].name;
    }
    static char buf[8];
    snprintf(buf, sizeof(buf), "0x%02X", usage);
    return buf;
}

bool tm_key_is_modifier(uint8_t usage)
{
    return usage >= 0xE0 && usage <= 0xE7;
}

uint8_t tm_key_modifier_mask(uint8_t usage)
{
    if (!tm_key_is_modifier(usage)) return 0;
    return (uint8_t)(1u << (usage - 0xE0));
}

typedef struct { const char *name; uint8_t btn; } mouse_entry_t;
static const mouse_entry_t s_mouse[] = {
    {"LMB", TM_BTN_LEFT}, {"LEFT", TM_BTN_LEFT}, {"MOUSE1", TM_BTN_LEFT},
    {"RMB", TM_BTN_RIGHT}, {"RIGHT", TM_BTN_RIGHT}, {"MOUSE2", TM_BTN_RIGHT},
    {"MMB", TM_BTN_MIDDLE}, {"MIDDLE", TM_BTN_MIDDLE}, {"MOUSE3", TM_BTN_MIDDLE},
    {"MB4", TM_BTN_SIDE1}, {"SIDE1", TM_BTN_SIDE1}, {"XBUTTON1", TM_BTN_SIDE1},
    {"MB5", TM_BTN_SIDE2}, {"SIDE2", TM_BTN_SIDE2}, {"XBUTTON2", TM_BTN_SIDE2},
};

uint8_t tm_mouse_from_name(const char *name)
{
    if (!name) return 0xFF;
    for (size_t i = 0; i < sizeof(s_mouse) / sizeof(s_mouse[0]); i++) {
        if (name_eq(name, s_mouse[i].name)) return s_mouse[i].btn;
    }
    return 0xFF;
}

const char *tm_mouse_name(uint8_t btn)
{
    switch (btn) {
    case TM_BTN_LEFT:   return "LMB";
    case TM_BTN_RIGHT:  return "RMB";
    case TM_BTN_MIDDLE: return "MMB";
    case TM_BTN_SIDE1:  return "MB4";
    case TM_BTN_SIDE2:  return "MB5";
    default:            return "NONE";
    }
}

bool tm_parse_binding_name(const char *name, uint8_t *src, uint8_t *code)
{
    if (!name || !src || !code) return false;
    uint8_t m = tm_mouse_from_name(name);
    if (m != 0xFF) {
        *src = TM_SRC_MOUSE;
        *code = m;
        return true;
    }
    uint8_t k = tm_key_from_name(name);
    if (k != TM_KEY_NONE) {
        *src = TM_SRC_KEY;
        *code = k;
        return true;
    }
    return false;
}

uint16_t tm_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void safe_copy(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) src = "";
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void tm_default_config(tm_config_t *cfg)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->schema = 1;
    cfg->target = TM_TARGET_ANDROID;
    cfg->polling_hz = 500;
    cfg->pointer_toggle_key = 0x41;  /* F8 */
    safe_copy(cfg->active_profile, sizeof(cfg->active_profile), "FPS 默认");
    safe_copy(cfg->wifi_ssid, sizeof(cfg->wifi_ssid), "TimeMapping");
    safe_copy(cfg->wifi_password, sizeof(cfg->wifi_password), "shiguang123");
    cfg->wifi_channel = 6;
    cfg->ios_native_cursor = true;
    cfg->ios_touch = true;
    cfg->ios_max_contacts = 5;
    cfg->ios_sensitivity = 1.0f;
}

void tm_default_profile(tm_profile_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->schema = 1;
    safe_copy(p->name, sizeof(p->name), "FPS 默认");
    p->rotation = 0;
    p->screen_w = 0;
    p->screen_h = 0;

    p->wheel.enabled = true;
    p->wheel.center = (tm_point_t){0.18f, 0.72f};
    p->wheel.radius = 0.075f;
    p->wheel.sprint_radius = 0.145f;
    p->wheel.up = TM_KEY_W;
    p->wheel.down = TM_KEY_S;
    p->wheel.left = TM_KEY_A;
    p->wheel.right = TM_KEY_D;
    p->wheel.sprint = TM_KEY_LSHIFT;
    p->wheel.sprint_mode = 0;

    p->view.enabled = true;
    p->view.center = (tm_point_t){0.74f, 0.44f};
    p->view.width = 0.34f;
    p->view.height = 0.46f;
    p->view.sens_x = 1.0f;
    p->view.sens_y = 1.0f;
    p->view.release_ms = 0;
    p->view.activate = TM_VIEW_ALWAYS;
    p->view.activate_src = TM_SRC_MOUSE;
    p->view.activate_code = TM_BTN_RIGHT;

    p->rapid.enabled = false;
    p->rapid.toggle_src = TM_SRC_KEY;
    p->rapid.toggle_code = TM_KEY_V;
    p->rapid.interval_ms = 90;
    p->rapid.press_ms = 35;

    p->recoil.enabled = false;
    p->recoil.hold_src = TM_SRC_MOUSE;
    p->recoil.hold_code = TM_BTN_RIGHT;
    p->recoil.strength = 0.08f;

    struct {
        const char *name;
        float x, y, r;
        uint8_t mode;
        uint8_t priority;
    } defs[] = {
        {"B", 0.55f, 0.82f, 0.040f, TM_MODE_TAP, 24},
        {"C", 0.64f, 0.88f, 0.040f, TM_MODE_TAP, 23},
        {"E", 0.79f, 0.27f, 0.036f, TM_MODE_TAP, 22},
        {"Q", 0.86f, 0.27f, 0.036f, TM_MODE_TAP, 21},
        {"R", 0.91f, 0.69f, 0.038f, TM_MODE_TAP, 15},
        {"SPACE", 0.82f, 0.90f, 0.045f, TM_MODE_HOLD, 35},
        {"LMB", 0.91f, 0.80f, 0.052f, TM_MODE_HOLD, 80},
        {"RMB", 0.94f, 0.39f, 0.045f, TM_MODE_HOLD, 25},
    };
    for (size_t i = 0; i < sizeof(defs) / sizeof(defs[0]) && p->n_bindings < TM_MAX_BINDINGS; i++) {
        tm_binding_t *b = &p->bindings[p->n_bindings++];
        uint8_t src, code;
        if (!tm_parse_binding_name(defs[i].name, &src, &code)) continue;
        b->src = src;
        b->code = code;
        safe_copy(b->name, sizeof(b->name), defs[i].name);
        b->pos = (tm_point_t){defs[i].x, defs[i].y};
        b->radius = defs[i].r;
        b->mode = defs[i].mode;
        b->hold_ms = 45;
        b->repeat_ms = 0;
        b->priority = defs[i].priority;
    }
}
