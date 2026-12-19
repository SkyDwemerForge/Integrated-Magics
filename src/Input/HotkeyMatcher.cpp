#include "Input/HotkeyMatcher.h"

#include <algorithm>
#include <ranges>
#include <string>

#include "Config/ConfigAdapter.h"
#include "Config/Notifications.h"
#include "PCH.h"

namespace Input::detail {

    namespace {
        // A keyboard/mouse combo code that is a mouse wheel direction. The wheel is not a supported hotkey input
        // (spec 003, Clarification Q1); a hand-edited combo with it is kept but can never complete (research R5).
        [[maybe_unused]] bool IsWheelCode(int code) {
            return code >= kMouseButtonBase && IsMouseWheelId(code - kMouseButtonBase);
        }
    }

    namespace {
        using Modifiers = IntegratedMagic::Config::IInputBindings::Modifiers;

        [[nodiscard]] bool InCodes(const ModifierCodes& codes, int code) {
            return std::ranges::find(codes, code) != codes.end();
        }

        void AddUnique(Combo& c, int code) {
            if (code < 0 || ComboContains(c, code)) return;
            for (auto& slotCode : c) {
                if (slotCode == -1) {
                    slotCode = code;
                    return;
                }
            }
        }

        void AddUnique(ModifierCodes& c, int code) {
            if (code < 0 || InCodes(c, code)) return;
            for (auto& slotCode : c) {
                if (slotCode == -1) {
                    slotCode = code;
                    return;
                }
            }
        }

        ModifierCodes AllCodes(const Modifiers& mods) {
            ModifierCodes out{-1, -1, -1, -1};
            for (const auto& m : mods)
                if (m.Used()) AddUnique(out, m.code);
            return out;
        }

        struct EffectiveCombo {
            Combo combo{EmptyCombo()};
            ModifierCodes frozenBy{-1, -1, -1, -1};
        };

        // contracts/input-gating.md §1: own keys minus every modifier code, plus the modifiers whose range contains the
        // slot; the other modifiers freeze it. A slot with no own key on the device has no combo there.
        EffectiveCombo BuildEffective(const std::array<int, 3>& bound, const Modifiers& mods, int slot, int slotCount) {
            const ModifierCodes all = AllCodes(mods);
            EffectiveCombo out;
            for (const int c : bound)
                if (c != -1 && !InCodes(all, c)) AddUnique(out.combo, c);
            if (!AnyEnabled(out.combo)) return out;

            ModifierCodes gating{-1, -1, -1, -1};
            for (const auto& m : mods)
                if (m.Used() && m.InRange(slot, slotCount)) AddUnique(gating, m.code);
            for (const int c : gating) AddUnique(out.combo, c);
            for (const int c : all)
                if (c != -1 && !InCodes(gating, c)) AddUnique(out.frozenBy, c);
            return out;
        }

        Combo ToCombo(const std::array<int, 3>& bound) {
            Combo c = EmptyCombo();
            std::ranges::copy(bound, c.begin());
            return c;
        }

        template <class Arr>
        [[maybe_unused]] std::string CodeList(const Arr& codes) {
            std::string out;
            for (const int c : codes) {
                if (c == -1) continue;
                if (!out.empty()) out += ',';
                out += std::to_string(c);
            }
            return out;
        }

#ifdef MAGIC_DEBUG_LOGGING
        // Frozen-slot log, once per press: set while the slot's combo is down with a foreign modifier held.
        std::array<std::array<bool, 2>, kInputMaxSlots> g_frozenLogged{};
#endif
    }

