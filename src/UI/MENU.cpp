#include "UI/Menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "Application/PresetController.h"
#include "Config/ConfigAdapter.h"
#include "Config/Limits.h"
#include "Config/Notifications.h"
#include "Config/StyleConfig.h"
#include "PCH.h"
#include "SKSEMenuFramework.h"
#include "Shared/CaptureState.h"
#include "Shared/SpellCooldownLimits.h"
#include "Shared/SpellLevel.h"
#include "Shared/SpellType.h"
#include "UI/CaptureInputGuard.h"
#include "Persistence/PresetDB.h"
#include "Persistence/SpellSettingsDB.h"
#include "Persistence/StableKey.h"
#include "Shared/KnownForms.h"
#include "Shared/StanceType.h"
#include "UI/HudManager.h"
#include "UI/KeyBadge.h"
#include "UI/LanguageFont.h"
#include "UI/PolyFill.h"
#include "UI/SearchText.h"
#include "UI/SlotLayout.h"
#include "UI/Strings.h"
#include "UI/TextureManager.h"

namespace {
    struct FieldCaptureState {
        std::atomic<int>* field{nullptr};
        bool wantKeyboard{true};
        bool active{false};
    };

    bool g_pending = false;
    constexpr int kHudPopupSlot = -1;
    int g_selectedSlot = 0;
    FieldCaptureState g_fieldCapture{};

    inline int ClampMinusOne(int v) { return (v < -1) ? -1 : v; }

    inline void DrawAtomicIntInput(const std::string& label, std::atomic<int>& atom, bool& dirty,
                                   float width = 150.0f) {
        int v = atom.load(std::memory_order_relaxed);
        ImGuiMCP::SetNextItemWidth(width);
        if (ImGuiMCP::InputInt(label.c_str(), &v)) {
            v = ClampMinusOne(v);
            atom.store(v, std::memory_order_relaxed);
            dirty = true;
        }
    }

    void ClearSlotData(IntegratedMagic::MagicConfig& cfg, int slot) {
        auto& adapter = IntegratedMagic::Config::MagicConfigAdapter::Get();
        adapter.SetSpell(slot, true, 0u);
        adapter.SetSpell(slot, false, 0u);
        adapter.SetShout(slot, 0u);

        const auto idx = static_cast<std::size_t>(slot);
        auto& icfg = cfg.slotInput[idx];
        icfg.KeyboardScanCode1.store(-1, std::memory_order_relaxed);
        icfg.KeyboardScanCode2.store(-1, std::memory_order_relaxed);
        icfg.KeyboardScanCode3.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton1.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton2.store(-1, std::memory_order_relaxed);
        icfg.GamepadButton3.store(-1, std::memory_order_relaxed);
    }

    bool SlotHasHotkey(const IntegratedMagic::InputConfig& icfg) {
        return icfg.KeyboardScanCode1.load(std::memory_order_relaxed) != -1 ||
               icfg.GamepadButton1.load(std::memory_order_relaxed) != -1;
    }

    void CancelFieldCapture() {
        if (g_fieldCapture.active) {
            CaptureState::Get().Cancel();
            CaptureState::Get().captureActive.store(false, std::memory_order_relaxed);
            g_fieldCapture = {};
        }
    }

    // ---- Modifier keys (spec 022, research R5: the fork's Controls-tab behavior) ----

    // The Controls tab's "Modifiers" list entry.
    constexpr int kModifierSlot = -2;
    constexpr auto kModifierGold = IM_COL32(180, 120, 30, 220);
    constexpr auto kModifierGoldText = IM_COL32(255, 180, 0, 255);

    using ModifierArray = std::array<IntegratedMagic::Config::ModifierBinding, IntegratedMagic::Config::kMaxModifiers>;

    ModifierArray& DeviceModifiers(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard) {
        return wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
    }
    const ModifierArray& DeviceModifiers(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard) {
        return wantKeyboard ? cfg.modifierKeyboard : cfg.modifierGamepad;
    }

    std::array<std::atomic<int>*, 3> SlotFields(IntegratedMagic::InputConfig& ic, bool wantKeyboard) {
        if (wantKeyboard) return {&ic.KeyboardScanCode1, &ic.KeyboardScanCode2, &ic.KeyboardScanCode3};
        return {&ic.GamepadButton1, &ic.GamepadButton2, &ic.GamepadButton3};
    }

    // A translated format string; a broken translation falls back to the English one instead of throwing.
    template <class... Args>
    std::string FormatLabel(std::string_view key, std::string_view english, const Args&... args) {
        const std::string fmt = IntegratedMagic::Strings::Get(key, english);
        try {
            return std::vformat(fmt, std::make_format_args(args...));
        } catch (const std::format_error&) {
            return std::vformat(english, std::make_format_args(args...));
        }
    }

    struct ModifierRangePickerState {
        bool active{false};
        bool wantKeyboard{true};
        int editIndex{-1};  // the modifier entry whose range is set
        int firstPick{-1};  // -1: the next click is the range start; else the start, and the next click is the end
    };
    ModifierRangePickerState g_rangePicker{};
    bool g_rangePickerFocusRequested{false};

    bool g_conflictPopupOpen{false};
    std::string g_conflictMessage;

    void ShowConflict(std::string message) {
        g_conflictMessage = std::move(message);
        g_conflictPopupOpen = true;
    }

    [[nodiscard]] bool IsModifierKey(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        if (code < 0) return false;
        return std::ranges::any_of(DeviceModifiers(cfg, wantKeyboard), [&](const auto& m) { return m.code == code; });
    }

    // Removes every modifier entry of `code`, with its range (overwriting or clearing a modifier key).
    void UnmarkKeyModifier(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        if (code < 0) return;
        for (auto& m : DeviceModifiers(cfg, wantKeyboard))
            if (m.code == code) m = {};
    }

    // "a-b" in 1-based slot numbers; the whole HUD reads 1-N.
    std::string RangeText(const IntegratedMagic::Config::ModifierBinding& m, int slotCount) {
        if (m.WholeHud()) return std::format("1-{}", slotCount);
        return std::format("{}-{}", m.rangeStart + 1, m.rangeEnd + 1);
    }

    std::string ModifierRangesText(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code) {
        std::string out;
        for (const auto& m : DeviceModifiers(cfg, wantKeyboard)) {
            if (m.code != code) continue;
            if (!out.empty()) out += ", ";
            out += RangeText(m, static_cast<int>(cfg.SlotCount()));
        }
        return out;
    }

    // The slot list is gold on every slot a modifier gates: its range, or every slot for a whole-HUD modifier.
    [[nodiscard]] bool SlotHasModifier(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int slot) {
        const int n = static_cast<int>(cfg.SlotCount());
        return std::ranges::any_of(DeviceModifiers(cfg, wantKeyboard),
                                   [&](const auto& m) { return m.Used() && m.InRange(slot, n); });
    }

    // The row (0-2) of a modifier in the first slot that holds its key. The slot is searched, not read from the range:
    // the range can be edited to start elsewhere. -1 when no slot holds it.
    [[nodiscard]] int ModifierHomeRow(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard,
                                      const IntegratedMagic::Config::ModifierBinding& m) {
        const int n = static_cast<int>(cfg.SlotCount());
        const auto rowIn = [&](int slot) {
            const auto fields = SlotFields(cfg.slotInput[static_cast<std::size_t>(slot)], wantKeyboard);
            for (int r = 0; r < static_cast<int>(fields.size()); ++r)
                if (fields[static_cast<std::size_t>(r)]->load(std::memory_order_relaxed) == m.code) return r;
            return -1;
        };
        for (int slot = 0; slot < n; ++slot)
            if (const int r = rowIn(slot); r >= 0) return r;
        return -1;
    }

    // The modifiers that gate `slot` on one device without being bound in it (the slot is in a range set on another
    // slot), one per empty row: the row they sit in where they were set, if empty here, else the first empty one. The
    // rows show them gold and read-only; the combo itself comes from the modifier entries (HotkeyMatcher).
    [[nodiscard]] std::array<int, 3> InheritedModifierRows(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard,
                                                           int slot) {
        std::array<int, 3> rows{-1, -1, -1};
        const int n = static_cast<int>(cfg.SlotCount());
        if (slot < 0 || slot >= n) return rows;
        std::array<int, 3> own{};
        const auto fields = SlotFields(cfg.slotInput[static_cast<std::size_t>(slot)], wantKeyboard);
        for (std::size_t r = 0; r < own.size(); ++r) own[r] = fields[r]->load(std::memory_order_relaxed);

        const auto isFree = [&](int r) {
            return r >= 0 && own[static_cast<std::size_t>(r)] == -1 && rows[static_cast<std::size_t>(r)] == -1;
        };
        for (const auto& m : DeviceModifiers(cfg, wantKeyboard)) {
            if (!m.Used() || !m.InRange(slot, n)) continue;
            if (std::ranges::find(own, m.code) != own.end() || std::ranges::find(rows, m.code) != rows.end()) continue;
            int row = ModifierHomeRow(cfg, wantKeyboard, m);
            if (!isFree(row)) {
                row = -1;
                for (int r = 0; r < static_cast<int>(rows.size()); ++r)
                    if (isFree(r)) {
                        row = r;
                        break;
                    }
            }
            if (row >= 0) rows[static_cast<std::size_t>(row)] = m.code;
        }
        return rows;
    }

    // The other slots (1-based, comma-separated) where `code` is bound as a normal key. The selected slot is skipped:
    // marking a key of its own slot asks nothing (fork 805b993).
    std::string OtherBindingSlotText(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code, int exceptSlot) {
        std::string out;
        const int n = static_cast<int>(cfg.SlotCount());
        for (int i = 0; i < n; ++i) {
            if (i == exceptSlot) continue;
            const auto fields = SlotFields(cfg.slotInput[static_cast<std::size_t>(i)], wantKeyboard);
            if (std::ranges::none_of(fields, [&](auto* f) { return f->load(std::memory_order_relaxed) == code; }))
                continue;
            if (!out.empty()) out += ", ";
            out += std::to_string(i + 1);
        }
        return out;
    }

    // Unbinds `code` from every slot but `exceptSlot` (-1 = every slot). A modifier key is never a normal key too, so
    // marking one clears the other slots, and clearing one clears them all, wherever it was set (FR-011): its range may
    // no longer start at that slot.
    void ClearBindings(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code, int exceptSlot = -1) {
        if (code < 0) return;
        const int n = static_cast<int>(cfg.SlotCount());
        for (int i = 0; i < n; ++i) {
            if (i == exceptSlot) continue;
            for (auto* f : SlotFields(cfg.slotInput[static_cast<std::size_t>(i)], wantKeyboard))
                if (f->load(std::memory_order_relaxed) == code) f->store(-1, std::memory_order_relaxed);
        }
    }

    // False when every modifier entry of the device is taken, and then the player is told.
    [[nodiscard]] bool CheckFreeModifierEntry(const IntegratedMagic::MagicConfig& cfg, bool wantKeyboard) {
        if (std::ranges::any_of(DeviceModifiers(cfg, wantKeyboard), [](const auto& m) { return !m.Used(); })) return true;
        ShowConflict(FormatLabel("Conflict_ModifierSlotsFull", "No free modifier entry left (max {}).",
                                 IntegratedMagic::Config::kMaxModifiers));
        return false;
    }

    // Marks `code` as a modifier over the selected slot (start = end = slot) and opens the range picker to set the
    // end, and unbinds it from the other slots. With no free entry (four per device) nothing changes.
    void MarkModifierAtSlot(IntegratedMagic::MagicConfig& cfg, bool wantKeyboard, int code, int slot, bool& dirty) {
        if (!CheckFreeModifierEntry(cfg, wantKeyboard)) return;
        auto& mods = DeviceModifiers(cfg, wantKeyboard);
        const auto it = std::ranges::find_if(mods, [](const auto& m) { return !m.Used(); });
        ClearBindings(cfg, wantKeyboard, code, slot);
        *it = {code, slot, slot};
        dirty = true;
        g_rangePicker = {true, wantKeyboard, static_cast<int>(it - mods.begin()), slot};
        g_rangePickerFocusRequested = true;
    }

    // Actions that ask first: overwriting or clearing a modifier key, marking a key bound in other slots, clearing a
    //.
    struct PendingConfirm {
        enum class Kind { None, OverwriteModifier, ClearModifier, MarkModifier };
        Kind kind{Kind::None};
        std::atomic<int>* field{nullptr};
        bool wantKeyboard{true};
        int oldCode{-1};
        int newCode{-1};
        int slot{-1};
        int entryIndex{-1};
        std::string message;
    };
    PendingConfirm g_pendingConfirm{};

    // Stores a new value in a slot binding, asking first when the field holds a modifier key, and refusing a key that
    // is a modifier elsewhere (it would only count as the modifier).
    void StoreBinding(std::atomic<int>& field, bool wantKeyboard, int v, bool& dirty, IntegratedMagic::MagicConfig* cfg) {
        const int old = field.load(std::memory_order_relaxed);
        if (v == old) return;
        if (cfg && v != -1 && IsModifierKey(*cfg, wantKeyboard, v)) {
            ShowConflict(IntegratedMagic::Strings::Get("Conflict_ModifierKey",
                                                       "This key is a modifier; it cannot also be a normal binding."));
            return;
        }
        if (cfg && old != -1 && IsModifierKey(*cfg, wantKeyboard, old)) {
            const auto name = IntegratedMagic::KeyBadge::KeyName(old, wantKeyboard);
            const auto ranges = ModifierRangesText(*cfg, wantKeyboard, old);
            g_pendingConfirm = {PendingConfirm::Kind::OverwriteModifier,
                                &field,
                                wantKeyboard,
                                old,
                                v,
                                g_selectedSlot,
                                -1,
                                FormatLabel("Confirm_RebindModifier",
                                            "This binding holds modifier {} (range {}); overwrite it?", name, ranges)};
            return;
        }
        field.store(v, std::memory_order_relaxed);
        dirty = true;
    }

