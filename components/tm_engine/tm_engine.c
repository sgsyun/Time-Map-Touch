/**
 * @file tm_engine.c
 * @brief 映射引擎实现
 *
 * Android 与 iOS 触屏模式共用绝对触点输出；iOS 触屏依赖系统
 * “辅助功能 → 缩放”开关（实测行为，非 Apple 公开 API）。
 */
#include "tm_engine.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <string.h>
#include <math.h>

#define TAG "tm_engine"
#define SLOT_NONE (-1)

static inline void lock_engine(tm_engine_t *e)
{
    if (e && e->lock) xSemaphoreTakeRecursive((SemaphoreHandle_t)e->lock, portMAX_DELAY);
}

static inline void unlock_engine(tm_engine_t *e)
{
    if (e && e->lock) xSemaphoreGiveRecursive((SemaphoreHandle_t)e->lock);
}

static bool key_is_down(const tm_engine_t *e, uint8_t usage)
{
    return usage != TM_KEY_NONE && ((e->in.keys[usage >> 3] >> (usage & 7)) & 1u);
}

/** 当前目标是否走绝对触摸输出（Android / iOS 混合身份）。 */
static bool uses_touch(const tm_engine_t *e)
{
    return e->target == TM_TARGET_ANDROID || e->target == TM_TARGET_IOS;
}

/** Android / iOS 混合模式：鼠标移动直接送 USB 鼠标，而不是转成视角触点。 */
static bool pointer_mode_active(const tm_engine_t *e)
{
    return (e->target == TM_TARGET_ANDROID || e->target == TM_TARGET_IOS) &&
           e->pointer_mode;
}

static void release_owner(tm_engine_t *e, uint8_t owner);

/** 切换指针/视角模式；调用方持锁。 */
static bool pointer_toggle_locked(tm_engine_t *e)
{
    if (e->target != TM_TARGET_ANDROID && e->target != TM_TARGET_IOS) return false;
    e->pointer_mode = !e->pointer_mode;
    e->pointer_toggle_prev = false;
    for (uint8_t i = 0; i < e->profile.n_bindings; i++) {
        if (e->profile.bindings[i].src == TM_SRC_MOUSE) {
            release_owner(e, (uint8_t)(i + 1));
            e->prev_bind[i] = false;
        }
    }
    release_owner(e, TM_ENGINE_OWNER_VIEW);
    e->view_active = false;
    e->view_recentering = false;
    e->in.dx = e->in.dy = 0;
    return true;
}

static void key_set(tm_engine_t *e, uint8_t usage, bool down)
{
    if (usage == TM_KEY_NONE) return;
    if (down) e->in.keys[usage >> 3] |= (uint8_t)(1u << (usage & 7));
    else      e->in.keys[usage >> 3] &= (uint8_t)~(1u << (usage & 7));
}

static bool button_is_down(const tm_engine_t *e, uint8_t btn)
{
    if (btn >= TM_BTN_COUNT) return false;
    if (btn == TM_BTN_LEFT && e->rapid_on && e->rapid_phase) return true;
    return (e->in.mouse_buttons >> btn) & 1u;
}

static bool source_is_down(const tm_engine_t *e, uint8_t src, uint8_t code)
{
    return src == TM_SRC_MOUSE ? button_is_down(e, code) : key_is_down(e, code);
}

static int find_owner(const tm_engine_t *e, uint8_t owner)
{
    for (int i = 0; i < TM_MAX_CONTACTS; i++) {
        if (e->slots[i].used && e->slots[i].owner == owner) return i;
    }
    return SLOT_NONE;
}

static void release_owner(tm_engine_t *e, uint8_t owner)
{
    int i = find_owner(e, owner);
    if (i != SLOT_NONE) e->slots[i].used = false;
}

