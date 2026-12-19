#include "Config/Config.h"

#include <SimpleIni.h>

#include <algorithm>
#include <format>
#include <string>
#include <utility>

#include "PCH.h"
#include "Shared/ConfigPath.h"
#include "Shared/InputConstants.h"

using namespace std::string_literals;

namespace {

    int _getInt(CSimpleIniA const& ini, const char* sec, const char* k, int defVal) {
        const char* v = ini.GetValue(sec, k, nullptr);
        if (!v) return defVal;
        char* end = nullptr;
        const long r = std::strtol(v, &end, 10);
        if (!end || end == v) return defVal;
        return static_cast<int>(r);
    }

    bool _getBool(CSimpleIniA const& ini, const char* sec, const char* k, bool defVal) {
        const char* v = ini.GetValue(sec, k, nullptr);
        if (!v) return defVal;
        return (_stricmp(v, "true") == 0 || std::strcmp(v, "1") == 0);
    }

    const char* _modeToStr(IntegratedMagic::ActivationMode m) {
        using enum IntegratedMagic::ActivationMode;
        switch (m) {
            case Press:
                return "Press";
            case Automatic:
                return "Automatic";
            case Hold:
            default:
                return "Hold";
        }
    }

    IntegratedMagic::ActivationMode _modeFromStr(const char* v) {
        using enum IntegratedMagic::ActivationMode;
        if (!v) return Hold;
        if (_stricmp(v, "Press") == 0) return Press;
        if (_stricmp(v, "Automatic") == 0) return Automatic;
        return Hold;
    }

    void _loadInput(CSimpleIniA const& ini, const char* sec, IntegratedMagic::InputConfig& out) {
        out.KeyboardScanCode1.store(_getInt(ini, sec, "KeyboardScanCode1", -1), std::memory_order_relaxed);
        out.KeyboardScanCode2.store(_getInt(ini, sec, "KeyboardScanCode2", -1), std::memory_order_relaxed);
        out.KeyboardScanCode3.store(_getInt(ini, sec, "KeyboardScanCode3", -1), std::memory_order_relaxed);
        out.GamepadButton1.store(_getInt(ini, sec, "GamepadButton1", -1), std::memory_order_relaxed);
        out.GamepadButton2.store(_getInt(ini, sec, "GamepadButton2", -1), std::memory_order_relaxed);
        out.GamepadButton3.store(_getInt(ini, sec, "GamepadButton3", -1), std::memory_order_relaxed);
    }

    void _saveInput(CSimpleIniA& ini, const char* sec, const IntegratedMagic::InputConfig& in) {
        ini.SetLongValue(sec, "KeyboardScanCode1", in.KeyboardScanCode1.load(std::memory_order_relaxed));
        ini.SetLongValue(sec, "KeyboardScanCode2", in.KeyboardScanCode2.load(std::memory_order_relaxed));
        ini.SetLongValue(sec, "KeyboardScanCode3", in.KeyboardScanCode3.load(std::memory_order_relaxed));
        ini.SetLongValue(sec, "GamepadButton1", in.GamepadButton1.load(std::memory_order_relaxed));
        ini.SetLongValue(sec, "GamepadButton2", in.GamepadButton2.load(std::memory_order_relaxed));
        ini.SetLongValue(sec, "GamepadButton3", in.GamepadButton3.load(std::memory_order_relaxed));
    }

    struct SpellTypeEntry {
        IntegratedMagic::SpellType type;
        const char* modeKey;
        const char* aaKey;
    };

    constexpr std::array kSpellTypeEntries{
        SpellTypeEntry{IntegratedMagic::SpellType::Concentration, "ConcentrationMode", "ConcentrationAutoAttack"},
        SpellTypeEntry{IntegratedMagic::SpellType::Cast, "CastMode", "CastAutoAttack"},
        SpellTypeEntry{IntegratedMagic::SpellType::Bound, "BoundMode", "BoundAutoAttack"},
        SpellTypeEntry{IntegratedMagic::SpellType::Power, "PowerMode", "PowerAutoAttack"},
        SpellTypeEntry{IntegratedMagic::SpellType::Shout, "ShoutMode", "ShoutAutoAttack"},
    };

    struct HudFlagEntry {
        IntegratedMagic::HudVisibilityFlag flag;
        const char* key;
    };

