// SPDX-License-Identifier: GPL-3.0-or-later
// Atomiswave: a libretro host for Flycast's core, on its own thread with a
// headless EGL / OpenGL ES 3 context (the engine's window keeps its own).
#include "atomiswave.hpp"

#include "libretro.h"
#include "zen1/emu/roms.hpp"
#include "zen1/emu/zip.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/log.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>

namespace zen1::atomiswave {
namespace fs = std::filesystem;

namespace {

struct Def {
    emu::GameInfo info;
    std::vector<emu::RomFile> files;
};

const std::vector<Def>& defs() {
    static const std::vector<Def> list = [] {
        Def d;
        d.info.set = "mslug6";
        d.info.title = "Metal Slug 6";
        d.info.year = "2006";
        d.info.manufacturer = "Sega / SNK Playmore";
        d.info.system = "Sammy Atomiswave";
        d.info.players = 2;
        d.info.buttons = 4;
        d.info.buttonNames = {"Shoot", "Jump", "Grenade", "Switch weapon"};
        d.info.bios = "awbios";
        d.info.format = "ZIP ROM set (needs awbios.zip)";
        // MAME dc_atomiswave.cpp, mslug6.
        d.files = {{"rom", "ax3001p01.fmem1", 0xaf67dbce, 0, 0x800000},
                   {"rom", "ax3001m01.mrom1", 0xe56417ee, 0, 0x2000000},
                   {"rom", "ax3002m01.mrom2", 0x1be3bbc1, 0, 0x2000000},
                   {"rom", "ax3003m01.mrom3", 0x4fe37370, 0, 0x2000000},
                   {"rom", "ax3004m01.mrom4", 0x2f4c4c6f, 0, 0x2000000}};
        return std::vector<Def>{d};
    }();
    return list;
}
const Def* findDef(const std::string& set) {
    for (const auto& d : defs())
        if (d.info.set == set) return &d;
    return nullptr;
}

// A zip holding all of the files (any name), searched in Games (and BIOS).
std::optional<fs::path> zipWith(const fs::path& gamesDir, const std::vector<std::uint32_t>& crcs) {
    std::error_code ec;
    std::vector<fs::path> roots{gamesDir};
    const fs::path bios = (gamesDir.has_filename() ? gamesDir : gamesDir.parent_path()).parent_path() / "BIOS";
    if (fs::is_directory(bios, ec)) roots.push_back(bios);
    for (const auto& root : roots)
        for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (it.depth() > 4 || !it->is_regular_file(ec)) continue;
            std::string ext = it->path().extension().string();
            for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext != ".zip") continue;
            emu::ZipArchive z;
            if (!z.open(it->path())) continue;
            size_t hits = 0;
            for (auto c : crcs)
                for (const auto& e : z.entries())
                    if (e.crc == c) { ++hits; break; }
            if (hits == crcs.size()) return it->path();
        }
    return std::nullopt;
}
const std::vector<std::uint32_t> kBiosCrcs = {0x719b2b0b, 0xd3e80a9f};  // bios0.ic23, bios1.ic23 (Sammy BIOS)

std::vector<std::uint32_t> crcsOf(const Def& d) {
    std::vector<std::uint32_t> v;
    for (const auto& f : d.files) v.push_back(f.crc);
    return v;
}

// The core: next to the engine, in ../lib/zen1, or ZEN1_FLYCAST_CORE.
fs::path corePath() {
    if (const char* e = std::getenv("ZEN1_FLYCAST_CORE")) return e;
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec).parent_path();
    for (const fs::path& p : {exe / "flycast_libretro.so", exe.parent_path() / "lib" / "zen1" / "flycast_libretro.so"})
        if (fs::exists(p, ec)) return p;
    return {};
}

// ---- libretro host ----

class AtomiswaveMachine;
AtomiswaveMachine* g_machine = nullptr;  // libretro callbacks carry no user pointer; one game per engine

