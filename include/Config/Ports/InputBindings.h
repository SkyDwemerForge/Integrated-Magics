#pragma once
#include <array>
#include <cstdint>

#include "Config/Limits.h"
#include "Config/ModifierBinding.h"

namespace IntegratedMagic::Config {

    struct SlotBinding {
        std::array<int, 3> kb{-1, -1, -1};
        std::array<int, 3> gp{-1, -1, -1};
    };

    class IInputBindings {
    public:
        virtual ~IInputBindings() = default;

        [[nodiscard]] virtual int SlotCount() const = 0;
        [[nodiscard]] virtual SlotBinding GetSlotBinding(int slot) const = 0;
        [[nodiscard]] virtual SlotBinding GetHudToggleBinding() const = 0;
        using Modifiers = std::array<ModifierBinding, kMaxModifiers>;
        // The configured modifier keys of each device, unused entries with code -1 (spec 022).
        [[nodiscard]] virtual Modifiers ModifierKb() const = 0;
        [[nodiscard]] virtual Modifiers ModifierGp() const = 0;
    };
}