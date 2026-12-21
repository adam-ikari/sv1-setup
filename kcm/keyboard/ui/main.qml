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
            Kirigami.FormData.label: kcm.settings["keyboard.jp106"].label + "："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.jp106Keyboard
            onToggled: kcm.jp106Keyboard = checked
        }

        QQC2.Label {
            text: kcm.settings["keyboard.jp106"].hint
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
