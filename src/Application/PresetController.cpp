#include "Application/PresetController.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "Application/SpellSystemController.h"
#include "Application/StanceDetector.h"
#include "Config/Config.h"
#include "Config/ConfigAdapter.h"
#include "Config/Limits.h"
#include "Config/Notifications.h"
#include "Config/StyleConfig.h"
#include "Domain/State.h"
#include "Persistence/CurrentSave.h"
#include "Persistence/SaveSpellDB.h"
#include "Persistence/SpellSettingsDB.h"
#include "Persistence/StableKey.h"
#include "Shared/KnownForms.h"
#include "UI/HudState.h"
#include "UI/TextureManager.h"

namespace Application {

    namespace {
        using IntegratedMagic::PresetData;

        // FR-021: the stance is read at most twice a second.
        constexpr float kStanceSampleSecs = 0.5f;

        [[maybe_unused]] const char* ModeName(PresetController::ApplyMode m) {
            return m == PresetController::ApplyMode::Full ? "full" : "gameplay";
        }

        void ApplyHotkeysAndModifiers(const PresetData& d, std::uint32_t slotCount) {
            auto& cfg = IntegratedMagic::GetMagicConfig();
            cfg.slotCount.store(slotCount, std::memory_order_relaxed);
            for (std::size_t i = 0; i < cfg.slotInput.size(); ++i) {
                const auto hk = (i < slotCount && i < d.hotkeys.size()) ? d.hotkeys[i] : PresetData::Hotkeys{};
                auto& ic = cfg.slotInput[i];
                ic.KeyboardScanCode1.store(hk.kb[0], std::memory_order_relaxed);
                ic.KeyboardScanCode2.store(hk.kb[1], std::memory_order_relaxed);
                ic.KeyboardScanCode3.store(hk.kb[2], std::memory_order_relaxed);
                ic.GamepadButton1.store(hk.gp[0], std::memory_order_relaxed);
                ic.GamepadButton2.store(hk.gp[1], std::memory_order_relaxed);
                ic.GamepadButton3.store(hk.gp[2], std::memory_order_relaxed);
            }
            const auto copyMods = [](const std::vector<IntegratedMagic::Config::ModifierBinding>& from, auto& to) {
                for (std::size_t i = 0; i < to.size(); ++i) to[i] = i < from.size() ? from[i] : IntegratedMagic::Config::ModifierBinding{};
            };
            copyMods(d.modKb, cfg.modifierKeyboard);
            copyMods(d.modGp, cfg.modifierGamepad);
        }

        // Full with a theme: the styles.ini text, written and applied from memory. Otherwise only the layout.
        void ApplyStyle(const PresetData& d, PresetController::ApplyMode mode) {
            auto& style = IntegratedMagic::StyleConfig::Get();
            if (mode == PresetController::ApplyMode::Full && !d.styleIni.empty()) {
                std::ofstream f(IntegratedMagic::StyleConfig::IniPath(), std::ios::binary | std::ios::trunc);
                if (f.good()) f.write(d.styleIni.data(), static_cast<std::streamsize>(d.styleIni.size()));
                if (!f.good()) spdlog::warn("[Preset] cannot write styles.ini; the theme applies until the next start");
                f.close();
                IntegratedMagic::StyleConfig::ApplyIniText(d.styleIni);
                return;
            }
            style.hudLayout = d.hudLayout;
            style.gridColumns = d.gridColumns;
            style.Save();
        }

