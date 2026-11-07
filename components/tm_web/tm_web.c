/**
 * @file tm_web.c
 * @brief WiFi SoftAP + HTTP 服务器 + WebUI + REST API
 *
 * 所有配置修改都会校验、落盘并尽量热应用；WiFi 参数修改需要重启。
 */
#include "tm_web.h"
#include "tm_store.h"
#include "tm_profile.h"
#include "tm_usbdev.h"
#include "tm_link.h"
#include "tm_core.h"

#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#define TAG "tm_web"

#ifndef CONFIG_TM_WEB_PORT
#define CONFIG_TM_WEB_PORT 80
#endif

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");
extern const uint8_t app_css_start[]    asm("_binary_app_css_start");
extern const uint8_t app_css_end[]      asm("_binary_app_css_end");
extern const uint8_t app_js_start[]     asm("_binary_app_js_start");
extern const uint8_t app_js_end[]       asm("_binary_app_js_end");

static httpd_handle_t s_server;
static tm_engine_t *s_engine;
static tm_config_t *s_cfg;
static esp_netif_t *s_ap_netif;
static uint32_t s_clients;
static char s_ip[16] = "192.168.4.1";
static bool s_wifi_started;

/* ------------------------------------------------------------------ */
/* 工具                                                               */
/* ------------------------------------------------------------------ */
static esp_err_t send_json(httpd_req_t *req, cJSON *root)
{
    if (!root) return httpd_resp_send_500(req);
    char *txt = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!txt) return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, txt);
    free(txt);
    return err;
}

static esp_err_t send_error(httpd_req_t *req, int code, const char *msg)
{
    httpd_resp_set_status(req, code == 400 ? "400 Bad Request" :
                               code == 404 ? "404 Not Found" :
                               code == 405 ? "405 Method Not Allowed" :
                               code == 409 ? "409 Conflict" :
                               code == 413 ? "413 Payload Too Large" :
                                             "500 Internal Server Error");
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "error", msg ? msg : "error");
    return send_json(req, o);
}

static int read_body(httpd_req_t *req, char **out)
{
    *out = NULL;
    int len = req->content_len;
    if (len <= 0 || len > 16384) return -1;
    char *buf = heap_caps_malloc((size_t)len + 1, MALLOC_CAP_8BIT);
    if (!buf) return -1;
    int got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r <= 0) {
            heap_caps_free(buf);
            return -1;
        }
        got += r;
    }
    buf[len] = '\0';
    *out = buf;
    return len;
}

static void copy_name(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) src = "";
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void url_decode(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    while (*src && n + 1 < cap) {
        if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char hex[3] = {src[1], src[2], 0};
            dst[n++] = (char)strtol(hex, NULL, 16);
            src += 3;
        } else if (*src == '+') {
            dst[n++] = ' ';
            src++;
        } else {
            dst[n++] = *src++;
        }
    }
    dst[n] = '\0';
}

static void get_ip(char *buf, size_t cap)
{
    if (!s_ap_netif) { snprintf(buf, cap, "192.168.4.1"); return; }
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
        esp_ip4addr_ntoa(&ip.ip, buf, (int)cap);
    } else {
        snprintf(buf, cap, "192.168.4.1");
    }
}

/* ------------------------------------------------------------------ */
/* 静态资源                                                           */
/* ------------------------------------------------------------------ */
static esp_err_t h_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)index_html_start,
                           (ssize_t)(index_html_end - index_html_start));
}

static esp_err_t h_css(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/css; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)app_css_start,
                           (ssize_t)(app_css_end - app_css_start));
}

static esp_err_t h_js(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/javascript; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)app_js_start,
                           (ssize_t)(app_js_end - app_js_start));
}