    // `cfg` is given for slot rows only: the HUD popup hotkey has no modifiers.
    void DrawKeyValueCapture(std::atomic<int>& field, bool wantKeyboard, bool& dirty, int rowPos = 0,
                             IntegratedMagic::MagicConfig* cfg = nullptr, int inheritedCode = -1) {
        ImGuiMCP::PushID(static_cast<void*>(&field));

        // An empty row that shows a modifier gating this slot from a range set on another slot: gold and read-only,
        // with no M or D (they would act on the empty binding). Computed before the controls (spec 006 pair rule).
        const bool inherited = cfg && inheritedCode >= 0 && field.load(std::memory_order_relaxed) == -1;
        if (inherited) {
            ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Text, kModifierGoldText);
            ImGuiMCP::SetNextItemWidth(70.0f);
            int shown = inheritedCode;
            ImGuiMCP::InputInt("##v", &shown, 0, 0, ImGuiMCP::ImGuiInputTextFlags_ReadOnly);
            const auto name = IntegratedMagic::KeyBadge::KeyName(inheritedCode, wantKeyboard);
            ImGuiMCP::SameLine();
            ImGuiMCP::TextUnformatted(name.c_str());
            ImGuiMCP::PopStyleColor();
            if (ImGuiMCP::IsItemHovered()) {
                const auto tip = FormatLabel("Tooltip_InheritedModifier",
                                             "Modifier {} (range {}) gates this slot. Change or clear it on the slot "
                                             "it was set on, or in the Modifiers list.",
                                             name, ModifierRangesText(*cfg, wantKeyboard, inheritedCode));
                ImGuiMCP::SetTooltip("%s", tip.c_str());
            }
        } else {
            ImGuiMCP::SetNextItemWidth(70.0f);
            if (int v = field.load(std::memory_order_relaxed); ImGuiMCP::InputInt("##v", &v, 0, 0)) {
                StoreBinding(field, wantKeyboard, ClampMinusOne(v), dirty, cfg);
            }
            // The code alone says nothing for M4/M5 (259/260) and most keys: show the key's name next to it (spec
            // 022, R2).
            if (const int cur = field.load(std::memory_order_relaxed); cur >= 0) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("%s", IntegratedMagic::KeyBadge::KeyName(cur, wantKeyboard).c_str());
            }
        }
        ImGuiMCP::SameLine();

        if (const bool isThis = g_fieldCapture.active && g_fieldCapture.field == &field; isThis) {
            auto& cap = CaptureState::Get();
            if (const int encoded = cap.Poll(); encoded != -1) {
                const bool gotKb = (encoded >= 0);
                if (gotKb == wantKeyboard) {
                    const int val = wantKeyboard ? encoded : -(encoded + 2);
                    StoreBinding(field, wantKeyboard, val, dirty, cfg);
                    g_fieldCapture = {};
                    cap.captureActive.store(false, std::memory_order_relaxed);
                } else {
                    // The other device cancels the capture and leaves the field unchanged (spec 009, FR-010).
                    MAGIC_DEBUG_LOG("[UI] Capture: {} input during a {} capture -> cancelled", gotKb ? "kb" : "gp",
                                    wantKeyboard ? "kb" : "gp");
                    CancelFieldCapture();
                }
            } else if (!cap.captureRequested.load(std::memory_order_relaxed) &&
                       !cap.captureActive.load(std::memory_order_relaxed)) {
                // Cancelled elsewhere (Escape, or the page was not shown): this field no longer waits (spec 009, R6).
                MAGIC_DEBUG_LOG("[UI] Capture: stale field capture cleared");
                g_fieldCapture = {};
            }

            ImGuiMCP::TextDisabled("...");
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_CancelCapture", "X").c_str())) {
                CancelFieldCapture();
            }
        } else {
            // Unconditional pair: the click below starts a capture and flips g_fieldCapture.active, so the end must not
            // re-read it (spec 006, contract §1).
            ImGuiMCP::BeginDisabled(g_fieldCapture.active);
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Cap", "Cap").c_str())) {
                g_fieldCapture = {&field, wantKeyboard, true};
                CaptureState::Get().Request();
                CaptureState::Get().captureActive.store(true, std::memory_order_relaxed);
            }
            ImGuiMCP::EndDisabled();
        }

        if (cfg && rowPos > 0 && !inherited) {
            ImGuiMCP::SameLine();
            const int curVal = field.load(std::memory_order_relaxed);
            // Computed before the button: the click below changes the modifiers (spec 006 pair rule).
            const bool isMod = IsModifierKey(*cfg, wantKeyboard, curVal);
            if (isMod) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, kModifierGold);
            ImGuiMCP::PushID(wantKeyboard ? "kbm" : "gpm");
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Modifier", "M").c_str())) {
                if (isMod) {
                    // Unmark: the key stays bound here as a normal key; its ranges go.
                    UnmarkKeyModifier(*cfg, wantKeyboard, curVal);
                    dirty = true;
                } else if (curVal != -1 && CheckFreeModifierEntry(*cfg, wantKeyboard)) {
                    const std::string others = OtherBindingSlotText(*cfg, wantKeyboard, curVal, g_selectedSlot);
                    if (!others.empty()) {
                        const auto name = IntegratedMagic::KeyBadge::KeyName(curVal, wantKeyboard);
                        g_pendingConfirm = {
                            PendingConfirm::Kind::MarkModifier,
                            &field,
                            wantKeyboard,
                            curVal,
                            curVal,
                            g_selectedSlot,
                            -1,
                            FormatLabel("Confirm_MarkModifier",
                                        "{} is also bound to slot(s) {} as a normal key; marking it a modifier clears "
                                        "those. Continue?",
                                        name, others)};
                    } else {
                        MarkModifierAtSlot(*cfg, wantKeyboard, curVal, g_selectedSlot, dirty);
                    }
                }
            }
            if (ImGuiMCP::IsItemHovered()) {
                const auto tip = isMod ? IntegratedMagic::Strings::Get("Tooltip_UnmarkModifier", "Unmark as modifier")
                                       : IntegratedMagic::Strings::Get("Tooltip_MarkModifier", "Mark as modifier");

                ImGuiMCP::SetTooltip("%s", tip.c_str());
            }
            ImGuiMCP::PopID();
            if (isMod) ImGuiMCP::PopStyleColor();
        }

        // Clear the binding; clearing a modifier key asks first and removes its ranges too.
        if (!inherited) {
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Default", "D").c_str())) {
                if (const int curVal = field.load(std::memory_order_relaxed); curVal != -1) {
                    if (cfg && IsModifierKey(*cfg, wantKeyboard, curVal)) {
                        const auto name = IntegratedMagic::KeyBadge::KeyName(curVal, wantKeyboard);
                        const auto ranges = ModifierRangesText(*cfg, wantKeyboard, curVal);
                        g_pendingConfirm = {PendingConfirm::Kind::ClearModifier,
                                            &field,
                                            wantKeyboard,
                                            curVal,
                                            -1,
                                            g_selectedSlot,
                                            -1,
                                            FormatLabel("Confirm_ClearModifier", "{} is a modifier (range {}); clear it?",
                                                        name, ranges)};
                    } else {
                        field.store(-1, std::memory_order_relaxed);
                        dirty = true;
                    }
                }
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                               "Tooltip_Default", "Clear this binding (and its modifier, if it is one)")
                                               .c_str());
            }
        }

        ImGuiMCP::PopID();
    }

    // `kbInherited` / `gpInherited`: the modifier code a range set on another slot shows in this row, or -1.
    void DrawInputDetailRow(const char* kbLabel, std::atomic<int>& kbField, const char* gpLabel,
                            std::atomic<int>& gpField, bool& dirty, int rowPos, IntegratedMagic::MagicConfig& cfg,
                            int kbInherited = -1, int gpInherited = -1) {
        ImGuiMCP::TableNextRow();

        IntegratedMagic::MagicConfig* slotCfg = (rowPos > 0) ? &cfg : nullptr;

        ImGuiMCP::TableSetColumnIndex(0);
        ImGuiMCP::TextUnformatted(kbLabel);

        ImGuiMCP::TableSetColumnIndex(1);
        DrawKeyValueCapture(kbField, true, dirty, rowPos, slotCfg, kbInherited);

        ImGuiMCP::TableSetColumnIndex(2);
        ImGuiMCP::TextUnformatted(gpLabel);

        ImGuiMCP::TableSetColumnIndex(3);
        DrawKeyValueCapture(gpField, false, dirty, rowPos, slotCfg, gpInherited);
    }
    void DrawDetailPanel(IntegratedMagic::InputConfig& icfg, const char* title, bool& dirty,
                         IntegratedMagic::MagicConfig& cfg, bool showModifier = true) {
        ImGuiMCP::TextUnformatted(title);
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        if (const ImGuiMCP::ImGuiTableFlags kTableFlags =
                ImGuiMCP::ImGuiTableFlags_BordersOuter | ImGuiMCP::ImGuiTableFlags_BordersInnerV |
                ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_SizingFixedFit;
            ImGuiMCP::BeginTable("##InputDetail", 4, kTableFlags)) {
            ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Col_Keyboard", "Keyboard").c_str(),
                                       ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGuiMCP::TableSetupColumn("##kbv", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 300.0f);
            ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Col_Gamepad", "Gamepad").c_str(),
                                       ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGuiMCP::TableSetupColumn("##gpv", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 300.0f);
            ImGuiMCP::TableHeadersRow();

            // A slot inside a range set on another slot shows that modifier in an empty row (the HUD popup has none).
            const int slot = showModifier ? g_selectedSlot : -1;
            const auto kbInherited = InheritedModifierRows(cfg, true, slot);
            const auto gpInherited = InheritedModifierRows(cfg, false, slot);

            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key1", "Key 1").c_str(), icfg.KeyboardScanCode1,
                               IntegratedMagic::Strings::Get("Item_Btn1", "Btn 1").c_str(), icfg.GamepadButton1, dirty,
                               showModifier ? 1 : 0, cfg, kbInherited[0], gpInherited[0]);
            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key2", "Key 2").c_str(), icfg.KeyboardScanCode2,
                               IntegratedMagic::Strings::Get("Item_Btn2", "Btn 2").c_str(), icfg.GamepadButton2, dirty,
                               showModifier ? 2 : 0, cfg, kbInherited[1], gpInherited[1]);
            DrawInputDetailRow(IntegratedMagic::Strings::Get("Item_Key3", "Key 3").c_str(), icfg.KeyboardScanCode3,
                               IntegratedMagic::Strings::Get("Item_Btn3", "Btn 3").c_str(), icfg.GamepadButton3, dirty,
                               showModifier ? 3 : 0, cfg, kbInherited[2], gpInherited[2]);

            ImGuiMCP::EndTable();
        }

        if (g_fieldCapture.active) {
            ImGuiMCP::Spacing();
            const auto msg = std::format(
                "{}...", g_fieldCapture.wantKeyboard
                             ? IntegratedMagic::Strings::Get("Capture_WaitKb", "Press a keyboard key or mouse button")
                             : IntegratedMagic::Strings::Get("Capture_WaitGp", "Press a gamepad button"));
            ImGuiMCP::TextDisabled("%s", msg.c_str());
        }
    }

    // Spec 023: the settings page font of the active language (contracts/menu-font.md "Settings page"), set by
    // DrawSettings each frame and read by the General tab's glyph notice.
    bool g_pageGlyphsMissing = false;

    std::string LanguageLabel(const IntegratedMagic::Strings::LanguageInfo& lang) {
        return std::format("{} ({})", lang.name, lang.id);
    }

    // A language pick: the text switches now, the choice is saved alone (other unsaved edits stay unsaved), the HUD
    // font is read in the background, and the section is renamed outside the menu's draw.
    void SwitchLanguage(IntegratedMagic::MagicConfig& cfg, const std::string& id) {
        namespace S = IntegratedMagic::Strings;
        std::string oldSection = S::Get("SectionName", "Integrated Magic");
        if (!S::SetActive(id)) return;
        cfg.language = id;
        cfg.languageSaved = true;
        cfg.SaveLanguage();
        const auto* lang = S::Active();
        FontLoader::SetLanguageFont(lang ? lang->font : std::string{}, S::ActiveGlyphText(), true);

        std::string newSection = S::Get("SectionName", "Integrated Magic");
        if (newSection != oldSection) {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([oldSection = std::move(oldSection), newSection = std::move(newSection)]() {
                    [[maybe_unused]] const bool ok = SKSEMenuFramework::RenameSection(oldSection, newSection);
                    MAGIC_DEBUG_LOG("[UI] section rename {} '{}' -> '{}'", ok ? "ok" : "failed", oldSection,
                                    newSection);
                });
            }
        }
    }

    void DrawLanguageSection(IntegratedMagic::MagicConfig& cfg) {
        namespace S = IntegratedMagic::Strings;
        ImGuiMCP::SeparatorText(S::Get("Language_Label", "Language").c_str());

        const auto& langs = S::Languages();
        const auto* active = S::Active();
        const std::string preview = active ? LanguageLabel(*active) : std::string{"English (built-in)"};
        std::string picked;
        ImGuiMCP::SetNextItemWidth(260.0f);
        if (ImGuiMCP::BeginCombo("##Language", preview.c_str())) {
            if (langs.empty()) {
                ImGuiMCP::BeginDisabled(true);
                ImGuiMCP::Selectable("English (built-in)", true);
                ImGuiMCP::EndDisabled();
            }
            for (const auto& lang : langs) {
                const bool selected = active && active->id == lang.id;
                if (ImGuiMCP::Selectable(LanguageLabel(lang).c_str(), selected) && !selected) picked = lang.id;
            }
            ImGuiMCP::EndCombo();
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip("%s", S::Get("Tooltip_Language",
                                              "The language of the mod's menu and HUD text. Files: "
                                              "SKSE/Plugins/IntegratedMagics/resources/languages/")
                                           .c_str());
        }
        if (!picked.empty()) SwitchLanguage(cfg, picked);

        // The page font lacks the language's characters: built-in English, never from the language file. The page
        // uses SKSE Menu Framework's own fonts: it needs the font file in the framework's folder and its glyph
        // language on (the game's own Chinese font is Traditional and lacks Simplified characters).
        if (S::Active() && g_pageGlyphsMissing) {
            const auto& font = S::Active()->font;
            const std::string notice = std::format(
                "The settings menu font lacks characters of this language. {}urn on its glyph language in SKSE Menu "
                "Framework > Settings (for example \"Chinese\"), then restart the game.",
                font.empty() ? std::string{"T"} : std::format("Put {} in Data/SKSE/Plugins/Fonts/ and t", font));
            ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Text, kModifierGoldText);
            ImGuiMCP::TextWrapped("%s", notice.c_str());
            ImGuiMCP::PopStyleColor();
        }
        ImGuiMCP::Spacing();
    }

    void DrawGeneralTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        ImGuiMCP::Spacing();
        DrawLanguageSection(cfg);

        const auto oldCount = static_cast<int>(cfg.SlotCount());
        int n = oldCount;
        ImGuiMCP::SetNextItemWidth(180.0f);
        if (ImGuiMCP::InputInt(IntegratedMagic::Strings::Get("Item_SlotCount", "Slot count").c_str(), &n)) {
            if (n < 1) n = 1;
            if (n > static_cast<int>(IntegratedMagic::Config::kMaxSlots)) {
                n = static_cast<int>(IntegratedMagic::Config::kMaxSlots);
            }
            cfg.slotCount.store(static_cast<std::uint32_t>(n), std::memory_order_relaxed);
            dirty = true;
            if (n < oldCount) {
                for (int slot = n; slot < oldCount; ++slot) {
                    ClearSlotData(cfg, slot);
                }

                if (g_selectedSlot >= n) {
                    CancelFieldCapture();
                    g_selectedSlot = n > 0 ? 0 : kHudPopupSlot;
                }
            }
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("HUD_Visibility_Label", "HUD Visibility").c_str());

        using F = IntegratedMagic::HudVisibilityFlag;
        auto flagCheck = [&](F flag, const char* strKey, const char* fallback) {
            bool v = cfg.HudFlagSet(flag);
            if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get(strKey, fallback).c_str(), &v)) {
                if (v)
                    cfg.hudVisibilityFlags |= static_cast<std::byte>(std::to_underlying(flag));
                else
                    cfg.hudVisibilityFlags &= ~static_cast<std::byte>(std::to_underlying(flag));
                dirty = true;
            }
        };

        flagCheck(F::Always, "HUD_Show_Always", "Always");
        flagCheck(F::SlotActive, "HUD_Show_SlotActive", "Slot Active");
        flagCheck(F::InCombat, "HUD_Show_InCombat", "In Combat");
        flagCheck(F::WeaponDrawn, "HUD_Show_WeaponDrawn", "Weapon Drawn");

        if (cfg.hudVisibilityFlags == std::byte{0}) {
            ImGuiMCP::SameLine();
            ImGuiMCP::TextDisabled("(%s)", IntegratedMagic::Strings::Get("HUD_Show_Never_Hint", "HUD hidden").c_str());
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        {
            auto& st = IntegratedMagic::StyleConfig::Get();
            const std::string iconTypeNames =
                IntegratedMagic::Strings::Get("Item_ButtonIcon_Keyboard", "Keyboard") + '\0' +
                IntegratedMagic::Strings::Get("Item_ButtonIcon_PlayStation", "PlayStation") + '\0' +
                IntegratedMagic::Strings::Get("Item_ButtonIcon_Xbox", "Xbox") + '\0';
            auto iconTypeIdx = static_cast<int>(std::to_underlying(st.buttonIconType));
            ImGuiMCP::SetNextItemWidth(180.0f);
            if (ImGuiMCP::Combo(
                    IntegratedMagic::Strings::Get("Item_ButtonIconType", "Button icons##buttonicons").c_str(),
                    &iconTypeIdx, iconTypeNames.c_str())) {
                st.buttonIconType = static_cast<IntegratedMagic::ButtonIconType>(iconTypeIdx);
                dirty = true;
            }
        }

        ImGuiMCP::SeparatorText(
            IntegratedMagic::Strings::Get("Section_SpellTypeDefaults", "Default spell behavior").c_str());

        struct TypeEntry {
            IntegratedMagic::SpellType type;
            const char* labelKey;
            const char* labelFallback;
        };
        constexpr TypeEntry kTypeEntries[] = {
            {IntegratedMagic::SpellType::Concentration, "SpellType_Concentration", "Concentration"},
            {IntegratedMagic::SpellType::Cast, "SpellType_Cast", "Cast"},
            {IntegratedMagic::SpellType::Bound, "SpellType_Bound", "Bound weapon"},
            {IntegratedMagic::SpellType::Power, "SpellType_Power", "Power"},
            {IntegratedMagic::SpellType::Shout, "SpellType_Shout", "Shout"},
        };

        const std::string modeComboItems = IntegratedMagic::Strings::Get("Mode_Hold", "Hold") + '\0' +
                                           IntegratedMagic::Strings::Get("Mode_Press", "Press") + '\0' +
                                           IntegratedMagic::Strings::Get("Mode_Automatic", "Automatic") + '\0';

        for (const auto& e : kTypeEntries) {
            auto& d = cfg.spellTypeDefaults[static_cast<int>(std::to_underlying(e.type))];
            const std::string label = IntegratedMagic::Strings::Get(e.labelKey, e.labelFallback);

            ImGuiMCP::PushID(e.labelKey);

            ImGuiMCP::Text("%s", label.c_str());
            ImGuiMCP::SameLine(180.f);

            auto modeIdx = static_cast<int>(std::to_underlying(d.mode));
            ImGuiMCP::SetNextItemWidth(120.f);
            if (ImGuiMCP::Combo(IntegratedMagic::Strings::Get("Item_Mode", "Mode##mode").c_str(), &modeIdx,
                                modeComboItems.c_str())) {
                d.mode = static_cast<IntegratedMagic::ActivationMode>(modeIdx);
                dirty = true;
            }

            if (d.mode == IntegratedMagic::ActivationMode::Hold || d.mode == IntegratedMagic::ActivationMode::Press) {
                ImGuiMCP::SameLine();
                bool aa = d.autoAttack;
                if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_AutoCast", "Auto-cast##autocast").c_str(),
                                       &aa)) {
                    d.autoAttack = aa;
                    dirty = true;
                }
            }

            ImGuiMCP::PopID();
        }
    }

    void DrawModifierDetailPanel(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Detail_Modifier", "Modifiers").c_str());
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        bool any = false;
        const int slotCount = static_cast<int>(cfg.SlotCount());
        const auto drawGroup = [&](bool wantKeyboard) {
            auto& mods = DeviceModifiers(cfg, wantKeyboard);
            for (std::size_t i = 0; i < mods.size(); ++i) {
                auto& m = mods[i];
                if (!m.Used()) continue;
                any = true;

                const std::string label = std::format(
                    "{}: {}  |  {} {}",
                    wantKeyboard ? IntegratedMagic::Strings::Get("Col_Keyboard", "Keyboard")
                                 : IntegratedMagic::Strings::Get("Col_Gamepad", "Gamepad"),
                    IntegratedMagic::KeyBadge::KeyName(m.code, wantKeyboard),
                    IntegratedMagic::Strings::Get("ModRange_Label", "Range"), RangeText(m, slotCount));
                ImGuiMCP::PushID(static_cast<int>(i) + (wantKeyboard ? 0 : 100));
                ImGuiMCP::TextUnformatted(label.c_str());
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_EditRange", "Edit range").c_str())) {
                    g_rangePicker = {true, wantKeyboard, static_cast<int>(i), -1};
                    g_rangePickerFocusRequested = true;
                }
                ImGuiMCP::SameLine();
                if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Btn_Clear", "Clear").c_str())) {
                    // Same meaning as a slot row's D button: the modifier goes with the binding it was set on, so no
                    // normal key is left behind (FR-011).
                    const int code = m.code;
                    m = {};
                    if (!IsModifierKey(cfg, wantKeyboard, code)) ClearBindings(cfg, wantKeyboard, code);
                    if (g_rangePicker.active && g_rangePicker.wantKeyboard == wantKeyboard &&
                        g_rangePicker.editIndex == static_cast<int>(i))
                        g_rangePicker = {};
                    dirty = true;
                }
                ImGuiMCP::PopID();
            }
        };

        drawGroup(true);
        drawGroup(false);

        if (!any) {
            ImGuiMCP::TextDisabled("%s", IntegratedMagic::Strings::Get("ModList_Empty", "No modifiers set").c_str());
        }
    }

    void DrawModifierRangePicker(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (!g_rangePicker.active) return;

        auto& mods = DeviceModifiers(cfg, g_rangePicker.wantKeyboard);
        if (g_rangePicker.editIndex < 0 || g_rangePicker.editIndex >= static_cast<int>(mods.size()) ||
            !mods[static_cast<std::size_t>(g_rangePicker.editIndex)].Used()) {
            // The entry went away meanwhile (unmarked or cleared).
            g_rangePicker = {};
            return;
        }
        auto& entry = mods[static_cast<std::size_t>(g_rangePicker.editIndex)];

        const auto n = static_cast<int>(cfg.SlotCount());
        constexpr int kPerRow = 10;
        const int rows = (n + kPerRow - 1) / kPerRow;
        const float winH = std::max(260.f, 170.f + static_cast<float>(rows) * 48.f);
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(640.f, winH), ImGuiMCP::ImGuiCond_Appearing);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("ModRange_Title", "Set modifier range").c_str(),
                             &g_rangePicker.active, ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }

        // The menu may cover a picker that was already open: bring it to the front once.
        if (g_rangePickerFocusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_rangePickerFocusRequested = false;
        }

        const std::string header =
            std::format("{} ({})  |  {} {}",
                        IntegratedMagic::KeyBadge::KeyName(entry.code, g_rangePicker.wantKeyboard),
                        g_rangePicker.wantKeyboard ? IntegratedMagic::Strings::Get("Col_Keyboard", "Keyboard")
                                                   : IntegratedMagic::Strings::Get("Col_Gamepad", "Gamepad"),
                        IntegratedMagic::Strings::Get("ModRange_Label", "Range"), RangeText(entry, n));
        ImGuiMCP::TextUnformatted(header.c_str());

        const bool anchored = (g_rangePicker.firstPick >= 0);
        ImGuiMCP::TextWrapped(
            "%s", IntegratedMagic::Strings::Get(
                      anchored ? "ModRange_Hint_Anchored" : "ModRange_Hint",
                      anchored ? "The start is the marked slot: click the end slot number"
                               : "Click two slot numbers to pick the range (first = start, second = end)")
                      .c_str());
        ImGuiMCP::Spacing();

        bool done = false;
        for (int i = 0; i < n; ++i) {
            // Computed before the button: the click below changes firstPick (spec 006 pair rule).
            const bool picked = (g_rangePicker.firstPick == i);
            ImGuiMCP::PushID(i);
            if (picked) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, kModifierGold);
            const std::string label = std::to_string(i + 1);
            if (ImGuiMCP::Button(label.c_str(), ImGuiMCP::ImVec2(52.f, 44.f)) && !done) {
                if (g_rangePicker.firstPick < 0) {
                    g_rangePicker.firstPick = i;
                } else {
                    // Ranges of different modifiers may overlap on purpose (fork 9ceef1e): no overlap check.
                    entry.rangeStart = std::min(g_rangePicker.firstPick, i);
                    entry.rangeEnd = std::max(g_rangePicker.firstPick, i);
                    dirty = true;
                    done = true;
                }
            }
            if (picked) ImGuiMCP::PopStyleColor();
            ImGuiMCP::PopID();
            if ((i + 1) % kPerRow != 0 && (i + 1) < n) ImGuiMCP::SameLine(0.f, 4.f);
        }

        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_WholeHud", "Whole HUD").c_str()) && !done) {
            entry.rangeStart = -1;
            entry.rangeEnd = -1;
            dirty = true;
            done = true;
        }

        ImGuiMCP::End();
        if (done) g_rangePicker = {};
    }

    void DrawConflictPopup() {
        if (!g_conflictPopupOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(420.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Conflict_Title", "Notice").c_str(), &g_conflictPopupOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::TextWrapped("%s", g_conflictMessage.c_str());
        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str())) g_conflictPopupOpen = false;
        ImGuiMCP::End();
    }

    // Asks before overwriting or clearing a modifier key, and before marking a key bound in other slots.
    void DrawConfirmPopup(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (g_pendingConfirm.kind == PendingConfirm::Kind::None) return;

        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        // Centered when it appears only, so it can be dragged by its title bar.
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(520.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        bool open = true;
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Confirm_Title", "Confirm").c_str(), &open,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::Dummy(ImGuiMCP::ImVec2(0.f, 8.f));
        ImGuiMCP::TextWrapped("%s", g_pendingConfirm.message.c_str());
        ImGuiMCP::Spacing();
        const bool ok = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str());
        ImGuiMCP::SameLine();
        const bool cancel = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Cancel", "Cancel").c_str());
        ImGuiMCP::End();

        if (!ok && !cancel && open) return;  // still waiting for the player

        if (ok) {
            const auto& p = g_pendingConfirm;
            switch (p.kind) {
                case PendingConfirm::Kind::OverwriteModifier:
                    // The old key goes with its ranges, then the new key is stored.
                    UnmarkKeyModifier(cfg, p.wantKeyboard, p.oldCode);
                    if (p.field) p.field->store(p.newCode, std::memory_order_relaxed);
                    dirty = true;
                    break;
                case PendingConfirm::Kind::ClearModifier:
                    UnmarkKeyModifier(cfg, p.wantKeyboard, p.oldCode);
                    if (p.field) p.field->store(-1, std::memory_order_relaxed);
                    dirty = true;
                    break;
                case PendingConfirm::Kind::MarkModifier:
                    // A modifier is exclusive: its normal bindings in other slots go, then the range is picked.
                    MarkModifierAtSlot(cfg, p.wantKeyboard, p.oldCode, p.slot, dirty);
                    break;
                default:
                    break;
            }
        }
        g_pendingConfirm = {};
    }

    // "Magic N". A language file may name one slot ("List_Magic1"); the others use the numbered text ("List_Magic").
    std::string SlotLabel(std::string_view key, int slot) {
        const int number = slot + 1;
        const auto own = IntegratedMagic::Strings::Get(std::format("{}{}", key, number), "");
        return own.empty() ? FormatLabel(key, "Magic {}", number) : own;
    }

    void DrawControlsTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        const auto n = static_cast<int>(cfg.SlotCount());

        if (g_selectedSlot >= n) {
            CancelFieldCapture();
            g_selectedSlot = n > 0 ? 0 : kHudPopupSlot;
        }

        ImGuiMCP::BeginChild("##CtrlList", ImGuiMCP::ImVec2{145.0f, 0.0f}, true);

        for (int slot = 0; slot < n; ++slot) {
            const auto& icfg = cfg.slotInput[static_cast<std::size_t>(slot)];
            const bool hasKey = SlotHasHotkey(icfg);

            const auto label = std::format("{}  {}", SlotLabel("List_Magic", slot), hasKey ? "*" : "-");

            // Gold on every slot a modifier gates, wherever the modifier was set.
            const bool isModded = SlotHasModifier(cfg, true, slot) || SlotHasModifier(cfg, false, slot);
            if (isModded) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Text, kModifierGoldText);
            const bool clicked = ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == slot);
            if (isModded) ImGuiMCP::PopStyleColor();
            if (clicked && (g_selectedSlot != slot)) {
                CancelFieldCapture();
                g_selectedSlot = slot;
            }
        }

        ImGuiMCP::Separator();

        {
            const bool hasKey = SlotHasHotkey(cfg.hudPopupInput);
            const auto label =
                std::format("{}  {}", IntegratedMagic::Strings::Get("List_HudPopup", "HUD Popup"), hasKey ? "*" : "-");
            if (ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == kHudPopupSlot) &&
                (g_selectedSlot != kHudPopupSlot)) {
                CancelFieldCapture();
                g_selectedSlot = kHudPopupSlot;
            }
        }

        {
            const auto used = [](const auto& m) { return m.Used(); };
            const bool hasAny =
                std::ranges::any_of(cfg.modifierKeyboard, used) || std::ranges::any_of(cfg.modifierGamepad, used);
            const auto label =
                std::format("{}  {}", IntegratedMagic::Strings::Get("List_Modifier", "Modifiers"), hasAny ? "*" : "-");
            if (ImGuiMCP::Selectable(label.c_str(), g_selectedSlot == kModifierSlot) &&
                (g_selectedSlot != kModifierSlot)) {
                CancelFieldCapture();
                g_selectedSlot = kModifierSlot;
            }
        }

        ImGuiMCP::EndChild();
        ImGuiMCP::SameLine();

        ImGuiMCP::BeginChild("##CtrlDetail", ImGuiMCP::ImVec2{0.0f, 0.0f}, true);

        if (g_selectedSlot == kModifierSlot) {
            DrawModifierDetailPanel(cfg, dirty);
        } else if (g_selectedSlot == kHudPopupSlot) {
            DrawDetailPanel(cfg.hudPopupInput, IntegratedMagic::Strings::Get("Detail_HudPopup", "HUD Popup").c_str(),
                            dirty, cfg, false);
        } else if (g_selectedSlot >= 0 && g_selectedSlot < n) {
            const auto title = SlotLabel("Detail_Magic", g_selectedSlot);
            DrawDetailPanel(cfg.slotInput[static_cast<std::size_t>(g_selectedSlot)], title.c_str(), dirty, cfg);
        }

        ImGuiMCP::EndChild();
    }
    void DrawAnchorWidget(bool& dirty) {
        using Anchor = IntegratedMagic::HudAnchor;
        struct AnchorCell {
            Anchor anchor;
            const char* label;
        };
        static constexpr AnchorCell kGrid[3][3] = {
            {{Anchor::TopLeft, "##TL"}, {Anchor::TopCenter, "##TC"}, {Anchor::TopRight, "##TR"}},
            {{Anchor::MiddleLeft, "##ML"}, {Anchor::Center, "##CC"}, {Anchor::MiddleRight, "##MR"}},
            {{Anchor::BottomLeft, "##BL"}, {Anchor::BottomCenter, "##BC"}, {Anchor::BottomRight, "##BR"}},
        };
        auto& st = IntegratedMagic::StyleConfig::Get();
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                if (col > 0) ImGuiMCP::SameLine(0.f, 2.f);
                const auto& cell = kGrid[row][col];
                const bool active = (st.hudAnchor == cell.anchor);
                if (active) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                if (ImGuiMCP::Button(cell.label, {28.f, 20.f})) {
                    st.hudAnchor = cell.anchor;
                    dirty = true;
                }
                if (active) ImGuiMCP::PopStyleColor();
            }
        }
    }

    void DrawShapeEditor(bool& dirty) {
        namespace S = IntegratedMagic::Strings;
        auto& shape = IntegratedMagic::StyleConfig::Get().slotShape;
        auto& verts = shape.vertices;

        constexpr float kCanvasSize = 200.f;
        constexpr float kRadius = 80.f;

        const ImGuiMCP::ImVec2 origin = ImGuiMCP::GetCursorScreenPos();
        const ImGuiMCP::ImVec2 center = {origin.x + kCanvasSize * 0.5f, origin.y + kCanvasSize * 0.5f};
        const ImGuiMCP::ImVec2 canvasEnd = {origin.x + kCanvasSize, origin.y + kCanvasSize};

        ImGuiMCP::InvisibleButton("##shapeeditorcanvas", {kCanvasSize, kCanvasSize});
        const bool canvasHovered = ImGuiMCP::IsItemHovered();

        ImGuiMCP::ImDrawList* dl = ImGuiMCP::GetWindowDrawList();
        namespace DL = ImGuiMCP::ImDrawListManager;

        DL::AddRectFilled(dl, origin, canvasEnd, IM_COL32(25, 25, 25, 220), 4.f, 0);
        DL::AddRect(dl, origin, canvasEnd, IM_COL32(80, 80, 80, 180), 4.f, 0, 1.f);
        DL::AddCircle(dl, center, kRadius, IM_COL32(55, 55, 55, 255), 48, 1.f);
        DL::AddLine(dl, {center.x - kRadius, center.y}, {center.x + kRadius, center.y}, IM_COL32(50, 50, 50, 200), 1.f);
        DL::AddLine(dl, {center.x, center.y - kRadius}, {center.x, center.y + kRadius}, IM_COL32(50, 50, 50, 200), 1.f);

        if (verts.size() >= 3) {
            for (const auto& t : IntegratedMagic::PolyFill::Triangulate(verts, center.x, center.y, kRadius))
                DL::AddTriangleFilled(dl, {t.ax, t.ay}, {t.bx, t.by}, {t.cx, t.cy}, IM_COL32(100, 160, 255, 50));

            for (const auto& v : verts) DL::PathLineTo(dl, {center.x + v.x * kRadius, center.y + v.y * kRadius});
            DL::PathStroke(dl, IM_COL32(100, 160, 255, 200), ImGuiMCP::ImDrawFlags_Closed, 1.5f);
        }

        const ImGuiMCP::ImVec2 mousePos = ImGuiMCP::GetIO()->MousePos;
        static int s_dragging = -1;

        for (int i = 0; i < static_cast<int>(verts.size()); ++i) {
            const ImGuiMCP::ImVec2 vp = {center.x + verts[i].x * kRadius, center.y + verts[i].y * kRadius};
            const float dx = mousePos.x - vp.x;
            const float dy = mousePos.y - vp.y;
            const bool hovered = canvasHovered && (dx * dx + dy * dy) < 64.f;

            if (hovered && ImGuiMCP::IsMouseClicked(0)) s_dragging = i;

            if (s_dragging == i && ImGuiMCP::IsMouseDown(0)) {
                verts[i].x = std::clamp((mousePos.x - center.x) / kRadius, -1.f, 1.f);
                verts[i].y = std::clamp((mousePos.y - center.y) / kRadius, -1.f, 1.f);
                shape.useCustomShape = true;
                dirty = true;
            }

            const ImGuiMCP::ImU32 col =
                (hovered || s_dragging == i) ? IM_COL32(255, 200, 80, 255) : IM_COL32(200, 200, 200, 220);
            DL::AddCircleFilled(dl, vp, 6.f, col, 12);
            DL::AddCircle(dl, vp, 6.f, IM_COL32(0, 0, 0, 180), 12, 1.f);

            if (hovered) ImGuiMCP::SetTooltip("%.2f, %.2f", verts[i].x, verts[i].y);
        }

        if (!ImGuiMCP::IsMouseDown(0)) s_dragging = -1;

        ImGuiMCP::Spacing();

        if (ImGuiMCP::Button(S::Get("Shape_AddVertex", "+ Vertex").c_str())) {
            if (verts.size() >= 2) {
                const auto& a = verts[verts.size() - 1];
                const auto& b = verts[0];
                verts.push_back({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f});
            } else {
                verts.push_back({0.f, -1.f});
            }
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        ImGuiMCP::BeginDisabled(verts.size() <= 3);
        if (ImGuiMCP::Button(S::Get("Shape_RemoveVertex", "- Vertex").c_str())) {
            verts.pop_back();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::EndDisabled();

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(S::Get("Shape_Presets", "Presets").c_str());
        ImGuiMCP::Spacing();

        if (ImGuiMCP::Button(S::Get("Shape_Circle", "Circle").c_str())) {
            shape.SetCircle(16);
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Square", "Square").c_str())) {
            shape.SetSquare();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Diamond", "Diamond").c_str())) {
            shape.SetDiamond();
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Star5", "Star (5)").c_str())) {
            shape.SetStar(5, 0.45f);
            shape.useCustomShape = true;
            dirty = true;
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(S::Get("Shape_Star6", "Star (6)").c_str())) {
            shape.SetStar(6, 0.45f);
            shape.useCustomShape = true;
            dirty = true;
        }
    }

    void DrawHudTab(bool& dirty) {
        namespace S = IntegratedMagic::Strings;
        auto& st = IntegratedMagic::StyleConfig::Get();

        auto colorEdit = [&](const char* label, std::uint32_t& col) {
            float c[4];
            c[0] = ((col >> 0) & 0xFF) / 255.f;
            c[1] = ((col >> 8) & 0xFF) / 255.f;
            c[2] = ((col >> 16) & 0xFF) / 255.f;
            c[3] = ((col >> 24) & 0xFF) / 255.f;
            if (ImGuiMCP::ColorEdit4(
                    label, c, ImGuiMCP::ImGuiColorEditFlags_AlphaBar | ImGuiMCP::ImGuiColorEditFlags_AlphaPreview)) {
                col = (static_cast<std::uint32_t>(c[3] * 255.f + .5f) << 24) |
                      (static_cast<std::uint32_t>(c[2] * 255.f + .5f) << 16) |
                      (static_cast<std::uint32_t>(c[1] * 255.f + .5f) << 8) |
                      static_cast<std::uint32_t>(c[0] * 255.f + .5f);
                dirty = true;
            }
        };
        auto u8Edit = [&](const char* label, std::uint8_t& val) {
            auto v = static_cast<int>(val);
            ImGuiMCP::SetNextItemWidth(150.f);
            if (ImGuiMCP::InputInt(label, &v, 5, 20)) {
                val = static_cast<std::uint8_t>(std::clamp(v, 0, 255));
                dirty = true;
            }
        };

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_InGame", "In-game HUD").c_str())) {
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Layout", "Layout").c_str());
            ImGuiMCP::Spacing();

            {
                using LT = IntegratedMagic::HudLayoutType;
                const std::string layoutNames =
                    S::Get("HUD_Layout_Circular", "Circular") + '\0' + S::Get("HUD_Layout_Horizontal", "Horizontal") +
                    '\0' + S::Get("HUD_Layout_Vertical", "Vertical") + '\0' + S::Get("HUD_Layout_Grid", "Grid") + '\0';
                auto layoutIdx = static_cast<int>(std::to_underlying(st.hudLayout));
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Layout_Label", "Layout##hudlayout").c_str(), &layoutIdx,
                                    layoutNames.c_str())) {
                    st.hudLayout = static_cast<LT>(layoutIdx);
                    dirty = true;
                }

                {
                    ImGuiMCP::SameLine();
                    ImGuiMCP::SetNextItemWidth(150.f);
                    float spacing = st.slotSpacing;
                    if (ImGuiMCP::InputFloat(S::Get("HUD_Spacing_Label", "Spacing##slotspacing").c_str(), &spacing, 1.f,
                                             5.f, "%.1f")) {
                        st.slotSpacing = spacing;
                        dirty = true;
                    }
                }
                if (st.hudLayout == LT::Grid) {
                    ImGuiMCP::SetNextItemWidth(150.f);
                    int cols = st.gridColumns;
                    if (ImGuiMCP::InputInt(S::Get("HUD_Columns_Label", "Columns##gridcols").c_str(), &cols, 1, 1)) {
                        st.gridColumns = std::max(1, cols);
                        dirty = true;
                    }
                }

                // Extra spacing (spec 022): horizontal and grid use X, vertical and grid use Y; circular ignores both.
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float sx = st.slotSpacingX;
                    ImGuiMCP::SliderFloat(S::Get("HUD_SpacingX_Label", "Extra horizontal spacing##slotspacingx").c_str(),
                                          &sx, 0.f, IntegratedMagic::kSlotSpacingExtraMax, "%.0f")) {
                    st.slotSpacingX = IntegratedMagic::NormalizeSlotSpacingExtra(sx);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float sy = st.slotSpacingY;
                    ImGuiMCP::SliderFloat(S::Get("HUD_SpacingY_Label", "Extra vertical spacing##slotspacingy").c_str(),
                                          &sy, 0.f, IntegratedMagic::kSlotSpacingExtraMax, "%.0f")) {
                    st.slotSpacingY = IntegratedMagic::NormalizeSlotSpacingExtra(sy);
                    dirty = true;
                }

                if (bool grid = st.twoSpellGrid;
                    ImGuiMCP::Checkbox(S::Get("HUD_TwoSpellGrid", "Two-spell slots as a 2x2 grid##twospellgrid").c_str(),
                                       &grid)) {
                    st.twoSpellGrid = grid;
                    dirty = true;
                }
                if (ImGuiMCP::IsItemHovered()) {
                    ImGuiMCP::SetTooltip("%s", S::Get("HUD_TwoSpellGrid_Tip",
                                                      "A slot with two different spells shows both spell icons on top\n"
                                                      "and their type icons below, each in a quarter of the slot.")
                                                   .c_str());
                }
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Position", "Position").c_str());
            ImGuiMCP::Spacing();

            DrawAnchorWidget(dirty);

            ImGuiMCP::SameLine(0.f, 16.f);
            ImGuiMCP::BeginGroup();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float ox = st.hudOffsetX;
                ImGuiMCP::InputFloat(S::Get("HUD_OffsetX_Label", "X##hudox").c_str(), &ox, 1.f, 5.f, "%.0f")) {
                st.hudOffsetX = ox;
                dirty = true;
            }
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float oy = st.hudOffsetY;
                ImGuiMCP::InputFloat(S::Get("HUD_OffsetY_Label", "Y##hudoy").c_str(), &oy, 1.f, 5.f, "%.0f")) {
                st.hudOffsetY = oy;
                dirty = true;
            }
            ImGuiMCP::EndGroup();

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Slots", "Slots").c_str());
            ImGuiMCP::Spacing();

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float sr = st.slotRadius; ImGuiMCP::InputFloat(
                        S::Get("HUD_SlotRadius_Label", "Radius##slotradius").c_str(), &sr, 1.f, 5.f, "%.1f")) {
                    st.slotRadius = sr;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float rw = st.slotRingWidth; ImGuiMCP::InputFloat(
                        S::Get("HUD_RingWidth_Label", "Ring Width##ringwidth").c_str(), &rw, 0.5f, 1.f, "%.1f")) {
                    st.slotRingWidth = std::max(0.f, rw);
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float as = st.slotActiveScale; ImGuiMCP::InputFloat(
                        S::Get("HUD_ActiveScale_Label", "Active##activescale").c_str(), &as, 0.05f, 0.1f, "%.2f")) {
                    st.slotActiveScale = as;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float ms = st.slotModifierScale; ImGuiMCP::InputFloat(
                        S::Get("HUD_ModifierScale_Label", "Modifier##modscale").c_str(), &ms, 0.05f, 0.1f, "%.2f")) {
                    st.slotModifierScale = ms;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float ns = st.slotNeighborScale;
                    ImGuiMCP::InputFloat(S::Get("HUD_NeighborScale_Label", "Neighbor##neighborscale").c_str(), &ns,
                                         0.05f, 0.1f, "%.2f")) {
                    st.slotNeighborScale = ns;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float et = st.slotExpandTime; ImGuiMCP::InputFloat(
                        S::Get("HUD_ExpandTime_Label", "Expand##expandtime").c_str(), &et, 0.01f, 0.05f, "%.2f")) {
                    st.slotExpandTime = std::max(0.f, et);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float rt = st.slotRetractTime;
                if (ImGuiMCP::InputFloat(S::Get("HUD_RetractTime_Label", "Retract##retracttime").c_str(), &rt, 0.01f,
                                         0.05f, "%.2f")) {
                    st.slotRetractTime = std::max(0.f, rt);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();

            {
                bool showNames = st.showSpellNamesInHud;
                if (ImGuiMCP::Checkbox(S::Get("HUD_ShowSpellNames", "Show spell names##showspellnames").c_str(),
                                       &showNames)) {
                    st.showSpellNamesInHud = showNames;
                    dirty = true;
                }
            }

            if (st.showSpellNamesInHud) {
                ImGuiMCP::Spacing();

                // Same order as IntegratedMagic::ButtonLabelCorner.
                const std::string posNames =
                    S::Get("HUD_SpellNamePos_Top", "Top") + '\0' + S::Get("HUD_SpellNamePos_Right", "Right") + '\0' +
                    S::Get("HUD_SpellNamePos_Bottom", "Bottom") + '\0' + S::Get("HUD_SpellNamePos_Left", "Left") +
                    '\0' + S::Get("HUD_SpellNamePos_TowardCenter", "Toward Center") + '\0' +
                    S::Get("HUD_SpellNamePos_AwayFromCenter", "Away from Center") + '\0';
                auto posIdx = static_cast<int>(st.spellNamePosition);
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::Combo(S::Get("HUD_SpellNamePos", "Position##spellnamepos").c_str(), &posIdx,
                                    posNames.c_str())) {
                    st.spellNamePosition = static_cast<IntegratedMagic::ButtonLabelCorner>(posIdx);
                    dirty = true;
                }

                ImGuiMCP::SetNextItemWidth(150.f);
                float snp = st.spellNamePadding;
                if (ImGuiMCP::InputFloat(S::Get("HUD_SpellNamePadding", "Padding##spellnamepadding").c_str(), &snp, 1.f,
                                         5.f, "%.1f")) {
                    st.spellNamePadding = std::max(0.f, snp);
                    dirty = true;
                }

                // Spell name size in percent of the base font; the HUD rebuilds its font once the value settles
                // (spec 011).
                ImGuiMCP::SetNextItemWidth(150.f);
                int pct = static_cast<int>(std::lround(st.spellNameScale * 100.f));
                if (ImGuiMCP::InputInt(S::Get("HUD_SpellNameSize", "Size (%)##spellnamesize").c_str(), &pct, 5, 25)) {
                    st.spellNameScale = IntegratedMagic::NormalizeSpellNameScale(static_cast<float>(pct) / 100.f);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Icons", "Icons").c_str());
            ImGuiMCP::Spacing();

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float isf = st.iconSizeFactor; ImGuiMCP::InputFloat(
                        S::Get("HUD_IconSize_Label", "Size##iconsizefactor").c_str(), &isf, 0.05f, 0.1f, "%.2f")) {
                    st.iconSizeFactor = std::clamp(isf, 0.1f, 2.f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float iof = st.iconOffsetFactor;
                if (ImGuiMCP::InputFloat(S::Get("HUD_IconOffset_Label", "Offset##iconoffsetfactor").c_str(), &iof,
                                         0.05f, 0.1f, "%.2f")) {
                    st.iconOffsetFactor = std::clamp(iof, 0.f, 1.f);
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            // The alpha is the tint amount (alpha 0 = no tint, the default), scaled by Tint Strength.
            colorEdit(S::Get("HUD_Icon_TintColor", "Tint Color##icontintcolor").c_str(), st.iconTintColor);

            ImGuiMCP::Spacing();
            {
                auto sat = static_cast<int>(st.iconSaturation);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Icon_Saturation", "Saturation##iconsat").c_str(), &sat, 5, 20)) {
                    st.iconSaturation = static_cast<std::uint8_t>(std::clamp(sat, 0, 255));
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                auto bri = static_cast<int>(st.iconBrightness);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Icon_Brightness", "Brightness##iconbri").c_str(), &bri, 5, 20)) {
                    st.iconBrightness = static_cast<std::uint8_t>(std::clamp(bri, 0, 255));
                    dirty = true;
                }
            }
            {
                float ts = st.iconTintStrength;
                ImGuiMCP::SetNextItemWidth(200.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Icon_TintStrength", "Tint Strength##icontintstrength").c_str(),
                                          &ts, 0.f, 1.f, "%.2f")) {
                    st.iconTintStrength = ts;
                    dirty = true;
                }
                if (ImGuiMCP::IsItemHovered())
                    ImGuiMCP::SetTooltip("%s", S::Get("HUD_Icon_TintStrength_Tip",
                                                      "0 = no tint  |  1 = full strength (scaled by Tint Color alpha)")
                                                   .c_str());
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Text", "Text").c_str());
            ImGuiMCP::Spacing();

            colorEdit(S::Get("HUD_Text_Color", "Text Color##textcolor").c_str(), st.textColor);

            ImGuiMCP::Spacing();

            {
                bool tsEnabled = st.textShadowEnabled;
                if (ImGuiMCP::Checkbox(S::Get("HUD_TextShadow_Enabled", "Text shadow##textshadowenabled").c_str(),
                                       &tsEnabled)) {
                    st.textShadowEnabled = tsEnabled;
                    dirty = true;
                }
            }
            if (st.textShadowEnabled) {
                colorEdit(S::Get("HUD_TextShadow_Color", "Shadow Color##textshadowcol").c_str(), st.textShadowColor);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float tsx = st.textShadowOffsetX; ImGuiMCP::InputFloat(
                        S::Get("HUD_TextShadow_OffsetX", "Offset X##textshadowox").c_str(), &tsx, 0.5f, 1.f, "%.1f")) {
                    st.textShadowOffsetX = tsx;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float tsy = st.textShadowOffsetY;
                if (ImGuiMCP::InputFloat(S::Get("HUD_TextShadow_OffsetY", "Offset Y##textshadowoy").c_str(), &tsy, 0.5f,
                                         1.f, "%.1f")) {
                    st.textShadowOffsetY = tsy;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_Popup", "Popup").c_str())) {
            ImGuiMCP::Spacing();

            {
                const std::string popupLayoutNames =
                    S::Get("HUD_Layout_Circular", "Circular") + '\0' + S::Get("HUD_Layout_Horizontal", "Horizontal") +
                    '\0' + S::Get("HUD_Layout_Vertical", "Vertical") + '\0' + S::Get("HUD_Layout_Grid", "Grid") + '\0' +
                    S::Get("HUD_Layout_Follow", "Follow HUD") + '\0';
                auto popupLayoutIdx = static_cast<int>(std::to_underlying(st.popupLayout));
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::Combo(S::Get("HUD_PopupLayout_Label", "Layout##popuplayout").c_str(), &popupLayoutIdx,
                                    popupLayoutNames.c_str())) {
                    st.popupLayout = static_cast<IntegratedMagic::HudLayoutType>(popupLayoutIdx);
                    dirty = true;
                }
                ImGuiMCP::Spacing();
            }

            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float psr = st.popupSlotRadius; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupSlotR_Label", "Slot R##popupslotradius").c_str(), &psr, 1.f, 5.f, "%.0f")) {
                    st.popupSlotRadius = std::max(1.f, psr);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float psg = st.popupSlotGap; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupGap_Label", "Gap##popupslotgap").c_str(), &psg, 1.f, 5.f, "%.0f")) {
                    st.popupSlotGap = psg;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float mww = st.modeWidgetW; ImGuiMCP::InputFloat(
                        S::Get("HUD_ModeWidgetW_Label", "Widget W##modewidgetw").c_str(), &mww, 1.f, 5.f, "%.0f")) {
                    st.modeWidgetW = std::max(1.f, mww);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                if (auto oa = static_cast<int>(st.overlayAlpha); ImGuiMCP::InputInt(
                        S::Get("HUD_OverlayAlpha_Label", "Overlay Alpha##overlayalpha").c_str(), &oa, 5, 20)) {
                    st.overlayAlpha = static_cast<std::uint8_t>(std::clamp(oa, 0, 255));
                    dirty = true;
                }

                ImGuiMCP::Spacing();

                ImGuiMCP::SetNextItemWidth(150.f);
                if (float pox = st.popupOffsetX; ImGuiMCP::InputFloat(
                        S::Get("HUD_PopupOffsetX_Label", "Offset X##popupox").c_str(), &pox, 1.f, 5.f, "%.0f")) {
                    st.popupOffsetX = pox;
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float poy = st.popupOffsetY;
                if (ImGuiMCP::InputFloat(S::Get("HUD_PopupOffsetY_Label", "Offset Y##popupoy").c_str(), &poy, 1.f, 5.f,
                                         "%.0f")) {
                    st.popupOffsetY = poy;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Section_Overlay", "Overlay").c_str());
            ImGuiMCP::Spacing();

            colorEdit(S::Get("HUD_Overlay_Color", "Color##overlaycolor").c_str(), st.overlayColor);
            {
                float vs = st.vignetteStrength;
                ImGuiMCP::SetNextItemWidth(200.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Vignette_Strength", "Vignette##vignettestrength").c_str(), &vs,
                                          0.f, 1.f, "%.2f")) {
                    st.vignetteStrength = vs;
                    dirty = true;
                }
            }
            if (st.vignetteStrength > 0.f) {
                colorEdit(S::Get("HUD_Vignette_Color", "Vignette Color##vignettecolor").c_str(), st.vignetteColor);
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_SlotShape", "Slot Shape").c_str())) {
            ImGuiMCP::Spacing();

            if (auto& shape = st.slotShape; !shape.useCustomShape) {
                ImGuiMCP::SeparatorText(S::Get("HUD_Section_Corner", "Corner Style").c_str());
                ImGuiMCP::Spacing();

                {
                    const std::string cornerNames = S::Get("HUD_Corner_Round", "Round") + '\0' +
                                                    S::Get("HUD_Corner_Square", "Square") + '\0' +
                                                    S::Get("HUD_Corner_Notched", "Notched") + '\0' +
                                                    S::Get("HUD_Corner_Chamfered", "Chamfered") + '\0';
                    auto csi = static_cast<int>(std::to_underlying(st.slotCornerStyle));
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::Combo(S::Get("HUD_CornerStyle_Label", "Style##cornerstyle").c_str(), &csi,
                                        cornerNames.c_str())) {
                        st.slotCornerStyle = static_cast<IntegratedMagic::CornerStyle>(csi);
                        dirty = true;
                    }
                    if (st.slotCornerStyle != IntegratedMagic::CornerStyle::Square) {
                        ImGuiMCP::SameLine();
                        float cs = st.slotCornerSize;
                        ImGuiMCP::SetNextItemWidth(150.f);
                        if (ImGuiMCP::InputFloat(S::Get("HUD_CornerSize_Label", "Size##cornersize").c_str(), &cs, 1.f,
                                                 5.f, "%.1f")) {
                            st.slotCornerSize = std::clamp(cs, 0.f, 32.f);
                            dirty = true;
                        }
                    }
                }

                ImGuiMCP::Spacing();
                if (ImGuiMCP::Button(S::Get("Shape_SwitchCustom", "Use custom shape...##switchcustom").c_str())) {
                    shape.useCustomShape = true;
                    dirty = true;
                }
            } else {
                ImGuiMCP::SeparatorText(S::Get("Shape_CustomShape", "Custom Shape").c_str());
                ImGuiMCP::Spacing();

                if (ImGuiMCP::Button(S::Get("Shape_SwitchCorner", "< Back to Corner Style##switchtocorner").c_str())) {
                    shape.useCustomShape = false;
                    dirty = true;
                }
                ImGuiMCP::Spacing();

                DrawShapeEditor(dirty);
            }

            ImGuiMCP::Spacing();
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_Modifier", "Modifier Button").c_str())) {
            ImGuiMCP::Spacing();

            const std::string modVisNames = S::Get("Item_ModVis_Never", "Never") + '\0' +
                                            S::Get("Item_ModVis_Always", "Always") + '\0' +
                                            S::Get("Item_ModVis_HideOnPress", "Hide on press") + '\0';
            auto modVisIdx = static_cast<int>(std::to_underlying(st.modifierWidgetVisibility));
            ImGuiMCP::SetNextItemWidth(180.f);
            if (ImGuiMCP::Combo(S::Get("Item_ModifierVisibility", "Visibility##modvis").c_str(), &modVisIdx,
                                modVisNames.c_str())) {
                st.modifierWidgetVisibility = static_cast<IntegratedMagic::ModifierWidgetVisibility>(modVisIdx);
                dirty = true;
            }
            ImGuiMCP::Spacing();

            ImGuiMCP::SetNextItemWidth(150.f);
            if (float mr = st.modifierWidgetRadius; ImGuiMCP::InputFloat(
                    S::Get("HUD_ModWidget_Radius", "Radius##modwidgetradius").c_str(), &mr, 1.f, 5.f, "%.1f")) {
                st.modifierWidgetRadius = std::max(1.f, mr);
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float mox = st.modifierWidgetOffsetX; ImGuiMCP::InputFloat(
                    S::Get("HUD_ModWidget_OffsetX", "X##modwidgetox").c_str(), &mox, 1.f, 5.f, "%.0f")) {
                st.modifierWidgetOffsetX = mox;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            float moy = st.modifierWidgetOffsetY;
            if (ImGuiMCP::InputFloat(S::Get("HUD_ModWidget_OffsetY", "Y##modwidgetoy").c_str(), &moy, 1.f, 5.f,
                                     "%.0f")) {
                st.modifierWidgetOffsetY = moy;
                dirty = true;
            }
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_ButtonLabels", "Button Labels").c_str())) {
            ImGuiMCP::Spacing();

            const std::string lblVisNames = S::Get("HUD_BtnLbl_Never", "Never") + '\0' +
                                            S::Get("HUD_BtnLbl_Always", "Always") + '\0' +
                                            S::Get("HUD_BtnLbl_OnModifier", "On modifier") + '\0';
            auto lblVisIdx = static_cast<int>(std::to_underlying(st.buttonLabelVisibility));
            ImGuiMCP::SetNextItemWidth(180.f);
            if (ImGuiMCP::Combo(S::Get("HUD_BtnLbl_Visibility", "Visibility##btnlblvis").c_str(), &lblVisIdx,
                                lblVisNames.c_str())) {
                st.buttonLabelVisibility = static_cast<IntegratedMagic::ButtonLabelVisibility>(lblVisIdx);
                dirty = true;
            }

            ImGuiMCP::Spacing();

            {
                using C = IntegratedMagic::ButtonLabelCorner;
                ImGuiMCP::TextDisabled("%s", S::Get("HUD_BtnLbl_Corner", "Corner").c_str());

                constexpr float kBtnSz = 28.f;
                constexpr float kGap = 2.f;
                constexpr float kInvis = kBtnSz + kGap;

                auto cornerBtn = [&](C corner, const char* id) {
                    const bool active = (st.buttonLabelCorner == corner);
                    if (active) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(id, {kBtnSz, kBtnSz})) {
                        st.buttonLabelCorner = corner;
                        dirty = true;
                    }
                    if (active) ImGuiMCP::PopStyleColor();
                };

                ImGuiMCP::Dummy({kInvis, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Top, "##BL_T");
                ImGuiMCP::SameLine(0.f, kGap);
                ImGuiMCP::Dummy({kInvis, kBtnSz});

                cornerBtn(C::Left, "##BL_L");
                ImGuiMCP::SameLine(0.f, kGap);
                ImGuiMCP::Dummy({kBtnSz, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Right, "##BL_R");

                ImGuiMCP::Dummy({kInvis, kBtnSz});
                ImGuiMCP::SameLine(0.f, kGap);
                cornerBtn(C::Bottom, "##BL_B");

                ImGuiMCP::SameLine(0.f, 20.f);
                ImGuiMCP::BeginGroup();
                {
                    const bool tc = (st.buttonLabelCorner == C::TowardCenter);
                    if (tc) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(S::Get("HUD_BtnLbl_TowardCenter", "Inward##tc").c_str(),
                                         {0.f, kBtnSz * 1.5f})) {
                        st.buttonLabelCorner = C::TowardCenter;
                        dirty = true;
                    }
                    if (tc) ImGuiMCP::PopStyleColor();
                }
                {
                    const bool ac = (st.buttonLabelCorner == C::AwayFromCenter);
                    if (ac) ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, IM_COL32(180, 120, 30, 220));
                    if (ImGuiMCP::Button(S::Get("HUD_BtnLbl_AwayFromCenter", "Outward##ac").c_str(),
                                         {0.f, kBtnSz * 1.5f})) {
                        st.buttonLabelCorner = C::AwayFromCenter;
                        dirty = true;
                    }
                    if (ac) ImGuiMCP::PopStyleColor();
                }
                ImGuiMCP::EndGroup();
            }

            ImGuiMCP::Spacing();

            ImGuiMCP::SetNextItemWidth(150.f);
            if (float iconSz = st.buttonLabelIconSize; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_IconSize", "Icon size##btnlblsz").c_str(), &iconSz, 1.f, 5.f, "%.0f")) {
                st.buttonLabelIconSize = std::max(4.f, iconSz);
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float iconSpc = st.buttonLabelIconSpacing; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_IconSpacing", "Spacing##btnlblspc").c_str(), &iconSpc, 1.f, 5.f, "%.0f")) {
                st.buttonLabelIconSpacing = iconSpc;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float margin = st.buttonLabelMargin; ImGuiMCP::InputFloat(
                    S::Get("HUD_BtnLbl_Margin", "Margin##btnlblmar").c_str(), &margin, 1.f, 5.f, "%.0f")) {
                st.buttonLabelMargin = margin;
                dirty = true;
            }

            ImGuiMCP::SetNextItemWidth(150.f);
            if (float ox2 = st.buttonLabelOffsetX;
                ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_OffsetX", "X##btnlblox").c_str(), &ox2, 1.f, 5.f, "%.0f")) {
                st.buttonLabelOffsetX = ox2;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            if (float oy2 = st.buttonLabelOffsetY;
                ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_OffsetY", "Y##btnlbloy").c_str(), &oy2, 1.f, 5.f, "%.0f")) {
                st.buttonLabelOffsetY = oy2;
                dirty = true;
            }
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(150.f);
            float ft = st.buttonLabelFadeTime;
            if (ImGuiMCP::InputFloat(S::Get("HUD_BtnLbl_FadeTime", "Fade##btnlblft").c_str(), &ft, 0.01f, 0.05f,
                                     "%.2f")) {
                st.buttonLabelFadeTime = std::max(0.f, ft);
                dirty = true;
            }
        }

        ImGuiMCP::Spacing();

        if (ImGuiMCP::CollapsingHeader(S::Get("HUD_Section_Colors", "Colors").c_str())) {
            ImGuiMCP::Spacing();

            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Slots", "Slots").c_str());
            colorEdit(S::Get("HUD_Color_BgActive", "Bg Active##slotbgactive").c_str(), st.slotBgActive);
            colorEdit(S::Get("HUD_Color_BgInactive", "Bg Inactive##slotbginactive").c_str(), st.slotBgInactive);
            colorEdit(S::Get("HUD_Color_RingInactive", "Ring Inactive##slotringinactive").c_str(), st.slotRingInactive);
            colorEdit(S::Get("HUD_Color_RingActive", "Ring Active##slotringactive").c_str(), st.slotRingActive);
            u8Edit(S::Get("HUD_Color_RingActiveAlpha", "Ring Active Alpha##slotringactivealpha").c_str(),
                   st.slotRingActiveAlpha);
            {
                ImGuiMCP::SetNextItemWidth(150.f);
                if (float rw = st.slotRingWidth; ImGuiMCP::InputFloat(
                        S::Get("HUD_Color_RingWidth", "Ring Width##slotrw").c_str(), &rw, 0.5f, 1.f, "%.1f")) {
                    st.slotRingWidth = std::clamp(rw, 0.f, 10.f);
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                ImGuiMCP::SetNextItemWidth(150.f);
                float rwa = st.slotRingWidthActive;
                if (ImGuiMCP::InputFloat(S::Get("HUD_Color_RingWidthActive", "Active Width##slotringwa").c_str(), &rwa,
                                         0.5f, 1.f, "%.1f")) {
                    st.slotRingWidthActive = std::clamp(rwa, 0.f, 10.f);
                    dirty = true;
                }
            }
            colorEdit(S::Get("HUD_Color_OuterRing", "Outer Ring##slotouterring").c_str(), st.slotOuterRingColor);
            {
                float orw = st.slotOuterRingWidth;
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputFloat(S::Get("HUD_Color_OuterRingWidth", "Outer Ring Width##slotouterrw").c_str(),
                                         &orw, 0.5f, 1.f, "%.1f")) {
                    st.slotOuterRingWidth = std::clamp(orw, 0.f, 10.f);
                    dirty = true;
                }
            }
            u8Edit(S::Get("HUD_Color_IconAlpha", "Icon Alpha##iconalpha").c_str(), st.iconAlpha);
            colorEdit(S::Get("HUD_Color_EmptySlot", "Empty Slot##emptyslotcolor").c_str(), st.emptySlotColor);

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Gradient", "Background Gradient").c_str());
            ImGuiMCP::Spacing();

            {
                const std::string gradNames = S::Get("HUD_Grad_None", "None") + '\0' +
                                              S::Get("HUD_Grad_Radial", "Radial") + '\0' +
                                              S::Get("HUD_Grad_Linear", "Linear") + '\0';
                auto gti = static_cast<int>(std::to_underlying(st.slotGradientType));
                ImGuiMCP::SetNextItemWidth(140.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Grad_Type", "Type##gradtype").c_str(), &gti, gradNames.c_str())) {
                    st.slotGradientType = static_cast<IntegratedMagic::GradientType>(gti);
                    dirty = true;
                }
            }
            if (st.slotGradientType != IntegratedMagic::GradientType::None) {
                colorEdit(S::Get("HUD_Grad_Start", "Start Color##gradstart").c_str(), st.slotGradientStart);
                colorEdit(S::Get("HUD_Grad_End", "End Color##gradend").c_str(), st.slotGradientEnd);
                if (st.slotGradientType == IntegratedMagic::GradientType::Linear) {
                    float ga = st.slotGradientAngle;
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::SliderFloat(S::Get("HUD_Grad_Angle", "Angle##gradangle").c_str(), &ga, 0.f, 360.f,
                                              "%.0f deg")) {
                        st.slotGradientAngle = ga;
                        dirty = true;
                    }
                } else {
                    float gro = st.slotGradientRadialOffset;
                    ImGuiMCP::SetNextItemWidth(160.f);
                    if (ImGuiMCP::SliderFloat(S::Get("HUD_Grad_RadialOffset", "Center Offset##gradradial").c_str(),
                                              &gro, -1.f, 1.f, "%.2f")) {
                        st.slotGradientRadialOffset = gro;
                        dirty = true;
                    }
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_RingCenter", "Ring Center").c_str());
            colorEdit(S::Get("HUD_Color_RingCenterFill", "Fill##ringcenterfill").c_str(), st.ringCenterFill);
            colorEdit(S::Get("HUD_Color_RingCenterBorder", "Border##ringcenterborder").c_str(), st.ringCenterBorder);

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Glow", "Glow").c_str());
            ImGuiMCP::Spacing();

            {
                const std::string glowStyleNames = S::Get("HUD_Glow_Ring", "Ring") + '\0' +
                                                   S::Get("HUD_Glow_Fill", "Fill") + '\0' +
                                                   S::Get("HUD_Glow_Both", "Both") + '\0';
                auto gsi = static_cast<int>(std::to_underlying(st.glowStyle));
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::Combo(S::Get("HUD_Glow_Style", "Style##glowstyle").c_str(), &gsi,
                                    glowStyleNames.c_str())) {
                    st.glowStyle = static_cast<IntegratedMagic::GlowStyle>(gsi);
                    dirty = true;
                }
            }

            {
                auto gl = static_cast<int>(st.glowLayers);
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputInt(S::Get("HUD_Glow_Layers", "Layers##glowlayers").c_str(), &gl, 1, 1)) {
                    st.glowLayers = static_cast<std::uint8_t>(std::clamp(gl, 1, 5));
                    dirty = true;
                }
                ImGuiMCP::SameLine();
                float gr = st.glowRadius;
                ImGuiMCP::SetNextItemWidth(150.f);
                if (ImGuiMCP::InputFloat(S::Get("HUD_Glow_Radius", "Radius##glowradius").c_str(), &gr, 0.5f, 1.f,
                                         "%.1f")) {
                    st.glowRadius = std::clamp(gr, 0.5f, 20.f);
                    dirty = true;
                }
            }

            {
                float gi = st.glowIntensity;
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Glow_Intensity", "Intensity##glowintensity").c_str(), &gi, 0.f,
                                          2.f, "%.2f")) {
                    st.glowIntensity = gi;
                    dirty = true;
                }
            }

            {
                float ps = st.pulseSpeed;
                ImGuiMCP::SetNextItemWidth(180.f);
                if (ImGuiMCP::SliderFloat(S::Get("HUD_Glow_PulseSpeed", "Pulse Speed##pulsespeed").c_str(), &ps, 0.f,
                                          20.f, "%.1f")) {
                    st.pulseSpeed = ps;
                    dirty = true;
                }
            }

            ImGuiMCP::Spacing();
            ImGuiMCP::SeparatorText(S::Get("HUD_Colors_Schools", "School Glow Colors").c_str());

            // Active-slot glow color per school. There is no per-school fill: every spell has an icon.
            auto schoolGlow = [&](std::string_view nameKey, std::string_view nameFallback, std::uint32_t& glow) {
                colorEdit((S::Get(nameKey, nameFallback) + "##g").c_str(), glow);
            };
            schoolGlow("HUD_School_Alteration", "Alteration", st.alterationGlow);
            schoolGlow("HUD_School_Conjuration", "Conjuration", st.conjurationGlow);
            schoolGlow("HUD_School_Destruction", "Destruction", st.destructionGlow);
            schoolGlow("HUD_School_Illusion", "Illusion", st.illusionGlow);
            schoolGlow("HUD_School_Restoration", "Restoration", st.restorationGlow);
            schoolGlow("HUD_School_Default", "Default", st.defaultGlow);
            ImGuiMCP::Spacing();
        }
    }

    // Spell cooldowns (spec 012, contract §2): the patch checkbox, the type x level table and the file hint.
    void DrawSpellCooldownsPatch(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        namespace S = IntegratedMagic::Strings;

        if (bool v = cfg.spellCooldownsPatch;
            ImGuiMCP::Checkbox(S::Get("Item_SpellCooldowns", "Spell cooldowns").c_str(), &v)) {
            cfg.spellCooldownsPatch = v;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", S::Get("Tooltip_SpellCooldowns",
                             "When enabled, a spell cast from a slot cannot be cast from any slot again until its\n"
                             "cooldown ends.\n"
                             "The time comes from the table below, or from SpellCooldowns.txt for listed spells.\n"
                             "Shouts and powers are not affected; see Separate shout cooldowns for shouts.")
                          .c_str());
        }

        struct RowLabel {
            const char* key;
            const char* fallback;
        };
        static constexpr std::array<RowLabel, IntegratedMagic::kCooldownTypeCount> kRows{{
            {"SpellType_Concentration", "Concentration"},
            {"SpellType_Cast", "Cast"},
            {"SpellType_Bound", "Bound weapon"},
        }};
        static constexpr std::array<RowLabel, IntegratedMagic::kSpellLevelCount> kLevels{{
            {"SpellLevel_Novice", "Novice"},
            {"SpellLevel_Apprentice", "Apprentice"},
            {"SpellLevel_Adept", "Adept"},
            {"SpellLevel_Expert", "Expert"},
            {"SpellLevel_Master", "Master"},
        }};

        // Unconditional pair (CLAUDE.md, SKSE menu pair rule).
        ImGuiMCP::BeginDisabled(!cfg.spellCooldownsPatch);
        if (const ImGuiMCP::ImGuiTableFlags kTableFlags =
                ImGuiMCP::ImGuiTableFlags_BordersOuter | ImGuiMCP::ImGuiTableFlags_BordersInnerV |
                ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_SizingFixedFit;
            ImGuiMCP::BeginTable("##SpellCooldowns", 1 + static_cast<int>(IntegratedMagic::kSpellLevelCount),
                                 kTableFlags)) {
            // Sized from the menu's font: a fixed width left room for one digit once the step buttons were drawn.
            // A value cell fits the widest value ("600.0 s"), its frame padding and the two step buttons, plus a
            // 2 px margin (was half a frame height: the cells looked too wide).
            const auto* style = ImGuiMCP::GetStyle();
            const float frameH = ImGuiMCP::GetFrameHeight();
            const float valueW = ImGuiMCP::CalcTextSize("600.0 s").x + style->FramePadding.x * 2.0f +
                                 2.0f * (frameH + style->ItemInnerSpacing.x) + 2.0f;
            float typeW = 0.0f;
            for (const auto& row : kRows) {
                typeW = std::max(typeW, ImGuiMCP::CalcTextSize(S::Get(row.key, row.fallback).c_str()).x);
            }
            ImGuiMCP::TableSetupColumn("##type", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
                                       typeW + style->FramePadding.x * 2.0f);
            for (const auto& lv : kLevels) {
                const std::string header = S::Get(lv.key, lv.fallback);
                const float headerW = ImGuiMCP::CalcTextSize(header.c_str()).x + style->FramePadding.x * 2.0f;
                ImGuiMCP::TableSetupColumn(header.c_str(), ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
                                           std::max(valueW, headerW));
            }
            ImGuiMCP::TableHeadersRow();

            for (std::size_t t = 0; t < IntegratedMagic::kCooldownTypeCount; ++t) {
                ImGuiMCP::PushID(static_cast<int>(t));
                ImGuiMCP::TableNextRow();
                ImGuiMCP::TableSetColumnIndex(0);
                ImGuiMCP::AlignTextToFramePadding();
                ImGuiMCP::TextUnformatted(S::Get(kRows[t].key, kRows[t].fallback).c_str());

                for (std::size_t l = 0; l < IntegratedMagic::kSpellLevelCount; ++l) {
                    ImGuiMCP::TableSetColumnIndex(static_cast<int>(l) + 1);
                    ImGuiMCP::PushID(static_cast<int>(l));
                    ImGuiMCP::SetNextItemWidth(-1.0f);
                    if (float v = cfg.spellCooldownSecs[t][l]; ImGuiMCP::InputFloat("##cd", &v, 0.5f, 5.0f, "%.1f s")) {
                        cfg.spellCooldownSecs[t][l] = IntegratedMagic::NormalizeSpellCooldownSecs(v);
                        dirty = true;
                    }
                    ImGuiMCP::PopID();
                }
                ImGuiMCP::PopID();
            }
            ImGuiMCP::EndTable();
        }
        ImGuiMCP::TextDisabled("%s", S::Get("Hint_SpellCooldownsFile",
                                            "Per-spell values: SpellCooldowns.txt (see SpellCooldowns.example.txt)")
                                         .c_str());
        ImGuiMCP::EndDisabled();
    }

    // Separate shout cooldowns (spec 013): the toggle, greyed with a warning while another per-shout cooldown mod is
    // loaded (research R8).
    void DrawSeparateShoutCooldownsPatch(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        namespace S = IntegratedMagic::Strings;

        const std::string_view conflict = IntegratedMagic::Config::MagicConfigAdapter::Get().ShoutCooldownConflict();
        const bool hasConflict = !conflict.empty();

        // An unconditional pair (SKSE menu pair rule, spec 006).
        ImGuiMCP::BeginDisabled(hasConflict);
        if (bool v = cfg.separateShoutCooldownsPatch;
            ImGuiMCP::Checkbox(S::Get("Item_SeparateShoutCooldowns", "Separate shout cooldowns").c_str(), &v)) {
            cfg.separateShoutCooldownsPatch = v;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s",
                S::Get("Tooltip_SeparateShoutCooldowns",
                       "When enabled, each shout has its own cooldown: using one shout does not block the others.\n"
                       "Applies to every shout you use, from a slot or with the game's shout key.\n"
                       "Powers are unchanged.")
                    .c_str());
        }
        ImGuiMCP::EndDisabled();

        if (hasConflict) {
            ImGuiMCP::TextColored(
                ImGuiMCP::ImVec4{1.0f, 0.6f, 0.2f, 1.0f}, "%s %.*s",
                S::Get("Warn_ShoutCooldownModDetected", "Disabled: this mod already gives shouts separate cooldowns:")
                    .c_str(),
                static_cast<int>(conflict.size()), conflict.data());
        }
    }

    void DrawPatchesTab(IntegratedMagic::MagicConfig& cfg, bool& dirty) {
        if (bool v1 = cfg.skipEquipAnimationPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_SkipEquipAnim", "Skip equip animation").c_str(), &v1)) {
            cfg.skipEquipAnimationPatch = v1;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_SkipEquipAnim",
                                                    "Skips the equip animation when activating a slot via hotkey.\n"
                                                    "Recommended for faster spell swapping.")
                          .c_str());
        }

        if (bool v2 = cfg.skipEquipAnimationOnReturnPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_SkipEquipAnimReturn", "Skip equip animation on return").c_str(),
                &v2)) {
            cfg.skipEquipAnimationOnReturnPatch = v2;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_SkipEquipAnimReturn",
                                                    "Skips the equip animation when restoring the previous snapshot\n"
                                                    "After exiting a slot.")
                          .c_str());
        }

        if (bool v3 = cfg.requireExclusiveHotkeyPatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_RequireExclusiveHotkey", "Require exclusive hotkey").c_str(),
                &v3)) {
            cfg.requireExclusiveHotkeyPatch = v3;
            dirty = true;
        }

        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_RequireExclusiveHotkey",
                                                    "When enabled, a hotkey combo only triggers if no other keys\n"
                                                    "are held at the same time. Prevents accidental activation\n"
                                                    "during combat or movement.")
                          .c_str());
        }

        if (bool v4 = cfg.pressBothAtSamePatch; ImGuiMCP::Checkbox(
                IntegratedMagic::Strings::Get("Item_PressBothAtSame", "Press both at the same time").c_str(), &v4)) {
            cfg.pressBothAtSamePatch = v4;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_PressBothAtSame",
                                                    "When enabled, all keys in a combo must be pressed within\n"
                                                    "0.2 seconds of each other.\n"
                                                    "Holding one key and pressing the other later will not activate\n"
                                                    "the slot.")
                          .c_str());
        }

        if (bool v6 = cfg.requireWeaponDrawnPatch;
            ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_RequireWeaponDrawn", "Require weapon drawn").c_str(),
                               &v6)) {
            cfg.requireWeaponDrawnPatch = v6;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip(
                "%s", IntegratedMagic::Strings::Get("Tooltip_RequireWeaponDrawn",
                                                    "When enabled, slot hotkeys only activate while your weapons are\n"
                                                    "drawn (or being drawn). With weapons sheathed the keys reach the\n"
                                                    "game. A slot already running is not affected.")
                          .c_str());
        }

        if (bool v5 = cfg.skipChannelingPatch;
            ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Item_SkipChanneling", "Skip channeling").c_str(), &v5)) {
            cfg.skipChannelingPatch = v5;
            dirty = true;
        }
        if (ImGuiMCP::IsItemHovered()) {
            ImGuiMCP::SetTooltip("%s",
                                 IntegratedMagic::Strings::Get(
                                     "Tooltip_SkipChanneling",
                                     "When enabled, Fire-and-Forget spells cast automatically (Automatic mode,\n"
                                     "or Press with auto-attack) skip the hand charging animation and fire instantly.\n"
                                     "Bound weapons are included; their summon animation is kept.\n"
                                     "Concentration spells are not affected.")
                                     .c_str());
        }

        DrawSpellCooldownsPatch(cfg, dirty);
        DrawSeparateShoutCooldownsPatch(cfg, dirty);
    }
}

