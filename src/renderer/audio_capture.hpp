#pragma once

#include <Geode/Geode.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Records what the game plays, straight from FMOD's mixer. No file is involved, so
// it works the same everywhere and nothing goes silent meanwhile.
class AudioCapture {
public:

    static constexpr int sampleRate = 44100;

    ~AudioCapture() {
        // The game is closing, FMOD may be gone already.
        m_pacing = false;
        if (m_pacer.joinable()) m_pacer.detach();
    }

    bool start(FMOD::System* system) {
        stop();
        clear();
        m_calls = 0;
        m_problem.clear();
        if (!system) return failed("no sound system", FMOD_OK);

        if (system->getSoftwareFormat(&m_rate, nullptr, nullptr) != FMOD_OK || m_rate <= 0) m_rate = sampleRate;

        FMOD_DSP_DESCRIPTION description = {};
        description.pluginsdkversion = FMOD_PLUGIN_SDK_VERSION;
        constexpr char name[] = "l1upBot capture";
        std::copy(std::begin(name), std::end(name), description.name);
        description.version = 1;
        description.numinputbuffers = 1;
        description.numoutputbuffers = 1;
        description.read = &AudioCapture::read;

        FMOD::ChannelGroup* master = nullptr;
        FMOD_RESULT result = system->getMasterChannelGroup(&master);
        if (result != FMOD_OK || !master) return failed("getMasterChannelGroup", result);

        result = system->createDSP(&description, &m_dsp);
        if (result != FMOD_OK || !m_dsp) return failed("createDSP", result);

        s_current = this;
        // The head is the last thing the sound goes through.
        result = master->addDSP(FMOD_CHANNELCONTROL_DSP_HEAD, m_dsp);
        if (result != FMOD_OK) {
            stop();
            return failed("addDSP", result);
        }

        m_dsp->setActive(true);
        m_dsp->setBypass(false);
        m_master = master;
        return true;
    }

    // Windows only: from here on FMOD makes sound when mix() asks for it and never by
    // itself, so the level can run at any speed and the sound still fits. Nothing is
    // heard meanwhile.
    bool takeOver(FMOD::System* system) {
        giveBack();
        unsigned int length = 0;
        if (!system || system->getOutput(&m_output) != FMOD_OK || system->getDSPBufferSize(&length, nullptr) != FMOD_OK || length == 0) return false;
        if (system->getSoftwareFormat(&m_rate, nullptr, nullptr) != FMOD_OK || m_rate <= 0) m_rate = sampleRate;
        if (system->setOutput(FMOD_OUTPUTTYPE_NOSOUND_NRT) != FMOD_OK) return false;

        m_system = system;
        m_blockLength = length;
        m_credit = maxCredit;
        m_lastMix = {};
        return true;
    }

    void giveBack() {
        if (!m_system) return;
        if (m_system->setOutput(m_output) != FMOD_OK) m_system->setOutput(FMOD_OUTPUTTYPE_AUTODETECT);
        m_system = nullptr;
    }

    bool tookOver() const { return m_system != nullptr; }
    bool mixing() const { return m_mixing; }
    double blockSeconds() const { return static_cast<double>(m_blockLength) / m_rate; }

