// SPDX-License-Identifier: MIT
#define _GNU_SOURCE

#include "sv1-settings.h"

#include <errno.h>
#include <ftw.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            failures++;                                                              \
        }                                                                            \
    } while (0)

static int rm_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

static char *make_tmpdir(void)
{
    char template[] = "/tmp/sv1-settings-test-XXXXXX";
    char *dir = mkdtemp(template);
    if (!dir) {
        perror("mkdtemp");
        exit(2);
    }
    return strdup(dir);
}

static char *read_all(const char *path)
{
    FILE *f = fopen(path, "re");
    if (!f)
        return NULL;
    char *text = NULL;
    size_t cap = 0;
    ssize_t n = getdelim(&text, &cap, '\0', f);
    fclose(f);
    if (n < 0) {
        free(text);
        return NULL;
    }
    return text;
}

static void test_schema(void)
{
    size_t count = 0;
    const struct sv1_setting_def *all = sv1_settings;
    (void)all;
    CHECK(SV1_SETTING_COUNT == 11);
    for (int i = 0; i < SV1_SETTING_COUNT; i++) {
        const struct sv1_setting_def *def = sv1_setting_by_id((enum sv1_setting_id)i);
        CHECK(def != NULL);
        CHECK((int)def->id == i);
        CHECK(def->name && *def->name);
        CHECK(def->key && *def->key);
        CHECK(def->label && *def->label);
        CHECK(def->def != NULL);
        CHECK(sv1_setting_find(def->name) == def);
        CHECK(sv1_config_file(def->file) != NULL);
        char *normalized = NULL, *error = NULL;
        CHECK(sv1_setting_normalize(def, def->def, &normalized, &error) == 0);
        CHECK(normalized && !strcmp(normalized, def->def));
        CHECK(error == NULL);
        free(normalized);
        free(error);
        if (def->type == SV1_SETTING_INT)
            CHECK(def->min < def->max);
        for (int j = i + 1; j < SV1_SETTING_COUNT; j++) {
            const struct sv1_setting_def *other = sv1_setting_by_id((enum sv1_setting_id)j);
            CHECK(strcmp(def->name, other->name) != 0);
            if (def->file == other->file)
                CHECK(strcmp(def->key, other->key) != 0);
        }
        count++;
    }
    CHECK(count == SV1_SETTING_COUNT);
    CHECK(sv1_setting_find("no.such.key") == NULL);
    CHECK(sv1_setting_by_id(SV1_SETTING_COUNT) == NULL);
}

static void test_normalize(void)
{
    const struct sv1_setting_def *boolean = sv1_setting_find("touchpad.enabled");
    const struct sv1_setting_def *number = sv1_setting_find("touchpad.sensitivity");
    const struct sv1_setting_def *text = sv1_setting_find("touchpad.device");
    char *value = NULL, *error = NULL;

    CHECK(sv1_setting_normalize(boolean, "yes", &value, &error) == 0);
    CHECK(value && !strcmp(value, "true"));
    free(value);
    value = NULL;
    CHECK(sv1_setting_normalize(boolean, "OFF", &value, &error) == 0);
    CHECK(value && !strcmp(value, "false"));
    free(value);
    value = NULL;
    CHECK(sv1_setting_normalize(boolean, "maybe", &value, &error) < 0);
    CHECK(value == NULL);
    CHECK(error && strstr(error, "环形滚动"));
    free(error);
    error = NULL;

    CHECK(sv1_setting_normalize(number, " 42 ", &value, &error) == 0);
    CHECK(value && !strcmp(value, "42"));
    free(value);
    value = NULL;
    CHECK(sv1_setting_normalize(number, "101", &value, &error) < 0);
    CHECK(error && strstr(error, "0 到 100"));
    free(error);
    error = NULL;
    CHECK(sv1_setting_normalize(number, "abc", &value, &error) < 0);
    free(error);
    error = NULL;
    CHECK(sv1_setting_normalize(number, "12x", &value, &error) < 0);
    free(error);
    error = NULL;

    CHECK(sv1_setting_normalize(text, "  Foo Bar  ", &value, &error) == 0);
    CHECK(value && !strcmp(value, "Foo Bar"));
    free(value);
    value = NULL;
    CHECK(sv1_setting_normalize(text, "", &value, &error) < 0);
    free(error);
    error = NULL;
    CHECK(sv1_setting_normalize(text, "a\nb", &value, &error) < 0);
    free(error);
}