// ---- Icons tab (spec 022, slice S5; ported from the fork's icon editor) ----

namespace {
    using IntegratedMagic::TextureManager;
    using IntegratedMagic::SpellIconType;

    RE::FormID g_iconSelectedForm{0};
    char g_iconFormFilter[128] = "";
    char g_iconSearch[128] = "";

    // The picker child's visible y range, in screen coordinates. A scrolled-out icon keeps an item rectangle that
    // drifts over the controls above the child, so a click counts only inside this range (fork fix for misclicks).
    float g_pickerTopY = 0.f;
    float g_pickerBottomY = 0.f;

    std::string LowerAscii(std::string_view s) {
        std::string out{s};
        for (auto& c : out) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    // Applies at once and saves the file (SpellSettingsDB::SetIcon). The entry is created first with the spell type's
    // default mode, so choosing an icon never changes how the spell casts.
    void ChooseIcon(RE::FormID formID, const std::string& key) {
        auto* form = formID ? RE::TESForm::LookupByID(formID) : nullptr;
        if (!form) return;
        (void)IntegratedMagic::Config::MagicConfigAdapter::Get().GetOrCreateSpellSettings(formID, form);
        IntegratedMagic::SpellSettingsDB::Get().SetIcon(form, key);
    }

    // The character's spells, powers and shouts: race and base spell lists, added spells (fork, SpellHotbar2's
    // rule). Passive spells and spells hidden from the Magic Menu are skipped.
    std::vector<RE::TESForm*> CollectCharacterForms() {
        std::vector<RE::TESForm*> out;
        auto* pc = RE::PlayerCharacter::GetSingleton();
        if (!pc) return out;

        constexpr auto kSpellHideInUI = static_cast<RE::SpellItem::SpellFlag>(1u << 15);
        std::unordered_set<RE::FormID> seen;
        const auto addSpell = [&](RE::SpellItem* spell) {
            if (!spell || spell->GetCastingType() == RE::MagicSystem::CastingType::kConstantEffect) return;
            if (spell->data.flags.any(kSpellHideInUI)) return;
            if (seen.insert(spell->GetFormID()).second) out.push_back(spell);
        };
        const auto addShout = [&](RE::TESShout* shout) {
            if (shout && seen.insert(shout->GetFormID()).second) out.push_back(shout);
        };

        if (auto* race = pc->GetRace(); race && race->actorEffects) {
            const auto* fx = race->actorEffects;
            for (std::uint32_t i = 0; i < fx->numSpells; ++i) addSpell(fx->spells[i]);
            for (std::uint32_t i = 0; i < fx->numShouts; ++i) addShout(fx->shouts[i]);
        }
        if (auto* base = pc->GetActorBase()) {
            if (const auto* list = base->GetSpellList()) {
                for (std::uint32_t i = 0; i < list->numSpells; ++i) addSpell(list->spells[i]);
                for (std::uint32_t i = 0; i < list->numShouts; ++i) addShout(list->shouts[i]);
            }
        }
        for (auto* spell : pc->GetActorRuntimeData().addedSpells) addSpell(spell);

        std::ranges::sort(out, [](const RE::TESForm* a, const RE::TESForm* b) {
            const char* na = a->GetName();
            const char* nb = b->GetName();
            if (!na || !*na) return nb && *nb;
            if (!nb || !*nb) return false;
            return _stricmp(na, nb) < 0;
        });
        return out;
    }

    void DrawIconImage(const TextureManager::Image& img, float size) {
        if (!img.valid()) {
            ImGuiMCP::Dummy(ImGuiMCP::ImVec2(size, size));
            return;
        }
        ImGuiMCP::Image(reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture), ImGuiMCP::ImVec2(size, size),
                        ImGuiMCP::ImVec2(img.u0, img.v0), ImGuiMCP::ImVec2(img.u1, img.v1));
    }

