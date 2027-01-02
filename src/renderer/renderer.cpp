#include "../includes.hpp"
#include "../ui/game_ui.hpp"
#include "../utils/subprocess.hpp"
#include "../ui/graphics_card_layer.hpp"
#include "../utils/linux_ffmpeg.hpp"
#include "../hacks/frame_stepper.hpp"
#ifdef GEODE_IS_WINDOWS
#include "pixels.hpp"
#include "../utils/workers.hpp"
#endif

#include <set>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CCParticleSystemQuad.hpp>
#include <Geode/modify/CCCircleWave.hpp>
#include <Geode/utils/web.hpp>

#include <filesystem>

class $modify(CCParticleSystemQuad) {

    static CCParticleSystemQuad* create(const char* v1, bool v2) {
        CCParticleSystemQuad* ret = CCParticleSystemQuad::create(v1, v2);
        if (!Global::get().renderer.recording) return ret;

        if (std::string_view(v1) == "levelComplete01.plist" && Mod::get()->getSavedValue<bool>("render_hide_levelcomplete"))
            ret->setVisible(false);

        return ret;
    }

};

class $modify(CCCircleWave) {

    static CCCircleWave* create(float v1, float v2, float v3, bool v4, bool v5) {
        CCCircleWave* ret = CCCircleWave::create(v1, v2, v3, v4, v5);

        PlayLayer* pl = PlayLayer::get();
        if (!Global::get().renderer.recording || !pl || !pl->m_levelEndAnimationStarted) return ret;

        if (Mod::get()->getSavedValue<bool>("render_hide_levelcomplete"))
            ret->setVisible(false);

        return ret;
    }

};

class $modify(PlayLayer) {

    // The end screen leaves without the pause menu.
    void onQuit() {
        PlayLayer::onQuit();
        Renderer::levelClosed();
    }

    void showCompleteText() {
        PlayLayer::showCompleteText();
        if (!Global::get().renderer.recording) return;

        if (m_levelEndAnimationStarted && Mod::get()->getSavedValue<bool>("render_hide_levelcomplete")) {
            for (CCNode* node : CCArrayExt<CCNode*>(getChildren())) {
                CCSprite* spr = typeinfo_cast<CCSprite*>(node);
                if (!spr) continue;
                if (!isSpriteFrameName(spr, "GJ_levelComplete_001.png")) continue;
                spr->setVisible(false);
            }
        }
    }
    
};

class $modify(FMODAudioEngine) {

    int playEffect(compat::String path, float speed, float p2, float volume) {
        auto& r = Global::get().renderer;
        if (path == "explode_11.ogg" && r.recording && !r.liveAudio) return 0;
        if (path == "playSound_01.ogg" && (r.recordingAudio || r.liveAudio)) return 0;

        return FMODAudioEngine::playEffect(path, speed, p2, volume);
    }

};

class $modify(GJBaseGameLayer) {
    void update(float dt) {
        GJBaseGameLayer::update(dt);
        auto& g = Global::get();

        PlayLayer* pl = PlayLayer::get();

        if ((!g.renderer.recording && !g.renderer.recordingAudio) || !pl) return;
        
        int frame = Global::getCurrentFrame();
        int step = std::max(1, static_cast<int>(Global::getTPS() / g.renderer.fps));
        bool dead = pl->m_player1->m_isDead;

        if (g.renderer.recording) {
            // Death frames don't advance the frame counter, so handle them on time instead.
            if (dead)
                return g.renderer.handleDeadRecording(pl, frame, dt);

            g.renderer.deadTime = 0.0;
            if (frame % step == 0)
                return g.renderer.handleRecording(pl, frame);
            return;
        }

        if (g.renderer.recordingAudio && !g.renderer.startedAudio) {
            return g.renderer.startAudio(pl);
        }

        if (g.renderer.recordingAudio) {
            g.renderer.alignAudio(pl, dt);
            if (!g.renderer.recordingAudio) return;

            if (dead && !g.renderer.dontRecordAudio && g.renderer.macroFinished())
                return g.renderer.stopAudio("the player died");

            if (frame % step == 0)
                return g.renderer.handleAudioRecording(pl, frame);
        }
    }
};

class $modify(GJBaseGameLayer) {

    void visit() {
        auto& r = Global::get().renderer;
        if ((!r.recording && !r.soundOnly()) || r.renderer.drawing || static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this)
            return GJBaseGameLayer::visit();

        // Drawing the level again just for the screen would cost as much as a frame.
        if (r.recording) return r.filming ? r.renderer.show() : GJBaseGameLayer::visit();

        // Nothing is filmed while the audio is recorded, so the level isn't drawn: a
        // heavy one would lag, and the sound with it.
        if (CCNode* lbl = getChildByID("recording-audio-label"_spr))
            lbl->visit();
    }

};

class $modify(CCScheduler) {

    void update(float dt) {
        Renderer& r = Global::get().renderer;
        if (r.soundOnly()) {
            // Small steps, so each sound lands where it happens, however long the
            // game takes for one.
            if (!r.soundBehind()) CCScheduler::update(std::min(dt, 1.f / 30.f));
            return;
        }
        PlayLayer* pl = PlayLayer::get();
        if (!r.recording || !pl || pl->m_isPaused) return CCScheduler::update(dt);

        r.changeRes(false);

        // As many steps as fit, whatever the real time: a light level renders faster
        // than it plays. Showing it costs a picture too, so that isn't done often.
        using Clock = std::chrono::steady_clock;
        auto start = Clock::now();
        float step = 1.f / Global::getTPS();
        float done = 0.f;

        auto before = r.spent;
        do {
            r.together = r.stepsForUpdate(pl);
            r.updates++;
            float length = step * r.together;
            CCScheduler::update(length);
            r.together = 1;
            r.moveSound(length);
            done += length;
        } while (r.recording && Clock::now() - start < std::chrono::milliseconds(90));

        double all = std::chrono::duration<double>(Clock::now() - start).count();
        r.spent.game += all - (r.spent.draw - before.draw) - (r.spent.ffmpeg - before.ffmpeg) - (r.spent.reading - before.reading) - (r.spent.sound - before.sound);

        // Sound that plays by itself has to go along, objects that move to the music
        // would be out of time.
        float real = std::chrono::duration<float>(start - r.lastBurst).count();
        r.lastBurst = start;
        if (!r.capture.tookOver() && real > 0.f && real < 1.f) {
            r.pace += (r.lastSteps / real - r.pace) * 0.2f;
            Global::updatePitch(std::clamp(r.pace, 0.1f, 8.f));
        }
        r.lastSteps = done;

        if (r.recording) r.changeRes(true);
    }

};

#ifdef GEODE_IS_WINDOWS
// The game has FMOD make sound with every step, the renderer does it instead.
static FMOD_RESULT F_API updateSound(FMOD::System* self) {
    auto& capture = Global::get().renderer.capture;
    return capture.tookOver() && !capture.mixing() ? FMOD_OK : self->update();
}

static bool canTakeOver = false;

$execute {
    void* update = nullptr;
    if (HMODULE module = GetModuleHandleW(L"fmod.dll"))
        update = reinterpret_cast<void*>(GetProcAddress(module, "?update@System@FMOD@@QEAA?AW4FMOD_RESULT@@XZ"));

    if (update) canTakeOver = Mod::get()->hook(update, &updateSound, "FMOD::System::update").isOk();
    if (!canTakeOver) log::warn("FMOD::System::update can't be hooked, renders record the audio on their own");
}
#endif

namespace {

    using Clock = std::chrono::steady_clock;

    // Adds the time until the end of the block.
    struct Stopwatch {
        double& total;
        Clock::time_point start = Clock::now();
        ~Stopwatch() { total += std::chrono::duration<double>(Clock::now() - start).count(); }
    };

    bool isFfmpegExe(std::filesystem::path const& path) {
        std::error_code ec;
        return std::filesystem::exists(path, ec) && path.filename() == "ffmpeg.exe";
    }

    // The end screen stays out of the video with "Hide endscreen".
    void showEndScreen(PlayLayer* pl, bool visible) {
        if (!pl->m_levelEndAnimationStarted || !Mod::get()->getSavedValue<bool>("render_hide_endscreen")) return;
        if (auto* layer = pl->getChildByType<EndLevelLayer>(0)) layer->setVisible(visible);
    }

