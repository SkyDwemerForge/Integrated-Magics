# Data Model: Cooldowns for spells cast from slots

**Spec**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md) | **Research**: [research.md](research.md)

## Saved settings

### Patch flag

| Field | Where | Type | Default | Rules |
|---|---|---|---|---|
| `MagicConfig::spellCooldownsPatch` | `IntegratedMagic.ini` `[Patches]` `SpellCooldownsPatch` | `bool` | `false` | Off = the plugin behaves as before (FR-001). Read through `IPatchSettings::SpellCooldownsEnabled()`. |

### Cooldown table

`MagicConfig::spellCooldownSecs`: `std::array<std::array<float, 5>, 3>`, indexed by `CooldownTypeIndex(SpellType)` and
`SpellLevel`.

| Row (type) | `SpellType` | Index |
|---|---|---|
| Concentration | `Concentration` | 0 |
| Cast | `Cast` | 1 |
| Bound weapon | `Bound` | 2 |

| Column (level) | `SpellLevel` | Minimum skill of the costliest effect |
|---|---|---|
| Novice | `Novice` (0) | below 25 |
| Apprentice | `Apprentice` (1) | 25–49 |
| Adept | `Adept` (2) | 50–74 |
| Expert | `Expert` (3) | 75–99 |
| Master | `Master` (4) | 100 and above |

- **Saved as**: `IntegratedMagic.ini` `[SpellCooldowns]`, keys `<Type>_<Level>`, for example `Concentration_Novice`,
  `Cast_Adept`, `Bound_Master` (15 keys).
- **Values**: seconds, 0 to 600 (`kMaxSpellCooldownSecs`), step 0.5 (`kSpellCooldownStepSecs`). A missing key takes
  its default from `kDefaultSpellCooldownSecs` (spec.md, Assumptions). An
  out-of-range value is clamped, and every value is rounded to the nearest 0.5 on load and on edit.
- **Read through** `ICooldownSettings::SpellCooldownSecs(SpellType, SpellLevel)`; 0 for any other type.

### Cooldown file entries

Read from `SKSE/Plugins/IntegratedMagics/SpellCooldowns.txt` at `kDataLoaded`; format in
[contracts/cooldown-file.md](contracts/cooldown-file.md).

`SpellCooldownFile` (`Persistence/`): `std::unordered_map<RE::FormID, float>`, runtime FormID → seconds.

| Rule | Behavior |
|---|---|
| Key | `<plugin>` (any case) + local form ID, resolved with `TESDataHandler::LookupForm` |
| The form | must be a `SpellItem` whose `DetectSpellType` is Concentration, Cast or Bound; anything else is skipped with a warning |
| Value | 0 to 600; outside the range it is clamped, with a warning. Any decimal is kept (no 0.5 rounding) |
| Duplicate | the last line wins, with a warning |
| Not saved back | the plugin never writes the file |

### Resolution

`ICooldownSettings::ResolveCooldown(const RE::MagicItem* spell) -> CooldownValue` (its `secs`):

1. Not a spell, or a power or shout (`DetectSpellType` Power / Shout / Unknown): **0**.
2. A file entry for the spell's FormID: **that value**.
3. Otherwise: **the table cell** for `DetectSpellType(spell)` and `DetectSpellLevel(spell)`.

Read at the release, so the table and file values in force at that moment set the cooldown's length.

## Runtime state (not saved)

### `SpellCooldowns` (`Domain/SpellCooldowns.h`)

A singleton, main thread only, with no `RE::` type.

```text
SpellCooldowns
├── running: unordered_map<uint32 spellID, Entry>
│     Entry { float totalSecs; float remainingSecs; int slot; }   // slot = where it was cast, for the logs
└── clearCount: uint32                                              // +1 at each Clear(), for the HUD (R9)
```

| Operation | Effect |
|---|---|
| `Start(id, secs, slot)` | `secs <= 0` → nothing. Already running → nothing (keeps its time; a dual cast starts one). Else insert `{secs, secs, slot}`. Returns whether it started |
| `Tick(dt)` | `remaining -= dt` for each entry; entries reaching 0 are removed and returned (for the `end` log) |
| `Get(id)` | `optional<Entry>` |
| `Clear()` | removes every entry, increments `clearCount`; returns how many entries there were |
| `Empty()` | no entry |
| `ClearCount()` | the current `clearCount` |

The stream watches are **not** in this store: they are session state and live in `HandMode` (below, and R2).

**State of one spell**:

```text
            Start(secs > 0)                Tick: remaining <= 0
  [ready] ------------------> [on cooldown] -------------------> [ready]   (log: end)
     ^                              |
     +------------------------------+  Clear() (game load, new game, patch off)
```

