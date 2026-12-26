#pragma once

#include <cstdint>

namespace IntegratedMagic {

    // The gear an active slot still owes the player's hands: what they held before the slot. Stored with a save made
    // while a slot is active (a summoned bound weapon outlives the ESC menu), so loading it gives the gear back.
    struct OwedHandGear {
        // The hand has to be restored; an ID of 0 then means it was empty.
        bool right{false};
        bool left{false};
        // Runtime FormID of the hand's item or spell.
        std::uint32_t rightID{0};
        std::uint32_t leftID{0};
    };

}
