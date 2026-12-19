#pragma once

#include <string>
#include <string_view>

#include "Shared/InputConstants.h"

// ImGui types, declared only: the HUD (ImGui) and the SKSE menu page (ImGuiMCP) both include this header, and the menu
// must not pull in <imgui.h>. A function declaration may name incomplete parameter types.
struct ImDrawList;
struct ImVec2;
typedef unsigned int ImU32;

// Key names and the text keycap (spec 022, research R2). The single source of the M4/M5 names: the HUD, the popup, the
// preset preview and the settings menu all name keys through here. No game types.
namespace IntegratedMagic::KeyBadge {

    // Mouse side buttons, stored as kMouseButtonBase + id (BSWin32MouseDevice::Keys kButton3 / kButton4).
    inline constexpr int kSide1 = kMouseButtonBase + 3;  // M4
    inline constexpr int kSide2 = kMouseButtonBase + 4;  // M5

    // "M4" / "M5" for the side buttons, an empty view for every other code.
    [[nodiscard]] constexpr std::string_view CompactName(int code) noexcept {
        switch (code) {
            case kSide1:
                return "M4";
            case kSide2:
                return "M5";
            default:
                return {};
        }
    }

    // Readable name of a key: `keyboard` = keyboard/mouse code, else a gamepad button index (0-15). Labels that need a
    // translation go through the strings file (`Key_<Name>`).
    [[nodiscard]] std::string KeyName(int code, bool keyboard);

    // Draws `text` centered in the box, with the font size reduced until it fits the box width. Used where a keycap has
    // no image, so the row keeps its layout (FR-006).
    void DrawKeyText(ImDrawList* dl, ImVec2 boxMin, ImVec2 boxMax, std::string_view text, ImU32 tint);
}
