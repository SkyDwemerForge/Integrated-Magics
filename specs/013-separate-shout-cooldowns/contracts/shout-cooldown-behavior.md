# Contract: Separate shout cooldowns

**Spec**: [../spec.md](../spec.md) | **Research**: [../research.md](../research.md) |
**Data model**: [../data-model.md](../data-model.md)

What the player, the INI, the menu and the log see.

## 1. Settings

### 1.1 `IntegratedMagic.ini`

```ini
[Patches]
SeparateShoutCooldownsPatch = false
```

- A missing key means `false`. No other key is added, renamed or removed.
- The key is saved with the other patches by "Apply changes".

### 1.2 The Patches tab (`src/UI/MENU.cpp`)

- **The checkbox**: "Separate shout cooldowns", after "Spell cooldowns" and its table.
- **The tooltip**: "When enabled, each shout has its own cooldown: using one shout does not block the others. Applies
  to every shout you use, from a slot or with the game's shout key. Powers are unchanged."
- **When a conflicting mod is detected** (research R8):
  - the checkbox is drawn disabled, inside an unconditional `BeginDisabled(conflict)` / `EndDisabled()` pair (SKSE
    menu pair rule);
  - under it, in the warning color: "Disabled: this mod already gives shouts separate cooldowns: <dll>".
- **Takes effect**: on the next frame after "Apply changes", with no restart (FR-001).

### 1.3 Strings (`SKSE/Plugins/IntegratedMagic_Strings.txt`)

| Key | English default |
|---|---|
| `Item_SeparateShoutCooldowns` | Separate shout cooldowns |
| `Tooltip_SeparateShoutCooldowns` | (the tooltip above) |
| `Warn_ShoutCooldownModDetected` | Disabled: this mod already gives shouts separate cooldowns: (the menu appends the DLL name) |

## 2. Behavior while the patch is effective

`ShoutCooldownsActive()` = flag on && no conflicting DLL.

| Situation | Result |
|---|---|
| A shout is used (from a slot or the game's shout key) | That shout goes on cooldown for the game's recovery time (words × Shout Recovery multiplier). No other shout is affected |
| A shout slot is pressed, its shout on cooldown, the slot not active | Press ignored: no gear change, no session change. Every mode |
| A shout slot is pressed, its shout ready, other shouts on cooldown | Normal activation; the game accepts the shout |
| The active shout slot is pressed again | Unchanged (for example the Press toggle off) |
| The game's shout key, the equipped shout on cooldown | The game refuses it (its own sound and meter) |
| The game's shout key, the equipped shout ready | The game accepts it |
| A shout cancelled before its first word | No cooldown |
| A power (lesser or greater), from a slot or the game's shout key | Exactly as today, including its slot timer |
| The same shout in several slots | One cooldown; every one of those slots shows it and is blocked |
| A shout on cooldown assigned to another slot | That slot shows the remaining time at once |
| Game paused (any pausing menu) | The cooldowns do not run |
| Load, new game | The store is cleared, then the game's timer, if above 0, is given to the shout that started it (`currentShout`, else the voice slot's shout); every other shout is free (research R7) |
| Patch turned on | The same seed from the game's current timer; nothing else is blocked |
| Patch turned off | The game's timer gets the time the single timer would hold; the store is cleared; the game's default behavior is back |
| NPCs and dragons | Unchanged |

## 3. Behavior while the patch is not effective

Everything is exactly as before the change:
- the plugin never writes the game's timer;
- `SlotCooldownTracker` follows the single timer, in every slot holding a shout (the timer blocks them all), with the
  length of the shout that set it;
- the Hold / Automatic early exit on `GetVoiceRecoveryTime() > 0` is kept;
- the popup shows cooldowns only if the spell cooldown patch is on.

## 4. HUD and popup

- **Shout slots**: they show the cooldown of the shout they hold with the existing look: the dimmed icon refilled from
  the bottom up, from the shout's full length to zero, and a pulse when it ends. A clear never pulses.
- **The popup**: a slot shows its cooldown when the spell cooldown patch is on (every slot, as today), or when it is a
  shout slot whose shout is on cooldown (`SlotView::onShoutCooldown`). With only this patch on, power and spell slots
  show no cooldown in the popup, as today.
- **Power slots**: unchanged in the HUD and the popup, whatever this patch is.

## 5. Log lines

**Debug build only** (`MAGIC_DEBUG_LOG`, prefix `[Cooldown]`):

