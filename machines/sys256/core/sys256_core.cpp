// SPDX-License-Identifier: GPL-3.0-or-later
//
// Zen1's System 256 machine on Play!'s PS2 core (BSD-2-Clause, Copyright (c)
// 2006-2026 Jean-Philip Desjardins). Built inside the Play! CMake project
// (machines/sys256/core/CMakeLists.txt).
//
// Timing: the core runs on its own thread, one frame ahead of what Zen1 shows. At each
// vertical blank it files that frame's sound and (once the graphics thread has drawn it)
// picture, and waits if it is already far enough ahead. One runFrame() takes one finished
// frame, so Zen1's own pacing, pause and fast-forward apply, and a frame that takes longer
// than usual is covered by the one in hand instead of being a stutter. Video: Play!'s
// OpenGL ES GS renderer on an offscreen EGL surface, read back every flip.
// Audio: the SPU2 output (44.1 kHz stereo) goes to Zen1's mixer.
#include "sys256_core.hpp"

#include "PS2VM.h"
#include "ee/PS2OS.h"
#include "PS2VM_Preferences.h"
#include "AppConfig.h"
#include "ControllerInfo.h"
#include "PadHandler.h"
#include "sound/SoundHandler.h"
#include "gs/GSH_OpenGL/GSH_OpenGL.h"
#include "ui_shared/ArcadeDefinition.h"
#include "ui_shared/arcadedrivers/NamcoSys246Driver.h"
#include "iop/namco_sys246/Iop_NamcoSys246.h"

#include <unistd.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace zen1::sys256 {
namespace {
std::filesystem::path g_settingsDir;  // set before Play!'s configuration is first used
std::filesystem::path GetBasePathForZen1() {
    return g_settingsDir.empty() ? std::filesystem::temp_directory_path() / "zen1-play" : g_settingsDir;
}
}  // namespace
}  // namespace zen1::sys256

// Play!'s front ends define where its configuration lives; Zen1 keeps it in its own data folder.
fs::path CAppConfig::GetBasePath() const {
    return zen1::sys256::GetBasePathForZen1();
}

namespace zen1::sys256 {
namespace {

using Button = PS2::CControllerInfo::BUTTON;

// ---- video ----
// Opens a headless OpenGL ES 3.2 target through EGL: surfaceless Mesa first (no window system
// needed, GPU or software), then the default display. Returns "" or the reason it failed (and
// leaves nothing open). With makeCurrent false it only proves the pieces can be created.
std::string eglOpen(int w, int h, bool makeCurrent, EGLDisplay& display, EGLSurface& surface, EGLContext& context) {
    display = EGL_NO_DISPLAY;
    surface = EGL_NO_SURFACE;
    context = EGL_NO_CONTEXT;
    auto fail = [&](const std::string& why) {
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        if (display != EGL_NO_DISPLAY) eglTerminate(display);
        display = EGL_NO_DISPLAY;
        surface = EGL_NO_SURFACE;
        context = EGL_NO_CONTEXT;
        char code[32];
        std::snprintf(code, sizeof code, " (EGL error 0x%x)", static_cast<unsigned>(eglGetError()));
        return why + code;
    };
    auto getPlatformDisplay =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (getPlatformDisplay) display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major = 0, minor = 0;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
            display = EGL_NO_DISPLAY;
            return fail("EGL is not available (no usable graphics driver)");
        }
    }
    const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                                    EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    if (!eglChooseConfig(display, configAttribs, &config, 1, &count) || count == 0)
        return fail("no OpenGL ES 3 configuration through EGL");
    const EGLint pbufferAttribs[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    surface = eglCreatePbufferSurface(display, config, pbufferAttribs);
    if (surface == EGL_NO_SURFACE) return fail("cannot create the off-screen surface");
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
    if (context == EGL_NO_CONTEXT) return fail("cannot create an OpenGL ES 3.2 context");
    if (makeCurrent && !eglMakeCurrent(display, surface, surface, context)) return fail("eglMakeCurrent failed");
    return {};
}

class HeadlessGs : public CGSH_OpenGL {
public:
    using Picture = std::shared_ptr<const std::vector<std::uint32_t>>;

