/**
 * @file tm_profile_json.c
 * @brief 使用 IDF 自带 cJSON 解析/生成 profile 与全局配置。
 *
 * 兼容大鸟风格的一些键名写法（B_1、ESC#BAGMAP 等），但 schema 是
 * 时光映射自己的，不与参考产品二进制兼容。
 */
#include "tm_profile.h"
#include "cJSON.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#define TAG "tm_profile"

static void set_err(char *err, size_t cap, const char *msg)
{
    if (!err || cap == 0) return;
    snprintf(err, cap, "%s", msg ? msg : "invalid");
}

static float get_num(const cJSON *obj, const char *key, float def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(it) ? (float)it->valuedouble : def;
}

static int get_int(const cJSON *obj, const char *key, int def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(it) ? it->valueint : def;
}

static bool get_bool(const cJSON *obj, const char *key, bool def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it);
    if (cJSON_IsNumber(it)) return it->valueint != 0;
    return def;
}

static const char *get_str(const cJSON *obj, const char *key, const char *def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(it) && it->valuestring ? it->valuestring : def;
}

static void get_xy(const cJSON *obj, const char *name, tm_point_t *out, tm_point_t def)
{
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!cJSON_IsObject(o)) { *out = def; return; }
    out->x = get_num(o, "x", def.x);
    out->y = get_num(o, "y", def.y);
}

/** 把 "B_1" / "ESC#BAGMAP" 归一化为 "B" / "ESC" */
static void normalize_key_name(const char *in, char *out, size_t cap)
{
    if (!in || cap == 0) return;
    size_t n = 0;
    while (in[n] && in[n] != '#' && n + 1 < cap) {
        out[n] = in[n];
        n++;
    }
    out[n] = '\0';
    char *us = strrchr(out, '_');
    if (us && us[1]) {
        bool digits = true;
        for (char *p = us + 1; *p; p++) {
            if (!isdigit((unsigned char)*p)) { digits = false; break; }
        }
        if (digits) *us = '\0';
    }
}

static const char *key_name_or(const cJSON *obj, const char *key,
                               const char *def, char *buf, size_t cap)
{
    const char *s = get_str(obj, key, def);
    normalize_key_name(s, buf, cap);
    return buf;
}

static int parse_binding(const cJSON *item, tm_binding_t *b)
{
    if (!cJSON_IsObject(item)) return -1;
    const char *raw = get_str(item, "key", NULL);
    if (!raw) return -1;

    char name[24];
    normalize_key_name(raw, name, sizeof(name));
    uint8_t src, code;
    if (!tm_parse_binding_name(name, &src, &code)) {
        ESP_LOGW(TAG, "skip unknown key '%s' (from '%s')", name, raw);
        return -1;
    }
    memset(b, 0, sizeof(*b));
    b->src = src;
    b->code = code;
    snprintf(b->name, sizeof(b->name), "%s", name);
    b->pos.x = get_num(item, "x", 0.5f);
    b->pos.y = get_num(item, "y", 0.5f);
    b->radius = get_num(item, "radius", 0.04f);
    const char *mode = get_str(item, "mode", "tap");
    b->mode = strcmp(mode, "hold") == 0 ? TM_MODE_HOLD : TM_MODE_TAP;
    b->hold_ms = (uint16_t)get_int(item, "holdMs", 45);
    b->repeat_ms = (uint16_t)get_int(item, "repeatMs", 0);
    b->priority = (uint8_t)get_int(item, "priority", 30);
    if (b->hold_ms == 0) b->hold_ms = 45;
    return 0;
}

