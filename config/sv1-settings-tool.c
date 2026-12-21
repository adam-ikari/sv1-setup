// SPDX-License-Identifier: MIT
//
// Prints the schema entries for scripts (tests/check-dry.sh).  Keeping the
// output derived from sv1-settings.c means a script never repeats a key name,
// default or label itself.

#include "sv1-settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "all";

    if (!strcmp(what, "get")) {
        if (argc < 3) {
            fprintf(stderr, "usage: sv1-settings-tool get <name>\n");
            return 2;
        }
        const struct sv1_setting_def *def = sv1_setting_find(argv[2]);
        if (!def) {
            fprintf(stderr, "unknown setting: %s\n", argv[2]);
            return 1;
        }
        char *value = NULL, *error = NULL;
        if (sv1_setting_get(def->id, &value, &error) < 0) {
            fprintf(stderr, "%s\n", error ? error : "read failed");
            free(error);
            return 1;
        }
        printf("%s\n", value);
        free(value);
        return 0;
    }

    if (!strcmp(what, "set")) {
        if (argc < 4) {
            fprintf(stderr, "usage: sv1-settings-tool set <name> <value>\n");
            return 2;
        }
        const struct sv1_setting_def *def = sv1_setting_find(argv[2]);
        if (!def) {
            fprintf(stderr, "unknown setting: %s\n", argv[2]);
            return 1;
        }
        char *normalized = NULL, *error = NULL;
        if (sv1_setting_set(def->id, argv[3], &normalized, &error) < 0) {
            fprintf(stderr, "%s\n", error ? error : "write failed");
            free(error);
            return 1;
        }
        printf("%s\n", normalized);
        free(normalized);
        return 0;
    }

    if (!strcmp(what, "audio")) {
        char *value = NULL, *error = NULL;
        if (sv1_setting_get(SV1_SETTING_AUDIO_ENABLED, &value, &error) < 0) {
            fprintf(stderr, "%s\n", error ? error : "read failed");
            free(error);
            return 1;
        }
        printf("%s\n", value);
        free(value);
        return 0;
    }

    for (int i = 0; i < SV1_SETTING_COUNT; i++) {
        const struct sv1_setting_def *def = sv1_setting_by_id((enum sv1_setting_id)i);
        if (!strcmp(what, "all") || !strcmp(what, "name"))
            printf("name\t%s\n", def->name);
        if (!strcmp(what, "all") || !strcmp(what, "key"))
            printf("key\t%s\n", def->key);
        if (!strcmp(what, "all") || !strcmp(what, "label"))
            printf("label\t%s\n", def->label);
        if (!strcmp(what, "all") || !strcmp(what, "default"))
            printf("default\t%s\t%s\n", def->name, def->def);
    }
    return 0;
}
