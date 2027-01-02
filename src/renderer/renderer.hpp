#include "../includes.hpp"
#include "ffmpeg_api.hpp"
#include "audio_capture.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>

enum AudioMode {
    Off = 0,
    Song = 1,
    Record = 2
};

class MyRenderTexture {
public:
    // All of it is for the main thread only.
    unsigned width = 0, height = 0;
    bool drawing = false;

    void begin();
    void end(); // gives the video memory back

    void draw(PlayLayer* pl);
    void show(); // the last frame, on screen

    // Frames that are drawn and not read yet. On Windows a few wait their turn, so the
    // game doesn't have to stand still until the graphics card is done with one.
#ifdef GEODE_IS_WINDOWS
    static constexpr int bufferCount = 3;
    bool full() const { return pending == bufferCount; }
    bool hasFrames() const { return pending > 0; }
#else
    bool full() const { return true; }
    bool hasFrames() const { return false; }
#endif
    void read(std::vector<uint8_t>& pixels); // the oldest one

    // What read() gives, the bottom row first: BGRA on Windows, RGB elsewhere.
#ifdef GEODE_IS_WINDOWS
    static constexpr int pixelSize = 4;
#else
    static constexpr int pixelSize = 3;
#endif
    size_t frameSize() const { return static_cast<size_t>(width) * height * pixelSize; }

private:
    unsigned fbo = 0;
    cocos2d::CCTexture2D* texture = nullptr;
    cocos2d::CCSprite* preview = nullptr;
    unsigned written = 0;
    unsigned pending = 0;
#ifdef GEODE_IS_WINDOWS
    unsigned buffers[bufferCount] = {};
#endif
};

class Renderer {
public:

    Renderer() : width(1920), height(1080), fps(60) {}

    bool recording = false;
    bool pause = false;
    int audioMode = 0;
    float ogMusicVol;
    float ogSFXVol;
    float SFXVolume = 1.f;
    float musicVolume = 1.f;

    bool usingApi = false;
    bool dontRender = false;
    bool dontRecordAudio = false;
    bool recordingAudio = false;
    bool startedAudio = false;
    int finishFrame = 0;
    int levelStartFrame = 0;

    float stopAfter = 3.f;
    float timeAfter = 0.f;
    unsigned width, height;
    unsigned fps;
    double lastFrame_t, extra_t;
    double deadTime = 0.0;
    bool withMacro = false;
    int pauseAttempts = 0;

    AudioCapture capture;

    // Where FMOD can be taken over, the audio is recorded together with the video.
    bool liveAudio = false;
    int shot = 0;                                               // frames, with those still on the graphics card
    double sinceShot = 0.0;                                     // game time
    // The game runs all steps of a frame in one update, like it does when it's played
    // at 60 FPS, instead of one update for each.
    int together = 1;                                           // steps of the current update
    bool canCombine = false;
    int updates = 0;
    double unfilmed = 0.0;                                      // sound that no frame needs, still to be made

    // Elsewhere that takes a second attempt. It starts counting with the level's
    // clock, like the video.
    bool audioBegun = false;
    double audioClock = 0.0;                                    // the level's, in this attempt
    double audioTime = 0.0;                                     // of the video, over all its attempts
    std::atomic<int> filmed = 0;                                // frames in the video
    int soundCalls = 0;                                         // to notice when no sound comes
    std::chrono::steady_clock::time_point soundSince = {};
    std::chrono::steady_clock::time_point clockMoved = {};      // the level's
    std::chrono::steady_clock::time_point audioSince = {};      // when its clock began
    char const* audioEnd = "";                                  // why that attempt ended
    int restartTries = 0;                                       // of the end screen
    std::chrono::steady_clock::time_point lastRestartTry = {};

    MyRenderTexture renderer;
    ffmpeg::events::Recorder ffmpeg;
    // Frames on their way to the writer's thread, and used ones to fill again. A few
    // in between keep both sides busy when one of them takes a moment longer.
    std::deque<std::vector<uint8_t>> waiting;
    std::vector<std::vector<uint8_t>> spare;
    size_t maxWaiting = 2;
    std::mutex lock;
    // Told whenever `waiting` or writerDone changes.
    std::condition_variable frameSignal;
    bool writerDone = false;             // nobody takes frames any more
    std::atomic<bool> saving = false;    // the last render's thread is still at work
    std::string codec = "", bitrate = "12M", extraArgs = "", videoArgs = "", extraAudioArgs = "";
    std::string ffmpegPath; // UTF-8
    std::unordered_set<int> renderedFrames;

    FMODAudioEngine* fmod = nullptr;
    cocos2d::CCSize ogRes = {0, 0};
    float ogScaleX = 1.f;
    float ogScaleY = 1.f;

    // The attempt that only records the audio is running, nobody has to see it.
    bool soundOnly() const { return recordingAudio && startedAudio; }

    bool filming = false;                                       // there's a frame to show
    struct { double game = 0, draw = 0, ffmpeg = 0, reading = 0, sound = 0; } spent; // seconds, for the log
    std::chrono::steady_clock::time_point started = {};
    float pace = 1.f;                                           // level time per real time
    float lastSteps = 0.f;
    std::chrono::steady_clock::time_point lastBurst = {};

    void captureFrame();
    void handOver();
    int stepsForUpdate(PlayLayer* pl);
    void desynced(PlayLayer* pl);
    void moveSound(double dt);
    void setVolumes(float sfx, float music);
    void changeRes(bool og);

    void start();
    void startAudio(PlayLayer* pl);

    void stop(int frame = 0);
    bool macroFinished();
    void handleDeadRecording(PlayLayer* pl, int frame, float dt);
    void stopAudio(char const* why = "it was stopped by hand");
    bool deathRecorded(); // the macro has a death right here
    void alignAudio(PlayLayer* pl, float dt);
    bool soundBehind(); // the level has to wait for the sound
    double videoSeconds() const { return static_cast<double>(filmed) / std::max(1, static_cast<int>(fps)); }

    void handleRecording(PlayLayer* pl, int frame);
    void handleAudioRecording(PlayLayer* pl, int frame);
    
    // Asks whether to start a render, or to stop the one that runs.
    static void toggle();
    static void ask(char const* title, std::string const& text, char const* no, char const* yes, void (*confirmed)());
    bool running() const { return recording || recordingAudio; }
    static void levelClosed(); // ends a render that is still going
    static bool shouldUseAPI();
    bool tryPause();
};