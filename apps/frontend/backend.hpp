// SPDX-License-Identifier: GPL-3.0-or-later
//
// Frontend state exposed to QML as `zen1`: the game library (from the
// engine's own --scan), artwork, launching games and the test card,
// settings, sound effects, and the controller system (assignment, button
// remapping, live test and joystick calibration).
#pragma once

#include "artwork_fetcher.hpp"
#include "input_watcher.hpp"
#include "intro_audio.hpp"
#include "menu_music.hpp"

#include "zen1/input/calibration.hpp"
#include "zen1/input/gesture.hpp"
#include "zen1/input/mapping.hpp"
#include "zen1/input/game_controls.hpp"
#include "zen1/input/menu_nav.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QFileSystemWatcher>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <cstdint>
#include <map>

#include <array>
#include <vector>

class ArtCache;
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString dataRoot READ dataRoot NOTIFY changed)
    Q_PROPERTY(QString gamesDir READ gamesDir NOTIFY changed)
    Q_PROPERTY(QString screenInfo READ screenInfo NOTIFY changed)
    Q_PROPERTY(QString player1 READ player1 NOTIFY changed)
    Q_PROPERTY(QString player2 READ player2 NOTIFY changed)
    Q_PROPERTY(bool player1Assigned READ player1Assigned NOTIFY changed)
    Q_PROPERTY(bool player2Assigned READ player2Assigned NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool engineRunning READ engineRunning NOTIFY changed)
    Q_PROPERTY(QString runningTitle READ runningTitle NOTIFY changed)
    Q_PROPERTY(double exitProgress READ exitProgress NOTIFY exitProgressChanged)
    Q_PROPERTY(QVariantList games READ games NOTIFY gamesChanged)
    // What the library grid shows: collections and loose games, or the games
    // of the open collection (folders inside Games; see zen1/collections.hpp).
    Q_PROPERTY(QVariantList libraryItems READ libraryItems NOTIFY libraryChanged)
    Q_PROPERTY(QString openCollection READ openCollection NOTIFY libraryChanged)
    Q_PROPERTY(QString selectedSet READ selectedSet WRITE setSelectedSet NOTIFY selectedChanged)
    Q_PROPERTY(bool captureActive READ captureActive NOTIFY captureChanged)
    Q_PROPERTY(QString capturePrompt READ capturePrompt NOTIFY captureChanged)
    // A per-game control capture also takes a keyboard key (QML forwards key presses).
    Q_PROPERTY(bool captureWantsKeys READ captureWantsKeys NOTIFY captureChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList p1Map READ p1Map NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QVariantMap p1Live READ p1Live NOTIFY liveChanged)
    Q_PROPERTY(QVariantMap p2Live READ p2Live NOTIFY liveChanged)
    Q_PROPERTY(QVariantMap calibration READ calibration NOTIFY calibrationChanged)
    Q_PROPERTY(QString artworkStatus READ artworkStatus NOTIFY artworkChanged)
    Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
    Q_PROPERTY(QVariantList p1Mapping READ p1Mapping NOTIFY mappingChanged)
    Q_PROPERTY(QVariantList p2Mapping READ p2Mapping NOTIFY mappingChanged)
    Q_PROPERTY(QVariantList gestureProgress READ gestureProgress NOTIFY gestureChanged)