/* ------------------------------------------------------------------ */
/* 状态                                                               */
/* ------------------------------------------------------------------ */
static esp_err_t h_status(httpd_req_t *req)
{
    tm_engine_stats_t es;
    tm_usbdev_stats_t us;
    tm_link_stats_t ls;
    tm_engine_get_stats(s_engine, &es);
    us = tm_usbdev_get_stats();
    ls = tm_link_get_stats();

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "product", "TimeMapping");
    cJSON_AddStringToObject(root, "version", TM_VERSION);
    cJSON_AddStringToObject(root, "role", "main");
    cJSON_AddNumberToObject(root, "uptimeS", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(root, "freeHeap", (double)esp_get_free_heap_size());
    cJSON_AddStringToObject(root, "target", s_cfg->target == TM_TARGET_IOS ? "ios" : "android");
    cJSON_AddNumberToObject(root, "pollingHz", s_cfg->polling_hz);
    cJSON_AddStringToObject(root, "activeProfile", s_cfg->active_profile);

    cJSON *link = cJSON_AddObjectToObject(root, "link");
    cJSON_AddBoolToObject(link, "online", ls.online);
    cJSON_AddNumberToObject(link, "rxFrames", ls.rx_frames);
    cJSON_AddNumberToObject(link, "txFrames", ls.tx_frames);
    cJSON_AddNumberToObject(link, "crcErrors", ls.crc_errors);
    cJSON_AddNumberToObject(link, "badFrames", ls.bad_frames);
    cJSON_AddNumberToObject(link, "lastRxMs", ls.last_rx_ms);

    cJSON *usb = cJSON_AddObjectToObject(root, "usb");
    cJSON_AddBoolToObject(usb, "mounted", us.mounted);
    cJSON_AddNumberToObject(usb, "touchReports", us.touch_reports);
    cJSON_AddNumberToObject(usb, "mouseReports", us.mouse_reports);
    cJSON_AddNumberToObject(usb, "keyboardReports", us.keyboard_reports);
    cJSON_AddNumberToObject(usb, "sendErrors", us.send_errors);
    cJSON_AddNumberToObject(usb, "touchCount", us.last_touch_count);

    cJSON *eng = cJSON_AddObjectToObject(root, "engine");
    cJSON_AddNumberToObject(eng, "ticks", es.ticks);
    cJSON_AddBoolToObject(eng, "paused", es.paused);
    cJSON_AddNumberToObject(eng, "touchCount", es.touch_count);
    cJSON_AddNumberToObject(eng, "bindings", es.bindings);
    cJSON_AddNumberToObject(eng, "evictions", es.evictions);
    cJSON_AddBoolToObject(eng, "pointerMode", es.pointer_mode);
    cJSON_AddBoolToObject(eng, "pointerSupported", es.pointer_supported);

    uint32_t total = 0, used = 0;
    tm_store_storage_info(&total, &used);
    cJSON *storage = cJSON_AddObjectToObject(root, "storage");
    cJSON_AddNumberToObject(storage, "total", total);
    cJSON_AddNumberToObject(storage, "used", used);

    char ip[16];
    get_ip(ip, sizeof(ip));
    wifi_config_t wc = {0};
    esp_wifi_get_config(WIFI_IF_AP, &wc);
    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", (char *)wc.ap.ssid);
    cJSON_AddStringToObject(wifi, "ip", ip);
    cJSON_AddNumberToObject(wifi, "clients", s_clients);
    cJSON_AddBoolToObject(wifi, "up", s_wifi_started);

    return send_json(req, root);
}

/* ------------------------------------------------------------------ */
/* 配置                                                               */
/* ------------------------------------------------------------------ */
static esp_err_t h_config_get(httpd_req_t *req)
{
    char *json = tm_config_to_json(s_cfg);
    if (!json) return send_error(req, 500, "oom");
    cJSON *root = cJSON_Parse(json);
    free(json);
    if (!root) return send_error(req, 500, "config encode failed");
    cJSON *wifi = cJSON_GetObjectItemCaseSensitive(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        cJSON_DeleteItemFromObject(wifi, "password");
        cJSON_AddBoolToObject(wifi, "passwordSet",
                              s_cfg->wifi_password[0] != '\0');
    }
    return send_json(req, root);
}

