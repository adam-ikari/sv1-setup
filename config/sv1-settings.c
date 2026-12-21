// SPDX-License-Identifier: MIT
#define _GNU_SOURCE

#include "sv1-settings.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* the schema: the only place where keys, defaults, ranges and text    */
/* are defined                                                        */
/* ------------------------------------------------------------------ */

const struct sv1_config_file_def sv1_config_files[SV1_CONFIG_FILE_COUNT] = {
    [SV1_CONFIG_TOUCHPAD] = {SV1_CONFIG_TOUCHPAD, "sv1touchpadrc", "General"},
    [SV1_CONFIG_AUDIO] = {SV1_CONFIG_AUDIO, "sv1audiorc", "General"},
};

const struct sv1_setting_def sv1_settings[SV1_SETTING_COUNT] = {
    [SV1_SETTING_TOUCHPAD_ENABLED] =
        {.id = SV1_SETTING_TOUCHPAD_ENABLED,
         .name = "touchpad.enabled",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Enabled",
         .type = SV1_SETTING_BOOL,
         .def = "true",
         .label = "环形滚动"},
    [SV1_SETTING_TOUCHPAD_TWO_FINGER_DRAG] =
        {.id = SV1_SETTING_TOUCHPAD_TWO_FINGER_DRAG,
         .name = "touchpad.two-finger-drag",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "TwoFingerDrag",
         .type = SV1_SETTING_BOOL,
         .def = "true",
         .label = "双指拖动窗口"},
    [SV1_SETTING_TOUCHPAD_DRAG_SPEED] =
        {.id = SV1_SETTING_TOUCHPAD_DRAG_SPEED,
         .name = "touchpad.drag-speed",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "DragSpeed",
         .type = SV1_SETTING_INT,
         .def = "50",
         .min = 0,
         .max = 100,
         .step = 5,
         .label = "拖动速度",
         .hint = "当前 %.2f×（50 为原速）"},
    [SV1_SETTING_TOUCHPAD_SENSITIVITY] =
        {.id = SV1_SETTING_TOUCHPAD_SENSITIVITY,
         .name = "touchpad.sensitivity",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Sensitivity",
         .type = SV1_SETTING_INT,
         .def = "55",
         .min = 0,
         .max = 100,
         .step = 5,
         .label = "灵敏度",
         .hint = "约 %.1f° 转动 = 1 格滚轮（数值越大越灵敏）"},
    [SV1_SETTING_TOUCHPAD_RING_INNER] =
        {.id = SV1_SETTING_TOUCHPAD_RING_INNER,
         .name = "touchpad.ring-inner",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "RingInner",
         .type = SV1_SETTING_INT,
         .def = "55",
         .min = 30,
         .max = 95,
         .step = 5,
         .label = "环形起始半径",
         .hint = "半径小于 %d%% 时不触发滚动"},
    [SV1_SETTING_TOUCHPAD_INVERT] =
        {.id = SV1_SETTING_TOUCHPAD_INVERT,
         .name = "touchpad.invert",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Invert",
         .type = SV1_SETTING_BOOL,
         .def = "false",
         .label = "反转滚动方向"},
    [SV1_SETTING_TOUCHPAD_TWO_FINGER_SCROLL] =
        {.id = SV1_SETTING_TOUCHPAD_TWO_FINGER_SCROLL,
         .name = "touchpad.two-finger-scroll",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "TwoFingerScroll",
         .type = SV1_SETTING_BOOL,
         .def = "false",
         .label = "双指滚动"},
    [SV1_SETTING_TOUCHPAD_DEVICE] =
        {.id = SV1_SETTING_TOUCHPAD_DEVICE,
         .name = "touchpad.device",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Device",
         .type = SV1_SETTING_STRING,
         .def = "Synaptics TM3562-003",
         .label = "触摸板设备名"},
    [SV1_SETTING_TOUCHPAD_DEBUG] =
        {.id = SV1_SETTING_TOUCHPAD_DEBUG,
         .name = "touchpad.debug",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Debug",
         .type = SV1_SETTING_BOOL,
         .def = "false",
         .label = "调试日志"},
    [SV1_SETTING_KEYBOARD_JP106] =
        {.id = SV1_SETTING_KEYBOARD_JP106,
         .name = "keyboard.jp106",
         .file = SV1_CONFIG_TOUCHPAD,
         .key = "Jp106Keyboard",
         .type = SV1_SETTING_BOOL,
         .def = "false",
         .label = "日文 106 键映射",
         .hint = "按日文 106 键帽符号映射内置键盘；不影响桌面的键盘布局设置，也不影响 USB/蓝牙外接键盘。\n\n"
                 "¥ → $\n"
                 "半角/全角 → Ctrl+Space（切换输入法）\n"
                 "無変換 / 変換 → PageUp / PageDown\n"
                 "かな → 语音输入键"},
    [SV1_SETTING_AUDIO_ENABLED] =
        {.id = SV1_SETTING_AUDIO_ENABLED,
         .name = "audio.enabled",
         .file = SV1_CONFIG_AUDIO,
         .key = "Enabled",
         .type = SV1_SETTING_BOOL,
         .def = "true",
         .label = "内置扬声器音效增强",
         .hint = "采用 SV1-Internal-Speakers 预设：25 Hz 高通、响度补偿、温和 EQ（低频 +2 dB、3 kHz +2.5 dB）、"
                 "压缩与 -1 dB 限制器。\n\n"
                 "预设在系统层安装，首次启动会复制到用户配置；可以在 EasyEffects 中继续微调。"},
};

