#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Persistence/AutoSwitchBinding.h"
#include "Shared/OwedHandGear.h"

namespace IntegratedMagic {
    struct TransparentSaveKeyHash {
        using is_transparent = void;

        std::size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }

        std::size_t operator()(const std::string& s) const noexcept { return (*this)(std::string_view{s}); }

        std::size_t operator()(const char* s) const noexcept { return (*this)(std::string_view{s}); }
    };

    struct SaveSpellSlots {
        std::vector<std::uint32_t> left;
        std::vector<std::uint32_t> right;
        std::vector<std::uint32_t> shout;

        inline std::size_t Size() const noexcept { return std::max(left.size(), std::max(right.size(), shout.size())); }
    };

    class SaveSpellDB {
    public:
        static SaveSpellDB& Get();

        void LoadFromDisk();
        void SaveToDisk();

        void Upsert(std::string_view saveKey, const SaveSpellSlots& slots);

        bool TryGet(std::string_view saveKey, SaveSpellSlots& out) const;
        void Erase(std::string_view saveKey);

        bool TryGetNormalized(std::string_view normalizedKey, SaveSpellSlots& out) const;
        void EraseNormalized(std::string_view normalizedKey);

        // The save's preset auto-switch settings (spec 022 amendment), stored with its slots but apart from them, so
        // a slot Upsert never drops them. Erase removes both.
        void SetAutoSwitch(std::string_view saveKey, std::vector<AutoSwitchBinding> bindings);
        bool TryGetAutoSwitch(std::string_view saveKey, std::vector<AutoSwitchBinding>& out) const;

        // The gear a slot active at the save still owes the hands; nullopt removes it. Erase removes it too.
        void SetOwedGear(std::string_view saveKey, std::optional<OwedHandGear> gear);
        [[nodiscard]] std::optional<OwedHandGear> TryGetOwedGear(std::string_view saveKey) const;

        static std::string NormalizeKeyCopy(std::string_view key);
        static std::filesystem::path JsonPath();
        static std::string NormalizeKey(std::string key);

    private:
        SaveSpellDB() = default;

        mutable std::mutex _mtx;

        std::unordered_map<std::string, SaveSpellSlots, TransparentSaveKeyHash, std::equal_to<>> _bySave;
        std::unordered_map<std::string, std::vector<AutoSwitchBinding>, TransparentSaveKeyHash, std::equal_to<>>
            _autoSwitchBySave;
        std::unordered_map<std::string, OwedHandGear, TransparentSaveKeyHash, std::equal_to<>> _owedGearBySave;
    };
}