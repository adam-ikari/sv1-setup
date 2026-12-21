/* SPDX-License-Identifier: MIT */
#include "sv1audiokcm.h"

#include "sv1-settings.h"
#include "sv1settingsmap.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QProcess>

#include <cstring>

K_PLUGIN_CLASS_WITH_JSON(Sv1AudioKcm, "kcm_sv1audio.json")

namespace
{
const struct sv1_setting_def *audioSetting()
{
    return sv1_setting_find("audio.enabled");
}

bool audioDefault()
{
    return !strcmp(audioSetting()->def, "true");
}
} // namespace

Sv1AudioKcm::Sv1AudioKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1AudioKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_AUDIO));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));
    m_soundEnhancement = group.readEntry(QString::fromUtf8(audioSetting()->key), audioDefault());
    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1AudioKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_AUDIO));
    KConfigGroup group(config.data(), QStringLiteral("General"));
    group.writeEntry(QString::fromUtf8(audioSetting()->key), m_soundEnhancement);
    config->sync();

    const QString action = m_soundEnhancement ? QStringLiteral("enable") : QStringLiteral("disable");
    QProcess::startDetached(QStringLiteral("systemctl"),
                            {QStringLiteral("--user"), action, QStringLiteral("--now"),
                             QStringLiteral("sv1-easyeffects.service")});
    setNeedsSave(false);
}

void Sv1AudioKcm::defaults()
{
    m_soundEnhancement = audioDefault();
    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1AudioKcm::soundEnhancement() const
{
    return m_soundEnhancement;
}

QVariantMap Sv1AudioKcm::settings() const
{
    return sv1SettingsMap();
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
