#pragma once

// Bridge to the FFmpeg API mod (eclipse.ffmpeg-api, optional dependency).
//
// Its header comes with the mod itself, the Geode CLI downloads it because the mod
// is a dependency in mod.json. Without it l1upBot still builds: the API path reports
// an error at runtime and the ffmpeg.exe path (Windows) keeps working.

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

    #include <Geode/Result.hpp>
    #include <filesystem>
    #include <span>
    #include <string>
    #include <vector>

    namespace ffmpeg {
        enum class PixelFormat { RGB24 };

        struct RenderSettings {
            PixelFormat m_pixelFormat = PixelFormat::RGB24;
            std::string m_codec;
            int64_t m_bitrate = 30000000;
            uint32_t m_width = 1920;
            uint32_t m_height = 1080;
            uint16_t m_fps = 60;
            std::string m_colorspaceFilters;
            std::filesystem::path m_outputFile;
        };
    }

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
