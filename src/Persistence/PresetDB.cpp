#include "Persistence/PresetDB.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <system_error>
#include <unordered_set>

#include "Config/Config.h"
#include "Config/ConfigAdapter.h"
#include "Config/Limits.h"
#include "Persistence/SpellSettingsDB.h"
#include "Persistence/StableKey.h"
#include "Shared/ConfigPath.h"
#include "Shared/InputConstants.h"

namespace IntegratedMagic {

    namespace {
        constexpr int kMaxGamepadCode = 15;
        constexpr std::string_view kForbidden = "<>:\"/\\|?*";
        constexpr std::array<std::string_view, 4> kLayoutNames{"Circular", "Horizontal", "Vertical", "Grid"};

        std::filesystem::path Utf8Path(std::string_view s) {
            return std::filesystem::path{std::u8string{reinterpret_cast<const char8_t*>(s.data()), s.size()}};
        }

        std::string Utf8String(const std::filesystem::path& p) {
            const auto u8 = p.u8string();
            return std::string{reinterpret_cast<const char*>(u8.data()), u8.size()};
        }

        std::string AsciiLower(std::string_view s) {
            std::string out{s};
            for (auto& c : out)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return out;
        }

        std::size_t CodePoints(std::string_view s) {
            return static_cast<std::size_t>(
                std::ranges::count_if(s, [](char c) { return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u; }));
        }

        const char* ModeName(ActivationMode m) {
            switch (m) {
                case ActivationMode::Press:
                    return "Press";
                case ActivationMode::Automatic:
                    return "Automatic";
                case ActivationMode::Hold:
                default:
                    return "Hold";
            }
        }

        ActivationMode ModeFromName(std::string_view s) {
            const auto l = AsciiLower(s);
            if (l == "press") return ActivationMode::Press;
            if (l == "automatic") return ActivationMode::Automatic;
            return ActivationMode::Hold;
        }

        HudLayoutType LayoutFromName(std::string_view s) {
            const auto l = AsciiLower(s);
            for (std::size_t i = 0; i < kLayoutNames.size(); ++i)
                if (l == AsciiLower(kLayoutNames[i])) return static_cast<HudLayoutType>(i);
            return HudLayoutType::Circular;
        }

        std::string_view LayoutName(HudLayoutType t) {
            const auto i = static_cast<std::size_t>(t);
            return i < kLayoutNames.size() ? kLayoutNames[i] : kLayoutNames[0];
        }

        int ReadCode(const nlohmann::json& v, int maxCode) {
            if (!v.is_number_integer()) return -1;
            const auto c = v.get<int>();
            return (c < 0 || c > maxCode) ? -1 : c;
        }

        std::string ReadString(const nlohmann::json& obj, const char* key) {
            const auto it = obj.find(key);
            return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string{};
        }

        // The Config.cpp rules for [Modifier] (contracts/config-files.md §1): bad code -> unused, bad range -> whole HUD.
        std::vector<Config::ModifierBinding> ReadModifiers(const nlohmann::json& arr, int maxCode) {
            std::vector<Config::ModifierBinding> out;
            if (!arr.is_array()) return out;
            for (const auto& e : arr) {
                if (out.size() >= Config::kMaxModifiers) break;
                if (!e.is_object()) continue;
                Config::ModifierBinding m;
                m.code = ReadCode(e.value("code", nlohmann::json{}), maxCode);
                if (m.code < 0) continue;
                const auto start = e.value("start", nlohmann::json{});
                const auto end = e.value("end", nlohmann::json{});
                m.rangeStart = start.is_number_integer() ? start.get<int>() : -1;
                m.rangeEnd = end.is_number_integer() ? end.get<int>() : -1;
                if (m.rangeStart < 0 || m.rangeStart > m.rangeEnd ||
                    m.rangeStart >= static_cast<int>(Config::kMaxSlots)) {
                    m.rangeStart = -1;
                    m.rangeEnd = -1;
                }
                out.push_back(m);
            }
            return out;
        }