### Slot cooldown view

`MagicState::SlotSpellCooldown(int slot) -> SlotSpellCooldownInfo`:

| Field | Meaning |
|---|---|
| `onCooldown` | any of the slot's spells is running |
| `spellID` | the spell that ends last |
| `remainingSecs`, `totalSecs` | that spell's times |
| `progress` | `1 − remaining / total`, 0 → 1 (the HUD fill) |

- **Which spells**: the slot's right and left spells (`Slots::GetSlotSpell`). A two-handed spell is stored in the left
  entry. A shout slot always returns `onCooldown = false`.
- **Always off** while the patch is off.

### HUD view (`HudView::SlotView`, existing fields)

| Field | Shout / power slot | Spell slot (patch on) |
|---|---|---|
| `onCooldown` | `SlotCooldownTracker` (unchanged) | `SlotSpellCooldown(slot).onCooldown` |
| `cooldownProgress` | tracker (unchanged) | `SlotSpellCooldown(slot).progress` |
| `justFinishedCooldown` | tracker (unchanged) | true on the frame the slot goes from on to off (`HudController` keeps `wasOnSpellCooldown[64]`) |

- **No pulse on a clear**: `HudController` keeps the last `SpellCooldowns::ClearCount()`. When it changed, it zeroes
  `wasOnSpellCooldown` before comparing, so a clear does not set `justFinishedCooldown`.
- **The popup** reads `onCooldown` and `cooldownProgress` only while the patch is on, for every slot (shouts and powers
  included). With the patch off it draws as today (FR-001, FR-014).

## Session state

### The concentration stream watch (`HandMode`, R2)

Two new fields in the existing `HandMode` (`include/Domain/State.h`), one watch per hand:

| Field | Type | Default | Meaning |
|---|---|---|---|
| `cooldownStreamID` | `std::uint32_t` | `0` | the concentration spell streaming from this hand's slot; 0 = no watch |
| `cooldownStreamSlot` | `int` | `-1` | the slot it was cast from (the session's `activeSlot` at the start) |

| Operation (`MagicState`) | Effect |
|---|---|
| `BeginCooldownStream(hand, id, slot)` | flushes a pending watch on that hand first, then sets both fields |
| `CooldownStream(hand) const` | `optional<uint32_t>`: the watched spell, for the controller's caster poll |
| `OnCooldownStreamEnded(hand)` | the stream stopped: clears the fields, then `OnSpellReleased(hand, id, slot)` (start + hand rule) |
| `FlushCooldownStream(hand)` (private) | a watch is pending: clears the fields, then `StartSpellCooldown(id, slot)` (start only, no hand rule) |
| `ResetHandMode(hand)` (private) | `FlushCooldownStream(hand)`, then `ModeFor(hand) = {}`. Every value reset of a `HandMode` goes through it |
| `DropCooldownStreams()` | clears both watches with no cooldown (load, new game, patch off) |

**Resets** (Constitution II): `FinishHand` calls `FlushCooldownStream`, and every `_left = {}` / `_right = {}` /
`ModeFor(hand) = {}` becomes `ResetHandMode(...)`:
- `ResetHandStates` (`State.h`);
- `DisableHand` (`MagicStateSlot.cpp`);
- `PrepareSlotEntry`, the shout branch and the missing-hand branches (`MagicStateSlot.cpp`);
- `OnSlotPressed`, the missing-hand branches (`MagicStateSlot.cpp`);
- `EnsureActiveWithSnapshot`, the power exit and `PrepareForOverwriteToSlot` (`MagicStateLifecycle.cpp`).

So a watch never survives its hand: the next session always starts with both fields at their defaults.

**State of one hand's stream watch**:

```text
                StartCastImpl(concentration spell, attributed)
  [none] ---------------------------------------------------------> [watching]
     ^                                                                  |
     |   caster no longer streaming that spell -> OnCooldownStreamEnded |
     |     (OnSpellReleased: start + hand rule)                         |
     +------------------------------------------------------------------+
     |   FinishHand or a HandMode reset -> FlushCooldownStream          |
     |     (StartSpellCooldown: start only)                             |
     +------------------------------------------------------------------+
     |   DropCooldownStreams (load, new game, patch off): no cooldown   |
     +------------------------------------------------------------------+
```

### Other session structs

No new field in `SessionState`, `RestoreContext`, `ShoutState` or `AutoAttackState`. The deferred hand rule for a
skipped charge (R4) needs no field: `OnSpellFired` applies it when a cooldown is running for the hand's session
spell.