static void test_ini(void)
{
    char *dir = make_tmpdir();
    char *path = NULL;
    CHECK(asprintf(&path, "%s/sub/dir/sv1touchpadrc", dir) > 0);

    char *value = NULL, *error = NULL;
    CHECK(sv1_ini_get(path, "General", "Enabled", &value) == 0);
    CHECK(value == NULL);

    CHECK(sv1_ini_set(path, "General", "Enabled", "true", &error) == 0);
    CHECK(error == NULL);
    CHECK(sv1_ini_get(path, "General", "Enabled", &value) == 0);
    CHECK(value && !strcmp(value, "true"));
    free(value);
    value = NULL;

    struct stat st;
    CHECK(stat(path, &st) == 0);
    CHECK((st.st_mode & 0777) == 0600);

    /* keep hand written comments and unrelated keys */
    FILE *f = fopen(path, "ae");
    CHECK(f != NULL);
    fputs("# keep me\nUnrelated=1\n", f);
    fclose(f);
    CHECK(sv1_ini_set(path, "General", "Sensitivity", "60", &error) == 0);
    char *text = read_all(path);
    CHECK(text && strstr(text, "# keep me"));
    CHECK(text && strstr(text, "Unrelated=1"));
    CHECK(text && strstr(text, "Sensitivity=60"));
    free(text);

    /* replacing a key must not duplicate it */
    CHECK(sv1_ini_set(path, "General", "Enabled", "false", &error) == 0);
    text = read_all(path);
    int occurrences = 0;
    for (char *p = text; p && (p = strstr(p, "Enabled=")); p++)
        occurrences++;
    CHECK(occurrences == 1);
    CHECK(text && strstr(text, "Enabled=false"));
    free(text);

    /* writing the same value is a no-op (no mtime churn, no daemon reload) */
    struct stat before, after;
    CHECK(stat(path, &before) == 0);
    CHECK(sv1_ini_set(path, "General", "Enabled", "false", &error) == 0);
    CHECK(stat(path, &after) == 0);
    CHECK(before.st_ino == after.st_ino);
    CHECK(before.st_mtim.tv_sec == after.st_mtim.tv_sec);
    CHECK(before.st_mtim.tv_nsec == after.st_mtim.tv_nsec);

    /* a new group is appended */
    CHECK(sv1_ini_set(path, "Other", "Key", "v", &error) == 0);
    CHECK(sv1_ini_get(path, "Other", "Key", &value) == 0);
    CHECK(value && !strcmp(value, "v"));
    free(value);
    value = NULL;

    CHECK(sv1_ini_remove(path, "General", "Sensitivity", &error) == 0);
    CHECK(sv1_ini_get(path, "General", "Sensitivity", &value) == 0);
    CHECK(value == NULL);
    text = read_all(path);
    CHECK(text && strstr(text, "# keep me"));
    free(text);

    CHECK(sv1_ini_remove(path, "General", "Sensitivity", &error) == 0);
    free(path);
    CHECK(nftw(dir, rm_entry, 16, FTW_DEPTH | FTW_PHYS) == 0);
    free(dir);
}

static void test_settings(void)
{
    char *dir = make_tmpdir();
    setenv("XDG_CONFIG_HOME", dir, 1);
    setenv("HOME", dir, 1);

    char *value = NULL, *error = NULL, *normalized = NULL;
    CHECK(sv1_setting_get(SV1_SETTING_TOUCHPAD_SENSITIVITY, &value, &error) == 0);
    CHECK(value && !strcmp(value, "55"));
    free(value);
    value = NULL;

    CHECK(sv1_setting_set(SV1_SETTING_TOUCHPAD_SENSITIVITY, "70", &normalized, &error) == 0);
    CHECK(normalized && !strcmp(normalized, "70"));
    free(normalized);
    normalized = NULL;
    CHECK(sv1_setting_get(SV1_SETTING_TOUCHPAD_SENSITIVITY, &value, &error) == 0);
    CHECK(value && !strcmp(value, "70"));
    free(value);
    value = NULL;

    char *path = sv1_config_path(SV1_CONFIG_TOUCHPAD);
    CHECK(path != NULL);
    char *text = read_all(path);
    CHECK(text && strstr(text, "[General]"));
    CHECK(text && strstr(text, "Sensitivity=70"));
    free(text);
    free(path);

    CHECK(sv1_setting_set(SV1_SETTING_AUDIO_ENABLED, "false", NULL, &error) == 0);
    path = sv1_config_path(SV1_CONFIG_AUDIO);
    text = read_all(path);
    CHECK(text && strstr(text, "Enabled=false"));
    free(text);
    free(path);

    /* invalid values are rejected and do not touch the file */
    CHECK(sv1_setting_set(SV1_SETTING_TOUCHPAD_SENSITIVITY, "500", NULL, &error) < 0);
    free(error);
    error = NULL;
    CHECK(sv1_setting_get(SV1_SETTING_TOUCHPAD_SENSITIVITY, &value, &error) == 0);
    CHECK(value && !strcmp(value, "70"));
    free(value);

    CHECK(sv1_setting_reset(SV1_SETTING_TOUCHPAD_SENSITIVITY, &error) == 0);
    CHECK(sv1_setting_get(SV1_SETTING_TOUCHPAD_SENSITIVITY, &value, &error) == 0);
    CHECK(value && !strcmp(value, "55"));
    free(value);

    CHECK(nftw(dir, rm_entry, 16, FTW_DEPTH | FTW_PHYS) == 0);
    free(dir);
}

static void test_derived(void)
{
    const struct sv1_setting_def *sensitivity = sv1_setting_find("touchpad.sensitivity");
    const struct sv1_setting_def *speed = sv1_setting_find("touchpad.drag-speed");
    CHECK(sv1_touchpad_degrees_per_notch(sensitivity->min) == 30.0);
    CHECK(sv1_touchpad_degrees_per_notch(sensitivity->max) == 4.0);
    CHECK(sv1_touchpad_drag_multiplier(50) == 1.0);
    CHECK(sv1_touchpad_drag_multiplier(0) == 0.2);

    char *hint = sv1_setting_hint(sensitivity, "100");
    CHECK(hint && strstr(hint, "4.0°"));
    free(hint);
    hint = sv1_setting_hint(speed, "50");
    CHECK(hint && strstr(hint, "1.00×"));
    free(hint);
    hint = sv1_setting_hint(sv1_setting_find("touchpad.ring-inner"), "55");
    CHECK(hint && strstr(hint, "55%"));
    free(hint);
}

int main(void)
{
    test_schema();
    test_normalize();
    test_ini();
    test_settings();
    test_derived();
    if (failures) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("sv1-settings: all tests passed\n");
    return 0;
}
