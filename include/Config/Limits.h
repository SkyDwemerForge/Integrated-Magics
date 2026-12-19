#pragma once
#include <cstddef>
#include <cstdint>

namespace IntegratedMagic::Config {
    inline constexpr std::uint32_t kMaxSlots = 64;
    // Modifier keys per device (spec 022): keyboard/mouse and gamepad each have this many.
    inline constexpr std::size_t kMaxModifiers = 4;
}