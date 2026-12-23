// SPDX-License-Identifier: GPL-3.0-or-later
// One game's own controls (SETUP > Buttons for <game>): each of the game's
// actions, the cabinet button(s) that press it and an optional keyboard key.
// LP / 1P: press the new button or key. LEFT / RIGHT: move the action to the
// next button without pressing anything (swaps with what was there). MP:
// remove the keyboard key. Saved straight away for this game only, in
// Configurations/controls/<game>.toml; other games keep theirs.
import QtQuick
import Zen1 1.0

Item {
    id: page
    signal back()
    property string set: ""
    property string title: ""
    property var ctl: []
    property alias sel: menu.sel

    function open(s, t) { confirm.visible = false; set = s; title = t; refresh(); menu.sel = 1 }
    function refresh() { ctl = page.set ? zen1.gameControlRows(page.set) : [] }
    Connections {
        target: zen1
        function onGameControlsChanged() { page.refresh() }
        function onGamesChanged() { page.refresh() }
    }

    readonly property var rows: {
        const r = [{ header: "BUTTONS" }]
        let dirs = false
        for (let i = 0; i < ctl.length; ++i) {
            const c = ctl[i]
            if (c.kind === "direction" && !dirs) { r.push({ header: "STICK (KEYBOARD KEYS CAN BE ADDED)" }); dirs = true }
            const keyText = c.key ? "KEY " + c.key : ""
            const v = c.kind === "direction" ? (keyText ? "STICK + " + keyText : "STICK")
                                             : c.buttons + (keyText ? "  " + keyText : "")
            r.push({ label: c.label, value: v, kind: "action", action: c.action, dir: c.kind === "direction",
                     danger: c.buttons === "NO BUTTON",
                     run: function() { zen1.startGameBind(page.set, c.action) } })
        }
        r.push({ header: "THIS GAME ONLY" })
        r.push({ label: "Reset " + page.title + " to default controls", value: ">", kind: "action", danger: true,
                 run: function() { zen1.resetGameControls(page.set) } })
        if (zen1.hasHighScores(page.set)) {
            r.push({ header: "HIGH SCORES" })
            r.push({ label: "Reset High Scores", value: ">", kind: "action", danger: true,
                     run: function() {
                         confirm.ask("RESET HIGH SCORES?",
                                     "The saved high scores of " + page.title + " will be permanently deleted. "
                                     + "A board that keeps its operator settings with its scores (Neo Geo, CPS-2) goes back to default settings too. "
                                     + "Other games are not affected.",
                                     "RESET", function() { zen1.resetHighScores(page.set) })
                     } })
        }
        return r
    }

    function handle(name) {
        if (zen1.captureActive) return
        if (confirm.visible) { confirm.handle(name); return }
        const r = rows[menu.sel]
        if ((name === "left" || name === "right") && r && r.action && !r.dir) {
            zen1.sfx("move")
            zen1.stepGameButton(page.set, r.action, name === "left" ? -1 : 1)
            return
        }
        if (name === "mp") {
            if (r && r.action) { zen1.sfx("back"); zen1.clearGameKey(page.set, r.action) }
            return
        }
        if (menu.handle(name)) return
        if (name === "lk") { zen1.sfx("back"); back() }
    }

    Backdrop { anchors.fill: parent; horizon: 0.86; lineOpacity: 0.3 }
    Rectangle { anchors.fill: parent; color: Theme.bg; opacity: 0.7 }
    NeonText {
        x: Theme.px(56); y: Theme.px(36)
        width: parent.width - Theme.px(560)
        text: page.title.toUpperCase()
        size: Theme.px(40); color: "#eafcff"; glowColor: Theme.cyan
    }
    PixelText { anchors.right: parent.right; anchors.rightMargin: Theme.px(56); y: Theme.px(40); text: "LP PRESS NEW   < > MOVE   MP CLEAR KEY   LK BACK"; size: 8; color: Theme.dim }

    MenuList {
        id: menu
        x: Theme.px(56); y: Theme.px(104)
        width: parent.width - 2 * x
        height: parent.height - y - Theme.px(110)
        rows: page.rows
    }

    Text {
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: Theme.px(56); anchors.bottomMargin: Theme.px(20)
        wrapMode: Text.WordWrap
        font.family: Theme.mono; font.pixelSize: Theme.px(22)
        color: Theme.dim
        text: "Only for " + page.title + ", for both players; every other game keeps its own controls. "
              + "Pressing a button that another action uses swaps the two. Which physical button is BUTTON 1-6 is set per player under Controllers."
    }

    CaptureOverlay { anchors.fill: parent }
    ConfirmOverlay { id: confirm; anchors.fill: parent }
}
