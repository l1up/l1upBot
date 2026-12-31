#pragma once

#include <iostream>
#include <vector>
#include <optional>

#include "json.hpp"
#include "fixcodec.hpp"

#include <Geode/utils/VersionInfo.hpp>

geode::prelude::VersionInfo getVersion(std::vector<std::string> nums);

cocos2d::CCPoint dataFromString(std::string dataString);

std::vector<std::string> splitByChar(std::string str, char splitChar);

// Macros made by this bot are written as l1upBot. They use the same format as
// xdBot's, and macros saved earlier still say "xdBot", so both names count as
// this bot's own format everywhere a macro is read.
// The version is a placeholder: a recording gets the mod's own (Macro::updateInfo).
const std::string l1upBotName = "l1upBot";
const std::string l1upBotVersion = "v2.1.0";

inline bool isOwnBot(std::string const& name) {
	return name == "xdBot" || name == l1upBotName;
}

namespace gdr {

	using namespace nlohmann;

	// A macro file can come from anywhere, and the json library throws when a value
	// isn't of the type it's asked for. These leave `to` alone instead.
	inline json const* field(json const& from, char const* key) {
		if (!from.is_object()) return nullptr;
		auto it = from.find(key);
		return it == from.end() || it->is_null() ? nullptr : &*it;
	}

	template <typename V>
	bool read(json const& from, char const* key, V& to) {
		json const* value = field(from, key);
		if (!value) return false;

		if constexpr (std::is_same_v<V, std::string>) {
			if (!value->is_string()) return false;
			to = value->template get_ref<std::string const&>();
		}
		else if constexpr (std::is_same_v<V, bool>) {
			if (value->is_boolean()) to = value->template get<bool>();
			else if (value->is_number()) to = value->template get<double>() != 0.0;
			else return false;
		}
		else {
			if (!value->is_number()) return false;
			to = value->template get<V>();
		}
		return true;
	}

	struct Bot {
		std::string name;
		std::string version;

		inline Bot(std::string const& name, std::string const& version)
			: name(name), version(version) {}
	};

	struct Level {
		uint32_t id = 0;
		std::string name;

		Level() = default;

		inline Level(std::string const& name, uint32_t id = 0)
			: name(name), id(id) {}
	};

	struct FrameData {
		cocos2d::CCPoint pos = { 0.f, 0.f };
		float rotation = 0.f;
		bool rotate = true;
		// Velocity at that moment (newer macros only), so a fix restores
		// where the player is going, not just where it is.
		bool hasVel = false;
		double yVel = 0.0;
		double xVel = 0.0;
	};

	struct FrameFix {
		int frame;
		FrameData p1;
		FrameData p2;
	};

	class Input {
	protected:
		Input() = default;
		template <typename, typename>
		friend class Replay;
	public:
		uint32_t frame = 0;
		int button = 1;
		bool player2 = false;
		bool down = false;

		inline virtual void parseExtension(json::object_t const& obj) {}
		inline virtual json::object_t saveExtension() const {
			return {};
		}

		inline Input(int frame, int button, bool player2, bool down)
			: frame(frame), button(button), player2(player2), down(down) {}


		inline static Input hold(int frame, int button, bool player2 = false) {
			return Input(frame, button, player2, true);
		}

		inline static Input release(int frame, int button, bool player2 = false) {
			return Input(frame, button, player2, false);
		}

		inline bool operator<(Input const& other) const {
			return frame < other.frame;
		}
	};

	template <typename S = void, typename T = Input>
	class Replay {
		Replay() = default;
	public:
		using InputType = T;
		using Self = std::conditional_t<std::is_same_v<S, void>, Replay<S, T>, S>;

		std::string author;
		std::string description;

		float duration = 0.f;
		float gameVersion = 0.f;
		float version = 1.0;

		float framerate = 240.f;

		// Save frame fixes in the compact binary block ("l1upFixes") instead of one
		// msgpack map per fix. The inputs stay in the standard GDR layout either way.
		bool compactFixes = true;

		int seed = 0;
		int coins = 0;

		bool ldm = false;

		Bot botInfo;
		Level levelInfo;