    HeadlessGs(int w, int h)
        : w_(w), h_(h), pixels_(std::make_shared<std::vector<std::uint32_t>>(static_cast<size_t>(w) * h, 0xff000000u)) {
        pboFailed_ = std::getenv("ZEN1_PLAY_SYNC_READBACK") != nullptr;  // diagnostics: the old waiting copy
    }

    void InitializeImpl() override {
        // Runs on Play!'s GS thread, where an exception has no handler and would abort the whole
        // engine. The machine's constructor probes EGL first (eglOpen with no make-current), so a
        // missing driver normally never gets here; if it still fails, say why and exit deliberately.
        const std::string err = eglOpen(w_, h_, true, display_, surface_, context_);
        if (!err.empty()) {
            std::fprintf(stderr, "zen1-engine: System 256 graphics could not start: %s\n", err.c_str());
            std::fflush(stderr);
            std::_Exit(3);
        }
        renderer_ = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        PRESENTATION_PARAMS p;
        p.windowWidth = static_cast<unsigned int>(w_);
        p.windowHeight = static_cast<unsigned int>(h_);
        p.mode = PRESENTATION_MODE_FIT;
        SetPresentationParams(p);
        CGSH_OpenGL::InitializeImpl();
    }

    void ReleaseImpl() override {
        CGSH_OpenGL::ReleaseImpl();
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        eglTerminate(display_);
    }

    void PresentBackbuffer() override {
        const size_t bytes = static_cast<size_t>(w_) * h_ * 4;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        // Asynchronous read-back: this frame is copied into one pixel buffer while the previous
        // frame's copy is read from the other, so the CPU does not wait for the GPU to finish
        // drawing every frame (the picture shown is one frame behind). If mapping fails, the
        // direct (waiting) copy is used, as before.
        if (!pbo_[0] && !pboFailed_) {
            glGenBuffers(2, pbo_);
            for (GLuint b : pbo_) {
                glBindBuffer(GL_PIXEL_PACK_BUFFER, b);
                glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, GL_STREAM_READ);
            }
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            pboFailed_ = glGetError() != GL_NO_ERROR;
        }
        const unsigned char* src = nullptr;
        if (!pboFailed_) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_[pboIndex_]);
            glReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            if (pboFrames_ > 0) {
                glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_[pboIndex_ ^ 1]);
                src = static_cast<const unsigned char*>(
                    glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(bytes), GL_MAP_READ_BIT));
                if (!src) pboFailed_ = true;
            }
            ++pboFrames_;
            pboIndex_ ^= 1;
        }
        if (pboFailed_) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            readback_.resize(bytes);
            glReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, readback_.data());
            src = readback_.data();
        }
        if (src) {
            auto fresh = std::make_shared<std::vector<std::uint32_t>>(static_cast<size_t>(w_) * h_);
            for (int y = 0; y < h_; ++y) {  // GL rows are bottom-up
                const unsigned char* row = &src[static_cast<size_t>(h_ - 1 - y) * w_ * 4];
                std::uint32_t* dst = &(*fresh)[static_cast<size_t>(y) * w_];
                for (int x = 0; x < w_; ++x, row += 4)
                    dst[x] = 0xff000000u | (std::uint32_t(row[0]) << 16) | (std::uint32_t(row[1]) << 8) | row[2];
            }
            pixels_ = std::move(fresh);
        }
        if (!pboFailed_ && src) glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        eglSwapBuffers(display_, surface_);
    }

    // Core thread: once everything drawn so far is done, hands over the picture as it is then
    // (on the graphics thread).
    void whenDrawn(std::function<void(Picture)> fn) {
        SendGSCall([this, fn = std::move(fn)] { fn(pixels_); });
    }
    const std::string& renderer() const { return renderer_; }

private:
    int w_, h_;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    std::vector<unsigned char> readback_;
    GLuint pbo_[2] = {0, 0};
    int pboIndex_ = 0;
    long pboFrames_ = 0;
    bool pboFailed_ = false;
    Picture pixels_;  // graphics thread only
    std::string renderer_;
};

// ---- audio ----
constexpr int kSpuBlocks = 8;