    // The render options are saved as text. 0 if it isn't a number.
    int savedNumber(char const* key) {
        return geode::utils::numFromString<int>(Mod::get()->getSavedValue<std::string>(key)).unwrapOr(0);
    }

    bool between(int value, int min, int max) {
        return value >= min && value <= max;
    }

    constexpr std::string_view defaultVideoArgs = "colorspace=all=bt709:iall=bt470bg:fast=1";

    // Levels where a macro didn't work with several steps in one update, until the
    // game is closed.
    std::set<std::string> singleStepLevels;

    std::string levelKey(GJGameLevel* level) {
        return fmt::format("{} {}", level->m_levelID.value(), std::string(level->m_levelName));
    }

#ifdef GEODE_IS_WINDOWS
    // While a render runs the game doesn't wait for the screen, each picture on it
    // would cost up to a whole refresh.
    void waitForScreen(bool wait) {
        static int before = -1;

        HMODULE module = GetModuleHandleW(L"opengl32.dll");
        auto find = module ? reinterpret_cast<PROC(WINAPI*)(LPCSTR)>(GetProcAddress(module, "wglGetProcAddress")) : nullptr;
        if (!find) return;
        auto get = reinterpret_cast<int(WINAPI*)()>(find("wglGetSwapIntervalEXT"));
        auto set = reinterpret_cast<BOOL(WINAPI*)(int)>(find("wglSwapIntervalEXT"));
        if (!get || !set) return;

        if (!wait && before == -1) {
            before = get();
            set(0);
        }
        else if (wait && before != -1) {
            set(before);
            before = -1;
        }
    }

    // The usual options come down to yuv420p in BT.709. The mod makes that itself
    // then: half the data for ffmpeg, which has no filters left to run.
    bool canSendYuv(std::string const& videoArgs, std::string const& args) {
        constexpr std::string_view format = "-pix_fmt yuv420p";
        size_t at = args.find(format);
        if (videoArgs != defaultVideoArgs || at == std::string::npos) return false;

        size_t end = at + format.size();
        return (end == args.size() || args[end] == ' ') && args.find("-pix_fmt", end) == std::string::npos
            && args.find("-vf") == std::string::npos && args.find("-filter") == std::string::npos;
    }

    // Everything ffmpeg.exe prints during a render, it has no window to show it.
    std::filesystem::path ffmpegLog() {
        return Utils::toStd(Mod::get()->getSaveDir() / "ffmpeg.log");
    }

    // The end of it, where the reason of an error is.
    void logFfmpegError() {
        std::string text = utils::file::readString(Utils::fromStd(ffmpegLog())).unwrapOr("");
        constexpr size_t limit = 2000;
        if (text.size() > limit) text.erase(0, text.size() - limit);
        log::error("Render: ffmpeg.exe failed. The last it said: {}", text.empty() ? "nothing" : text);
    }

    // The line of what ffmpeg.exe printed that says why it failed.
    std::string ffmpegReason() {
        std::string text = utils::file::readString(Utils::fromStd(ffmpegLog())).unwrapOr("");
        for (auto& line : geode::utils::string::split(text, "\n")) {
            bool reason = false;
            for (auto word : { "Unable", "Unknown", "Unrecognized", "Error", "error", "Cannot", "Could not", "Invalid", "required", "not found", "not support", "No such", "No capable" })
                reason = reason || line.find(word) != std::string::npos;
            if (!reason || line.find("configuration:") != std::string::npos) continue;

            // Without "[h264_nvenc @ 0000000000000000] ".
            while (line.starts_with('[') && line.find("] ") != std::string::npos) line.erase(0, line.find("] ") + 2);
            line = geode::utils::string::trim(line);
            if (line.size() > 200) line.resize(200);
            return line;
        }
        return "";
    }

    // The names of the presets are x264's, graphics cards have others and refuse them.
    std::string argsFor(std::string const& codec, std::string args) {
        bool nvidia = codec.find("nvenc") != std::string::npos, amd = codec.find("_amf") != std::string::npos;
        constexpr std::string_view option = "-preset ";
        size_t at = args.find(option);
        if ((!nvidia && !amd) || at == std::string::npos) return args;

        size_t from = at + option.size(), end = std::min(args.find(' ', from), args.size());
        std::string name = args.substr(from, end - from);

        bool known = nvidia && (name == "fast" || name == "medium" || name == "slow"); // NVIDIA has these too
        if (known) return args;
        for (auto x264 : { "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow", "placebo" }) {
            if (name != x264) continue;
            log::info("Render: {} has no preset \"{}\", using its usual one", codec, name);
            args.erase(at, std::min(end + 1, args.size()) - at);
            break;
        }
        return args;
    }

    // Runs ffmpeg.exe to its end. Under Wine it sometimes doesn't start, without a
    // word, and works the next time.
    bool runFfmpeg(std::string const& command) {
        for (int i = 1;; i++) {
            std::error_code ec;
            auto path = ffmpegLog();
            std::filesystem::remove(path, ec);

            auto process = subprocess::Popen(command, path.wstring());
            bool started = process.m_proc_info.hProcess != nullptr;
            int code = process.close();
            if (code == 0) return true;

            bool silent = std::filesystem::file_size(path, ec) == 0 || ec;
            log::warn("Render: ffmpeg.exe {} with code {}{}", started ? "ended" : "didn't start", code, silent ? ", it printed nothing" : "");
            if (!silent || i == 4) {
                logFfmpegError();
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(300 * i));
        }
    }
#endif

    // FFmpeg API only takes the options of a colorspace filter, while the setting
    // is a list of filters as ffmpeg.exe takes it.
    std::string colorspaceOptions(std::string const& filters) {
        constexpr std::string_view filter = "colorspace=";

        for (auto const& part : geode::utils::string::split(filters, ",")) {
            std::string text = geode::utils::string::trim(part);
            if (text.starts_with(filter)) return text.substr(filter.size());

            // Options on their own.
            std::string_view name = std::string_view(text).substr(0, text.find('='));
            for (auto option : { "all", "space", "range", "primaries", "trc", "format", "fast", "dither", "wpadapt",
                                 "iall", "ispace", "irange", "iprimaries", "itrc" })
                if (name == option) return text;
        }
        return "";
    }

    // Where the level's song is, empty if it isn't anywhere.
    std::filesystem::path findSong(GJGameLevel* level) {
        std::string name = level->getAudioFileName();
        std::string full = cocos2d::CCFileUtils::sharedFileUtils()->fullPathForFilename(name.c_str(), false);

        // The game's own songs are only found by their full path, downloaded ones
        // can come as either.
        for (auto const& candidate : { full, name }) {
            if (candidate.empty()) continue;

            std::error_code ec;
            std::filesystem::path path = Utils::toPath(candidate);
            if (!std::filesystem::is_regular_file(path, ec)) continue;

            auto whole = std::filesystem::absolute(path, ec);
            return ec ? path : whole;
        }

        log::warn("Render: song {} not found, looked for \"{}\" and \"{}\"", level->m_songID, full, name);
        return {};
    }

}

bool Renderer::shouldUseAPI() {
    #ifdef GEODE_IS_WINDOWS

    bool foundApi = XDBOT_HAS_FFMPEG_API && Loader::get()->isModLoaded("eclipse.ffmpeg-api");
    bool foundExe = isFfmpegExe(Utils::getPathSetting("ffmpeg_path"));

    return !foundExe && foundApi;

#else

    return true;

#endif

}

void Renderer::levelClosed() {
    Loader::get()->queueInMainThread([] {
        auto& r = Global::get().renderer;
        if (r.recording) r.stop();
        if (r.recordingAudio) r.stopAudio("the level was closed");
    });
}

