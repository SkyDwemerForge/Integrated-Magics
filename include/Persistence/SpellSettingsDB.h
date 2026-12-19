#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Shared/ConfigPath.h"
#include "Shared/SpellSettings.h"
#include "Shared/SpellType.h"

namespace IntegratedMagic {

    struct TransparentStringHash {
        using is_transparent = void;

        std::size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }

        std::size_t operator()(const std::string& s) const noexcept { return (*this)(std::string_view{s}); }

        std::size_t operator()(const char* s) const noexcept { return (*this)(std::string_view{s}); }
    };

    class SpellSettingsDB {
    public:
        static SpellSettingsDB& Get();

        void Load();
        void Save() const;

        SpellSettings GetOrCreate(std::uint32_t spellFormID, const RE::TESForm* form,
                                  const SpellTypeDefaults* defaults = nullptr);
        [[nodiscard]] std::optional<SpellSettings> Get(std::uint32_t spellFormID) const;
        void Set(std::uint32_t spellFormID, const SpellSettings& s);
        [[nodiscard]] bool IsDirty() const;
        void ClearDirty();

        static std::filesystem::path JsonPath();

        // Icon choice (spec 022). SetIcon changes only the icon of the form's entry (created if missing, with
        // the default mode) and saves the file. "" = automatic.
        void SetIcon(const RE::TESForm* form, std::string key);
        [[nodiscard]] std::string GetIcon(std::uint32_t formID) const;
        // Bumped on every icon change and on Load: the icon cache rebuilds when it differs.
        [[nodiscard]] std::uint32_t IconVersion() const { return _iconVersion.load(std::memory_order_acquire); }
        // Runtime FormID -> icon key of every entry with a chosen icon whose form is loaded.
        [[nodiscard]] std::vector<std::pair<std::uint32_t, std::string>> CollectIconChoices() const;

        // Presets (spec 022): every entry by stable key, and one entry written by stable key. `keepIcon` keeps the
        // entry's current icon (none for a new entry) whatever `s.icon` holds.
        [[nodiscard]] std::vector<std::pair<std::string, SpellSettings>> GetAllEntries() const;
        void SetByStableKey(std::string_view key, const SpellSettings& s, bool keepIcon = true);

        // Format version written by Save (spec 022: 4 adds "icon").
        static constexpr int kFormatVersion = 4;

    private:
        mutable std::mutex _mtx{};

        std::unordered_map<std::string, IntegratedMagic::SpellSettings, TransparentStringHash, std::equal_to<>>
            _byKey{};

        bool _dirty{false};
        std::atomic<std::uint32_t> _iconVersion{0};

        static std::string MakeLegacyKey(std::uint32_t runtimeFormID);
        static std::string MakeStableKey(const RE::TESForm* form);
        static std::string MakeStableKey(std::string_view pluginName, std::uint32_t localFormID);

        static std::uint32_t GetLocalFormID(const RE::TESForm* form);
        static std::string GetPluginName(const RE::TESForm* form);

        [[nodiscard]] std::optional<SpellSettings> GetNoLock(std::uint32_t spellFormID) const;
    };
}