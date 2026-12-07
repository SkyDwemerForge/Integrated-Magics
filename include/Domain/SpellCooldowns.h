#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace IntegratedMagic {

    struct SpellCooldownEntry {
        float totalSecs{0.f};
        float remainingSecs{0.f};
        int slot{-1};  // where it was cast, for the logs
    };

    struct EndedSpellCooldown {
        std::uint32_t spellID{0};
        float totalSecs{0.f};
    };

    // A two-spell slot's own cooldown (spec 015). Keyed by slot number, so it survives reassignments.
    struct SlotCooldownEntry {
        float totalSecs{0.f};
        float remainingSecs{0.f};
        std::uint32_t leftID{0};  // the spells that started it, for the logs only
        std::uint32_t rightID{0};
    };

    struct EndedSlotCooldown {
        int slot{-1};
        float totalSecs{0.f};
    };

    // What a slot shows: the running cooldown that ends last among its spells' cooldowns (spec 012, FR-009) and its
    // own slot cooldown (spec 015).
    struct SlotSpellCooldownInfo {
        bool onCooldown{false};
        bool fromSlot{false};  // the slot cooldown (spec 015) ends last; spellID is 0
        std::uint32_t spellID{0};
        float remainingSecs{0.f};
        float totalSecs{0.f};
        float progress{1.f};  // 1 - remaining / total, 0 -> 1 (the HUD fill)
    };

    // Running spell cooldowns, keyed by spell (spec 012, research R7). Main thread only, no game types.
    // The concentration stream watches are session state and live in HandMode, not here (research R2).
    class SpellCooldowns {
    public:
        static SpellCooldowns& Get();

        // secs <= 0 or already running: nothing (a dual cast starts one cooldown). Returns whether it started.
        bool Start(std::uint32_t id, float secs, int slot);
        // Counts every cooldown down; returns the ones that ended, which are removed.
        std::vector<EndedSpellCooldown> Tick(float dt);
        [[nodiscard]] std::optional<SpellCooldownEntry> Get(std::uint32_t id) const;

        // Slot cooldowns (spec 015). secs <= 0 or already running: nothing. Returns whether it started.
        bool StartSlot(int slot, float secs, std::uint32_t leftID, std::uint32_t rightID);
        // Counts every slot cooldown down; returns the ones that ended, which are removed.
        std::vector<EndedSlotCooldown> TickSlots(float dt);
        [[nodiscard]] std::optional<SlotCooldownEntry> GetSlot(int slot) const;
        [[nodiscard]] std::size_t SlotCount() const noexcept { return _slots.size(); }

        // Removes every spell and slot cooldown; returns how many there were.
        std::size_t Clear();
        [[nodiscard]] bool Empty() const noexcept { return _running.empty() && _slots.empty(); }
        // Goes up by one at each Clear(), so the HUD can tell a clear from an end (research R9).
        [[nodiscard]] std::uint32_t ClearCount() const noexcept { return _clearCount; }

    private:
        SpellCooldowns() = default;

        std::unordered_map<std::uint32_t, SpellCooldownEntry> _running;
        std::unordered_map<int, SlotCooldownEntry> _slots;
        std::uint32_t _clearCount{0};
    };
}