// The level waits for the answer.
void Renderer::ask(char const* title, std::string const& text, char const* no, char const* yes, void (*confirmed)()) {
    static bool asking = false;
    if (asking) return;
    asking = true;

    PlayLayer* pl = PlayLayer::get();
    bool paused = pl && !pl->m_isPaused && !Global::get().renderer.recordingAudio && !pl->m_hasCompletedLevel;
    if (paused) pl->pauseGame(false);

    geode::createQuickPopup(title, text, no, yes, [paused, confirmed](auto, bool sure) {
        asking = false;
        auto& g = Global::get();
        if (!PlayLayer::get()) return;

        if (sure) {
            confirmed();
            Global::syncInputMods();
            Interface::updateLabels();

            // The menu on screen, whatever happened while the question was open.
            auto* scene = CCDirector::sharedDirector()->getRunningScene();
            auto* menu = scene ? scene->getChildByType<RecordLayer>(-1) : nullptr;
            if (menu && menu->renderToggle) menu->renderToggle->toggle(g.renderer.running());
        }

        // Back to where it was, except after stopping.
        PauseLayer* layer = paused ? Global::getPauseLayer() : nullptr;
        if (layer && (!sure || g.renderer.recording)) layer->onResume(nullptr);
    });
}

void Renderer::toggle() {
    auto& g = Global::get();
    // Click Between Frames and similar mods are switched off by
    // Global::syncInputMods for as long as the renderer runs.
    bool foundApi = XDBOT_HAS_FFMPEG_API && Loader::get()->isModLoaded("eclipse.ffmpeg-api");
    std::filesystem::path ffmpegPath = Utils::getPathSetting("ffmpeg_path");
    bool foundExe = isFfmpegExe(ffmpegPath);

    if (g.renderer.running()) {
        bool empty = g.renderer.recording && g.renderer.shot == 0;
        return ask("Stop Render",
            empty ? "<cr>Cancel</c> the render? Nothing has been filmed yet." : "<cr>Stop</c> the render? The video will <cy>end here</c>.",
            "Keep going", empty ? "Cancel it" : "Stop", [] {
                // It may have ended by itself meanwhile.
                auto& r = Global::get().renderer;
                if (r.recordingAudio) r.stopAudio();
                else if (r.recording) r.stop(Global::getCurrentFrame());
            });
    }
    else {
        // The thread of the last one still uses these options.
        if (g.renderer.saving) {
            Notification::create("The last render is still being saved", NotificationIcon::Warning)->show();
            return;
        }

        g.renderer.usingApi = Renderer::shouldUseAPI();

#ifdef GEODE_IS_WINDOWS
        if (!foundExe && !foundApi) {
            geode::createQuickPopup(
                "Error",
                "<cl>FFmpeg</c> not found, set the path to the .exe in mod settings or install FFmpeg API.\nOpen download link?",
                "Cancel", "Yes",
                [](auto, bool btn2) {
                    if (btn2) {
                        FLAlertLayer::create("Info", "Unzip the downloaded file and look for <cl>ffmpeg.exe</c> in the 'bin' folder.", "Ok")->show();
                        utils::web::openLinkInBrowser("https://www.gyan.dev/ffmpeg/builds/ffmpeg-git-essentials.7z");
                    }
                }
            );
            return;
        }

        g.renderer.ffmpegPath = Utils::toUtf8(ffmpegPath);
#else
        if (!foundApi) {
#if L1UP_GD_2091
            FLAlertLayer::create("Error", "Renders on Android need the <cl>FFmpeg API</c> mod, which <cr>isn't out for this version of the game</c> yet.", "Ok")->show();
#else
            FLAlertLayer::create("Error", "<cl>FFmpeg API</c> not found. Download it to render a level.", "Ok")->show();
#endif
            return;
        }
#endif

        if (!PlayLayer::get()) {
            FLAlertLayer::create("Warning", "<cl>Open a level</c> to start rendering it.", "Ok")->show();
            return;
        }

        if (!between(savedNumber("render_width2"), 2, 8192) || !between(savedNumber("render_height"), 2, 8192) || !between(savedNumber("render_fps"), 1, 240)) {
            FLAlertLayer::create("Error", "The <cl>size</c> has to be between 2 and 8192, and the <cl>FPS</c> between 1 and 240.", "Ok")->show();
            return;
        }

        std::filesystem::path path = Utils::getPathSetting("render_folder");
        std::error_code ec;

        if (!std::filesystem::exists(path, ec) && utils::file::createDirectoryAll(Utils::fromStd(path)).isErr()) {
            FLAlertLayer::create("Error", "There was an error getting the renders folder. ID: 11", "Ok")->show();
            return;
        }

#ifdef GEODE_IS_ANDROID
        std::string card;
#else
        std::string card = "\nGraphics card: <cl>" + GraphicsCardLayer::name(Mod::get()->getSavedValue<std::string>("render_codec")) + "</c>";
#endif
        ask("Start Render",
            fmt::format("<cg>Start</c> rendering this level?\n<cl>{}x{}</c>, <cl>{} FPS</c>{}",
                savedNumber("render_width2"), savedNumber("render_height"), savedNumber("render_fps"), card),
            "Cancel", "Start", [] {
                auto& r = Global::get().renderer;
                if (!r.running() && !r.saving) r.start();
            });
    }
}

