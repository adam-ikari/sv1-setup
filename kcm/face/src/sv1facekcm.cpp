/* SPDX-License-Identifier: MIT */
#include "sv1facekcm.h"

#include <KPluginFactory>
#include <QProcess>

#include <pwd.h>
#include <unistd.h>

K_PLUGIN_CLASS_WITH_JSON(Sv1FaceKcm, "kcm_sv1face.json")

namespace {
constexpr auto EnrollBinary = "/usr/bin/face-enroll";
constexpr auto AuthBinary = "/usr/bin/face-auth";
constexpr auto GtkBinary = "face-auth-gtk";
constexpr auto PkexecBinary = "/usr/bin/pkexec";

QString currentUserName()
{
    struct passwd pwd;
    struct passwd *result = nullptr;
    char buffer[4096];
    if (getpwuid_r(getuid(), &pwd, buffer, sizeof(buffer), &result) == 0 && result) {
        return QString::fromLocal8Bit(result->pw_name);
    }
    return qEnvironmentVariable("USER");
}
} // namespace

Sv1FaceKcm::Sv1FaceKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickConfigModule(parent, metaData)
    , m_userName(currentUserName())
{
    setButtons(KAbstractConfigModule::NoAdditionalButton);
}

void Sv1FaceKcm::load()
{
    setStatusText(QStringLiteral("人脸解锁已接入 sudo 与锁屏。首次使用请先录入人脸。"));
    setNeedsSave(false);
}

void Sv1FaceKcm::save()
{
    setNeedsSave(false);
}

void Sv1FaceKcm::defaults()
{
}

QString Sv1FaceKcm::userName() const
{
    return m_userName;
}

bool Sv1FaceKcm::busy() const
{
    return m_busy;
}

QString Sv1FaceKcm::statusText() const
{
    return m_statusText;
}

void Sv1FaceKcm::enroll()
{
    runPrivileged(QString::fromLatin1(EnrollBinary),
                  {QStringLiteral("--user"), m_userName},
                  QStringLiteral("正在录入，请看向红外摄像头…"));
}

void Sv1FaceKcm::test()
{
    runPrivileged(QString::fromLatin1(AuthBinary),
                  {QStringLiteral("--verify"), m_userName},
                  QStringLiteral("正在验证，请看向红外摄像头…"));
}

void Sv1FaceKcm::openAdvanced()
{
    if (!QProcess::startDetached(QString::fromLatin1(GtkBinary), {})) {
        setStatusText(QStringLiteral("无法启动高级设置，请确认 face-auth-gtk 已安装。"));
    }
}

void Sv1FaceKcm::runPrivileged(const QString &program,
                               const QStringList &arguments,
                               const QString &startText)
{
    if (m_busy) {
        return;
    }

    setBusy(true);
    setStatusText(startText);

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, [this]() {
        const QString output = QString::fromLocal8Bit(m_process->readAllStandardOutput()).trimmed();
        if (!output.isEmpty()) {
            setStatusText(output);
        }
    });

    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                const QString output =
                    QString::fromLocal8Bit(m_process->readAllStandardOutput()).trimmed();
                m_process->deleteLater();
                m_process = nullptr;
                setBusy(false);
                if (exitStatus == QProcess::NormalExit && exitCode == 0) {
                    setStatusText(output.isEmpty() ? QStringLiteral("完成。") : output);
                } else if (!output.isEmpty()) {
                    setStatusText(output);
                } else {
                    setStatusText(QStringLiteral("操作未完成（退出码 %1）。").arg(exitCode));
                }
            });

    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_process->deleteLater();
            m_process = nullptr;
            setBusy(false);
            setStatusText(QStringLiteral("无法启动特权助手，请确认 polkit 可用。"));
        }
    });

    m_process->start(QString::fromLatin1(PkexecBinary), QStringList{program} + arguments);
}

void Sv1FaceKcm::setBusy(bool value)
{
    if (m_busy == value) {
        return;
    }
    m_busy = value;
    Q_EMIT busyChanged();
}

void Sv1FaceKcm::setStatusText(const QString &text)
{
    if (m_statusText == text) {
        return;
    }
    m_statusText = text;
    Q_EMIT statusTextChanged();
}

#include "sv1facekcm.moc"
