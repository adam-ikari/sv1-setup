// SPDX-License-Identifier: MIT
//
// Prints the schema entries for scripts (tests/check-dry.sh).  Keeping the
// output derived from sv1-settings.c means a script never repeats a key name,
// default or label itself.

#include "sv1-settings.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "all";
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