void Renderer::start() {
    PlayLayer* pl = PlayLayer::get();
    GameManager* gm = GameManager::sharedState();
    Mod* mod = Mod::get();
    fmod = FMODAudioEngine::sharedEngine();

    fps = savedNumber("render_fps"); // checked in toggle()
    codec = mod->getSavedValue<std::string>("render_codec");
    bitrate = mod->getSavedValue<std::string>("render_bitrate") + "M";
    extraArgs = mod->getSavedValue<std::string>("render_args");
    videoArgs = mod->getSavedValue<std::string>("render_video_args");
    extraAudioArgs = mod->getSavedValue<std::string>("render_audio_args");
    SFXVolume = mod->getSavedValue<double>("render_sfx_volume");
    musicVolume = mod->getSavedValue<double>("render_music_volume");
    stopAfter = geode::utils::numFromString<float>(mod->getSavedValue<std::string>("render_seconds_after")).unwrapOr(0.f);
    audioMode = AudioMode::Off;
    std::string extension = mod->getSavedValue<std::string>("render_file_extension");

    if (extension.empty()) extension = ".mp4";
    if (extension.front() != '.') extension = "." + extension;

    if (mod->getSavedValue<bool>("render_only_song")) audioMode = AudioMode::Song;
    if (mod->getSavedValue<bool>("render_record_audio")) audioMode = AudioMode::Record;

    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    
    std::string filename = fmt::format("render_{}_{}{}", Utils::safeFileName(pl->m_level->m_levelName), std::to_string(timestamp), extension);
    std::string path = Utils::toUtf8(Utils::getPathSetting("render_folder") / Utils::toPath(filename));

    width = savedNumber("render_width2");
    height = savedNumber("render_height");

    if (width % 2 != 0)
        width++;
    if (height % 2 != 0)
        height++;

    renderer.width = width;
    renderer.height = height;
    ogRes = cocos2d::CCEGLView::get()->getDesignResolutionSize();
    ogScaleX = cocos2d::CCEGLView::get()->m_fScaleX;
    ogScaleY = cocos2d::CCEGLView::get()->m_fScaleY;

    dontRender = true;
    recording = true;
    writerDone = false;
    saving = true;
    startedAudio = false;
    filmed = 0;
    filming = false;
    pace = 1.f;
    lastSteps = 0.f;
    lastBurst = {};
    timeAfter = 0.f;
    finishFrame = 0;
    pauseAttempts = 0;
    lastFrame_t = extra_t = 0;
    deadTime = 0.0;
    withMacro = !Global::get().macro.inputs.empty();

    if (!pl->m_levelEndAnimationStarted && pl->m_isPaused)
        Global::get().restart = true;

    if (Global::get().state != state::playing && !Global::get().macro.inputs.empty())
        Macro::togglePlaying();

    std::filesystem::path songFile = findSong(pl->m_level);
    if (audioMode == AudioMode::Song && songFile.empty() && !usingApi) {
        audioMode = AudioMode::Record;
        Notification::create("Song file not found, the game's audio will be recorded", NotificationIcon::Warning)->show();
    }

    audioEnd = "";
    liveAudio = false;
    shot = 0;
    sinceShot = unfilmed = 0.0;
    spent = {};
    started = Clock::now();
    together = 1;
    updates = 0;

    // A time warp changes how long the steps are, which has to take effect right away.
    bool timeWarp = std::ranges::any_of(CCArrayExt<GameObject*>(pl->m_objects), [](GameObject* object) { return object->m_objectID == 1935; });
    canCombine = Mod::get()->getSettingValue<bool>("render_combine_steps") && !timeWarp && !singleStepLevels.contains(levelKey(pl->m_level));

#ifdef GEODE_IS_WINDOWS
    if (canTakeOver && capture.takeOver(fmod->m_system)) {
        Global::updatePitch(1.f);

        if (audioMode == AudioMode::Record) {
            liveAudio = startedAudio = capture.start(fmod->m_system);
            fmod->m_globalChannel->getVolume(&ogSFXVol);
            fmod->m_backgroundMusicChannel->getVolume(&ogMusicVol);
            if (!liveAudio) log::warn("Render: the audio can't be recorded with the video: {}", capture.problem());
        }
    }
    else log::warn("Render: FMOD can't be taken over, the audio is recorded after the video");
#endif

    log::info("Render: starting with {}, audio mode {}, song \"{}\"", usingApi ? "FFmpeg API" : "ffmpeg.exe", audioMode, Utils::toUtf8(songFile));

    float songOffset = pl->m_levelSettings->m_songOffset + (fmod->m_musicOffset / 1000.f) + (levelStartFrame / Global::getTPS());
    bool fadeIn = pl->m_levelSettings->m_fadeIn;
    bool fadeOut = pl->m_levelSettings->m_fadeOut;
    int bitrateApi = geode::utils::numFromString<int64_t>(mod->getSavedValue<std::string>("render_bitrate")).unwrapOr(30) * 1000000;

    waiting.clear();
    done.clear();
    renderedFrames.clear();
    renderer.begin(std::clamp<size_t>((140 << 20) / renderer.frameSize(), 2, 8)); // the level gets its size with each update, menus keep theirs
#ifdef GEODE_IS_WINDOWS
    waitForScreen(false);
#endif

    ffmpeg::RenderSettings settings;
    settings.m_pixelFormat = ffmpeg::PixelFormat::RGB24;
    settings.m_codec = codec;
    settings.m_bitrate = bitrateApi;
    settings.m_width = width;
    settings.m_height = height;
    settings.m_fps = fps;
    settings.m_outputFile = Utils::toPath(path);
    settings.m_colorspaceFilters = colorspaceOptions(videoArgs);

    if (!Mod::get()->setSavedValue("first_render_", true)) {
        FLAlertLayer::create(
            "Warning",
            "If you have a macro for the level, <cl>let it run</c> to allow the level to render.",
            "Ok"
        )->show();
    }

    std::thread([&, path, songFile, songOffset, fadeIn, fadeOut, extension, bitrateApi, settings]() {
        // The game waits for this thread to take each frame. Whatever way it ends,
        // that wait has to end with it.
        auto noMoreFrames = [this] {
            {
                std::lock_guard guard(lock);
                writerDone = true;
                for (auto const& picture : waiting) done.push_back(picture.slot);
                waiting.clear();
            }
            frameSignal.notify_all();
        };

        struct Finish {
            decltype(noMoreFrames)& done;
            std::atomic<bool>& saving;
            ~Finish() { done(); saving = false; }
        } finish { noMoreFrames, saving };

        // Stopping changes the game's view and the level, only the main thread may.
        auto fail = [&noMoreFrames](std::string message) {
            noMoreFrames();
            Loader::get()->queueInMainThread([message] {
                auto& r = Global::get().renderer;
                r.audioMode = AudioMode::Off;
                if (r.recording) r.stop();
                Interface::updateLabels();
                FLAlertLayer::create("Error", message, "Ok")->show();
            });
        };

        #ifdef GEODE_IS_WINDOWS
        if (!usingApi) extraArgs = argsFor(codec, extraArgs);

        // NVIDIA's encoder can't be reached with ffmpeg.exe there.
        std::string codecName = codec;
        bool wantsLinux = !usingApi && subprocess::isWine() && codec.find("nvenc") != std::string::npos;
        bool onLinux = false;
        LinuxFfmpeg linuxFfmpeg(Utils::toStd(Mod::get()->getSaveDir()));

        auto ffmpegFailed = [&] {
            logFfmpegError();
            std::string reason = ffmpegReason();
            fail("ffmpeg <cr>couldn't make the video</c>. Try <cg>None</c> as the graphics card, and check the args."
                + (reason.empty() ? "" : "\nIt said: <cy>" + reason + "</c>")
                + (wantsLinux && !onLinux ? "\nYour <cl>system's own ffmpeg</c> couldn't be used either, the log says why." : ""));
        };
        #endif

        if (!codec.empty()) codec = "-c:v " + codec + " ";
        if (!bitrate.empty()) bitrate = "-b:v " + bitrate + " ";
        // Without it the video gets a format that's slower to make and that many players don't show.
        if (extraArgs.find("-pix_fmt") == std::string::npos) extraArgs = extraArgs.empty() ? "-pix_fmt yuv420p" : extraArgs + " -pix_fmt yuv420p";
        if (videoArgs.empty()) videoArgs = defaultVideoArgs;

        float fadeInTime = geode::utils::numFromString<float>(Mod::get()->getSavedValue<std::string>("render_fade_in_time")).unwrapOr(0.f);
        bool fadeInVideo = Mod::get()->getSavedValue<bool>("render_fade_in") && fadeInTime != 0.f;
        float fadeOutTime = geode::utils::numFromString<float>(Mod::get()->getSavedValue<std::string>("render_fade_out_time")).unwrapOr(0.f);
        bool fadeOutVideo = Mod::get()->getSavedValue<bool>("render_fade_out") && fadeOutTime != 0.f;

        std::string fadeArgs;
        std::string command;
        #ifdef GEODE_IS_WINDOWS
        subprocess::Popen process;
        subprocess::Connection connection;
        bool sendYuv = false;
        #endif

        if (fadeInVideo)
            fadeArgs = fmt::format(",fade=t=in:st=0:d={}", fadeInTime);

        if (usingApi) {
            auto res = ffmpeg.init(settings);
            if (res.isErr() && !settings.m_colorspaceFilters.empty()) {
                log::warn("FFmpeg API failed with the video args \"{}\" ({}), trying without", settings.m_colorspaceFilters, res.unwrapErr());
                ffmpeg::RenderSettings plain = settings;
                plain.m_colorspaceFilters.clear();
                res = ffmpeg.init(plain);
            }
            if (res.isErr()) {
                return fail(fmt::format("FFmpeg API failed to initialize: {}", res.unwrapErr()));
            }
            
        } else {
            #ifdef GEODE_IS_WINDOWS
            sendYuv = canSendYuv(videoArgs, extraArgs);

            auto arguments = [&](std::string const& input, std::string const& output) {
                std::string colors, filters;
                if (sendYuv) {
                    colors = "-color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 ";
                    if (!fadeArgs.empty()) filters = fmt::format(" -vf \"{}\"", fadeArgs.substr(1)); // without the comma
                }
                else filters = fmt::format(" -vf \"vflip,{}{}\"", videoArgs, fadeArgs);

                return fmt::format(
                    "-y -f rawvideo -pix_fmt {} {}-s {}x{} -r {} -i {} {}{}{}{}{} -an \"{}\"",
                    sendYuv ? "yuv420p" : "rgb24", colors, width, height, fps, input, codec, bitrate, colors, extraArgs, filters, output
                );
            };

            auto run = [&](std::string const& input) {
                command = fmt::format("\"{}\" {}", ffmpegPath, arguments(input, path));
                log::info("Executing: {}", command);
                process = subprocess::Popen(command, ffmpegLog().wstring());
            };

            std::error_code ec;
            std::filesystem::remove(ffmpegLog(), ec);

            auto address = [&] { return fmt::format("tcp://127.0.0.1:{}", connection.port()); };

            if (wantsLinux && connection.listen()) {
                std::string args = arguments(address(), LinuxFfmpeg::unixPath(Utils::toPath(path)));
                log::info("Executing with the system's ffmpeg: {}", args);

                onLinux = linuxFfmpeg.start(codecName, Utils::toPath(ffmpegPath).parent_path(), args, ffmpegLog())
                    && connection.accept([&] { return linuxFfmpeg.ended(); });

                if (onLinux) {
                    std::string text = utils::file::readString(Utils::fromStd(ffmpegLog())).unwrapOr("");
                    log::info("Render: {}", text.substr(0, text.find('\n')));
                }
                else {
                    connection.close();
                    log::warn("Render: the system's ffmpeg can't be used, trying ffmpeg.exe. {}",
                        utils::file::readString(Utils::fromStd(ffmpegLog())).unwrapOr(""));
                    std::filesystem::remove(ffmpegLog(), ec);
                }
            }

            // Wine's pipes only manage about 60 frames a second.
            if (!onLinux && subprocess::isWine() && connection.listen()) {
                run(address());
                if (!connection.accept([&] { return WaitForSingleObject(process.m_proc_info.hProcess, 0) != WAIT_TIMEOUT; })) {
                    log::warn("Render: ffmpeg.exe didn't connect, using a pipe");
                    process.close();
                    run("-");
                }
            }
            else if (!onLinux) run("-");
            #endif
        }

        MyRenderTexture::Picture frame;
        size_t frames = 0;

        // Empty or what went wrong.
        std::string apiError;
        auto send = [&](std::vector<uint8_t> const& picture) {
            if (usingApi) {
                auto res = ffmpeg.writeFrame(picture);
                if (res.isErr()) apiError = fmt::format("FFmpeg API failed: {}", res.unwrapErr());
                return res.isOk();
            }
            #ifdef GEODE_IS_WINDOWS
            return connection.open() ? connection.write(picture.data(), picture.size()) : process.m_stdin.write(picture.data(), picture.size());
            #else
            return false;
            #endif
        };

        auto sendingFailed = [&] {
            if (usingApi) {
                fail(apiError);
                ffmpeg.stop();
            }
            #ifdef GEODE_IS_WINDOWS
            else {
                // It's gone, the rest of the level would be for nothing.
                connection.close();
                onLinux ? linuxFfmpeg.wait(std::chrono::seconds(10)) : process.close();
                ffmpegFailed();
            }
            #endif
        };

#ifdef GEODE_IS_WINDOWS
        // One picture is converted by a few threads while the one before is sent.
        size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 4);
        Workers workers(threads);
        std::vector<uint8_t> converted[2];
        for (auto& picture : converted) picture.resize(sendYuv ? pixels::yuvSize(width, height) : static_cast<size_t>(width) * height * 3);
        size_t current = 0;
        bool unsent = false;
        double sending = 0.0, converting = 0.0;

        std::vector<uint8_t> black;
        auto convertAndSend = [&] {
            if (!frame.pixels) { // the driver didn't hand it out
                black.resize(static_cast<size_t>(width) * height * 4);
                frame.pixels = black.data();
            }
            auto start = Clock::now();
            workers.start([&](size_t i) {
                size_t half = height / 2; // pairs of rows
                (sendYuv ? pixels::toYuv : pixels::toRgb)(frame.pixels, converted[current].data(), width, height, half * i / threads * 2, half * (i + 1) / threads * 2);
            });

            bool sent = !unsent || send(converted[1 - current]);
            sending += std::chrono::duration<double>(Clock::now() - start).count();
            workers.wait();
            converting += workers.seconds();

            unsent = true;
            current = 1 - current;
            return sent;
        };
#endif

        while (true) {
            {
                std::unique_lock guard(lock);
                // Nothing announces the end of the recording, hence the timeout.
                frameSignal.wait_for(guard, std::chrono::milliseconds(20), [this] { return !waiting.empty(); });

                if (waiting.empty()) {
                    if (recording || pause || recordingAudio) continue;
                    break;
                }

                frame = waiting.front();
                waiting.pop_front();
            }
            frames++;
            filmed++;

#ifdef GEODE_IS_WINDOWS
            bool sent = convertAndSend();
#else
            bool sent = send(*frame.memory);
#endif
            {
                std::lock_guard guard(lock);
                done.push_back(frame.slot);
            }
            frameSignal.notify_all();
            if (!sent) return sendingFailed();
        }

#ifdef GEODE_IS_WINDOWS
        if (unsent && !send(converted[1 - current])) return sendingFailed();
        log::info("Render: {:.2f}s to send the frames, {:.2f}s to convert them with {} threads", sending, converting, threads);
#endif

        if (frames == 0) {
            if (usingApi) ffmpeg.stop();
            #ifdef GEODE_IS_WINDOWS
            else {
                connection.close();
                onLinux ? linuxFfmpeg.wait(std::chrono::seconds(10)) : process.close();
            }
            #endif

            std::error_code ec;
            std::filesystem::remove(Utils::toPath(path), ec);
            log::info("Render: cancelled before the first frame");
            Loader::get()->queueInMainThread([] {
                Notification::create("Render Cancelled", NotificationIcon::Info)->show();
            });
            return;
        }

        if (usingApi) {
            ffmpeg.stop();
        }
        else {
            #ifdef GEODE_IS_WINDOWS
            connection.close();
            if (onLinux ? linuxFfmpeg.wait(std::chrono::minutes(2)) : process.close()) return ffmpegFailed();
            #endif
        }

        Loader::get()->queueInMainThread([] {
            Notification::create("Saving Render...", NotificationIcon::Loading)->show();
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        // As long as the video, whatever happened to the level's clock in it.
        double totalTime = static_cast<double>(frames) / fps;

        std::vector<int16_t> recorded;
        if (audioMode == AudioMode::Record) recorded = capture.take(totalTime);

        log::info("Render: {} frames, {:.2f}s, audio mode {}, {:.2f}s of audio recorded in {} parts, loudest {}, ended because {}",
            frames, totalTime, audioMode, recorded.size() / 2.0 / AudioCapture::sampleRate, capture.calls(), capture.peak(), *audioEnd ? audioEnd : "-");

        bool noAudio = audioMode == AudioMode::Off || (SFXVolume == 0.f && musicVolume == 0.f);

        // What went wrong with recording the game's audio, if anything.
        std::string problem;
        if (!noAudio && audioMode == AudioMode::Record) {
            if (!startedAudio)
                problem = fmt::format("the level never started again for it, {}", audioEnd);
            else if (!capture.problem().empty())
                problem = "FMOD refused: " + capture.problem();
            else if (capture.calls() == 0)
                problem = fmt::format("no sound arrived before it ended, {}", audioEnd);
            else if (recorded.empty())
                problem = fmt::format("it ended right away, {}", audioEnd);
            else if (capture.peak() == 0)
                problem = "the game was silent";
        }

        if (!problem.empty()) {
            log::error("Render: the audio wasn't recorded: {}", problem);

            // Better the song alone than nothing. FFmpeg API can't start it at an offset.
            if (!usingApi && musicVolume > 0.f && !songFile.empty()) {
                audioMode = AudioMode::Song;
                Loader::get()->queueInMainThread([problem] {
                    FLAlertLayer::create("Warning", "The game's audio <cr>couldn't be recorded</c>, so the render only has the <cl>song</c>.\nReason: " + problem + ".", "Ok")->show();
                });
            }
        }

        bool songMissing = audioMode == AudioMode::Song && songFile.empty();

        if (noAudio || songMissing || (audioMode == AudioMode::Record && !problem.empty())) {
            if (!noAudio) {
                std::string message = songMissing ? "Song File not found." : "No audio could be recorded: " + problem + ".";
                Loader::get()->queueInMainThread([message] {
                    FLAlertLayer::create("Error", message, "Ok")->show();
                });

                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }

            Loader::get()->queueInMainThread([] {
                Notification::create("Render Saved Without Audio", NotificationIcon::Success)->show();
            });

            return;
        }

        std::filesystem::path videoPath = Utils::toPath(path);
        std::filesystem::path tempPath = videoPath.parent_path() / Utils::toPath("temp_" + Utils::toUtf8(videoPath.filename()));
        std::filesystem::path tempPathAudio = Utils::toStd(Mod::get()->getSaveDir() / "temp_audio_file.wav");

        auto saveRecording = [&] {
            return utils::file::writeBinary(Utils::fromStd(tempPathAudio), AudioCapture::toWav(recorded)).isOk();
        };

        if (usingApi) {
            std::vector<float> samples = AudioCapture::toFloat(recorded); // the API only looks at it, so it has to stay
            geode::Result<> res = ffmpeg::events::AudioMixer::mixVideoRaw(videoPath, samples, tempPath);

            if (res.isErr() && saveRecording()) {
                log::warn("FFmpeg API couldn't add the audio ({}), trying it as a file", res.unwrapErr());
                res = ffmpeg::events::AudioMixer::mixVideoAudio(videoPath, tempPathAudio, tempPath);
            }

            if (res.isErr()) {
                std::error_code ec;
                std::filesystem::remove(tempPath, ec);
                std::filesystem::remove(tempPathAudio, ec);

                std::string message = fmt::format("The video was saved, but FFmpeg API couldn't add the audio: {}", res.unwrapErr());
                Loader::get()->queueInMainThread([message] {
                    FLAlertLayer::create("Error", message, "Ok")->show();
                });
                return;
            }
        }
        else {
            #ifdef GEODE_IS_WINDOWS

            if (fadeOutTime > totalTime) fadeOutTime = totalTime / 2;
            float fadeOutStart = totalTime - fadeOutTime;

            if (fadeOutVideo) {
                auto fadeArguments = [&](std::string const& from, std::string const& to) {
                    return fmt::format("-y -i \"{}\" -vf \"fade=t=out:st={}:d={}\" {}{}-c:a copy \"{}\"", from, fadeOutStart, fadeOutTime, codec, bitrate, to);
                };
                std::string faded = path + "_temp" + extension;
                bool worked;

                if (onLinux) {
                    command = fadeArguments(LinuxFfmpeg::unixPath(videoPath), LinuxFfmpeg::unixPath(Utils::toPath(faded)));
                    log::info("Executing with the system's ffmpeg (Fade Out): {}", command);
                    worked = linuxFfmpeg.start(codecName, Utils::toPath(ffmpegPath).parent_path(), command, ffmpegLog())
                        && linuxFfmpeg.wait(std::chrono::hours(1)) == 0;
                    if (!worked) logFfmpegError();
                }
                else {
                    command = fmt::format("\"{}\" {}", ffmpegPath, fadeArguments(path, faded));
                    log::info("Executing (Fade Out): {}", command);
                    worked = runFfmpeg(command);
                }

                if (worked) {
                    std::error_code ec;
                    std::filesystem::remove(videoPath, ec);
                    if (ec) log::warn("Failed to remove old render file.");
                    else {
                        ec.clear();
                        std::filesystem::rename(Utils::toPath(path + "_temp" + extension), videoPath, ec);
                        if (ec) log::warn("Failed to rename temp render file.");
                    }
                }
            }

            if (audioMode == AudioMode::Record) {
                if (!saveRecording()) {
                    Loader::get()->queueInMainThread([] {
                        FLAlertLayer::create("Error", "There was an error adding the song. ID: 140", "Ok")->show();
                    });
                    return;
                }
            }

            {

                std::string fadeInString;
                if ((fadeIn && audioMode == AudioMode::Song) || fadeInVideo) 
                    fadeInString = fmt::format(", afade=t=in:d={}", fadeInVideo ? std::to_string(fadeInTime) : "2");

                std::string fadeOutString;
                if ((fadeOut && audioMode == AudioMode::Song) || fadeOutVideo) 
                    fadeOutString = fmt::format(
                        ", afade=t=out:d={}:st={}", 
                        fadeOutVideo ? std::to_string(fadeOutTime) : "2",
                        fadeOutVideo ? fadeOutStart : totalTime - timeAfter - 3.5f
                    );

                std::filesystem::path file = audioMode == AudioMode::Song ? songFile : tempPathAudio;
                float offset = audioMode == AudioMode::Song ? songOffset : 0.f;

                if (!extraAudioArgs.empty()) extraAudioArgs += " ";

                std::string volume = audioMode == AudioMode::Song ? fmt::format(",volume={:.2f}", musicVolume) : "";

                command = fmt::format(
                    "\"{}\" -y -ss {} -i \"{}\" -i \"{}\" -map 1:v:0 -map 0:a:0 -t {} -c:v copy {} -filter:a \"adelay=0|0{}{}{}\" \"{}\"",
                    ffmpegPath,
                    offset,
                    Utils::toUtf8(file),
                    path,
                    totalTime,
                    extraAudioArgs,
                    fadeInString,
                    fadeOutString,
                    volume,
                    Utils::toUtf8(tempPath)
                );

                log::info("Executing (Audio): {}", command);

                if (!runFfmpeg(command)) {
                    Loader::get()->queueInMainThread([] {
                        FLAlertLayer::create("Error", "There was an error adding the song. Wrong Audio Args.", "Ok")->show();
                    });
                    return;
                }
            }

            #endif 
        }

        std::error_code ec;
        std::filesystem::remove(videoPath, ec);
        if (ec) log::warn("Failed to remove old render file.");
        else {
            ec.clear();
            std::filesystem::rename(tempPath, videoPath, ec);
            if (ec) log::warn("Failed to rename temp render file.");
        }

        ec.clear();
        std::filesystem::remove(tempPathAudio, ec);
        if (ec) log::warn("Failed to remove temp audio file.");

        Loader::get()->queueInMainThread([] {
            Notification::create("Render Saved With Audio", NotificationIcon::Success)->show();
        });
        
        }).detach();
}

void Renderer::stop(int frame) {
    // The last frames are still on the graphics card.
    while (renderer.hasFrames()) handOver();
    filming = false;

    double videoLength = static_cast<double>(shot) / fps;
    if (recording) {
        double real = std::chrono::duration<double>(Clock::now() - started).count();
        log::info("Render: {} frames in {:.2f}s, {:.2f}x real time. Game {:.2f}s ({} updates), drawing {:.2f}s, waiting for ffmpeg {:.2f}s, for the graphics card {:.2f}s, sound {:.2f}s",
            shot, real, real > 0.0 ? videoLength / real : 0.0, spent.game, updates, spent.draw, spent.ffmpeg, spent.reading, spent.sound);
    }

    if (liveAudio) {
        while (capture.seconds() < videoLength) capture.mix(true); // of the last frame
        capture.stop();
        setVolumes(ogSFXVol, ogMusicVol);
        audioEnd = "the video ends here";
    }
    capture.giveBack();

    // Nothing was filmed, so there's nothing to add sound to.
    if (recording && shot == 0) audioMode = AudioMode::Off;

    renderedFrames.clear();
    finishFrame = Global::getCurrentFrame() + Global::get().deathOffset;
    pause = true;
    recording = false;
    timeAfter = 0.f;

    // FFmpeg API can't start a song at an offset or change its volume.
    if (usingApi && audioMode == AudioMode::Song) audioMode = AudioMode::Off;

    if (PlayLayer* pl = PlayLayer::get()) {
        showEndScreen(pl, true);

        if (pl->m_isPaused && audioMode == AudioMode::Record && !liveAudio) {
            if (PauseLayer* layer = Global::getPauseLayer()) {
                CCScene* scene = CCDirector::sharedDirector()->getRunningScene();
                if (RecordLayer* xdbot = scene->getChildByType<RecordLayer>(0))
                    xdbot->onClose(nullptr);
                
                layer->onResume(nullptr);
            }
        }
        else if (pl->m_levelEndAnimationStarted) {
            finishFrame = 0;
        }

    } else if (!liveAudio)
        audioMode = AudioMode::Off;

    if (audioMode == AudioMode::Record && !liveAudio) {
        recordingAudio = true;
        dontRecordAudio = true;
        restartTries = 0;
        lastRestartTry = {};
        Notification::create("Recording Audio...", NotificationIcon::Loading)->show();
    }

    pause = false;
#ifdef GEODE_IS_WINDOWS
    waitForScreen(true);
#endif
    takeBack(true);
    renderer.end();
    changeRes(true);
}

void Renderer::changeRes(bool og) {
    cocos2d::CCEGLView* view = cocos2d::CCEGLView::get();
    cocos2d::CCSize res = {0, 0};
    float scaleX = 1.f;
    float scaleY = 1.f;

    res = og ? ogRes : CCSize(320.f * (width / static_cast<float>(height)), 320.f);
    scaleX = og ? ogScaleX : (width / res.width);
    scaleY = og ? ogScaleY : (height / res.height);

    if (res == CCSize(0, 0) && !og) return changeRes(true);
       
    CCDirector::sharedDirector()->m_obWinSizeInPoints = res;
    view->setDesignResolutionSize(res.width, res.height, ResolutionPolicy::kResolutionExactFit);
    view->m_fScaleX = scaleX;
    view->m_fScaleY = scaleY;
}

void MyRenderTexture::end() {
    if (fbo != 0) glDeleteFramebuffers(1, &fbo);
    fbo = 0;

#ifdef GEODE_IS_WINDOWS
    if (!buffers.empty()) glDeleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
    buffers.clear();
#else
    memory.clear();
#endif
    slots = 0;
    freeSlots.clear();
    drawn.clear();

    CC_SAFE_RELEASE_NULL(preview);
    CC_SAFE_RELEASE_NULL(texture);
}

void MyRenderTexture::begin(size_t waiting) {
    end();
    slots = onTheWay + waiting;
    for (size_t i = 0; i < slots; i++) freeSlots.push_back(i);

    int oldFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);

    texture = new CCTexture2D();
    {
        std::vector<char> black(static_cast<size_t>(width) * height * 3);
        texture->initWithData(black.data(), kCCTexture2DPixelFormat_RGB888, width, height, CCSize(static_cast<float>(width), static_cast<float>(height)));
    }

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->getName(), 0);
    glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);

    // Shows the last frame on screen. OpenGL draws upside down into a texture.
    preview = CCSprite::createWithTexture(texture);
    preview->setFlipY(true);
    preview->retain();