static int acquire_slot(tm_engine_t *e, uint8_t owner, uint8_t priority,
                        float x, float y, uint32_t until_ms)
{
    int idx = find_owner(e, owner);
    if (idx != SLOT_NONE) {
        e->slots[idx].x = tm_clampf(x, 0.0f, 1.0f);
        e->slots[idx].y = tm_clampf(y, 0.0f, 1.0f);
        e->slots[idx].until_ms = until_ms;
        return idx;
    }

    idx = SLOT_NONE;
    for (int i = 0; i < e->contact_limit; i++) {
        if (!e->slots[i].used) { idx = i; break; }
    }
    if (idx == SLOT_NONE) {
        int victim = -1;
        uint8_t lowest = 255;
        for (int i = 0; i < e->contact_limit; i++) {
            if (e->slots[i].used && e->slots[i].priority < lowest) {
                lowest = e->slots[i].priority;
                victim = i;
            }
        }
        if (victim >= 0 && priority > lowest) {
            idx = victim;
            e->evictions++;
        } else {
            return SLOT_NONE;
        }
    }

    e->slots[idx].used = true;
    e->slots[idx].owner = owner;
    e->slots[idx].priority = priority;
    /* 固定用槽位号作为 Contact ID（0..N-1）；复用 ID 让 iOS 把新按下
     * 当成同一触点的移动，而不是不断新增触点直至占满上限。 */
    e->slots[idx].cid = (uint8_t)idx;
    e->slots[idx].x = tm_clampf(x, 0.0f, 1.0f);
    e->slots[idx].y = tm_clampf(y, 0.0f, 1.0f);
    e->slots[idx].until_ms = until_ms;
    return idx;
}

static void move_slot(tm_engine_t *e, uint8_t owner, float x, float y)
{
    int idx = find_owner(e, owner);
    if (idx == SLOT_NONE) return;
    e->slots[idx].x = tm_clampf(x, 0.0f, 1.0f);
    e->slots[idx].y = tm_clampf(y, 0.0f, 1.0f);
}

static bool is_wheel_key(const tm_profile_t *p, uint8_t usage)
{
    return p->wheel.enabled && usage != TM_KEY_NONE &&
           (usage == p->wheel.up || usage == p->wheel.down ||
            usage == p->wheel.left || usage == p->wheel.right ||
            usage == p->wheel.sprint);
}

static bool is_binding_key(const tm_profile_t *p, uint8_t src, uint8_t code)
{
    for (uint8_t i = 0; i < p->n_bindings; i++) {
        if (p->bindings[i].src == src && p->bindings[i].code == code) return true;
    }
    return false;
}

static void rotate_out(uint16_t rotation, float *x, float *y)
{
    float nx = *x, ny = *y;
    switch (rotation) {
    case 90:  nx = *y;       ny = 1.0f - *x; break;
    case 180: nx = 1.0f - *x; ny = 1.0f - *y; break;
    case 270: nx = 1.0f - *y; ny = *x;       break;
    default: break;
    }
    *x = tm_clampf(nx, 0.0f, 1.0f);
    *y = tm_clampf(ny, 0.0f, 1.0f);
}

static void fill_touch_report(tm_engine_t *e, tm_report_t *out)
{
    uint8_t n = 0;
    uint8_t limit = e->contact_limit;
    if (limit > TM_MAX_CONTACTS) limit = TM_MAX_CONTACTS;
    for (int i = 0; i < limit; i++) {
        if (!e->slots[i].used) continue;
        float x = e->slots[i].x, y = e->slots[i].y;
        rotate_out(e->profile.rotation, &x, &y);
        out->touches[n].id = e->slots[i].cid;  /* 每个槽位固定 ID，避免触点顺序变化时“滑到另一个点” */
        out->touches[n].x = (uint16_t)(tm_clampf(x, 0.0f, 1.0f) * 32767.0f + 0.5f);
        out->touches[n].y = (uint16_t)(tm_clampf(y, 0.0f, 1.0f) * 32767.0f + 0.5f);
        n++;
    }
    out->touch_count = n;
}