static esp_err_t h_config_put(httpd_req_t *req)
{
    char *body = NULL;
    int len = read_body(req, &body);
    if (len < 0) return send_error(req, 400, "body too large or empty");

    cJSON *root = cJSON_ParseWithLength(body, (size_t)len);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        heap_caps_free(body);
        return send_error(req, 400, "invalid json");
    }

    /* 密码留空表示保持原密码，避免前端拿不到明文后误清空。 */
    cJSON *wifi = cJSON_GetObjectItemCaseSensitive(root, "wifi");
    if (cJSON_IsObject(wifi)) {
        cJSON *pw = cJSON_GetObjectItemCaseSensitive(wifi, "password");
        if (!cJSON_IsString(pw) || !pw->valuestring || pw->valuestring[0] == '\0') {
            cJSON_DeleteItemFromObject(wifi, "password");
            cJSON_AddStringToObject(wifi, "password", s_cfg->wifi_password);
        }
    }
    char *normalized = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    heap_caps_free(body);
    if (!normalized) return send_error(req, 500, "oom");

    tm_config_t nc;
    char err[128];
    if (tm_config_from_json(normalized, strlen(normalized), &nc, err, sizeof(err)) != 0) {
        free(normalized);
        return send_error(req, 400, err);
    }
    free(normalized);

    bool wifi_changed = strcmp(nc.wifi_ssid, s_cfg->wifi_ssid) != 0 ||
                        strcmp(nc.wifi_password, s_cfg->wifi_password) != 0 ||
                        nc.wifi_channel != s_cfg->wifi_channel;
    bool profile_changed = strcmp(nc.active_profile, s_cfg->active_profile) != 0;
    bool usb_profile_changed = (nc.target != s_cfg->target) ||
                               (nc.ios_touch != s_cfg->ios_touch) ||
                               (nc.ios_max_contacts != s_cfg->ios_max_contacts);

    if (tm_store_save_config(&nc) != ESP_OK) {
        return send_error(req, 500, "save config failed");
    }
    *s_cfg = nc;
    tm_engine_set_target(s_engine, s_cfg->target);
    tm_engine_set_ios(s_engine, s_cfg->ios_native_cursor, s_cfg->ios_touch,
                      s_cfg->target == TM_TARGET_IOS ? s_cfg->ios_max_contacts : TM_MAX_CONTACTS,
                      s_cfg->ios_sensitivity);
    tm_engine_set_rate(s_engine, s_cfg->polling_hz);
    tm_engine_set_pointer_key(s_engine, s_cfg->pointer_toggle_key);

    if (profile_changed) {
        tm_profile_t p;
        if (tm_store_load_profile(s_cfg->active_profile, &p) == ESP_OK) {
            tm_engine_set_profile(s_engine, &p);
        }
    }

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddBoolToObject(resp, "rebootRequired", wifi_changed || usb_profile_changed);
    if (wifi_changed && usb_profile_changed) {
        cJSON_AddStringToObject(resp, "rebootReason",
            "WiFi 和 iOS USB 身份均已修改；重启后新热点和 USB 描述符才会生效。");
    } else if (usb_profile_changed) {
        cJSON_AddStringToObject(resp, "rebootReason",
            "iOS 目标、触屏/光标模式或触点数已修改；重启后 USB 描述符和触点预算才会生效。");
    } else if (wifi_changed) {
        cJSON_AddStringToObject(resp, "rebootReason",
            "WiFi 参数已修改；重启后新热点才会生效。");
    }
    return send_json(req, resp);
}