int tm_profile_validate(const tm_profile_t *p, char *err, size_t err_len)
{
    if (!p) { set_err(err, err_len, "profile is null"); return -1; }
    if (p->schema != 1) { set_err(err, err_len, "schema must be 1"); return -1; }
    if (p->name[0] == '\0') { set_err(err, err_len, "name is empty"); return -1; }
    if (p->rotation != 0 && p->rotation != 90 && p->rotation != 180 && p->rotation != 270) {
        set_err(err, err_len, "rotation must be 0/90/180/270");
        return -1;
    }
    if (p->n_bindings > TM_MAX_BINDINGS) {
        set_err(err, err_len, "too many bindings");
        return -1;
    }
    for (int i = 0; i < p->n_bindings; i++) {
        const tm_binding_t *b = &p->bindings[i];
        if (b->pos.x < 0.0f || b->pos.x > 1.0f ||
            b->pos.y < 0.0f || b->pos.y > 1.0f) {
            set_err(err, err_len, "binding coordinate out of [0,1]");
            return -1;
        }
        if (b->radius < 0.001f || b->radius > 0.5f) {
            set_err(err, err_len, "binding radius out of range");
            return -1;
        }
        if (b->mode != TM_MODE_TAP && b->mode != TM_MODE_HOLD) {
            set_err(err, err_len, "binding mode must be tap/hold");
            return -1;
        }
    }
    if (p->wheel.enabled) {
        if (p->wheel.radius <= 0.0f || p->wheel.radius > 0.6f ||
            p->wheel.sprint_radius <= 0.0f || p->wheel.sprint_radius > 0.8f) {
            set_err(err, err_len, "wheel radius out of range");
            return -1;
        }
        if (p->wheel.up == TM_KEY_NONE || p->wheel.down == TM_KEY_NONE ||
            p->wheel.left == TM_KEY_NONE || p->wheel.right == TM_KEY_NONE) {
            set_err(err, err_len, "wheel keys missing");
            return -1;
        }
        const uint8_t wk[4] = {p->wheel.up, p->wheel.down, p->wheel.left, p->wheel.right};
        for (int i = 0; i < 4; i++) {
            for (int j = i + 1; j < 4; j++) {
                if (wk[i] == wk[j]) {
                    set_err(err, err_len, "wheel keys must be distinct");
                    return -1;
                }
            }
        }
    }
    if (p->view.enabled) {
        if (p->view.width <= 0.01f || p->view.width > 1.0f ||
            p->view.height <= 0.01f || p->view.height > 1.0f) {
            set_err(err, err_len, "view size out of range");
            return -1;
        }
        if (p->view.sens_x <= 0.0f || p->view.sens_y <= 0.0f) {
            set_err(err, err_len, "view sensitivity must be > 0");
            return -1;
        }
    }
    if (p->rapid.enabled) {
        if (p->rapid.interval_ms < 10 || p->rapid.interval_ms > 2000 ||
            p->rapid.press_ms < 1 || p->rapid.press_ms > 1000) {
            set_err(err, err_len, "rapid interval/press out of range");
            return -1;
        }
    }
    return 0;
}

