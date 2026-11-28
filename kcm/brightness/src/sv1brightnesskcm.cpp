/* SPDX-License-Identifier: MIT */
#include "sv1brightnesskcm.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

K_PLUGIN_CLASS_WITH_JSON(Sv1BrightnessKcm, "kcm_sv1brightness.json")

namespace
{
constexpr auto configName = "sv1brightnessrc";
constexpr auto groupName = "General";
}

Sv1BrightnessKcm::Sv1BrightnessKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1BrightnessKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral(configName));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral(groupName));
    m_autoBrightness = group.readEntry("Enabled", true);
    m_minPercent = qBound(1, group.readEntry("MinPercent", 12), 100);
    m_maxPercent = qBound(m_minPercent, group.readEntry("MaxPercent", 100), 100);
    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1BrightnessKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral(configName));
    KConfigGroup group(config.data(), QStringLiteral(groupName));
    group.writeEntry("Enabled", m_autoBrightness);
    group.writeEntry("MinPercent", m_minPercent);
    group.writeEntry("MaxPercent", m_maxPercent);
    config->sync();
    setNeedsSave(false);
}

void Sv1BrightnessKcm::defaults()
{
    m_autoBrightness = true;
    m_minPercent = 12;
    m_maxPercent = 100;
    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1BrightnessKcm::autoBrightness() const
{
    return m_autoBrightness;
}

void Sv1BrightnessKcm::setAutoBrightness(bool value)
{
    if (m_autoBrightness == value)
        return;
    m_autoBrightness = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

int Sv1BrightnessKcm::minPercent() const
{
    return m_minPercent;
}

void Sv1BrightnessKcm::setMinPercent(int value)
{
    value = qBound(1, value, m_maxPercent);
    if (m_minPercent == value)
        return;
    m_minPercent = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

int Sv1BrightnessKcm::maxPercent() const
{
    return m_maxPercent;
}

void Sv1BrightnessKcm::setMaxPercent(int value)
{
    value = qBound(m_minPercent, value, 100);
    if (m_maxPercent == value)
        return;
    m_maxPercent = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

#include "sv1brightnesskcm.moc"