		std::vector<InputType> inputs;
		std::vector<FrameFix> frameFixes;

		uint32_t frameForTime(double time)
		{
			return static_cast<uint32_t>(time * (double)framerate);
		}

		virtual void parseExtension(json::object_t const& obj) {}
		virtual json::object_t saveExtension() const {
			return {};
		}

		Replay(std::string const& botName, std::string const& botVersion)
			: botInfo(botName, botVersion) {}

		// Nothing in `inputs` afterwards: the file wasn't a macro.
		static Self importData(std::vector<uint8_t> const& data, bool importInputs = true) {
			Self replay;
			json replayJson;

			replayJson = json::from_msgpack(data, true, false);
			if (replayJson.is_discarded()) {
				replayJson = json::parse(data, nullptr, false);
			}
			if (!replayJson.is_object()) return replay;

			read(replayJson, "gameVersion", replay.gameVersion);
			read(replayJson, "description", replay.description);
			read(replayJson, "version", replay.version);
			read(replayJson, "duration", replay.duration);
			read(replayJson, "author", replay.author);
			read(replayJson, "seed", replay.seed);
			read(replayJson, "coins", replay.coins);
			read(replayJson, "ldm", replay.ldm);

			if (json const* bot = field(replayJson, "bot")) {
				read(*bot, "name", replay.botInfo.name);
				read(*bot, "version", replay.botInfo.version);
			}
			if (json const* level = field(replayJson, "level")) {
				read(*level, "id", replay.levelInfo.id);
				read(*level, "name", replay.levelInfo.name);
			}

			std::string ver = replay.botInfo.version;

			read(replayJson, "framerate", replay.framerate);
			if (!(replay.framerate > 0.f)) replay.framerate = 240.f;

			bool rotation = ver.find("beta.") == std::string::npos && ver.find("alpha.") == std::string::npos;
			if (isOwnBot(replay.botInfo.name) && ver == "v2.0.0") rotation = true;

			// Only macros xdBot itself wrote before 2.3.6 count frames one early.
			// l1upBot's never did, whatever version number they carry, so they
			// must not be shifted.
			int offset = replay.botInfo.name == "xdBot" ? 1 : 0;

			if (offset == 1) {
				if (!ver.empty() && ver.front() == 'v') ver = ver.substr(1);

				std::vector<std::string> splitVer = splitByChar(ver, '.');

				if (splitVer.size() <= 3) {
					std::vector<std::string> realVer = {"2", "3", "6"};

					geode::prelude::VersionInfo macroVer = getVersion(splitVer);
					geode::prelude::VersionInfo checkVer = getVersion(realVer);

					if (macroVer >= checkVer) offset = false;
				}
			}

			replay.parseExtension(replayJson.get_ref<json::object_t const&>());

			if (!importInputs)
				return replay;

			json const* list = field(replayJson, "inputs");
			if (!list || !list->is_array()) return replay;

			replay.inputs.reserve(list->size());

			for (json const& inputJson : *list) {
				InputType input;

				int frame = 0;
				if (!read(inputJson, "frame", frame)) continue;

				input.frame = std::max(0, frame + offset);
				read(inputJson, "btn", input.button);
				read(inputJson, "2p", input.player2);
				read(inputJson, "down", input.down);
				input.parseExtension(inputJson.get_ref<json::object_t const&>());

				replay.inputs.push_back(input);
			}

			// Compact fixes (newer files). Anything that can't be read falls back
			// to the plain "frameFixes" list if the file has one too.
			if (replayJson.contains("l1upFixes") && replayJson["l1upFixes"].is_binary()) {
				auto const& block = replayJson["l1upFixes"].get_binary();
				std::vector<fixcodec::Row> rows;

				if (fixcodec::decode(block.data(), block.size(), rows)) {
					replay.frameFixes.reserve(rows.size());

					for (auto const& row : rows) {
						FrameFix frameFix;
						frameFix.frame = row.frame + offset;

						auto fill = [](FrameData& to, fixcodec::Player const& from) {
							to.pos = ccp(from.x, from.y);
							to.rotation = from.rot;
							to.hasVel = from.hasVel;
							to.yVel = from.yVel;
							to.xVel = from.xVel;
						};

						fill(frameFix.p1, row.p1);
						if (row.hasP2) fill(frameFix.p2, row.p2);

						replay.frameFixes.push_back(frameFix);
					}

					return replay;
				}
			}

			json const* fixes = field(replayJson, "frameFixes");
			if (!fixes || !fixes->is_array()) return replay;

			replay.frameFixes.reserve(fixes->size());

			for (json const& frameFixJson : *fixes) {
				FrameFix frameFix;

				int frame = 0;
				if (!read(frameFixJson, "frame", frame)) continue;

				frameFix.frame = frame + offset;

				if (frameFixJson.contains("player1")) {
					std::string p1, p2;
					read(frameFixJson, "player1", p1);
					read(frameFixJson, "player2", p2);

					frameFix.p1.pos = dataFromString(p1);
					frameFix.p1.rotate = false;

					frameFix.p2.pos = dataFromString(p2);
					frameFix.p2.rotate = false;

				}
				else if (frameFixJson.contains("player1X")) {

					read(frameFixJson, "player1X", frameFix.p1.pos.x);
					read(frameFixJson, "player1Y", frameFix.p1.pos.y);
					frameFix.p1.rotate = false;

					read(frameFixJson, "player2X", frameFix.p2.pos.x);
					read(frameFixJson, "player2Y", frameFix.p2.pos.y);
					frameFix.p2.rotate = false;

				} else if (frameFixJson.contains("p1")) {
					if (!isOwnBot(replay.botInfo.name)) rotation = false;

					auto readPlayer = [&](char const* key, FrameData& to) {
						json const* from = field(frameFixJson, key);
						if (!from) return;

						read(*from, "x", to.pos.x);
						read(*from, "y", to.pos.y);
						if (rotation) read(*from, "r", to.rotation);

						to.hasVel = read(*from, "vy", to.yVel);
						if (to.hasVel) read(*from, "vx", to.xVel);
					};

					readPlayer("p1", frameFix.p1);
					readPlayer("p2", frameFix.p2);
				} else continue;

				replay.frameFixes.push_back(frameFix);
			}

			return replay;
		}

