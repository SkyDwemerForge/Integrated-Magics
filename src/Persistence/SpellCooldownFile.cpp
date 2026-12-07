#include "Persistence/SpellCooldownFile.h"

#include <cctype>
#include <charconv>
#include <fstream>
#include <string>
#include <system_error>

#include "PCH.h"
#include "Shared/ConfigPath.h"
#include "Shared/SpellCooldownLimits.h"
#include "Shared/SpellTypeDetector.h"

namespace IntegratedMagic {

    namespace {
        std::string_view Trim(std::string_view s) {
            constexpr std::string_view kSpace = " \t\r\n";
            const auto first = s.find_first_not_of(kSpace);
            if (first == std::string_view::npos) return {};
            const auto last = s.find_last_not_of(kSpace);
            return s.substr(first, last - first + 1);
        }

        bool IEquals(std::string_view a, std::string_view b) {
            if (a.size() != b.size()) return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        // The loaded plugin with this name, any case; nullptr when it is not loaded.
        const RE::TESFile* FindLoadedPlugin(RE::TESDataHandler* dh, std::string_view name) {
            for (const auto* file : dh->files) {
                if (!file || !IEquals(file->GetFilename(), name)) continue;
                const auto exact = file->GetFilename();
                if (const auto* loaded = dh->LookupLoadedModByName(exact)) return loaded;
                if (const auto* loaded = dh->LookupLoadedLightModByName(exact)) return loaded;
                return nullptr;
            }
            return nullptr;
        }

        const char* LineErrorText(CooldownLineError e) {
            switch (e) {
                case CooldownLineError::NoEquals:
                    return "no '='";
                case CooldownLineError::NoKey:
                    return "no 'plugin|ID' key";
                case CooldownLineError::BadFormID:
                    return "bad form ID";
                case CooldownLineError::BadValue:
                    return "bad value";
                default:
                    return "";
            }
        }
    }

    CooldownLineResult ParseCooldownLine(std::string_view line) {
        CooldownLineResult r{};

        // 1. Comments and blanks.
        if (const auto c = line.find_first_of(";#"); c != std::string_view::npos) line = line.substr(0, c);
        line = Trim(line);
        if (line.empty()) {
            r.error = CooldownLineError::Blank;
            return r;
        }

        // 2. The '='.
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) {
            r.error = CooldownLineError::NoEquals;
            return r;
        }
        const auto key = Trim(line.substr(0, eq));
        const auto value = Trim(line.substr(eq + 1));

        // 3. The separator: the last '|' or '__' in the key, whichever is further right.
        const auto bar = key.rfind('|');
        const auto under = key.rfind("__");
        std::size_t sepPos = std::string_view::npos;
        std::size_t sepLen = 0;
        if (bar != std::string_view::npos) {
            sepPos = bar;
            sepLen = 1;
        }
        if (under != std::string_view::npos && (sepPos == std::string_view::npos || under > sepPos)) {
            sepPos = under;
            sepLen = 2;
        }
        if (sepPos == std::string_view::npos) {
            r.error = CooldownLineError::NoKey;
            return r;
        }
        const auto plugin = Trim(key.substr(0, sepPos));
        auto id = Trim(key.substr(sepPos + sepLen));
        if (plugin.empty() || id.empty()) {
            r.error = CooldownLineError::NoKey;
            return r;
        }

        // 4. The local form ID: 1-8 hex digits, optional 0x.
        r.badText = std::string(id);
        if (id.size() > 2 && id[0] == '0' && (id[1] == 'x' || id[1] == 'X')) id.remove_prefix(2);
        std::uint32_t localID = 0;
        if (id.empty() || id.size() > 8) {
            r.error = CooldownLineError::BadFormID;
            return r;
        }
        if (const auto [p, ec] = std::from_chars(id.data(), id.data() + id.size(), localID, 16);
            ec != std::errc{} || p != id.data() + id.size()) {
            r.error = CooldownLineError::BadFormID;
            return r;
        }

