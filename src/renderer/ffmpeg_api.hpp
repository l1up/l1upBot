#pragma once

// Bridge to the FFmpeg API mod (eclipse.ffmpeg-api, optional dependency).
//
// Geode v5 rewrote the event system, so the old vendored copy of the FFmpeg API
// events header no longer compiles (and would no longer talk to the v5 build of
// the mod anyway). The v5-compatible header ships with FFmpeg API itself and is
// pulled in by the Geode CLI because the mod is listed as an optional
// dependency in mod.json.
//
// If that header is not available at build time, l1upBot still builds: the API
// path reports an error at runtime and the ffmpeg.exe path (Windows) keeps
// working.

#if __has_include(<eclipse.ffmpeg-api/include/events.hpp>)
    #include <eclipse.ffmpeg-api/include/events.hpp>
    #define XDBOT_HAS_FFMPEG_API 1
#else
    #if defined(_MSC_VER) && !defined(__clang__)
        #pragma message("l1upBot: FFmpeg API header not found, building without FFmpeg API support")
    #else
        #warning "l1upBot: FFmpeg API header not found, building without FFmpeg API support"
    #endif
    #define XDBOT_HAS_FFMPEG_API 0

    #include "ffmpeg/render_settings.hpp"
    #include <Geode/Result.hpp>
    #include <filesystem>
    #include <span>
    #include <string>
    #include <vector>

    namespace ffmpeg::events {
        class Recorder {
        public:
            bool isValid() const { return false; }
            geode::Result<> init(RenderSettings const&) { return unavailable(); }
            void stop() {}
            geode::Result<> writeFrame(std::vector<uint8_t> const&) { return unavailable(); }
            static std::vector<std::string> getAvailableCodecs() { return {}; }

        private:
            static geode::Result<> unavailable() {
                return geode::Err("l1upBot was built without FFmpeg API support");
            }
        };

        class AudioMixer {
        public:
            AudioMixer() = delete;
            static geode::Result<> mixVideoAudio(std::filesystem::path const&, std::filesystem::path const&, std::filesystem::path const&) {
                return geode::Err("l1upBot was built without FFmpeg API support");
            }
            // A span like in the real header, so a call that doesn't fit it fails here too.
            static geode::Result<> mixVideoRaw(std::filesystem::path const&, std::span<float>, std::filesystem::path const&) {
                return geode::Err("l1upBot was built without FFmpeg API support");
            }
        };
    }
#endif
