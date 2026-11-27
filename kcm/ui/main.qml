/*
 * SPDX-License-Identifier: MIT
 */
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kcmutils as KCMUtils

KCMUtils.SimpleKCM {
    id: root

    Kirigami.FormLayout {
        Layout.fillWidth: true

        QQC2.Switch {
            Kirigami.FormData.label: "环形滚动："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.enabled
            onToggled: kcm.enabled = checked
        }

        QQC2.Switch {
            Kirigami.FormData.label: "内置键盘 JP106："
            text: checked ? "日文106键映射" : "不映射"
            checked: kcm.jp106Keyboard
            onToggled: kcm.jp106Keyboard = checked
        }

        QQC2.Label {
            text: "仅重映射内置键盘的 ¥ / ろ 键，不影响 KDE 中设置的键盘布局与外接键盘"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        QQC2.Switch {
            Kirigami.FormData.label: "双指拖动窗口："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.twoFingerDrag
            onToggled: kcm.twoFingerDrag = checked
        }

        RowLayout {
            Kirigami.FormData.label: "拖动速度："
            visible: kcm.twoFingerDrag

            QQC2.Slider {
                from: 0
                to: 100
                stepSize: 5
                value: kcm.dragSpeed
                onMoved: kcm.dragSpeed = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: 0
                to: 100
                stepSize: 5
                value: kcm.dragSpeed
                onValueModified: kcm.dragSpeed = value
            }
        }

        QQC2.Label {
            text: "当前 " + kcm.dragSpeedMultiplier.toFixed(2) + "×（50 为原速）"
            visible: kcm.twoFingerDrag
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            Kirigami.FormData.label: "灵敏度："

            QQC2.Slider {
                from: 0
                to: 100
                stepSize: 5
                value: kcm.sensitivity
                onMoved: kcm.sensitivity = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: 0
                to: 100
                stepSize: 5
                value: kcm.sensitivity
                onValueModified: kcm.sensitivity = value
            }
        }

        QQC2.Label {
            text: "约 " + kcm.degreesPerNotch.toFixed(1) + "° 转动 = 1 格滚轮（数值越大越灵敏）"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            Kirigami.FormData.label: "环形起始半径："

            QQC2.Slider {
                from: 30
                to: 95
                stepSize: 5
                value: kcm.ringInner
                onMoved: kcm.ringInner = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: 30
                to: 95
                stepSize: 5
                value: kcm.ringInner
                onValueModified: kcm.ringInner = value
            }
        }

        QQC2.Label {
            text: "半径小于 " + kcm.ringInner + "% 时不触发滚动"
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
