#pragma once

#include "includes.hpp"
#include "gdr/gdr.hpp"
#include "utils/utils.hpp"
#include "practice_fixes/player_data.hpp"

#include <algorithm>

using namespace geode::prelude;

enum state {
    none,
    recording,
    playing
};

struct input : gdr::Input {
    input() = default;

    input(int frame, int button, bool player2, bool down)
        : Input(frame, button, player2, down) {}

    bool operator==(const input& other) const {
        return frame == other.frame &&
               player2 == other.player2 &&
               button == other.button &&
               down == other.down;
    }
};

struct Macro : gdr::Replay<Macro, input> {

    Macro() : Replay(l1upBotName.c_str(), l1upBotVersion.c_str()) {}

public:

    // Record Deaths: macro frames where the player died on purpose. Saved as
    // "deaths" in the file; bots that don't know it just ignore it.
    std::vector<int> deaths;

    // Timing 2: frames are GD's physics step counter and inputs are applied at
    // the start of their step, both when recording and playing. Older macros
    // (timing 1) use the level-time based frames and keep playing that way.
    bool progressFrames = false;

    // The random seed the macro was recorded with (Seed setting at that time).
    // Playback uses it, so a different Seed setting can't desync the macro.
    bool seeded = false;
    unsigned long long seedValue = 0;

    // How far into a tick the recording's first step was (0 from the level start,
    // more from a start position). Playback lines the player up with it.
    double startPhase = 0.0;

    // What the game makes of a jump button that is held down. The game can stop
    // counting it while it's still down (an S block ending a dash, an orb that
    // claims the touch), and a click can be used up. An entry is the state at the
    // start of that frame's step, saved when it changes; a press starts as fresh
    // and counting. Saved as "l1upHolds", which other bots ignore.
    struct HoldState {
        int frame;
        bool player2;  // same meaning as in the inputs
        bool counts;   // the game still takes the button as held
        bool fresh;    // the click can still set off an orb
    };
    std::vector<HoldState> holdStates;
    bool hasHoldStates = false; // recorded with them, even if there are none

    // The state of a hold that was pressed at frame `pressed`, at frame `frame`.
    HoldState holdStateAt(int frame, int pressed, bool player2, bool anyPlayer) const {
        HoldState state { pressed, player2, true, true };
        auto it = std::upper_bound(holdStates.begin(), holdStates.end(), frame,
            [](int f, HoldState const& s) { return f < s.frame; });

        while (it != holdStates.begin()) {
            --it;
            if (it->frame <= pressed) break;
            if (anyPlayer || it->player2 == player2) return *it;
        }
        return state;
    }

    void parseExtension(nlohmann::json::object_t const& obj) override {
        deaths.clear();
        progressFrames = false;
        seeded = false;
        seedValue = 0;
        startPhase = 0.0;
        holdStates.clear();
        hasHoldStates = false;
        if (auto h = obj.find("l1upHolds"); h != obj.end() && h->second.is_array()) {
            hasHoldStates = true;
            for (auto const& value : h->second) {
                if (!value.is_number_integer()) continue;
                long long v = value.get<long long>();
                if (v < 0) continue;
                holdStates.push_back({ static_cast<int>(v / 8), (v & 4) != 0, (v & 1) != 0, (v & 2) != 0 });
            }
            std::stable_sort(holdStates.begin(), holdStates.end(),
                [](HoldState const& a, HoldState const& b) { return a.frame < b.frame; });
        }
        if (auto sp = obj.find("start_phase"); sp != obj.end() && sp->second.is_number())
            startPhase = std::clamp(sp->second.get<double>(), 0.0, 1.0);
        if (auto t = obj.find("timing"); t != obj.end() && t->second.is_number_integer())
            progressFrames = t->second.get<int>() >= 2;
        if (auto s = obj.find("seed_value"); s != obj.end() && s->second.is_number_unsigned()) {
            seeded = true;
            seedValue = s->second.get<unsigned long long>();
        }

        auto it = obj.find("deaths");
        if (it == obj.end() || !it->second.is_array()) return;

        for (auto const& value : it->second)
            if (value.is_number_integer()) deaths.push_back(value.get<int>());

        std::sort(deaths.begin(), deaths.end());
    }

    nlohmann::json::object_t saveExtension() const override {
        nlohmann::json::object_t obj;
        if (!deaths.empty()) obj["deaths"] = deaths;
        if (progressFrames) obj["timing"] = 2;
        if (seeded) obj["seed_value"] = seedValue;
        if (startPhase > 0.0) obj["start_phase"] = startPhase;
        if (hasHoldStates) {
            // One number each: the frame, and three bits.
            std::vector<long long> values;
            values.reserve(holdStates.size());
            for (auto const& s : holdStates)
                values.push_back(static_cast<long long>(s.frame) * 8 + (s.player2 ? 4 : 0) + (s.fresh ? 2 : 0) + (s.counts ? 1 : 0));
            obj["l1upHolds"] = values;
        }
        return obj;
    }

    // The position inside the recorded deaths.
    static void resetDeathState();
    bool xdBotMacro = true;

    static void recordAction(int frame, int button, bool player2, bool hold);

    static void recordFrameFix(int frame, PlayerObject* p1, PlayerObject* p2);

    static int save(std::string author, std::string desc, std::string path, bool json = false, bool overwrite = false);

    static void autoSave(GJGameLevel* level, int number, bool overwrite = false);

    static void tryAutosave(GJGameLevel* level, CheckpointObject* cp);

    static void updateInfo(PlayLayer* pl);

    // Switches the bot's TPS to the loaded macro's.
    static void matchTPS();
    // After recording or playing was switched on or off.
    static void updateTPS();

    // `path` with the extension, and " (1)", " (2)"... before it if it's taken.
    static std::string freePath(std::string const& path, std::string const& extension);

    // Reads a macro of any kind (.gdr, .gdr.json, .xd). False if the file can't be
    // read or has no inputs in it; `macro` is left alone then.
    static bool readFile(std::filesystem::path const& path, Macro& macro);

    static Macro XDtoGDR(std::string const& text);

    static void resetVariables();

    static void resetState(bool cp = false);

    static void togglePlaying();

    static bool startContinue();
    static void finishContinue(PlayLayer* pl);
    static void endContinue();

    static void toggleRecording();

    static bool flipControls();

    // An input's `player2` is what the game's own click function gets, and there
    // true means player 1. One-player levels ignore it (false in the macro).
    static bool playerFlag(bool player1, bool twoPlayers) {
        return twoPlayers && player1;
    }

    // What to give the game's click function for a macro's flag, and back.
    static bool liveFlag(bool flag) {
        return Macro::flipControls() ? !flag : flag;
    }

    // Only for showing inputs: is this macro for a two-player level, and whose
    // input is it.
    static bool usesTwoPlayers(std::vector<input> const& inputs);
    static bool isPlayerTwo(input const& in, bool twoPlayers) {
        return twoPlayers ? !in.player2 : in.player2;
    }

};

struct button {
    int button;
    bool player2;
    bool down;
};

struct CheckpointData {
    int frame;
    PlayerData p1;
    PlayerData p2;
    uintptr_t seed;
    int previousFrame;
};
