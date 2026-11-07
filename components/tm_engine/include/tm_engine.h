/**
 * @file tm_engine.h
 * @brief 时光映射引擎：把键盘/鼠标状态变成触摸/鼠标/键盘 HID 输出
 *
 * 引擎是纯状态机，所有公开接口内部加递归锁，可被链路任务、
 * Web/API 任务和 tick 任务并发调用。
 */
#ifndef TM_ENGINE_H
#define TM_ENGINE_H

#include "tm_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TM_ENGINE_OWNER_WHEEL   250
#define TM_ENGINE_OWNER_VIEW    251
#define TM_ENGINE_OWNER_RAPID   252
#define TM_ENGINE_OWNER_MAX     253

typedef struct {
    uint32_t ticks;
    uint8_t  touch_count;
    bool     paused;
    uint8_t  target;
    uint8_t  bindings;
    uint32_t evictions;
    bool     link_paused;
    bool     pointer_mode;
    bool     pointer_supported;
} tm_engine_stats_t;

typedef struct {
    /* 运行时触点 */
    struct {
        bool     used;
        uint8_t  owner;
        uint8_t  cid;
        uint8_t  priority;
        float    x, y;
        uint16_t width, height;
        uint32_t until_ms;   /* 0 = 保持到松手 */
    } slots[TM_MAX_CONTACTS];

    /* 输入状态 */
    struct {
        uint8_t keys[32];    /* 256 bit */
        uint8_t mouse_buttons;
        int32_t dx, dy;
        int8_t  wheel;
    } in;

    tm_profile_t profile;
    uint8_t  target;
    uint8_t  pointer_toggle_key;
    bool     ios_native_cursor;
    bool     ios_touch;
    bool     pointer_mode;
    bool     pointer_toggle_prev;
    uint8_t  contact_limit;
    float    ios_sensitivity;
    uint32_t tick_ms;
    bool     paused;

    bool     prev_bind[TM_MAX_BINDINGS];
    uint32_t bind_next[TM_MAX_BINDINGS];
    bool     prev_sprint;
    bool     sprint_latched;

    bool     view_active;
    float    view_x, view_y;
    float    view_reset_x, view_reset_y;
    uint32_t view_last_move_ms;
    uint32_t view_acquired_ms;
    uint32_t view_hold_until_ms;
    bool     view_edge_pending;
    uint32_t view_edge_until_ms;
    bool     view_recentering;
    uint32_t view_recenter_at_ms;

    float    wheel_cur_x, wheel_cur_y;
    bool     wheel_human_active;
    uint32_t wheel_next_jitter_ms;
    float    wheel_jitter_x, wheel_jitter_y;

    bool     rapid_on;
    bool     rapid_prev;
    bool     rapid_phase;
    uint32_t rapid_next_ms;

    uint32_t ticks;
    uint32_t evictions;
    uint8_t  next_cid;
    uint8_t  view_next_cid;
    uint32_t last_tick_ms;
    void    *lock;
} tm_engine_t;

void tm_engine_init(tm_engine_t *e);
void tm_engine_set_profile(tm_engine_t *e, const tm_profile_t *p);
void tm_engine_get_profile(tm_engine_t *e, tm_profile_t *out);
void tm_engine_set_target(tm_engine_t *e, uint8_t target);
void tm_engine_set_ios(tm_engine_t *e, bool native_cursor, bool touch_mode,
                       uint8_t max_contacts, float sensitivity);
void tm_engine_set_rate(tm_engine_t *e, uint32_t hz);
void tm_engine_set_pointer_key(tm_engine_t *e, uint8_t usage);

void tm_engine_key(tm_engine_t *e, uint8_t usage, bool down);
void tm_engine_mouse_move(tm_engine_t *e, int16_t dx, int16_t dy);
void tm_engine_mouse_buttons(tm_engine_t *e, uint8_t buttons);
void tm_engine_wheel(tm_engine_t *e, int8_t delta);

void tm_engine_tick(tm_engine_t *e, uint32_t now_ms, tm_report_t *out);
void tm_engine_reset(tm_engine_t *e);
void tm_engine_set_paused(tm_engine_t *e, bool paused);
void tm_engine_toggle_pause(tm_engine_t *e);
bool tm_engine_toggle_pointer(tm_engine_t *e);
void tm_engine_get_stats(tm_engine_t *e, tm_engine_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TM_ENGINE_H */