class SoundSink : public CSoundHandler {
public:
    void Reset() override {
        std::lock_guard<std::mutex> lk(m_);
        buf_.clear();
    }
    void Write(int16* samples, unsigned int count, unsigned int) override {
        std::lock_guard<std::mutex> lk(m_);
        buf_.insert(buf_.end(), samples, samples + count);
        constexpr size_t kMax = 44100 * 2;  // keep at most a second if nobody drains it
        if (buf_.size() > kMax) buf_.erase(buf_.begin(), buf_.end() - static_cast<long>(kMax));
    }
    bool HasFreeBuffers() override { return true; }
    void RecycleBuffers() override {}
    void take(std::vector<std::int16_t>& out) {
        std::lock_guard<std::mutex> lk(m_);
        out.insert(out.end(), buf_.begin(), buf_.end());
        buf_.clear();
    }

private:
    std::mutex m_;
    std::vector<std::int16_t> buf_;
};

// ---- input: the cabinet's two players as JVS players 1 and 2 ----
class CabinetPad : public CPadHandler {
public:
    void set(const emu::CabinetInput& in) {
        std::lock_guard<std::mutex> lk(m_);
        in_ = in;
    }
    // PS2 console mode: the pads as translated by the machine (once per Zen1 frame).
    void setConsole(const std::array<emu::ps2::PadState, 2>& pads) {
        std::lock_guard<std::mutex> lk(m_);
        console_ = true;
        pads_ = pads;
    }
    void Update(uint8* ram) override {
        emu::CabinetInput in;
        bool console = false;
        std::array<emu::ps2::PadState, 2> pads;
        {
            std::lock_guard<std::mutex> lk(m_);
            in = in_;
            console = console_;
            pads = pads_;
        }
        if (console) {
            using emu::ps2::Pad;
            using CI = PS2::CControllerInfo;
            static const std::pair<Pad, CI::BUTTON> kButtons[] = {
                {Pad::Cross, CI::CROSS}, {Pad::Circle, CI::CIRCLE}, {Pad::Square, CI::SQUARE}, {Pad::Triangle, CI::TRIANGLE},
                {Pad::L1, CI::L1},       {Pad::L2, CI::L2},         {Pad::R1, CI::R1},         {Pad::R2, CI::R2},
                {Pad::L3, CI::L3},       {Pad::R3, CI::R3},         {Pad::Select, CI::SELECT}, {Pad::Start, CI::START}};
            for (auto* listener : m_interfaces)
                for (unsigned int pad = 0; pad < 2; ++pad) {
                    const auto& p = pads[pad];
                    listener->SetButtonState(pad, CI::DPAD_UP, p.up, ram);
                    listener->SetButtonState(pad, CI::DPAD_DOWN, p.down, ram);
                    listener->SetButtonState(pad, CI::DPAD_LEFT, p.left, ram);
                    listener->SetButtonState(pad, CI::DPAD_RIGHT, p.right, ram);
                    for (const auto& [from, to] : kButtons) listener->SetButtonState(pad, to, p[from], ram);
                    listener->SetAxisState(pad, CI::ANALOG_LEFT_X, p.lx, ram);
                    listener->SetAxisState(pad, CI::ANALOG_LEFT_Y, p.ly, ram);
                    listener->SetAxisState(pad, CI::ANALOG_RIGHT_X, 0x80, ram);
                    listener->SetAxisState(pad, CI::ANALOG_RIGHT_Y, 0x80, ram);
                }
            return;
        }
        // A coin is counted on the press (the JVS coin counter, one shared chute).
        int coins = 0;
        for (unsigned int pad = 0; pad < 2; ++pad) {
            if (in.player[pad].coin && !lastCoin_[pad]) ++coins;
            lastCoin_[pad] = in.player[pad].coin;
        }
        for (auto* listener : m_interfaces) {
            if (coins)
                if (auto* sys = dynamic_cast<Iop::Namco::CSys246*>(listener))
                    for (int c = 0; c < coins; ++c) sys->InsertCoin(0);
            for (unsigned int pad = 0; pad < 2; ++pad) {
                const auto& p = in.player[pad];
                auto set = [&](Button b, bool on) { listener->SetButtonState(pad, b, on, ram); };
                set(PS2::CControllerInfo::DPAD_UP, p.up);
                set(PS2::CControllerInfo::DPAD_DOWN, p.down);
                set(PS2::CControllerInfo::DPAD_LEFT, p.left);
                set(PS2::CControllerInfo::DPAD_RIGHT, p.right);
                set(PS2::CControllerInfo::START, p.start);
                // JVS push buttons 1-4 (Play!'s default JVS bits: CROSS, CIRCLE, TRIANGLE, SQUARE).
                set(PS2::CControllerInfo::CROSS, p.button[0]);
                set(PS2::CControllerInfo::CIRCLE, p.button[1]);
                set(PS2::CControllerInfo::TRIANGLE, p.button[2]);
                set(PS2::CControllerInfo::SQUARE, p.button[3]);
                // JVS service switch (SELECT) for the cabinet's service button, player 1 only.
                set(PS2::CControllerInfo::SELECT, pad == 0 && in.service);
            }
        }
    }

private:
    std::mutex m_;
    emu::CabinetInput in_{};
    bool lastCoin_[2] = {false, false};
    bool console_ = false;
    std::array<emu::ps2::PadState, 2> pads_{};
};

