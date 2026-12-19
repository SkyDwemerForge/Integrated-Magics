#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace IntegratedMagic {

    // "<plugin lower-cased>|<8-hex local ID>", the key SpellSettingsDB and presets use for a form (spec 022).
    [[nodiscard]] std::string StableKeyOf(const RE::TESForm* form);

    // Resolves stable keys to runtime FormIDs. The loaded plugins are listed once, at construction, so build one per
    // batch (a preset apply), on the main thread after kDataLoaded. A bare 8-hex key is read as a runtime FormID.
    class StableKeyResolver {
    public:
        StableKeyResolver();
        // 0 when the plugin is not loaded or the form does not exist.
        [[nodiscard]] std::uint32_t Resolve(std::string_view key) const;

    private:
        std::unordered_map<std::string, const RE::TESFile*> _loaded;
    };
}