const struct sv1_setting_def *sv1_setting_by_id(enum sv1_setting_id id)
{
    if (id < 0 || id >= SV1_SETTING_COUNT)
        return NULL;
    return &sv1_settings[id];
}

const struct sv1_setting_def *sv1_setting_find(const char *name)
{
    if (!name)
        return NULL;
    for (size_t i = 0; i < SV1_SETTING_COUNT; i++) {
        if (!strcmp(sv1_settings[i].name, name))
            return &sv1_settings[i];
    }
    return NULL;
}

const struct sv1_config_file_def *sv1_config_file(enum sv1_config_file_id id)
{
    if (id < 0 || id >= SV1_CONFIG_FILE_COUNT)
        return NULL;
    return &sv1_config_files[id];
}

/* ------------------------------------------------------------------ */
/* helpers                                                            */
/* ------------------------------------------------------------------ */

static char *xstrdup(const char *s)
{
    if (!s)
        return NULL;
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    if (out)
        memcpy(out, s, n);
    return out;
}

static char *xasprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *out = NULL;
    if (vasprintf(&out, fmt, ap) < 0)
        out = NULL;
    va_end(ap);
    return out;
}

static int fail(char **error, const char *fmt, ...)
{
    if (error) {
        va_list ap;
        va_start(ap, fmt);
        if (vasprintf(error, fmt, ap) < 0)
            *error = NULL;
        va_end(ap);
    }
    return -1;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        *--end = '\0';
    return s;
}

static bool parse_bool(const char *value, bool *out)
{
    if (!strcasecmp(value, "true") || !strcasecmp(value, "1") || !strcasecmp(value, "yes") ||
        !strcasecmp(value, "on")) {
        *out = true;
        return true;
    }
    if (!strcasecmp(value, "false") || !strcasecmp(value, "0") || !strcasecmp(value, "no") ||
        !strcasecmp(value, "off")) {
        *out = false;
        return true;
    }
    return false;
}

char *sv1_config_path(enum sv1_config_file_id id)
{
    const struct sv1_config_file_def *file = sv1_config_file(id);
    if (!file)
        return NULL;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg)
        return xasprintf("%s/%s", xdg, file->name);
    const char *home = getenv("HOME");
    if (home && *home)
        return xasprintf("%s/.config/%s", home, file->name);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* validation                                                         */
