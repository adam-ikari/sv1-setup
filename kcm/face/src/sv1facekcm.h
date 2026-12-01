/* SPDX-License-Identifier: MIT */
#pragma once

#include <KQuickConfigModule>
#include <QProcess>

class Sv1FaceKcm : public KQuickConfigModule
{
    Q_OBJECT
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)

public:
    Sv1FaceKcm(QObject *parent, const KPluginMetaData &metaData);

    void load() override;
    void save() override;
    void defaults() override;

    QString userName() const;
    bool busy() const;
    QString statusText() const;

    Q_INVOKABLE void enroll();
    Q_INVOKABLE void test();
    Q_INVOKABLE void openAdvanced();

Q_SIGNALS:
    void busyChanged();
    void statusTextChanged();

private:
    void runPrivileged(const QString &program,
                       const QStringList &arguments,
                       const QString &startText);
    void setBusy(bool value);
    void setStatusText(const QString &text);

    QString m_userName;
    bool m_busy = false;
    QString m_statusText;
    QProcess *m_process = nullptr;
};