    // ---- Magnifier: a double-click on an icon opens an enlarged, draggable preview ----

    struct MagnifyState {
        bool open{false};
        bool focusRequested{false};
        void* texture{nullptr};
        float u0{0.f}, v0{0.f}, u1{1.f}, v1{1.f};
        std::string label;
    };
    MagnifyState g_magnify{};

    void OpenMagnify(void* texture, float u0, float v0, float u1, float v1, std::string label) {
        g_magnify = {true, true, texture, u0, v0, u1, v1, std::move(label)};
    }

    void DrawMagnifyPopup() {
        if (!g_magnify.open) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(300.f, 340.f), ImGuiMCP::ImGuiCond_Appearing);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Icons_MagnifyTitle", "Icon preview").c_str(),
                             &g_magnify.open, ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        if (g_magnify.focusRequested) {
            ImGuiMCP::SetWindowFocus();
            g_magnify.focusRequested = false;
        }
        if (g_magnify.texture) {
            ImGuiMCP::Image(static_cast<ImGuiMCP::ImTextureID>(g_magnify.texture), ImGuiMCP::ImVec2(256.f, 256.f),
                            ImGuiMCP::ImVec2(g_magnify.u0, g_magnify.v0), ImGuiMCP::ImVec2(g_magnify.u1, g_magnify.v1));
        }
        if (!g_magnify.label.empty()) ImGuiMCP::TextUnformatted(g_magnify.label.c_str());
        ImGuiMCP::End();
    }

    // ---- Picker hit-testing (fork): the item rectangle, the mouse, and the picker's visible range ----

    bool MouseInPickerRect(ImGuiMCP::ImVec2 mn, ImGuiMCP::ImVec2 mx) {
        const ImGuiMCP::ImVec2 mouse = ImGuiMCP::GetMousePos();
        const bool inPicker = mouse.y >= g_pickerTopY && mouse.y <= g_pickerBottomY;
        return inPicker && mouse.x >= mn.x && mouse.x <= mx.x && mouse.y >= mn.y && mouse.y <= mx.y;
    }

    // A single click binds only once the double-click time has passed without a second click, so a double-click
    // opens the magnifier without changing the icon (fork's delayed bind).
    struct PendingIconBind {
        bool active{false};
        RE::FormID formID{0};
        std::string key;
        double time{0.0};
    };
    PendingIconBind g_pendingBind{};

    void ProcessPendingIconBind() {
        if (!g_pendingBind.active) return;
        const double wait = static_cast<double>(ImGuiMCP::GetIO()->MouseDoubleClickTime);
        if (ImGuiMCP::GetTime() - g_pendingBind.time <= wait) return;
        ChooseIcon(g_pendingBind.formID, g_pendingBind.key);
        g_pendingBind = {};
    }

    // One picker icon. Returns after drawing; a click queues the bind, a double-click opens the magnifier.
    void PickerIcon(const char* id, void* texture, float u0, float v0, float u1, float v1, float size,
                    const std::string& key, const std::string& label) {
        ImGuiMCP::Button(id, ImGuiMCP::ImVec2(size, size));
        const ImGuiMCP::ImVec2 mn = ImGuiMCP::GetItemRectMin();
        const ImGuiMCP::ImVec2 mx = ImGuiMCP::GetItemRectMax();
        if (auto* dl = ImGuiMCP::GetWindowDrawList(); dl && texture) {
            constexpr float kPad = 2.f;
            ImGuiMCP::ImDrawListManager::AddImage(dl, static_cast<ImGuiMCP::ImTextureID>(texture),
                                                  ImGuiMCP::ImVec2(mn.x + kPad, mn.y + kPad),
                                                  ImGuiMCP::ImVec2(mx.x - kPad, mx.y - kPad), ImGuiMCP::ImVec2(u0, v0),
                                                  ImGuiMCP::ImVec2(u1, v1), IM_COL32(255, 255, 255, 255));
        }
        if (ImGuiMCP::IsItemHovered()) ImGuiMCP::SetTooltip("%s", label.c_str());
        // A scrolled-out icon is not drawn but keeps its rectangle: it never takes a click.
        if (!ImGuiMCP::IsItemVisible() || g_magnify.open || !MouseInPickerRect(mn, mx)) return;
        if (ImGuiMCP::IsMouseDoubleClicked(ImGuiMCP::ImGuiMouseButton_Left)) {
            g_pendingBind = {};
            OpenMagnify(texture, u0, v0, u1, v1, label);
        } else if (ImGuiMCP::IsMouseClicked(ImGuiMCP::ImGuiMouseButton_Left)) {
            g_pendingBind = {true, g_iconSelectedForm, key, ImGuiMCP::GetTime()};
        }
    }

    // Lays icons out left to right, wrapping at the child's right edge.
    void WrapAfterIcon(std::size_t i, std::size_t count, float size) {
        const float right = ImGuiMCP::GetWindowPos().x + ImGuiMCP::GetWindowContentRegionMax().x;
        const float next = ImGuiMCP::GetItemRectMax().x + 4.f + size;
        if (i + 1 < count && next < right) ImGuiMCP::SameLine();
    }

    std::string TypeGroupName(SpellIconType t) {
        using enum SpellIconType;
        switch (t) {
            case destruction:
                return IntegratedMagic::Strings::Get("School_Destruction", "Destruction");
            case restoration:
                return IntegratedMagic::Strings::Get("School_Restoration", "Restoration");
            case alteration:
                return IntegratedMagic::Strings::Get("School_Alteration", "Alteration");
            case conjuration:
                return IntegratedMagic::Strings::Get("School_Conjuration", "Conjuration");
            case illusion:
                return IntegratedMagic::Strings::Get("School_Illusion", "Illusion");
            case power:
                return IntegratedMagic::Strings::Get("School_Power", "Power");
            case shout:
                return IntegratedMagic::Strings::Get("School_Shout", "Shout");
            default:
                return IntegratedMagic::Strings::Get("School_Other", "Other");
        }
    }

    // The atlas icon's display name (AtlasIcon_<name>) and its search text, cached by name: the lower-cased display
    // and raw names and the display name's pinyin initials, the three MatchesSearch tests (spec 022, FR-030), built
    // once instead of per frame for thousands of icons.
    // Spec 023: the cache is rebuilt when the language changes (Strings::Version()).
    const std::pair<std::string, std::string>& AtlasIconLabel(const std::string& name) {
        static std::unordered_map<std::string, std::pair<std::string, std::string>> cache;
        static std::uint32_t cacheVersion = IntegratedMagic::Strings::Version();
        if (const auto version = IntegratedMagic::Strings::Version(); version != cacheVersion) {
            cache.clear();
            cacheVersion = version;
        }
        auto it = cache.find(name);
        if (it == cache.end()) {
            std::string display = IntegratedMagic::Strings::Get("AtlasIcon_" + name, name);
            std::string search = LowerAscii(display) + '\n' + LowerAscii(name) + '\n' +
                                 IntegratedMagic::UI::ToPinyinSearchKey(display);
            it = cache.emplace(name, std::pair{std::move(display), std::move(search)}).first;
        }
        return it->second;
    }

    void DrawIconFormList() {
        ImGuiMCP::TextUnformatted(IntegratedMagic::Strings::Get("Icons_Forms", "Spells, powers and shouts").c_str());
        ImGuiMCP::SetNextItemWidth(-1.0f);
        ImGuiMCP::InputTextWithHint("##IconFormFilter",
                                    IntegratedMagic::Strings::Get("Icons_FormSearchHint", "Search").c_str(),
                                    g_iconFormFilter, sizeof(g_iconFormFilter));
        ImGuiMCP::Spacing();

        const auto forms = CollectCharacterForms();
        if (forms.empty()) {
            ImGuiMCP::TextWrapped("%s", IntegratedMagic::Strings::Get("Icons_NoForms",
                                                                       "This character has no spell, power or shout.")
                                            .c_str());
            return;
        }

        const std::string_view filter = g_iconFormFilter;
        using enum SpellIconType;
        std::map<SpellIconType, std::vector<RE::TESForm*>> grouped;
        for (auto* form : forms) {
            const char* nm = form->GetName();
            if (!IntegratedMagic::UI::MatchesSearch(filter, (nm && *nm) ? nm : "", {})) continue;
            SpellIconType type = spell_default;
            if (const auto* spell = form->As<RE::SpellItem>())
                type = TextureManager::SpellTypeOf(spell);
            else if (form->As<RE::TESShout>())
                type = shout;
            if (type == destruction_fire || type == destruction_frost || type == destruction_shock) type = destruction;
            grouped[type].push_back(form);
        }

        static constexpr std::array kOrder{destruction, restoration, alteration, conjuration,
                                           illusion,    power,       shout,      spell_default};
        for (const auto type : kOrder) {
            const auto it = grouped.find(type);
            if (it == grouped.end()) continue;
            ImGuiMCP::SeparatorText(TypeGroupName(type).c_str());
            for (auto* form : it->second) {
                const char* nm = form->GetName();
                const char* name = (nm && *nm) ? nm : "?";
                const auto& img = TextureManager::GetFormIcon(form);
                ImGuiMCP::PushID(static_cast<int>(form->GetFormID()));
                // A double-click on the icon or on the name opens the magnifier.
                const auto magnifyOnDoubleClick = [&] {
                    if (ImGuiMCP::IsItemHovered() && ImGuiMCP::IsMouseDoubleClicked(ImGuiMCP::ImGuiMouseButton_Left))
                        OpenMagnify(img.texture, img.u0, img.v0, img.u1, img.v1, name);
                };
                DrawIconImage(img, 22.f);
                magnifyOnDoubleClick();
                ImGuiMCP::SameLine();
                if (ImGuiMCP::Selectable(name, g_iconSelectedForm == form->GetFormID()))
                    g_iconSelectedForm = form->GetFormID();
                magnifyOnDoubleClick();
                ImGuiMCP::PopID();
            }
        }
    }

    void DrawIconPicker(RE::TESForm* form, float pickerH) {
        {
            // The visible top stays fixed while the child scrolls: add the scroll back (fork).
            const ImGuiMCP::ImVec2 cursor = ImGuiMCP::GetCursorScreenPos();
            g_pickerTopY = cursor.y + ImGuiMCP::GetScrollY();
            g_pickerBottomY = g_pickerTopY + pickerH;
        }

        if (!form) {
            ImGuiMCP::TextDisabled(
                "%s", IntegratedMagic::Strings::Get("Icons_NoSelection", "Select a spell on the left.").c_str());
            return;
        }

        const char* nm = form->GetName();
        ImGuiMCP::TextUnformatted((nm && *nm) ? nm : "?");
        ImGuiMCP::Separator();
        ImGuiMCP::Spacing();

        const auto& current = TextureManager::GetFormIcon(form);
        DrawIconImage(current, 56.f);
        ImGuiMCP::SameLine();
        {
            const std::string chosen = IntegratedMagic::SpellSettingsDB::Get().GetIcon(form->GetFormID());
            ImGuiMCP::BeginGroup();
            if (chosen.empty())
                ImGuiMCP::TextDisabled("%s", IntegratedMagic::Strings::Get("Icons_Automatic_Label", "Automatic").c_str());
            else
                ImGuiMCP::TextDisabled("%s", chosen.c_str());
            if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Icons_Automatic", "Automatic").c_str())) {
                g_pendingBind = {};
                ChooseIcon(form->GetFormID(), "");
            }
            if (ImGuiMCP::IsItemHovered()) {
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get("Icons_Automatic_Tip",
                                                                         "Use the icon the mod picks by itself")
                                               .c_str());
            }
            ImGuiMCP::EndGroup();
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("Icons_TypeIcons", "Type icons").c_str());
        {
            constexpr float kBtn = 40.f;
            const auto stems = TextureManager::TypeIconStems();
            for (std::size_t i = 0; i < stems.size(); ++i) {
                const std::string key = "type:" + stems[i];
                const auto* img = TextureManager::GetChosenIcon(key);
                ImGuiMCP::PushID(static_cast<int>(100000 + i));
                PickerIcon("##type", img ? img->texture : nullptr, 0.f, 0.f, 1.f, 1.f, kBtn, key, stems[i]);
                WrapAfterIcon(i, stems.size(), kBtn);
                ImGuiMCP::PopID();
            }
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText(IntegratedMagic::Strings::Get("Icons_Atlas", "Atlas icons").c_str());
        ImGuiMCP::SetNextItemWidth(300.f);
        ImGuiMCP::InputTextWithHint("##IconAtlasSearch",
                                    IntegratedMagic::Strings::Get("Icons_SearchHint", "Search icons").c_str(),
                                    g_iconSearch, sizeof(g_iconSearch));
        ImGuiMCP::Spacing();

        auto stems = TextureManager::AtlasGroupStems();
        if (stems.empty()) {
            ImGuiMCP::TextDisabled(
                "%s", IntegratedMagic::Strings::Get("Icons_NoAtlas", "No icon atlas installed.").c_str());
            return;
        }
        // The fork's order: default and extra icons, the vanilla groups, then the rest alphabetically.
        static constexpr std::array<std::string_view, 6> kFirst{"default_icons",        "extra_icons",
                                                                "icons_vanilla",        "icons_vanilla_powers",
                                                                "icons_vanilla_potions", "icons_vanilla_poisons"};
        const auto rank = [](const std::string& s) {
            const auto it = std::ranges::find(kFirst, std::string_view{s});
            return std::pair{static_cast<int>(it - kFirst.begin()), s};
        };
        std::ranges::sort(stems, [&](const auto& a, const auto& b) { return rank(a) < rank(b); });

        const std::string search = LowerAscii(g_iconSearch);
        constexpr float kBtn = 56.f;
        for (const auto& stem : stems) {
            const auto& infos = TextureManager::AtlasGroupIcons(stem);
            std::vector<std::size_t> shown;
            shown.reserve(infos.size());
            for (std::size_t i = 0; i < infos.size(); ++i)
                if (search.empty() || AtlasIconLabel(infos[i].name).second.find(search) != std::string::npos)
                    shown.push_back(i);
            if (shown.empty()) continue;

            const std::string title =
                std::format("{} ({})###atlas_{}", IntegratedMagic::Strings::Get("Atlas_" + stem, stem), shown.size(),
                            stem);
            if (!ImGuiMCP::CollapsingHeader(title.c_str())) continue;

            // Opening a section loads its texture (lazy, spec 022).
            TextureManager::RequestAtlasGroup(stem);
            const auto* atlas = TextureManager::AtlasGroupTexture(stem);
            if (!atlas) {
                const bool failed = TextureManager::AtlasGroupState(stem) == TextureManager::AtlasState::Failed;
                ImGuiMCP::TextDisabled(
                    "%s", failed ? IntegratedMagic::Strings::Get("Icons_AtlasFailed", "Could not load this atlas.").c_str()
                                 : IntegratedMagic::Strings::Get("Icons_AtlasLoading", "Loading...").c_str());
                continue;
            }
            ImGuiMCP::PushID(stem.c_str());
            for (std::size_t k = 0; k < shown.size(); ++k) {
                const auto& info = infos[shown[k]];
                ImGuiMCP::PushID(static_cast<int>(shown[k]));
                PickerIcon("##ic", atlas->texture, info.u0, info.v0, info.u1, info.v1, kBtn,
                           "atlas:" + stem + "/" + info.name, AtlasIconLabel(info.name).first);
                WrapAfterIcon(k, shown.size(), kBtn);
                ImGuiMCP::PopID();
            }
            ImGuiMCP::PopID();
            ImGuiMCP::Spacing();
        }
    }

    void DrawIconsTab() {
        ImGuiMCP::Spacing();
        const ImGuiMCP::ImVec2 avail = ImGuiMCP::GetContentRegionAvail();
        const float pickerH = std::max(avail.y, 100.f);

        ImGuiMCP::BeginChild("##IconFormList", ImGuiMCP::ImVec2{360.0f, pickerH}, true);
        DrawIconFormList();
        ImGuiMCP::EndChild();

        ImGuiMCP::SameLine();
        ImGuiMCP::BeginChild("##IconPicker", ImGuiMCP::ImVec2{0.0f, pickerH}, true);
        DrawIconPicker(g_iconSelectedForm ? RE::TESForm::LookupByID(g_iconSelectedForm) : nullptr, pickerH);
        ImGuiMCP::EndChild();

        ProcessPendingIconBind();
    }
}