#ifdef GEODE_IS_WINDOWS
    buffers.resize(slots);
    glGenBuffers(static_cast<GLsizei>(slots), buffers.data());
    for (unsigned buffer : buffers) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
        glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<size_t>(width) * height * 4, nullptr, GL_STREAM_READ);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
#else
    memory.resize(slots);
#endif
}

void MyRenderTexture::draw(PlayLayer* pl) {
    int oldFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glClear(GL_COLOR_BUFFER_BIT);

    drawing = true;
    pl->visit();
    drawing = false;

    size_t slot = freeSlots.back();
    freeSlots.pop_back();
    drawn.push_back(slot);

#ifdef GEODE_IS_WINDOWS
    // Only asks for the picture. The graphics card copies it while the game goes on
    // with the next one, and BGRA is the way it has it already.
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[slot]);
    glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
#else
    memory[slot].resize(frameSize());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, memory[slot].data());
#endif

    glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);
    CCDirector::sharedDirector()->setViewport();
}

MyRenderTexture::Picture MyRenderTexture::take() {
    Picture picture { drawn.front() };
    drawn.pop_front();

#ifdef GEODE_IS_WINDOWS
    // The writer's threads read it right from there, at 4K a copy takes longer than
    // everything else the game does for a frame.
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[picture.slot]);
    picture.pixels = static_cast<uint8_t const*>(glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY));
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
#else
    picture.memory = &memory[picture.slot];
    picture.pixels = picture.memory->data();
