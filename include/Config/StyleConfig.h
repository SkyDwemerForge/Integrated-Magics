#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "Shared/FontConfig.h"

namespace IntegratedMagic {

    enum class HudLayoutType : std::uint8_t {
        Circular = 0,
        Horizontal = 1,
        Vertical = 2,
        Grid = 3,
        // Popup only: the popup uses the HUD's layout. A HUD layout read as Follow is treated as Circular (spec 022).
        Follow = 4,
    };

    enum class HudAnchor : std::uint8_t {
        TopLeft = 0,
        TopCenter = 1,
        TopRight = 2,
        MiddleLeft = 3,
        Center = 4,
        MiddleRight = 5,
        BottomLeft = 6,
        BottomCenter = 7,
        BottomRight = 8,
    };

    enum class ButtonIconType : std::uint8_t {
        Keyboard = 0,
        PlayStation = 1,
        Xbox = 2,
    };

    enum class ButtonLabelVisibility : std::uint8_t {
        Never = 0,
        Always = 1,
        OnModifier = 2,
    };

    enum class ButtonLabelCorner : std::uint8_t {
        Top = 0,
        Right = 1,
        Bottom = 2,
        Left = 3,
        TowardCenter = 4,
        AwayFromCenter = 5,
    };

    enum class ModifierWidgetVisibility : std::uint8_t {
        Never = 0,
        Always = 1,
        HideOnPress = 2,
    };

    enum class GradientType : std::uint8_t {
        None = 0,
        Radial = 1,
        Linear = 2,
    };

    enum class CornerStyle : std::uint8_t {
        Round = 0,
        Square = 1,
        Notched = 2,
        Chamfered = 3,
    };

    enum class GlowStyle : std::uint8_t {
        Ring = 0,
        Fill = 1,
        Both = 2,
    };

    struct SlotShapeVertex {
        float x = 0.f;
        float y = 0.f;
    };

    struct SlotShapeConfig {
        std::vector<SlotShapeVertex> vertices;
        bool useCustomShape = false;

        void SetCircle(int segments = 16);
        void SetSquare();
        void SetDiamond();
        void SetStar(int points = 5, float innerFactor = 0.45f);
    };

    // Spell name size, relative to the base font ([Font] Size). 1.0 = the base font itself (spec 011).
    inline constexpr float kSpellNameScaleMin = 0.5f;
    inline constexpr float kSpellNameScaleMax = 2.0f;
    inline constexpr float kSpellNameScaleStep = 0.05f;

    // Rounds to the nearest step and clamps to [kSpellNameScaleMin, kSpellNameScaleMax]. Used by Load and the menu.
    inline float NormalizeSpellNameScale(float s) {
        if (std::isnan(s)) return 1.f;
        const float rounded = std::round(s / kSpellNameScaleStep) * kSpellNameScaleStep;
        return std::clamp(rounded, kSpellNameScaleMin, kSpellNameScaleMax);
    }

    // Extra spacing between HUD slots (spec 022, slice S4), in pixels.
    inline constexpr float kSlotSpacingExtraMax = 200.f;
    inline float NormalizeSlotSpacingExtra(float s) {
        if (std::isnan(s)) return 0.f;
        return std::clamp(s, 0.f, kSlotSpacingExtraMax);
    }

    struct StyleIniView;  // the parsed file, defined in StyleConfig.cpp

    struct StyleConfig {
        FontConfig font;
        SlotShapeConfig slotShape;
        float slotRadius = 32.f;
        float popupSlotRadius = 48.f;
        float popupSlotGap = 24.f;
        HudLayoutType popupLayout = HudLayoutType::Circular;
        float modeWidgetW = 58.f;
        float popupOffsetX = 0.f;
        float popupOffsetY = 0.f;
        float iconSizeFactor = 0.90f;
        float iconOffsetFactor = 0.28f;
        std::uint8_t overlayAlpha = 160;

        float slotActiveScale = 1.35f;
        float slotModifierScale = 1.20f;
        float slotNeighborScale = 0.88f;
        float slotExpandTime = 0.12f;
        float slotRetractTime = 0.15f;

        HudAnchor hudAnchor = HudAnchor::BottomRight;
        float hudOffsetX = 0.f;
        float hudOffsetY = 0.f;

        HudLayoutType hudLayout = HudLayoutType::Circular;
        float slotSpacing = 8.f;
        int gridColumns = 2;
        // Extra spacing added to the HUD layout (spec 022): horizontal adds X, vertical Y, grid both, circular none.
        // Clamped 0-200 on load and edit (NormalizeSlotSpacingExtra).
        float slotSpacingX = 0.f;
        float slotSpacingY = 0.f;
        // Two-spell slots drawn as a 2x2 grid: spell icons on top, their type icons below (spec 022).
        bool twoSpellGrid = false;