        // 5. The value.
        r.badText = std::string(value);
        float secs = 0.f;
        if (value.empty()) {
            r.error = CooldownLineError::BadValue;
            return r;
        }
        if (const auto [p, ec] = std::from_chars(value.data(), value.data() + value.size(), secs);
            ec != std::errc{} || p != value.data() + value.size()) {
            r.error = CooldownLineError::BadValue;
            return r;
        }

        r.error = CooldownLineError::None;
        r.plugin = std::string(plugin);
        r.localID = localID;
        r.secs = secs;
        r.badText.clear();
        return r;
    }

    SpellCooldownFile& SpellCooldownFile::Get() {
        static SpellCooldownFile inst;  // NOSONAR
        return inst;
    }

    std::filesystem::path SpellCooldownFile::Path() {
        return GetThisDllDir() / "IntegratedMagics" / "SpellCooldowns.txt";
    }

    std::optional<float> SpellCooldownFile::Find(RE::FormID id) const {
        if (const auto it = _byForm.find(id); it != _byForm.end()) return it->second;
        return std::nullopt;
    }

    void SpellCooldownFile::Load() {
        _byForm.clear();

        const auto path = Path();
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) {
            MAGIC_DEBUG_LOG("[Cooldown] file: none at {}", path.string());
            return;
        }

        std::ifstream in(path);
        if (!in) {
            spdlog::warn("[Cooldown] file: cannot open {}", path.string());
            return;
        }

        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            spdlog::warn("[Cooldown] file: game data not ready, {} not read", path.string());
            return;
        }

        std::unordered_map<RE::FormID, int> lineOf;
        int skipped = 0;
        int lineNo = 0;
        std::string raw;
        while (std::getline(in, raw)) {
            ++lineNo;
            std::string_view line{raw};
            if (lineNo == 1 && line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);

            const auto r = ParseCooldownLine(line);
            if (r.error == CooldownLineError::Blank) continue;
            if (r.error != CooldownLineError::None) {
                if (r.error == CooldownLineError::BadFormID || r.error == CooldownLineError::BadValue)
                    spdlog::warn("[Cooldown] file line {}: {} '{}' -> skipped", lineNo, LineErrorText(r.error),
                                 r.badText);
                else
                    spdlog::warn("[Cooldown] file line {}: {} -> skipped", lineNo, LineErrorText(r.error));
                ++skipped;
                continue;
            }

            const auto* file = FindLoadedPlugin(dh, r.plugin);
            if (!file) {
                spdlog::warn("[Cooldown] file line {}: plugin '{}' not loaded -> skipped", lineNo, r.plugin);
                ++skipped;
                continue;
            }

            auto* form = dh->LookupForm(r.localID, file->GetFilename());
            const auto* spell = form ? form->As<RE::SpellItem>() : nullptr;
            if (!spell) {
                spdlog::warn("[Cooldown] file line {}: {}|{:08X} is not a spell -> skipped", lineNo, r.plugin,
                             r.localID);
                ++skipped;
                continue;
            }
            if (CooldownTypeIndex(DetectSpellType(spell)) < 0) {
                spdlog::warn("[Cooldown] file line {}: {}|{:08X} is a power or shout -> skipped", lineNo, r.plugin,
                             r.localID);
                ++skipped;
                continue;
            }

            float secs = r.secs;
            if (const float clamped = ClampSpellCooldownSecs(secs); clamped != secs) {
                spdlog::warn("[Cooldown] file line {}: value {} out of range -> {}", lineNo, secs, clamped);
                secs = clamped;
            }

            const RE::FormID id = spell->GetFormID();
            if (const auto it = lineOf.find(id); it != lineOf.end()) {
                spdlog::warn("[Cooldown] file line {}: {}|{:08X} repeated (line {}) -> last value kept", lineNo,
                             r.plugin, r.localID, it->second);
            }
            lineOf[id] = lineNo;
            _byForm[id] = secs;
        }

        spdlog::info("[Cooldown] file: {} spell cooldown(s) loaded, {} line(s) skipped ({})", _byForm.size(), skipped,
                     path.string());
    }
}