/** 计算 6KRO 键盘报文 */
static void fill_keyboard(tm_engine_t *e, tm_report_t *out, bool android_touch)
{
    memset(out->keyboard, 0, 8);
    /* 映射模式只允许已映射键进入触摸；未设置键不向手机透传键盘。 */
    if (android_touch) return;
    uint8_t mods = 0;
    uint8_t keys[6] = {0};
    uint8_t kn = 0;

    for (int usage = 4; usage < 256; usage++) {
        if (!key_is_down(e, (uint8_t)usage)) continue;
        if (android_touch) {
            if (is_wheel_key(&e->profile, (uint8_t)usage)) continue;
            if (is_binding_key(&e->profile, TM_SRC_KEY, (uint8_t)usage)) continue;
        }
        if (e->profile.rapid.enabled && e->profile.rapid.toggle_src == TM_SRC_KEY &&
            usage == e->profile.rapid.toggle_code) continue;
        if (e->profile.recoil.enabled && e->profile.recoil.hold_src == TM_SRC_KEY &&
            usage == e->profile.recoil.hold_code) continue;
        if (usage >= 0xE0 && usage <= 0xE7) {
            mods |= (uint8_t)(1u << (usage - 0xE0));
        } else if (usage >= 0x04 && usage <= 0x65 && kn < 6) {
            keys[kn++] = (uint8_t)usage;
        }
    }
    out->keyboard[0] = mods;
    for (int i = 0; i < 6; i++) out->keyboard[2 + i] = keys[i];
}

static void update_wheel(tm_engine_t *e, uint32_t now_ms)
{
    if (!uses_touch(e) || !e->profile.wheel.enabled) {
        release_owner(e, TM_ENGINE_OWNER_WHEEL);
        return;
    }
    const tm_wheel_cfg_t *w = &e->profile.wheel;
    int ix = (key_is_down(e, w->right) ? 1 : 0) - (key_is_down(e, w->left) ? 1 : 0);
    int iy = (key_is_down(e, w->down) ? 1 : 0) - (key_is_down(e, w->up) ? 1 : 0);

    bool sprint_now = w->sprint != TM_KEY_NONE && key_is_down(e, w->sprint);
    if (w->sprint_mode == 1) {
        if (sprint_now && !e->prev_sprint) e->sprint_latched = !e->sprint_latched;
        sprint_now = e->sprint_latched;
    }
    e->prev_sprint = sprint_now;

    if (ix == 0 && iy == 0) {
        release_owner(e, TM_ENGINE_OWNER_WHEEL);
        return;
    }

    float fx = (float)ix, fy = (float)iy;
    float len = sqrtf(fx * fx + fy * fy);
    if (len > 0.001f) { fx /= len; fy /= len; }
    float radius = sprint_now ? w->sprint_radius : w->radius;
    float x = w->center.x + fx * radius;
    float y = w->center.y + fy * radius;
    acquire_slot(e, TM_ENGINE_OWNER_WHEEL, 70, x, y, 0);
    (void)now_ms;
}

