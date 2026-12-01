/* SPDX-License-Identifier: MIT */
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCMUtils

KCMUtils.SimpleKCM {
    Kirigami.FormLayout {
        Layout.fillWidth: true

        QQC2.Label {
            text: "人脸解锁已接入 sudo 与锁屏（PAM）。首次使用前需要录入一次人脸。"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        QQC2.Label {
            text: "当前用户：" + kcm.userName
        }

        RowLayout {
            spacing: Kirigami.Units.smallSpacing

            QQC2.Button {
                text: "录入 / 重新录入"
                enabled: !kcm.busy
                onClicked: kcm.enroll()
            }

            QQC2.Button {
                text: "测试识别"
                enabled: !kcm.busy
                onClicked: kcm.test()
            }

            QQC2.Button {
                text: "高级设置"
                enabled: !kcm.busy
                onClicked: kcm.openAdvanced()
            }
        }

        QQC2.BusyIndicator {
            visible: kcm.busy
            running: kcm.busy
        }

        QQC2.Label {
            text: kcm.statusText
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            font.italic: true
        }

        QQC2.Label {
            text: "录入和测试会通过 polkit 获取权限；高级设置打开独立的 GTK 应用，可调整阈值和摄像头。"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            opacity: 0.75
        }
    }
}
