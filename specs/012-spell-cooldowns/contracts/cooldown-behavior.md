# Contract: settings, behavior and logs of spell cooldowns

**Spec**: FR-001 to FR-018, FR-023 | **Research**: R1–R5, R7–R10 | **Data model**: [data-model.md](../data-model.md)

## §1. INI keys (`IntegratedMagic.ini`)

```ini
[Patches]
SpellCooldownsPatch = false

[SpellCooldowns]
Concentration_Novice = 1.0
Concentration_Apprentice = 3.0
Concentration_Adept = 6.0
Concentration_Expert = 10.0
Concentration_Master = 15.0
Cast_Novice = 3.0
Cast_Apprentice = 6.0
Cast_Adept = 10.0
Cast_Expert = 15.0
Cast_Master = 30.0
Bound_Novice = 30.0
Bound_Apprentice = 33.0
Bound_Adept = 36.5
Bound_Expert = 40.0
Bound_Master = 44.0
```

- **Load**: a missing key keeps its default (`false`, and the cell of `kDefaultSpellCooldownSecs` in
  `Shared/SpellCooldownLimits.h`, the values above). An out-of-range value is clamped to 0–600, and every
  value is rounded to 0.5.
- **Save**: by "Apply changes" (`MagicConfig::Save`), with every key written.
- **Shipped `IntegratedMagic.ini`**: gets the same keys with the defaults, so the file documents them.
- **No existing key** changes (Constitution V).

## §2. Settings page (Patches tab)

After "Skip channeling":

1. **Checkbox** `Item_SpellCooldowns` ("Spell cooldowns"), with tooltip `Tooltip_SpellCooldowns`:
   - spells cast from a slot are blocked for a time after they are released;
   - the time comes from the table below, or from `SpellCooldowns.txt` for listed spells;
   - shouts and powers keep the game's own cooldowns.
2. **Table**, below the checkbox, inside an unconditional `BeginDisabled(!patch)` / `EndDisabled()` pair:
   - **Header row**: an empty cell, then `SpellLevel_Novice`, `SpellLevel_Apprentice`, `SpellLevel_Adept`,
     `SpellLevel_Expert` and `SpellLevel_Master`.
   - **One row per type**, with its label (`SpellType_Concentration`, `SpellType_Cast`, `SpellType_Bound`, the existing
     keys), then 5 `InputFloat` fields (step 0.5, format `%.1f s`).
   - **Editing**: an edit clamps to 0–600 and rounds to 0.5, then marks the page dirty.
   - **IDs**: `PushID` / `PopID` per row and per cell, unconditional.
3. **Hint** `Hint_SpellCooldownsFile`, one disabled-text line: "Per-spell values: SpellCooldowns.txt (see
   SpellCooldowns.example.txt)".

All labels come from `IntegratedMagic_Strings.txt`, with English defaults (FR-017).

## §3. Behavior (patch on)

| Moment | What happens |
|---|---|
| A fire-and-forget spell (Cast, Bound) is released from its slot | `OnSpellReleased(hand, id)`: the cooldown starts if the value is above 0; then the hand rule (§4) |
| A concentration spell starts streaming from its slot | the hand's stream watch is set (`HandMode`); a watch already pending on that hand is flushed first |
| A watched stream stops (the caster leaves `kCasting` or changes spell) | `OnCooldownStreamEnded(hand)` → `OnSpellReleased(hand, id, slot)` with the attribution taken at the start: start + hand rule |
| The hand ends or is reset while its stream is still watched (`FinishHand`, any `HandMode` reset) | the watch is flushed: the cooldown starts at once, with no hand rule; the restore then stops the stream |
| A dual cast releases both hands | one cooldown for the spell (the second `Start` is ignored) |
| A slot press while any of its spells runs | ignored: no gear change, no exit; the active session goes on. A shout slot is never checked |
| The active slot pressed again (Press mode off) | as today, even if one of its spells went on cooldown |
| Each frame, game not paused | the time left of every running cooldown goes down by the frame's time |
| Game paused (any menu that pauses it) | no time passes |
| `kPostLoadGame`, `kNewGame`, `TESLoadGameEvent` (`NotifyLoadGame`) | every cooldown is cleared, and both stream watches are dropped with no cooldown |
| The patch turned off | the same, on the next frame |
| The assignment popup | shows every slot's cooldown (spells, shouts, powers) with the HUD look; with the patch off it draws as today |

With the patch **off**, none of the above happens, and `OnSpellReleased` returns at once.

## §4. The hand rule (FR-023)

After a release that started (or found running) a cooldown above 0, while the session is still active with that
spell in that hand and the hand is not finished:

| Hand mode | Action |
|---|---|
| Hold, no auto-attack | `FinishAndFinalize(hand)` |
| Press (manual, or after the auto-cast) | `FinishAndFinalize(hand)` |
| Hold with auto-attack | none: the hand already ends after this release (`CastStop`) |
| Automatic | none: `OnSpellFired` / `OnCastStop` already end it |
| Press with auto-attack, charge skipped and still owed (`chargeSkipped && skipMagickaOwed > 0` on the hand or its dual partner, Skip Channeling) | none at the release. `OnSpellFired`'s `pressActive` branch applies the rule after the drain, when a cooldown is running for the hand's session spell |

- **Dual cast** (`_session.isDualCasting`): both hands are finished in the same call, so their UP intents leave in the
  same frame (Principle IV).
- **The result**: a `StateExitResult`, which the controller executes with `HandleExitAllResult`. The restore follows
  through `ScheduleSpellFireFinalize`, as for an interrupted cast (spec 005).
- **The deferred rule** (Skip Channeling): `OnSpellFired` takes the owed magicka into `magickaToDrain` first, then
  finishes the hand (and its dual partner) as its non-Press branch does: `FinishHand`, the stop intents and
  `finalizeLeft` / `finalizeRight`. Whichever of the release and the fire comes second applies the rule, so the
  spell costs its vanilla price in both orders.
- **The flush**: a stream watch flushed by `FinishHand` or a reset only starts the cooldown; the hand is already
  ending.

## §5. Debug log lines (`MAGIC_DEBUG_LOG`, prefix `[Cooldown]`)

| Event | Line |
|---|---|
| Fire-and-forget release seen | `[Cooldown] release: hand=<L\|R> spell=<id> type=<Cast\|Bound> slot=<s>` |
| Stream watch set | `[Cooldown] stream start: hand=<L\|R> spell=<id> slot=<s>` |
| Stream stopped | `[Cooldown] stream end: hand=<L\|R> spell=<id> caster=<state>` |
| Stream still running at the hand's end | `[Cooldown] stream flushed: hand=<L\|R> spell=<id> (hand ended)` |
| Hand rule deferred | `[Cooldown] hand=<L\|R> charge skipped -> hand rule after the fire` |
| Release not counted | `[Cooldown] release ignored: hand=<L\|R> spell=<id> (no session\|not the slot spell\|patch off)` |
| Cooldown started | `[Cooldown] start: spell=<id> '<name>' slot=<s> secs=<x> from=<file\|table <Type>/<Level>>` |
| Value 0 | `[Cooldown] none: spell=<id> '<name>' secs=0 from=<...>` |
| Already running | `[Cooldown] already running: spell=<id> remaining=<x>s` |
| Hand ended by the rule | `[Cooldown] hand=<L\|R> mode=<Hold\|Press> released with cooldown -> finish + finalize[ (dual)][ (after fire)]` |
| Cooldown ended | `[Cooldown] end: spell=<id> after <x>s` |
| Press refused | `[Cooldown] slot=<s> press REFUSED: spell=<id> remaining=<x>s/<total>s` |
| Cleared | `[Cooldown] cleared (<load\|new game\|patch off>): <n> cooldown(s), <m> stream watch(es) dropped` |

The always-on lines are the file summary and warnings ([cooldown-file.md](cooldown-file.md) §3).

## §6. Interfaces (for the plan)

| Interface | Layer | Purpose |
|---|---|---|
| `IPatchSettings::SpellCooldownsEnabled() const` | Config port | the flag |
| `ICooldownSettings::SpellCooldownSecs(SpellType, SpellLevel) const` | Config port | a table cell |
| `ICooldownSettings::ResolveCooldown(const RE::MagicItem*) const -> CooldownValue` | Config port | file entry, else table cell, else 0; `CooldownValue { float secs; bool fromFile; SpellType type; SpellLevel level; }` feeds the `from=` of the logs |
| `SpellLevel`, `SpellLevelFromMinimumSkill(int)`, `DetectSpellLevel(const RE::MagicItem*)` | Shared | the level |
| `SpellCooldowns` | Domain | running cooldowns and the clear count (data-model) |
| `MagicState::OnSpellReleased(Hand, std::uint32_t spellID, int slot) -> StateExitResult` | Domain | start + hand rule |
| `MagicState::BeginCooldownStream(Hand, std::uint32_t, int)`, `CooldownStream(Hand) const -> std::optional<std::uint32_t>`, `OnCooldownStreamEnded(Hand) -> StateExitResult`, `DropCooldownStreams() -> int` | Domain | the stream watch in `HandMode` (data-model "Session state") |
| `MagicState::AttributeRelease(Hand, const RE::MagicItem*) const -> std::optional<int>` | Domain | the session slot, when the release belongs to it |
| `MagicState::SlotSpellCooldown(int slot) const -> SlotSpellCooldownInfo` | Domain | gate and HUD |
| `SpellCooldownFile::Load()`, `Find(FormID) -> std::optional<float>` | Persistence | the file |
| `ParseCooldownLine(std::string_view) -> CooldownLineResult` | Persistence (no `RE::`) | §2 checks 1–4 of the file contract |