class AtomiswaveMachine : public emu::Machine {
public:
    AtomiswaveMachine(const fs::path& core, const fs::path& game, const fs::path& system, const fs::path& saves)
        : core_(core), game_(game), system_(system), saves_(saves), sramFile_(saves / "reicast" / (game.filename().string() + ".nvmem")),
          set_(game.stem().string()), frame_(640 * 480, 0xff000000u) {
        std::error_code ec;
        cleanMark_ = saves.parent_path() / (set_ + ".clean");
        firstStart_ = !fs::exists(sramFile_, ec);
        if (!firstStart_ && !fs::exists(cleanMark_, ec)) {
            // From an earlier build, factory scores and all: the ranking starts clean once. Set aside, not lost.
            auto sram = scores::readFile(sramFile_);
            if (scores::cleanAtomiswave(set_, sram.data(), sram.size())) {
                fs::copy_file(sramFile_, fs::path(sramFile_.string() + ".previous"), fs::copy_options::overwrite_existing, ec);
                if (scores::writeFileSafely(sramFile_, sram)) scores::writeFileSafely(cleanMark_, {'c'});
            }
        }
    }

    bool start(std::string* error) {
        g_machine = this;
        worker_ = std::thread([this] { work(); });
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [this] { return ready_ || !error_.empty(); });
        if (!error_.empty()) {
            if (error) *error = error_;
            return false;
        }
        return true;
    }
    ~AtomiswaveMachine() override {
        {
            std::lock_guard<std::mutex> lk(m_);
            quit_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        g_machine = nullptr;
    }

    emu::VideoInfo video() const override {
        emu::VideoInfo v;
        v.width = 640;
        v.height = 480;
        v.refreshHz = fps_;
        return v;
    }
    int audioSampleRate() const override { return 44100; }
    void reset() override {}
    void setInput(const emu::CabinetInput& in) override {
        std::lock_guard<std::mutex> lk(m_);
        in_ = in;
    }
    void runFrame() override {
        std::unique_lock<std::mutex> lk(m_);
        if (!ready_) return;
        want_ = true;
        cv_.notify_all();
        cv_.wait_for(lk, std::chrono::milliseconds(500), [this] { return !want_; });
        if (in_.player[0].coin || in_.player[1].coin || in_.player[0].start || in_.player[1].start) firstStart_ = false;
        // The very first start: the game has just written its factory ranking. Nobody has played; it starts empty.
        if (firstStart_ && !want_ && sram_ && ++frames_ % 60 == 0 && scores::cleanAtomiswave(set_, sram_, sramSize_)) {
            firstStart_ = false;
            scores::writeFileSafely(cleanMark_, {'c'});
            reboot_ = true;  // the game has copied the ranking into its own RAM: it has to read the empty one
            log::info("high scores: " + set_ + " starts with an empty ranking");
        }
    }
    // The battery-backed SRAM (rankings, operator settings). Flycast writes it to its file only when the game is
    // left; this does it while the game runs, so a crash or a power cut does not lose a new score.
    void persist() override {
        std::vector<std::uint8_t> now;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (!sram_) return;
            now.assign(sram_, sram_ + sramSize_);
        }
        if (now == persisted_ || std::all_of(now.begin(), now.end(), [](std::uint8_t b) { return b == 0; })) return;
        if (scores::inBackground([file = sramFile_, now] { scores::writeFileSafely(file, now); })) persisted_ = std::move(now);
    }
    const std::uint32_t* frame() const override { return frame_.data(); }
    void takeAudio(std::vector<std::int16_t>& out) override {
        std::lock_guard<std::mutex> lk(am_);
        out.insert(out.end(), audio_.begin(), audio_.end());
        audio_.clear();
    }

    // callbacks
    bool env(unsigned cmd, void* data);
    void video(const void* data, unsigned w, unsigned h);
    void audio(const std::int16_t* d, size_t frames) {
        std::lock_guard<std::mutex> lk(am_);
        audio_.insert(audio_.end(), d, d + frames * 2);
        if (audio_.size() > 44100 * 2) audio_.erase(audio_.begin(), audio_.end() - 44100 * 2);
    }
    std::int16_t input(unsigned port, unsigned device, unsigned id) const {
        if (port > 1 || device != RETRO_DEVICE_JOYPAD) return 0;
        const auto& p = cur_.player[port];
        bool b[16] = {};
        b[RETRO_DEVICE_ID_JOYPAD_B] = p.button[0];  // Atomiswave button 1 (Flycast's map)
        b[RETRO_DEVICE_ID_JOYPAD_A] = p.button[1];
        b[RETRO_DEVICE_ID_JOYPAD_Y] = p.button[2];
        b[RETRO_DEVICE_ID_JOYPAD_X] = p.button[3];
        b[RETRO_DEVICE_ID_JOYPAD_R] = p.button[4];
        b[RETRO_DEVICE_ID_JOYPAD_SELECT] = p.coin;
        b[RETRO_DEVICE_ID_JOYPAD_START] = p.start;
        b[RETRO_DEVICE_ID_JOYPAD_UP] = p.up;
        b[RETRO_DEVICE_ID_JOYPAD_DOWN] = p.down;
        b[RETRO_DEVICE_ID_JOYPAD_LEFT] = p.left;
        b[RETRO_DEVICE_ID_JOYPAD_RIGHT] = p.right;
        b[RETRO_DEVICE_ID_JOYPAD_L3] = port == 0 && cur_.service;  // test menu
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) {
            std::int16_t m = 0;
            for (int i = 0; i < 16; ++i)
                if (b[i]) m = static_cast<std::int16_t>(m | (1 << i));
            return m;
        }
        return id < 16 && b[id];
    }