public:
    explicit Backend(QObject* parent = nullptr);
    ~Backend() override;

    bool init(QString* error);
    void setScreenInfo(const QString& s);
    void setEngineDir(const QString& dir) { engineDir_ = dir; }

    QString version() const;
    QString dataRoot() const { return dataRoot_; }
    QString gamesDir() const { return gamesDir_; }
    QString screenInfo() const { return screenInfo_; }
    QString player1() const { return input_.playerStatus(0); }
    QString player2() const { return input_.playerStatus(1); }
    bool player1Assigned() const { return input_.assigned(0); }
    bool player2Assigned() const { return input_.assigned(1); }
    QString message() const { return message_; }
    bool engineRunning() const { return engine_ != nullptr; }
    QString runningTitle() const { return runningTitle_; }
    double exitProgress() const { return exitProgress_; }
    QVariantList games() const { return games_; }
    QVariantList libraryItems() const { return items_; }
    QString openCollection() const { return openCollection_; }
    QString selectedSet() const { return selectedSet_; }
    void setSelectedSet(const QString& s);
    bool captureActive() const { return captureMode_ != CaptureMode::None; }
    QString capturePrompt() const { return capturePrompt_; }
    QVariantMap settings() const;
    QVariantList p1Map() const;
    QVariantList devices() const;
    QVariantMap p1Live() const { return liveMap(0); }
    QVariantMap p2Live() const { return liveMap(1); }
    QVariantMap calibration() const;
    QString artworkStatus() const { return artworkStatus_; }
    int volume() const { return volume_; }
    QVariantList p1Mapping() const { return mapping(0); }
    QVariantList p2Mapping() const { return mapping(1); }
    QVariantList gestureProgress() const { return {gestureProgress_[0], gestureProgress_[1]}; }

    Q_INVOKABLE void rescan();
    Q_INVOKABLE void enterCollection(const QString& name);
    Q_INVOKABLE void leaveCollection();
    Q_INVOKABLE void launchGame(const QString& set);
    Q_INVOKABLE void launchTestCard();
    Q_INVOKABLE void setSetting(const QString& key, const QVariant& value);
    Q_INVOKABLE void playIntroSound(double seconds);
    Q_INVOKABLE void stopIntroSound();
    Q_INVOKABLE void sfx(const QString& name);
    // Player choice (Player 1 / Player 2 / Both / Cancel): the rules live in
    // zen1/input/menu_nav.hpp. Returns {kind: none|move|confirm|cancel, choice}.
    Q_INVOKABLE void pickerReset(int choice = 0);
    Q_INVOKABLE bool player2MenuEvent(const QString& name) const { return zen1::input::player2MenuEvent(name.toStdString()); }
    Q_INVOKABLE QVariantMap pickerEvent(int fromPlayer, const QString& name);
    Q_INVOKABLE void refreshControllers();
    Q_INVOKABLE void startAssign(int player);
    Q_INVOKABLE void startRemap(int player);
    Q_INVOKABLE void cancelCapture();
    Q_INVOKABLE void swapPlayers();
    Q_INVOKABLE void unassign(int player);
    Q_INVOKABLE void resetControls();
    // Detected-controller list: assign device `index` (from `devices`) to
    // player 0 (P1), 1 (P2) or 2 (both: one board wired to both panels).
    Q_INVOKABLE void assignDevice(int index, int player);
    // Per-action remapping: press the input for one action of one player.
    Q_INVOKABLE void startBind(int player, const QString& action);
    Q_INVOKABLE void clearBind(int player, const QString& action);
    // Per-game controls (SETUP > Controls for this game). Rows: {action, label, buttons, key, kind}.
    Q_INVOKABLE QVariantList gameControlRows(const QString& set) const;
    Q_INVOKABLE void startGameBind(const QString& set, const QString& action);
    Q_INVOKABLE void stepGameButton(const QString& set, const QString& action, int dir);
    Q_INVOKABLE void clearGameKey(const QString& set, const QString& action);
    Q_INVOKABLE void resetGameControls(const QString& set);
    Q_INVOKABLE void gameKeyCaptured(int qtKey, const QString& text);
    // Saved arcade high scores (console games keep theirs in their own saves).
    QString scoreKey(const QString& set) const;
    Q_INVOKABLE bool hasHighScores(const QString& set) const;
    Q_INVOKABLE void resetHighScores(const QString& set);
    Q_INVOKABLE void resetAllHighScores();
    bool captureWantsKeys() const { return captureMode_ == CaptureMode::GameBind; }
    Q_INVOKABLE void resetMapping(int player);
    Q_INVOKABLE void swapMappings();
    // Cabinet volume: exactly 0, 50 or 100 %.
    Q_INVOKABLE void setVolume(int percent);
    Q_INVOKABLE void volumeStep(int direction);
    // Menu music plays on screens that ask for it (INSERT COIN, library, setup).
    Q_INVOKABLE void setMusicScene(bool on);
    Q_INVOKABLE void clearMessage() { setMessage(QString()); }
    Q_INVOKABLE void quit() { emit quitRequested(); }
    // Artwork
    Q_INVOKABLE void downloadArtwork();
    // The grid's pictures: "image://art/..." for a file URL (kept in the thumbnail cache), whether it is in memory
    // already (then it shows with no wait), and the cache's counters.
    Q_INVOKABLE QString thumb(const QString& fileUrl) const;
    Q_INVOKABLE bool thumbReady(const QString& thumbUrl) const;
    Q_INVOKABLE QVariantMap artworkStats() const;
    Q_INVOKABLE void resetArtworkStats();
    void setArtCache(ArtCache* c);
    bool warmingThumbnails() const { return warming_; }
    Q_INVOKABLE void nextArtwork(const QString& set);
    Q_INVOKABLE void resetArtwork(const QString& set);
    // Own artwork: images found in Artwork/import, Pictures, Downloads and
    // Desktop (newest first); choosing one copies it as the game's artwork.
    Q_INVOKABLE QVariantList imageFiles() const;
    Q_INVOKABLE void setCustomArtwork(const QString& set, const QString& file);
    Q_INVOKABLE void refreshArtwork(const QString& set);  // forget the cached download and look again
    // Calibration wizard: begin(player) -> centre -> range -> adjust -> save/cancel
    Q_INVOKABLE void calibrationBegin(int player);
    Q_INVOKABLE void calibrationStep();
    Q_INVOKABLE void calibrationDeadzone(int delta);
    Q_INVOKABLE void calibrationSave();
    Q_INVOKABLE void calibrationCancel();
    Q_INVOKABLE void calibrationReset(int player);

    void useDemoLibrary(bool withCollection = false);