static void update_bindings(tm_engine_t *e, uint32_t now_ms)
{
    if (!uses_touch(e)) {
        for (uint8_t i = 0; i < TM_MAX_BINDINGS; i++) {
            release_owner(e, (uint8_t)(i + 1));
            e->prev_bind[i] = false;
        }
        return;
    }

    for (uint8_t i = 0; i < e->profile.n_bindings; i++) {
        const tm_binding_t *b = &e->profile.bindings[i];
        uint8_t owner = (uint8_t)(i + 1);
        bool down = source_is_down(e, b->src, b->code);

        /* 指针模式下鼠标按键直接送系统，不再转成触摸绑定。 */
        if (pointer_mode_active(e) && b->src == TM_SRC_MOUSE) down = false;

        /* 与 WASD 轮盘冲突的键盘绑定直接跳过：轮盘优先。 */
        if (b->src == TM_SRC_KEY && is_wheel_key(&e->profile, b->code)) down = false;

        if (down && !e->prev_bind[i]) {
            uint16_t pr16 = (uint16_t)(20u + b->priority);
            uint8_t pr = pr16 > 255u ? 255u : (uint8_t)pr16;
            uint32_t until = b->mode == TM_MODE_TAP ? now_ms + (b->hold_ms ? b->hold_ms : 45) : 0;
            acquire_slot(e, owner, pr, b->pos.x, b->pos.y, until);
            e->bind_next[i] = now_ms + (b->repeat_ms ? b->repeat_ms : 0xFFFFFFFFu);
        } else if (!down && e->prev_bind[i]) {
            if (b->mode == TM_MODE_HOLD) release_owner(e, owner);
            e->bind_next[i] = 0;
        } else if (down && b->repeat_ms > 0 && now_ms >= e->bind_next[i]) {
            release_owner(e, owner);
            uint32_t until = now_ms + (b->hold_ms ? b->hold_ms : 45);
            uint16_t pr16 = (uint16_t)(20u + b->priority);
            acquire_slot(e, owner, pr16 > 255u ? 255u : (uint8_t)pr16,
                         b->pos.x, b->pos.y, until);
            e->bind_next[i] = now_ms + b->repeat_ms;
        }
        e->prev_bind[i] = down;
    }
    /* 清理被删除的绑定 */
    for (uint8_t i = e->profile.n_bindings; i < TM_MAX_BINDINGS; i++) {
        if (e->prev_bind[i]) release_owner(e, (uint8_t)(i + 1));
        e->prev_bind[i] = false;
    }
}

static void update_rapid(tm_engine_t *e, uint32_t now_ms)
{
    if (!e->profile.rapid.enabled) {
        e->rapid_on = false;
        e->rapid_phase = false;
        return;
    }
    bool toggle = source_is_down(e, e->profile.rapid.toggle_src, e->profile.rapid.toggle_code);
    if (toggle && !e->rapid_prev) e->rapid_on = !e->rapid_on;
    e->rapid_prev = toggle;

    if (!e->rapid_on) {
        e->rapid_phase = false;
        return;
    }
    uint16_t interval = e->profile.rapid.interval_ms ? e->profile.rapid.interval_ms : 90;
    uint16_t press = e->profile.rapid.press_ms ? e->profile.rapid.press_ms : 35;
    if (now_ms >= e->rapid_next_ms) {
        e->rapid_phase = !e->rapid_phase;
        e->rapid_next_ms = now_ms + (e->rapid_phase ? press : (uint16_t)(interval > press ? interval - press : 20));
    }
}