/* ------------------------------------------------------------------ */
/* 方案                                                               */
/* ------------------------------------------------------------------ */
static esp_err_t h_profiles(httpd_req_t *req)
{
    char names[TM_MAX_PROFILES][TM_MAX_PROFILE_NAME];
    int n = tm_store_list_profiles(names, TM_MAX_PROFILES);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "active", s_cfg->active_profile);
    cJSON *arr = cJSON_AddArrayToObject(root, "profiles");
    for (int i = 0; i < n; i++) {
        cJSON_AddItemToArray(arr, cJSON_CreateString(names[i]));
    }
    return send_json(req, root);
}

/**
 * ASCII 安全的方案操作端点：POST /api/profile
 * body: {"action":"save","name":"...","profile":{...}}
 *   或 {"action":"activate","name":"..."}
 * 避免中文/空格方案名走 URI 路径导致 404。
 */
static esp_err_t h_profile_action(httpd_req_t *req)
{
    char *body = NULL;
    int len = read_body(req, &body);
    if (len < 0) return send_error(req, 400, "body too large or empty");
    cJSON *root = cJSON_ParseWithLength(body, (size_t)len);
    heap_caps_free(body);
    if (!root) return send_error(req, 400, "invalid json");
    const char *action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "action"));
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "name"));
    if (!action || !name || !name[0] || strlen(name) >= TM_MAX_PROFILE_NAME) {
        cJSON_Delete(root);
        return send_error(req, 400, "missing name/action");
    }

    if (strcmp(action, "get") == 0) {
        tm_profile_t p;
        if (tm_store_load_profile(name, &p) != ESP_OK) {
            cJSON_Delete(root);
            return send_error(req, 404, "profile not found");
        }
        char *json = tm_profile_to_json(&p);
        if (!json) {
            cJSON_Delete(root);
            return send_error(req, 500, "oom");
        }
        cJSON *prof = cJSON_Parse(json);
        free(json);
        cJSON_Delete(root);
        if (!prof) return send_error(req, 500, "encode failed");
        return send_json(req, prof);
    }

    if (strcmp(action, "save") == 0) {
        cJSON *pj = cJSON_GetObjectItemCaseSensitive(root, "profile");
        if (!cJSON_IsObject(pj)) {
            cJSON_Delete(root);
            return send_error(req, 400, "missing profile");
        }
        char *json = cJSON_PrintUnformatted(pj);
        tm_profile_t p;
        char err[128];
        int rc = json ? tm_profile_from_json(json, strlen(json), &p, err, sizeof(err)) : -1;
        if (json) cJSON_free(json);
        if (rc != 0) {
            cJSON_Delete(root);
            return send_error(req, 400, err);
        }
        copy_name(p.name, sizeof(p.name), name);
        if (tm_store_save_profile(name, &p) != ESP_OK) {
            cJSON_Delete(root);
            return send_error(req, 500, "save failed");
        }
        if (strcmp(name, s_cfg->active_profile) == 0) tm_engine_set_profile(s_engine, &p);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, "name", name);
        cJSON_Delete(root);
        return send_json(req, o);
    }

    if (strcmp(action, "activate") == 0) {
        tm_profile_t p;
        if (tm_store_load_profile(name, &p) != ESP_OK) {
            cJSON_Delete(root);
            return send_error(req, 404, "profile not found");
        }
        tm_engine_set_profile(s_engine, &p);
        copy_name(s_cfg->active_profile, sizeof(s_cfg->active_profile), name);
        tm_store_save_config(s_cfg);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, "active", s_cfg->active_profile);
        cJSON_Delete(root);
        return send_json(req, o);
    }

    cJSON_Delete(root);
    return send_error(req, 400, "unknown action");
}

