#include "UI/KeyBadge.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <format>

#include "UI/Strings.h"

namespace IntegratedMagic::KeyBadge {

    namespace {
        // "Numpad *" -> Strings key "Key_Numpad_Star"; the English text is the fallback.
        std::string LocKey(std::string_view english) {
            std::string key = "Key_";
            key.reserve(english.size() + 8);
            for (const char c : english) {
                switch (c) {
                    case ' ':
                        key += '_';
                        break;
                    case '*':
                        key += "Star";
                        break;
                    case '-':
                        key += "Minus";
                        break;
                    case '+':
                        key += "Plus";
                        break;
                    case '.':
                        key += "Dot";
                        break;
                    case '/':
                        key += "Slash";
                        break;
                    default:
                        key += c;
                        break;
                }
            }
            return Strings::Get(key, english);
        }

        std::string GamepadName(int index) {
            // Button index order of the hint icons (TextureManager's gamepad maps).
            static constexpr const char* kNames[] = {"Up",          "Down", "Left", "Right", "Start", "Back",
                                                     "Left Stick",  "Right Stick",  "LB",    "RB",    "A",
                                                     "B",           "X",    "Y",    "LT",    "RT"};
            if (index >= 0 && index < static_cast<int>(std::size(kNames))) return LocKey(kNames[index]);
            return std::format("Button {}", index);
        }

        std::string MouseName(int code) {
            if (const auto compact = CompactName(code); !compact.empty()) return std::string{compact};
            static constexpr const char* kMouse[] = {"Mouse Left", "Mouse Right", "Mouse Middle"};
            const int id = code - kMouseButtonBase;
            if (id >= 0 && id < static_cast<int>(std::size(kMouse))) return LocKey(kMouse[id]);
            return std::format("Mouse {}", id);
        }

        // DirectInput scancodes (the order of the keyboard layout, not ASCII).
        const char* ScancodeName(int code) {
            switch (code) {
                case 0x01:
                    return "Esc";
                case 0x02:
                    return "1";
                case 0x03:
                    return "2";
                case 0x04:
                    return "3";
                case 0x05:
                    return "4";
                case 0x06:
                    return "5";
                case 0x07:
                    return "6";
                case 0x08:
                    return "7";
                case 0x09:
                    return "8";
                case 0x0A:
                    return "9";
                case 0x0B:
                    return "0";
                case 0x0C:
                    return "-";
                case 0x0D:
                    return "=";
                case 0x0F:
                    return "Tab";
                case 0x10:
                    return "Q";
                case 0x11:
                    return "W";
                case 0x12:
                    return "E";
                case 0x13:
                    return "R";
                case 0x14:
                    return "T";
                case 0x15:
                    return "Y";
                case 0x16:
                    return "U";
                case 0x17:
                    return "I";
                case 0x18:
                    return "O";
                case 0x19:
                    return "P";
                case 0x1A:
                    return "[";
                case 0x1B:
                    return "]";
                case 0x1D:
                    return "Ctrl";
                case 0x1E:
                    return "A";
                case 0x1F:
                    return "S";
                case 0x20:
                    return "D";
                case 0x21:
                    return "F";
                case 0x22:
                    return "G";
                case 0x23:
                    return "H";
                case 0x24:
                    return "J";
                case 0x25:
                    return "K";
                case 0x26:
                    return "L";
                case 0x27:
                    return ";";
                case 0x28:
                    return "'";
                case 0x29:
                    return "`";
                case 0x2A:
                    return "Shift";
                case 0x2B:
                    return "\\";
                case 0x2C:
                    return "Z";
                case 0x2D:
                    return "X";
                case 0x2E:
                    return "C";
                case 0x2F:
                    return "V";
                case 0x30:
                    return "B";
                case 0x31:
                    return "N";
                case 0x32:
                    return "M";
                case 0x33:
                    return ",";
                case 0x34:
                    return ".";
                case 0x35:
                    return "/";
                case 0x36:
                    return "Shift";
                case 0x38:
                    return "Alt";
                case 0x3A:
                    return "CapsLock";
                case 0x45:
                    return "NumLock";
                case 0x46:
                    return "ScrollLock";
                case 0x57:
                    return "F11";
                case 0x58:
                    return "F12";
                case 0x9D:
                    return "Ctrl";
                case 0xB8:
                    return "Alt";
                case 0xC7:
                    return "Home";
                case 0xC9:
                    return "PgUp";
                case 0xCF:
                    return "End";
                case 0xD1:
                    return "PgDn";
                case 0xD2:
                    return "Insert";
                case 0xD3:
                    return "Delete";
                default:
                    return nullptr;
            }
        }

