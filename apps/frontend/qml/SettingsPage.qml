// SPDX-License-Identifier: GPL-3.0-or-later
// SETUP: everything that is not choosing a game. Saved straight away.
import QtQuick
import Zen1 1.0

Item {
    id: page
    signal back()
    signal replayIntro()
    signal openControls()
    signal openTest()
    signal openArtwork(string set, string title)
    signal openGameControls(string set, string title)
    readonly property var st: zen1.settings
    property alias sel: menu.sel
    readonly property string selTitle: {
        for (let i = 0; i < zen1.games.length; ++i)
            if (zen1.games[i].set === zen1.selectedSet) return zen1.games[i].title
        return ""
    }

    function onOff(b) { return b ? "ON" : "OFF" }
    function scaleName(v) { return ({ "smart": "SMART FIT", "original": "ORIGINAL SHAPE", "integer": "INTEGER", "pixel-perfect": "PIXEL PERFECT", "stretch": "STRETCH" })[v] || v }
    function bezelName(v) { return ({ "neon": "ZEN1 NEON", "blur": "GAME GLOW", "scenery": "SCENERY", "black": "NONE (FULL SCREEN)", "artwork": "MY BEZELS" })[v] || v }
    function handle(name) {
        if (confirm.visible) { confirm.handle(name); return }
        if (menu.handle(name)) return
        if (name === "lk") { zen1.sfx("back"); back() }
    }

    Backdrop { anchors.fill: parent; horizon: 0.86; lineOpacity: 0.3 }
    Rectangle { anchors.fill: parent; color: Theme.bg; opacity: 0.7 }

    NeonText { x: Theme.px(56); y: Theme.px(36); text: "SETUP"; size: Theme.px(48); color: "#eafcff"; glowColor: Theme.cyan }
    PixelText { anchors.right: parent.right; anchors.rightMargin: Theme.px(56); y: Theme.px(52); text: "STICK MOVE  LP SELECT  LK BACK"; size: 8; color: Theme.dim }

    MenuList {
        id: menu
        x: Theme.px(56); y: Theme.px(116)
        width: parent.width - 2 * x
        height: parent.height - y - Theme.px(90)
        rows: [
            { header: "CONTROLS" },
            { label: "Controllers: assign, swap, buttons, calibrate", value: ">", kind: "action", run: function() { page.openControls() } },
            { label: "Controller test", value: ">", kind: "action", run: function() { page.openTest() } },
            { label: "Buttons for " + (page.selTitle || "the selected game"), value: page.selTitle ? ">" : "PICK A GAME FIRST", kind: "action",
              run: function() { if (page.selTitle) page.openGameControls(zen1.selectedSet, page.selTitle) } },
            { header: "DISPLAY" },
            { label: "Game picture", key: "game.scale", kind: "choice", cur: page.st.scale, options: ["smart", "original", "integer", "pixel-perfect"],
              value: page.scaleName(page.st.scale) },
            { label: "Picture position", key: "game.anchor", kind: "choice", cur: page.st.anchor, options: ["auto", "centre", "top", "bottom"],
              value: page.st.anchor.toUpperCase() },
            { label: "Screen surround", key: "game.bezel", kind: "choice", cur: page.st.bezel, options: ["black", "blur", "scenery", "neon", "artwork"],
              value: page.bezelName(page.st.bezel) },
            { label: "Picture for " + (page.selTitle || "the selected game"), key: "pergame.scale", kind: "choice", cur: page.st.gameScale,
              options: ["default", "smart", "original", "integer", "pixel-perfect"], value: page.st.gameScale === "default" ? "SAME AS ALL" : page.scaleName(page.st.gameScale) },
            { label: "Surround for " + (page.selTitle || "the selected game"), key: "pergame.bezel", kind: "choice", cur: page.st.gameBezel,
              options: ["default", "black", "blur", "scenery", "neon", "artwork"], value: page.st.gameBezel === "default" ? "SAME AS ALL" : page.bezelName(page.st.gameBezel) },
            { label: "Position for " + (page.selTitle || "the selected game"), key: "pergame.anchor", kind: "choice", cur: page.st.gameAnchor,
              options: ["default", "auto", "centre", "top", "bottom"], value: page.st.gameAnchor === "default" ? "SAME AS ALL" : page.st.gameAnchor.toUpperCase() },
            { label: "Directions for " + (page.selTitle || "the selected game"), key: "pergame.joystick", kind: "choice", cur: page.st.gameJoy,
              options: ["default", "auto", "four-way", "eight-way"],
              value: page.st.gameJoy === "default" ? "SAME AS PLAYER" : page.st.gameJoy.toUpperCase() },
            { label: "Reset display for " + (page.selTitle || "the selected game"), value: page.st.gameCrop ? "LEARNED " + page.st.gameCrop : ">", kind: "action",
              run: function() { zen1.setSetting("pergame-reset", true) } },
            { label: "Frame timing", key: "game.sync", kind: "choice", cur: page.st.sync, options: ["display", "exact"],
              value: page.st.sync === "exact" ? "EXACT SPEED" : "SMOOTHEST" },
            { header: "AUDIO" },
            { label: "Cabinet volume (1P / 2P double press)", key: "audio.volume", kind: "choice", cur: zen1.volume, options: [0, 50, 100],
              value: zen1.volume === 0 ? "0% MUTED" : zen1.volume === 50 ? "50% LOW" : "100% FULL" },
            { label: "Menu music", key: "music.enabled", kind: "bool", cur: page.st.musicEnabled, value: page.onOff(page.st.musicEnabled) },
            { label: "Menu music volume", key: "music.volume", kind: "choice", cur: page.st.musicVolume, options: [25, 40, 60, 80, 100], value: page.st.musicVolume + "%" },
            { label: "Menu sounds", key: "sound.menu", kind: "bool", cur: page.st.menuSounds, value: page.onOff(page.st.menuSounds) },
            { label: "Menu sound volume", key: "sound.menu_volume", kind: "choice", cur: page.st.menuVolume, options: [25, 50, 70, 100], value: page.st.menuVolume + "%" },
            { label: "Insert Coin sounds", key: "insertcoin.sound", kind: "bool", cur: page.st.insertCoinSound, value: page.onOff(page.st.insertCoinSound) },
            { label: "Intro sound", key: "intro.sound", kind: "bool", cur: page.st.introSound, value: page.onOff(page.st.introSound) },
            { header: "STARTUP" },
            { label: "Startup animation", key: "intro.enabled", kind: "bool", cur: page.st.introEnabled, value: page.onOff(page.st.introEnabled) },
            { label: "Animation length", key: "intro.seconds", kind: "choice", cur: page.st.introSeconds, options: [4, 6, 8, 10], value: page.st.introSeconds + " SEC" },
            { label: "Any button skips the animation", key: "intro.skippable", kind: "bool", cur: page.st.introSkippable, value: page.onOff(page.st.introSkippable) },
            { label: "Insert Coin screen", key: "insertcoin.enabled", kind: "bool", cur: page.st.insertCoin, value: page.onOff(page.st.insertCoin) },
            { label: "Play the startup now", value: ">", kind: "action", run: function() { page.replayIntro() } },
            { header: "LIBRARY" },
            { label: "Download artwork automatically", key: "artwork.download", kind: "bool", cur: page.st.artworkDownload, value: page.onOff(page.st.artworkDownload) },
            { label: "Game card picture", key: "library.card_art", kind: "choice", cur: page.st.cardArt, options: ["boxart", "logo"],
              value: page.st.cardArt === "logo" ? "OFFICIAL LOGO" : "BOX ART / FLYER" },
            { label: "Download missing artwork now", value: ">", kind: "action", run: function() { zen1.downloadArtwork() } },
            { label: "Choose my own artwork for " + (page.selTitle || "the selected game"), value: ">", kind: "action", run: function() { page.openArtwork(zen1.selectedSet, page.selTitle) } },
            { label: "Next artwork for " + (page.selTitle || "the selected game"), value: ">", kind: "action", run: function() { zen1.nextArtwork(zen1.selectedSet) } },
            { label: "Look online again for " + (page.selTitle || "the selected game"), value: ">", kind: "action", run: function() { zen1.refreshArtwork(zen1.selectedSet) } },
            { label: "Back to automatic artwork for " + (page.selTitle || "the selected game"), value: ">", kind: "action", run: function() { zen1.resetArtwork(zen1.selectedSet) } },
            { label: "Rescan the Games folder", value: ">", kind: "action", run: function() { zen1.rescan() } },
            { header: "HIGH SCORES" },
            { label: "Reset All High Scores", value: ">", kind: "action", danger: true,
              run: function() {
                  confirm.ask("RESET ALL HIGH SCORES?",
                              "This deletes the saved high scores of EVERY game and cannot be undone. "
                              + "Arcade operator settings kept with them go back to default. "
                              + "Games, BIOS files, save states, console saves, settings and artwork are not touched.",
                              "RESET ALL", function() { zen1.resetAllHighScores() })
              } },
            { header: "SYSTEM" },
            { label: "Cabinet test card", value: ">", kind: "action", run: function() { zen1.launchTestCard() } },
            { label: "Exit Zen1 Arcade", value: ">", kind: "action", danger: true, run: function() { zen1.quit() } }
        ]
    }

    Text {
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: Theme.px(56); anchors.bottomMargin: Theme.px(24)
        elide: Text.ElideMiddle
        font.family: Theme.mono
        font.pixelSize: Theme.px(22)
        color: Theme.dim
        text: (zen1.artworkStatus !== "" ? zen1.artworkStatus + "     " : "") + "Data " + zen1.dataRoot + "   Screen " + zen1.screenInfo + "   v" + zen1.version
    }
    ConfirmOverlay { id: confirm; anchors.fill: parent }
}