static esp_err_t h_profile_one(httpd_req_t *req)
{
    const char *prefix = "/api/profiles/";
    if (strncmp(req->uri, prefix, strlen(prefix)) != 0) return send_error(req, 404, "not found");
    const char *raw = req->uri + strlen(prefix);
    if (*raw == '\0') return h_profiles(req);

    char decoded[TM_MAX_PROFILE_NAME * 3];
    url_decode(decoded, sizeof(decoded), raw);

    bool activate = false;
    char *suffix = strstr(decoded, "/activate");
    if (suffix && strcmp(suffix, "/activate") == 0) {
        *suffix = '\0';
        activate = true;
    }
    if (decoded[0] == '\0') return send_error(req, 400, "missing profile name");

    if (activate) {
        if (req->method != HTTP_POST) return send_error(req, 405, "use POST");
        tm_profile_t p;
        if (tm_store_load_profile(decoded, &p) != ESP_OK) return send_error(req, 404, "profile not found");
        tm_engine_set_profile(s_engine, &p);
        copy_name(s_cfg->active_profile, sizeof(s_cfg->active_profile), decoded);
        tm_store_save_config(s_cfg);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, "active", s_cfg->active_profile);
        return send_json(req, o);
    }

    if (req->method == HTTP_GET) {
        tm_profile_t p;
        if (tm_store_load_profile(decoded, &p) != ESP_OK) return send_error(req, 404, "profile not found");
        char *json = tm_profile_to_json(&p);
        if (!json) return send_error(req, 500, "oom");
        cJSON *root = cJSON_Parse(json);
        free(json);
        if (!root) return send_error(req, 500, "encode failed");
        return send_json(req, root);
    }

    if (req->method == HTTP_PUT) {
        char *body = NULL;
        int len = read_body(req, &body);
        if (len < 0) return send_error(req, 400, "body too large or empty");
        tm_profile_t p;
        char err[128];
        int rc = tm_profile_from_json(body, (size_t)len, &p, err, sizeof(err));
        heap_caps_free(body);
        if (rc != 0) return send_error(req, 400, err);
        copy_name(p.name, sizeof(p.name), decoded);
        if (tm_store_save_profile(decoded, &p) != ESP_OK) return send_error(req, 500, "save failed");
        if (strcmp(decoded, s_cfg->active_profile) == 0) tm_engine_set_profile(s_engine, &p);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, "name", decoded);
        return send_json(req, o);
    }

    if (req->method == HTTP_DELETE) {
        if (strcmp(decoded, s_cfg->active_profile) == 0) {
            return send_error(req, 409, "不能删除当前激活方案");
        }
        if (strcmp(decoded, "FPS 默认") == 0) {
            return send_error(req, 409, "内置默认方案不可删除");
        }
        if (strcmp(decoded, "ABCD 动作") == 0) {
            return send_error(req, 409, "内置动作模板不可删除");
        }
        if (tm_store_delete_profile(decoded) != ESP_OK) return send_error(req, 404, "profile not found");
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", true);
        return send_json(req, o);
    }
    return send_error(req, 405, "method not allowed");
}

/* ------------------------------------------------------------------ */
/* 动作                                                               */
/* ------------------------------------------------------------------ */
static void reboot_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(600));
    esp_restart();
}

