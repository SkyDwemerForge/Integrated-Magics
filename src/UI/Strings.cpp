#include "UI/Strings.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <optional>
#include <system_error>
#include <unordered_map>

#include "PCH.h"
#include "Shared/ConfigPath.h"

// Spec 023: language files. Format and logs: specs/023-language-files/contracts/language-file.md.
namespace IntegratedMagic::Strings {
    namespace {
        struct LanguagePack {
            LanguageInfo info;
            std::unordered_map<std::string, std::string> strings;
            std::string glyphText;
            std::vector<char32_t> sampleGlyphs;
        };

        struct LanguageRegistry {
            std::vector<LanguagePack> packs;
            std::vector<LanguageInfo> infos;
            std::optional<std::size_t> active;
            std::uint32_t version{0};
            std::string wantedId;
        };

        LanguageRegistry& Registry() {
            static LanguageRegistry registry;
            return registry;
        }

        std::filesystem::path LanguagesDir() { return GetThisDllDir() / "IntegratedMagics" / "resources" / "languages"; }

        std::string ToLowerAscii(std::string_view s) {
            std::string out{s};
            std::ranges::transform(out, out.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        std::string TrimAscii(std::string_view s) {
            constexpr std::string_view kSpace = " \t\r\n\f\v";
            const auto b = s.find_first_not_of(kSpace);
            if (b == std::string_view::npos) return {};
            const auto e = s.find_last_not_of(kSpace);
            return std::string{s.substr(b, e - b + 1)};
        }

        std::string PathToUtf8(const std::filesystem::path& p) {
            const auto u8 = p.u8string();
            return std::string{reinterpret_cast<const char*>(u8.data()), u8.size()};
        }

        // The first up to 4 non-ASCII code points of a UTF-8 text.
        std::vector<char32_t> FirstNonAsciiCodePoints(std::string_view s, std::size_t max) {
            std::vector<char32_t> out;
            std::size_t i = 0;
            while (i < s.size() && out.size() < max) {
                const auto c = static_cast<unsigned char>(s[i]);
                char32_t cp = 0;
                std::size_t len = 1;
                if (c < 0x80) {
                    ++i;
                    continue;
                }
                if ((c & 0xE0) == 0xC0) {
                    cp = c & 0x1F;
                    len = 2;
                } else if ((c & 0xF0) == 0xE0) {
                    cp = c & 0x0F;
                    len = 3;
                } else if ((c & 0xF8) == 0xF0) {
                    cp = c & 0x07;
                    len = 4;
                } else {
                    ++i;
                    continue;
                }
                if (i + len > s.size()) break;
                bool valid = true;
                for (std::size_t k = 1; k < len; ++k) {
                    const auto cc = static_cast<unsigned char>(s[i + k]);
                    if ((cc & 0xC0) != 0x80) {
                        valid = false;
                        break;
                    }
                    cp = (cp << 6) | (cc & 0x3F);
                }
                if (valid) out.push_back(cp);
                i += valid ? len : 1;
            }
            return out;
        }

        bool ReadFileText(const std::filesystem::path& path, std::string& out) {
            std::ifstream in(path, std::ios::binary);
            if (!in.is_open()) return false;
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
                static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF) {
                out.erase(0, 3);
            }
            return true;
        }

        // Parses one language file; returns nullopt (and logs) when the file is skipped.
        std::optional<LanguagePack> ParseLanguageFile(const std::filesystem::path& path, const std::string& id) {
            const std::string fileName = PathToUtf8(path.filename());
            std::string text;
            if (!ReadFileText(path, text)) {
                spdlog::warn("[Strings] language file skipped: {} (cannot be read)", fileName);
                return std::nullopt;
            }
            const auto doc = nlohmann::json::parse(text, nullptr, false);
            if (doc.is_discarded()) {
                spdlog::warn("[Strings] language file skipped: {} (not valid JSON)", fileName);
                return std::nullopt;
            }
            if (!doc.is_object()) {
                spdlog::warn("[Strings] language file skipped: {} (root not an object)", fileName);
                return std::nullopt;
            }
            const auto stringsIt = doc.find("strings");
            if (stringsIt == doc.end() || !stringsIt->is_object()) {
                spdlog::warn("[Strings] language file skipped: {} (strings missing or not an object)", fileName);
                return std::nullopt;
            }

            if (const auto fv = doc.find("formatVersion"); fv != doc.end() && fv->is_number_integer()) {
                [[maybe_unused]] const auto version = fv->get<std::int64_t>();
                if (version > 1) {
                    MAGIC_DEBUG_LOG("[Strings] {}: formatVersion {} above 1, unknown fields ignored", id, version);
                }
            }

            LanguagePack pack;
            pack.info.id = id;

            if (const auto lang = doc.find("language"); lang != doc.end() && lang->is_string()) {
                pack.info.name = TrimAscii(lang->get<std::string>());
            }
            if (pack.info.name.empty()) pack.info.name = PathToUtf8(path.stem());

            if (const auto font = doc.find("font"); font != doc.end() && font->is_string()) {
                std::string f = TrimAscii(font->get<std::string>());
                if (!f.empty() &&
                    (f.find('/') != std::string::npos || f.find('\\') != std::string::npos ||
                     f.find("..") != std::string::npos)) {
                    spdlog::warn("[Strings] {}: font '{}' ignored (file name only)", id, f);
                    f.clear();
                }
                pack.info.font = std::move(f);
            }

            pack.glyphText = pack.info.name;
            for (const auto& [key, value] : stringsIt->items()) {
                if (key.empty() || !value.is_string()) {
                    MAGIC_DEBUG_LOG("[Strings] {}: key '{}' skipped (not a string)", id, key);
                    continue;
                }
                auto v = value.get<std::string>();
                pack.glyphText += v;
                pack.strings.insert_or_assign(key, std::move(v));
            }
            pack.info.textCount = pack.strings.size();
            pack.sampleGlyphs = FirstNonAsciiCodePoints(pack.info.name, 4);
            return pack;
        }

        void Activate(LanguageRegistry& reg, std::optional<std::size_t> index) {
            reg.active = index;
            ++reg.version;
        }

        std::optional<std::size_t> FindPack(const LanguageRegistry& reg, std::string_view id) {
            for (std::size_t i = 0; i < reg.packs.size(); ++i) {
                if (reg.packs[i].info.id == id) return i;
            }
            return std::nullopt;
        }

        const LanguagePack* ActivePack() {
            const auto& reg = Registry();
            return reg.active ? &reg.packs[*reg.active] : nullptr;
        }
    }