        // Keys whose name is translated through the strings file.
        const char* TranslatedScancodeName(int code) {
            switch (code) {
                case 0x0E:
                    return "Backspace";
                case 0x1C:
                    return "Enter";
                case 0x37:
                    return "Numpad *";
                case 0x39:
                    return "Space";
                case 0x47:
                    return "Numpad 7";
                case 0x48:
                    return "Numpad 8";
                case 0x49:
                    return "Numpad 9";
                case 0x4A:
                    return "Numpad -";
                case 0x4B:
                    return "Numpad 4";
                case 0x4C:
                    return "Numpad 5";
                case 0x4D:
                    return "Numpad 6";
                case 0x4E:
                    return "Numpad +";
                case 0x4F:
                    return "Numpad 1";
                case 0x50:
                    return "Numpad 2";
                case 0x51:
                    return "Numpad 3";
                case 0x52:
                    return "Numpad 0";
                case 0x53:
                    return "Numpad .";
                case 0x9C:
                    return "Numpad Enter";
                case 0xB5:
                    return "Numpad /";
                case 0xC8:
                    return "Up";
                case 0xCB:
                    return "Left";
                case 0xCD:
                    return "Right";
                case 0xD0:
                    return "Down";
                default:
                    return nullptr;
            }
        }
    }

    std::string KeyName(int code, bool keyboard) {
        if (code < 0) return {};
        if (!keyboard) return GamepadName(code);
        if (code >= kMouseButtonBase) return MouseName(code);
        if (code >= 0x3B && code <= 0x44) return std::format("F{}", code - 0x3B + 1);
        if (const char* name = ScancodeName(code)) return name;
        if (const char* name = TranslatedScancodeName(code)) return LocKey(name);
        return std::format("Key {}", code);
    }

    void DrawKeyText(ImDrawList* dl, ImVec2 boxMin, ImVec2 boxMax, std::string_view text, ImU32 tint) {
        if (!dl || text.empty()) return;
        ImFont* font = ImGui::GetFont();
        if (!font) return;

        const float boxW = boxMax.x - boxMin.x;
        const float boxH = boxMax.y - boxMin.y;
        if (boxW <= 0.f || boxH <= 0.f) return;

        const char* begin = text.data();
        const char* end = text.data() + text.size();

        // Start at the size the fork used for "M4"/"M5", then shrink until the text fits 90% of the box width.
        float size = boxH * 0.62f;
        ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, begin, end);
        const float maxW = boxW * 0.9f;
        if (ts.x > maxW && ts.x > 0.f) {
            size = std::max(1.f, size * maxW / ts.x);
            ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, begin, end);
        }

        const ImVec2 pos{boxMin.x + (boxW - ts.x) * 0.5f, boxMin.y + (boxH - ts.y) * 0.5f};
        const auto alpha = static_cast<int>((tint >> IM_COL32_A_SHIFT) & 0xFF);
        dl->AddText(font, size, {pos.x + 1.f, pos.y + 1.f}, IM_COL32(0, 0, 0, alpha / 2), begin, end);
        dl->AddText(font, size, pos, tint, begin, end);
    }
}