    constexpr std::array kHudFlagEntries{
        HudFlagEntry{IntegratedMagic::HudVisibilityFlag::Always, "HudShowAlways"},
        HudFlagEntry{IntegratedMagic::HudVisibilityFlag::SlotActive, "HudShowOnSlotActive"},
        HudFlagEntry{IntegratedMagic::HudVisibilityFlag::InCombat, "HudShowInCombat"},
        HudFlagEntry{IntegratedMagic::HudVisibilityFlag::WeaponDrawn, "HudShowWeaponDrawn"},
    };

    // [SpellCooldowns] key of a table cell: <Type>_<Level>, for example Cast_Adept (spec 012).
    std::string _cooldownKey(std::size_t type, std::size_t level) {
        return std::format("{}_{}", IntegratedMagic::CooldownTypeName(static_cast<int>(type)),
                           IntegratedMagic::SpellLevelName(static_cast<IntegratedMagic::SpellLevel>(level)));
    }

    // Modifier keys (spec 022, contracts/config-files.md §1). `prefix` is "Keyboard" or "Gamepad".
    std::string _modKey(const char* prefix, std::size_t n, const char* suffix) {
        return std::format("{}Modifier{}{}", prefix, n + 1, suffix);
    }

    // Reads the four modifiers of one device. Returns false when none of its KeyboardModifierN / GamepadModifierN keys
    // exists, so the caller can migrate the old position key.
    bool _loadModifiers(CSimpleIniA const& ini, bool isKb,
                        std::array<IntegratedMagic::Config::ModifierBinding, IntegratedMagic::Config::kMaxModifiers>& out) {
        const char* prefix = isKb ? "Keyboard" : "Gamepad";
        const int maxCode = isKb ? kMaxCode - 1 : 15;
        bool anyKey = false;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const auto codeKey = _modKey(prefix, i, "");
            if (ini.GetValue("Modifier", codeKey.c_str(), nullptr)) anyKey = true;

            auto& m = out[i];
            m.code = _getInt(ini, "Modifier", codeKey.c_str(), -1);
            m.rangeStart = _getInt(ini, "Modifier", _modKey(prefix, i, "Start").c_str(), -1);
            m.rangeEnd = _getInt(ini, "Modifier", _modKey(prefix, i, "End").c_str(), -1);

            if (m.code < 0 || m.code > maxCode) m.code = -1;
            if (m.rangeStart < 0) {
                m.rangeStart = -1;
                m.rangeEnd = -1;
            } else if (m.rangeStart > m.rangeEnd ||
                       m.rangeStart >= static_cast<int>(IntegratedMagic::Config::kMaxSlots)) {
                spdlog::warn("[Input] Modifier {}{}: invalid range {}-{} -> whole HUD", isKb ? "kb" : "gp", i + 1,
                             m.rangeStart, m.rangeEnd);
                m.rangeStart = -1;
                m.rangeEnd = -1;
            }
            if (m.code < 0) m = {};
        }
        return anyKey;
    }

    void _saveModifiers(CSimpleIniA& ini, bool isKb,
                        const std::array<IntegratedMagic::Config::ModifierBinding, IntegratedMagic::Config::kMaxModifiers>& in) {
        const char* prefix = isKb ? "Keyboard" : "Gamepad";
        for (std::size_t i = 0; i < in.size(); ++i) {
            const auto& m = in[i];
            ini.SetLongValue("Modifier", _modKey(prefix, i, "").c_str(), m.code);
            ini.SetLongValue("Modifier", _modKey(prefix, i, "Start").c_str(), m.rangeStart);
            ini.SetLongValue("Modifier", _modKey(prefix, i, "End").c_str(), m.rangeEnd);
        }
    }

    using FieldPtr = std::atomic<int> IntegratedMagic::InputConfig::*;
    constexpr FieldPtr GetInputField(int pos, bool isKb) noexcept {
        if (isKb) {
            if (pos == 1) return &IntegratedMagic::InputConfig::KeyboardScanCode1;
            if (pos == 2) return &IntegratedMagic::InputConfig::KeyboardScanCode2;
            return &IntegratedMagic::InputConfig::KeyboardScanCode3;
        }

        if (pos == 1) return &IntegratedMagic::InputConfig::GamepadButton1;
        if (pos == 2) return &IntegratedMagic::InputConfig::GamepadButton2;
        return &IntegratedMagic::InputConfig::GamepadButton3;
    }
}

