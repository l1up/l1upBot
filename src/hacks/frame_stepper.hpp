#pragma once

#include "../includes.hpp"

// Frame Stepper: holds the level still and lets it run one physics step at a
// time. physics.cpp owns the clock, so that is where steps are held and run;
// this decides, once per rendered frame, how many there should be.
class FrameStepper {

public:

    // Switched on (menu, key or button). It stays on through deaths and
    // restarts and goes off when the level is left.
    static bool active();
    // updateMenu: false when the menu's own checkbox was clicked, which changes
    // by itself.
    static void setActive(bool on, bool updateMenu = true);

    // Called once per rendered frame, before anything in the game updates.
    static void beginFrame();

    // True while the stepper controls the clock on this frame. ticks() is the
    // number of steps to run, usually 0.
    static bool holding();
    static int ticks();

    // The step key or button went down / up. Holding it repeats the step.
    static void press();
    static void release();

    // Options from the settings popup.
    static constexpr int maxStepSize = 60;
    #ifdef GEODE_IS_MOBILE
    static constexpr bool buttonsByDefault = true;
    #else
    static constexpr bool buttonsByDefault = false;
    #endif

    static int stepSize();
    static bool showLabel();
    static bool showButtons();

};