| Line | When |
|---|---|
| `[Cooldown] shout start: shout=<id> words=<n\|?> total=<s>s source=<currentShout\|voice>` | A rise of the game's timer, attributed |
| `[Cooldown] shout rise ignored: value=<s>s voice=<id\|none> (no shout)` | A rise with a power or nothing in the voice slot |
| `[Cooldown] shout end: shout=<id> after <s>s` | A cooldown reached 0 |
| `[Cooldown] shout slot=<s> press REFUSED: shout=<id> remaining=<r>s/<t>s` | The gate |
| `[Cooldown] voice timer: voice=<id\|none> -> <s>s (<shout\|game-equivalent>)` | The written value's target changed (not every frame) |
| `[Cooldown] voice timer: plugin equip voice=<id> -> <s>s` | The immediate write after a plugin equip or restore |
| `[Cooldown] shout seeded (<load\|new game\|patch on>): shout=<id> remaining=<r>s total=<t>s source=<currentShout\|voice>` or `shout seed: nothing (timer=<s>s voice=<id\|none>)` | The seed |
| `[Cooldown] shout cooldowns cleared (<load\|new game\|patch off>): <n>` | Load, new game, patch off (a conflict is found at `kDataLoaded`, before the patch can ever be effective, so it clears nothing) |
| `[Cooldown] patch off -> voice timer=<s>s (game-equivalent)` | The off edge |

**Always on** (`spdlog::warn`): `[Cooldown] separate shout cooldowns disabled: <dll> detected`, once at
`kDataLoaded`, only with a hit.

## 6. Interfaces

```cpp
// include/Domain/ShoutCooldowns.h — no RE:: types
namespace IntegratedMagic {
    struct ShoutCooldownEntry { float totalSecs; float remainingSecs; int words; };
    struct EndedShoutCooldown { std::uint32_t shoutID; float totalSecs; };
    struct SlotShoutCooldownInfo { bool onCooldown; std::uint32_t shoutID; float remainingSecs; float totalSecs; float progress; };
    class ShoutCooldowns {
    public:
        static ShoutCooldowns& Get();
        bool Start(std::uint32_t id, float secs, int words);
        void Seed(std::uint32_t id, float remainingSecs, float totalSecs, int words);
        std::vector<EndedShoutCooldown> Tick(float dt);
        std::optional<ShoutCooldownEntry> Get(std::uint32_t id) const;
        std::size_t Clear();
        bool Empty() const noexcept;
        std::uint32_t ClearCount() const noexcept;
    };
}

// include/Domain/State.h — MagicState
SlotShoutCooldownInfo SlotShoutCooldown(int slot) const;

// include/Adapters/Outbound/VoiceTimer.h
namespace IntegratedMagic::VoiceTimer {
    struct UsedShout { RE::FormID shoutID; int words; bool fromCurrentShout; };  // words -1 if unknown
    float Read(RE::PlayerCharacter*);                         // 0 if no high process
    void Write(RE::PlayerCharacter*, float secs);             // high->voiceRecoveryTime, clamped >= 0
    std::optional<UsedShout> CurrentShout(RE::PlayerCharacter*);  // high->currentShout, else selectedPower as TESShout
    RE::TESForm* VoiceForm(RE::PlayerCharacter*);             // selectedPower
    int InferWords(RE::FormID shoutID, float totalSecs);      // from variations × kShoutRecoveryMult; -1 if not found
    float InferTotal(RE::FormID shoutID, float remaining);    // closest variation total >= remaining; remaining if not found
}

// include/Application/SpellSystemController.h
enum class ShoutSyncReason : std::uint8_t { PatchOn, Load, NewGame, PatchOff };
constexpr std::string_view ToString(ShoutSyncReason);  // "patch on", "load", "new game", "patch off"

// Application::SpellSystemController
void UpdateShoutCooldowns(float dt) const;                       // private; OnFrame start: edges, seed, detect, tick
void WriteVoiceTimer(std::optional<RE::TESForm*> voice) const;   // private; OnFrame end with std::nullopt (read the voice
                                                                 // slot), and right after plugin equips with what was
                                                                 // equipped (nullptr = voice slot left empty)
void ClearShoutCooldowns(ShoutSyncReason reason) const;          // public; load, new game, patch off

// include/Config/Ports/PatchSettings.h — the port every layer reads (Constitution I)
bool IPatchSettings::SeparateShoutCooldowns() const;             // the stored flag
bool IPatchSettings::ShoutCooldownsActive() const;               // flag && no conflicting DLL; every runtime path
std::string_view IPatchSettings::ShoutCooldownConflict() const;  // the conflicting DLL name, empty = none

// include/Config/ConfigAdapter.h — adapter only, called by plugin.cpp at kDataLoaded
void MagicConfigAdapter::SetShoutCooldownConflict(std::string name);

// include/Domain/SlotCooldownTracker.h
void SlotCooldownTracker::Update(float dt, bool trackVoiceTimer = true);  // false while the patch is effective
void SlotCooldownTracker::NoteVoiceRise(float value);  // a real rise with no shout in the voice slot: power branch only

// include/UI/HudView.h — SlotView
bool onShoutCooldown{};  // the slot's shout has a running cooldown (patch effective only)
```
