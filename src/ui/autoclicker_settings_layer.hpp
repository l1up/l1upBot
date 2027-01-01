#pragma once

#include "popup.hpp"

class AutoclickerLayer : public BotPopup {

public:

	STATIC_CREATE(AutoclickerLayer, 250, 240)

	void open(CCObject*) {
		create()->show();
	}

private:

	// One of the four numbers.
	struct Value {
		const char* title;
		const char* key;
		int Global::* member;
		TextInput* input = nullptr;
		CCLabelBMFont* titleLabel = nullptr;
		CCLabelBMFont* seconds = nullptr;
	};

	Value values[2][2] = {
		{ { "Hold For", "autoclicker_hold_for", &Global::holdFor }, { "Release For", "autoclicker_release_for", &Global::releaseFor } },
		{ { "Hold For", "autoclicker_hold_for2", &Global::holdFor2 }, { "Release For", "autoclicker_release_for2", &Global::releaseFor2 } }
	};
	CCMenuItemToggler* toggles[2] = {};

	static bool enabled(int player) {
		auto& g = Global::get();
		return player == 0 ? g.autoclickerP1 : g.autoclickerP2;
	}

	bool setup() {
		setTitle("Autoclicker");
		m_title->setScale(0.625f);
		m_title->setPositionY(224);

		for (int player = 0; player < 2; player++) {
			float top = player == 0 ? 195 : 115;
			ui::label(m_mainLayer, fmt::format("Player {}", player + 1), {m_size.width / 2, top}, 0.46f, 255, "goldFont.fnt");

			for (int i = 0; i < 2; i++) {
				Value& value = values[player][i];
				float x = i == 0 ? 72 : m_size.width - 72;

				value.titleLabel = ui::label(m_mainLayer, value.title, {x, top - 20}, 0.37f);
				value.seconds = ui::label(m_mainLayer, "", {x, top - 66}, 0.4f, 86, "chatFont.fnt");
				value.input = numberInput(m_mainLayer, {x, top - 45}, 50, 1.f, std::to_string(Mod::get()->getSavedValue<int64_t>(value.key)),
					"0123456789", 4, [this] { onTextChanged(); }, "Frames", "chatFont.fnt");
			}

			toggles[player] = ui::toggle(m_buttonMenu, {162, top}, 0.5f, this, menu_selector(AutoclickerLayer::onToggle), enabled(player));
		}

		ui::textButton(m_buttonMenu, "Ok", {m_size.width / 2, 24}, 0.7f, this, menu_selector(AutoclickerLayer::onClose));

		onTextChanged();
		updateInputs();

		return true;
	}

	void onTextChanged() {
		auto& g = Global::get();

		for (auto& player : values)
			for (Value& value : player) {
				int frames = geode::utils::numFromString<int>(value.input->getString()).unwrapOr(0);
				g.*(value.member) = frames;
				g.mod->setSavedValue(value.key, frames);
				value.seconds->setString(fmt::format("{:.3f}s", frames / Global::getTPS()).c_str());
			}
	}

	void onToggle(CCObject*) {
		Loader::get()->queueInMainThread([self = Ref(this)] {
			auto& g = Global::get();
			g.autoclickerP1 = self->toggles[0]->isToggled();
			g.autoclickerP2 = self->toggles[1]->isToggled();
			g.mod->setSavedValue("autoclicker_p1", g.autoclickerP1);
			g.mod->setSavedValue("autoclicker_p2", g.autoclickerP2);
			self->updateInputs();
		});
	}

	void updateInputs() {
		for (int player = 0; player < 2; player++) {
			bool on = enabled(player);

			for (Value& value : values[player]) {
				value.titleLabel->setOpacity(on ? 255 : 100);
				value.seconds->setOpacity(on ? 86 : 23);
				value.input->getBGSprite()->setOpacity(on ? 90 : 30);
				Utils::setInputActive(value.input, on);
			}
		}
	}

};