#endif
    return picture;
}

void MyRenderTexture::giveBack(size_t slot) {
#ifdef GEODE_IS_WINDOWS
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[slot]);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
#endif
    freeSlots.push_back(slot);
}

void MyRenderTexture::show() {
    auto screen = CCDirector::sharedDirector()->getWinSize();
    auto size = preview->getContentSize();
    preview->setPosition(screen / 2.f);
    preview->setScale(std::min(screen.width / size.width, screen.height / size.height));
    preview->visit();
}

// Up to the next frame of the video, where nothing needs the steps on their own.
int Renderer::stepsForUpdate(PlayLayer* pl) {
    auto& g = Global::get();
    if (!canCombine || fps == 0 || Global::getTPS() != 240.f || 240 % fps != 0) return 1;

    if (g.state != state::playing || !g.macro.xdBotMacro || !g.macro.progressFrames || !g.macro.deaths.empty()) return 1;
    if (g.firstAttempt || g.restart || g.continuing || dontRender || FrameStepper::holding()) return 1;
    if (pl->m_player1->m_isDead || pl->m_hasCompletedLevel || pl->m_levelEndAnimationStarted) return 1;
    if (pl->m_resumeTimer > 0 || pl->m_gameState.m_timeWarp != 1.f) return 1;

    int frame = Global::getCurrentFrame();
    int steps = 240 / static_cast<int>(fps);
    return frame > 10 ? steps - frame % steps : 1;
}

