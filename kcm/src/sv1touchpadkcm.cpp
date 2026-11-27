/*
 * SPDX-License-Identifier: MIT
 */
#include "sv1touchpadkcm.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

namespace
{
constexpr int DefaultSensitivity = 55;
constexpr int DefaultRingInner = 55;
constexpr int DefaultDragSpeed = 50;
constexpr double DegreesAtZero = 30.0;
constexpr double DegreesSpan = 26.0; // sensitivity 0..100 maps 30..4 degrees
} // namespace

K_PLUGIN_CLASS_WITH_JSON(Sv1TouchpadKcm, "kcm_sv1touchpad.json")

Sv1TouchpadKcm::Sv1TouchpadKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);
}

void Sv1TouchpadKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));

    m_enabled = group.readEntry("Enabled", true);
    m_sensitivity = qBound(0, group.readEntry("Sensitivity", DefaultSensitivity), 100);
    m_ringInner = qBound(30, group.readEntry("RingInner", DefaultRingInner), 95);
    m_twoFingerDrag = group.readEntry("TwoFingerDrag", true);
    m_jp106Keyboard = group.readEntry("Jp106Keyboard", false);
    m_dragSpeed = qBound(0, group.readEntry("DragSpeed", DefaultDragSpeed), 100);

    Q_EMIT settingsChanged();
    setNeedsSave(false);
}

void Sv1TouchpadKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    KConfigGroup group(config.data(), QStringLiteral("General"));

    group.writeEntry("Enabled", m_enabled);
    group.writeEntry("Sensitivity", m_sensitivity);
    group.writeEntry("RingInner", m_ringInner);
    group.writeEntry("TwoFingerDrag", m_twoFingerDrag);
    group.writeEntry("Jp106Keyboard", m_jp106Keyboard);
    group.writeEntry("DragSpeed", m_dragSpeed);
    config->sync();

    setNeedsSave(false);
}

void Sv1TouchpadKcm::defaults()
{
    m_enabled = true;
    m_sensitivity = DefaultSensitivity;
    m_ringInner = DefaultRingInner;
    m_twoFingerDrag = true;
    m_jp106Keyboard = false;
    m_dragSpeed = DefaultDragSpeed;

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

bool Sv1TouchpadKcm::jp106Keyboard() const
{
    return m_jp106Keyboard;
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
    return qMax(0.2, m_dragSpeed / 50.0);
}

double Sv1TouchpadKcm::degreesPerNotch() const
{
    return DegreesAtZero - (DegreesSpan / 100.0) * m_sensitivity;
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
    value = qBound(0, value, 100);
    if (m_sensitivity == value)
        return;
    m_sensitivity = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setRingInner(int value)
{
    value = qBound(30, value, 95);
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

void Sv1TouchpadKcm::setJp106Keyboard(bool value)
{
    if (m_jp106Keyboard == value)
        return;
    m_jp106Keyboard = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setDragSpeed(int value)
{
    value = qBound(0, value, 100);
    if (m_dragSpeed == value)
        return;
    m_dragSpeed = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

#include "sv1touchpadkcm.moc"