// ---- Presets tab (spec 022, slices S6 and S7; ported from the fork's presets tab) ----
// The menu reads and writes preset files only on clicks. It never applies a preset itself: Import loads the file
// and queues the data in Application::PresetController, which applies it on the frame path (research R9).

namespace {
    using Application::PresetController;
    using IntegratedMagic::PresetData;
    using IntegratedMagic::PresetDB;
    using IntegratedMagic::PresetError;
    using IntegratedMagic::StanceCondition;

    struct PresetRow {
        std::string name;
        PresetError error{PresetError::None};
    };
    std::vector<PresetRow> g_presetRows;
    bool g_presetRowsDirty{true};

    void RefreshPresetRows() {
        g_presetRows.clear();
        auto& db = PresetDB::Get();
        for (auto& name : db.List()) {
            PresetRow row{name};
            PresetData d;
            row.error = db.Load(name, d);
            g_presetRows.push_back(std::move(row));
        }
        g_presetRowsDirty = false;
    }

    std::string PresetErrorText(PresetError e) {
        switch (e) {
            case PresetError::NewerVersion:
                return IntegratedMagic::Strings::Get(
                    "Preset_Error_NewerVersion",
                    "This preset was made by a newer version of Integrated Magic. Nothing was changed.");
            case PresetError::Unreadable:
                return IntegratedMagic::Strings::Get("Preset_Error_Unreadable",
                                                     "This preset file cannot be read. Nothing was changed.");
            case PresetError::NotFound:
                return IntegratedMagic::Strings::Get("Preset_Error_NotFound", "The preset file was not found.");
            case PresetError::BadName:
                return IntegratedMagic::Strings::Get("Preset_Name_BadChar",
                                                     "A name cannot contain < > : \" / \\ | ? * or control characters.");
            case PresetError::WriteFailed:
                return IntegratedMagic::Strings::Get("Preset_Error_WriteFailed", "The preset file could not be written.");
            case PresetError::None:
            default:
                return {};
        }
    }

