#include "Domain/SpellCooldowns.h"

namespace IntegratedMagic {

    SpellCooldowns& SpellCooldowns::Get() {
        static SpellCooldowns inst;  // NOSONAR
        return inst;
    }

    bool SpellCooldowns::Start(std::uint32_t id, float secs, int slot) {
        if (secs <= 0.f) return false;
        if (_running.contains(id)) return false;
        _running.emplace(id, SpellCooldownEntry{secs, secs, slot});
        return true;
    }

    std::vector<EndedSpellCooldown> SpellCooldowns::Tick(float dt) {
        std::vector<EndedSpellCooldown> ended;
        if (dt <= 0.f || _running.empty()) return ended;

        for (auto it = _running.begin(); it != _running.end();) {
            it->second.remainingSecs -= dt;
            if (it->second.remainingSecs <= 0.f) {
                ended.push_back({it->first, it->second.totalSecs});
                it = _running.erase(it);
            } else {
                ++it;
            }
        }
        return ended;
    }

    std::optional<SpellCooldownEntry> SpellCooldowns::Get(std::uint32_t id) const {
        if (const auto it = _running.find(id); it != _running.end()) return it->second;
        return std::nullopt;
    }

    bool SpellCooldowns::StartSlot(int slot, float secs, std::uint32_t leftID, std::uint32_t rightID) {
        if (secs <= 0.f) return false;
        if (_slots.contains(slot)) return false;
        _slots.emplace(slot, SlotCooldownEntry{secs, secs, leftID, rightID});
        return true;
    }

    std::vector<EndedSlotCooldown> SpellCooldowns::TickSlots(float dt) {
        std::vector<EndedSlotCooldown> ended;
        if (dt <= 0.f || _slots.empty()) return ended;

        for (auto it = _slots.begin(); it != _slots.end();) {
            it->second.remainingSecs -= dt;
            if (it->second.remainingSecs <= 0.f) {
                ended.push_back({it->first, it->second.totalSecs});
                it = _slots.erase(it);
            } else {
                ++it;
            }
        }
        return ended;
    }

    std::optional<SlotCooldownEntry> SpellCooldowns::GetSlot(int slot) const {
        if (const auto it = _slots.find(slot); it != _slots.end()) return it->second;
        return std::nullopt;
    }

    std::size_t SpellCooldowns::Clear() {
        const std::size_t n = _running.size() + _slots.size();
        _running.clear();
        _slots.clear();
        ++_clearCount;
        return n;
    }
}