    // Makes the next bit of sound. It's only recorded with `keep`.
    void mix(bool keep) {
        // Music is read from its file on another thread, which has to keep up.
        constexpr double maxSpeed = 8.0;
        double length = blockSeconds();
        for (;;) {
            auto now = std::chrono::steady_clock::now();
            m_credit = std::min(maxCredit, m_credit + std::chrono::duration<double>(now - m_lastMix).count() * maxSpeed);
            m_lastMix = now;
            if (m_credit >= length) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        m_credit -= length;

        int before = m_calls;
        m_keep = keep;
        m_mixing = true;
        m_system->update();
        m_mixing = false;
        m_keep = true;

        // Everything is paused. It still takes its time in the video.
        if (keep && m_dsp && m_calls == before) {
            std::lock_guard guard(m_lock);
            m_blocks.emplace_back(static_cast<size_t>(m_blockLength) * 2);
            m_moments += m_blockLength;
        }
    }

    // What was recorded stays until it's taken.
    void stop() {
        m_pacing = false;
        m_paceSignal.notify_all();
        if (m_pacer.joinable()) m_pacer.join();

        if (m_master && m_dsp) m_master->removeDSP(m_dsp);
        if (m_dsp) m_dsp->release();
        m_dsp = nullptr;
        m_master = nullptr;
        s_current = nullptr;
    }

    // Why it couldn't start, empty if it could.
    std::string const& problem() const { return m_problem; }
    // How often FMOD handed over sound since the start, and the loudest it got.
    int calls() const { return m_calls; }
    int peak() const { return m_peak; }

    // Forgets everything so far: the recording starts now.
    void clear() {
        std::lock_guard guard(m_lock);
        m_blocks.clear();
        m_peak = 0;
        m_moments = 0;
        m_allowed = -1;
    }

    // How much is recorded.
    double seconds() const { return static_cast<double>(m_moments) / m_rate; }

    // Lets the recording get this long. All sound waits there until it's allowed
    // more, so it can't run away from a level that lags. Paused, FMOD mixes nothing
    // and goes on later right where it was: the recording has no gap.
    void pace(double seconds) {
        if (!m_master) return;

        m_allowed = static_cast<int64_t>(seconds * m_rate);
        m_paceSignal.notify_all();
        if (m_pacer.joinable()) return;

        m_pacing = true;
        m_pacer = std::thread([this, master = m_master] {
            geode::utils::thread::setName("l1upBot Audio Pace");
            bool paused = false;
            std::mutex mutex;
            std::unique_lock guard(mutex);

            // Its own thread, because the game's is the one that's late.
            while (m_pacing) {
                int64_t allowed = m_allowed;
                bool wait = allowed >= 0 && m_moments >= allowed;
                if (wait != paused) {
                    master->setPaused(wait);
                    paused = wait;
                }
                m_paceSignal.wait_for(guard, std::chrono::milliseconds(1));
            }

            if (paused) master->setPaused(false);
        });
    }

    // The recording as stereo at 44100 Hz, cut or filled up to `seconds`. Empty if
    // there is none.
    std::vector<int16_t> take(double seconds) {
        std::vector<std::vector<int16_t>> blocks;
        {
            std::lock_guard guard(m_lock);
            blocks.swap(m_blocks);
        }
        if (blocks.empty() || !(seconds > 0.0)) return {};

        std::vector<int16_t> all;
        size_t total = 0;
        for (auto const& block : blocks) total += block.size();
        all.reserve(total);
        for (auto& block : blocks) {
            all.insert(all.end(), block.begin(), block.end());
            block = {};
        }

        if (m_rate != sampleRate) all = resampled(all, m_rate);
        all.resize(static_cast<size_t>(std::llround(seconds * sampleRate)) * 2, 0);
        return all;
    }

    static std::vector<float> toFloat(std::vector<int16_t> const& samples) {
        std::vector<float> out(samples.size());
        std::transform(samples.begin(), samples.end(), out.begin(), [](int16_t s) { return s / 32768.f; });
        return out;
    }

    static std::vector<uint8_t> toWav(std::vector<int16_t> const& samples) {
        uint32_t bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
        std::vector<uint8_t> out;
        out.reserve(44 + bytes);

        auto text = [&](char const* str) { out.insert(out.end(), str, str + 4); };
        auto number = [&](uint32_t value, int size) {
            for (int i = 0; i < size; i++) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
        };

        text("RIFF"); number(36 + bytes, 4); text("WAVE");
        text("fmt "); number(16, 4);
        number(1, 2);                  // plain samples
        number(2, 2);                  // stereo
        number(sampleRate, 4);
        number(sampleRate * 4, 4);     // bytes per second
        number(4, 2);                  // bytes per moment
        number(16, 2);                 // bits per sample
        text("data"); number(bytes, 4);

        auto const* data = reinterpret_cast<uint8_t const*>(samples.data());
        out.insert(out.end(), data, data + bytes);
        return out;
    }

private:

    bool failed(char const* what, FMOD_RESULT result) {
        m_problem = fmt::format("{}, error {}", what, static_cast<int>(result));
        return false;
    }

    static std::vector<int16_t> resampled(std::vector<int16_t> const& in, int rate) {
        size_t moments = in.size() / 2;
        if (moments < 2) return in;

        size_t count = static_cast<size_t>(static_cast<double>(moments) * sampleRate / rate);
        std::vector<int16_t> out(count * 2);

        for (size_t i = 0; i < count; i++) {
            double at = static_cast<double>(i) * rate / sampleRate;
            size_t first = std::min(static_cast<size_t>(at), moments - 2);
            double part = std::min(at - static_cast<double>(first), 1.0);

            for (size_t c = 0; c < 2; c++) {
                double a = in[first * 2 + c], b = in[(first + 1) * 2 + c];
                out[i * 2 + c] = static_cast<int16_t>(std::lround(a + (b - a) * part));
            }
        }
        return out;
    }

    // Runs on FMOD's own thread for every bit of sound it mixes.
    static FMOD_RESULT F_CALL read(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int inChannels, int* outChannels) {
        if (outChannels) *outChannels = inChannels;
        std::memcpy(out, in, sizeof(float) * length * inChannels);

        AudioCapture* self = s_current;
        if (!self || inChannels < 1) return FMOD_OK;

        auto sample = [](float value) {
            return static_cast<int16_t>(std::lround(std::clamp(value, -1.f, 1.f) * 32767.f));
        };

        self->m_calls++;
        if (!self->m_keep) return FMOD_OK;
        int peak = 0;

        std::vector<int16_t> block(static_cast<size_t>(length) * 2);
        for (unsigned int i = 0; i < length; i++) {
            float const* moment = in + static_cast<size_t>(i) * inChannels;
            float left = moment[0];
            float right = inChannels > 1 ? moment[1] : left;
            block[i * 2] = sample(left);
            block[i * 2 + 1] = sample(right);
            peak = std::max({ peak, std::abs(static_cast<int>(block[i * 2])), std::abs(static_cast<int>(block[i * 2 + 1])) });
        }

        std::lock_guard guard(self->m_lock);
        if (peak > self->m_peak) self->m_peak = peak;
        self->m_blocks.push_back(std::move(block));
        self->m_moments += length;
        return FMOD_OK;
    }

    static inline std::atomic<AudioCapture*> s_current = nullptr;

    std::mutex m_lock;
    std::vector<std::vector<int16_t>> m_blocks;
    FMOD::DSP* m_dsp = nullptr;
    FMOD::ChannelGroup* m_master = nullptr;
    int m_rate = sampleRate;
    std::string m_problem;
    std::atomic<int> m_calls = 0;
    std::atomic<int> m_peak = 0;

    static constexpr double maxCredit = 0.1;
    FMOD::System* m_system = nullptr;     // only while it's taken over
    FMOD_OUTPUTTYPE m_output = FMOD_OUTPUTTYPE_AUTODETECT;
    unsigned int m_blockLength = 0;
    bool m_mixing = false;
    std::atomic<bool> m_keep = true;
    double m_credit = 0.0;                // seconds of sound that may be made right away
    std::chrono::steady_clock::time_point m_lastMix = {};

    std::thread m_pacer;
    std::condition_variable m_paceSignal;
    std::atomic<bool> m_pacing = false;
    std::atomic<int64_t> m_moments = 0;   // recorded
    std::atomic<int64_t> m_allowed = -1;  // -1: no limit
};