        nlohmann::json WriteModifiers(const std::vector<Config::ModifierBinding>& mods) {
            auto arr = nlohmann::json::array();
            for (const auto& m : mods)
                if (m.Used()) arr.push_back({{"code", m.code}, {"start", m.rangeStart}, {"end", m.rangeEnd}});
            return arr;
        }

        bool ReadFileText(const std::filesystem::path& path, std::string& out) {
            std::ifstream f(path, std::ios::binary);
            if (!f.good()) return false;
            out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            return true;
        }

        PresetError Parse(const std::string& text, std::string_view name, PresetData& out) {
            auto j = nlohmann::json::parse(text, nullptr, false);
            if (j.is_discarded() || !j.is_object()) return PresetError::Unreadable;

            PresetData d;
            d.name = std::string{name};
            const auto version = j.value("formatVersion", nlohmann::json{});
            if (!version.is_number_integer()) return PresetError::Unreadable;
            d.formatVersion = version.get<int>();
            if (d.formatVersion > PresetData::kFormatVersion) return PresetError::NewerVersion;

            const auto count = j.value("slotCount", nlohmann::json{});
            const auto rawCount = count.is_number_integer() ? count.get<std::int64_t>() : 0;
            d.slotCount = static_cast<std::uint32_t>(std::clamp<std::int64_t>(rawCount, 1, Config::kMaxSlots));
            const auto n = static_cast<std::size_t>(d.slotCount);

            d.hotkeys.resize(n);
            if (const auto it = j.find("hotkeys"); it != j.end() && it->is_array()) {
                for (std::size_t i = 0; i < n && i < it->size(); ++i) {
                    const auto& e = (*it)[i];
                    if (!e.is_object()) continue;
                    const auto kb = e.value("kb", nlohmann::json::array());
                    const auto gp = e.value("gp", nlohmann::json::array());
                    for (std::size_t k = 0; k < 3; ++k) {
                        if (kb.is_array() && k < kb.size()) d.hotkeys[i].kb[k] = ReadCode(kb[k], kMaxCode - 1);
                        if (gp.is_array() && k < gp.size()) d.hotkeys[i].gp[k] = ReadCode(gp[k], kMaxGamepadCode);
                    }
                }
            }

            if (const auto it = j.find("modifiers"); it != j.end() && it->is_object()) {
                d.modKb = ReadModifiers(it->value("kb", nlohmann::json{}), kMaxCode - 1);
                d.modGp = ReadModifiers(it->value("gp", nlohmann::json{}), kMaxGamepadCode);
            }

            if (const auto it = j.find("layout"); it != j.end() && it->is_object()) {
                d.hudLayout = LayoutFromName(ReadString(*it, "hudLayout"));
                const auto cols = it->value("gridColumns", nlohmann::json{});
                if (cols.is_number_integer())
                    d.gridColumns = std::clamp(cols.get<int>(), 1, static_cast<int>(Config::kMaxSlots));
            }

            d.styleIni = ReadString(j, "styleIni");

            d.slots.resize(n);
            if (const auto it = j.find("slots"); it != j.end() && it->is_array()) {
                for (std::size_t i = 0; i < n && i < it->size(); ++i) {
                    const auto& e = (*it)[i];
                    if (!e.is_object()) continue;
                    d.slots[i] = {ReadString(e, "left"), ReadString(e, "right"), ReadString(e, "shout")};
                }
            }

            if (const auto it = j.find("spellSettings"); it != j.end() && it->is_object()) {
                for (const auto& [key, v] : it->items()) {
                    if (key.empty() || !v.is_object()) continue;
                    PresetData::SpellEntry s;
                    s.mode = ModeFromName(ReadString(v, "mode"));
                    const auto aa = v.value("autoAttack", nlohmann::json{});
                    s.autoAttack = aa.is_boolean() ? aa.get<bool>() : true;
                    d.spellSettings.emplace_back(key, s);
                }
            }

            if (const auto it = j.find("autoSwitch"); it != j.end() && it->is_object()) {
                const auto en = it->value("enabled", nlohmann::json{});
                d.autoSwitch.enabled = en.is_boolean() && en.get<bool>();
                if (const auto stance = StanceFromString(ReadString(*it, "stance")))
                    d.autoSwitch.stance = *stance;
                else
                    d.autoSwitch.enabled = false;
            }

            out = std::move(d);
            return PresetError::None;
        }

