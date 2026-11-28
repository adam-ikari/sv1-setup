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
            text: "按日文 106 键帽符号映射内置键盘；不影响 KDE 键盘布局设置，也不影响 USB/蓝牙外接键盘。\n\n"
                  + "¥ → ¥，Shift+¥ → |\n"
                  + "\\ → \\，Shift+\\ → _\n"
                  + "Shift+7 → '，Shift+0 → 0，Shift+- → =\n"
                  + "半角/全角 → Ctrl+Space（切换输入法）\n"
                  + "無変換 / 変換 → PageUp / PageDown\n"
                  + "かな → 语音输入键"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