    void LoadLanguages(std::string_view wantedId) {
        auto& reg = Registry();
        reg.packs.clear();
        reg.infos.clear();
        reg.active.reset();

        // The old strings file is never read (FR-017).
        {
            std::error_code ec;
            if (std::filesystem::exists(GetThisDllDir() / "IntegratedMagic_Strings.txt", ec)) {
                spdlog::warn(
                    "[Strings] IntegratedMagic_Strings.txt is no longer read (spec 023): convert it with "
                    "tools/strings_to_language_json.py");
            }
        }

        const auto t0 = std::chrono::steady_clock::now();
        const auto dir = LanguagesDir();

        struct Candidate {
            std::filesystem::path path;
            std::string lowerName;
        };
        std::vector<Candidate> files;
        {
            std::error_code ec;
            if (std::filesystem::is_directory(dir, ec)) {
                for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
                    std::error_code fec;
                    if (!it->is_regular_file(fec)) continue;
                    const auto& p = it->path();
                    if (ToLowerAscii(PathToUtf8(p.extension())) != ".json") continue;
                    files.push_back({p, ToLowerAscii(PathToUtf8(p.filename()))});
                }
            }
        }
        std::ranges::sort(files, {}, &Candidate::lowerName);

        std::size_t skipped = 0;
        std::unordered_map<std::string, std::string> idToFile;
        for (const auto& f : files) {
            const std::string fileName = PathToUtf8(f.path.filename());
            const std::string id = ToLowerAscii(PathToUtf8(f.path.stem()));
            if (const auto dup = idToFile.find(id); dup != idToFile.end()) {
                spdlog::warn("[Strings] language file skipped: {} (same id as {})", fileName, dup->second);
                ++skipped;
                continue;
            }
            auto pack = ParseLanguageFile(f.path, id);
            if (!pack) {
                ++skipped;
                continue;
            }
            idToFile.emplace(id, fileName);
            reg.packs.push_back(std::move(*pack));
        }