private:
    void fail(const std::string& e) {
        std::lock_guard<std::mutex> lk(m_);
        error_ = e;
        cv_.notify_all();
    }
    void work();

    fs::path core_, game_, system_, saves_, sramFile_, cleanMark_;
    std::string set_;
    std::uint8_t* sram_ = nullptr;  // in the core, valid while the game is loaded
    std::size_t sramSize_ = 0;
    std::vector<std::uint8_t> persisted_;
    bool firstStart_ = false, reboot_ = false;
    int frames_ = 0;
    std::string systemStr_, savesStr_;
    std::thread worker_;
    std::mutex m_, am_;
    std::condition_variable cv_;
    bool ready_ = false, want_ = false, quit_ = false;
    std::string error_;
    emu::CabinetInput in_{}, cur_{};
    std::vector<std::uint32_t> frame_;
    std::vector<std::uint8_t> px_;
    std::vector<std::int16_t> audio_;
    double fps_ = 59.82;
    retro_hw_render_callback hw_{};
    GLuint fbo_ = 0;
};

void logCb(enum retro_log_level lvl, const char* fmt, ...) {
    if (lvl < RETRO_LOG_WARN) return;
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::string s = b;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    log::warn("flycast: " + s);
}

retro_proc_address_t procAddress(const char* s) { return reinterpret_cast<retro_proc_address_t>(eglGetProcAddress(s)); }

GLuint g_fbo = 0;
uintptr_t fbCb() { return g_fbo; }

bool AtomiswaveMachine::env(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback*>(data)->log = logCb; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *static_cast<const char**>(data) = systemStr_.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char**>(data) = savesStr_.c_str(); return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER: *static_cast<unsigned*>(data) = RETRO_HW_CONTEXT_OPENGLES3; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        auto* cb = static_cast<retro_hw_render_callback*>(data);
        if (cb->context_type != RETRO_HW_CONTEXT_OPENGLES3 && cb->context_type != RETRO_HW_CONTEXT_OPENGLES2 &&
            cb->context_type != RETRO_HW_CONTEXT_OPENGLES_VERSION)
            return false;
        cb->get_current_framebuffer = fbCb;
        cb->get_proc_address = procAddress;
        hw_ = *cb;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* v = static_cast<retro_variable*>(data);
        v->value = nullptr;
        // Export (USA) region: English text.
        if (std::strcmp(v->key, "flycast_region") == 0) { v->value = "USA"; return true; }
        return false;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(data) = false; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *static_cast<bool*>(data) = true; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *static_cast<unsigned*>(data) = 0; return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE: *static_cast<unsigned*>(data) = RETRO_LANGUAGE_ENGLISH; return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: return true;
    default: return false;
    }
}