static void update_view(tm_engine_t *e, uint32_t now_ms, tm_report_t *out)
{
    const tm_view_cfg_t *v = &e->profile.view;
    int32_t dx = e->in.dx, dy = e->in.dy;
    e->in.dx = e->in.dy = 0;

    if (pointer_mode_active(e)) {
        release_owner(e, TM_ENGINE_OWNER_VIEW);
        e->view_active = false;
        e->view_recentering = false;
        float sx = v->enabled ? v->sens_x : 1.0f;
        float sy = v->enabled ? v->sens_y : 1.0f;
        float scale = (e->target == TM_TARGET_IOS) ? e->ios_sensitivity : 1.0f;
        out->mouse_dx = (int16_t)tm_clampi((int32_t)((float)dx * sx * scale), -32000, 32000);
        out->mouse_dy = (int16_t)tm_clampi((int32_t)((float)dy * sy * scale), -32000, 32000);
        return;
    }

    bool control = v->enabled;
    if (control && v->activate == TM_VIEW_BUTTON) {
        control = source_is_down(e, v->activate_src, v->activate_code);
    }
    if (!control) {
        release_owner(e, TM_ENGINE_OWNER_VIEW);
        e->view_active = false;
        e->view_recentering = false;
        return;
    }

    /* 触点预算可能淘汰视角触点；淘汰后必须重新申请。 */
    if (e->view_active && find_owner(e, TM_ENGINE_OWNER_VIEW) == SLOT_NONE) {
        e->view_active = false;
        e->view_recentering = false;
    }

    bool moved = (dx != 0 || dy != 0);
    if (moved) {
        if (!e->view_active && !e->view_recentering) {
            acquire_slot(e, TM_ENGINE_OWNER_VIEW, 60, v->center.x, v->center.y, 0);
            e->view_active = true;
            e->view_x = v->center.x;
            e->view_y = v->center.y;
        }
        if (e->view_recentering && now_ms >= e->view_recenter_at_ms) {
            acquire_slot(e, TM_ENGINE_OWNER_VIEW, 60, v->center.x, v->center.y, 0);
            e->view_active = true;
            e->view_recentering = false;
            e->view_x = v->center.x;
            e->view_y = v->center.y;
        }
        if (e->view_active) {
            /* iOS 触摸更新幅度偏小，使用更大的基础增益；Android 保持原值。 */
            float gain = (e->target == TM_TARGET_IOS) ? 0.00035f : 0.00008f;
            e->view_x += (float)dx * v->sens_x * gain;
            e->view_y += (float)dy * v->sens_y * gain;
            float half_w = v->width * 0.5f, half_h = v->height * 0.5f;
            float minx = v->center.x - half_w, maxx = v->center.x + half_w;
            float miny = v->center.y - half_h, maxy = v->center.y + half_h;
            /* 到边只夹住坐标，保持同一触点按住；抬指/回中会让 iOS 把轨迹拆成点击。 */
            e->view_x = tm_clampf(e->view_x, minx, maxx);
            e->view_y = tm_clampf(e->view_y, miny, maxy);
            move_slot(e, TM_ENGINE_OWNER_VIEW, e->view_x, e->view_y);
            e->view_last_move_ms = now_ms;
        }
    }

    if (e->view_active && v->release_ms > 0 &&
        now_ms - e->view_last_move_ms > v->release_ms &&
        v->activate != TM_VIEW_BUTTON) {
        release_owner(e, TM_ENGINE_OWNER_VIEW);
        e->view_active = false;
    }
}

static void update_recoil(tm_engine_t *e, uint32_t now_ms, tm_report_t *out)
{
    if (!e->profile.recoil.enabled) return;
    if (!source_is_down(e, e->profile.recoil.hold_src, e->profile.recoil.hold_code)) return;
    uint32_t dt = now_ms - e->last_tick_ms;
    if (dt == 0) return;
    if (dt > 50) dt = 50;
    float d = e->profile.recoil.strength * ((float)dt / 1000.0f);
    if (pointer_mode_active(e)) {
        int32_t my = out->mouse_dy + (int32_t)(d * 2000.0f);
        out->mouse_dy = (int16_t)tm_clampi(my, -32000, 32000);
    } else if (e->view_active) {
        e->view_y = tm_clampf(e->view_y + d,
                              e->profile.view.center.y - e->profile.view.height * 0.5f,
                              e->profile.view.center.y + e->profile.view.height * 0.5f);
        move_slot(e, TM_ENGINE_OWNER_VIEW, e->view_x, e->view_y);
    }
}

void tm_engine_init(tm_engine_t *e)
{
    if (!e) return;
    memset(e, 0, sizeof(*e));
    e->lock = xSemaphoreCreateRecursiveMutex();
    e->tick_ms = 2;
    e->target = TM_TARGET_ANDROID;
    e->ios_native_cursor = true;
    e->ios_touch = true;
    e->pointer_mode = false;
    e->pointer_toggle_prev = false;
    e->contact_limit = TM_MAX_CONTACTS;
    e->ios_sensitivity = 1.0f;
    e->next_cid = 1;
    tm_default_profile(&e->profile);
}

void tm_engine_set_profile(tm_engine_t *e, const tm_profile_t *p)
{
    if (!e || !p) return;
    lock_engine(e);
    e->profile = *p;
    e->profile.n_bindings = p->n_bindings > TM_MAX_BINDINGS ? TM_MAX_BINDINGS : p->n_bindings;
    memset(e->prev_bind, 0, sizeof(e->prev_bind));
    memset(e->bind_next, 0, sizeof(e->bind_next));
    e->view_active = false;
    e->view_recentering = false;
    e->rapid_on = false;
    e->rapid_phase = false;
    e->sprint_latched = false;
    e->prev_sprint = false;
    for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
    unlock_engine(e);
}