IntegratedMagic::MagicConfig::MagicConfig() {
    using enum IntegratedMagic::SpellType;
    using enum IntegratedMagic::ActivationMode;
    spellTypeDefaults[static_cast<int>(std::to_underlying(Concentration))] = {Hold, true};
    spellTypeDefaults[static_cast<int>(std::to_underlying(Cast))] = {Automatic, true};
    spellTypeDefaults[static_cast<int>(std::to_underlying(Bound))] = {Press, false};
    spellTypeDefaults[static_cast<int>(std::to_underlying(Power))] = {Automatic, false};
    spellTypeDefaults[static_cast<int>(std::to_underlying(Shout))] = {Hold, true};
    spellTypeDefaults[static_cast<int>(std::to_underlying(Unknown))] = {Hold, true};
}

std::filesystem::path IntegratedMagic::MagicConfig::IniPath() { return GetThisDllDir() / "IntegratedMagic.ini"; }

std::uint32_t IntegratedMagic::MagicConfig::SlotCount() const noexcept {
    auto v = slotCount.load(std::memory_order_relaxed);
    if (v < 1u) v = 1u;
    if (v > IntegratedMagic::Config::kMaxSlots) v = IntegratedMagic::Config::kMaxSlots;
    return v;
}

void IntegratedMagic::MagicConfig::Load() {
    CSimpleIniA ini;
    ini.SetUnicode();
    if (const auto path = IniPath(); ini.LoadFile(path.string().c_str()) < 0) return;

    const int raw = _getInt(ini, "General", "SlotCount", 4);
    std::uint32_t v = (raw < 1) ? 1u : static_cast<std::uint32_t>(raw);
    if (v > IntegratedMagic::Config::kMaxSlots) v = IntegratedMagic::Config::kMaxSlots;
    slotCount.store(v, std::memory_order_relaxed);

    std::byte flags{0};
    for (const auto& e : kHudFlagEntries) {
        if (_getBool(ini, "General", e.key, false)) {
            flags |= static_cast<std::byte>(std::to_underlying(e.flag));
        }
    }
    hudVisibilityFlags = flags;

    {
        const char* rawLang = ini.GetValue("General", "Language", nullptr);
        std::string lang = rawLang ? rawLang : "";
        constexpr std::string_view kSpace = " \t\r\n";
        const auto b = lang.find_first_not_of(kSpace);
        lang = (b == std::string::npos) ? std::string{} : lang.substr(b, lang.find_last_not_of(kSpace) - b + 1);
        std::ranges::transform(lang, lang.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        languageSaved = !lang.empty();
        language = lang.empty() ? std::string{"en"} : lang;
    }

    const auto n = SlotCount();
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto sec = std::format("Magic{}", i + 1);
        _loadInput(ini, sec.c_str(), slotInput[i]);
    }
    _loadInput(ini, "HudPopup", hudPopupInput);

    skipEquipAnimationPatch = _getBool(ini, "Patches", "SkipEquipAnimationPatch", false);
    skipEquipAnimationOnReturnPatch = _getBool(ini, "Patches", "SkipEquipAnimationOnReturn", false);
    requireExclusiveHotkeyPatch = _getBool(ini, "Patches", "RequireExclusiveHotkeyPatch", false);
    pressBothAtSamePatch = _getBool(ini, "Patches", "PressBothAtSamePatch", false);
    skipChannelingPatch = _getBool(ini, "Patches", "SkipChannelingPatch", false);
    spellCooldownsPatch = _getBool(ini, "Patches", "SpellCooldownsPatch", false);
    separateShoutCooldownsPatch = _getBool(ini, "Patches", "SeparateShoutCooldownsPatch", false);
    requireWeaponDrawnPatch = _getBool(ini, "Patches", "RequireWeaponDrawnPatch", false);

    // Modifiers (spec 022, research R4). The new keys win; without them, the old position key of 1.7.2 and earlier
    // becomes one whole-HUD modifier with slot 1's key at that position, so an existing setup behaves the same. Save
    // deletes the old keys, so this runs once. Slot combos saved by older versions still hold that key in every slot;
    // the hotkey cache counts it only as the modifier (contracts/input-gating.md §1).
    const auto migrate = [&](bool isKb, auto& mods) {
        const int pos = _getInt(ini, "Modifier", isKb ? "KeyboardPosition" : "GamepadPosition", 0);
        if (pos < 1 || pos > 3) return;
        const int code = (slotInput[0].*GetInputField(pos, isKb)).load(std::memory_order_relaxed);
        if (code < 0) return;
        mods = {};
        mods[0] = {code, -1, -1};
        spdlog::info("[Input] Modifier migrated: {} position={} -> code={} whole HUD", isKb ? "kb" : "gp", pos, code);
    };
    if (!_loadModifiers(ini, true, modifierKeyboard)) migrate(true, modifierKeyboard);
    if (!_loadModifiers(ini, false, modifierGamepad)) migrate(false, modifierGamepad);

    constexpr const char* sec = "SpellTypeDefaults";
    for (const auto& e : kSpellTypeEntries) {
        auto& d = spellTypeDefaults[static_cast<int>(std::to_underlying(e.type))];
        d.mode = _modeFromStr(ini.GetValue(sec, e.modeKey, _modeToStr(d.mode)));
        d.autoAttack = _getBool(ini, sec, e.aaKey, d.autoAttack);
    }

    for (std::size_t t = 0; t < IntegratedMagic::kCooldownTypeCount; ++t) {
        for (std::size_t l = 0; l < IntegratedMagic::kSpellLevelCount; ++l) {
            const auto key = _cooldownKey(t, l);
            spellCooldownSecs[t][l] = IntegratedMagic::NormalizeSpellCooldownSecs(static_cast<float>(
                ini.GetDoubleValue("SpellCooldowns", key.c_str(), IntegratedMagic::kDefaultSpellCooldownSecs[t][l])));
        }
    }
}

