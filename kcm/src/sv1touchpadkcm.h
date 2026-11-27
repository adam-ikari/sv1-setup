/*
 * SPDX-License-Identifier: MIT
 *
 * System Settings module for the sv1-touchpad daemon.
 *
 * The daemon keeps its configuration in ~/.config/sv1touchpadrc and reloads
 * it when the file changes, so save() only has to write the file.  No D-Bus
 * or root privileges are involved.
 */
#pragma once

#include <KQuickConfigModule>

#include <QString>
#include <QTimer>

class Sv1TouchpadKcm : public KQuickConfigModule
{
    Q_OBJECT

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int sensitivity READ sensitivity WRITE setSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(int ringInner READ ringInner WRITE setRingInner NOTIFY settingsChanged)
    Q_PROPERTY(bool invert READ invert WRITE setInvert NOTIFY settingsChanged)
    Q_PROPERTY(bool twoFingerDrag READ twoFingerDrag WRITE setTwoFingerDrag NOTIFY settingsChanged)
    Q_PROPERTY(int dragSpeed READ dragSpeed WRITE setDragSpeed NOTIFY settingsChanged)
    Q_PROPERTY(double dragSpeedMultiplier READ dragSpeedMultiplier NOTIFY settingsChanged)
    Q_PROPERTY(double degreesPerNotch READ degreesPerNotch NOTIFY settingsChanged)
    Q_PROPERTY(QString serviceState READ serviceState NOTIFY serviceStateChanged)
    Q_PROPERTY(bool serviceRunning READ serviceRunning NOTIFY serviceStateChanged)
    Q_PROPERTY(QString configPath READ configPath CONSTANT)

public:
    Sv1TouchpadKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    bool enabled() const;
    int sensitivity() const;
    int ringInner() const;
    bool invert() const;
    bool twoFingerDrag() const;
    int dragSpeed() const;
    double dragSpeedMultiplier() const;
    double degreesPerNotch() const;
    QString serviceState() const;
    bool serviceRunning() const;
    QString configPath() const;

    void setEnabled(bool value);
    void setSensitivity(int value);
    void setRingInner(int value);
    void setInvert(bool value);
    void setTwoFingerDrag(bool value);
    void setDragSpeed(int value);

    /*! Re-read the daemon status file, called by a timer and after saving. */
    Q_INVOKABLE void refreshState();
    /*! Restart the user service, e.g. after it failed to start. */
    Q_INVOKABLE void restartService();

Q_SIGNALS:
    void settingsChanged();
    void serviceStateChanged();

private:
    void setServiceState(const QString &state, bool running);

    bool m_enabled = true;
    int m_sensitivity = 55;
    int m_ringInner = 55;
    bool m_invert = false;
    bool m_twoFingerDrag = true;
    int m_dragSpeed = 50;

    QString m_serviceState;
    bool m_serviceRunning = false;
    QTimer m_stateTimer;
};
