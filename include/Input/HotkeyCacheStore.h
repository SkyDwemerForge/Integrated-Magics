#pragma once
#include <array>
#include <cstddef>

#include "Config/InputConstants.h"

namespace Input {

    // A cached combo: the slot's own keys (at most 3) plus the modifiers that gate it (at most kMaxModifiers), so
    // every input stage sees the whole set of keys that makes up the slot (spec 022, research R3). -1 padded.
    inline constexpr std::size_t kComboCapacity = 3 + IntegratedMagic::Config::kMaxModifiers;
    using Combo = std::array<int, kComboCapacity>;

    [[nodiscard]] constexpr Combo EmptyCombo() noexcept {
        Combo c{};
        c.fill(-1);
        return c;
    }

    // Modifier codes of one device that do not gate a slot: holding any of them freezes it. -1 padded.
    using ModifierCodes = std::array<int, IntegratedMagic::Config::kMaxModifiers>;

    struct SlotHotkeys {
        // The effective combos (contracts/input-gating.md §1).
        Combo kb{EmptyCombo()};
        Combo gp{EmptyCombo()};
        ModifierCodes frozenByKb{-1, -1, -1, -1};
        ModifierCodes frozenByGp{-1, -1, -1, -1};
    };

    struct HotkeyCacheStore {
        std::array<SlotHotkeys, kInputMaxSlots> slots{};
        SlotHotkeys hud{};
    };

}