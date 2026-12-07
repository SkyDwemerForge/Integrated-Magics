# Data Model: Separate cooldowns per shout

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md)

Everything here lives in memory on the main thread. Nothing is saved except the INI flag.

## 1. `ShoutCooldownEntry` (Domain, `include/Domain/ShoutCooldowns.h`)

One per player shout on cooldown, keyed by the shout's `FormID` (`std::uint32_t`).

| Field | Type | Meaning |
|---|---|---|
| `totalSecs` | `float` | Length at the start: the game's timer value at the rise (R2), or the inferred total on a seed (R7) |
| `remainingSecs` | `float` | Time left, counted down by the frame delta while the game is not paused (R3) |
| `words` | `int` | Word count used (1–3), or -1 if unknown. For the logs |

**Rules**:
- `0 < remainingSecs <= totalSecs`. An entry reaching 0 is removed and reported as ended.
- **`Start(id, secs, words)`**:
  - `secs <= 0`: nothing;
  - an entry already there is **replaced**: a shout can only be used when its own cooldown is over, so a second rise
    for the same shout means the game started a new one;
  - returns whether an entry was written.
- **`Seed(id, remainingSecs, totalSecs, words)`**: like `Start`, with `totalSecs >= remainingSecs` (the HUD fill
  starts part-way).
- **No game types**: this is the "cooldown math" Principle VI asks to keep testable.

## 2. `ShoutCooldowns` store (Domain singleton)

| Member | Meaning |
|---|---|
| `_running : unordered_map<uint32_t, ShoutCooldownEntry>` | The running cooldowns |
| `_clearCount : uint32_t` | +1 at each `Clear()`, so the HUD can tell a clear from an end (as `SpellCooldowns`) |

API (mirrors `SpellCooldowns`):
- `bool Start(id, secs, words)`;
- `void Seed(id, remaining, total, words)`;
- `vector<EndedShoutCooldown> Tick(dt)`;
- `optional<ShoutCooldownEntry> Get(id) const`;
- `size_t Clear()`;
- `bool Empty() const`;
- `uint32_t ClearCount() const`.

## 3. `SlotShoutCooldownInfo` (Domain view)

Returned by `MagicState::SlotShoutCooldown(slot)`: `onCooldown`, `shoutID`, `remainingSecs`, `totalSecs`, and
`progress` (= 1 − remaining / total, 0 → 1).
- **Off** (`onCooldown = false`) when the slot is not a shout slot, holds a power, holds nothing, or its shout has no
  entry.

## 4. Voice timer sync state (Application, private to `SpellSystemController`)

Not session state: it describes the game's timer, not a slot activation. It survives sessions by design and is reset
by the clears below.

| Field | Type | Meaning |
|---|---|---|
| `lastWritten` | `float` | The value the plugin last left in the game's timer. -1 = nothing written yet (seed pending) |
| `gameEquivalentSecs` | `float` | What the single timer would hold without the feature: the last rise, counted down by the same clock (R4) |
| `lastVoiceFormID` | `FormID` | The voice slot form at the last write, to log target changes once |
| `wasActive` | `bool` | The effective flag last frame, to catch the on/off edges (R7) |
| `pluginVoiceThisFrame` | `std::optional<RE::TESForm*>` | The form the last plugin equip or restore left in the voice slot, preferred by the next end-of-frame write, then reset (research R4) |
| `seedReason` | `ShoutSyncReason` | Why the next seed happens, for its log line: `PatchOn` (set on the on edge), `Load`, `NewGame` (set by the clears) |

`enum class ShoutSyncReason : std::uint8_t { PatchOn, Load, NewGame, PatchOff };` is declared in
`SpellSystemController.h` with a `constexpr std::string_view ToString(ShoutSyncReason)` (`"patch on"`, `"load"`,
`"new game"`, `"patch off"`). It is used by the seed and clear logs, never as a stored pointer.

## 5. Conflict detection result (Application)

| Field | Type | Meaning |
|---|---|---|
| `conflictingModule` | `std::string` (empty = none) | Name of the first known per-shout cooldown DLL found at `kDataLoaded` (R8). Kept by `MagicConfigAdapter` (`_shoutCooldownConflict`), set by `plugin.cpp` through `SetShoutCooldownConflict`, read through the port (`ShoutCooldownsActive()`, `ShoutCooldownConflict()`) |

## 6. Config

| Field | INI | Default |
|---|---|---|
| `MagicConfig::separateShoutCooldownsPatch : bool` | `[Patches] SeparateShoutCooldownsPatch` | `false` (a missing key = off) |

Port `IPatchSettings` (Constitution I: every layer reads config through it):
- `SeparateShoutCooldowns()`: the stored flag.
- `ShoutCooldownsActive()`: `SeparateShoutCooldowns() && conflictingModule.empty()`. Every runtime path reads this
  one.
- `ShoutCooldownConflict() -> std::string_view`: the conflicting DLL name, empty = none. Read by the menu.

Adapter only: `MagicConfigAdapter::SetShoutCooldownConflict(std::string)`, called once by `plugin.cpp` (the
composition root) at `kDataLoaded`.

## 7. State transitions of the sync

```text
            effective off
   ┌──────────────────────────────────────────────┐
   │  Off: no read, no write. SlotCooldownTracker │
   │  shout path on (as today)                    │
   └───────────────┬──────────────────────────────┘
       effective on│ (toggle on, or start-up with the flag on)
                   ▼
   ┌───────────────────────────┐  load / new game: clear store, lastWritten = -1
   │ SeedPending (lastWritten  │◄──────────────────────────────────────────┐
   │ = -1)                     │                                           │
   └───────────────┬───────────┘                                           │
     first frame,  │ seed from the game's timer (R7)                       │
     game unpaused ▼                                                       │
   ┌───────────────────────────────────────────────────────────────────┐   │
   │ Running, each frame:                                              │───┘
   │  1. detect a rise (game > lastWritten + 0.05) → Start(shout)      │
   │  2. tick store + gameEquivalentSecs (not paused)                  │
   │  3. slot events (gate reads the store; plugin equips write at once)│
   │  4. write the voice slot's value (R4)                             │
   └───────────────┬───────────────────────────────────────────────────┘
      effective off│ (toggle off, or conflict)
                   ▼
     write gameEquivalentSecs (only if lastWritten >= 0), clear store, lastWritten = -1 → Off
```

## 8. HUD view

One new field, `SlotView::onShoutCooldown : bool` (`include/UI/HudView.h`): set when the slot's shout has a store
entry (§3), which only happens while the patch is effective. The popup uses it to show shout timers without showing
power or spell cooldowns (spec FR-008, FR-010).

`SlotView::onCooldown`, `cooldownProgress` and `justFinishedCooldown` are filled for shout slots from §3 while the
patch is effective, and from `SlotCooldownTracker` otherwise (as today). Power slots always come from
`SlotCooldownTracker`.