void tm_engine_get_profile(tm_engine_t *e, tm_profile_t *out)
{
    if (!e || !out) return;
    lock_engine(e);
    *out = e->profile;
    unlock_engine(e);
}

void tm_engine_set_target(tm_engine_t *e, uint8_t target)
{
    if (!e) return;
    lock_engine(e);
    e->target = target == TM_TARGET_IOS ? TM_TARGET_IOS : TM_TARGET_ANDROID;
    e->pointer_mode = false;
    e->pointer_toggle_prev = false;
    for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
    e->view_active = false;
    e->view_recentering = false;
    unlock_engine(e);
}

void tm_engine_set_ios(tm_engine_t *e, bool native_cursor, bool touch_mode,
                       uint8_t max_contacts, float sensitivity)
{
    if (!e) return;
    (void)native_cursor;
    (void)touch_mode;
    lock_engine(e);
    e->pointer_mode = false;
    e->pointer_toggle_prev = false;
    if (max_contacts < 1) max_contacts = 1;
    if (max_contacts > TM_MAX_CONTACTS) max_contacts = TM_MAX_CONTACTS;
    e->contact_limit = max_contacts;
    e->ios_sensitivity = tm_clampf(sensitivity, 0.1f, 5.0f);
    for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
    e->view_active = false;
    e->view_recentering = false;
    unlock_engine(e);
}

void tm_engine_set_rate(tm_engine_t *e, uint32_t hz)
{
    if (!e) return;
    if (hz < 50) hz = 50;
    if (hz > 1000) hz = 1000;
    lock_engine(e);
    e->tick_ms = 1000 / hz;
    if (e->tick_ms == 0) e->tick_ms = 1;
    unlock_engine(e);
}

void tm_engine_key(tm_engine_t *e, uint8_t usage, bool down)
{
    if (!e) return;
    lock_engine(e);
    /* F8：在 Android 触屏模式下切换“鼠标指针 / 游戏视角”。 */
    if (usage == 0x41) {
        if (down && !e->pointer_toggle_prev) pointer_toggle_locked(e);
        e->pointer_toggle_prev = down;
        unlock_engine(e);
        return;
    }
    key_set(e, usage, down);
    unlock_engine(e);
}

void tm_engine_mouse_move(tm_engine_t *e, int16_t dx, int16_t dy)
{
    if (!e) return;
    lock_engine(e);
    e->in.dx += dx;
    e->in.dy += dy;
    if (e->in.dx > 32000) e->in.dx = 32000;
    if (e->in.dx < -32000) e->in.dx = -32000;
    if (e->in.dy > 32000) e->in.dy = 32000;
    if (e->in.dy < -32000) e->in.dy = -32000;
    unlock_engine(e);
}

void tm_engine_mouse_buttons(tm_engine_t *e, uint8_t buttons)
{
    if (!e) return;
    lock_engine(e);
    e->in.mouse_buttons = buttons;
    unlock_engine(e);
}

void tm_engine_wheel(tm_engine_t *e, int8_t delta)
{
    if (!e) return;
    lock_engine(e);
    e->in.wheel = delta;
    unlock_engine(e);
}