// The player died where the macro doesn't. What's left is filmed with single steps, in
// the attempt that follows.
void Renderer::desynced(PlayLayer* pl) {
    if (!canCombine || updates == 0 || macroFinished()) return;
    canCombine = false;
    singleStepLevels.insert(levelKey(pl->m_level));

    log::warn("Render: the player died at frame {}, going on with single steps", Global::getCurrentFrame());
    Notification::create("The macro went out of sync. Render again, slower but exact", NotificationIcon::Warning, 5.f)->show();
}

void Renderer::captureFrame() {
    {
        Stopwatch timer { spent.ffmpeg };
        takeBack(false);
    }
    {
        Stopwatch timer { spent.draw };
        PlayLayer* pl = PlayLayer::get();
        Interface::updateOverlays();
        showEndScreen(pl, false);
        renderer.draw(pl);
    }
    filming = true;
    shot++;
    sinceShot = 0.0;

    if (renderer.full()) handOver();
}

// Makes the sound of the time that just passed in the game.
void Renderer::moveSound(double dt) {
    if (!capture.tookOver()) return;
    Stopwatch timer { spent.sound };
    if (liveAudio) setVolumes(SFXVolume, musicVolume);

    double frame = 1.0 / fps;
    sinceShot += dt;

    // Before the first frame, or while the player respawns: the game goes on, but
    // it's not in the video.
    if (!liveAudio || shot == 0 || sinceShot > std::max(0.1, frame * 3.0)) {
        for (unfilmed += dt; unfilmed > 0.0; unfilmed -= capture.blockSeconds()) capture.mix(false);
        return;
    }

    // The last frame began when it was drawn.
    double length = (shot - 1) * frame + std::min(sinceShot, frame);
    while (capture.seconds() < length) capture.mix(true);
}

void Renderer::setVolumes(float sfx, float music) {
    fmod->m_globalChannel->setVolume(sfx);
    fmod->m_backgroundMusicChannel->setVolume(music);
}

// Gives the oldest frame to the writer's thread.
void Renderer::handOver() {
    Stopwatch timer { spent.reading };
    auto picture = renderer.take();
    {
        std::lock_guard guard(lock);
        writerDone ? done.push_back(picture.slot) : waiting.push_back(picture);
    }
    frameSignal.notify_all();
}

// Makes the slots free that the writer's thread is done with. Waits for one if there is
// none, or for all of them.
void Renderer::takeBack(bool all) {
    while (true) {
        std::vector<size_t> slots;
        {
            std::lock_guard guard(lock);
            slots.swap(done);
        }
        for (size_t slot : slots) renderer.giveBack(slot);
        if (all ? renderer.allBack() : renderer.canDraw()) return;

        std::unique_lock guard(lock);
        frameSignal.wait(guard, [this] { return !done.empty(); });
    }
}

bool Renderer::macroFinished() {
    auto& g = Global::get();
    if (!withMacro) return false;
    if (g.state != state::playing) return true;

    return g.currentAction >= g.macro.inputs.size() && g.currentDeath >= g.macro.deaths.size();
}

void Renderer::handleDeadRecording(PlayLayer* pl, int frame, float dt) {
    if (dontRender) return;

    // Died with nothing left to play (macro over, or playback turned off): done.
    if (macroFinished()) return stop(frame);

    // Only Record Deaths macros keep filming through the death, so the video
    // stays in step with the audio pass (which hears the respawn too).
    if (Global::get().macro.deaths.empty()) return;

    deadTime += dt;
    double frameDt = 1.0 / static_cast<double>(fps);

    if (deadTime + extra_t >= frameDt) {
        extra_t = deadTime + extra_t - frameDt;
        if (extra_t > frameDt) extra_t = 0.0;
        deadTime = 0.0;
        captureFrame();
    }
}

