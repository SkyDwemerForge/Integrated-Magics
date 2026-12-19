#pragma once
#include <d3d11.h>

#include <filesystem>
#include <array>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Config/StyleConfig.h"
#include "PCH.h"
#include "Shared/InputConstants.h"
#include "UI/KeyBadge.h"
#include "UI/SvgDecode.h"

namespace IntegratedMagic {

    enum class SpellIconType : std::int32_t {
        spell_default = 0,
        alteration,
        conjuration,
        illusion,
        restoration,
        destruction,
        destruction_fire,
        destruction_frost,
        destruction_shock,
        power,
        shout,
        total
    };

    enum class UiTextureType : std::int32_t { slot_bg = 0, slot_bg_active = 1, slot_bg_empty = 2, total };

    constexpr int kGamepadButtonCount = 16;

    constexpr int kMouseLeftIndex = 256;
    constexpr int kMouseRightIndex = 257;
    constexpr int kMouseMiddleIndex = 258;
    // The blank keycap's cache index. It must be no real key or mouse code: it was 259, which is M4 (KeyBadge::kSide1),
    // so a bound M4 was drawn as a blank keycap (spec 022, research R2).
    constexpr int kBlankKeyIndex = 300;
    static_assert(kBlankKeyIndex >= kMouseButtonBase + 10 && kBlankKeyIndex < kMaxCode,
                  "blank keycap index must not be a real key or mouse code");

    class TextureManager {
    public:
        struct Image {
            ID3D11ShaderResourceView* texture{nullptr};
            std::int32_t width{0};
            std::int32_t height{0};
            int loadedSize{0};
            std::vector<unsigned char> sourcePixels;
            // The part of the texture to draw (spec 022): an atlas sub-icon shares its group's texture and selects its
            // rectangle here. Every icon draw passes them. Plain floats: MENU.cpp cannot include imgui.h for ImVec2.
            float u0{0.f};
            float v0{0.f};
            float u1{1.f};
            float v1{1.f};
            bool valid() const noexcept { return texture != nullptr; }
        };

        // An atlas sub-icon as the editor lists it (spec 022, data-model section 7).
        struct AtlasIconInfo {
            std::string name;
            float u0{0.f}, v0{0.f}, u1{1.f}, v1{1.f};
        };
        enum class AtlasState : std::uint8_t { Indexed, Queued, Ready, Failed };

        static void Init();

        // Recolors spell icons only when an Icons setting changes. The bitmap path is necessary for saturation,
        // which cannot be applied to a textured image through ImGui's single vertex color.
        static void UpdateIconColorGrading();

        static const Image& GetSpellIcon(const RE::SpellItem* spell);
        static const Image& GetIconForForm(RE::FormID formID);
        static const Image& GetIcon(SpellIconType type);
        // The spell's type icon (ClassifySpell -> GetIcon), whatever its own icon: the 2x2 grid's bottom row (spec 022).
        static const Image& GetTypeIcon(const RE::SpellItem* spell);
        static const Image& GetUiTexture(UiTextureType type);

        static const Image& GetGamepadButtonIcon(int buttonIndex, ButtonIconType type);
        static const Image& GetKeyboardIcon(int scancode);

        // Wheeler custom icons (spec 016). Lists Wheeler's icons_custom folder once, at kDataLoaded, and maps each
        // file to the runtime FormID of its spell, shout or power. No image is read here.
        static void IndexWheelerIcons();

        // Queues the Wheeler icon of each form that has one and no unique/ icon (prefetch at kPostLoadGame).
        static void RequestFormIcons(std::span<const RE::FormID> formIDs);

        // Creates the textures of finished Wheeler decodes, at most kMaxIconUploadsPerFrame per call. Once per frame,
        // outside ImGui::NewFrame ... Render.
        static void PumpIconUploads();

        // Icon atlases (spec 022). IndexAtlases lists resources/icons/atlas/ once, at kDataLoaded: <stem>.csv +
        // <stem>.dds, text only. A group's DDS is read by IconDecodeWorker on first use (RequestAtlasGroup) and
        // uploaded by PumpIconUploads; a failed group is never retried in the session.
        static void IndexAtlases();
        // Group stems, sorted, and their icons (empty for an unknown stem).
        [[nodiscard]] static std::vector<std::string> AtlasGroupStems();
        [[nodiscard]] static const std::vector<AtlasIconInfo>& AtlasGroupIcons(std::string_view stem);
        [[nodiscard]] static AtlasState AtlasGroupState(std::string_view stem);
        static void RequestAtlasGroup(std::string_view stem);
        // The texture of a ready group (uv 0..1), for the editor's picker; nullptr until ready.
        [[nodiscard]] static const Image* AtlasGroupTexture(std::string_view stem);

