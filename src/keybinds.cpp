
#include "includes.hpp"
#include "ui/record_layer.hpp"
#include "hacks/show_trajectory.hpp"
#include "hacks/frame_stepper.hpp"

#include <Geode/modify/CCKeyboardDispatcher.hpp>

#include <Geode/loader/SettingV3.hpp>

namespace {

  // GD's own player controls (they can't be read from the game): where a key is in
  // Global::heldButtons, or -1.
  int heldIndex(enumKeyCodes key) {
    switch (key) {
      case enumKeyCodes::KEY_Space:
      case enumKeyCodes::KEY_W: return 0;
      case enumKeyCodes::KEY_A: return 1;
      case enumKeyCodes::KEY_D: return 2;
      case enumKeyCodes::KEY_Up: return 3;
      case enumKeyCodes::KEY_Left: return 4;
      case enumKeyCodes::KEY_Right: return 5;
      default: return -1;
    }
  }

}

class $modify(CCKeyboardDispatcher) {
  bool dispatchKeyboardMSG(enumKeyCodes key, bool isKeyDown, bool isKeyRepeat, double timestamp) {
    // A text input whose screen closed while it was focused would keep eating
    // keys; let go of it before this key is handled.
    Global::releaseInputFocus(true);

    if (int index = heldIndex(key); index != -1 && !isKeyRepeat)
      Global::get().heldButtons[index] = isKeyDown;

    return CCKeyboardDispatcher::dispatchKeyboardMSG(key, isKeyDown, isKeyRepeat, timestamp);
  }
};

// l1upBot's keybinds are Geode v5 keybind settings (see mod.json). Each one is
// declared with "migrate-from" so binds made with the old Custom Keybinds mod
// carry over automatically.
static void onKeybind(std::string_view id, bool down) {

  auto& g = Global::get();

  // Letting go always counts, or the step would keep repeating.
  if (id == "step_frame" && !down) FrameStepper::release();

  if (!down || g.mod->getSettingValue<bool>("disable_keybinds"))
    return;

  if (LevelEditorLayer::get() && !PlayLayer::get()) {
    // The menu always opens. The rest is a setting, their keys may be taken there.
    if (id != "open_menu" && !g.mod->getSettingValue<bool>("editor_keybinds"))
      return;

    // Typing in one of the editor's text fields.
    if (g.focusedInput && g.focusedInput->isRunning())
      return;
  }

  if (g.state != state::recording && g.mod->getSettingValue<bool>("recording_only_keybinds"))
    return;

  if (id == "open_menu") {
    if (g.layer) {
      static_cast<RecordLayer*>(g.layer)->onClose(nullptr);
      return;
    }

    RecordLayer::openMenu();
  }

  if (id == "toggle_recording")
    Macro::toggleRecording();

  if (id == "toggle_playing")
    Macro::togglePlaying();

  if (id == "toggle_frame_stepper" && PlayLayer::get())
    FrameStepper::setActive(!FrameStepper::active());

  if (id == "step_frame")
    FrameStepper::press();

  auto* menu = static_cast<RecordLayer*>(g.layer);

  if (id == "show_trajectory") {
    g.showTrajectory = !g.showTrajectory;
    g.mod->setSavedValue("macro_show_trajectory", g.showTrajectory);

    if (menu && menu->trajectoryToggle) menu->trajectoryToggle->toggle(g.showTrajectory);
    if (!g.showTrajectory) ShowTrajectory::trajectoryOff();
  }

  if (id == "toggle_render" && PlayLayer::get()) {
    if (Renderer::toggle() && g.renderer.recording)
      Notification::create("Started Rendering", NotificationIcon::Info)->show();

    if (menu && menu->renderToggle) menu->renderToggle->toggle(g.renderer.recording);
  }
}

$execute {
  for (std::string id : { "open_menu", "toggle_recording", "toggle_playing", "toggle_render",
                         "show_trajectory", "toggle_frame_stepper", "step_frame" }) {
    listenForKeybindSettingPresses(id, [id](Keybind const&, bool down, bool repeat, double) {
      if (repeat) return;
      onKeybind(id, down);
    });
  }
}
