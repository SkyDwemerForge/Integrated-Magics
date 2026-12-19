#pragma once

#include <array>
#include <cstdint>

namespace RE {
    class SpellItem;
    class TESForm;
}

namespace IntegratedMagic::HUD {

    inline constexpr int kMaxViewSlots = 64;
    inline constexpr int kMaxViewModifiers = 4;

    enum class HoveredMagicType : int {
        None = 0,
        Spell,
        TwoHandedSpell,
        RightOnlySpell,
        LeftOnlySpell,
        Shout,
        Power,
    };

    struct SlotView {
        RE::SpellItem const* rightSpell{};
        RE::SpellItem const* leftSpell{};
        std::uint32_t rightSpellID{};
        std::uint32_t leftSpellID{};
        std::uint32_t shoutFormID{};
        RE::TESForm const* labelForm{};
        bool isTwoHanded{};

        bool hasSpells{};
        bool canCast{};
        bool owned{true};  // spec 018: false when the character does not have the slot's shout, power or spell
        // Per form (spec 022): false draws the lock mark over that icon. True when the form is not assigned.
        bool leftOwned{true};
        bool rightOwned{true};
        bool shoutOwned{true};
        bool onCooldown{};
        bool onShoutCooldown{};  // the slot's shout has a running separate cooldown (spec 013); the popup shows it
        bool justFinishedCooldown{};
        float cooldownProgress{};

        std::array<int, 3> kbCodes{-1, -1, -1};
        std::array<int, 3> gpCodes{-1, -1, -1};

        // Spec 022: the modifiers drawn as gold keycaps before the slot's own keys (range modifiers, and whole-HUD ones
        // the modifier widget does not show).
        std::array<int, kMaxViewModifiers> gatingKbCodes{-1, -1, -1, -1};
        int gatingKbCount{};
        std::array<int, kMaxViewModifiers> gatingGpCodes{-1, -1, -1, -1};
        int gatingGpCount{};
        // The slot's gating modifiers are all held and no foreign one is (scale and "On modifier" labels).
        bool modifierDown{};
    };

    struct HudView {
        int slotCount{};
        int activeSlot{-1};
        bool spellSystemActive{};
        bool modifierHeld{};

        // The modifier widget's key: the first whole-HUD modifier of each device, -1 if none (spec 022, R4).
        int modifierKbCode{-1};
        int modifierGpCode{-1};
        // Every modifier code, so a slot never draws a modifier among its own keys.
        std::array<int, kMaxViewModifiers> modifierKbCodes{-1, -1, -1, -1};
        std::array<int, kMaxViewModifiers> modifierGpCodes{-1, -1, -1, -1};

        HoveredMagicType hoveredMagicType{HoveredMagicType::None};

        std::array<SlotView, kMaxViewSlots> slots{};
    };
}