/* SPDX-License-Identifier: MIT */
#pragma once

#include <KQuickConfigModule>

#include <QVariantMap>

class Sv1AudioKcm : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(bool soundEnhancement READ soundEnhancement WRITE setSoundEnhancement NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap settings READ settings CONSTANT)
    Q_PROPERTY(QString status READ status NOTIFY settingsChanged)

public:
    Sv1AudioKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    bool soundEnhancement() const;
    void setSoundEnhancement(bool value);
    QVariantMap settings() const;
    QString status() const;

Q_SIGNALS:
    void settingsChanged();

private:
    bool m_soundEnhancement = true;
};
