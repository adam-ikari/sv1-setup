/* SPDX-License-Identifier: MIT */
#pragma once

#include <KQuickConfigModule>

class Sv1KeyboardKcm : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(bool jp106Keyboard READ jp106Keyboard WRITE setJp106Keyboard NOTIFY settingsChanged)

public:
    Sv1KeyboardKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    bool jp106Keyboard() const;
    void setJp106Keyboard(bool value);

Q_SIGNALS:
    void settingsChanged();

private:
    bool m_jp106Keyboard = false;
};
