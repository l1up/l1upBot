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
// Keep the version in step with mod.json.
const std::string l1upBotName = "l1upBot";
const std::string l1upBotVersion = "v2.1.0";

inline bool isOwnBot(std::string const& name) {
	return name == "xdBot" || name == l1upBotName;
}

namespace gdr {

	using namespace nlohmann;

	struct Bot {
		std::string name;
		std::string version;

		inline Bot(std::string const& name, std::string const& version)
			: name(name), version(version) {}
	};

	struct Level {
		uint32_t id;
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
		uint32_t frame;
		int button;
		bool player2;
		bool down;

		inline virtual void parseExtension(json::object_t obj) {}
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

		float duration;
		float gameVersion;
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

		virtual void parseExtension(json::object_t obj) {}
		virtual json::object_t saveExtension() const {
			return {};
		}

		Replay(std::string const& botName, std::string const& botVersion)
			: botInfo(botName, botVersion) {}

		static Self importData(std::vector<uint8_t> const& data, bool importInputs = true) {
			Self replay;
			json replayJson;

			replayJson = json::from_msgpack(data, true, false);
			if (replayJson.is_discarded()) {
				replayJson = json::parse(data, nullptr, false);
				if (replayJson.is_discarded()) return replay;
			}

			// try {
			// 	replayJson = json::from_msgpack(data);
			// } catch(std::exception& e) {
			// 	replayJson = json::parse(data);
			// }

			if (!replayJson["gameVersion"].is_null()) replay.gameVersion = replayJson["gameVersion"];
			if (!replayJson["description"].is_null()) replay.description = replayJson["description"];
			if (!replayJson["version"].is_null()) replay.version = replayJson["version"];
			if (!replayJson["duration"].is_null()) replay.duration = replayJson["duration"];
			if (!replayJson["author"].is_null()) replay.author = replayJson["author"];
			if (!replayJson["seed"].is_null()) replay.seed = replayJson["seed"];
			if (!replayJson["coins"].is_null()) replay.coins = replayJson["coins"];
			if (!replayJson["ldm"].is_null()) replay.ldm = replayJson["ldm"];

			if (!replayJson["bot"]["name"].is_null()) replay.botInfo.name = replayJson["bot"]["name"];
			if (!replayJson["bot"]["version"].is_null()) replay.botInfo.version = replayJson["bot"]["version"];
			if (!replayJson["level"]["id"].is_null()) replay.levelInfo.id = replayJson["level"]["id"];
			if (!replayJson["level"]["name"].is_null()) replay.levelInfo.name = replayJson["level"]["name"];

			std::string ver = replay.botInfo.version;
			
			if (replayJson.contains("framerate"))
				replay.framerate = replayJson["framerate"];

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

			replay.parseExtension(replayJson.get<json::object_t>());

			if (!importInputs)
				return replay;

			for (json const& inputJson : replayJson["inputs"]) {
				InputType input;

				if (!inputJson.contains("frame")) continue;
				if (inputJson["frame"].is_null()) continue;

				input.frame = inputJson["frame"].get<int>() + offset;
				input.button = inputJson["btn"];
				input.player2 = inputJson["2p"];
				input.down = inputJson["down"];
				input.parseExtension(inputJson.get<json::object_t>());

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

			if (!replayJson.contains("frameFixes")) return replay;

			for (json const& frameFixJson : replayJson["frameFixes"]) {
				FrameFix frameFix;

				if (!frameFixJson.contains("frame")) continue;
				if (frameFixJson["frame"].is_null()) continue;

				frameFix.frame = frameFixJson["frame"].get<int>() + offset;

				if (frameFixJson.contains("player1")) {

					frameFix.p1.pos = dataFromString(frameFixJson["player1"]);
					frameFix.p1.rotate = false;
					
					frameFix.p2.pos = dataFromString(frameFixJson["player2"]);
					frameFix.p2.rotate = false;

				}
				else if (frameFixJson.contains("player1X")) {

					frameFix.p1.pos = ccp(frameFixJson["player1X"], frameFixJson["player1Y"]);
					frameFix.p1.rotate = false;
					
					frameFix.p2.pos = ccp(frameFixJson["player2X"], frameFixJson["player2Y"]);
					frameFix.p2.rotate = false;

				} else if (frameFixJson.contains("p1")) {
					if (!isOwnBot(replay.botInfo.name)) rotation = false;

					if (frameFixJson["p1"].contains("x"))
						frameFix.p1.pos.x = frameFixJson["p1"]["x"];

					if (frameFixJson["p1"].contains("y"))
						frameFix.p1.pos.y = frameFixJson["p1"]["y"];

					if (frameFixJson["p1"].contains("r") && rotation)
						frameFix.p1.rotation = frameFixJson["p1"]["r"];

					if (frameFixJson["p1"].contains("vy")) {
						frameFix.p1.hasVel = true;
						frameFix.p1.yVel = frameFixJson["p1"]["vy"].get<double>();
						if (frameFixJson["p1"].contains("vx")) frameFix.p1.xVel = frameFixJson["p1"]["vx"].get<double>();
					}

					if (frameFixJson.contains("p2")) {
						if (frameFixJson["p2"].contains("x"))
							frameFix.p2.pos.x = frameFixJson["p2"]["x"];

						if (frameFixJson["p2"].contains("y"))
							frameFix.p2.pos.y = frameFixJson["p2"]["y"];

						if (frameFixJson["p2"].contains("r") && rotation)
							frameFix.p2.rotation = frameFixJson["p2"]["r"];

						if (frameFixJson["p2"].contains("vy")) {
							frameFix.p2.hasVel = true;
							frameFix.p2.yVel = frameFixJson["p2"]["vy"].get<double>();
							if (frameFixJson["p2"].contains("vx")) frameFix.p2.xVel = frameFixJson["p2"]["vx"].get<double>();
						}
					}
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

			for (InputType const& input : inputs) {
				json inputJson = input.saveExtension();
				inputJson["frame"] = input.frame;
				inputJson["btn"] = input.button;
				inputJson["2p"] = input.player2;
				inputJson["down"] = input.down;

				replayJson["inputs"].push_back(inputJson);
			}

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

				replayJson["frameFixes"].push_back(frameFixJson);
			}

			if (exportJson) {
				std::string replayString = replayJson.dump();
				return std::vector<uint8_t>(replayString.begin(), replayString.end());
			}
			else {
				return json::to_msgpack(replayJson);
			}
		}
	};

}