		// The fixes as the plain list would store them: a fix with nothing in it is
		// left out, and the second player is only kept when it has a position.
		std::vector<fixcodec::Row> fixRows() const {
			std::vector<fixcodec::Row> rows;
			rows.reserve(frameFixes.size());

			auto empty = [](FrameData const& d) {
				return d.pos.x == 0.f && d.pos.y == 0.f && d.rotation == 0.f && !d.hasVel;
			};

			auto take = [](fixcodec::Player& to, FrameData const& from) {
				to.x = from.pos.x;
				to.y = from.pos.y;
				to.rot = from.rotation;
				to.hasVel = from.hasVel;
				to.yVel = from.hasVel ? from.yVel : 0.0;
				to.xVel = from.hasVel ? from.xVel : 0.0;
			};

			for (FrameFix const& fix : frameFixes) {
				if (empty(fix.p1) && empty(fix.p2)) continue;

				fixcodec::Row row;
				row.frame = fix.frame;
				take(row.p1, fix.p1);
				row.hasP2 = fix.p2.pos.y != 0.f;
				if (row.hasP2) take(row.p2, fix.p2);

				rows.push_back(row);
			}

			return rows;
		}

		static bool sameRows(std::vector<fixcodec::Row> const& a, std::vector<fixcodec::Row> const& b) {
			auto samePlayer = [](fixcodec::Player const& x, fixcodec::Player const& y) {
				return std::memcmp(&x.x, &y.x, sizeof(float)) == 0 && std::memcmp(&x.y, &y.y, sizeof(float)) == 0
					&& std::memcmp(&x.rot, &y.rot, sizeof(float)) == 0 && std::memcmp(&x.yVel, &y.yVel, sizeof(double)) == 0
					&& std::memcmp(&x.xVel, &y.xVel, sizeof(double)) == 0 && x.hasVel == y.hasVel;
			};

			if (a.size() != b.size()) return false;

			for (size_t i = 0; i < a.size(); i++) {
				if (a[i].frame != b[i].frame || a[i].hasP2 != b[i].hasP2) return false;
				if (!samePlayer(a[i].p1, b[i].p1)) return false;
				if (a[i].hasP2 && !samePlayer(a[i].p2, b[i].p2)) return false;
			}

			return true;
		}

