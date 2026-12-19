#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <utility>

#include "Config/Limits.h"
#include "Config/ModifierBinding.h"
#include "Shared/SpellCooldownLimits.h"
#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"

namespace IntegratedMagic {

    struct InputConfig {
        std::atomic<int> KeyboardScanCode1{-1};
        std::atomic<int> KeyboardScanCode2{-1};
        std::atomic<int> KeyboardScanCode3{-1};
        std::atomic<int> GamepadButton1{-1};
        std::atomic<int> GamepadButton2{-1};
        std::atomic<int> GamepadButton3{-1};
    };

    enum class HudVisibilityFlag : std::uint8_t {
        Never = 0,
        SlotActive = 1 << 0,
        InCombat = 1 << 1,
        WeaponDrawn = 1 << 2,
        Always = 1 << 3,
    };

    struct MagicConfig {
        std::atomic<std::uint32_t> slotCount{4};
        std::array<InputConfig, IntegratedMagic::Config::kMaxSlots> slotInput;
        InputConfig hudPopupInput;

        std::array<SpellTypeDefaults, static_cast<std::size_t>(std::to_underlying(SpellType::Shout)) + 1>
            spellTypeDefaults{};

        // Spell cooldowns (spec 012): seconds per cast type (CooldownTypeIndex) and level, [SpellCooldowns].
        std::array<std::array<float, kSpellLevelCount>, kCooldownTypeCount> spellCooldownSecs{
            kDefaultSpellCooldownSecs};

        std::byte hudVisibilityFlags{static_cast<std::byte>(std::to_underlying(HudVisibilityFlag::Always))};

        bool skipEquipAnimationPatch{false};
        bool skipEquipAnimationOnReturnPatch{false};
        bool requireExclusiveHotkeyPatch{false};
        bool pressBothAtSamePatch{false};
        bool skipChannelingPatch{false};
        bool spellCooldownsPatch{false};
        bool separateShoutCooldownsPatch{false};
        // Slots fire only with weapons drawn (spec 022, slice S3); a running slot is never cut by it.
        bool requireWeaponDrawnPatch{false};

        // Modifier keys with their slot ranges (spec 022): [Modifier] KeyboardModifierN / GamepadModifierN (+ Start/End).
        // They replace the old KeyboardPosition / GamepadPosition, migrated once at load.
        std::array<Config::ModifierBinding, Config::kMaxModifiers> modifierKeyboard{};
        std::array<Config::ModifierBinding, Config::kMaxModifiers> modifierGamepad{};

        // The mod's language (spec 023): [General] Language, the id of a language file. languageSaved = the INI had
        // the key (else the default "en"); the saved choice is kept even when its file is missing (FR-010).
        std::string language{"en"};
        bool languageSaved{false};

        MagicConfig();
        void Load();
        void Save() const;
        // Writes only [General] Language (the menu's language pick), so other unsaved edits stay unsaved.
        void SaveLanguage() const;
        [[nodiscard]] std::uint32_t SlotCount() const noexcept;

        [[nodiscard]] bool HudFlagSet(HudVisibilityFlag f) const noexcept {
            return (hudVisibilityFlags & static_cast<std::byte>(std::to_underlying(f))) != std::byte{0};
        }

    private:
        static std::filesystem::path IniPath();
    };

    [[nodiscard]] MagicConfig& GetMagicConfig();
}