void AtomiswaveMachine::video(const void* data, unsigned w, unsigned h) {
    if (!data || data != RETRO_HW_FRAME_BUFFER_VALID || w == 0 || h == 0) return;  // duplicate: keep the last picture
    px_.resize(static_cast<size_t>(w) * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, px_.data());
    // Scale to the 640x480 frame (the core may render larger).
    for (int y = 0; y < 480; ++y) {
        const unsigned sy = static_cast<unsigned>(y) * h / 480;
        const unsigned row = hw_.bottom_left_origin ? h - 1 - sy : sy;
        for (int x = 0; x < 640; ++x) {
            const std::uint8_t* s = &px_[(static_cast<size_t>(row) * w + static_cast<unsigned>(x) * w / 640) * 4];
            frame_[static_cast<size_t>(y) * 640 + static_cast<size_t>(x)] = 0xff000000u | (s[0] << 16) | (s[1] << 8) | s[2];
        }
    }
}

bool envCb(unsigned c, void* d) { return g_machine && g_machine->env(c, d); }
void videoCb(const void* d, unsigned w, unsigned h, size_t) { if (g_machine) g_machine->video(d, w, h); }
void sampleCb(std::int16_t l, std::int16_t r) {
    const std::int16_t s[2] = {l, r};
    if (g_machine) g_machine->audio(s, 1);
}
size_t batchCb(const std::int16_t* d, size_t f) {
    if (g_machine) g_machine->audio(d, f);
    return f;
}
void pollCb() {}
std::int16_t stateCb(unsigned port, unsigned dev, unsigned, unsigned id) { return g_machine ? g_machine->input(port, dev, id) : 0; }

void AtomiswaveMachine::work() {
    void* h = dlopen(core_.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) return fail(std::string("cannot load the Atomiswave core: ") + dlerror());
#define SYM(n)                                                         \
    auto n = reinterpret_cast<decltype(&::n)>(dlsym(h, #n));           \
    if (!n) return fail("the Atomiswave core lacks " #n)
    SYM(retro_set_environment); SYM(retro_set_video_refresh); SYM(retro_set_audio_sample);
    SYM(retro_set_audio_sample_batch); SYM(retro_set_input_poll); SYM(retro_set_input_state); SYM(retro_init);
    SYM(retro_load_game); SYM(retro_run); SYM(retro_get_system_av_info); SYM(retro_unload_game); SYM(retro_deinit);
    SYM(retro_set_controller_port_device); SYM(retro_get_memory_data); SYM(retro_reset); SYM(retro_get_memory_size);
#undef SYM
    // Headless EGL + GLES3 (surfaceless Mesa, else the default display).
    auto gpd = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay dpy = gpd ? gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) {
        dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) return fail("Atomiswave graphics: EGL is not available");
    }
    const EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                         EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, ca, &cfg, 1, &n) || n == 0) return fail("Atomiswave graphics: no OpenGL ES 3 configuration");
    const EGLint pa[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pa);
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, xa);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surf, surf, ctx)) return fail("Atomiswave graphics: cannot create an OpenGL ES 3 context");

    systemStr_ = system_.string();
    savesStr_ = saves_.string();
    retro_set_environment(envCb);
    retro_set_video_refresh(videoCb);
    retro_set_audio_sample(sampleCb);
    retro_set_audio_sample_batch(batchCb);
    retro_set_input_poll(pollCb);
    retro_set_input_state(stateCb);
    retro_init();
    const std::string path = game_.string();
    retro_game_info gi{};
    gi.path = path.c_str();
    if (!retro_load_game(&gi)) {
        retro_deinit();
        return fail("the Atomiswave core could not load " + game_.filename().string());
    }
    retro_system_av_info av{};
    retro_get_system_av_info(&av);
    if (av.timing.fps > 1) fps_ = av.timing.fps;
    const GLsizei fw = static_cast<GLsizei>(std::max(640u, av.geometry.max_width));
    const GLsizei fh = static_cast<GLsizei>(std::max(480u, av.geometry.max_height));
    GLuint rb[2];
    glGenFramebuffers(1, &fbo_);
    glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, fw, fh);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, fw, fh);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    g_fbo = fbo_;
    if (hw_.context_reset) hw_.context_reset();
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_set_controller_port_device(1, RETRO_DEVICE_JOYPAD);
    {
        std::lock_guard<std::mutex> lk(m_);
        ready_ = true;
        sram_ = static_cast<std::uint8_t*>(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
        sramSize_ = sram_ ? retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) : 0;
    }
    cv_.notify_all();
    log::info("atomiswave: " + game_.filename().string() + " running (" + std::to_string(av.timing.fps) + " Hz)");
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait(lk, [this] { return want_ || quit_; });
            if (quit_) break;
            cur_ = in_;
            if (std::exchange(reboot_, false)) retro_reset();
        }
        retro_run();
        {
            std::lock_guard<std::mutex> lk(m_);
            want_ = false;
        }
        cv_.notify_all();
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        sram_ = nullptr;
    }
    if (hw_.context_destroy) hw_.context_destroy();
    retro_unload_game();
    retro_deinit();
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    eglDestroySurface(dpy, surf);
    // The core stays loaded: some cores do not unload cleanly, and the engine ends with the game.
}

}  // namespace

