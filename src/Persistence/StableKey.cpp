#include "Persistence/StableKey.h"

#include <charconv>
#include <format>

namespace IntegratedMagic {

    namespace {
        std::string Lower(std::string_view s) {
            std::string out{s};
            for (auto& c : out) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
            return out;
        }

        bool ParseHex(std::string_view hex, std::uint32_t& out) {
            if (hex.empty()) return false;
            const auto [ptr, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), out, 16);
            return ec == std::errc{} && ptr == hex.data() + hex.size();
        }
    }

    std::string StableKeyOf(const RE::TESForm* form) {
        if (!form) return {};
        const auto* file = form->GetFile(0);
        if (!file) return {};
        const auto fullID = form->GetFormID();
        const auto localID = file->IsLight() ? (fullID & 0x00000FFFu) : (fullID & 0x00FFFFFFu);
        const auto plugin = file->GetFilename();
        if (plugin.empty() || localID == 0u) return {};
        return std::format("{}|{:08X}", Lower(plugin), localID);
    }

    StableKeyResolver::StableKeyResolver() {
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) return;
        const auto addFiles = [this](const RE::TESFile* const* list, std::size_t count) {
            if (!list) return;
            for (std::size_t i = 0; i < count; ++i)
                if (const auto* file = list[i]) _loaded.try_emplace(Lower(file->GetFilename()), file);
        };
        addFiles(dataHandler->GetLoadedMods(), dataHandler->GetLoadedModCount());
        addFiles(dataHandler->GetLoadedLightMods(), dataHandler->GetLoadedLightModCount());
    }

    std::uint32_t StableKeyResolver::Resolve(std::string_view key) const {
        if (key.empty()) return 0u;
        std::uint32_t id = 0u;
        const auto bar = key.rfind('|');
        if (bar == std::string_view::npos) return ParseHex(key, id) ? id : 0u;

        const auto file = _loaded.find(Lower(key.substr(0, bar)));
        if (file == _loaded.end()) return 0u;
        if (!ParseHex(key.substr(bar + 1), id) || id == 0u) return 0u;
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) return 0u;
        const auto* form = dataHandler->LookupForm(id, file->second->GetFilename());
        return form ? form->GetFormID() : 0u;
    }
}