        // Slot forms: a hand holds a spell, the voice a shout or a power. Returns the forms not found or of the
        // wrong kind.
        int ApplySlots(const PresetData& d, std::uint32_t slotCount) {
            const IntegratedMagic::StableKeyResolver resolver;
            int skipped = 0;
            const auto resolve = [&](const std::string& key, bool voice) -> std::uint32_t {
                if (key.empty()) return 0u;
                const auto id = resolver.Resolve(key);
                const auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
                const bool ok = form && (form->Is(RE::FormType::Spell) || (voice && form->Is(RE::FormType::Shout)));
                if (ok) return id;
                ++skipped;
                MAGIC_DEBUG_LOG("[Preset] form skipped: '{}' ({})", key, form ? "wrong kind" : "not found");
                return 0u;
            };

            IntegratedMagic::SaveSpellSlots slots;
            const auto n = static_cast<std::size_t>(slotCount);
            slots.left.assign(n, 0u);
            slots.right.assign(n, 0u);
            slots.shout.assign(n, 0u);
            std::vector<RE::FormID> forms;
            for (std::size_t i = 0; i < n && i < d.slots.size(); ++i) {
                slots.left[i] = resolve(d.slots[i].left, false);
                slots.right[i] = resolve(d.slots[i].right, false);
                slots.shout[i] = resolve(d.slots[i].shout, true);
                for (const auto id : {slots.left[i], slots.right[i], slots.shout[i]})
                    if (id) forms.push_back(id);
            }

            IntegratedMagic::Config::MagicConfigAdapter::Get().ApplyAllSlots(slots.left, slots.right, slots.shout);
            if (const auto key = IntegratedMagic::CurrentSaveKey(); !key.empty()) {
                auto& db = IntegratedMagic::SaveSpellDB::Get();
                db.Upsert(key, slots);
                db.SaveToDisk();
            } else {
                MAGIC_DEBUG_LOG("[Preset] no save loaded -> slots kept in memory only");
            }
            IntegratedMagic::TextureManager::RequestFormIcons(forms);
            return skipped;
        }

