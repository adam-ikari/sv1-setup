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

#include <QVariantMap>

class Sv1TouchpadKcm : public KQuickConfigModule
{
    Q_OBJECT

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY settingsChanged)
    Q_PROPERTY(int sensitivity READ sensitivity WRITE setSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(int ringInner READ ringInner WRITE setRingInner NOTIFY settingsChanged)
    Q_PROPERTY(bool twoFingerDrag READ twoFingerDrag WRITE setTwoFingerDrag NOTIFY settingsChanged)
    Q_PROPERTY(int dragSpeed READ dragSpeed WRITE setDragSpeed NOTIFY settingsChanged)
    Q_PROPERTY(double dragSpeedMultiplier READ dragSpeedMultiplier NOTIFY settingsChanged)
    Q_PROPERTY(double degreesPerNotch READ degreesPerNotch NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap settings READ settings CONSTANT)
    Q_PROPERTY(QString dragSpeedHint READ dragSpeedHint NOTIFY settingsChanged)
    Q_PROPERTY(QString sensitivityHint READ sensitivityHint NOTIFY settingsChanged)
    Q_PROPERTY(QString ringInnerHint READ ringInnerHint NOTIFY settingsChanged)

public:
    Sv1TouchpadKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    bool enabled() const;
    int sensitivity() const;
    int ringInner() const;
    bool twoFingerDrag() const;
    int dragSpeed() const;
    double dragSpeedMultiplier() const;
    double degreesPerNotch() const;
    QVariantMap settings() const;
    QString dragSpeedHint() const;
    QString sensitivityHint() const;
    QString ringInnerHint() const;

    void setEnabled(bool value);
    void setSensitivity(int value);
    void setRingInner(int value);
    void setTwoFingerDrag(bool value);
    void setDragSpeed(int value);

Q_SIGNALS:
    void settingsChanged();

private:
    bool m_enabled = true;
    int m_sensitivity = 55;
    int m_ringInner = 55;
    bool m_twoFingerDrag = true;
    int m_dragSpeed = 50;
};