int tm_profile_from_json(const char *json, size_t len, tm_profile_t *out,
                         char *err, size_t err_len)
{
    if (!json || !out) { set_err(err, err_len, "empty body"); return -1; }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) { set_err(err, err_len, "JSON parse failed"); return -1; }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        set_err(err, err_len, "profile must be an object");
        return -1;
    }

    tm_profile_t p;
    tm_default_profile(&p);
    p.schema = 1;

    const char *name = get_str(root, "name", p.name);
    snprintf(p.name, sizeof(p.name), "%s", name);
    p.rotation = (uint16_t)get_int(root, "rotation", 0);
    if (p.rotation != 0 && p.rotation != 90 && p.rotation != 180 && p.rotation != 270) {
        p.rotation = 0;
    }
    p.screen_w = (uint16_t)get_int(root, "screenW", 0);
    p.screen_h = (uint16_t)get_int(root, "screenH", 0);
    if (p.screen_w > 10000) p.screen_w = 0;
    if (p.screen_h > 10000) p.screen_h = 0;

    const cJSON *wheel = cJSON_GetObjectItemCaseSensitive(root, "wheel");
    if (cJSON_IsObject(wheel)) {
        p.wheel.enabled = get_bool(wheel, "enabled", p.wheel.enabled);
        get_xy(wheel, "center", &p.wheel.center, p.wheel.center);
        /* 支持扁平 x/y 以方便手写 */
        p.wheel.center.x = get_num(wheel, "x", p.wheel.center.x);
        p.wheel.center.y = get_num(wheel, "y", p.wheel.center.y);
        p.wheel.radius = get_num(wheel, "radius", p.wheel.radius);
        p.wheel.sprint_radius = get_num(wheel, "sprintRadius", p.wheel.sprint_radius);
        char kb[24];
        p.wheel.up = tm_key_from_name(key_name_or(wheel, "up", "W", kb, sizeof(kb)));
        p.wheel.down = tm_key_from_name(key_name_or(wheel, "down", "S", kb, sizeof(kb)));
        p.wheel.left = tm_key_from_name(key_name_or(wheel, "left", "A", kb, sizeof(kb)));
        p.wheel.right = tm_key_from_name(key_name_or(wheel, "right", "D", kb, sizeof(kb)));
        p.wheel.sprint = tm_key_from_name(key_name_or(wheel, "sprint", "LSHIFT", kb, sizeof(kb)));
        const char *sm = get_str(wheel, "sprintMode", "hold");
        p.wheel.sprint_mode = strcmp(sm, "toggle") == 0 ? 1 : 0;
    }

    const cJSON *view = cJSON_GetObjectItemCaseSensitive(root, "view");
    if (cJSON_IsObject(view)) {
        p.view.enabled = get_bool(view, "enabled", p.view.enabled);
        get_xy(view, "center", &p.view.center, p.view.center);
        p.view.center.x = get_num(view, "x", p.view.center.x);
        p.view.center.y = get_num(view, "y", p.view.center.y);
        p.view.width = get_num(view, "w", p.view.width);
        p.view.height = get_num(view, "h", p.view.height);
        p.view.sens_x = get_num(view, "sensX", p.view.sens_x);
        p.view.sens_y = get_num(view, "sensY", p.view.sens_y);
        p.view.release_ms = (uint16_t)get_int(view, "releaseMs", p.view.release_ms);
        const char *act = get_str(view, "activate", "always");
        if (strcmp(act, "always") == 0) {
            p.view.activate = TM_VIEW_ALWAYS;
        } else {
            p.view.activate = TM_VIEW_BUTTON;
            char kb[24];
            const char *an = key_name_or(view, "activateKey", "RMB", kb, sizeof(kb));
            uint8_t src, code;
            if (tm_parse_binding_name(an, &src, &code)) {
                p.view.activate_src = src;
                p.view.activate_code = code;
            }
        }
    }

    const cJSON *keys = cJSON_GetObjectItemCaseSensitive(root, "keys");
    p.n_bindings = 0;
    if (cJSON_IsArray(keys)) {
        const cJSON *it = NULL;
        cJSON_ArrayForEach(it, keys) {
            if (p.n_bindings >= TM_MAX_BINDINGS) break;
            tm_binding_t b;
            if (parse_binding(it, &b) == 0) {
                p.bindings[p.n_bindings++] = b;
            }
        }
    }

    const cJSON *rapid = cJSON_GetObjectItemCaseSensitive(root, "rapid");
    if (cJSON_IsObject(rapid)) {
        p.rapid.enabled = get_bool(rapid, "enabled", p.rapid.enabled);
        p.rapid.interval_ms = (uint16_t)get_int(rapid, "intervalMs", p.rapid.interval_ms);
        p.rapid.press_ms = (uint16_t)get_int(rapid, "pressMs", p.rapid.press_ms);
        char kb[24];
        const char *tn = key_name_or(rapid, "toggle", "V", kb, sizeof(kb));
        uint8_t src, code;
        if (tm_parse_binding_name(tn, &src, &code)) {
            p.rapid.toggle_src = src;
            p.rapid.toggle_code = code;
        }
    }

    const cJSON *recoil = cJSON_GetObjectItemCaseSensitive(root, "recoil");
    if (cJSON_IsObject(recoil)) {
        p.recoil.enabled = get_bool(recoil, "enabled", p.recoil.enabled);
        p.recoil.strength = get_num(recoil, "strength", p.recoil.strength);
        char kb[24];
        const char *hn = key_name_or(recoil, "hold", "RMB", kb, sizeof(kb));
        uint8_t src, code;
        if (tm_parse_binding_name(hn, &src, &code)) {
            p.recoil.hold_src = src;
            p.recoil.hold_code = code;
        }
    }

    cJSON_Delete(root);

    if (tm_profile_validate(&p, err, err_len) != 0) return -1;
    *out = p;
    return 0;
}

static void add_xy(cJSON *obj, const char *name, tm_point_t p)
{
    cJSON *o = cJSON_AddObjectToObject(obj, name);
    cJSON_AddNumberToObject(o, "x", p.x);
    cJSON_AddNumberToObject(o, "y", p.y);
}