// ---- the machine ----
class Sys256Machine : public emu::Machine {
public:
    explicit Sys256Machine(const CoreConfig& cfg)
        : cfg_(cfg), translators_{emu::ps2::Translator(cfg.pads[0]), emu::ps2::Translator(cfg.pads[1])} {
        picture_ = std::make_shared<std::vector<std::uint32_t>>(static_cast<size_t>(cfg.width) * cfg.height, 0xff000000u);
        hz_ = cfg.refreshHz;
        if (const char* e = std::getenv("ZEN1_PLAY_AHEAD")) ahead_ = std::clamp(std::atoi(e), 0, kSlots - 2);  // diagnostics
        {   // Fail here, with the reason, if the graphics cannot work: this is the calling thread, so
            // createCore reports it and the engine exits normally instead of aborting on the GS thread.
            EGLDisplay d; EGLSurface su; EGLContext cx;
            const std::string err = eglOpen(cfg.width, cfg.height, false, d, su, cx);
            if (!err.empty()) throw std::runtime_error("graphics could not start: " + err);
            eglDestroyContext(d, cx);
            eglDestroySurface(d, su);
            eglTerminate(d);
        }
        vm_.Initialize();
        auto& config = CAppConfig::GetInstance();
        config.SetPreferencePath(PREF_PS2_ARCADEROMS_DIRECTORY, cfg.romDir);
        if (!cfg.memoryCardDir.empty()) {  // disc mode: memory cards in Zen1's Saves folder
            std::error_code ec;
            std::filesystem::create_directories(cfg.memoryCardDir / "mc0", ec);
            std::filesystem::create_directories(cfg.memoryCardDir / "mc1", ec);
            config.SetPreferencePath(PREF_PS2_MC0_DIRECTORY, cfg.memoryCardDir / "mc0");
            config.SetPreferencePath(PREF_PS2_MC1_DIRECTORY, cfg.memoryCardDir / "mc1");
        }
        config.SetPreferenceBoolean(PREF_PS2_LIMIT_FRAMERATE, false);  // Zen1 paces the frames
        // Sound in small pieces: Play! hands over its SPU output every N blocks of 45 samples. Its
        // default (100 blocks = 102 ms) made most Zen1 frames carry no sound and one in six a tenth
        // of a second, so the output queue (about 60 ms) ran dry between them: the stutter.
        // 8 blocks = 8.2 ms, so every frame brings its own sound.
        int spuBlocks = kSpuBlocks;
        if (const char* e = std::getenv("ZEN1_PLAY_SPU_BLOCKS")) spuBlocks = std::clamp(std::atoi(e), 1, 400);  // diagnostics
        config.SetPreferenceInteger(PREF_AUDIO_SPUBLOCKCOUNT, spuBlocks);
        vm_.ReloadSpuBlockCount();  // the VM read the default when it was made
        vm_.ReloadFrameRateLimit();
        vm_.CreateGSHandler([this] {
            gs_ = new HeadlessGs(cfg_.width, cfg_.height);
            return gs_;
        });
        vm_.CreatePadHandler([this] {
            pad_ = new CabinetPad();
            return pad_;
        });
        vm_.CreateSoundHandler([this] {
            sound_ = new SoundSink();
            return sound_;
        });
        frameConn_ = vm_.OnNewFrame.Connect([this] { onVblank(); });
        try {
            boot();
        } catch (...) {
            stopping_ = true;
            vm_.Pause();
            frameConn_.reset();
            vm_.Destroy();
            throw;
        }
    }

