#pragma once
#include <string>

#include "Shared/StanceType.h"

namespace IntegratedMagic {

    // A preset's auto-switch setting in one save (spec 022, amended after the in-game run of 2026-12-19): which preset
    // switches in on which stance belongs to the save, like its slots, and is stored per save in SaveSpells.json. The
    // preset files are shared by every character; their own "autoSwitch" field is no longer read.
    struct AutoSwitchBinding {
        std::string preset;  // the preset's name (file stem), matched ignoring case
        bool enabled{false};
        StanceCondition stance{StanceCondition::Fist};
    };
}
