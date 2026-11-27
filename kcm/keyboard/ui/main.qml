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
            Kirigami.FormData.label: "日文 106 键映射："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.jp106Keyboard
            onToggled: kcm.jp106Keyboard = checked
        }

        QQC2.Label {
            text: "只重映射内置键盘的 ¥（→ 反斜杠/竖线键）和 ろ（→ 反斜杠键）；不影响 KDE 键盘布局设置和 USB/蓝牙外接键盘"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
