/**
 * @file tm_store.c
 * @brief 基于 IDF SPIFFS 的配置/方案存储
 */
#include "tm_store.h"
#include "tm_profile.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "tm_store"
#define BASE "/spiffs"
#define CFG_PATH BASE "/config.json"
#define PROF_DIR BASE "/profiles"
#define MAX_FILE (16 * 1024)

static bool s_mounted;
static tm_config_t s_cfg;

static void ensure_dir(const char *p)
{
    mkdir(p, 0777);
}

static bool safe_name(const char *name)
{
    if (!name || !*name) return false;
    size_t n = strlen(name);
    if (n >= TM_MAX_PROFILE_NAME) return false;
    if (strstr(name, "..") || strchr(name, '/') || strchr(name, '\\')) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20) return false;
    }
    return true;
}

static int read_file(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';
    return (int)n;
}

static int write_atomic(const char *path, const char *data, size_t len)
{
    char tmp[128], bak[128];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);

    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    size_t n = fwrite(data, 1, len, f);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    if (n != len) {
        remove(tmp);
        return -1;
    }
    remove(bak);
    rename(path, bak);
    if (rename(tmp, path) != 0) {
        rename(bak, path);
        remove(tmp);
        return -1;
    }
    remove(bak);
    return 0;
}

static void profile_path(char *out, size_t cap, const char *name)
{
    snprintf(out, cap, "%s/%s.json", PROF_DIR, name);
}

static void create_default_profile_if_missing(const char *name)
{
    if (!safe_name(name)) return;
    char path[160];
    profile_path(path, sizeof(path), name);
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return; }
    tm_profile_t p;
    tm_default_profile(&p);
    snprintf(p.name, sizeof(p.name), "%s", name);
    char *json = tm_profile_to_json(&p);
    if (json) {
        write_atomic(path, json, strlen(json));
        free(json);
        ESP_LOGI(TAG, "created default profile '%s'", name);
    }
}

/**
 * 第二个内置方案：A/B/C/D 四个动作触点 + 方向键轮盘。
 * 用来演示“WASD 轮盘”和“ABCD 动作”都能工作；用户可在 WebUI 里切换。
 */
static void create_abcd_profile_if_missing(void)
{
    const char *name = "ABCD 动作";
    char path[160];
    profile_path(path, sizeof(path), name);
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return; }

    tm_profile_t p;
    tm_default_profile(&p);
    snprintf(p.name, sizeof(p.name), "%s", name);
    p.wheel.up = TM_KEY_UP;
    p.wheel.down = TM_KEY_DOWN;
    p.wheel.left = TM_KEY_LEFT;
    p.wheel.right = TM_KEY_RIGHT;
    p.wheel.sprint = TM_KEY_LSHIFT;
    p.wheel.sprint_mode = 0;

    struct { const char *key; float x, y; uint8_t prio; } acts[] = {
        {"A", 0.48f, 0.80f, 30},
        {"B", 0.58f, 0.88f, 29},
        {"C", 0.70f, 0.80f, 28},
        {"D", 0.80f, 0.88f, 27},
    };
    p.n_bindings = 0;
    for (size_t i = 0; i < sizeof(acts) / sizeof(acts[0]); i++) {
        tm_binding_t *b = &p.bindings[p.n_bindings++];
        uint8_t src, code;
        if (!tm_parse_binding_name(acts[i].key, &src, &code)) continue;
        b->src = src;
        b->code = code;
        snprintf(b->name, sizeof(b->name), "%s", acts[i].key);
        b->pos = (tm_point_t){acts[i].x, acts[i].y};
        b->radius = 0.04f;
        b->mode = TM_MODE_TAP;
        b->hold_ms = 45;
        b->priority = acts[i].prio;
    }

    char *json = tm_profile_to_json(&p);
    if (json) {
        write_atomic(path, json, strlen(json));
        free(json);
        ESP_LOGI(TAG, "created built-in profile '%s'", name);
    }
}

esp_err_t tm_store_init(void)
{
    tm_default_config(&s_cfg);
    if (s_mounted) return ESP_OK;

    esp_vfs_spiffs_conf_t conf = {
        .base_path = BASE,
        .partition_label = "storage",
        .max_files = 8,
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed: %s", esp_err_to_name(err));
        return err;
    }
    s_mounted = true;
    ensure_dir(BASE);
    ensure_dir(PROF_DIR);

    tm_default_config(&s_cfg);
    char *buf = heap_caps_malloc(MAX_FILE, MALLOC_CAP_8BIT);
    if (!buf) return ESP_ERR_NO_MEM;

    int n = read_file(CFG_PATH, buf, MAX_FILE);
    if (n <= 0) {
        ESP_LOGW(TAG, "config missing, creating defaults");
        tm_default_config(&s_cfg);
        tm_store_save_config(&s_cfg);
    } else {
        char errbuf[96];
        tm_config_t c;
        if (tm_config_from_json(buf, (size_t)n, &c, errbuf, sizeof(errbuf)) == 0) {
            s_cfg = c;
        } else {
            ESP_LOGW(TAG, "config invalid (%s), using defaults", errbuf);
        }
    }

    if (strcmp(s_cfg.active_profile, "ABCD 动作") == 0) {
        create_abcd_profile_if_missing();
    }
    create_default_profile_if_missing(s_cfg.active_profile);
    if (!tm_store_profile_exists(s_cfg.active_profile)) {
        snprintf(s_cfg.active_profile, sizeof(s_cfg.active_profile), "FPS 默认");
        create_default_profile_if_missing(s_cfg.active_profile);
        tm_store_save_config(&s_cfg);
    }

    /* 至少保证 FPS 默认与 ABCD 动作模板存在 */
    create_default_profile_if_missing("FPS 默认");
    create_abcd_profile_if_missing();

    heap_caps_free(buf);
    uint32_t total = 0, used = 0;
    tm_store_storage_info(&total, &used);
    ESP_LOGI(TAG, "SPIFFS ready: %u/%u bytes used, active='%s'",
             (unsigned)used, (unsigned)total, s_cfg.active_profile);
    return ESP_OK;
}

