#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace IntegratedMagic {

    // A per-form icon name in the format of Wheeler's custom icons (spec 016, research R1):
    // "FID_<plugin>_0X<local form ID in hex>.svg", for example "FID_Skyrim.esm_0X02F2DF.svg".
    // The name splits at the last "_0x", so a plugin name may itself contain "_0x".
    struct WheelerIconName {
        std::string plugin;
        std::uint32_t localID{0};
    };

    // Parses a file name (not a path). "FID_", "_0x" and ".svg" match in any case; the ID is 1-8 hex digits, leading
    // zeros allowed. Returns std::nullopt for any other name. No game types: safe to unit-test.
    [[nodiscard]] std::optional<WheelerIconName> ParseWheelerIconName(std::string_view fileName);
}
