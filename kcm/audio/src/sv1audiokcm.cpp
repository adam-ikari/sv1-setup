/* SPDX-License-Identifier: MIT */
#include "sv1audiokcm.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QProcess>

K_PLUGIN_CLASS_WITH_JSON(Sv1AudioKcm, "kcm_sv1audio.json")

Sv1AudioKcm::Sv1AudioKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1AudioKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1audiorc"));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));
    m_soundEnhancement = group.readEntry("Enabled", true);
    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1AudioKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1audiorc"));
    KConfigGroup group(config.data(), QStringLiteral("General"));
    group.writeEntry("Enabled", m_soundEnhancement);
    config->sync();

    const QString action = m_soundEnhancement ? QStringLiteral("enable") : QStringLiteral("disable");
    QProcess::startDetached(QStringLiteral("systemctl"),
                            {QStringLiteral("--user"), action, QStringLiteral("--now"),
                             QStringLiteral("sv1-easyeffects.service")});
    setNeedsSave(false);
}

void Sv1AudioKcm::defaults()
{
    m_soundEnhancement = true;
    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1AudioKcm::soundEnhancement() const
{
    return m_soundEnhancement;
}

void Sv1AudioKcm::setSoundEnhancement(bool value)
{
    if (m_soundEnhancement == value)
        return;
    m_soundEnhancement = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1AudioKcm::openEasyEffects()
{
    QProcess::startDetached(QStringLiteral("easyeffects"), {});
}

#include "sv1audiokcm.moc"