std::vector<emu::GameInfo> moduleGames() {
    std::vector<emu::GameInfo> v;
    for (const auto& d : defs()) v.push_back(d.info);
    return v;
}

std::vector<emu::RomFile> moduleRomFiles(const std::string& set) {
    const auto* d = findDef(set);
    return d ? d->files : std::vector<emu::RomFile>{};
}

std::vector<std::string> moduleMissing(const std::string& set, const fs::path& gamesDir) {
    const auto* d = findDef(set);
    if (!d) return {};
    std::vector<std::string> missing;
    if (!zipWith(gamesDir, crcsOf(*d))) missing.push_back(set + ".zip (Metal Slug 6 Atomiswave set)");
    if (!zipWith(gamesDir, kBiosCrcs)) missing.push_back("awbios.zip (Atomiswave BIOS: bios0.ic23, bios1.ic23)");
    if (corePath().empty()) missing.push_back("this Zen1 build has no Atomiswave core (flycast_libretro.so)");
    return missing;
}

std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const fs::path& gamesDir, std::string* error) {
    const auto* d = findDef(set);
    if (!d) return nullptr;
    const auto missing = moduleMissing(set, gamesDir);
    if (!missing.empty()) {
        if (error) {
            *error = "missing for " + d->info.title + ":";
            for (const auto& m : missing) *error += " " + m + ";";
        }
        return nullptr;
    }
    // Flycast wants <system>/dc/awbios.zip and a game zip named after the set: link the user's
    // files (whatever their names) into a private folder of that shape.
    std::error_code ec;
    const fs::path stage = fs::temp_directory_path(ec) / ("zen1-aw-" + std::to_string(::getpid()));
    fs::remove_all(stage, ec);
    fs::create_directories(stage / "system" / "dc", ec);
    fs::create_symlink(fs::absolute(*zipWith(gamesDir, kBiosCrcs), ec), stage / "system" / "dc" / "awbios.zip", ec);
    fs::create_symlink(fs::absolute(*zipWith(gamesDir, crcsOf(*d)), ec), stage / (set + ".zip"), ec);
    const fs::path saves = fs::absolute(gamesDir, ec).parent_path() / "Saves" / "HighScores" / "Atomiswave";
    fs::create_directories(saves, ec);
    auto m = std::make_unique<AtomiswaveMachine>(corePath(), stage / (set + ".zip"), stage / "system", saves);
    if (!m->start(error)) return nullptr;
    return m;
}

}  // namespace zen1::atomiswave
