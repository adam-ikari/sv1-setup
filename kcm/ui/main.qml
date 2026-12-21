/*
 * SPDX-License-Identifier: MIT
 *
 * Labels, ranges and hints come from the shared settings table
 * (config/sv1-settings.c) through the KCM's "settings" property.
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
            Kirigami.FormData.label: kcm.settings["touchpad.enabled"].label + "："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.enabled
            onToggled: kcm.enabled = checked
        }

        QQC2.Switch {
            Kirigami.FormData.label: kcm.settings["touchpad.two-finger-drag"].label + "："
            text: checked ? "已启用" : "已禁用"
            checked: kcm.twoFingerDrag
            onToggled: kcm.twoFingerDrag = checked
        }

        RowLayout {
            Kirigami.FormData.label: kcm.settings["touchpad.drag-speed"].label + "："
            visible: kcm.twoFingerDrag

            QQC2.Slider {
                from: kcm.settings["touchpad.drag-speed"].min
                to: kcm.settings["touchpad.drag-speed"].max
                stepSize: kcm.settings["touchpad.drag-speed"].step
                value: kcm.dragSpeed
                onMoved: kcm.dragSpeed = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: kcm.settings["touchpad.drag-speed"].min
                to: kcm.settings["touchpad.drag-speed"].max
                stepSize: kcm.settings["touchpad.drag-speed"].step
                value: kcm.dragSpeed
                onValueModified: kcm.dragSpeed = value
            }
        }

        QQC2.Label {
            text: kcm.dragSpeedHint
            visible: kcm.twoFingerDrag
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            Kirigami.FormData.label: kcm.settings["touchpad.sensitivity"].label + "："

            QQC2.Slider {
                from: kcm.settings["touchpad.sensitivity"].min
                to: kcm.settings["touchpad.sensitivity"].max
                stepSize: kcm.settings["touchpad.sensitivity"].step
                value: kcm.sensitivity
                onMoved: kcm.sensitivity = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: kcm.settings["touchpad.sensitivity"].min
                to: kcm.settings["touchpad.sensitivity"].max
                stepSize: kcm.settings["touchpad.sensitivity"].step
                value: kcm.sensitivity
                onValueModified: kcm.sensitivity = value
            }
        }

        QQC2.Label {
            text: kcm.sensitivityHint
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            Kirigami.FormData.label: kcm.settings["touchpad.ring-inner"].label + "："

            QQC2.Slider {
                from: kcm.settings["touchpad.ring-inner"].min
                to: kcm.settings["touchpad.ring-inner"].max
                stepSize: kcm.settings["touchpad.ring-inner"].step
                value: kcm.ringInner
                onMoved: kcm.ringInner = Math.round(value)
                Layout.fillWidth: true
            }
            QQC2.SpinBox {
                from: kcm.settings["touchpad.ring-inner"].min
                to: kcm.settings["touchpad.ring-inner"].max
                stepSize: kcm.settings["touchpad.ring-inner"].step
                value: kcm.ringInner
                onValueModified: kcm.ringInner = value
            }
        }

        QQC2.Label {
            text: kcm.ringInnerHint
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
