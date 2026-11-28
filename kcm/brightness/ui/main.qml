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
            Kirigami.FormData.label: "自动亮度："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.autoBrightness
            onToggled: kcm.autoBrightness = checked
        }

        QQC2.Slider {
            Kirigami.FormData.label: "最低亮度："
            enabled: kcm.autoBrightness
            from: 1
            to: kcm.maxPercent
            stepSize: 1
            value: kcm.minPercent
            onMoved: kcm.minPercent = Math.round(value)
        }

        QQC2.Label {
            text: kcm.minPercent + "%"
            enabled: kcm.autoBrightness
            opacity: 0.7
        }

        QQC2.Slider {
            Kirigami.FormData.label: "最高亮度："
            enabled: kcm.autoBrightness
            from: kcm.minPercent
            to: 100
            stepSize: 1
            value: kcm.maxPercent
            onMoved: kcm.maxPercent = Math.round(value)
        }

        QQC2.Label {
            text: kcm.maxPercent + "%"
            enabled: kcm.autoBrightness
            opacity: 0.7
        }

        QQC2.Label {
            text: "按环境光传感器（屏幕上方）自动调节亮度，暗处降低、亮处提高；每 2 秒采样一次，目标变化在 1.5 秒内平滑过渡，稳定后不再写入。\n\n"
                  + "手动拖动亮度滑块或系统自动变暗时，自动亮度会暂停 60 秒，避免与你的操作冲突；"
                  + "屏幕空闲变暗期间完全不写入亮度。"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