        nlohmann::json ToJson(const PresetData& d) {
            const auto n = static_cast<std::size_t>(d.slotCount);
            auto hotkeys = nlohmann::json::array();
            auto slots = nlohmann::json::array();
            for (std::size_t i = 0; i < n; ++i) {
                const auto hk = i < d.hotkeys.size() ? d.hotkeys[i] : PresetData::Hotkeys{};
                hotkeys.push_back({{"kb", hk.kb}, {"gp", hk.gp}});
                const auto sl = i < d.slots.size() ? d.slots[i] : PresetData::Slot{};
                slots.push_back({{"left", sl.left}, {"right", sl.right}, {"shout", sl.shout}});
            }
            auto spells = nlohmann::json::object();
            for (const auto& [key, s] : d.spellSettings)
                spells[key] = {{"mode", ModeName(s.mode)}, {"autoAttack", s.autoAttack}};

            nlohmann::json j;
            j["formatVersion"] = PresetData::kFormatVersion;
            j["name"] = d.name;
            j["slotCount"] = d.slotCount;
            j["hotkeys"] = std::move(hotkeys);
            j["modifiers"] = {{"kb", WriteModifiers(d.modKb)}, {"gp", WriteModifiers(d.modGp)}};
            j["layout"] = {{"hudLayout", LayoutName(d.hudLayout)}, {"gridColumns", d.gridColumns}};
            j["styleIni"] = d.styleIni;
            j["slots"] = std::move(slots);
            j["spellSettings"] = std::move(spells);
            j["autoSwitch"] = {{"enabled", d.autoSwitch.enabled}, {"stance", ToString(d.autoSwitch.stance)}};
            return j;
        }
    }

    PresetDB& PresetDB::Get() {
        static PresetDB inst;  // NOSONAR
        return inst;
    }

    std::filesystem::path PresetDB::PresetsDir() { return GetThisDllDir() / "IntegratedMagics" / "Presets"; }

    std::filesystem::path PresetDB::PathOf(std::string_view name) {
        return PresetsDir() / Utf8Path(std::string{name} + ".json");
    }

    PresetNameCheck PresetDB::ValidateName(std::string_view raw, std::string& out) {
        std::string_view s = raw;
        while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.remove_suffix(1);
        out = std::string{s};
        if (s.empty()) return PresetNameCheck::Empty;
        if (CodePoints(s) > kMaxNameChars) return PresetNameCheck::TooLong;
        for (const char c : s) {
            const auto u = static_cast<unsigned char>(c);
            if (u < 0x20 || u == 0x7F || kForbidden.find(c) != std::string_view::npos) return PresetNameCheck::BadChar;
        }
        return PresetNameCheck::Ok;
    }

