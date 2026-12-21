/* SPDX-License-Identifier: MIT */
#include "sv1keyboardkcm.h"

#include "sv1-settings.h"
#include "sv1settingsmap.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <cstring>

K_PLUGIN_CLASS_WITH_JSON(Sv1KeyboardKcm, "kcm_sv1keyboard.json")

namespace
{
const struct sv1_setting_def *jp106Setting()
{
    return sv1_setting_find("keyboard.jp106");
}

bool jp106Default()
{
    return !strcmp(jp106Setting()->def, "true");
}
} // namespace

Sv1KeyboardKcm::Sv1KeyboardKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1KeyboardKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_TOUCHPAD));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));
    m_jp106Keyboard = group.readEntry(QString::fromUtf8(jp106Setting()->key), jp106Default());
    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1KeyboardKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_TOUCHPAD));
    KConfigGroup group(config.data(), QStringLiteral("General"));
    group.writeEntry(QString::fromUtf8(jp106Setting()->key), m_jp106Keyboard);
    config->sync();
    setNeedsSave(false);
}

void Sv1KeyboardKcm::defaults()
{
    m_jp106Keyboard = jp106Default();
    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1KeyboardKcm::jp106Keyboard() const
{
    return m_jp106Keyboard;
}

QVariantMap Sv1KeyboardKcm::settings() const
{
    return sv1SettingsMap();
}

void Sv1KeyboardKcm::setJp106Keyboard(bool value)
{
    if (m_jp106Keyboard == value)
        return;
    m_jp106Keyboard = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

#include "sv1keyboardkcm.moc"
