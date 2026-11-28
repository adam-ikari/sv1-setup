/* SPDX-License-Identifier: MIT */
#pragma once

#include <KQuickConfigModule>

class Sv1BrightnessKcm : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(bool autoBrightness READ autoBrightness WRITE setAutoBrightness NOTIFY settingsChanged)
    Q_PROPERTY(int minPercent READ minPercent WRITE setMinPercent NOTIFY settingsChanged)
    Q_PROPERTY(int maxPercent READ maxPercent WRITE setMaxPercent NOTIFY settingsChanged)

public:
    Sv1BrightnessKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    bool autoBrightness() const;
    void setAutoBrightness(bool value);

    int minPercent() const;
    void setMinPercent(int value);

    int maxPercent() const;
    void setMaxPercent(int value);

Q_SIGNALS:
    void settingsChanged();

private:
    bool m_autoBrightness = true;
    int m_minPercent = 12;
    int m_maxPercent = 100;
};