static esp_err_t h_action(httpd_req_t *req)
{
    char *body = NULL;
    int len = read_body(req, &body);
    if (len < 0) return send_error(req, 400, "body required");
    cJSON *root = cJSON_ParseWithLength(body, (size_t)len);
    heap_caps_free(body);
    if (!root) return send_error(req, 400, "invalid json");
    cJSON *act_item = cJSON_GetObjectItemCaseSensitive(root, "action");
    const char *act = cJSON_IsString(act_item) ? act_item->valuestring : NULL;
    if (!act) { cJSON_Delete(root); return send_error(req, 400, "missing action"); }

    cJSON *resp = cJSON_CreateObject();
    if (strcmp(act, "pause") == 0) {
        tm_engine_toggle_pause(s_engine);
        cJSON_AddBoolToObject(resp, "ok", true);
    } else if (strcmp(act, "reset") == 0) {
        tm_engine_reset(s_engine);
        tm_usbdev_release_all();
        cJSON_AddBoolToObject(resp, "ok", true);
    } else if (strcmp(act, "test-touch") == 0) {
        double x = 0.5, y = 0.5, ms = 180;
        cJSON *it = cJSON_GetObjectItemCaseSensitive(root, "x");
        if (cJSON_IsNumber(it)) x = it->valuedouble;
        it = cJSON_GetObjectItemCaseSensitive(root, "y");
        if (cJSON_IsNumber(it)) y = it->valuedouble;
        it = cJSON_GetObjectItemCaseSensitive(root, "ms");
        if (cJSON_IsNumber(it)) ms = it->valuedouble;
        tm_usbdev_test_touch((float)x, (float)y, (uint16_t)ms);
        cJSON_AddBoolToObject(resp, "ok", true);
    } else if (strcmp(act, "test-mouse") == 0) {
        int dx = 40, dy = 0;
        cJSON *it = cJSON_GetObjectItemCaseSensitive(root, "dx");
        if (cJSON_IsNumber(it)) dx = it->valueint;
        it = cJSON_GetObjectItemCaseSensitive(root, "dy");
        if (cJSON_IsNumber(it)) dy = it->valueint;
        tm_usbdev_test_mouse((int16_t)dx, (int16_t)dy);
        cJSON_AddBoolToObject(resp, "ok", true);
    } else if (strcmp(act, "toggle-pointer") == 0) {
        bool ok = tm_engine_toggle_pointer(s_engine);
        tm_engine_stats_t es;
        tm_engine_get_stats(s_engine, &es);
        cJSON_AddBoolToObject(resp, "ok", ok);
        cJSON_AddBoolToObject(resp, "pointerMode", es.pointer_mode);
        if (!ok) cJSON_AddStringToObject(resp, "reason", "pointer mode requires Android target");
    } else if (strcmp(act, "reboot") == 0) {
        cJSON_AddBoolToObject(resp, "ok", true);
        xTaskCreate(reboot_task, "tm_reboot", 2048, NULL, 3, NULL);
    } else {
        cJSON_Delete(resp);
        cJSON_Delete(root);
        return send_error(req, 400, "unknown action");
    }
    cJSON_Delete(root);
    return send_json(req, resp);
}

static esp_err_t h_device(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "product", "TimeMapping");
    cJSON_AddStringToObject(root, "version", TM_VERSION);
    cJSON_AddStringToObject(root, "chip", "esp32s3");
    cJSON_AddStringToObject(root, "role", "main");
    cJSON_AddStringToObject(root, "linkProtocol", "TM-LINK v1");
    cJSON_AddStringToObject(root, "usb", "Composite HID: touch + mouse + keyboard");
    cJSON_AddStringToObject(root, "license", "source-available, original implementation");
    return send_json(req, root);
}