/* ------------------------------------------------------------------ */

int sv1_setting_normalize(const struct sv1_setting_def *def, const char *value,
                          char **normalized, char **error)
{
    if (normalized)
        *normalized = NULL;
    if (error)
        *error = NULL;
    if (!def)
        return fail(error, "未知的设置项");
    if (!value)
        return fail(error, "%s 缺少值", def->label);

    switch (def->type) {
    case SV1_SETTING_BOOL: {
        bool b;
        if (!parse_bool(value, &b))
            return fail(error, "%s 只能是 true 或 false，收到 \"%s\"", def->label, value);
        if (normalized)
            *normalized = xstrdup(b ? "true" : "false");
        return 0;
    }
    case SV1_SETTING_INT: {
        char *end = NULL;
        errno = 0;
        long v = strtol(value, &end, 10);
        if (errno || !end || *trim(end) != '\0' || end == value)
            return fail(error, "%s 必须是整数，收到 \"%s\"", def->label, value);
        if (v < def->min || v > def->max)
            return fail(error, "%s 必须在 %d 到 %d 之间，收到 %ld", def->label,
                        def->min, def->max, v);
        if (normalized)
            *normalized = xasprintf("%ld", v);
        return 0;
    }
    case SV1_SETTING_STRING: {
        char *copy = xstrdup(value);
        if (!copy)
            return fail(error, "内存不足");
        char *s = trim(copy);
        if (!*s) {
            free(copy);
            return fail(error, "%s 不能为空", def->label);
        }
        if (strchr(s, '\n') || strchr(s, '\r')) {
            free(copy);
            return fail(error, "%s 不能包含换行", def->label);
        }
        if (strlen(s) > 255) {
            free(copy);
            return fail(error, "%s 太长（最多 255 字节）", def->label);
        }
        if (normalized) {
            *normalized = xstrdup(s);
            free(copy);
        } else {
            free(copy);
        }
        return 0;
    }
    }
    return fail(error, "未知的类型");
}

char *sv1_setting_clamp(const struct sv1_setting_def *def, const char *value)
{
    if (!def)
        return NULL;
    if (def->type == SV1_SETTING_INT) {
        char *end = NULL;
        long v = value ? strtol(value, &end, 10) : 0;
        if (!value || end == value || *trim(end) != '\0')
            v = strtol(def->def, NULL, 10);
        if (v < def->min)
            v = def->min;
        if (v > def->max)
            v = def->max;
        return xasprintf("%ld", v);
    }
    char *normalized = NULL, *error = NULL;
    if (sv1_setting_normalize(def, value ? value : def->def, &normalized, &error) < 0) {
        free(error);
        return xstrdup(def->def);
    }
    return normalized;
}

double sv1_touchpad_degrees_per_notch(int sensitivity)
{
    const struct sv1_setting_def *def = sv1_setting_by_id(SV1_SETTING_TOUCHPAD_SENSITIVITY);
    if (def) {
        if (sensitivity < def->min)
            sensitivity = def->min;
        if (sensitivity > def->max)
            sensitivity = def->max;
    }
    return 30.0 - 0.26 * (double)sensitivity;
}

double sv1_touchpad_drag_multiplier(int drag_speed)
{
    const struct sv1_setting_def *def = sv1_setting_by_id(SV1_SETTING_TOUCHPAD_DRAG_SPEED);
    if (def) {
        if (drag_speed < def->min)
            drag_speed = def->min;
        if (drag_speed > def->max)
            drag_speed = def->max;
    }
    double multiplier = (double)drag_speed / 50.0;
    return multiplier < 0.2 ? 0.2 : multiplier;
}

