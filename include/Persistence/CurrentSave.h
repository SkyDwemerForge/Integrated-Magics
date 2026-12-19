#pragma once
#include <string>

namespace IntegratedMagic {
    // The key of the loaded save in SaveSpellDB (normalized save file name), empty when no save is loaded
    // (main menu, new game not saved yet). Implemented in plugin.cpp, which tracks the save events (spec 022).
    [[nodiscard]] std::string CurrentSaveKey();
}
