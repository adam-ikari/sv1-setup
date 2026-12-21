/* SPDX-License-Identifier: MIT
 *
 * sv1-settings - the single source of truth for SV1 setup settings.
 *
 * Every setting is defined exactly once in sv1-settings.c: file, key name,
 * type, default, range and the user visible label/hint.  The touchpad daemon,
 * the KDE KCM and the GNOME (GTK4/Adw) page all read this table, so a key can
 * not drift between them.
 *
 * Storage stays the existing per-user KConfig ini files
 * (~/.config/sv1touchpadrc, ~/.config/sv1audiorc).  Running daemons already
 * react to file changes (sv1-touchpad watches the file with inotify,
 * sv1-config-sync.path is triggered by the write), so no notification service
 * is needed.
 */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum sv1_setting_type {
    SV1_SETTING_BOOL,
    SV1_SETTING_INT,
    SV1_SETTING_STRING,
};

enum sv1_config_file_id {
    SV1_CONFIG_TOUCHPAD,
    SV1_CONFIG_AUDIO,
    SV1_CONFIG_FILE_COUNT,
};

enum sv1_setting_id {
    SV1_SETTING_TOUCHPAD_ENABLED,
    SV1_SETTING_TOUCHPAD_TWO_FINGER_DRAG,
    SV1_SETTING_TOUCHPAD_DRAG_SPEED,
    SV1_SETTING_TOUCHPAD_SENSITIVITY,
    SV1_SETTING_TOUCHPAD_RING_INNER,
    SV1_SETTING_TOUCHPAD_INVERT,
    SV1_SETTING_TOUCHPAD_TWO_FINGER_SCROLL,
    SV1_SETTING_TOUCHPAD_DEVICE,
    SV1_SETTING_TOUCHPAD_DEBUG,
    SV1_SETTING_KEYBOARD_JP106,
    SV1_SETTING_AUDIO_ENABLED,
    SV1_SETTING_COUNT,
};

struct sv1_setting_def {
    enum sv1_setting_id id;
    const char *name;   /* canonical id, e.g. "touchpad.sensitivity" */
    enum sv1_config_file_id file;
    const char *key;    /* ini key, e.g. "Sensitivity" */
    enum sv1_setting_type type;
    const char *def;    /* normalized default value */
    int min;            /* int only */
    int max;            /* int only */
    int step;           /* int only, UI hint */
    const char *label;  /* same wording as the KDE page */
    const char *hint;   /* optional; may be a printf template */
};

struct sv1_config_file_def {
    enum sv1_config_file_id id;
    const char *name;  /* file name below $XDG_CONFIG_HOME */
    const char *group; /* ini group */
};

extern const struct sv1_setting_def sv1_settings[SV1_SETTING_COUNT];
extern const struct sv1_config_file_def sv1_config_files[SV1_CONFIG_FILE_COUNT];

const struct sv1_setting_def *sv1_setting_by_id(enum sv1_setting_id id);
const struct sv1_setting_def *sv1_setting_find(const char *name);
const struct sv1_config_file_def *sv1_config_file(enum sv1_config_file_id id);

/* $XDG_CONFIG_HOME/<name>, falling back to $HOME/.config/<name>. */
char *sv1_config_path(enum sv1_config_file_id id);

/* Validate and normalize ("yes" -> "true", " 55 " -> "55").  For ints an
 * out of range value is an error, not silently clamped.  On success
 * *normalized is set; on failure *error is set.  Both are malloc'd. */
int sv1_setting_normalize(const struct sv1_setting_def *def, const char *value,
                          char **normalized, char **error);

/* Clamp an int to the schema range (other types are normalized). */
char *sv1_setting_clamp(const struct sv1_setting_def *def, const char *value);

/* Human readable hint for a value (malloc'd), e.g. the degrees per notch. */
char *sv1_setting_hint(const struct sv1_setting_def *def, const char *value);

/* Derived touchpad values, shared by both settings pages. */
double sv1_touchpad_degrees_per_notch(int sensitivity);
double sv1_touchpad_drag_multiplier(int drag_speed);

/* Minimal KConfig compatible ini access.  Missing files/keys are not an
 * error for get: *value is NULL then.  set/remove create parent directories
 * and write atomically (0600, temp file + rename), preserving every other
 * line, comment and group. */
int sv1_ini_get(const char *path, const char *group, const char *key,
                char **value);
int sv1_ini_set(const char *path, const char *group, const char *key,
                const char *value, char **error);
int sv1_ini_remove(const char *path, const char *group, const char *key,
                   char **error);

/* Setting level helpers on top of the ini functions. */
int sv1_setting_get(enum sv1_setting_id id, char **value, char **error);
int sv1_setting_set(enum sv1_setting_id id, const char *value,
                    char **normalized, char **error);
int sv1_setting_reset(enum sv1_setting_id id, char **error);

#ifdef __cplusplus
}
#endif