    std::string StanceLabel(StanceCondition s) {
        const auto name = IntegratedMagic::ToString(s);
        return IntegratedMagic::Strings::Get(std::string{"Stance_"} + std::string{name}, name);
    }

    // ---- Message window ----

    bool g_presetMessageOpen{false};
    std::string g_presetMessage;

    void ShowPresetMessage(std::string message) {
        g_presetMessage = std::move(message);
        g_presetMessageOpen = true;
    }

    void DrawPresetMessagePopup() {
        if (!g_presetMessageOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(440.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Preset_Title", "Presets").c_str(), &g_presetMessageOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::TextWrapped("%s", g_presetMessage.c_str());
        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str())) g_presetMessageOpen = false;
        ImGuiMCP::End();
    }

    // ---- Export, overwrite, delete ----

    void SavePresetAs(const std::string& name) {
        auto& db = PresetDB::Get();
        // The auto-switch settings live in the save, not in the file (spec 022 amendment): overwriting keeps them.
        PresetData data = PresetDB::CaptureCurrent(name);
        const auto err = db.Save(data);
        g_presetRowsDirty = true;
        ShowPresetMessage(err == PresetError::None ? FormatLabel("Preset_Saved", "Preset '{}' saved.", name)
                                                   : PresetErrorText(err));
    }