char *sv1_setting_hint(const struct sv1_setting_def *def, const char *value)
{
    if (!def || !def->hint)
        return NULL;
    char *normalized = sv1_setting_clamp(def, value);
    char *out = NULL;
    switch (def->id) {
    case SV1_SETTING_TOUCHPAD_DRAG_SPEED:
        out = xasprintf(def->hint, sv1_touchpad_drag_multiplier(atoi(normalized)));
        break;
    case SV1_SETTING_TOUCHPAD_SENSITIVITY:
        out = xasprintf(def->hint, sv1_touchpad_degrees_per_notch(atoi(normalized)));
        break;
    case SV1_SETTING_TOUCHPAD_RING_INNER:
        out = xasprintf(def->hint, atoi(normalized));
        break;
    default:
        out = xstrdup(def->hint);
        break;
    }
    free(normalized);
    return out;
}

/* ------------------------------------------------------------------ */
/* ini files                                                          */
/* ------------------------------------------------------------------ */

static int read_lines(const char *path, char ***out, size_t *count, char **error)
{
    *out = NULL;
    *count = 0;
    FILE *f = fopen(path, "re");
    if (!f) {
        if (errno == ENOENT)
            return 0;
        return fail(error, "无法读取 %s: %s", path, strerror(errno));
    }
    char *line = NULL;
    size_t cap = 0, n = 0;
    char **lines = NULL;
    ssize_t len;
    while ((len = getline(&line, &cap, f)) >= 0) {
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        char **grown = realloc(lines, (n + 1) * sizeof(*lines));
        if (!grown) {
            free(line);
            fclose(f);
            for (size_t i = 0; i < n; i++)
                free(lines[i]);
            free(lines);
            return fail(error, "内存不足");
        }
        lines = grown;
        lines[n++] = xstrdup(line);
    }
    free(line);
    fclose(f);
    *out = lines;
    *count = n;
    return 0;
}

static int mkdir_p(const char *path, mode_t mode)
{
    char *copy = xstrdup(path);
    if (!copy)
        return -1;
    for (char *p = copy + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(copy, mode) < 0 && errno != EEXIST) {
            free(copy);
            return -1;
        }
        *p = '/';
    }
    int rc = 0;
    if (mkdir(copy, mode) < 0 && errno != EEXIST)
        rc = -1;
    free(copy);
    return rc;
}

static int write_lines_atomic(const char *path, char **lines, size_t count, char **error)
{
    char *dir = xstrdup(path);
    if (!dir)
        return fail(error, "内存不足");
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        if (mkdir_p(dir, 0700) < 0) {
            int rc = fail(error, "无法创建目录 %s: %s", dir, strerror(errno));
            free(dir);
            return rc;
        }
    }
    free(dir);

    char *tmp = xasprintf("%s.XXXXXX", path);
    if (!tmp)
        return fail(error, "内存不足");
    int fd = mkstemp(tmp);
    if (fd < 0) {
        int rc = fail(error, "无法创建临时文件 %s: %s", tmp, strerror(errno));
        free(tmp);
        return rc;
    }
    fchmod(fd, 0600);
    FILE *f = fdopen(fd, "w");
    if (!f) {
        int rc = fail(error, "无法写入 %s: %s", tmp, strerror(errno));
        close(fd);
        unlink(tmp);
        free(tmp);
        return rc;
    }
    for (size_t i = 0; i < count; i++)
        fprintf(f, "%s\n", lines[i]);
    if (fflush(f) != 0 || fsync(fileno(f)) != 0) {
        int rc = fail(error, "无法写入 %s: %s", tmp, strerror(errno));
        fclose(f);
        unlink(tmp);
        free(tmp);
        return rc;
    }
    if (fclose(f) != 0) {
        int rc = fail(error, "无法写入 %s: %s", tmp, strerror(errno));
        unlink(tmp);
        free(tmp);
        return rc;
    }
    if (rename(tmp, path) < 0) {
        int rc = fail(error, "无法替换 %s: %s", path, strerror(errno));
        unlink(tmp);
        free(tmp);
        return rc;
    }
    free(tmp);
    return 0;
}