    void LoadHotkeyCache_FromConfig(HotkeyCacheStore& cache, SlotEdgeStore& slots) {
        const auto& bindings = IntegratedMagic::Config::MagicConfigAdapter::Get();
        const auto n = bindings.SlotCount();
        slots.slotCount.store(n, std::memory_order_relaxed);
        const Modifiers modKb = bindings.ModifierKb();
        const Modifiers modGp = bindings.ModifierGp();

        for (auto& s : cache.slots) s = SlotHotkeys{};

        const int m = std::min(n, kInputMaxSlots);
        for (int i = 0; i < m; ++i) {
            const auto s = static_cast<std::size_t>(i);
            const auto binding = bindings.GetSlotBinding(i);
            const auto effKb = BuildEffective(binding.kb, modKb, i, n);
            const auto effGp = BuildEffective(binding.gp, modGp, i, n);
            auto& hk = cache.slots[s];
            hk.kb = effKb.combo;
            hk.gp = effGp.combo;
            hk.frozenByKb = effKb.frozenBy;
            hk.frozenByGp = effGp.frozenBy;

            const auto kbKeys = ComboKeyCount(hk.kb);
            const auto gpKeys = ComboKeyCount(hk.gp);
            slots.slotIsKbMultiKey[s] = (kbKeys > 1);
            slots.slotIsGpMultiKey[s] = (gpKeys > 1);
            slots.slotIsMultiKey[s] = (kbKeys > 1) || (gpKeys > 1);
            MAGIC_DEBUG_LOG(
                "[Input] LoadHotkeyCache: slot={} kb=[{}] gp=[{}] effKb=[{}] effGp=[{}] frozenKb=[{}] frozenGp=[{}] "
                "isMultiKey={}",
                i, CodeList(binding.kb), CodeList(binding.gp), CodeList(hk.kb), CodeList(hk.gp), CodeList(hk.frozenByKb),
                CodeList(hk.frozenByGp), slots.slotIsMultiKey[s]);
            for (const int c : hk.kb) {
                if (IsWheelCode(c)) {
                    MAGIC_DEBUG_LOG(
                        "[Input] HotkeyCache: slot={} combo contains the mouse wheel (code={}), not supported; "
                        "this combo cannot activate",
                        i, c);
                }
            }
        }

        // Identical combos on two slots are a configuration conflict: the lower slot fires (spec 004, R5, FR-009).
        for (int i = 0; i < m; ++i) {
            for (int j = i + 1; j < m; ++j) {
                const auto& a = cache.slots[static_cast<std::size_t>(i)];
                const auto& b = cache.slots[static_cast<std::size_t>(j)];
                if (ComboSameKeys(a.kb, b.kb))
                    MAGIC_DEBUG_LOG("[Input] HotkeyCache: slots {} and {} have the same kb combo; slot {} fires", i, j,
                                    i);
                if (ComboSameKeys(a.gp, b.gp))
                    MAGIC_DEBUG_LOG("[Input] HotkeyCache: slots {} and {} have the same gp combo; slot {} fires", i, j,
                                    i);
            }
        }

        // The wheel combo has no modifiers.
        const auto hudBinding = bindings.GetHudToggleBinding();
        cache.hud = SlotHotkeys{};
        cache.hud.kb = ToCombo(hudBinding.kb);
        cache.hud.gp = ToCombo(hudBinding.gp);
        for (const int c : cache.hud.kb) {
            if (IsWheelCode(c)) {
                MAGIC_DEBUG_LOG(
                    "[Input] HotkeyCache: slot=hud combo contains the mouse wheel (code={}), not supported; "
                    "this combo cannot activate",
                    c);
            }
        }
    }

    void LoadModifierCodes_FromConfig(ModifierCodes& kbCodes, ModifierCodes& gpCodes) {
        const auto& cfg = IntegratedMagic::Config::MagicConfigAdapter::Get();
        kbCodes = AllCodes(cfg.ModifierKb());
        gpCodes = AllCodes(cfg.ModifierGp());
    }

    bool SlotComboDownGated(int slot, bool gamepad, const HotkeyCacheStore& cache, const KeyStateStore& keys) {
        if (slot < 0 || slot >= kInputMaxSlots) return false;
        const auto& hk = cache.slots[static_cast<std::size_t>(slot)];
        const auto& down = gamepad ? keys.gpDown : keys.kbDown;
        if (!ComboDown(gamepad ? hk.gp : hk.kb, down)) {
#ifdef MAGIC_DEBUG_LOGGING
            g_frozenLogged[static_cast<std::size_t>(slot)][gamepad ? 1 : 0] = false;
#endif
            return false;
        }
        const int frozenBy = FirstHeldCode(gamepad ? hk.frozenByGp : hk.frozenByKb, down);
        if (frozenBy < 0) {
#ifdef MAGIC_DEBUG_LOGGING
            g_frozenLogged[static_cast<std::size_t>(slot)][gamepad ? 1 : 0] = false;
#endif
            return true;
        }
#ifdef MAGIC_DEBUG_LOGGING
        if (auto& logged = g_frozenLogged[static_cast<std::size_t>(slot)][gamepad ? 1 : 0]; !logged) {
            logged = true;
            MAGIC_DEBUG_LOG("[Input] Gating: slot={} frozen by {}", slot, DescribeHeldCode(frozenBy, gamepad));
        }
#endif
        return false;
    }

    bool ConsumeHotkeyReloadRequest() {
        return IntegratedMagic::Config::ConsumeConfigSaved();
    }

    bool SlotComboDown(int slot, const HotkeyCacheStore& cache, const KeyStateStore& keys, const SlotEdgeStore& slots) {
        if (slot < 0 || slot >= slots.ActiveSlots()) return false;
        return SlotComboDownGated(slot, false, cache, keys) || SlotComboDownGated(slot, true, cache, keys);
    }
}