        // Auto-switch only (spec 022 amendment): every slot form of the preset exists and the character has it, by the
        // slot ownership test (spec 018). `missing` names the first one that fails.
        bool PlayerOwnsPreset(const PresetData& d, std::string& missing) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                missing = "no player";
                return false;
            }
            const IntegratedMagic::StableKeyResolver resolver;
            const auto n = std::min<std::size_t>(d.slotCount, d.slots.size());
            for (std::size_t i = 0; i < n; ++i) {
                for (const auto* key : {&d.slots[i].left, &d.slots[i].right, &d.slots[i].shout}) {
                    if (key->empty()) continue;
                    const auto id = resolver.Resolve(*key);
                    auto* form = id ? RE::TESForm::LookupByID(id) : nullptr;
                    auto reason = IntegratedMagic::OwnershipReason::NotKnown;
                    if (!form) {
                        missing = std::format("{} (not found)", *key);
                        return false;
                    }
                    if (const auto* spell = form->As<RE::SpellItem>())
                        reason = IntegratedMagic::PlayerHasSpell(player, spell);
                    else if (const auto* shout = form->As<RE::TESShout>())
                        reason = IntegratedMagic::PlayerCanUseShout(player, shout);
                    if (reason != IntegratedMagic::OwnershipReason::Owned) {
                        missing = std::format("{} ({})", *key, IntegratedMagic::ToString(reason));
                        return false;
                    }
                }
            }
            return true;
        }

        // Mode and auto-attack only; every chosen icon is kept (FR-018).
        void ApplySpellSettings(const PresetData& d) {
            if (d.spellSettings.empty()) return;
            auto& db = IntegratedMagic::SpellSettingsDB::Get();
            for (const auto& [key, s] : d.spellSettings)
                db.SetByStableKey(key, IntegratedMagic::SpellSettings{s.mode, s.autoAttack, {}}, true);
            db.Save();
            db.ClearDirty();
        }
    }

    PresetController& PresetController::Get() {
        static PresetController inst;  // NOSONAR
        return inst;
    }

    void PresetController::RequestApply(IntegratedMagic::PresetData data, ApplyMode mode, bool manual) {
        MAGIC_DEBUG_LOG("[Preset] apply requested '{}' mode={} manual={}", data.name, ModeName(mode), manual);
        _pending = Pending{std::move(data), mode, manual, false};
    }

    std::optional<PresetController::Result> PresetController::TakeLastResult() {
        auto r = std::move(_lastResult);
        _lastResult.reset();
        return r;
    }

    void PresetController::Reset() {
        _pending.reset();
        _sampleSecs = 0.0f;
        _stanceKnown = false;
    }

    void PresetController::OnFrame(float dt) {
        if (_pending) {
            auto& state = IntegratedMagic::MagicState::Get();
            // FR-022: an active slot ends and its gear comes back before the preset applies.
            if (_pending->manual && state.IsActive() && !_pending->exitRequested) {
                _pending->exitRequested = true;
                MAGIC_DEBUG_LOG("[Preset] import waiting for restore (slot={})", state.ActiveSlot());
                SpellSystemController::Get().ForceExitSession();
                return;
            }
            if (state.IsActive() || state.IsWaitingSheatheRestore()) return;
            const auto p = std::move(*_pending);
            _pending.reset();
            Apply(p);
            _sampleSecs = 0.0f;
            return;
        }
        SampleStance(dt);
    }

    void PresetController::Apply(const Pending& p) {
        const auto& d = p.data;
        const auto slotCount =
            std::clamp<std::uint32_t>(d.slotCount, 1u, IntegratedMagic::Config::kMaxSlots);

        ApplyHotkeysAndModifiers(d, slotCount);
        ApplyStyle(d, p.mode);
        IntegratedMagic::GetMagicConfig().Save();
        IntegratedMagic::Config::NotifyConfigSaved();

        const int skipped = ApplySlots(d, slotCount);
        ApplySpellSettings(d);

        MAGIC_DEBUG_LOG("[Preset] applied '{}' mode={} skipped={}", d.name, ModeName(p.mode), skipped);
        if (p.manual) _lastResult = Result{d.name, true, skipped};
    }

    void PresetController::SampleStance(float dt) {
        auto& state = IntegratedMagic::MagicState::Get();
        const bool sessionBusy = state.IsActive() || state.IsWaitingSheatheRestore();
        if (IntegratedMagic::HUD::g_softBlocked.load(std::memory_order_relaxed) || sessionBusy ||
            IntegratedMagic::CurrentSaveKey().empty()) {
#ifdef MAGIC_DEBUG_LOGGING
            // The stance is re-read once the session ends (amended FR-022); this only names the ignored change.
            static std::optional<IntegratedMagic::StanceCondition> s_loggedIgnored;
            if (sessionBusy && _stanceKnown) {
                const auto now = DetectCurrentStance();
                if (now && *now != _lastStance && s_loggedIgnored != now) {
                    s_loggedIgnored = now;
                    MAGIC_DEBUG_LOG("[Preset] stance change ignored: session active ({} -> {})",
                                    IntegratedMagic::ToString(_lastStance), IntegratedMagic::ToString(*now));
                }
            } else {
                s_loggedIgnored.reset();
            }
#endif
            _sampleSecs = 0.0f;
            return;
        }

        _sampleSecs += dt;
        if (_sampleSecs < kStanceSampleSecs) return;
        _sampleSecs = 0.0f;

        const auto stance = DetectCurrentStance();
        if (!stance) return;
        const bool first = !_stanceKnown;
        const bool changed = first || *stance != _lastStance;
        _lastStance = *stance;
        _stanceKnown = true;
        // The first sample after a load only records the stance: the save's own slots stay.
        if (first || !changed) return;

        const auto* preset = IntegratedMagic::PresetDB::Get().AutoSwitchFor(*stance);
        if (!preset) {
            MAGIC_DEBUG_LOG("[Preset] stance {} (no preset)", IntegratedMagic::ToString(*stance));
            return;
        }
        if (std::string missing; !PlayerOwnsPreset(*preset, missing)) {
            MAGIC_DEBUG_LOG("[Preset] stance {} -> auto-switch '{}' skipped: {} not owned",
                            IntegratedMagic::ToString(*stance), preset->name, missing);
            return;
        }
        MAGIC_DEBUG_LOG("[Preset] stance {} -> auto-switch '{}'", IntegratedMagic::ToString(*stance), preset->name);
        RequestApply(*preset, ApplyMode::Gameplay, false);
    }
}