    ~Sys256Machine() override {
        if (lateFrames_ && cfg_.log)
            cfg_.log("Play! core: " + std::to_string(lateFrames_) +
                     " frames took over 200 ms (loading or a slow machine): the picture held and the sound paused");
        {
            std::lock_guard<std::mutex> lk(gate_);
            stopping_ = true;
        }
        gateCv_.notify_all();
        vm_.Pause();
        frameConn_.reset();
        vm_.Destroy();
    }

    emu::VideoInfo video() const override {
        emu::VideoInfo v;
        v.width = cfg_.width;
        v.height = cfg_.height;
        v.aspect = 4.0 / 3.0;
        v.refreshHz = hz_;  // the game can change it: PAL discs often offer a 60 Hz mode
        return v;
    }
    int audioSampleRate() const override { return 44100; }

    void reset() override {
        {
            std::lock_guard<std::mutex> lk(gate_);
            stopping_ = true;
        }
        gateCv_.notify_all();
        vm_.Pause();
        {
            std::lock_guard<std::mutex> lk(gate_);
            stopping_ = false;
            shown_ = done_;
        }
        boot();
    }

    void setInput(const emu::CabinetInput& in) override {
        if (!pad_) return;
        if (cfg_.discImage.empty()) {
            pad_->set(in);
            return;
        }
        pad_->setConsole({translators_[0].step(in.player[0]), translators_[1].step(in.player[1])});
    }

    void runFrame() override {
        std::unique_lock<std::mutex> lk(gate_);
        // Wait for the next frame, sound and picture (a very slow one, such as a loading
        // pause, shows the previous picture instead of stalling Zen1).
        if (!gateCv_.wait_for(lk, std::chrono::milliseconds(200), [this] { return drawn_ > shown_ || stopping_; }))
            ++lateFrames_;
        if (drawn_ <= shown_) return;
        ++shown_;
        auto& slot = slots_[static_cast<size_t>(shown_ % kSlots)];
        picture_ = std::move(slot.picture);
        audio_.insert(audio_.end(), slot.audio.begin(), slot.audio.end());
        slot.audio.clear();
        lk.unlock();
        gateCv_.notify_all();
    }

    const std::uint32_t* frame() const override { return picture_->data(); }

    // Save states (PS2 disc mode): Play!'s own state format, through a file it writes on its
    // emulation thread. That thread is held at a vertical blank, so the request is queued and the
    // core let through one frame, at whose start it is handled.
    std::vector<std::uint8_t> saveState() override {
        if (cfg_.discImage.empty()) return {};
        const auto tmp = stateTempFile();
        auto done = vm_.SaveState(tmp);
        if (!throughMailbox(done) || !done.get()) return {};
        std::ifstream f(tmp, std::ios::binary);
        std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return d;
    }
    bool loadState(const std::vector<std::uint8_t>& d) override {
        if (cfg_.discImage.empty() || d.empty()) return false;
        const auto tmp = stateTempFile();
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
            if (!f) return false;
        }
        auto done = vm_.LoadState(tmp);
        const bool ok = throughMailbox(done) && done.get();
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return ok;
    }

    void takeAudio(std::vector<std::int16_t>& out) override {
        out.insert(out.end(), audio_.begin(), audio_.end());
        audio_.clear();
    }