/* ------------------------------------------------------------------ */
/* 路由                                                               */
/* ------------------------------------------------------------------ */
static esp_err_t start_server(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = CONFIG_TM_WEB_PORT;
    cfg.max_uri_handlers = 20;
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;
    cfg.max_open_sockets = 4;
    cfg.recv_wait_timeout = 8;
    cfg.send_wait_timeout = 8;

    esp_err_t err = httpd_start(&s_server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }

    static const httpd_uri_t routes[] = {
        {.uri = "/",                 .method = HTTP_GET,    .handler = h_index},
        {.uri = "/app.css",          .method = HTTP_GET,    .handler = h_css},
        {.uri = "/app.js",           .method = HTTP_GET,    .handler = h_js},
        {.uri = "/api/status",       .method = HTTP_GET,    .handler = h_status},
        {.uri = "/api/device",       .method = HTTP_GET,    .handler = h_device},
        {.uri = "/api/config",       .method = HTTP_GET,    .handler = h_config_get},
        {.uri = "/api/config",       .method = HTTP_PUT,    .handler = h_config_put},
        {.uri = "/api/profiles",     .method = HTTP_GET,    .handler = h_profiles},
        {.uri = "/api/profile",      .method = HTTP_POST,   .handler = h_profile_action},
        {.uri = "/api/profiles/*",   .method = HTTP_GET,    .handler = h_profile_one},
        {.uri = "/api/profiles/*",   .method = HTTP_PUT,    .handler = h_profile_one},
        {.uri = "/api/profiles/*",   .method = HTTP_DELETE, .handler = h_profile_one},
        {.uri = "/api/profiles/*",   .method = HTTP_POST,   .handler = h_profile_one},
        {.uri = "/api/action",       .method = HTTP_POST,   .handler = h_action},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(s_server, &routes[i]);
    }
    ESP_LOGI(TAG, "HTTP server on port %d", cfg.server_port);
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* WiFi                                                               */
/* ------------------------------------------------------------------ */
static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base; (void)data;
    if (id == WIFI_EVENT_AP_STACONNECTED) {
        s_clients++;
        ESP_LOGI(TAG, "client joined AP (%u)", (unsigned)s_clients);
    } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
        if (s_clients) s_clients--;
        ESP_LOGI(TAG, "client left AP (%u)", (unsigned)s_clients);
    } else if (id == WIFI_EVENT_AP_START) {
        ESP_LOGI(TAG, "AP started");
    }
}

static esp_err_t start_wifi(void)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    s_ap_netif = esp_netif_create_default_wifi_ap();
    if (!s_ap_netif) return ESP_FAIL;

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL, NULL);

    char ssid[33];
    if (strcmp(s_cfg->wifi_ssid, "TimeMapping") == 0 || s_cfg->wifi_ssid[0] == '\0') {
        uint8_t mac[6] = {0};
        esp_wifi_get_mac(WIFI_IF_AP, mac);
        snprintf(ssid, sizeof(ssid), "TimeMapping-%02X%02X", mac[4], mac[5]);
    } else {
        snprintf(ssid, sizeof(ssid), "%s", s_cfg->wifi_ssid);
    }

    wifi_config_t wc = {0};
    size_t slen = strlen(ssid);
    if (slen >= sizeof(wc.ap.ssid)) slen = sizeof(wc.ap.ssid) - 1;
    memcpy(wc.ap.ssid, ssid, slen);
    wc.ap.ssid[slen] = 0;
    wc.ap.ssid_len = (uint8_t)slen;
    wc.ap.channel = s_cfg->wifi_channel ? s_cfg->wifi_channel : 6;
    wc.ap.max_connection = 4;
    wc.ap.pmf_cfg.required = false;
    size_t pwlen = strlen(s_cfg->wifi_password);
    if (pwlen >= 8 && pwlen <= 63) {
        wc.ap.authmode = WIFI_AUTH_WPA2_PSK;
        snprintf((char *)wc.ap.password, sizeof(wc.ap.password), "%s", s_cfg->wifi_password);
    } else {
        wc.ap.authmode = WIFI_AUTH_OPEN;
    }

    err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &wc);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi start failed: %s", esp_err_to_name(err));
        return err;
    }
    s_wifi_started = true;
    vTaskDelay(pdMS_TO_TICKS(300));
    get_ip(s_ip, sizeof(s_ip));
    ESP_LOGI(TAG, "AP '%s' ready: http://%s/", ssid, s_ip);
    return ESP_OK;
}

const char *tm_web_ip(void)
{
    return s_ip;
}

esp_err_t tm_web_start(tm_engine_t *engine, tm_config_t *cfg)
{
    if (!engine || !cfg) return ESP_ERR_INVALID_ARG;
    s_engine = engine;
    s_cfg = cfg;

    esp_err_t w = start_wifi();
    if (w != ESP_OK) ESP_LOGW(TAG, "WiFi unavailable, HTTP will not be reachable");

    esp_err_t h = start_server();
    if (h != ESP_OK) return h;
    return ESP_OK;
}

void tm_web_stop(void)
{
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
    }
}
