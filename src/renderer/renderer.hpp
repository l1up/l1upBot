#include "../includes.hpp"
#include "ffmpeg_api.hpp"
#include "audio_capture.hpp"

#include <atomic>
#include <condition_variable>

enum AudioMode {
    Off = 0,
    Song = 1,
    Record = 2
};

class MyRenderTexture {
public:
    unsigned width, height;
    int old_fbo, old_rbo;
    unsigned fbo = 0;
    geode::prelude::CCTexture2D* texture = nullptr;
    void begin();
    void end(); // gives the video memory back; main thread only
    void capture(std::mutex& lock, std::vector<uint8_t>& data, volatile bool& lul);
};

class Renderer {
public:

    Renderer() : width(1920), height(1080), fps(60) {}

    volatile bool frameHasData;
    bool levelFinished = false;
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
    bool isPlatformer = false;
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

    // The audio is recorded in a second attempt. It starts counting with the
    // level's clock, like the video.
    AudioCapture capture;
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
    std::vector<uint8_t> currentFrame;
    std::mutex lock;
    // Told whenever frameHasData or writerDone changes.
    std::condition_variable frameSignal;
    bool writerDone = false;             // nobody takes frames any more
    std::atomic<bool> saving = false;    // the last render's thread is still at work
    std::string codec = "", bitrate = "12M", extraArgs = "", videoArgs = "", extraAudioArgs = "", path = "";
    std::string ffmpegPath; // UTF-8
    std::unordered_set<int> renderedFrames;

    FMODAudioEngine* fmod = nullptr;
    cocos2d::CCSize ogRes = {0, 0};
    float ogScaleX = 1.f;
    float ogScaleY = 1.f;

    // The attempt that only records the audio is running, nobody has to see it.
    bool soundOnly() const { return recordingAudio && startedAudio; }

    void captureFrame();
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
    
    static bool toggle();
    static bool shouldUseAPI();
    bool tryPause();
};