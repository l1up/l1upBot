
#pragma once

#include "../includes.hpp"
#include "record_layer.hpp"

class Interface {

public:

    static void addLabels(PlayLayer* pl);

    static void updateLabels();

    // What is drawn over the level: trajectory, coin lines and the frame label. Once
    // per picture, and only if the level has moved since the last one.
    static void updateOverlays();

};