    struct PresetConfirm {
        enum class Kind : std::uint8_t { None, Overwrite, Delete } kind{Kind::None};
        std::string name;
        std::string message;
    };
    PresetConfirm g_presetConfirm{};

    void AskOverwrite(const std::string& name, const std::string& existing) {
        g_presetConfirm = {PresetConfirm::Kind::Overwrite, name,
                           FormatLabel("Preset_Confirm_Overwrite",
                                       "A preset named '{}' already exists. Overwrite it with the current setup?",
                                       existing)};
    }

    void DrawPresetConfirmPopup() {
        if (g_presetConfirm.kind == PresetConfirm::Kind::None) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(460.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        bool open = true;
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Confirm_Title", "Confirm").c_str(), &open,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        ImGuiMCP::TextWrapped("%s", g_presetConfirm.message.c_str());
        ImGuiMCP::Spacing();
        const bool ok = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Ok", "OK").c_str());
        ImGuiMCP::SameLine();
        const bool cancel = ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Cancel", "Cancel").c_str());
        ImGuiMCP::End();

        if (!ok && !cancel && open) return;
        const auto confirm = std::move(g_presetConfirm);
        g_presetConfirm = {};
        if (!ok) return;
        if (confirm.kind == PresetConfirm::Kind::Overwrite) {
            SavePresetAs(confirm.name);
        } else if (confirm.kind == PresetConfirm::Kind::Delete) {
            const bool removed = PresetDB::Get().Delete(confirm.name);
            g_presetRowsDirty = true;
            if (!removed) ShowPresetMessage(PresetErrorText(PresetError::NotFound));
        }
    }

    bool g_exportOpen{false};
    bool g_exportFocus{false};
    char g_exportName[260] = "";
    std::string g_exportError;

    void DrawPresetExportPopup() {
        if (!g_exportOpen) return;
        const ImGuiMCP::ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImGuiMCP::ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImGuiMCP::ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2(460.f, 0.f), ImGuiMCP::ImGuiCond_Appearing);
        if (!ImGuiMCP::Begin(IntegratedMagic::Strings::Get("Preset_ExportTitle", "Export preset").c_str(), &g_exportOpen,
                             ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        if (g_exportFocus) {
            ImGuiMCP::SetWindowFocus();
            g_exportFocus = false;
        }
        ImGuiMCP::TextWrapped("%s", IntegratedMagic::Strings::Get(
                                        "Preset_ExportDesc",
                                        "Saves the slot count, hotkeys, modifiers, layout, visual theme, slot spells "
                                        "and their cast settings under a name.")
                                        .c_str());
        ImGuiMCP::SetNextItemWidth(-1.0f);
        ImGuiMCP::InputTextWithHint("##PresetName", IntegratedMagic::Strings::Get("Preset_NameHint", "Preset name").c_str(),
                                    g_exportName, sizeof(g_exportName));
        if (!g_exportError.empty()) ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.f, 0.45f, 0.35f, 1.f), "%s", g_exportError.c_str());
        ImGuiMCP::Spacing();

        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_Save", "Save").c_str())) {
            std::string name;
            switch (PresetDB::ValidateName(g_exportName, name)) {
                case IntegratedMagic::PresetNameCheck::Empty:
                    g_exportError = IntegratedMagic::Strings::Get("Preset_Name_Empty", "Enter a name.");
                    break;
                case IntegratedMagic::PresetNameCheck::TooLong:
                    g_exportError = FormatLabel("Preset_Name_TooLong", "A name has at most {} characters.",
                                                PresetDB::kMaxNameChars);
                    break;
                case IntegratedMagic::PresetNameCheck::BadChar:
                    g_exportError = PresetErrorText(PresetError::BadName);
                    break;
                case IntegratedMagic::PresetNameCheck::Ok:
                    g_exportError.clear();
                    g_exportOpen = false;
                    if (const auto existing = PresetDB::Get().FindExisting(name))
                        AskOverwrite(name, *existing);
                    else
                        SavePresetAs(name);
                    break;
            }
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Btn_Cancel", "Cancel").c_str())) g_exportOpen = false;
        ImGuiMCP::End();
    }

    // ---- Import ----

    void ImportPreset(const std::string& name) {
        PresetData data;
        if (const auto err = PresetDB::Get().Load(name, data); err != PresetError::None) {
            ShowPresetMessage(PresetErrorText(err));  // nothing queued: the setup stays as it is
            return;
        }
        PresetController::Get().RequestApply(std::move(data), PresetController::ApplyMode::Full, true);
    }

    // The result of an import the controller applied (polled every menu frame, whatever tab is shown).
    void PollPresetResult() {
        const auto result = PresetController::Get().TakeLastResult();
        if (!result) return;
        // The new slot count may have removed the selected Controls row.
        if (g_selectedSlot >= static_cast<int>(IntegratedMagic::GetMagicConfig().SlotCount())) {
            CancelFieldCapture();
            g_selectedSlot = 0;
        }
        if (result->skipped > 0)
            ShowPresetMessage(FormatLabel("Preset_ImportedSkipped",
                                          "Preset '{}' imported. {} spell(s) skipped: their plugin is not loaded.",
                                          result->name, result->skipped));
        else
            ShowPresetMessage(FormatLabel("Preset_Imported", "Preset '{}' imported.", result->name));
    }

    // ---- Auto-switch (slice S7) ----

    // Auto-switch is a setting of the loaded save, stored with its slots at the next save (spec 022 amendment).
    void SetPresetAutoSwitch(const std::string& name, bool enabled, StanceCondition stance) {
        PresetDB::Get().SetBinding(name, enabled, stance);
    }

    // ---- Preview: the preset drawn as the HUD would draw it, with its own theme, in a draggable window ----

    struct PreviewSlot {
        const RE::SpellItem* left{nullptr};
        const RE::SpellItem* right{nullptr};
        const RE::TESForm* voice{nullptr};
        bool leftOwned{true};
        bool rightOwned{true};
        bool voiceOwned{true};
        bool missing{false};  // a form of the slot is not loaded
        std::string nameTop;
        std::string nameBottom;
        std::vector<int> gating;
        std::vector<int> keys;
    };

    struct PreviewState {
        bool open{false};
        bool focus{false};
        std::string name;
        PresetData data;
        std::optional<IntegratedMagic::StyleConfig> style;
        std::vector<PreviewSlot> slots;
        bool keyboard{true};
    };
    PreviewState g_preview{};

    std::string FormName(const RE::TESForm* form) {
        const char* n = form ? form->GetName() : nullptr;
        return (n && *n) ? std::string{n} : std::string{};
    }

    void OpenPresetPreview(const std::string& name) {
        PresetData data;
        if (const auto err = PresetDB::Get().Load(name, data); err != PresetError::None) {
            ShowPresetMessage(PresetErrorText(err));
            return;
        }
        PreviewState p;
        p.open = true;
        p.focus = true;
        p.name = name;
        p.style.emplace(IntegratedMagic::StyleConfig::FromIniText(data.styleIni));
        p.keyboard = p.style->buttonIconType == IntegratedMagic::ButtonIconType::Keyboard;

        const IntegratedMagic::StableKeyResolver resolver;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto owned = [player](const RE::TESForm* form) {
            if (!player || !form) return true;
            if (const auto* shout = form->As<RE::TESShout>())
                return IntegratedMagic::PlayerCanUseShout(player, shout) == IntegratedMagic::OwnershipReason::Owned;
            if (const auto* spell = form->As<RE::SpellItem>())
                return IntegratedMagic::PlayerHasSpell(player, spell) == IntegratedMagic::OwnershipReason::Owned;
            return true;
        };
        const std::string notInstalled = IntegratedMagic::Strings::Get("Preset_NotInstalled", "(not installed)");

        const int slotCount = static_cast<int>(data.slotCount);
        const auto& mods = p.keyboard ? data.modKb : data.modGp;
        const auto isModifier = [&mods](int code) {
            return std::ranges::any_of(mods, [code](const auto& m) { return m.Used() && m.code == code; });
        };

        p.slots.resize(static_cast<std::size_t>(slotCount));
        for (int i = 0; i < slotCount; ++i) {
            auto& s = p.slots[static_cast<std::size_t>(i)];
            const auto idx = static_cast<std::size_t>(i);
            const PresetData::Slot keys = idx < data.slots.size() ? data.slots[idx] : PresetData::Slot{};
            const auto lookup = [&](const std::string& key) -> const RE::TESForm* {
                if (key.empty()) return nullptr;
                const auto id = resolver.Resolve(key);
                const auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
                if (!form) s.missing = true;
                return form;
            };
            const auto* lf = lookup(keys.left);
            const auto* rf = lookup(keys.right);
            const auto* vf = lookup(keys.shout);
            s.left = lf ? lf->As<RE::SpellItem>() : nullptr;
            s.right = rf ? rf->As<RE::SpellItem>() : nullptr;
            s.voice = (vf && (vf->Is(RE::FormType::Shout) || vf->Is(RE::FormType::Spell))) ? vf : nullptr;
            s.leftOwned = owned(s.left);
            s.rightOwned = owned(s.right);
            s.voiceOwned = owned(s.voice);

            if (s.voice) {
                s.nameTop = FormName(s.voice);
            } else if (s.left && s.right && s.left != s.right) {
                s.nameTop = FormName(s.left);
                s.nameBottom = FormName(s.right);
            } else if (s.left || s.right) {
                s.nameTop = FormName(s.right ? s.right : s.left);
            }
            if (s.missing && s.nameTop.empty()) s.nameTop = notInstalled;

            for (const auto& m : mods)
                if (m.Used() && m.InRange(i, slotCount)) s.gating.push_back(m.code);
            const auto hk = idx < data.hotkeys.size() ? data.hotkeys[idx] : PresetData::Hotkeys{};
            for (const int c : p.keyboard ? hk.kb : hk.gp)
                if (c >= 0 && !isModifier(c)) s.keys.push_back(c);
        }
        p.data = std::move(data);
        g_preview = std::move(p);
    }

    void DrawPresetPreview() {
        if (!g_preview.open || !g_preview.style) return;
        namespace DL = ImGuiMCP::ImDrawListManager;
        using ImGuiMCP::ImVec2;

        const auto& st = *g_preview.style;
        const auto& data = g_preview.data;
        const int n = static_cast<int>(g_preview.slots.size());
        const auto layout = data.hudLayout;
        const float r = st.slotRadius;
        const auto half = IntegratedMagic::SlotLayout::BoundingHalf(layout, n, r, st.slotSpacing, st.slotSpacingX,
                                                                    st.slotSpacingY, data.gridColumns);
        const float lineH = ImGuiMCP::GetTextLineHeight();
        const float labelRoom = st.buttonLabelIconSize + std::abs(st.buttonLabelMargin) +
                                std::max(std::abs(st.buttonLabelOffsetX), std::abs(st.buttonLabelOffsetY)) + 8.f;
        const float nameRoom = lineH * 2.f + 8.f;
        const ImVec2 canvasSize{2.f * (half.x + labelRoom) + 160.f, 2.f * (half.y + labelRoom) + nameRoom};

        const ImVec2 disp = ImGuiMCP::GetIO()->DisplaySize;
        ImGuiMCP::SetNextWindowPos(ImVec2(disp.x * 0.5f, disp.y * 0.5f), ImGuiMCP::ImGuiCond_Appearing,
                                   ImVec2(0.5f, 0.5f));
        ImGuiMCP::SetNextWindowSize(
            ImVec2(std::clamp(canvasSize.x + 32.f, 360.f, std::max(disp.x - 60.f, 360.f)),
                   std::clamp(canvasSize.y + lineH * 2.f + 64.f, 260.f, std::max(disp.y - 60.f, 260.f))),
            ImGuiMCP::ImGuiCond_Appearing);
        const std::string title =
            FormatLabel("Preset_PreviewTitle", "Preset preview: {}", g_preview.name) + "###IMAGIC_PresetPreview";
        if (!ImGuiMCP::Begin(title.c_str(), &g_preview.open, ImGuiMCP::ImGuiWindowFlags_NoCollapse)) {
            ImGuiMCP::End();
            return;
        }
        if (g_preview.focus) {
            ImGuiMCP::SetWindowFocus();
            g_preview.focus = false;
        }

        static constexpr std::array<const char*, 4> kLayoutKeys{"HUD_Layout_Circular", "HUD_Layout_Horizontal",
                                                                "HUD_Layout_Vertical", "HUD_Layout_Grid"};
        static constexpr std::array<const char*, 4> kLayoutEnglish{"Circular", "Horizontal", "Vertical", "Grid"};
        const auto li = std::min<std::size_t>(static_cast<std::size_t>(layout), kLayoutKeys.size() - 1);
        ImGuiMCP::TextUnformatted(FormatLabel("Preset_PreviewHeader", "Slots: {}   Layout: {}", n,
                                              IntegratedMagic::Strings::Get(kLayoutKeys[li], kLayoutEnglish[li]))
                                      .c_str());

        const ImVec2 origin = ImGuiMCP::GetCursorScreenPos();
        ImGuiMCP::InvisibleButton("##PresetPreviewCanvas", canvasSize);
        ImGuiMCP::ImDrawList* dl = ImGuiMCP::GetWindowDrawList();
        if (!dl) {
            ImGuiMCP::End();
            return;
        }

        std::array<IntegratedMagic::LayoutVec2, IntegratedMagic::SlotLayout::kMaxSlots> rel{};
        IntegratedMagic::SlotLayout::Compute(layout, n, r, st.slotSpacing, st.slotSpacingX, st.slotSpacingY,
                                             data.gridColumns, rel.data());
        const ImVec2 center{origin.x + canvasSize.x * 0.5f, origin.y + nameRoom + labelRoom + half.y};

        const auto fillShape = [&](ImVec2 c, float rr, ImGuiMCP::ImU32 col) {
            const auto& shape = st.slotShape;
            if (shape.useCustomShape && shape.vertices.size() >= 3) {
                std::vector<ImVec2> pts;
                pts.reserve(shape.vertices.size());
                for (const auto& v : shape.vertices) pts.emplace_back(c.x + v.x * rr, c.y + v.y * rr);
                DL::AddConcavePolyFilled(dl, pts.data(), static_cast<int>(pts.size()), col);
                return;
            }
            switch (st.slotCornerStyle) {
                case IntegratedMagic::CornerStyle::Square:
                    DL::AddRectFilled(dl, ImVec2(c.x - rr, c.y - rr), ImVec2(c.x + rr, c.y + rr), col, 0.f, 0);
                    break;
                case IntegratedMagic::CornerStyle::Round:
                    DL::AddCircleFilled(dl, c, rr, col, 48);
                    break;
                default: {
                    const float cc = std::clamp(st.slotCornerSize, 0.f, rr * 0.8f);
                    const std::array<ImVec2, 8> pts{
                        ImVec2(c.x - rr + cc, c.y - rr), ImVec2(c.x + rr - cc, c.y - rr), ImVec2(c.x + rr, c.y - rr + cc),
                        ImVec2(c.x + rr, c.y + rr - cc), ImVec2(c.x + rr - cc, c.y + rr), ImVec2(c.x - rr + cc, c.y + rr),
                        ImVec2(c.x - rr, c.y + rr - cc), ImVec2(c.x - rr, c.y - rr + cc)};
                    DL::AddConvexPolyFilled(dl, pts.data(), static_cast<int>(pts.size()), col);
                    break;
                }
            }
        };
        const auto strokeShape = [&](ImVec2 c, float rr, ImGuiMCP::ImU32 col, float w) {
            const auto& shape = st.slotShape;
            if (shape.useCustomShape && shape.vertices.size() >= 3) {
                std::vector<ImVec2> pts;
                for (const auto& v : shape.vertices) pts.emplace_back(c.x + v.x * rr, c.y + v.y * rr);
                DL::AddPolyline(dl, pts.data(), static_cast<int>(pts.size()), col, ImGuiMCP::ImDrawFlags_Closed, w);
                return;
            }
            switch (st.slotCornerStyle) {
                case IntegratedMagic::CornerStyle::Square:
                    DL::AddRect(dl, ImVec2(c.x - rr, c.y - rr), ImVec2(c.x + rr, c.y + rr), col, 0.f, 0, w);
                    break;
                case IntegratedMagic::CornerStyle::Round:
                    DL::AddCircle(dl, c, rr, col, 48, w);
                    break;
                default: {
                    const float cc = std::clamp(st.slotCornerSize, 0.f, rr * 0.8f);
                    const std::array<ImVec2, 8> pts{
                        ImVec2(c.x - rr + cc, c.y - rr), ImVec2(c.x + rr - cc, c.y - rr), ImVec2(c.x + rr, c.y - rr + cc),
                        ImVec2(c.x + rr, c.y + rr - cc), ImVec2(c.x + rr - cc, c.y + rr), ImVec2(c.x - rr + cc, c.y + rr),
                        ImVec2(c.x - rr, c.y + rr - cc), ImVec2(c.x - rr, c.y - rr + cc)};
                    DL::AddPolyline(dl, pts.data(), static_cast<int>(pts.size()), col, ImGuiMCP::ImDrawFlags_Closed, w);
                    break;
                }
            }
        };
        const ImGuiMCP::ImU32 iconTint = IM_COL32(255, 255, 255, st.iconAlpha);
        const auto drawImage = [&](const IntegratedMagic::TextureManager::Image& img, ImVec2 c, float size) {
            if (!img.valid()) return;
            const float h = size * 0.5f;
            DL::AddImage(dl, reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture), ImVec2(c.x - h, c.y - h),
                         ImVec2(c.x + h, c.y + h), ImVec2(img.u0, img.v0), ImVec2(img.u1, img.v1), iconTint);
        };
        // The HUD's lock mark (SlotDrawer DrawLockedOverlay), drawn with the menu's draw list.
        const auto drawLock = [&](ImVec2 c, float rr) {
            const ImGuiMCP::ImU32 gold = IM_COL32(232, 196, 120, 255);
            const ImGuiMCP::ImU32 body = IM_COL32(56, 40, 18, 245);
            const ImGuiMCP::ImU32 keyhole = IM_COL32(22, 16, 8, 255);
            DL::AddCircleFilled(dl, c, rr, IM_COL32(0, 0, 0, 70), 24);
            DL::AddRectFilled(dl, ImVec2(c.x - rr * 0.55f, c.y - rr * 0.02f), ImVec2(c.x + rr * 0.55f, c.y + rr * 0.62f),
                              body, rr * 0.16f, 0);
            DL::AddRect(dl, ImVec2(c.x - rr * 0.55f, c.y - rr * 0.02f), ImVec2(c.x + rr * 0.55f, c.y + rr * 0.62f), gold,
                        rr * 0.16f, 0, rr * 0.08f);
            DL::PathClear(dl);
            DL::PathArcTo(dl, ImVec2(c.x, c.y - rr * 0.02f), rr * 0.40f, std::numbers::pi_v<float>,
                          2.f * std::numbers::pi_v<float>, 24);
            DL::PathStroke(dl, gold, 0, rr * 0.16f);
            DL::AddCircleFilled(dl, ImVec2(c.x, c.y + rr * 0.28f), rr * 0.09f, keyhole, 12);
            DL::AddLine(dl, ImVec2(c.x, c.y + rr * 0.28f), ImVec2(c.x, c.y + rr * 0.45f), keyhole, rr * 0.05f);
        };
        const auto drawCentered = [&](const std::string& text, float cx, float y, ImGuiMCP::ImU32 col) {
            if (text.empty()) return;
            const ImVec2 ts = ImGuiMCP::CalcTextSize(text.c_str());
            DL::AddText(dl, ImVec2(cx - ts.x * 0.5f, y), col, text.c_str());
        };

