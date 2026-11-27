/* SPDX-License-Identifier: MIT */
#include "sv1keyboardkcm.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

K_PLUGIN_CLASS_WITH_JSON(Sv1KeyboardKcm, "kcm_sv1keyboard.json")

Sv1KeyboardKcm::Sv1KeyboardKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1KeyboardKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));
    m_jp106Keyboard = group.readEntry("Jp106Keyboard", false);
    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1KeyboardKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    KConfigGroup group(config.data(), QStringLiteral("General"));
    group.writeEntry("Jp106Keyboard", m_jp106Keyboard);
    config->sync();
    setNeedsSave(false);
}

void Sv1KeyboardKcm::defaults()
{
    m_jp106Keyboard = false;
    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1KeyboardKcm::jp106Keyboard() const
{
    return m_jp106Keyboard;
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
