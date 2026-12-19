#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Config/ModifierBinding.h"
#include "Persistence/AutoSwitchBinding.h"
#include "Config/StyleConfig.h"
#include "Shared/SpellType.h"
#include "Shared/StanceType.h"

namespace IntegratedMagic {

    // One preset (spec 022, data-model §8, file format config-files.md §5). Forms are stable keys
    // ("<plugin>|<8-hex local ID>", "" = empty). Per-spell settings never carry the icon.
    struct PresetData {
        struct Hotkeys {
            std::array<int, 3> kb{-1, -1, -1};
            std::array<int, 3> gp{-1, -1, -1};
        };
        struct Slot {
            std::string left;
            std::string right;
            std::string shout;
        };
        struct SpellEntry {
            ActivationMode mode{ActivationMode::Hold};
            bool autoAttack{true};
        };
        struct AutoSwitch {
            bool enabled{false};
            StanceCondition stance{StanceCondition::Fist};
        };

        static constexpr int kFormatVersion = 1;

        int formatVersion{kFormatVersion};
        std::string name;
        std::uint32_t slotCount{4};
        std::vector<Hotkeys> hotkeys;                 // slotCount entries
        std::vector<Config::ModifierBinding> modKb;  // at most 4
        std::vector<Config::ModifierBinding> modGp;  // at most 4
        HudLayoutType hudLayout{HudLayoutType::Circular};
        int gridColumns{2};
        std::string styleIni;     // the whole styles.ini text (Full import only)
        std::vector<Slot> slots;  // slotCount entries
        std::vector<std::pair<std::string, SpellEntry>> spellSettings;
        AutoSwitch autoSwitch;
    };

    enum class PresetError : std::uint8_t {
        None,
        NotFound,
        NewerVersion,  // formatVersion above PresetData::kFormatVersion
        Unreadable,    // not JSON, or not the §5 shape
        BadName,
        WriteFailed,
    };

    enum class PresetNameCheck : std::uint8_t { Ok, Empty, TooLong, BadChar };

    // File I/O of the presets, main thread only (menu clicks, kDataLoaded). The frame path reads only the in-memory
    // auto-switch index (AutoSwitchFor).
    class PresetDB {
    public:
        static constexpr std::size_t kMaxNameChars = 64;

        static PresetDB& Get();

        // SKSE/Plugins/IntegratedMagics/Presets/, created on the first save.
        [[nodiscard]] static std::filesystem::path PresetsDir();
        // Trims trailing dots and spaces (and leading spaces), then checks 1-64 characters (UTF-8 code points) and
        // no <>:"/\|?* or control character. `out` gets the trimmed name.
        [[nodiscard]] static PresetNameCheck ValidateName(std::string_view raw, std::string& out);

        // Preset names (file stems, UTF-8), sorted case-insensitively.
        [[nodiscard]] std::vector<std::string> List() const;
        // The stored name equal to `name` ignoring case, if any (overwrite check).
        [[nodiscard]] std::optional<std::string> FindExisting(std::string_view name) const;

        [[nodiscard]] PresetError Load(std::string_view name, PresetData& out) const;
        // Writes <name>.json (replacing a preset of the same name in any case), then rebuilds the index.
        [[nodiscard]] PresetError Save(const PresetData& data);
        bool Delete(std::string_view name);

        // The current setup: config, styles.ini text, slots (stable keys), slot forms' mode and auto-attack.
        [[nodiscard]] static PresetData CaptureCurrent(std::string name);

        // The loaded save's auto-switch settings (spec 022 amendment): set at kPostLoadGame (the save's entry in
        // SaveSpells.json), cleared at kNewGame, stored by kSaveGame. Rebuilds the index.
        void SetSaveAutoSwitch(std::vector<AutoSwitchBinding> bindings);
        [[nodiscard]] const std::vector<AutoSwitchBinding>& SaveAutoSwitch() const { return _bindings; }
        // The binding of preset `name` (ignoring case) in the loaded save, if any.
        [[nodiscard]] std::optional<AutoSwitchBinding> BindingFor(std::string_view name) const;
        // The menu's toggle and stance combo: changes the binding in memory (stored with the save) and rebuilds.
        void SetBinding(std::string_view name, bool enabled, StanceCondition stance);

        // stance -> preset with auto-switch on in the loaded save; the first by name wins (warning). Built from the
        // save's bindings (each preset file read here, never on the frame path): at kDataLoaded, at load, after every
        // Save / Delete and binding change.
        void RebuildAutoSwitchIndex();
        [[nodiscard]] const PresetData* AutoSwitchFor(StanceCondition stance) const;

    private:
        PresetDB() = default;

        [[nodiscard]] static std::filesystem::path PathOf(std::string_view name);

        std::map<StanceCondition, PresetData> _autoSwitch;
        std::vector<AutoSwitchBinding> _bindings;
    };
}