void tm_store_get_config(tm_config_t *cfg)
{
    if (cfg) *cfg = s_cfg;
}

esp_err_t tm_store_save_config(const tm_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    char *json = tm_config_to_json(cfg);
    if (!json) return ESP_ERR_NO_MEM;
    int rc = write_atomic(CFG_PATH, json, strlen(json));
    free(json);
    if (rc != 0) return ESP_FAIL;
    s_cfg = *cfg;
    return ESP_OK;
}

esp_err_t tm_store_load_profile(const char *name, tm_profile_t *out)
{
    if (!s_mounted || !safe_name(name) || !out) return ESP_ERR_INVALID_ARG;
    char path[160];
    profile_path(path, sizeof(path), name);
    char *buf = heap_caps_malloc(MAX_FILE, MALLOC_CAP_8BIT);
    if (!buf) return ESP_ERR_NO_MEM;
    int n = read_file(path, buf, MAX_FILE);
    if (n <= 0) {
        heap_caps_free(buf);
        return ESP_ERR_NOT_FOUND;
    }
    char errbuf[96];
    int rc = tm_profile_from_json(buf, (size_t)n, out, errbuf, sizeof(errbuf));
    heap_caps_free(buf);
    if (rc != 0) {
        ESP_LOGW(TAG, "profile '%s' invalid: %s", name, errbuf);
        return ESP_ERR_INVALID_ARG;
    }
    snprintf(out->name, sizeof(out->name), "%s", name);
    return ESP_OK;
}

esp_err_t tm_store_save_profile(const char *name, const tm_profile_t *p)
{
    if (!s_mounted || !safe_name(name) || !p) return ESP_ERR_INVALID_ARG;
    char errbuf[96];
    if (tm_profile_validate(p, errbuf, sizeof(errbuf)) != 0) {
        ESP_LOGW(TAG, "refuse invalid profile: %s", errbuf);
        return ESP_ERR_INVALID_ARG;
    }
    tm_profile_t tmp = *p;
    snprintf(tmp.name, sizeof(tmp.name), "%s", name);
    char *json = tm_profile_to_json(&tmp);
    if (!json) return ESP_ERR_NO_MEM;
    char path[160];
    profile_path(path, sizeof(path), name);
    int rc = write_atomic(path, json, strlen(json));
    free(json);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t tm_store_delete_profile(const char *name)
{
    if (!s_mounted || !safe_name(name)) return ESP_ERR_INVALID_ARG;
    char path[160];
    profile_path(path, sizeof(path), name);
    return remove(path) == 0 ? ESP_OK : ESP_ERR_NOT_FOUND;
}

bool tm_store_profile_exists(const char *name)
{
    if (!s_mounted || !safe_name(name)) return false;
    char path[160];
    profile_path(path, sizeof(path), name);
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return true; }
    return false;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int tm_store_list_profiles(char names[][TM_MAX_PROFILE_NAME], int max)
{
    if (!s_mounted) return 0;
    DIR *d = opendir(PROF_DIR);
    if (!d) return 0;
    char tmp[TM_MAX_PROFILES][TM_MAX_PROFILE_NAME];
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < TM_MAX_PROFILES) {
        const char *n = ent->d_name;
        size_t len = strlen(n);
        if (len <= 5 || strcmp(n + len - 5, ".json") != 0) continue;
        char name[TM_MAX_PROFILE_NAME];
        size_t cp = len - 5;
        if (cp >= sizeof(name)) continue;
        memcpy(name, n, cp);
        name[cp] = '\0';
        if (safe_name(name)) {
            snprintf(tmp[count], TM_MAX_PROFILE_NAME, "%s", name);
            count++;
        }
    }
    closedir(d);
    qsort(tmp, count, sizeof(tmp[0]), cmp_names);
    if (names && max > 0) {
        int n = count < max ? count : max;
        for (int i = 0; i < n; i++) {
            size_t len = strlen(tmp[i]);
            if (len >= TM_MAX_PROFILE_NAME) len = TM_MAX_PROFILE_NAME - 1;
            memcpy(names[i], tmp[i], len);
            names[i][len] = '\0';
        }
    }
    return count;
}

void tm_store_storage_info(uint32_t *total, uint32_t *used)
{
    size_t t = 0, u = 0;
    if (s_mounted) esp_spiffs_info("storage", &t, &u);
    if (total) *total = (uint32_t)t;
    if (used) *used = (uint32_t)u;
}
