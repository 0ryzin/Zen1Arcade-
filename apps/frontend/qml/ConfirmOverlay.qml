// SPDX-License-Identifier: GPL-3.0-or-later
// "Are you sure?" for actions that cannot be undone. CANCEL is selected when it
// opens; the stick moves between the two, LP / 1P chooses, LK cancels.
import QtQuick
import Zen1 1.0

Rectangle {
    id: ov
    property string heading: ""
    property string body: ""
    property string action: ""
    property var run: null
    property int choice: 0  // 0 cancel, 1 do it
    visible: false
    color: Qt.rgba(0.01, 0, 0.05, 0.95)

    function ask(h, b, a, fn) { heading = h; body = b; action = a; run = fn; choice = 0; visible = true }
    function handle(name) {
        if (name === "up" || name === "down" || name === "left" || name === "right") { choice = 1 - choice; zen1.sfx("move"); return }
        if (name === "lk") { visible = false; zen1.sfx("back"); return }
        if (name === "lp" || name === "player") {
            visible = false
            if (choice === 1 && run) { zen1.sfx("select"); run() }
            else zen1.sfx("back")
        }
    }

    Column {
        anchors.centerIn: parent
        width: parent.width * 0.85
        spacing: Theme.px(30)
        NeonText { anchors.horizontalCenter: parent.horizontalCenter; text: ov.heading; size: Theme.px(40); color: Theme.text; glowColor: Theme.pink }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
            text: ov.body
            font.family: Theme.mono; font.pixelSize: Theme.px(32); color: Theme.cyan
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.px(40)
            Repeater {
                model: ["CANCEL", ov.action]
                Rectangle {
                    readonly property bool on: index === ov.choice
                    width: label.implicitWidth + Theme.px(48); height: Theme.px(64)
                    color: on ? Qt.rgba(0.16, 0.9, 1, 0.16) : Qt.rgba(1, 1, 1, 0.035)
                    border.color: on ? Theme.cyan : "transparent"
                    border.width: 2
                    PixelText { id: label; anchors.centerIn: parent; text: modelData; size: 16; color: index === 1 ? Theme.pink : Theme.text }
                }
            }
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: "STICK CHOOSE   LP CONFIRM   LK CANCEL"
            font.family: Theme.mono; font.pixelSize: Theme.px(24); color: Theme.dim
        }
    }
}