void Renderer::handleRecording(PlayLayer* pl, int frame) {
    if (!pl) return stop(frame);
    if (dontRender || pl->m_player1->m_isDead) return;

    auto& g = Global::get();

    // Frames keep counting across Record Deaths restarts.
    int macroFrame = frame + g.deathOffset;
    if (renderedFrames.contains(macroFrame) && macroFrame > 10)
        return;

    renderedFrames.insert(macroFrame);

    // The level restarted (death respawn): its clock went back to 0.
    if (pl->m_gameState.m_levelTime < lastFrame_t)
        lastFrame_t = pl->m_gameState.m_levelTime;

    if (!pl->m_hasCompletedLevel || timeAfter < stopAfter) {

        float dt = 1.f / static_cast<double>(fps);
        if (pl->m_hasCompletedLevel) {
            timeAfter += dt;
        }

        float time = pl->m_gameState.m_levelTime + extra_t - lastFrame_t;
        if (time >= dt) {
            extra_t = time - dt;
            lastFrame_t = pl->m_gameState.m_levelTime;

            // Music restarts with each attempt, so sync it to this attempt's frame.
            int correctMusicTime = static_cast<int>((static_cast<float>(pl->m_gameState.m_levelTime) + pl->m_levelSettings->m_songOffset) * 1000);
            correctMusicTime += fmod->m_musicOffset;

            if (!capture.tookOver() && fmod->getMusicTimeMS(0) - correctMusicTime >= 110)
                fmod->setMusicTimeMS(correctMusicTime, true, 0);

            captureFrame();
        }
    }
    else stop(frame);
}

bool Renderer::tryPause() {
    if (!recordingAudio) return true;

    pauseAttempts++;

    if (pauseAttempts > 5) {
        pauseAttempts = 0;
        stopAudio("the level was paused");
        return true;
    }

    return false;
}

void Renderer::startAudio(PlayLayer* pl) {
    EndLevelLayer* endLevelLayer = pl->getChildByType<EndLevelLayer>(0);
    if (dontRecordAudio) return;

    if (pl->m_levelEndAnimationStarted && endLevelLayer != nullptr) {
        // The screen takes a moment to go away.
        auto now = std::chrono::steady_clock::now();
        if (now - lastRestartTry < std::chrono::milliseconds(500)) return;
        lastRestartTry = now;
        restartTries++;

        #ifdef GEODE_IS_WINDOWS
        if (restartTries <= 3) {
            CCKeyboardDispatcher::get()->dispatchKeyboardMSG(enumKeyCodes::KEY_Space, true, false, 0);
            CCKeyboardDispatcher::get()->dispatchKeyboardMSG(enumKeyCodes::KEY_Space, false, false, 0);
            return;
        }
        #endif

        // No keyboard, or nothing listens to it: press the button itself.
        endLevelLayer->onReplay(nullptr);
    }
    else if (!pl->m_levelEndAnimationStarted) {

        if (Global::get().state != state::playing)
            Macro::togglePlaying();

        // Stopped by hand in the middle of the level, the macro is still playing.
        pl->resetLevelFromStart();

        auto fmod = FMODAudioEngine::sharedEngine();
        fmod->m_globalChannel->getVolume(&ogSFXVol);
        fmod->m_backgroundMusicChannel->getVolume(&ogMusicVol);

        audioBegun = false;
        audioClock = 0.0;
        audioTime = 0.0;
        soundCalls = 0;
        soundSince = clockMoved = std::chrono::steady_clock::now();
        timeAfter = 0.f;
        if (!capture.start(fmod->m_system))
            log::error("Couldn't start recording the game's audio: {}", capture.problem());
        else
            log::info("Render: recording the audio, end screen restarted in {} tries", restartTries);

        startedAudio = true;
        pauseAttempts = 0;
        if (CCNode* lbl = pl->getChildByID("recording-audio-label"_spr))
            lbl->setVisible(true);
    }
}

// Drops the sound from before the attempt's clock runs (all of it, when the level
// restarts). Recorded deaths restart it too, but those belong to the video.
void Renderer::alignAudio(PlayLayer* pl, float dt) {
    auto& g = Global::get();
    double now = pl->m_gameState.m_levelTime;
    bool restarted = now < audioClock && g.deathOffset == 0 && g.currentDeath == 0;
    double passed = now >= audioClock ? now - audioClock : now;
    audioClock = now;

    // Nothing else would ever end it then.
    auto real = std::chrono::steady_clock::now();
    if (passed > 0.0) clockMoved = real;
    else if (pl->m_hasCompletedLevel && real - clockMoved > std::chrono::seconds(3))
        return stopAudio("the level is over and its clock stopped");

    if (audioBegun && !restarted) {
        // The video goes on while the player is dead, the level's clock doesn't.
        audioTime += pl->m_player1->m_isDead ? std::max(passed, static_cast<double>(dt)) : passed;
    }
    else {
        capture.clear();
        audioBegun = now > 0.0;
        audioTime = now;
        audioSince = real;
        if (!audioBegun) return;
    }

    // A bit ahead of the level, that much is normal between two frames.
    capture.pace(audioTime + 0.025);
}

bool Renderer::soundBehind() {
    auto now = std::chrono::steady_clock::now();
    if (int calls = capture.calls(); calls != soundCalls) {
        soundCalls = calls;
        soundSince = now;
    }

    // Without any sound coming there's nothing to wait for.
    return audioBegun && audioTime - capture.seconds() > 0.09 && now - soundSince < std::chrono::milliseconds(500);
}

// A frame or two off is still the same death.
bool Renderer::deathRecorded() {
    auto& g = Global::get();
    int frame = Global::getCurrentFrame() + g.deathOffset;
    return std::ranges::any_of(g.macro.deaths, [frame](int death) { return std::abs(death - frame) <= 2; });
}

void Renderer::stopAudio(char const* why) {
    capture.stop();
    audioEnd = why;

    // Real time is longer when the level lags, the other three should be the same.
    double real = startedAudio && audioBegun ? std::chrono::duration<double>(std::chrono::steady_clock::now() - audioSince).count() : 0.0;
    log::info("Render: audio attempt over, {}. The level ran for {:.2f}s in {:.2f}s, {:.2f}s of sound, the video has {:.2f}s", why, audioTime, real, capture.seconds(), videoSeconds());

    // Not changed yet if it never got to start.
    if (startedAudio) setVolumes(ogSFXVol, ogMusicVol);

    recordingAudio = false;
    if (PlayLayer* pl = PlayLayer::get())
        if (CCNode* lbl = pl->getChildByID("recording-audio-label"_spr))
                lbl->setVisible(false);
}

void Renderer::handleAudioRecording(PlayLayer* pl, int frame) {
    auto& g = Global::get();
    
    setVolumes(SFXVolume, musicVolume);

    if (!pl) {
        g.renderer.stopAudio("the level was closed");
        return;
    }

    // The attempt has to run before it can be over.
    if (!audioBegun) return;

    double total = videoSeconds();
    if (CCNode* lbl = pl->getChildByID("recording-audio-label"_spr); lbl && total > 0.0) {
        int percent = std::clamp(static_cast<int>(audioTime / total * 100.0), 0, 100);
        static_cast<CCLabelBMFont*>(lbl)->setString(fmt::format("Recording Audio {}%", percent).c_str());
    }

    // There's nothing to put more sound on, whatever the level still does.
    if (total > 0.0 && audioTime >= total + 0.1) {
        g.renderer.stopAudio("the video ends here");
        return;
    }

    if (finishFrame != 0 && frame + g.deathOffset >= finishFrame) {
        g.renderer.stopAudio("the video ends here");
        return;
    }

    if (!pl->m_hasCompletedLevel || timeAfter < stopAfter) {
        float dt = 1.f / static_cast<double>(fps);
        if (pl->m_hasCompletedLevel)
            timeAfter += dt;
    }
    else
        g.renderer.stopAudio("the level was completed");
}