static void free_lines(char **lines, size_t count)
{
    for (size_t i = 0; i < count; i++)
        free(lines[i]);
    free(lines);
}

/* "key = value" -> key/value (both trimmed, value may be empty). */
static bool split_key_value(char *line, char **key, char **value)
{
    char *eq = strchr(line, '=');
    if (!eq)
        return false;
    *eq = '\0';
    *key = trim(line);
    *value = trim(eq + 1);
    return true;
}

int sv1_ini_get(const char *path, const char *group, const char *key, char **value)
{
    *value = NULL;
    char **lines = NULL;
    size_t count = 0;
    if (read_lines(path, &lines, &count, NULL) < 0)
        return -1;

    char *current = NULL;
    bool found = false;
    for (size_t i = 0; i < count && !found; i++) {
        char *copy = xstrdup(lines[i]);
        char *s = trim(copy);
        if (*s == '[') {
            char *end = strrchr(s, ']');
            if (end) {
                *end = '\0';
                free(current);
                current = xstrdup(s + 1);
            }
        } else if (*s && *s != '#' && *s != ';' && current && !strcmp(current, group)) {
            char *k = NULL, *v = NULL;
            if (split_key_value(s, &k, &v) && !strcmp(k, key)) {
                *value = xstrdup(v);
                found = true;
            }
        }
        free(copy);
    }
    free(current);
    free_lines(lines, count);
    return 0;
}

int sv1_ini_set(const char *path, const char *group, const char *key,
                const char *value, char **error)
{
    char **lines = NULL;
    size_t count = 0;
    if (read_lines(path, &lines, &count, error) < 0)
        return -1;

    char *wanted = xasprintf("%s=%s", key, value);
    if (!wanted) {
        free_lines(lines, count);
        return fail(error, "内存不足");
    }

    size_t section = (size_t)-1, section_end = count;
    for (size_t i = 0; i < count; i++) {
        char *copy = xstrdup(lines[i]);
        char *s = trim(copy);
        if (*s == '[') {
            char *end = strrchr(s, ']');
            if (end) {
                *end = '\0';
                if (section != (size_t)-1) {
                    section_end = i;
                    free(copy);
                    break;
                }
                if (!strcmp(s + 1, group))
                    section = i;
            }
        }
        free(copy);
    }
    if (section != (size_t)-1 && section_end == count) {
        for (size_t i = section + 1; i < count; i++) {
            char *copy = xstrdup(lines[i]);
            char *s = trim(copy);
            bool next = *s == '[';
            free(copy);
            if (next) {
                section_end = i;
                break;
            }
        }
    }

    bool changed = false;
    if (section == (size_t)-1) {
        char **grown = realloc(lines, (count + 3) * sizeof(*lines));
        if (!grown) {
            free(wanted);
            free_lines(lines, count);
            return fail(error, "内存不足");
        }
        lines = grown;
        if (count && *lines[count - 1])
            lines[count++] = xstrdup("");
        lines[count++] = xasprintf("[%s]", group);
        lines[count++] = wanted;
        changed = true;
    } else {
        bool replaced = false;
        for (size_t i = section + 1; i < section_end; i++) {
            char *copy = xstrdup(lines[i]);
            char *s = trim(copy);
            char *k = NULL, *v = NULL;
            if (*s && *s != '#' && *s != ';' && split_key_value(s, &k, &v) &&
                !strcmp(k, key)) {
                if (strcmp(v, value)) {
                    free(lines[i]);
                    lines[i] = xstrdup(wanted);
                    changed = true;
                }
                replaced = true;
            }
            free(copy);
            if (replaced)
                break;
        }
        if (!replaced) {
            char **grown = realloc(lines, (count + 1) * sizeof(*lines));
            if (!grown) {
                free(wanted);
                free_lines(lines, count);
                return fail(error, "内存不足");
            }
            lines = grown;
            memmove(&lines[section_end + 1], &lines[section_end],
                    (count - section_end) * sizeof(*lines));
            lines[section_end] = xstrdup(wanted);
            count++;
            changed = true;
        }
        free(wanted);
    }

    int rc = 0;
    if (changed)
        rc = write_lines_atomic(path, lines, count, error);
    free_lines(lines, count);
    return rc;
}