void tm_engine_tick(tm_engine_t *e, uint32_t now_ms, tm_report_t *out)
{
    if (!e || !out) return;
    memset(out, 0, sizeof(*out));
    lock_engine(e);

    e->ticks++;
    e->last_tick_ms = now_ms;

    if (e->paused) {
        for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
        e->in.dx = e->in.dy = 0;
        e->in.wheel = 0;
        e->view_active = false;
        fill_touch_report(e, out);
        unlock_engine(e);
        return;
    }

    /* 处理 tap 超时 */
    for (int i = 0; i < TM_MAX_CONTACTS; i++) {
        if (e->slots[i].used && e->slots[i].until_ms &&
            (int32_t)(now_ms - e->slots[i].until_ms) >= 0) {
            e->slots[i].used = false;
        }
    }

    update_rapid(e, now_ms);
    update_wheel(e, now_ms);
    update_bindings(e, now_ms);
    update_view(e, now_ms, out);
    update_recoil(e, now_ms, out);

    /* 鼠标按钮：触摸输出模式下，已被绑定消费的按钮不再透传；
     * 指针模式 / iOS 原生光标模式保留全部鼠标按钮。 */
    uint8_t buttons = e->in.mouse_buttons;
    if (e->rapid_on && e->rapid_phase) buttons |= (uint8_t)(1u << TM_BTN_LEFT);
    bool touch_mode = uses_touch(e);
    bool pointer = pointer_mode_active(e);
    if (touch_mode && !pointer) {
        for (uint8_t i = 0; i < TM_BTN_COUNT; i++) {
            if (is_binding_key(&e->profile, TM_SRC_MOUSE, i)) {
                buttons &= (uint8_t)~(1u << i);
            }
        }
        out->mouse_dx = 0;
        out->mouse_dy = 0;
        out->wheel = 0;
        e->in.wheel = 0;
    } else {
        out->wheel = e->in.wheel;
        e->in.wheel = 0;
    }
    out->mouse_buttons = buttons;

    fill_keyboard(e, out, touch_mode);
    fill_touch_report(e, out);

    unlock_engine(e);
}

void tm_engine_reset(tm_engine_t *e)
{
    if (!e) return;
    lock_engine(e);
    memset(e->in.keys, 0, sizeof(e->in.keys));
    e->in.mouse_buttons = 0;
    e->in.dx = e->in.dy = 0;
    e->in.wheel = 0;
    for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
    e->view_active = false;
    e->view_recentering = false;
    e->rapid_on = false;
    e->rapid_phase = false;
    e->sprint_latched = false;
    e->prev_sprint = false;
    e->pointer_mode = false;
    e->pointer_toggle_prev = false;
    memset(e->prev_bind, 0, sizeof(e->prev_bind));
    memset(e->bind_next, 0, sizeof(e->bind_next));
    unlock_engine(e);
}

void tm_engine_set_paused(tm_engine_t *e, bool paused)
{
    if (!e) return;
    lock_engine(e);
    e->paused = paused;
    if (paused) {
        memset(e->in.keys, 0, sizeof(e->in.keys));
        e->in.mouse_buttons = 0;
        e->in.dx = e->in.dy = 0;
        for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
        e->view_active = false;
    }
    unlock_engine(e);
}

void tm_engine_toggle_pause(tm_engine_t *e)
{
    if (!e) return;
    lock_engine(e);
    e->paused = !e->paused;
    if (e->paused) {
        memset(e->in.keys, 0, sizeof(e->in.keys));
        e->in.mouse_buttons = 0;
        e->in.dx = e->in.dy = 0;
        for (int i = 0; i < TM_MAX_CONTACTS; i++) e->slots[i].used = false;
        e->view_active = false;
    }
    unlock_engine(e);
}

bool tm_engine_toggle_pointer(tm_engine_t *e)
{
    if (!e) return false;
    lock_engine(e);
    bool ok = pointer_toggle_locked(e);
    unlock_engine(e);
    return ok;
}

void tm_engine_get_stats(tm_engine_t *e, tm_engine_stats_t *out)
{
    if (!e || !out) return;
    lock_engine(e);
    memset(out, 0, sizeof(*out));
    out->ticks = e->ticks;
    out->paused = e->paused;
    out->target = e->target;
    out->bindings = e->profile.n_bindings;
    out->evictions = e->evictions;
    out->pointer_mode = e->pointer_mode;
    out->pointer_supported = (e->target == TM_TARGET_ANDROID || e->target == TM_TARGET_IOS);
    for (int i = 0; i < TM_MAX_CONTACTS; i++) if (e->slots[i].used) out->touch_count++;
    unlock_engine(e);
}