        bool useTextureForSlotBg = false;
        bool showSpellNamesInHud = false;
        ButtonLabelCorner spellNamePosition = ButtonLabelCorner::Bottom;
        float spellNamePadding = 4.f;
        float spellNameScale = 1.f;  // [HUD] SpellNameScale, always normalized (NormalizeSpellNameScale)

        ButtonIconType buttonIconType = ButtonIconType::Xbox;

        ModifierWidgetVisibility modifierWidgetVisibility = ModifierWidgetVisibility::Always;
        float modifierWidgetRadius = 14.f;
        float modifierWidgetOffsetX = 0.f;
        float modifierWidgetOffsetY = 0.f;

        ButtonLabelVisibility buttonLabelVisibility = ButtonLabelVisibility::OnModifier;
        ButtonLabelCorner buttonLabelCorner = ButtonLabelCorner::AwayFromCenter;
        float buttonLabelIconSize = 20.f;
        float buttonLabelIconSpacing = 2.f;
        float buttonLabelMargin = 4.f;
        float buttonLabelOffsetX = 0.f;
        float buttonLabelOffsetY = 0.f;
        float buttonLabelFadeTime = 0.12f;

        std::uint32_t slotBgActive = 0xE60F161Eu;
        std::uint32_t slotBgInactive = 0xC80C0C0Cu;

        std::uint32_t slotRingInactive = 0x96464646u;
        std::uint32_t slotRingActive = 0xFFD23200u;
        std::uint8_t slotRingActiveAlpha = 245;
        float slotRingWidth = 2.5f;
        float slotRingWidthActive = 2.5f;

        std::uint8_t iconAlpha = 220;

        std::uint32_t emptySlotColor = 0x6E5A5A5Au;

        std::uint32_t ringCenterFill = 0x96464646u;
        std::uint32_t ringCenterBorder = 0xAA6E6E6Eu;

        // Active-slot glow color per magic school ([SchoolColors]). Every spell always has an icon (the per-school
        // default icons included), so there is no per-school fill color fallback any more.
        std::uint32_t alterationGlow = 0x46FFB464u;
        std::uint32_t conjurationGlow = 0x46F064A0u;
        std::uint32_t destructionGlow = 0x46374BFFu;
        std::uint32_t illusionGlow = 0x4623AFE6u;
        std::uint32_t restorationGlow = 0x4678D746u;
        std::uint32_t defaultGlow = 0x00000000u;

        GradientType slotGradientType = GradientType::None;
        std::uint32_t slotGradientStart = 0x00000000u;
        std::uint32_t slotGradientEnd = 0x00000000u;
        float slotGradientAngle = 0.f;
        float slotGradientRadialOffset = 0.f;

        std::uint32_t slotOuterRingColor = 0x00000000u;
        float slotOuterRingWidth = 1.f;

        CornerStyle slotCornerStyle = CornerStyle::Round;
        float slotCornerSize = 8.f;

        std::uint32_t iconTintColor = 0x00000000u;
        std::uint8_t iconSaturation = 255;
        std::uint8_t iconBrightness = 128;
        float iconTintStrength = 1.f;

        std::uint32_t textColor = 0xFFAAAAAAu;
        bool textShadowEnabled = false;
        std::uint32_t textShadowColor = 0xCC000000u;
        float textShadowOffsetX = 1.f;
        float textShadowOffsetY = 1.f;

        std::uint32_t overlayColor = 0xFF000000u;
        float vignetteStrength = 0.f;
        std::uint32_t vignetteColor = 0xFF000000u;

        GlowStyle glowStyle = GlowStyle::Ring;
        std::uint8_t glowLayers = 5;
        float glowRadius = 2.5f;
        float glowIntensity = 1.f;
        float pulseSpeed = 4.5f;

        void Load();
        void Save();

        // The file Load and Save use (spec 022, presets read and write it too).
        static std::filesystem::path IniPath();
        // Applies the values of an ini text (a preset's theme) to Get(), without reading the file. Keys missing from
        // the text keep their current values.
        static void ApplyIniText(std::string_view text);
        // A copy of Get() with an ini text applied, Get() left untouched (the preset preview draws a preset's theme).
        [[nodiscard]] static StyleConfig FromIniText(std::string_view text);

        static StyleConfig& Get() {
            static StyleConfig inst;
            return inst;
        }

    private:
        StyleConfig() = default;
        void ApplyIni(const StyleIniView& view);
    };
}