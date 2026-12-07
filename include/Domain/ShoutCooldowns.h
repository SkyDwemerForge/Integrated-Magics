#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace IntegratedMagic {

    struct ShoutCooldownEntry {
        float totalSecs{0.f};
        float remainingSecs{0.f};
        int words{-1};  // word count used (1-3), -1 if unknown; for the logs
    };

    struct EndedShoutCooldown {
        std::uint32_t shoutID{0};
        float totalSecs{0.f};
    };

    // What a shout slot shows: the running cooldown of its shout (spec 013, data-model section 3).
    struct SlotShoutCooldownInfo {
        bool onCooldown{false};
        std::uint32_t shoutID{0};
        float remainingSecs{0.f};
        float totalSecs{0.f};
        float progress{1.f};  // 1 - remaining / total, 0 -> 1 (the HUD fill)
    };

    // Running shout cooldowns, keyed by shout (spec 013, data-model sections 1-2). Main thread only, no game types.
    // Invariant: 0 < remainingSecs <= totalSecs for every stored entry.
    class ShoutCooldowns {
    public:
        static ShoutCooldowns& Get();

        // secs <= 0 or id 0: nothing. An entry already there is replaced: a second rise for the same shout means the
        // game started a new cooldown. Returns whether an entry was written.
        bool Start(std::uint32_t id, float secs, int words);
        // Like Start, for a cooldown already running (load, patch on): the HUD fill starts part-way.
        void Seed(std::uint32_t id, float remainingSecs, float totalSecs, int words);
        // Counts every cooldown down; returns the ones that ended, which are removed.
        std::vector<EndedShoutCooldown> Tick(float dt);
        [[nodiscard]] std::optional<ShoutCooldownEntry> Get(std::uint32_t id) const;
        // Removes every cooldown; returns how many there were.
        std::size_t Clear();
        [[nodiscard]] bool Empty() const noexcept { return _running.empty(); }
        // Goes up by one at each Clear(), so the HUD can tell a clear from an end.
        [[nodiscard]] std::uint32_t ClearCount() const noexcept { return _clearCount; }

    private:
        ShoutCooldowns() = default;

        std::unordered_map<std::uint32_t, ShoutCooldownEntry> _running;
        std::uint32_t _clearCount{0};
    };
}