        std::ranges::stable_sort(reg.packs, [](const LanguagePack& a, const LanguagePack& b) {
            const bool aEn = a.info.id == "en";
            const bool bEn = b.info.id == "en";
            if (aEn != bEn) return aEn;
            return a.info.id < b.info.id;
        });
        for (const auto& p : reg.packs) {
            MAGIC_DEBUG_LOG("[Strings] language '{}' name='{}' font='{}' texts={}", p.info.id, p.info.name,
                            p.info.font, p.info.textCount);
            reg.infos.push_back(p.info);
        }

        [[maybe_unused]] const auto ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        MAGIC_DEBUG_LOG("[Strings] languages loaded: {} file(s), {} skipped in {:.1f} ms", reg.packs.size(), skipped,
                        ms);

        if (reg.packs.empty()) {
            spdlog::warn("[Strings] no language file in {}: built-in English text", PathToUtf8(dir));
        }

        // The saved choice (FR-010): kept even when not found, and never written back here.
        const std::string wanted = ToLowerAscii(TrimAscii(wantedId));
        reg.wantedId = wanted.empty() ? std::string{"en"} : wanted;
        const auto enIndex = FindPack(reg, "en");
        if (const auto found = FindPack(reg, reg.wantedId)) {
            Activate(reg, found);
            MAGIC_DEBUG_LOG("[Strings] active language: {} ({})", reg.wantedId, wanted.empty() ? "default" : "saved");
        } else if (wanted.empty()) {
            Activate(reg, enIndex);
            MAGIC_DEBUG_LOG("[Strings] active language: {} (default)", enIndex ? "en" : "built-in");
        } else {
            Activate(reg, enIndex);
            spdlog::warn("[Strings] language '{}' not found, using '{}' (saved choice kept)", reg.wantedId,
                         enIndex ? "en" : "built-in");
            MAGIC_DEBUG_LOG("[Strings] active language: {} (fallback)", enIndex ? "en" : "built-in");
        }
    }

    const std::vector<LanguageInfo>& Languages() { return Registry().infos; }

    const LanguageInfo* Active() {
        const auto& reg = Registry();
        return reg.active ? &reg.infos[*reg.active] : nullptr;
    }

    bool SetActive(std::string_view id) {
        auto& reg = Registry();
        const auto found = FindPack(reg, ToLowerAscii(id));
        if (!found) return false;
        reg.wantedId = reg.packs[*found].info.id;
        if (reg.active == found) return true;
        [[maybe_unused]] const std::string old = reg.active ? reg.packs[*reg.active].info.id : std::string{"built-in"};
        Activate(reg, found);
        MAGIC_DEBUG_LOG("[Strings] language switch: {} -> {}", old, reg.packs[*found].info.id);
        return true;
    }

    std::uint32_t Version() { return Registry().version; }

    std::string_view ActiveGlyphText() {
        const auto* p = ActivePack();
        return p ? std::string_view{p->glyphText} : std::string_view{};
    }

    std::span<const char32_t> ActiveSampleGlyphs() {
        const auto* p = ActivePack();
        return p ? std::span<const char32_t>{p->sampleGlyphs} : std::span<const char32_t>{};
    }

    std::string Get(std::string_view key, std::string_view fallback) {
        if (const auto* p = ActivePack()) {
            if (const auto it = p->strings.find(std::string{key}); it != p->strings.end()) return it->second;
        }
        return std::string{fallback};
    }
}
