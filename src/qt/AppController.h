#pragma once
#ifdef PRG32QT_FIRMWARE_AUDIO
#include "FirmwareAudio.h"
#endif
#include "InputState.h"
#include "Runtime.h"
#include "SaveStore.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <array>
#include <functional>
#include <memory>
class FrameItem;
class GamepadBackend;
class QtAudioEngine;
class QtConsoleService;
class QtMultiplayerService;
class AppController : public QObject {
    Q_OBJECT
    // clang-format off
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool controllerConnected READ controllerConnected NOTIFY controllerChanged)
    Q_PROPERTY(QString controllerName READ controllerName NOTIFY controllerChanged)
    Q_PROPERTY(int ledR READ ledR NOTIFY ledChanged)
    Q_PROPERTY(int ledG READ ledG NOTIFY ledChanged)
    Q_PROPERTY(int ledB READ ledB NOTIFY ledChanged)
    Q_PROPERTY(double ledIntensity READ ledIntensity NOTIFY ledChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString multiplayerServerUrl READ multiplayerServerUrl WRITE setMultiplayerServerUrl NOTIFY
                   multiplayerServerUrlChanged)
    Q_PROPERTY(bool multiplayerLocalServer READ multiplayerLocalServer WRITE setMultiplayerLocalServer NOTIFY
                   multiplayerServerUrlChanged)
    Q_PROPERTY(QString multiplayerCurrentServer READ multiplayerCurrentServer NOTIFY
                   multiplayerCurrentServerChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(QString deviceIp READ deviceIp NOTIFY networkChanged)
    Q_PROPERTY(QString webApiUrl READ webApiUrl NOTIFY networkChanged)
    Q_PROPERTY(QString cartridgeName READ cartridgeName NOTIFY cartridgeChanged)
    Q_PROPERTY(bool performanceAvailable READ performanceAvailable NOTIFY cartridgeChanged)
    Q_PROPERTY(QString performanceState READ performanceState NOTIFY performanceChanged)
    Q_PROPERTY(QString preferredOrientation READ preferredOrientation WRITE setPreferredOrientation NOTIFY
                   displayPreferencesChanged)
    Q_PROPERTY(bool fullScreen READ fullScreen WRITE setFullScreen NOTIFY displayPreferencesChanged)
    Q_PROPERTY(QString performanceMode READ performanceMode WRITE setPerformanceMode NOTIFY performanceModeChanged)
    Q_PROPERTY(int framesPerSecond READ framesPerSecond NOTIFY frameStatsChanged)
    Q_PROPERTY(bool statusBarsEnabled READ statusBarsEnabled WRITE setStatusBarsEnabled NOTIFY
                   displayPreferencesChanged)
    Q_PROPERTY(bool debugEnabled READ debugEnabled WRITE setDebugEnabled NOTIFY debugChanged)
    Q_PROPERTY(bool debugInstrumentation READ debugInstrumentation WRITE setDebugInstrumentation NOTIFY debugChanged)
    Q_PROPERTY(QString debugAssembly READ debugAssembly NOTIFY debugChanged)
    Q_PROPERTY(QVariantList debugAssemblyRows READ debugAssemblyRows NOTIFY debugChanged)
    Q_PROPERTY(QString debugRegisters READ debugRegisters NOTIFY debugChanged)
    Q_PROPERTY(QString debugMemory READ debugMemory NOTIFY debugChanged)
    Q_PROPERTY(QString debugPhase READ debugPhase NOTIFY debugChanged)
    Q_PROPERTY(QString debugView READ debugView NOTIFY debugChanged)
    Q_PROPERTY(QString debugBreakpoints READ debugBreakpoints NOTIFY debugChanged)
    Q_PROPERTY(double debugSpeed READ debugSpeed WRITE setDebugSpeed NOTIFY debugChanged)
    Q_PROPERTY(QString telemetryInputMask READ telemetryInputMask NOTIFY debugChanged)
    Q_PROPERTY(QVariantList telemetryWaveformLeft READ telemetryWaveformLeft NOTIFY debugChanged)
    Q_PROPERTY(QVariantList telemetryWaveformRight READ telemetryWaveformRight NOTIFY debugChanged)
    Q_PROPERTY(QString telemetryPerformance READ telemetryPerformance NOTIFY debugChanged)
    Q_PROPERTY(bool uploadActive READ uploadActive NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadName READ uploadName NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadSlot READ uploadSlot NOTIFY uploadChanged)
    Q_PROPERTY(int uploadProgress READ uploadProgress NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadResult READ uploadResult NOTIFY uploadChanged)
    // clang-format on

  public:
    explicit AppController(QObject* p = nullptr);
    ~AppController() override;
    QString status() const {
        return status_;
    }
    bool controllerConnected() const;
    QString controllerName() const;
    int ledR() const {
        return led_.r;
    }
    int ledG() const {
        return led_.g;
    }
    int ledB() const {
        return led_.b;
    }
    double ledIntensity() const {
        return led_.intensity;
    }
    bool running() const {
        return running_;
    }
    bool paused() const {
        return paused_;
    }
    QString deviceIp() const {
        return deviceIp_;
    }
    QString webApiUrl() const {
        return deviceIp_.isEmpty() ? QString() : QString("http://%1:8080").arg(deviceIp_);
    }
    QString cartridgeName() const {
        return cartridgeName_;
    }
    bool performanceAvailable() const {
        return performanceAvailable_;
    }
    QString performanceState() const;
    QString preferredOrientation() const {
        return preferredOrientation_;
    }
    bool fullScreen() const {
        return fullScreen_;
    }
    QString performanceMode() const {
        return performanceMode_;
    }
    bool statusBarsEnabled() const {
        return statusBarsEnabled_;
    }
    int framesPerSecond() const {
        return framesPerSecond_;
    }
    bool debugEnabled() const {
        return debugEnabled_;
    }
    bool debugInstrumentation() const {
        return debugInstrumentation_;
    }
    QString debugAssembly() const;
    QVariantList debugAssemblyRows() const;
    QString debugRegisters() const;
    QString debugMemory() const;
    QString debugPhase() const;
    QString debugView() const {
        return debugView_;
    }
    double debugSpeed() const {
        return debugSpeed_;
    }
    QString debugBreakpoints() const;
    QString telemetryInputMask() const;
    QVariantList telemetryWaveformLeft() const;
    QVariantList telemetryWaveformRight() const;
    QString telemetryPerformance() const;
    bool uploadActive() const {
        return uploadActive_;
    }
    QString uploadName() const {
        return uploadName_;
    }
    QString uploadSlot() const {
        return uploadSlot_;
    }
    int uploadProgress() const {
        return uploadProgress_;
    }
    QString uploadResult() const {
        return uploadResult_;
    }
    void setUploadState(
        bool active, const QString& name, const QString& slot, int progress, const QString& result = {});
    QJsonObject runtimeJson() const;
    QJsonArray gamesJson() const;
    QJsonObject performanceJson() const;
    QJsonObject memoryJson() const;
    QJsonObject debugJson(uint32_t address = 0, int length = 128) const;
    bool debugCommand(const QJsonObject& command, QString& error);
    QJsonArray scoresJson() const;
    bool submitScore(const QJsonObject&, QString&);
    QByteArray screenshotBmp() const;
    bool uploadSlot(int, const QByteArray&, QString&);
    /** Run the cartridge stored in a slot. One this host cannot run leaves the current one running. */
    bool selectSlot(int, QString&);
    Q_INVOKABLE bool loadBytes(const QByteArray&, const QString& suggestedName = {});
    Q_INVOKABLE bool loadFile(const QUrl&);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void setDebugEnabled(bool enabled);
    Q_INVOKABLE void setDebugInstrumentation(bool enabled);
    Q_INVOKABLE bool debugStep();
    /** Move the disassembly view to init, update, draw, or the live program counter. */
    Q_INVOKABLE void showDebugEntry(const QString& entry);
    /** Add or remove an instruction breakpoint at a guest address. */
    Q_INVOKABLE bool toggleBreakpoint(const QString& address);
    /** Set the debugger's continuous-playback rate multiplier. */
    Q_INVOKABLE void setDebugSpeed(double speed);
    Q_INVOKABLE void inspectMemory(const QString& address, int length = 128);
    Q_INVOKABLE void setButton(int, bool);
    Q_INVOKABLE void setDirectional(int);
    Q_INVOKABLE void setKeyboardButton(int, bool);
    Q_INVOKABLE void clearKeyboard();
    /**
     * A key typed on the player's keyboard, for prg32_read_key (ABI #179): `text` is the character the
     * key produced, `key` its Qt::Key code, and `modifiers` its Qt::KeyboardModifiers. Ctrl and Alt go in the
     * high byte (ABI 1.20); on macOS they are the Control and Option keys, and Command adds nothing.
     */
    Q_INVOKABLE void typeKey(int key, const QString& text, int modifiers = 0);
    /**
     * The TYPE request of the device protocol and of POST /api/type: {"text": ...}. Returns
     * {"ok":true,"typed":n,"pending":n}, or {"ok":false,"error":...} with the firmware's error text.
     */
    QJsonObject typeRequest(const QByteArray& json);
    Q_INVOKABLE void attachFrame(QObject*);
    Q_INVOKABLE void playStartupTone();
    Q_INVOKABLE void runPerformanceTest();
    /** Multiplayer state for `/api/runtime`: server in use, whether it is local, player ID (0 until
     * `welcome`), and the number of live peers. */
    /** The audio output's queue and underrun counters for `/api/runtime` (`audio_output`). */
    QJsonObject audioOutputJson() const;
    QJsonObject multiplayerJson() const;
    /** Typed multiplayer server address, normalized; empty when none is set. */
    QString multiplayerServerUrl() const;
    /**
     * Persist the typed multiplayer server address, as the firmware's SETUP > MULTIPLAYER SETUP > SERVER URL
     * saves it. A bare host gets port 8081; invalid text is refused and the previous address kept.
     */
    void setMultiplayerServerUrl(const QString& url);
    /** Whether a multiplayer server found on the local network comes first (firmware LOCAL SERVER). */
    bool multiplayerLocalServer() const;
    /** Persist the LOCAL SERVER setting. */
    void setMultiplayerLocalServer(bool enabled);
    /** The multiplayer server in use: "LOCAL (ws://...)", an address, or a search in progress. */
    QString multiplayerCurrentServer() const;
    /** Press device-protocol keys for holdMs; they release by themselves. */
    void pressRemoteKeys(quint32 mask, int holdMs);
    /** End a device-protocol press early. */
    void releaseRemoteKeys(quint32 mask);
    /** Device-protocol keys still down. */
    quint32 remoteKeys() const;
    /**
     * Queue typed characters for the running cartridge's prg32_read_key(), all of them or none.
     * @param keys PRG32 key values; the caller has already checked that each can be typed.
     * @param pending receives the keys waiting afterwards.
     * @return false, with nothing queued, when the 32-key queue has too little room.
     */
    bool typeKeys(const std::vector<uint16_t>& keys, size_t& pending);
    /** The cartridge saves of every application (save ABI 1.9), persisted under PRG32Saves/. */
    prg32::SaveStore& saves() {
        return saves_;
    }
    /** Stored cartridge slots, cart0 to cart7, matching the firmware's partition table. */
    static constexpr int CartridgeSlotCount = prg32::ConsoleService::SlotCount;
    /** Where cartridges' store:/ addresses and installations find the Cartridge Store (ABI 1.21). */
    void setStoreUrlProvider(std::function<QUrl()> provider);
    /** Select the player layout independently from the physical window orientation. */
    void setPreferredOrientation(const QString& orientation);
    /** Persist whether the desktop player should occupy the full screen. */
    void setFullScreen(bool enabled);
    /** Persist and apply the cartridge-visible performance profile. */
    void setPerformanceMode(const QString& mode);
    /** Persist whether the firmware-style top and bottom status bars are shown. */
    void setStatusBarsEnabled(bool enabled);
  signals:
    void multiplayerServerUrlChanged();
    void multiplayerCurrentServerChanged();
    /** A host started a cartridge over the device protocol: the player page must show it. */
    void playerRequested();
    /** The restart buttons were held and no cartridge starts by itself: show the Setup page. */
    void setupRequested();
    void statusChanged();
    void controllerChanged();
    void ledChanged();
    void runningChanged();
    void pausedChanged();
    void networkChanged();
    void cartridgeChanged();
    void performanceChanged();
    void displayPreferencesChanged();
    void performanceModeChanged();
    void frameStatsChanged();
    void debugChanged();
    void uploadChanged();

  private:
    void setStatus(QString);
    /** loadBytes() for a cartridge that came from `slot`, or from none (-1). */
    bool loadImage(const QByteArray& bytes, const QString& suggestedName, int slot);
    /**
     * Start the slot the cartridge asked for with ABI #43 or #46, between two frames.
     * @return true when the cartridge that asked is gone; false when it runs on.
     */
    bool startRequestedSlot();
    /** Read the restart buttons (A+B+DOWN) once. @return true when they have been held long enough. */
    bool restartHeld();
    /**
     * What the console does on A+B+DOWN: start the default slot. Without one, go back to the slot whose
     * cartridge started this one, and without that to the Setup page.
     */
    void restartConsole();
    /** Give the pointer over the game picture to a cartridge that reads the mouse. */
    void updateMouseCapture();
    void saveCartridge(const QByteArray&, const QString&);
    void updateFrame();
    void updateTimerInterval();
    uint32_t debugExecutionAddress() const;
    bool pauseAtBreakpoint();
    void refreshIp();
    QString slotPath(int) const;
    prg32::Runtime rt_;
#ifdef PRG32QT_FIRMWARE_AUDIO
    prg32::FirmwareAudio firmwareAudio_;
    prg32::NullAudioSink silentSink_;
#endif
    QTimer timer_, ipTimer_;
    InputState input_;
    LongPress restartPress_;
    QElapsedTimer restartClock_;
    /** Slot of the cartridge that started the running one with ABI #43 or #46, or -1. */
    int launcherSlot_ = -1;
    QString status_, deviceIp_, cartridgeName_;
    QString preferredOrientation_ = "auto";
    QString performanceMode_ = "accurate";
    QByteArray currentBytes_;
    QPointer<FrameItem> frame_;
    GamepadBackend* gamepad_ = nullptr;
    std::unique_ptr<QtAudioEngine> audio_;
    std::unique_ptr<QtMultiplayerService> multiplayer_;
    std::unique_ptr<QtConsoleService> console_;
    /** Firmware button bits 0 to 10. */
    static constexpr int RemoteKeyBits = 11;
    /**
     * Release remote keys whose hold has passed and that two frame reads have returned (the firmware's
     * remote key table), so a press is never lost between two frames.
     */
    void releaseExpiredRemoteKeys();
    /** Count one frame's read of the remote keys that are down. */
    void noteRemoteKeysRead();
    QElapsedTimer remoteKeyClock_;
    std::array<qint64, RemoteKeyBits> remoteKeyDeadlines_{};
    /** Frame reads that returned each remote key since it went down. */
    std::array<int, RemoteKeyBits> remoteKeyReads_{};
    /** Directory of the persisted `.prg32sav` containers. */
    QString savesPath() const;
    /** Read every persisted save into saves_ and install the file persistence. */
    void loadSaves();
    prg32::SaveStore saves_;
    prg32::RGBState led_{};
    bool running_ = false, paused_ = false, performanceAvailable_ = false;
    bool fullScreen_ = false;
    bool statusBarsEnabled_ = false;
    bool debugEnabled_ = false;
    bool debugInstrumentation_ = true;
    QString debugMemoryError_;
    uint32_t debugMemoryAddress_ = 0;
    int debugMemoryLength_ = 128;
    QString debugView_ = "pc";
    bool uploadActive_ = false;
    QString uploadName_, uploadSlot_, uploadResult_;
    int uploadProgress_ = 0;
    uint32_t debugViewAddress_ = 0;
    QSet<uint32_t> debugBreakpoints_;
    bool ignoreBreakpointOnce_ = false;
    double debugSpeed_ = 1.0;
    uint32_t debugFrameInput_ = 0;
    int debugInstructionsThisFrame_ = 0;
    int debugInstructionsPerFrame_ = 8192;
    uint64_t frameCount_ = 0;
    QElapsedTimer frameRateTimer_;
    /**
     * Real time since the cartridge started or resumed. The firmware audio engine is kept
     * AudioLeadNanoseconds ahead of it, as the console's audio task mixes on its own clock.
     */
    QElapsedTimer audioClock_;
    /** Engine time, in nanoseconds, when audioClock_ was last restarted. */
    uint64_t audioClockBaseNanoseconds_ = 0;
    /**
     * Sound queued ahead of real time: more than the 49 ms the slowest measured frame takes (Pompeii on an
     * iPhone 12), so a late frame does not empty the output device's queue.
     */
    static constexpr uint64_t AudioLeadNanoseconds = 120'000'000ull;
    /** audioClock_ starts at the next finished frame (set at load and resume). */
    bool audioClockPending_ = true;
    /** Have the next finished frame restart audioClock_ from the engine's time (load and resume). */
    void restartAudioClock();
    int framesPerSecond_ = 0;
    int frameRateCount_ = 0;
    qint64 lastExecutionMicroseconds_ = 0;
};