signals:
    void changed();
    void exitProgressChanged();
    void gamesChanged();
    void libraryChanged();
    void selectedChanged();
    void captureChanged();
    void settingsChanged();
    void liveChanged();
    void calibrationChanged();
    void artworkChanged();
    void control(int player, const QString& name);  // menu input from the panels
    void volumeChanged();
    void volumeShown();      // a volume change to show in the overlay
    void mappingChanged();
    void gameControlsChanged();
    void gestureChanged();
    void gameStarted();
    void engineReady();
    void gameExited();
    void quitRequested();

private:
    enum class CaptureMode { None, Assign, Remap, Bind, GameBind };
    struct GameCtl {
        QString title, key;
        std::vector<std::string> names;  // the game's name for each of the 6 slots
        std::filesystem::path file;
    };
    bool gameCtl(const QString& set, GameCtl& out) const;
    bool saveGameCtl(const GameCtl& g, const zen1::input::GameControls& c, const QString& done);
    QString gameBindSet_, gameBindAction_;
    QVariantList mapping(int player) const;
    void gestureTick();
    void updateMusic(int fadeMs = 600);
    float masterGain() const;
    bool saveMaps(const std::array<zen1::input::PanelButtonMap, 2>& maps);
    void setMessage(const QString& m);
    void onEngineLine(const QString& line);
    void checkExitHold();
    void startEngine(const QStringList& args, const QString& title, const QString& set);
    void onCaptured(int deviceIndex, const QString& bind);
    void finishCapture(const QString& msg);
    void applyArtwork();
    QStringList artworkCandidates(const QString& set) const;
    QString artKey(const QString& set) const;
    QString artworkRegistryFile() const;
    QString registeredName(const QString& key) const;
    void nameCartridges();
    bool resolveConsoleNames(const QString& console);
    QHash<QString, std::map<std::uint32_t, std::string>> datCache_;
    std::map<std::string, std::string> arcadeNames_;  // set -> description (libretro-database), once read
    void refreshArtKeys();
    QHash<QString, QString> artKeys_;  // set -> content key, rebuilt with the artwork
    bool logoFirst_ = false;           // SETUP: game cards show the official logo first
    void startArtworkDownload(bool userRequested);  // userRequested: also look again for what was not found
    void runArtworkPictures();
    void artworkRunFinished(const ArtReport& r);
    ArtSources artworkSources() const;
    QString artworkLedgerFile() const;
    void loadArtworkLedger();
    bool artFileGood(const QString& path) const;
    void warmThumbnails();
    bool resolveArcadeNames();
    QString arcadeNamesFile() const;
    void artFileBroken(const QString& path);
    void buildLibrary();
    QString collageFor(const QString& name, const QVariantList& members);
    void watchGameFolders();
    QVariantMap liveMap(int player) const;
    void calibrationTick();

    QString dataRoot_, gamesDir_, configsDir_, controlsFile_, settingsFile_, displayFile_, libraryFile_,
        artworkDir_, engineDir_;
    QString screenInfo_, message_, runningTitle_, runningSet_, engineError_, selectedSet_;
    QVariantList games_;
    QVariantList items_;
    QString openCollection_;
    QStringList collections_;     // folders that are collections (from the scan)
    QStringList collagesInUse_;
    InputWatcher input_;
    IntroAudioPlayer introAudio_;
    SfxPlayer sfx_;
    zen1::input::MenuDebounce debounce_;
    zen1::input::PlayerPicker picker_;
    void deliverControl(int player, const QString& name);
    QLocalServer server_;
    QPointer<QLocalSocket> link_;
    QProcess* engine_ = nullptr;
    QTimer holdTimer_;
    QElapsedTimer holdClock_;
    double exitProgress_ = 0.0;

    CaptureMode captureMode_ = CaptureMode::None;
    QTimer captureTimeout_;    // no press at all for this long: stop, and say so
    QTimer virtualHint_;       // a press reached only Steam's virtual pad: explain
    QString captureBasePrompt_;
    bool beginCaptureOn(const std::string& onlyEventPath, const QString& prompt);
    int capturePlayer_ = 0;
    int captureStep_ = 0;
    int captureDevice_ = -1;
    std::vector<int> captureButtons_;
    QString capturePrompt_;

    zen1::input::Action captureAction_ = zen1::input::Action::B1;
    QString pendingBind_;  // conflicting input waiting for "press again to confirm"

    QTimer gestureTimer_;
    QElapsedTimer gestureClock_;
    std::array<zen1::input::ButtonGesture, 2> gesture_{};
    std::array<double, 2> gestureProgress_{};
    std::array<bool, 2> prevVolumeDown_{}, prevVolumeUp_{};
    int volume_ = 100;
    MusicPlayer music_;
    bool musicScene_ = false;
    QTimer engineKill_;

    QFileSystemWatcher gamesWatcher_;
    QFileSystemWatcher devWatcher_;  // /dev/input: panels plugged in or out while Zen1 runs
    QTimer devTimer_;
    QTimer rescanTimer_;      // new files in Games: rescan after things settle
    QTimer artworkApply_;     // show downloaded artwork as it arrives
    QTimer artworkRetry_;     // try again later after a network failure
    bool rescanAfterGame_ = false;

    QNetworkAccessManager net_;
    zen1::artwork::Ledger ledger_;            // what was looked for, what came of it, when to look again
    ArtworkFetcher fetcher_{&net_, &ledger_};
    ArtCache* artCache_ = nullptr;
    std::atomic<bool> warming_{false};
    int artworkPhase_ = 0;                    // 1: the No-Intro lists, 2: the pictures
    bool artworkForce_ = false, artworkRerun_ = false;
    int artworkHave_ = 0, artworkWaiting_ = 0, artworkRetryCount_ = 0;
    QString artworkDatProblem_;
    QStringList artworkDatTried_;  // the lists asked for in this run
    mutable QHash<QString, QPair<qint64, qint64>> goodFiles_;  // path -> (size, mtime) of files already checked
    QString artworkStatus_;

    int calPlayer_ = -1;
    QString calStep_;  // intro, centre, range, adjust
    QTimer calTimer_;
    QElapsedTimer calClock_;
    zen1::input::CalibrationRecorder calRecorder_;
    zen1::input::StickCalibration calResult_;
};