int sv1_ini_remove(const char *path, const char *group, const char *key,
                   char **error)
{
    char **lines = NULL;
    size_t count = 0;
    if (read_lines(path, &lines, &count, error) < 0)
        return -1;

    char *current = NULL;
    size_t hit = (size_t)-1;
    for (size_t i = 0; i < count && hit == (size_t)-1; i++) {
        char *copy = xstrdup(lines[i]);
        char *s = trim(copy);
        if (*s == '[') {
            char *end = strrchr(s, ']');
            if (end) {
                *end = '\0';
                free(current);
                current = xstrdup(s + 1);
            }
        } else if (*s && *s != '#' && *s != ';' && current && !strcmp(current, group)) {
            char *k = NULL, *v = NULL;
            if (split_key_value(s, &k, &v) && !strcmp(k, key))
                hit = i;
        }
        free(copy);
    }
    free(current);

    int rc = 0;
    if (hit != (size_t)-1) {
        free(lines[hit]);
        memmove(&lines[hit], &lines[hit + 1], (count - hit - 1) * sizeof(*lines));
        count--;
        rc = write_lines_atomic(path, lines, count, error);
    }
    free_lines(lines, count);
    return rc;
}

/* ------------------------------------------------------------------ */
/* setting level helpers                                              */
/* ------------------------------------------------------------------ */

int sv1_setting_get(enum sv1_setting_id id, char **value, char **error)
{
    *value = NULL;
    const struct sv1_setting_def *def = sv1_setting_by_id(id);
    const struct sv1_config_file_def *file = def ? sv1_config_file(def->file) : NULL;
    if (!def || !file)
        return fail(error, "未知的设置项");
    char *path = sv1_config_path(def->file);
    if (!path)
        return fail(error, "既没有 XDG_CONFIG_HOME 也没有 HOME");
    char *stored = NULL;
    int rc = sv1_ini_get(path, file->group, def->key, &stored);
    free(path);
    if (rc < 0) {
        free(stored);
        return fail(error, "无法读取 %s", def->label);
    }
    *value = stored ? stored : xstrdup(def->def);
    return 0;
}

int sv1_setting_set(enum sv1_setting_id id, const char *value,
                    char **normalized, char **error)
{
    if (normalized)
        *normalized = NULL;
    const struct sv1_setting_def *def = sv1_setting_by_id(id);
    const struct sv1_config_file_def *file = def ? sv1_config_file(def->file) : NULL;
    if (!def || !file)
        return fail(error, "未知的设置项");
    char *norm = NULL;
    if (sv1_setting_normalize(def, value, &norm, error) < 0)
        return -1;
    char *path = sv1_config_path(def->file);
    if (!path) {
        free(norm);
        return fail(error, "既没有 XDG_CONFIG_HOME 也没有 HOME");
    }
    int rc = sv1_ini_set(path, file->group, def->key, norm, error);
    free(path);
    if (rc < 0) {
        free(norm);
        return -1;
    }
    if (normalized)
        *normalized = norm;
    else
        free(norm);
    return 0;
}

int sv1_setting_reset(enum sv1_setting_id id, char **error)
{
    const struct sv1_setting_def *def = sv1_setting_by_id(id);
    const struct sv1_config_file_def *file = def ? sv1_config_file(def->file) : NULL;
    if (!def || !file)
        return fail(error, "未知的设置项");
    char *path = sv1_config_path(def->file);
    if (!path)
        return fail(error, "既没有 XDG_CONFIG_HOME 也没有 HOME");
    int rc = sv1_ini_remove(path, file->group, def->key, error);
    free(path);
    return rc;
}