        const float iconSize = r * st.iconSizeFactor;
        for (int i = 0; i < n; ++i) {
            const auto& s = g_preview.slots[static_cast<std::size_t>(i)];
            const ImVec2 pos{center.x + rel[static_cast<std::size_t>(i)].x, center.y + rel[static_cast<std::size_t>(i)].y};
            fillShape(pos, r, st.slotBgInactive);

            const bool twoSpells = s.left && s.right && s.left != s.right;
            if (s.voice) {
                drawImage(IntegratedMagic::TextureManager::GetIconForForm(s.voice->GetFormID()), pos, iconSize * 1.2f);
                if (!s.voiceOwned) drawLock(pos, iconSize * 0.6f);
            } else if (twoSpells && st.twoSpellGrid) {
                const float q = r * 0.5f;
                drawImage(IntegratedMagic::TextureManager::GetSpellIcon(s.left), ImVec2(pos.x - q, pos.y - q), iconSize);
                drawImage(IntegratedMagic::TextureManager::GetSpellIcon(s.right), ImVec2(pos.x + q, pos.y - q), iconSize);
                drawImage(IntegratedMagic::TextureManager::GetTypeIcon(s.left), ImVec2(pos.x - q, pos.y + q), iconSize * 0.5f);
                drawImage(IntegratedMagic::TextureManager::GetTypeIcon(s.right), ImVec2(pos.x + q, pos.y + q), iconSize * 0.5f);
                if (!s.leftOwned) drawLock(ImVec2(pos.x - q, pos.y - q), iconSize * 0.4f);
                if (!s.rightOwned) drawLock(ImVec2(pos.x + q, pos.y - q), iconSize * 0.4f);
            } else if (twoSpells) {
                const float off = r * st.iconOffsetFactor;
                drawImage(IntegratedMagic::TextureManager::GetSpellIcon(s.right), ImVec2(pos.x + off, pos.y), iconSize);
                drawImage(IntegratedMagic::TextureManager::GetSpellIcon(s.left), ImVec2(pos.x - off, pos.y), iconSize);
                if (!s.rightOwned) drawLock(ImVec2(pos.x + off, pos.y), iconSize * 0.4f);
                if (!s.leftOwned) drawLock(ImVec2(pos.x - off, pos.y), iconSize * 0.4f);
            } else if (s.left || s.right) {
                const auto* one = s.right ? s.right : s.left;
                drawImage(IntegratedMagic::TextureManager::GetSpellIcon(one), pos, iconSize);
                if (!(s.right ? s.rightOwned : s.leftOwned)) drawLock(pos, iconSize * 0.5f);
            } else {
                const float d = r * 0.32f;
                DL::AddLine(dl, ImVec2(pos.x - d, pos.y - d), ImVec2(pos.x + d, pos.y + d), st.emptySlotColor, 1.5f);
                DL::AddLine(dl, ImVec2(pos.x + d, pos.y - d), ImVec2(pos.x - d, pos.y + d), st.emptySlotColor, 1.5f);
            }
            strokeShape(pos, r, st.slotRingInactive, st.slotRingWidth);

            // Names above the slot; two different spells on two lines (left hand first).
            const ImGuiMCP::ImU32 nameCol = IM_COL32(235, 235, 235, 255);
            if (!s.nameBottom.empty()) {
                drawCentered(s.nameTop, pos.x, pos.y - r - 4.f - lineH * 2.f, nameCol);
                drawCentered(s.nameBottom, pos.x, pos.y - r - 4.f - lineH, nameCol);
            } else {
                drawCentered(s.nameTop, pos.x, pos.y - r - 4.f - lineH, nameCol);
            }

            // Hotkeys where the HUD puts them (button label corner, margin, offsets): gating modifiers in gold first.
            const int count = static_cast<int>(s.gating.size() + s.keys.size());
            if (count == 0) continue;
            const float iconPx = st.buttonLabelIconSize;
            const float gap = st.buttonLabelIconSpacing;
            const float margin = st.buttonLabelMargin;
            const float totalW = static_cast<float>(count) * iconPx + static_cast<float>(count - 1) * gap;
            const float ddx = center.x - pos.x;
            const float ddy = center.y - pos.y;
            const float dlen = std::sqrt(ddx * ddx + ddy * ddy);
            const ImVec2 toCenter = dlen > 0.5f ? ImVec2(ddx / dlen, ddy / dlen) : ImVec2(0.f, -1.f);
            float x = 0.f;
            float y = 0.f;
            switch (st.buttonLabelCorner) {
                case IntegratedMagic::ButtonLabelCorner::Top:
                    x = pos.x - totalW * 0.5f;
                    y = pos.y - r - margin - iconPx;
                    break;
                case IntegratedMagic::ButtonLabelCorner::Bottom:
                    x = pos.x - totalW * 0.5f;
                    y = pos.y + r + margin;
                    break;
                case IntegratedMagic::ButtonLabelCorner::Left:
                    x = pos.x - r - margin - totalW;
                    y = pos.y - iconPx * 0.5f;
                    break;
                case IntegratedMagic::ButtonLabelCorner::Right:
                    x = pos.x + r + margin;
                    y = pos.y - iconPx * 0.5f;
                    break;
                default: {
                    const float sign = st.buttonLabelCorner == IntegratedMagic::ButtonLabelCorner::TowardCenter ? 1.f : -1.f;
                    const float dist = r + margin + iconPx * 0.5f;
                    x = pos.x + sign * toCenter.x * dist - totalW * 0.5f;
                    y = pos.y + sign * toCenter.y * dist - iconPx * 0.5f;
                    break;
                }
            }
            x += st.buttonLabelOffsetX;
            y += st.buttonLabelOffsetY;

            const auto drawKey = [&](int code, ImGuiMCP::ImU32 tint) {
                const auto& img = g_preview.keyboard
                                      ? IntegratedMagic::TextureManager::GetKeyboardIcon(code)
                                      : IntegratedMagic::TextureManager::GetGamepadButtonIcon(code, st.buttonIconType);
                if (img.valid()) {
                    DL::AddImage(dl, reinterpret_cast<ImGuiMCP::ImTextureID>(img.texture), ImVec2(x, y),
                                 ImVec2(x + iconPx, y + iconPx), ImVec2(img.u0, img.v0), ImVec2(img.u1, img.v1), tint);
                } else {
                    // No image (M4/M5 without the shipped keycaps, an unknown key): the key's name in its box.
                    const auto compact = IntegratedMagic::KeyBadge::CompactName(code);
                    const std::string label = compact.empty()
                                                  ? IntegratedMagic::KeyBadge::KeyName(code, g_preview.keyboard)
                                                  : std::string{compact};
                    DL::AddRect(dl, ImVec2(x, y), ImVec2(x + iconPx, y + iconPx), tint, 3.f, 0, 1.f);
                    const ImVec2 ts = ImGuiMCP::CalcTextSize(label.c_str());
                    DL::AddText(dl, ImVec2(x + (iconPx - ts.x) * 0.5f, y + (iconPx - ts.y) * 0.5f), tint, label.c_str());
                }
                x += iconPx + gap;
            };
            for (const int c : s.gating) drawKey(c, kModifierGoldText);
            for (const int c : s.keys) drawKey(c, IM_COL32(255, 255, 255, 255));
        }

        ImGuiMCP::End();
    }

    // ---- The tab ----

    void DrawPresetsTab() {
        if (g_presetRowsDirty) RefreshPresetRows();

        ImGuiMCP::Spacing();
        ImGuiMCP::TextWrapped("%s", IntegratedMagic::Strings::Get(
                                        "Preset_Desc",
                                        "A preset holds the whole setup: slot count, hotkeys, modifiers, layout, visual "
                                        "theme, slot spells and their cast settings. Importing replaces the current "
                                        "setup; the icons you chose are kept.")
                                        .c_str());
        ImGuiMCP::Spacing();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_Export", "Export current setup...").c_str())) {
            g_exportOpen = true;
            g_exportFocus = true;
            g_exportError.clear();
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Preset_Refresh", "Refresh").c_str())) RefreshPresetRows();

        const bool waiting = PresetController::Get().HasPending();
        if (waiting) {
            ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.f, 0.8f, 0.3f, 1.f), "%s",
                                  IntegratedMagic::Strings::Get(
                                      "Preset_Queued",
                                      "Import queued: it applies once the active slot has ended and the gear is back.")
                                      .c_str());
        }
        ImGuiMCP::Separator();

        if (g_presetRows.empty()) {
            ImGuiMCP::TextDisabled("%s", IntegratedMagic::Strings::Get("Preset_None", "No presets yet.").c_str());
            return;
        }

        constexpr auto kTableFlags = ImGuiMCP::ImGuiTableFlags_RowBg | ImGuiMCP::ImGuiTableFlags_BordersInnerV |
                                     ImGuiMCP::ImGuiTableFlags_SizingFixedFit;
        if (!ImGuiMCP::BeginTable("IMAGIC_Presets", 3, kTableFlags)) return;
        ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Preset_Col_Name", "Preset").c_str());
        ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Preset_Col_Actions", "Actions").c_str());
        ImGuiMCP::TableSetupColumn(IntegratedMagic::Strings::Get("Preset_Col_AutoSwitch", "Auto-switch").c_str());
        ImGuiMCP::TableHeadersRow();

        std::string toImport;
        std::string toPreview;
        for (std::size_t i = 0; i < g_presetRows.size(); ++i) {
            const auto& row = g_presetRows[i];
            const bool readable = row.error == PresetError::None;
            ImGuiMCP::PushID(static_cast<int>(i));
            ImGuiMCP::TableNextRow();

            ImGuiMCP::TableSetColumnIndex(0);
            ImGuiMCP::AlignTextToFramePadding();
            ImGuiMCP::TextUnformatted(row.name.c_str());
            if (!readable) {
                ImGuiMCP::SameLine();
                ImGuiMCP::TextDisabled("(%s)", row.error == PresetError::NewerVersion
                                                   ? IntegratedMagic::Strings::Get("Preset_Tag_Newer", "newer version").c_str()
                                                   : IntegratedMagic::Strings::Get("Preset_Tag_Unreadable", "unreadable").c_str());
            }

            ImGuiMCP::TableSetColumnIndex(1);
            ImGuiMCP::BeginDisabled(!readable || waiting);
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Import", "Import").c_str())) toImport = row.name;
            if (ImGuiMCP::IsItemHovered())
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                               "Preset_ImportTip",
                                               "Replace the current setup with this preset. An active slot ends first.")
                                               .c_str());
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Preview", "Preview").c_str()))
                toPreview = row.name;
            ImGuiMCP::EndDisabled();
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Overwrite", "Overwrite").c_str()))
                AskOverwrite(row.name, row.name);
            if (ImGuiMCP::IsItemHovered())
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get("Preset_OverwriteTip",
                                                                         "Save the current setup into this preset.")
                                               .c_str());
            ImGuiMCP::SameLine();
            if (ImGuiMCP::SmallButton(IntegratedMagic::Strings::Get("Preset_Delete", "Delete").c_str())) {
                g_presetConfirm = {PresetConfirm::Kind::Delete, row.name,
                                   FormatLabel("Preset_Confirm_Delete", "Delete preset '{}'?", row.name)};
            }

            ImGuiMCP::TableSetColumnIndex(2);
            ImGuiMCP::BeginDisabled(!readable);
            const auto binding = PresetDB::Get().BindingFor(row.name);
            const bool wasEnabled = binding && binding->enabled;
            bool enabled = wasEnabled;
            const auto stance = binding ? binding->stance : StanceCondition::Fist;
            if (ImGuiMCP::Checkbox(IntegratedMagic::Strings::Get("Preset_AutoSwitch", "On").c_str(), &enabled))
                SetPresetAutoSwitch(row.name, enabled, stance);
            if (ImGuiMCP::IsItemHovered())
                ImGuiMCP::SetTooltip("%s", IntegratedMagic::Strings::Get(
                                               "Preset_AutoSwitchTip",
                                               "Load this preset's slots and hotkeys when you enter the stance "
                                               "(not its theme). Saved with this save, like the slots. Never while a "
                                               "slot is active, nor when this character lacks one of its spells.")
                                               .c_str());
            ImGuiMCP::SameLine();
            ImGuiMCP::SetNextItemWidth(200.f);
            const std::string preview = StanceLabel(stance);
            if (ImGuiMCP::BeginCombo("##Stance", preview.c_str())) {
                for (std::size_t s = 0; s < IntegratedMagic::kStanceCount; ++s) {
                    const auto cond = static_cast<StanceCondition>(s);
                    if (ImGuiMCP::Selectable(StanceLabel(cond).c_str(), cond == stance) && cond != stance)
                        SetPresetAutoSwitch(row.name, wasEnabled, cond);
                }
                ImGuiMCP::EndCombo();
            }
            ImGuiMCP::EndDisabled();
            ImGuiMCP::PopID();
        }
        ImGuiMCP::EndTable();

        // After the table: these refresh the rows the loop was reading.
        if (!toImport.empty()) ImportPreset(toImport);
        if (!toPreview.empty()) OpenPresetPreview(toPreview);
    }
}

void __stdcall IntegratedMagic::MENU::DrawSettings() {
    // A capture waits only while this page is drawn (spec 009, R6).
    IntegratedMagic::CaptureGuard::NoteCapturePageDrawn();
    auto& cfg = IntegratedMagic::GetMagicConfig();
    bool dirty = false;

    // Spec 023: the active language's font for this page only, through the framework's own fonts
    // (contracts/menu-font.md). Popped before the single exit below; no return in between (spec 006 pair rule).
    bool pageFontPushed = false;
    {
        const auto* lang = IntegratedMagic::Strings::Active();
        const auto samples = lang ? IntegratedMagic::Strings::ActiveSampleGlyphs() : std::span<const char32_t>{};
        const auto lacksGlyphs = [&](ImGuiMCP::ImFont* font) {
            return std::ranges::any_of(samples, [&](char32_t c) {
                return !font || c > 0xFFFF ||
                       !ImGuiMCP::ImFontManger::FindGlyphNoFallback(font, static_cast<ImGuiMCP::ImWchar>(c));
            });
        };
        auto* const menuFont = ImGuiMCP::GetFont();
        bool missing = lacksGlyphs(menuFont);
        [[maybe_unused]] std::string pushedAs;

        // Pushed only when the menu's own font cannot draw the language, so an accepted push always changes the current
        // font, and that change is the test (the context's FontStack read through the header did not show it in game).
        // A refused font costs a warning in the framework's log per call: it is tried again only after a language
        // switch or a change of the menu's font.
        static std::uint32_t refusedVersion = 0;
        static const ImGuiMCP::ImFont* refusedOn = nullptr;
        const auto version = IntegratedMagic::Strings::Version();
        const bool refused = refusedOn && refusedOn == menuFont && refusedVersion == version;
        if (lang && !lang->font.empty() && menuFont && (missing || samples.empty()) && !refused) {
            for (const auto& name : {lang->font, std::filesystem::path(lang->font).stem().string()}) {
                SKSEMenuFramework::PushFont(name);
                if (ImGuiMCP::GetFont() == menuFont) continue;
                pageFontPushed = true;
                pushedAs = name;
                break;
            }
            refusedOn = pageFontPushed ? nullptr : menuFont;
            refusedVersion = version;
            if (pageFontPushed) missing = lacksGlyphs(ImGuiMCP::GetFont());
        }
        g_pageGlyphsMissing = missing;
#ifdef MAGIC_DEBUG_LOGGING
        static std::string lastLog;
        const std::string logLine = std::format("[UI] page font '{}': pushed={} as '{}' glyphs={}",
                                                lang ? lang->font : std::string{}, pageFontPushed ? 1 : 0,
                                                pageFontPushed ? pushedAs : std::string{}, missing ? "missing" : "ok");
        if (logLine != lastLog) {
            lastLog = logLine;
            spdlog::info("{}", logLine);
        }
#endif
    }

    {
        constexpr float kButtonWidth = 160.0f;
        const ImGuiMCP::ImVec2 region = ImGuiMCP::GetContentRegionAvail();
        const float rightEdge = ImGuiMCP::GetCursorPosX() + region.x;
        ImGuiMCP::SetCursorPosX(rightEdge - kButtonWidth);
        ImGuiMCP::BeginDisabled(!g_pending);
        if (ImGuiMCP::Button(IntegratedMagic::Strings::Get("Item_Apply", "Apply changes").c_str(),
                             ImGuiMCP::ImVec2{kButtonWidth, 0.0f})) {
            cfg.Save();
            IntegratedMagic::StyleConfig::Get().Save();
            Config::MagicConfigAdapter::Get().FlushSpellSettingsIfDirty();
            IntegratedMagic::Config::NotifyConfigSaved();
            g_pending = false;
        }
        ImGuiMCP::EndDisabled();
    }
    ImGuiMCP::Spacing();

    if (ImGuiMCP::BeginTabBar("IMAGIC_TABS")) {
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_General", "General").c_str())) {
            DrawGeneralTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Controls", "Controls").c_str())) {
            DrawControlsTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_HUD", "HUD").c_str())) {
            DrawHudTab(dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Patches", "Patches").c_str())) {
            DrawPatchesTab(cfg, dirty);
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Icons", "Icons").c_str())) {
            DrawIconsTab();
            ImGuiMCP::EndTabItem();
        }
        if (ImGuiMCP::BeginTabItem(IntegratedMagic::Strings::Get("Tab_Presets", "Presets").c_str())) {
            DrawPresetsTab();
            ImGuiMCP::EndTabItem();
        }
        ImGuiMCP::EndTabBar();
    }

    // Separate windows, drawn after the tab bar so they stay open whatever tab is shown (spec 022, slice S2).
    DrawModifierRangePicker(cfg, dirty);
    DrawConflictPopup();
    DrawConfirmPopup(cfg, dirty);
    DrawMagnifyPopup();
    PollPresetResult();
    DrawPresetExportPopup();
    DrawPresetConfirmPopup();
    DrawPresetPreview();
    DrawPresetMessagePopup();

    if (dirty) {
        g_pending = true;
    }

    if (pageFontPushed) ImGuiMCP::PopFont();
}

void IntegratedMagic::MENU::Register() {
    if (!SKSEMenuFramework::IsInstalled()) {
        return;
    }
    SKSEMenuFramework::SetSection(IntegratedMagic::Strings::Get("SectionName", "Integrated Magic"));
    SKSEMenuFramework::AddSectionItem(IntegratedMagic::Strings::Get("SectionItem_Settings", "Settings"), DrawSettings);
}
