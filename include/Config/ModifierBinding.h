#pragma once
#include <algorithm>

namespace IntegratedMagic::Config {

    // One modifier key and the slots it gates (spec 022, data-model §1). No game types.
    struct ModifierBinding {
        // -1 unused; keyboard 0-399 (mouse 256+), gamepad 0-15.
        int code{-1};
        // -1 = whole HUD; else 0..63.
        int rangeStart{-1};
        // >= rangeStart; ignored when rangeStart is -1.
        int rangeEnd{-1};

        [[nodiscard]] bool Used() const noexcept { return code >= 0; }
        [[nodiscard]] bool WholeHud() const noexcept { return rangeStart < 0; }

        // A range past the current slot count ends at the last slot; the stored range is kept.
        [[nodiscard]] bool InRange(int slot, int slotCount) const noexcept {
            if (rangeStart < 0) return true;
            return rangeStart <= slot && slot <= std::min(rangeEnd, slotCount - 1);
        }

        friend bool operator==(const ModifierBinding&, const ModifierBinding&) = default;
    };
}