		std::vector<uint8_t> exportData(bool exportJson = false) {
			json replayJson = saveExtension();
			replayJson["gameVersion"] = gameVersion;
			replayJson["description"] = description;
			replayJson["version"] = version;
			replayJson["duration"] = duration;
			replayJson["bot"]["name"] = botInfo.name;
			replayJson["bot"]["version"] = botInfo.version;
			replayJson["level"]["id"] = levelInfo.id;
			replayJson["level"]["name"] = levelInfo.name;
			replayJson["author"] = author;
			replayJson["seed"] = seed;
			replayJson["coins"] = coins;
			replayJson["ldm"] = ldm;
			replayJson["framerate"] = framerate;

			json::array_t inputList;
			inputList.reserve(inputs.size());

			for (InputType const& input : inputs) {
				json inputJson = input.saveExtension();
				inputJson["frame"] = input.frame;
				inputJson["btn"] = input.button;
				inputJson["2p"] = input.player2;
				inputJson["down"] = input.down;

				inputList.push_back(std::move(inputJson));
			}

			if (!inputList.empty()) replayJson["inputs"] = std::move(inputList);

			bool wroteCompact = false;

			if (!exportJson && compactFixes && !frameFixes.empty()) {
				std::vector<fixcodec::Row> rows = fixRows();
				std::vector<uint8_t> block = fixcodec::encode(rows);

				// Never trade the fixes for a smaller file: if what comes back isn't
				// exactly what went in, write the plain list instead.
				std::vector<fixcodec::Row> check;
				if (fixcodec::decode(block.data(), block.size(), check) && sameRows(rows, check)) {
					replayJson["l1upFixes"] = json::binary(std::move(block));
					wroteCompact = true;
				}
			}

			json::array_t fixList;

			for (FrameFix const& frameFix : frameFixes) {
				if (wroteCompact) break;

				json frameFixJson;

				json p1Json;
				json p2Json;

				if (frameFix.p1.pos.x != 0.f) p1Json["x"] = frameFix.p1.pos.x;
				if (frameFix.p1.pos.y != 0.f) p1Json["y"] = frameFix.p1.pos.y;
				if (frameFix.p1.rotation != 0.f) p1Json["r"] = frameFix.p1.rotation;
				if (frameFix.p1.hasVel) {
					p1Json["vy"] = frameFix.p1.yVel;
					if (frameFix.p1.xVel != 0.0) p1Json["vx"] = frameFix.p1.xVel;
				}

				if (frameFix.p2.pos.x != 0.f) p2Json["x"] = frameFix.p2.pos.x;
				if (frameFix.p2.pos.y != 0.f) p2Json["y"] = frameFix.p2.pos.y;
				if (frameFix.p2.rotation != 0.f) p2Json["r"] = frameFix.p2.rotation;
				if (frameFix.p2.hasVel) {
					p2Json["vy"] = frameFix.p2.yVel;
					if (frameFix.p2.xVel != 0.0) p2Json["vx"] = frameFix.p2.xVel;
				}

				if (p1Json.empty() && p2Json.empty()) continue;

				frameFixJson["frame"] = frameFix.frame;
				frameFixJson["p1"] = p1Json;

				if (frameFix.p2.pos.y != 0.f)
					frameFixJson["p2"] = p2Json;

				fixList.push_back(std::move(frameFixJson));
			}

			if (!fixList.empty()) replayJson["frameFixes"] = std::move(fixList);

			if (exportJson) {
				std::string replayString = replayJson.dump(-1, ' ', false, json::error_handler_t::replace);
				return std::vector<uint8_t>(replayString.begin(), replayString.end());
			}
			else {
				return json::to_msgpack(replayJson);
			}
		}
	};

}