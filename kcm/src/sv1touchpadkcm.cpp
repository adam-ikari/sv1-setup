/*
 * SPDX-License-Identifier: MIT
 */
#include "sv1touchpadkcm.h"

#include "sv1-settings.h"
#include "sv1settingsmap.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
const struct sv1_setting_def *setting(const char *name)
{
    return sv1_setting_find(name);
}

QString settingKey(const char *name)
{
    return QString::fromUtf8(setting(name)->key);
}

int settingDefault(const char *name)
{
    return atoi(setting(name)->def);
}

bool settingBoolDefault(const char *name)
{
    return !strcmp(setting(name)->def, "true");
}

int clampSetting(const char *name, int value)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    char *normalized = sv1_setting_clamp(setting(name), text);
    int out = atoi(normalized);
    free(normalized);
    return out;
}

QString settingHint(const char *name, int value)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    char *hint = sv1_setting_hint(setting(name), text);
    QString out = hint ? QString::fromUtf8(hint) : QString();
    free(hint);
    return out;
}
} // namespace

K_PLUGIN_CLASS_WITH_JSON(Sv1TouchpadKcm, "kcm_sv1touchpad.json")

Sv1TouchpadKcm::Sv1TouchpadKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1TouchpadKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_TOUCHPAD));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));

    m_enabled = group.readEntry(settingKey("touchpad.enabled"),
                                settingBoolDefault("touchpad.enabled"));
    m_sensitivity = clampSetting(
        "touchpad.sensitivity",
        group.readEntry(settingKey("touchpad.sensitivity"),
                        settingDefault("touchpad.sensitivity")));
    m_ringInner = clampSetting(
        "touchpad.ring-inner",
        group.readEntry(settingKey("touchpad.ring-inner"), settingDefault("touchpad.ring-inner")));
    m_twoFingerDrag = group.readEntry(settingKey("touchpad.two-finger-drag"),
                                     settingBoolDefault("touchpad.two-finger-drag"));
    m_dragSpeed = clampSetting(
        "touchpad.drag-speed",
        group.readEntry(settingKey("touchpad.drag-speed"), settingDefault("touchpad.drag-speed")));

    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1TouchpadKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(sv1ConfigName(SV1_CONFIG_TOUCHPAD));
    KConfigGroup group(config.data(), QStringLiteral("General"));

    group.writeEntry(settingKey("touchpad.enabled"), m_enabled);
    group.writeEntry(settingKey("touchpad.sensitivity"), m_sensitivity);
    group.writeEntry(settingKey("touchpad.ring-inner"), m_ringInner);
    group.writeEntry(settingKey("touchpad.two-finger-drag"), m_twoFingerDrag);
    group.writeEntry(settingKey("touchpad.drag-speed"), m_dragSpeed);
    config->sync();

    setNeedsSave(false);
}

void Sv1TouchpadKcm::defaults()
{
    m_enabled = settingBoolDefault("touchpad.enabled");
    m_sensitivity = settingDefault("touchpad.sensitivity");
    m_ringInner = settingDefault("touchpad.ring-inner");
    m_twoFingerDrag = settingBoolDefault("touchpad.two-finger-drag");
    m_dragSpeed = settingDefault("touchpad.drag-speed");

    Q_EMIT settingsChanged();
    setNeedsSave(true);
}

bool Sv1TouchpadKcm::enabled() const
{
    return m_enabled;
}

int Sv1TouchpadKcm::sensitivity() const
{
    return m_sensitivity;
}

int Sv1TouchpadKcm::ringInner() const
{
    return m_ringInner;
}

bool Sv1TouchpadKcm::twoFingerDrag() const
{
    return m_twoFingerDrag;
}

int Sv1TouchpadKcm::dragSpeed() const
{
    return m_dragSpeed;
}

double Sv1TouchpadKcm::dragSpeedMultiplier() const
{
    return sv1_touchpad_drag_multiplier(m_dragSpeed);
}

double Sv1TouchpadKcm::degreesPerNotch() const
{
    return sv1_touchpad_degrees_per_notch(m_sensitivity);
}

QVariantMap Sv1TouchpadKcm::settings() const
{
    return sv1SettingsMap();
}

QString Sv1TouchpadKcm::dragSpeedHint() const
{
    return settingHint("touchpad.drag-speed", m_dragSpeed);
}

QString Sv1TouchpadKcm::sensitivityHint() const
{
    return settingHint("touchpad.sensitivity", m_sensitivity);
}

QString Sv1TouchpadKcm::ringInnerHint() const
{
    return settingHint("touchpad.ring-inner", m_ringInner);
}

void Sv1TouchpadKcm::setEnabled(bool value)
{
    if (m_enabled == value)
        return;
    m_enabled = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setSensitivity(int value)
{
    value = clampSetting("touchpad.sensitivity", value);
    if (m_sensitivity == value)
        return;
    m_sensitivity = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setRingInner(int value)
{
    value = clampSetting("touchpad.ring-inner", value);
    if (m_ringInner == value)
        return;
    m_ringInner = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setTwoFingerDrag(bool value)
{
    if (m_twoFingerDrag == value)
        return;
    m_twoFingerDrag = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setDragSpeed(int value)
{
    value = clampSetting("touchpad.drag-speed", value);
    if (m_dragSpeed == value)
        return;
    m_dragSpeed = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

#include "sv1touchpadkcm.moc"