char *tm_profile_to_json(const tm_profile_t *p)
{
    if (!p) return NULL;
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;
    cJSON_AddNumberToObject(root, "schema", 1);
    cJSON_AddStringToObject(root, "name", p->name);
    cJSON_AddNumberToObject(root, "rotation", p->rotation);
    cJSON_AddNumberToObject(root, "screenW", p->screen_w);
    cJSON_AddNumberToObject(root, "screenH", p->screen_h);

    cJSON *w = cJSON_AddObjectToObject(root, "wheel");
    cJSON_AddBoolToObject(w, "enabled", p->wheel.enabled);
    add_xy(w, "center", p->wheel.center);
    cJSON_AddNumberToObject(w, "radius", p->wheel.radius);
    cJSON_AddNumberToObject(w, "sprintRadius", p->wheel.sprint_radius);
    cJSON_AddStringToObject(w, "up", tm_key_name(p->wheel.up));
    cJSON_AddStringToObject(w, "down", tm_key_name(p->wheel.down));
    cJSON_AddStringToObject(w, "left", tm_key_name(p->wheel.left));
    cJSON_AddStringToObject(w, "right", tm_key_name(p->wheel.right));
    cJSON_AddStringToObject(w, "sprint", tm_key_name(p->wheel.sprint));
    cJSON_AddStringToObject(w, "sprintMode", p->wheel.sprint_mode ? "toggle" : "hold");

    cJSON *v = cJSON_AddObjectToObject(root, "view");
    cJSON_AddBoolToObject(v, "enabled", p->view.enabled);
    add_xy(v, "center", p->view.center);
    cJSON_AddNumberToObject(v, "w", p->view.width);
    cJSON_AddNumberToObject(v, "h", p->view.height);
    cJSON_AddNumberToObject(v, "sensX", p->view.sens_x);
    cJSON_AddNumberToObject(v, "sensY", p->view.sens_y);
    cJSON_AddNumberToObject(v, "releaseMs", p->view.release_ms);
    cJSON_AddStringToObject(v, "activate", p->view.activate == TM_VIEW_ALWAYS ? "always" : "button");
    if (p->view.activate_src == TM_SRC_MOUSE) {
        cJSON_AddStringToObject(v, "activateKey", tm_mouse_name(p->view.activate_code));
    } else {
        cJSON_AddStringToObject(v, "activateKey", tm_key_name(p->view.activate_code));
    }

    cJSON *keys = cJSON_AddArrayToObject(root, "keys");
    for (int i = 0; i < p->n_bindings; i++) {
        const tm_binding_t *b = &p->bindings[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "key", b->name);
        cJSON_AddNumberToObject(o, "x", b->pos.x);
        cJSON_AddNumberToObject(o, "y", b->pos.y);
        cJSON_AddNumberToObject(o, "radius", b->radius);
        cJSON_AddStringToObject(o, "mode", b->mode == TM_MODE_HOLD ? "hold" : "tap");
        cJSON_AddNumberToObject(o, "holdMs", b->hold_ms);
        cJSON_AddNumberToObject(o, "repeatMs", b->repeat_ms);
        cJSON_AddNumberToObject(o, "priority", b->priority);
        cJSON_AddItemToArray(keys, o);
    }

    cJSON *r = cJSON_AddObjectToObject(root, "rapid");
    cJSON_AddBoolToObject(r, "enabled", p->rapid.enabled);
    cJSON_AddNumberToObject(r, "intervalMs", p->rapid.interval_ms);
    cJSON_AddNumberToObject(r, "pressMs", p->rapid.press_ms);
    cJSON_AddStringToObject(r, "toggle",
        p->rapid.toggle_src == TM_SRC_MOUSE ? tm_mouse_name(p->rapid.toggle_code)
                                            : tm_key_name(p->rapid.toggle_code));

    cJSON *rc = cJSON_AddObjectToObject(root, "recoil");
    cJSON_AddBoolToObject(rc, "enabled", p->recoil.enabled);
    cJSON_AddNumberToObject(rc, "strength", p->recoil.strength);
    cJSON_AddStringToObject(rc, "hold",
        p->recoil.hold_src == TM_SRC_MOUSE ? tm_mouse_name(p->recoil.hold_code)
                                           : tm_key_name(p->recoil.hold_code));

    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

int tm_config_from_json(const char *json, size_t len, tm_config_t *out,
                        char *err, size_t err_len)
{
    if (!json || !out) { set_err(err, err_len, "empty body"); return -1; }
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        set_err(err, err_len, "config must be a JSON object");
        return -1;
    }
    tm_config_t c;
    tm_default_config(&c);

    const char *target = get_str(root, "target", c.target == TM_TARGET_IOS ? "ios" : "android");
    c.target = strcmp(target, "ios") == 0 ? TM_TARGET_IOS : TM_TARGET_ANDROID;
    c.polling_hz = (uint16_t)get_int(root, "pollingHz", c.polling_hz);
    if (c.polling_hz < 125) c.polling_hz = 125;
    if (c.polling_hz > 1000) c.polling_hz = 1000;
    {
        char kb[24];
        const char *pk = key_name_or(root, "pointerToggleKey", "F8", kb, sizeof(kb));
        c.pointer_toggle_key = tm_key_from_name(pk);
        if (c.pointer_toggle_key == TM_KEY_NONE) c.pointer_toggle_key = 0x41;
    }
    const char *ap = get_str(root, "activeProfile", c.active_profile);
    snprintf(c.active_profile, sizeof(c.active_profile), "%s", ap);

    c.ios_native_cursor = get_bool(root, "iosNativeCursor", c.ios_native_cursor);
    c.ios_touch = get_bool(root, "iosTouch", c.ios_touch);
    c.ios_max_contacts = (uint8_t)get_int(root, "iosMaxContacts", c.ios_max_contacts);
    if (c.ios_max_contacts < 1) c.ios_max_contacts = 1;
    if (c.ios_max_contacts > 10) c.ios_max_contacts = 10;
    c.ios_sensitivity = get_num(root, "iosSensitivity", c.ios_sensitivity);

    const cJSON *wifi = cJSON_GetObjectItemCaseSensitive(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        snprintf(c.wifi_ssid, sizeof(c.wifi_ssid), "%s",
                 get_str(wifi, "ssid", c.wifi_ssid));
        const char *pass = get_str(wifi, "password", NULL);
        if (pass) snprintf(c.wifi_password, sizeof(c.wifi_password), "%s", pass);
        c.wifi_channel = (uint8_t)get_int(wifi, "channel", c.wifi_channel);
    }

    if (c.wifi_ssid[0] == '\0') {
        cJSON_Delete(root);
        set_err(err, err_len, "wifi.ssid is empty");
        return -1;
    }
    if (strlen(c.wifi_password) > 0 && strlen(c.wifi_password) < 8) {
        cJSON_Delete(root);
        set_err(err, err_len, "wifi.password must be empty or >= 8 chars");
        return -1;
    }
    if (c.wifi_channel < 1 || c.wifi_channel > 13) c.wifi_channel = 6;
    cJSON_Delete(root);
    *out = c;
    return 0;
}

char *tm_config_to_json(const tm_config_t *cfg)
{
    if (!cfg) return NULL;
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;
    cJSON_AddNumberToObject(root, "schema", 1);
    cJSON_AddStringToObject(root, "target", cfg->target == TM_TARGET_IOS ? "ios" : "android");
    cJSON_AddNumberToObject(root, "pollingHz", cfg->polling_hz);
    cJSON_AddStringToObject(root, "pointerToggleKey", tm_key_name(cfg->pointer_toggle_key));
    cJSON_AddStringToObject(root, "activeProfile", cfg->active_profile);
    cJSON_AddBoolToObject(root, "iosNativeCursor", cfg->ios_native_cursor);
    cJSON_AddBoolToObject(root, "iosTouch", cfg->ios_touch);
    cJSON_AddNumberToObject(root, "iosMaxContacts", cfg->ios_max_contacts);
    cJSON_AddNumberToObject(root, "iosSensitivity", cfg->ios_sensitivity);
    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", cfg->wifi_ssid);
    cJSON_AddStringToObject(wifi, "password", cfg->wifi_password);
    cJSON_AddNumberToObject(wifi, "channel", cfg->wifi_channel);
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}
