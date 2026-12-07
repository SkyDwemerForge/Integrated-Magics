#include "Domain/ShoutCooldowns.h"

#include <algorithm>

namespace IntegratedMagic {

    ShoutCooldowns& ShoutCooldowns::Get() {
        static ShoutCooldowns inst;  // NOSONAR
        return inst;
    }

    bool ShoutCooldowns::Start(std::uint32_t id, float secs, int words) {
        if (secs <= 0.f || id == 0) return false;
        _running.insert_or_assign(id, ShoutCooldownEntry{secs, secs, words});
        return true;
    }

    void ShoutCooldowns::Seed(std::uint32_t id, float remainingSecs, float totalSecs, int words) {
        if (remainingSecs <= 0.f || id == 0) return;
        _running.insert_or_assign(id, ShoutCooldownEntry{std::max(totalSecs, remainingSecs), remainingSecs, words});
    }

    std::vector<EndedShoutCooldown> ShoutCooldowns::Tick(float dt) {
        std::vector<EndedShoutCooldown> ended;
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

    std::optional<ShoutCooldownEntry> ShoutCooldowns::Get(std::uint32_t id) const {
        if (const auto it = _running.find(id); it != _running.end()) return it->second;
        return std::nullopt;
    }

    std::size_t ShoutCooldowns::Clear() {
        const std::size_t n = _running.size();
        _running.clear();
        ++_clearCount;
        return n;
    }
}
