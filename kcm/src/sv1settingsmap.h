/* SPDX-License-Identifier: MIT
 *
 * QML view of the shared SV1 settings table.  The KCMs expose this map as
 * "settings" so the QML pages do not repeat labels, ranges or defaults that
 * already live in config/sv1-settings.c.
 */
#pragma once

#include <QString>
#include <QVariantMap>

#include "sv1-settings.h"

inline QVariantMap sv1SettingsMap()
{    QVariantMap map;
    for (int i = 0; i < SV1_SETTING_COUNT; i++) {
        const struct sv1_setting_def *def = sv1_setting_by_id((enum sv1_setting_id)i);
        QVariantMap entry;
        entry.insert(QStringLiteral("label"), QString::fromUtf8(def->label));
        entry.insert(QStringLiteral("hint"),
                     def->hint ? QString::fromUtf8(def->hint) : QString());
        entry.insert(QStringLiteral("default"), QString::fromUtf8(def->def));
        entry.insert(QStringLiteral("min"), def->min);
        entry.insert(QStringLiteral("max"), def->max);
        entry.insert(QStringLiteral("step"), def->step);
        entry.insert(QStringLiteral("type"), static_cast<int>(def->type));
        map.insert(QString::fromUtf8(def->name), entry);
    }
    return map;
}

inline QString sv1ConfigName(enum sv1_config_file_id id)
{
    const struct sv1_config_file_def *file = sv1_config_file(id);
    return file ? QString::fromUtf8(file->name) : QString();
}
