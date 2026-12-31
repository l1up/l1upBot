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
    double audioClock = 0.0;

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

    void captureFrame();
    void changeRes(bool og);

    void start();
    void startAudio(PlayLayer* pl);

    void stop(int frame = 0);
    bool macroFinished();
    void handleDeadRecording(PlayLayer* pl, int frame, float dt);
    void stopAudio();
    void alignAudio(PlayLayer* pl);

    void handleRecording(PlayLayer* pl, int frame);
    void handleAudioRecording(PlayLayer* pl, int frame);
    
    static bool toggle();
    static bool shouldUseAPI();
    bool tryPause();
};