#pragma once

#include <Geode/Geode.hpp>

// Compares the installed version with the latest release on GitHub. Checked once,
// in the background, when the game opens.
namespace UpdateChecker {

    enum class Status {
        Unknown,   // not checked yet, or GitHub couldn't be reached
        UpToDate,
        Outdated,  // GitHub has a newer version
        Developer  // newer than the latest release
    };

    Status status();

    void openLatestRelease();

}