    std::vector<std::string> PresetDB::List() const {
        std::vector<std::string> out;
        std::error_code ec;
        const auto dir = PresetsDir();
        if (!std::filesystem::is_directory(dir, ec)) return out;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (AsciiLower(Utf8String(entry.path().extension())) != ".json") continue;
            if (auto stem = Utf8String(entry.path().stem()); !stem.empty()) out.push_back(std::move(stem));
        }
        std::ranges::sort(out, [](const std::string& a, const std::string& b) {
            const auto la = AsciiLower(a);
            const auto lb = AsciiLower(b);
            return la != lb ? la < lb : a < b;
        });
        return out;
    }

    std::optional<std::string> PresetDB::FindExisting(std::string_view name) const {
        const auto wanted = AsciiLower(name);
        for (auto& existing : List())
            if (AsciiLower(existing) == wanted) return existing;
        return std::nullopt;
    }

    PresetError PresetDB::Load(std::string_view name, PresetData& out) const {
        std::string text;
        const auto path = PathOf(name);
        if (!ReadFileText(path, text)) return PresetError::NotFound;
        const auto err = Parse(text, name, out);
        if (err == PresetError::Unreadable)
            spdlog::warn("[Preset] unreadable preset file: {}", Utf8String(path));
        else if (err == PresetError::NewerVersion)
            spdlog::warn("[Preset] preset file from a newer version (format above {}): {}", PresetData::kFormatVersion,
                         Utf8String(path));
        return err;
    }

    PresetError PresetDB::Save(const PresetData& data) {
        std::string name;
        if (ValidateName(data.name, name) != PresetNameCheck::Ok) return PresetError::BadName;

        PresetData copy = data;
        copy.name = name;
        std::error_code ec;
        std::filesystem::create_directories(PresetsDir(), ec);

        // A preset of the same name in another case is replaced, and the file takes the new case.
        if (const auto existing = FindExisting(name); existing && *existing != name)
            std::filesystem::remove(PathOf(*existing), ec);

        const auto path = PathOf(name);
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f.good()) {
                spdlog::warn("[Preset] cannot write {}", Utf8String(tmp));
                return PresetError::WriteFailed;
            }
            f << ToJson(copy).dump(2);
            if (!f.good()) return PresetError::WriteFailed;
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            spdlog::warn("[Preset] cannot write {} ({})", Utf8String(path), ec.message());
            std::filesystem::remove(tmp, ec);
            return PresetError::WriteFailed;
        }
        MAGIC_DEBUG_LOG("[Preset] saved '{}' slots={}", name, copy.slotCount);
        RebuildAutoSwitchIndex();
        return PresetError::None;
    }

    bool PresetDB::Delete(std::string_view name) {
        std::error_code ec;
        const bool removed = std::filesystem::remove(PathOf(name), ec);
        MAGIC_DEBUG_LOG("[Preset] deleted '{}' -> {}", name, removed);
        // Its auto-switch setting in the loaded save goes with it.
        std::erase_if(_bindings, [&](const AutoSwitchBinding& b) { return (AsciiLower(b.preset) == AsciiLower(name)); });
        RebuildAutoSwitchIndex();
        return removed;
    }

    PresetData PresetDB::CaptureCurrent(std::string name) {
        PresetData d;
        d.name = std::move(name);

        const auto& cfg = GetMagicConfig();
        d.slotCount = cfg.SlotCount();
        const auto n = static_cast<std::size_t>(d.slotCount);
        d.hotkeys.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& ic = cfg.slotInput[i];
            d.hotkeys[i].kb = {ic.KeyboardScanCode1.load(), ic.KeyboardScanCode2.load(), ic.KeyboardScanCode3.load()};
            d.hotkeys[i].gp = {ic.GamepadButton1.load(), ic.GamepadButton2.load(), ic.GamepadButton3.load()};
        }
        for (const auto& m : cfg.modifierKeyboard)
            if (m.Used()) d.modKb.push_back(m);
        for (const auto& m : cfg.modifierGamepad)
            if (m.Used()) d.modGp.push_back(m);

        const auto& style = StyleConfig::Get();
        d.hudLayout = style.hudLayout == HudLayoutType::Follow ? HudLayoutType::Circular : style.hudLayout;
        d.gridColumns = style.gridColumns;
        if (!ReadFileText(StyleConfig::IniPath(), d.styleIni)) d.styleIni.clear();

        std::vector<std::uint32_t> left, right, shout;
        Config::MagicConfigAdapter::Get().ReadAllSlots(left, right, shout);
        const auto keyOf = [](const std::vector<std::uint32_t>& v, std::size_t i) {
            if (i >= v.size() || v[i] == 0u) return std::string{};
            return StableKeyOf(RE::TESForm::LookupByID(v[i]));
        };

        d.slots.resize(n);
        std::unordered_set<std::uint32_t> seen;
        auto& db = SpellSettingsDB::Get();
        const auto addSettings = [&](const std::vector<std::uint32_t>& v, std::size_t i, const std::string& key) {
            if (key.empty() || !seen.insert(v[i]).second) return;
            if (const auto s = db.Get(v[i])) d.spellSettings.emplace_back(key, PresetData::SpellEntry{s->mode, s->autoAttack});
        };
        for (std::size_t i = 0; i < n; ++i) {
            auto& slot = d.slots[i];
            slot = {keyOf(left, i), keyOf(right, i), keyOf(shout, i)};
            addSettings(left, i, slot.left);
            addSettings(right, i, slot.right);
            addSettings(shout, i, slot.shout);
        }
        return d;
    }

    void PresetDB::SetSaveAutoSwitch(std::vector<AutoSwitchBinding> bindings) {
        _bindings = std::move(bindings);
        RebuildAutoSwitchIndex();
    }

    std::optional<AutoSwitchBinding> PresetDB::BindingFor(std::string_view name) const {
        for (const auto& b : _bindings)
            if ((AsciiLower(b.preset) == AsciiLower(name))) return b;
        return std::nullopt;
    }

    void PresetDB::SetBinding(std::string_view name, bool enabled, StanceCondition stance) {
        auto it = std::ranges::find_if(_bindings, [&](const AutoSwitchBinding& b) { return (AsciiLower(b.preset) == AsciiLower(name)); });
        if (it == _bindings.end()) {
            _bindings.push_back({std::string{name}, enabled, stance});
        } else {
            it->preset = std::string{name};
            it->enabled = enabled;
            it->stance = stance;
        }
        MAGIC_DEBUG_LOG("[Preset] auto-switch '{}' {} stance={} (this save)", name, enabled ? "on" : "off",
                        ToString(stance));
        RebuildAutoSwitchIndex();
    }

    void PresetDB::RebuildAutoSwitchIndex() {
        _autoSwitch.clear();
        std::size_t unreadable = 0;
        std::vector<AutoSwitchBinding> sorted;
        for (const auto& b : _bindings)
            if (b.enabled) sorted.push_back(b);
        std::ranges::sort(sorted, [](const AutoSwitchBinding& a, const AutoSwitchBinding& b) {
            return AsciiLower(a.preset) < AsciiLower(b.preset);
        });
        for (const auto& binding : sorted) {
            const auto existing = FindExisting(binding.preset);
            if (!existing) {
                MAGIC_DEBUG_LOG("[Preset] auto-switch '{}': preset file not found", binding.preset);
                continue;
            }
            const auto& name = *existing;
            PresetData d;
            if (Load(name, d) != PresetError::None) {
                ++unreadable;
                continue;
            }
            const auto stance = binding.stance;
            if (const auto it = _autoSwitch.find(stance); it != _autoSwitch.end()) {
                spdlog::warn("[Preset] stance {}: '{}' and '{}' both auto-switch, '{}' is used", ToString(stance),
                             it->second.name, name, it->second.name);
                continue;
            }
            _autoSwitch.emplace(stance, std::move(d));
        }
        MAGIC_DEBUG_LOG("[Preset] auto-switch index: {} stance(s), {} unreadable file(s)", _autoSwitch.size(),
                        unreadable);
    }

    const PresetData* PresetDB::AutoSwitchFor(StanceCondition stance) const {
        const auto it = _autoSwitch.find(stance);
        return it != _autoSwitch.end() ? &it->second : nullptr;
    }
}