void IntegratedMagic::MagicConfig::Save() const {
    CSimpleIniA ini;
    ini.SetUnicode();
    const auto path = IniPath();
    ini.LoadFile(path.string().c_str());

    const auto n = SlotCount();
    ini.SetLongValue("General", "SlotCount", static_cast<long>(n));

    for (const auto& e : kHudFlagEntries) {
        ini.SetBoolValue("General", e.key, HudFlagSet(e.flag));
    }
    ini.SetValue("General", "Language", language.c_str());

    for (std::uint32_t i = 0; i < n; ++i) {
        const auto sec = std::format("Magic{}", i + 1);
        _saveInput(ini, sec.c_str(), slotInput[i]);
    }
    _saveInput(ini, "HudPopup", hudPopupInput);

    ini.SetBoolValue("Patches", "SkipEquipAnimationPatch", skipEquipAnimationPatch);
    ini.SetBoolValue("Patches", "SkipEquipAnimationOnReturn", skipEquipAnimationOnReturnPatch);
    ini.SetBoolValue("Patches", "RequireExclusiveHotkeyPatch", requireExclusiveHotkeyPatch);
    ini.SetBoolValue("Patches", "PressBothAtSamePatch", pressBothAtSamePatch);
    ini.SetBoolValue("Patches", "SkipChannelingPatch", skipChannelingPatch);
    ini.SetBoolValue("Patches", "SpellCooldownsPatch", spellCooldownsPatch);
    ini.SetBoolValue("Patches", "SeparateShoutCooldownsPatch", separateShoutCooldownsPatch);
    ini.SetBoolValue("Patches", "RequireWeaponDrawnPatch", requireWeaponDrawnPatch);

    _saveModifiers(ini, true, modifierKeyboard);
    _saveModifiers(ini, false, modifierGamepad);
    ini.Delete("Modifier", "KeyboardPosition");
    ini.Delete("Modifier", "GamepadPosition");

    constexpr const char* sec = "SpellTypeDefaults";
    for (const auto& e : kSpellTypeEntries) {
        const auto& d = spellTypeDefaults[static_cast<int>(std::to_underlying(e.type))];
        ini.SetValue(sec, e.modeKey, _modeToStr(d.mode));
        ini.SetBoolValue(sec, e.aaKey, d.autoAttack);
    }

    for (std::size_t t = 0; t < IntegratedMagic::kCooldownTypeCount; ++t) {
        for (std::size_t l = 0; l < IntegratedMagic::kSpellLevelCount; ++l) {
            const auto key = _cooldownKey(t, l);
            ini.SetDoubleValue("SpellCooldowns", key.c_str(), static_cast<double>(spellCooldownSecs[t][l]));
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    ini.SaveFile(path.string().c_str());
}

void IntegratedMagic::MagicConfig::SaveLanguage() const {
    CSimpleIniA ini;
    ini.SetUnicode();
    const auto path = IniPath();
    ini.LoadFile(path.string().c_str());
    ini.SetValue("General", "Language", language.c_str());
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    ini.SaveFile(path.string().c_str());
}

IntegratedMagic::MagicConfig& IntegratedMagic::GetMagicConfig() {
    static MagicConfig g{};  // NOSONAR
    return g;
}