private:
    void boot() {
        vm_.Pause();
        if (!cfg_.discImage.empty()) {  // PS2 console disc
            CAppConfig::GetInstance().SetPreferencePath(PREF_PS2_CDROM0_PATH, cfg_.discImage);
            vm_.CDROM0_SyncPath();
            vm_.Reset();
            vm_.m_ee->m_os->BootFromCDROM();
            vm_.Resume();
            return;
        }
        vm_.Reset(PS2::EE_EXT_RAM_SIZE, PS2::IOP_EXT_RAM_SIZE);
        ARCADE_MACHINE_DEF def;
        def.id = cfg_.set;
        def.name = cfg_.title;
        def.driver = ARCADE_MACHINE_DEF::DRIVER::NAMCO_SYSTEM_246;
        def.dongleFileName = cfg_.dongleFile;
        def.cdvdFileName = cfg_.cdvdFile;
        def.eeFreqScaleNumerator = static_cast<uint32>(cfg_.eeScaleNum);
        def.eeFreqScaleDenominator = static_cast<uint32>(cfg_.eeScaleDen);
        def.boot = cfg_.boot;
        CNamcoSys246Driver driver;
        driver.PrepareEnvironment(&vm_, def);
        driver.Launch(&vm_, def);
        vm_.Resume();
    }

    // Core thread, at every vertical blank.
    std::filesystem::path stateTempFile() const {
        std::error_code ec;
        return std::filesystem::temp_directory_path(ec) / ("zen1-ps2-state-" + std::to_string(::getpid()) + ".tmp");
    }
    // Lets the held emulation thread run until `f` is ready (a few frames at most).
    bool throughMailbox(std::future<bool>& f) {
        for (int i = 0; i < 50; ++i) {
            {
                std::lock_guard<std::mutex> lk(gate_);
                shown_ = done_;  // frames in hand are dropped: they are from before the state
            }
            gateCv_.notify_all();
            if (f.wait_for(std::chrono::milliseconds(100)) == std::future_status::ready) return true;
        }
        return false;
    }

    void onVblank() {
        hz_ = static_cast<double>(gs_->GetCrtFrameRate());
        long n = 0;
        {
            std::lock_guard<std::mutex> lk(gate_);
            n = ++done_;
            auto& slot = slots_[static_cast<size_t>(n % kSlots)];
            slot.audio.clear();
            if (sound_) sound_->take(slot.audio);
        }
        gs_->whenDrawn([this, n](HeadlessGs::Picture p) {
            {
                std::lock_guard<std::mutex> lk(gate_);
                slots_[static_cast<size_t>(n % kSlots)].picture = std::move(p);
                drawn_ = n;
            }
            gateCv_.notify_all();
        });
        std::unique_lock<std::mutex> lk(gate_);
        gateCv_.wait(lk, [this] { return done_ - shown_ <= ahead_ || stopping_; });
    }

    CoreConfig cfg_;
    std::array<emu::ps2::Translator, 2> translators_;
    CPS2VM vm_;
    HeadlessGs* gs_ = nullptr;     // owned by the VM
    CabinetPad* pad_ = nullptr;    // owned by the VM
    SoundSink* sound_ = nullptr;   // owned by the VM
    CPS2VM::NewFrameEvent::Connection frameConn_;
    HeadlessGs::Picture picture_;       // being shown
    std::vector<std::int16_t> audio_;   // of the frames taken since takeAudio
    std::atomic<double> hz_{59.94};

    // Finished frames by number, a small ring. done_: emulated; drawn_: picture ready too;
    // shown_: taken by Zen1. The core stops when it is more than ahead_ frames past shown_.
    static constexpr int kSlots = 8;
    struct Slot {
        HeadlessGs::Picture picture;
        std::vector<std::int16_t> audio;
    };
    std::array<Slot, kSlots> slots_;
    std::mutex gate_;
    std::condition_variable gateCv_;
    long done_ = 0, drawn_ = 0, shown_ = 0;
    int ahead_ = 1;
    bool stopping_ = false;
    long lateFrames_ = 0;
};

}  // namespace

std::unique_ptr<emu::Machine> createCore(const CoreConfig& cfg, std::string* error) {
    try {
        if (g_settingsDir.empty()) {
            g_settingsDir = cfg.settingsDir;
            std::error_code ec;
            std::filesystem::create_directories(GetBasePathForZen1(), ec);
        }
        return std::make_unique<Sys256Machine>(cfg);
    } catch (const std::exception& e) {
        if (error) *error = std::string("System 256 core: ") + e.what();
    } catch (...) {
        if (error) *error = "System 256 core: unknown error";
    }
    return nullptr;
}

}  // namespace zen1::sys256