        // A chosen icon key: "type:<stem>" -> Wheeler's type icon <stem>.svg, "atlas:<stem>/<name>" -> the atlas
        // sub-icon (queues its group). nullptr when it does not resolve or its group is not ready yet.
        [[nodiscard]] static const Image* GetChosenIcon(std::string_view key);
        // The spell's type (school, element, power), for the editor's list grouping.
        [[nodiscard]] static SpellIconType SpellTypeOf(const RE::SpellItem* spell) { return ClassifySpell(spell); }
        // Type icon stems ("alteration", ...), for the editor's picker.
        [[nodiscard]] static std::vector<std::string> TypeIconStems();
        // The icon a form shows now (chosen, unique, Wheeler, else its type icon), for the editor's list.
        [[nodiscard]] static const Image& GetFormIcon(const RE::TESForm* form);
        // Drops the FormID -> chosen icon cache (kPostLoadGame): FormIDs of ESL forms may change with the load order.
        static void InvalidateIconChoices();

    private:
        enum class WheelerIconState : std::uint8_t { Queued, Ready, Failed };

        struct WheelerIcon {
            WheelerIconState state{WheelerIconState::Queued};
            Image image;
        };

        static constexpr int kWheelerIconPx = 256;
        // Type icons from Wheeler's icons/ are rasterized at this fixed size, whatever their canvas (spec 021, R2).
        static constexpr int kTypeIconPx = 256;
        static constexpr std::size_t kMaxIconUploadsPerFrame = 4;

        static bool LoadSVG(const char* path, Image& out, int targetSize = 0);
        static bool CreateTextureFromPixels(const DecodedSvg& px, Image& out);

        // The icon order (spec 016, FR-004): unique/ stable, unique/ legacy, then Wheeler (queued on first use).
        // nullptr = the caller's type icon (GetIcon), from Wheeler's icons/ since spec 021. `source`, when given, receives the name of the source for the logs.
        static const Image* FindFormIcon(const RE::TESForm* form, const char** source = nullptr);
        static void QueueWheelerIcon(RE::FormID id);
        static void RefreshIconChoices();

        struct AtlasIcon {
            AtlasIconInfo info;
            Image image;  // shares the group's texture once the group is ready
        };
        struct AtlasGroup {
            std::string ddsPath;
            AtlasState state{AtlasState::Indexed};
            Image atlas;
            std::vector<AtlasIconInfo> infos;
            std::vector<AtlasIcon> icons;  // same order as infos; filled when the group is ready
            std::unordered_map<std::string, std::size_t> byName;  // icon name -> index in infos
        };
        // Stem -> group. std::map with a transparent comparator: node addresses are stable for the returned Images.
        static inline std::map<std::string, AtlasGroup, std::less<>> atlas_groups_;
        static inline std::string atlas_dir_ = R"(.\Data\SKSE\Plugins\IntegratedMagics\resources\icons\atlas)";

        // FormID -> chosen icon key, rebuilt when SpellSettingsDB::IconVersion() changes or after a load.
        static inline std::unordered_map<RE::FormID, std::string> icon_choices_;
        static inline std::uint32_t icon_choices_version_{0};
        static inline bool icon_choices_valid_{false};
        static void ApplyCurrentColorGrading(Image& image);
        static void UpdateImageColorGrading(Image& image, std::uint32_t tintColor, std::uint8_t saturation,
                                            std::uint8_t brightness, float tintStrength);

        // Type icons from Wheeler's icons/, by SpellIconType. fallback_icon_ is its icon_default.svg, the last step of
        // GetIcon (spec 021, data-model section 2).
        static inline std::map<std::int32_t, Image> icons_;
        static inline Image fallback_icon_;

        static inline std::map<std::string, Image> stable_form_icons_;

        static inline std::map<RE::FormID, Image> legacy_formid_icons_;

        static inline std::map<std::int32_t, Image> ui_icons_;

        // Runtime FormID -> Wheeler icon file path. Built at kDataLoaded, read-only afterward.
        static inline std::unordered_map<RE::FormID, std::string> wheeler_index_;

        // One entry per form requested at least once. std::map keeps node addresses stable for the const Image&
        // returned to the drawers.
        static inline std::map<RE::FormID, WheelerIcon> wheeler_icons_;

        static inline std::map<int, Image> xbox_icons_;
        static inline std::map<int, Image> ps_icons_;
        static inline std::map<int, Image> keyboard_icons_;

