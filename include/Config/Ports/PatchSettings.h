#pragma once

#include <string_view>

namespace IntegratedMagic::Config {

    class IPatchSettings {
    public:
        virtual ~IPatchSettings() = default;

        [[nodiscard]] virtual bool SkipEquipAnimation() const = 0;
        [[nodiscard]] virtual bool SkipEquipAnimationOnReturn() const = 0;
        [[nodiscard]] virtual bool RequireExclusiveHotkey() const = 0;
        [[nodiscard]] virtual bool PressBothAtSame() const = 0;
        [[nodiscard]] virtual bool SkipChanneling() const = 0;
        [[nodiscard]] virtual bool SpellCooldownsEnabled() const = 0;
        // Separate shout cooldowns (spec 013): the stored flag.
        [[nodiscard]] virtual bool SeparateShoutCooldowns() const = 0;
        // The effective state: the flag and no other per-shout cooldown mod loaded (research R8). Every runtime path
        // reads this one, never the raw flag.
        [[nodiscard]] virtual bool ShoutCooldownsActive() const = 0;
        // The conflicting per-shout cooldown DLL found at kDataLoaded; empty = none.
        [[nodiscard]] virtual std::string_view ShoutCooldownConflict() const = 0;
        // Slots activate only while the player's weapons are drawn or being drawn (spec 022, slice S3).
        [[nodiscard]] virtual bool RequireWeaponDrawn() const = 0;
    };
}