/*
 * SPDX-License-Identifier: MIT
 */
#include "sv1touchpadkcm.h"

#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QFile>
#include <QProcess>
#include <QStandardPaths>

namespace
{
constexpr int DefaultSensitivity = 55;
constexpr int DefaultRingInner = 55;
constexpr double DegreesAtZero = 30.0;
constexpr double DegreesSpan = 26.0; // sensitivity 0..100 maps 30..4 degrees

QString runtimeDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return dir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) : dir;
}
} // namespace

K_PLUGIN_CLASS_WITH_JSON(Sv1TouchpadKcm, "kcm_sv1touchpad.json")

Sv1TouchpadKcm::Sv1TouchpadKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
{
    setButtons(Apply | Default);

    m_stateTimer.setInterval(1000);
    connect(&m_stateTimer, &QTimer::timeout, this, &Sv1TouchpadKcm::refreshState);
    m_stateTimer.start();

    refreshState();
}

void Sv1TouchpadKcm::load()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    config->reparseConfiguration();
    const KConfigGroup group(config.data(), QStringLiteral("General"));

    m_enabled = group.readEntry("Enabled", true);
    m_sensitivity = qBound(0, group.readEntry("Sensitivity", DefaultSensitivity), 100);
    m_ringInner = qBound(30, group.readEntry("RingInner", DefaultRingInner), 95);
    m_invert = group.readEntry("Invert", false);
    m_twoFingerDrag = group.readEntry("TwoFingerDrag", true);
    m_dragSpeed = qBound(0, group.readEntry("DragSpeed", 50), 100);

    Q_EMIT settingsChanged();
    setNeedsSave(false);
    refreshState();
}

void Sv1TouchpadKcm::save()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("sv1touchpadrc"));
    KConfigGroup group(config.data(), QStringLiteral("General"));

    group.writeEntry("Enabled", m_enabled);
    group.writeEntry("Sensitivity", m_sensitivity);
    group.writeEntry("RingInner", m_ringInner);
    group.writeEntry("Invert", m_invert);
    group.writeEntry("TwoFingerDrag", m_twoFingerDrag);
    group.writeEntry("DragSpeed", m_dragSpeed);
    config->sync();

    setNeedsSave(false);
    refreshState();
}

void Sv1TouchpadKcm::defaults()
{
    m_enabled = true;
    m_sensitivity = DefaultSensitivity;
    m_ringInner = DefaultRingInner;
    m_invert = false;
    m_twoFingerDrag = true;
    m_dragSpeed = 50;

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

bool Sv1TouchpadKcm::invert() const
{
    return m_invert;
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

QString Sv1TouchpadKcm::serviceState() const
{
    return m_serviceState;
}

bool Sv1TouchpadKcm::serviceRunning() const
{
    return m_serviceRunning;
}

QString Sv1TouchpadKcm::configPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/sv1touchpadrc");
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

void Sv1TouchpadKcm::setInvert(bool value)
{
    if (m_invert == value)
        return;
    m_invert = value;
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
    value = qBound(0, value, 100);
    if (m_dragSpeed == value)
        return;
    m_dragSpeed = value;
    setNeedsSave(true);
    Q_EMIT settingsChanged();
}

void Sv1TouchpadKcm::setServiceState(const QString &state, bool running)
{
    if (m_serviceState == state && m_serviceRunning == running)
        return;
    m_serviceState = state;
    m_serviceRunning = running;
    Q_EMIT serviceStateChanged();
}

void Sv1TouchpadKcm::refreshState()
{
    QFile file(runtimeDir() + QStringLiteral("/sv1-touchpad/status"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setServiceState(QStringLiteral("未运行"), false);
        return;
    }

    const QString line = QString::fromUtf8(file.readAll()).trimmed();
    if (line.startsWith(QStringLiteral("running:")))
        setServiceState(QStringLiteral("运行中"), true);
    else if (line.startsWith(QStringLiteral("paused:")))
        setServiceState(QStringLiteral("已暂停：") + line.mid(7).trimmed(), false);
    else if (line.startsWith(QStringLiteral("waiting:")))
        setServiceState(QStringLiteral("等待设备权限：") + line.mid(8).trimmed(), false);
    else if (line.startsWith(QStringLiteral("error:")))
        setServiceState(QStringLiteral("错误：") + line.mid(6).trimmed(), false);
    else if (line.isEmpty())
        setServiceState(QStringLiteral("未运行"), false);
    else
        setServiceState(line, false);
}

void Sv1TouchpadKcm::restartService()
{
    QProcess::startDetached(QStringLiteral("systemctl"),
                            {QStringLiteral("--user"), QStringLiteral("restart"),
                             QStringLiteral("sv1-touchpad.service")});
    QTimer::singleShot(1500, this, &Sv1TouchpadKcm::refreshState);
}

#include "sv1touchpadkcm.moc"
