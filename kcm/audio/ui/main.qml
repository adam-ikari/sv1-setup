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
            Kirigami.FormData.label: "内置扬声器音效增强："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.soundEnhancement
            onToggled: kcm.soundEnhancement = checked
        }

        QQC2.Button {
            text: "打开 EasyEffects 详细设置"
            onClicked: kcm.openEasyEffects()
        }

        QQC2.Label {
            text: "采用 SV1-Internal-Speakers 预设：25 Hz 高通、响度补偿、"
                  + "温和 EQ（低频 +2 dB、3 kHz +2.5 dB）、压缩与 -1 dB 限制器。\n\n"
                  + "预设在系统层安装，首次启动会复制到用户配置；"
                  + "可以在 EasyEffects 中继续微调。"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
