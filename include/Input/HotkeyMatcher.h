#pragma once
#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <string>

#include "Config/InputConstants.h"
#include "Input/HotkeyCacheStore.h"
#include "Input/KeyStateStore.h"
#include "Input/SlotEdgeStore.h"

namespace Input::detail {

    [[nodiscard]] inline bool AnyEnabled(const Combo& a) {
        return std::ranges::any_of(a, [](int code) { return code != -1; });
    }

    [[nodiscard]] inline bool ComboContains(const Combo& combo, int code) {
        return std::ranges::find(combo, code) != combo.end();
    }

    template <class DownArr>
    [[nodiscard]] bool ComboDown(const Combo& combo, const DownArr& down) {
        if (!AnyEnabled(combo)) return false;
        return std::ranges::all_of(combo, [&](int code) {
            if (code == -1) return true;
            if (code < 0 || code >= kMaxCode) return false;
            return down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed);
        });
    }

    template <class DownArr>
    [[nodiscard]] bool AnyComboKeyDown(const Combo& combo, const DownArr& down) {
        return std::ranges::any_of(combo, [&](int code) {
            if (code < 0 || code >= kMaxCode) return false;
            return down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed);
        });
    }

    // First held code that breaks exclusivity for `combo` (not in it, not an allowed extra), or -1 if none.
    template <class DownArr, class AllowedFn>
    [[nodiscard]] int FindExtraHeldCode(const Combo& combo, const DownArr& down,
                                        AllowedFn isAllowedExtra) {
        for (int code = 0; code < kMaxCode; ++code) {
            if (!down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed)) continue;
            if (ComboContains(combo, code)) continue;
            if (isAllowedExtra(code)) continue;
            return code;
        }
        return -1;
    }

    template <class DownArr, class AllowedFn>
    [[nodiscard]] bool ComboExclusiveNow(const Combo& combo, const DownArr& down,
                                         AllowedFn isAllowedExtra) {
        return AnyEnabled(combo) && FindExtraHeldCode(combo, down, isAllowedExtra) < 0;
    }

    // Number of bound keys in a combo (entries != -1).
    [[nodiscard]] inline int ComboKeyCount(const Combo& c) {
        return static_cast<int>(std::ranges::count_if(c, [](int code) { return code != -1; }));
    }

    // Number of the combo's bound keys currently held.
    template <class DownArr>
    [[nodiscard]] int ComboHeldCount(const Combo& c, const DownArr& down) {
        return static_cast<int>(std::ranges::count_if(c, [&](int code) {
            return code >= 0 && code < kMaxCode && down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed);
        }));
    }

    // Every bound key of `sub` is in `sup`.
    [[nodiscard]] inline bool ComboContainsAll(const Combo& sub, const Combo& sup) {
        return std::ranges::all_of(sub, [&](int code) { return code == -1 || ComboContains(sup, code); });
    }

    // `a` is fully contained in `b`, and `b` has more keys (spec 004, R4).
    [[nodiscard]] inline bool ComboStrictSubset(const Combo& a, const Combo& b) {
        const int ka = ComboKeyCount(a);
        return ka > 0 && ka < ComboKeyCount(b) && ComboContainsAll(a, b);
    }

    // Same set of bound keys, ignoring order; both non-empty (spec 004, R4/R5).
    [[nodiscard]] inline bool ComboSameKeys(const Combo& a, const Combo& b) {
        const int ka = ComboKeyCount(a);
        return ka > 0 && ka == ComboKeyCount(b) && ComboContainsAll(a, b);
    }

    // Log label for an input code: kb:0x<scan>, mouse:<id> or gp:<index> (spec 003 R7, spec 004 R6).
    [[nodiscard]] inline std::string DescribeHeldCode(int code, bool gamepad) {
        if (code < 0) return "none";
        if (gamepad) return std::format("gp:{}", code);
        if (code >= kMouseButtonBase) return std::format("mouse:{}", code - kMouseButtonBase);
        return std::format("kb:{:#04x}", code);
    }

    void LoadHotkeyCache_FromConfig(HotkeyCacheStore& cache, SlotEdgeStore& slots);
    // Every configured modifier code of each device, -1 padded (spec 022).
    void LoadModifierCodes_FromConfig(ModifierCodes& kbCodes, ModifierCodes& gpCodes);
    bool ConsumeHotkeyReloadRequest();

    // A code of `codes` is held (spec 022: a held foreign modifier freezes the slot).
    template <class DownArr>
    [[nodiscard]] int FirstHeldCode(const ModifierCodes& codes, const DownArr& down) {
        for (const int code : codes) {
            if (code < 0 || code >= kMaxCode) continue;
            if (down[static_cast<std::size_t>(code)].load(std::memory_order_relaxed)) return code;
        }
        return -1;
    }

    // The slot's effective combo is down on that device and no modifier that does not gate it is held
    // (contracts/input-gating.md §2). The only "combo down" test at the activation points.
    [[nodiscard]] bool SlotComboDownGated(int slot, bool gamepad, const HotkeyCacheStore& cache,
                                          const KeyStateStore& keys);

    [[nodiscard]] bool SlotComboDown(int slot, const HotkeyCacheStore& cache, const KeyStateStore& keys,
                                     const SlotEdgeStore& slots);
}