/* SPDX-License-Identifier: MIT */
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCMUtils

KCMUtils.SimpleKCM {
    Kirigami.FormLayout {
        Layout.fillWidth: true

        QQC2.Switch {
            Kirigami.FormData.label: kcm.settings["audio.enabled"].label + "："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.soundEnhancement
            onToggled: kcm.soundEnhancement = checked
        }

        QQC2.Label {
            text: kcm.status
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        QQC2.Label {
            text: kcm.settings["audio.enabled"].hint
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