        // Wheeler's resource folders (spec 021): type icons and hotkey hints. The plugin ships neither any more.
        static inline std::string icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\icons)";
        static inline std::string key_icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\key)";
        static inline std::string spell_icon_dir_ = R"(.\Data\SKSE\Plugins\IntegratedMagics\resources\icons\unique)";
        static inline std::string wheeler_icon_dir_ = R"(.\Data\SKSE\Plugins\wheeler\resources\icons_custom)";
        static inline std::string ui_icon_dir_ = R"(.\Data\SKSE\Plugins\IntegratedMagics\resources\ui)";

        static std::string MakeStableFormKey(const RE::TESForm* form);
        static std::string MakeStableFormKey(std::string_view pluginName, std::uint32_t localFormID);
        static std::string NormalizePluginName(std::string s);
        static std::uint32_t GetLocalFormID(const RE::TESForm* form);
        static std::string GetPluginName(const RE::TESForm* form);
        static void LoadUniqueSpellIcons();

        // Keys are lower-case: Init() looks them up with the lower-cased file name, so a pack may write any case.
        static inline const std::map<std::string, SpellIconType> filename_map_ = {
            {"spell_default.svg", SpellIconType::spell_default},
            {"alteration.svg", SpellIconType::alteration},
            {"conjuration.svg", SpellIconType::conjuration},
            {"illusion.svg", SpellIconType::illusion},
            {"restoration.svg", SpellIconType::restoration},
            {"destruction.svg", SpellIconType::destruction},
            {"destruction_fire.svg", SpellIconType::destruction_fire},
            {"destruction_frost.svg", SpellIconType::destruction_frost},
            {"destruction_shock.svg", SpellIconType::destruction_shock},
            {"power.svg", SpellIconType::power},
            {"shout.svg", SpellIconType::shout},
        };

        static inline const std::map<std::string, UiTextureType> ui_filename_map_ = {
            {"slot_bg.svg", UiTextureType::slot_bg},
            {"slot_bg_active.svg", UiTextureType::slot_bg_active},
            {"slot_bg_empty.svg", UiTextureType::slot_bg_empty},
        };

        // Gamepad hint files in Wheeler's key/, by button index (0-15), each with its candidate names in order.
        // Wheeler ships the Xbox RT as XboxSeriesX_RTsvg.svg; the correct name is tried first (spec 021, R3).
        using HintCandidates = std::array<std::vector<std::string_view>, kGamepadButtonCount>;

        static inline const HintCandidates xbox_filename_map_ = {{
            {"XboxSeriesX_Dpad_Up.svg"},
            {"XboxSeriesX_Dpad_Down.svg"},
            {"XboxSeriesX_Dpad_Left.svg"},
            {"XboxSeriesX_Dpad_Right.svg"},
            {"XboxSeriesX_Menu.svg"},
            {"XboxSeriesX_View.svg"},
            {"XboxSeriesX_Left_Stick_Click.svg"},
            {"XboxSeriesX_Right_Stick_Click.svg"},
            {"XboxSeriesX_LB.svg"},
            {"XboxSeriesX_RB.svg"},
            {"XboxSeriesX_A.svg"},
            {"XboxSeriesX_B.svg"},
            {"XboxSeriesX_X.svg"},
            {"XboxSeriesX_Y.svg"},
            {"XboxSeriesX_LT.svg"},
            {"XboxSeriesX_RT.svg", "XboxSeriesX_RTsvg.svg"},
        }};

        static inline const HintCandidates ps_filename_map_ = {{
            {"PS5_Dpad_Up.svg"},
            {"PS5_Dpad_Down.svg"},
            {"PS5_Dpad_Left.svg"},
            {"PS5_Dpad_Right.svg"},
            {"PS5_Options_Alt.svg"},
            {"PS5_Share_Alt.svg"},
            {"PS5_Left_Stick_Click.svg"},
            {"PS5_Right_Stick_Click.svg"},
            {"PS5_L1.svg"},
            {"PS5_R1.svg"},
            {"PS5_Cross.svg"},
            {"PS5_Circle.svg"},
            {"PS5_Square.svg"},
            {"PS5_Triangle.svg"},
            {"PS5_L2.svg"},
            {"PS5_R2.svg"},
        }};

        static inline const std::map<std::string, int> kb_named_map_ = {

            {"Mouse_Left_Key_Dark.svg", kMouseLeftIndex},
            {"Mouse_Right_Key_Dark.svg", kMouseRightIndex},
            {"Mouse_Middle_Key_Dark.svg", kMouseMiddleIndex},
            // Mouse side buttons: Wheeler has no such keycaps; the mod's package ships these two into Wheeler's key/
            // folder (spec 022, FR-005a).
            {"M4_Key_Dark.svg", KeyBadge::kSide1},
            {"M5_Key_Dark.svg", KeyBadge::kSide2},

            {"Blank_Black_Normal.svg", kBlankKeyIndex},

            {"1_Key_Dark.svg", 0x02},
            {"2_Key_Dark.svg", 0x03},
            {"3_Key_Dark.svg", 0x04},
            {"4_Key_Dark.svg", 0x05},
            {"5_Key_Dark.svg", 0x06},
            {"6_Key_Dark.svg", 0x07},
            {"7_Key_Dark.svg", 0x08},
            {"8_Key_Dark.svg", 0x09},
            {"9_Key_Dark.svg", 0x0A},
            {"0_Key_Dark.svg", 0x0B},

            {"Q_Key_Dark.svg", 0x10},
            {"W_Key_Dark.svg", 0x11},
            {"E_Key_Dark.svg", 0x12},
            {"R_Key_Dark.svg", 0x13},
            {"T_Key_Dark.svg", 0x14},
            {"Y_Key_Dark.svg", 0x15},
            {"U_Key_Dark.svg", 0x16},
            {"I_Key_Dark.svg", 0x17},
            {"O_Key_Dark.svg", 0x18},
            {"P_Key_Dark.svg", 0x19},
            {"A_Key_Dark.svg", 0x1E},
            {"S_Key_Dark.svg", 0x1F},
            {"D_Key_Dark.svg", 0x20},
            {"F_Key_Dark.svg", 0x21},
            {"G_Key_Dark.svg", 0x22},
            {"H_Key_Dark.svg", 0x23},
            {"J_Key_Dark.svg", 0x24},
            {"K_Key_Dark.svg", 0x25},
            {"L_Key_Dark.svg", 0x26},
            {"Z_Key_Dark.svg", 0x2C},
            {"X_Key_Dark.svg", 0x2D},
            {"C_Key_Dark.svg", 0x2E},
            {"V_Key_Dark.svg", 0x2F},
            {"B_Key_Dark.svg", 0x30},
            {"N_Key_Dark.svg", 0x31},
            {"M_Key_Dark.svg", 0x32},

            {"Minus_Key_Dark.svg", 0x0C},
            {"Plus_Key_Dark.svg", 0x0D},
            {"Bracket_Left_Key_Dark.svg", 0x1A},
            {"Bracket_Right_Key_Dark.svg", 0x1B},
            {"Semicolon_Key_Dark.svg", 0x27},
            {"Mark_Left_Key_Dark.svg", 0x33},
            {"Mark_Right_Key_Dark.svg", 0x34},
            {"Slash_Key_Dark.svg", 0x2B},
            {"Question_Key_Dark.svg", 0x35},
            {"Asterisk_Key_Dark.svg", 0x37},

            {"Esc_Key_Dark.svg", 0x01},
            {"Tab_Key_Dark.svg", 0x0F},
            {"Caps_Lock_Key_Dark.svg", 0x3A},
            {"Shift_Key_Dark.svg", 0x2A},
            {"Ctrl_Key_Dark.svg", 0x1D},
            {"Alt_Key_Dark.svg", 0x38},
            {"Space_Key_Dark.svg", 0x39},
            {"Enter_Key_Dark.svg", 0x1C},
            {"Backspace_Key_Dark.svg", 0x0E},
            {"Win_Key_Dark.svg", 0xDB},

            {"F1_Key_Dark.svg", 0x3B},
            {"F2_Key_Dark.svg", 0x3C},
            {"F3_Key_Dark.svg", 0x3D},
            {"F4_Key_Dark.svg", 0x3E},
            {"F5_Key_Dark.svg", 0x3F},
            {"F6_Key_Dark.svg", 0x40},
            {"F7_Key_Dark.svg", 0x41},
            {"F8_Key_Dark.svg", 0x42},
            {"F9_Key_Dark.svg", 0x43},
            {"F10_Key_Dark.svg", 0x44},
            {"F11_Key_Dark.svg", 0x57},
            {"F12_Key_Dark.svg", 0x58},

            {"Insert_Key_Dark.svg", 0xD2},
            {"Del_Key_Dark.svg", 0xD3},
            {"Home_Key_Dark.svg", 0xC7},
            {"End_Key_Dark.svg", 0xCF},
            {"Page_Up_Key_Dark.svg", 0xC9},
            {"Page_Down_Key_Dark.svg", 0xD1},

            {"Arrow_Up_Key_Dark.svg", 0xC8},
            {"Arrow_Down_Key_Dark.svg", 0xD0},
            {"Arrow_Left_Key_Dark.svg", 0xCB},
            {"Arrow_Right_Key_Dark.svg", 0xCD},

            {"Num_Lock_Key_Dark.svg", 0x45},
        };

        static SpellIconType ClassifySpell(const RE::SpellItem* spell);

        static const Image& LoadGamepadIconOnDemand(int buttonIndex, ButtonIconType type);
        static const Image& LoadKeyboardIconOnDemand(int scancode);
    };
}
