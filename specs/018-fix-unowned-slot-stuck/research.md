# Research: A slot with a shout, power or spell the character does not have no longer gets stuck

Source: `main` at `87d4fb5`, CommonLibSSE-NG in `extern/CommonLibVR-ng`.

## R1. Why a shout slot gets stuck today

- **Finding**: `OnSlotPressed` (shout branch, `src/Domain/MagicStateSlot.cpp`) checks only the shout cooldowns, then
  `PrepareSlotEntry` saves the gear, and the controller equips the shout and sends the shout input DOWN
  (`startShoutDispatch`). `PumpAutoAttack` keeps the input held every frame while `_shout.held`.
- **How a shout slot ends**:
  - Hold: the release sets `waitingStopEvent`, then the `shoutStop` animation event ends it (`OnShoutStop`).
  - Automatic: `OnShoutStop` ends it.
  - Press: a second press, or `OnShoutStop`.
  - Power: in Hold, the hotkey release; in Automatic, after 0.2 s (`powerAutoSecs`); in Press, a second press.
- **The gap**: a shout the character does not have never starts, so `shoutStop` never comes (Hold, Automatic). Only
  the 30 s timeout (`PumpAutomatic`) ends the slot. Meanwhile the slot holds the session, so another slot cannot take
  over: `CanOverwriteNow()` refuses while a shout is unfinished, unless its mode is Press.
- **Decision**: check ownership before the session starts (R2-R4), and add a start deadline for shout and power slots
  (R6).

## R2. How to tell whether the character has a spell or power

- **Decision**: `PlayerHasSpell(player, spell)` returns true when any of these holds:
  - `RE::Actor::HasSpell(spell)`;
  - the spell is in the player base's spell list (`GetActorBase()->actorEffects->GetIndex(spell)`, `TESActorBase` is
    a `TESSpellList`);
  - the spell is in the race's spell list (`GetRace()->actorEffects->GetIndex(spell)`, `TESRace` is a
    `TESSpellList`).
- **Rationale**: `Actor::HasSpell` is the engine's own test (`RELOCATION_ID(37828, 38782)`, SE and AE). What it reads
  (added spells only, or also the base and race lists) is not documented. Reading the two lists as well makes race
  powers (Highborn, Battle Cry) and the base's spells count, whatever the engine function covers. Powers are
  `SpellItem`s, so the same test covers them.
- **Alternatives considered**:
  - Only `HasSpell`: would refuse race powers if the engine function reads added spells only. Rejected for safety.
  - Reading `addedSpells` by hand: duplicates the engine function. Rejected.

## R3. How to tell whether the character can use a shout

- **Decision**: `PlayerCanUseShout(player, shout)` returns true when the character has the shout and its first word is
  usable:
  - "has the shout": `RE::Actor::HasShout(shout)` (`RELOCATION_ID(37829, 38783)`), or the shout is in the base's or
    the race's `actorEffects->shouts` list (the same reasoning as R2);
  - "first word usable": `shout->variations[0].word` exists, is learned (`TESForm::GetKnown()`, record flag `kKnown`,
    `1 << 6`) and unlocked (record flag `kUnlocked`, `1 << 0`, the flag the game sets when a dragon soul unlocks the
    word).
- **Rationale**: the game shouts with the words that are both learned and unlocked, starting from the first. A shout
  whose first word is not unlocked cannot be used from the shout key either (spec FR-003). Later words do not matter:
  the game uses the usable ones (spec edge case).
- **Alternatives considered**: `TESShout::GetKnown()` (virtual 17, overridden by `TESShout`): what it checks is not
  documented. Rejected; the explicit word test says exactly what FR-003 says.
- **Risk**: a modded shout with no word in `variations[0]`. It would count as not usable. Logged with the reason
  `no first word`, so it shows in the debug log; the fallback (R6) would not apply because the press is refused.

## R4. Where the press is refused

- **Decision**: a new domain helper, `ComputeSlotOwnership(slot)` (`Domain/SlotOwnership.h/.cpp`, next to
  `ComputeSlotAffordability`), returns `{assigned, owned, missingID, reason}` for the slot's content:
  - shout slot: the shout (R3) or the power (R2);
  - spell slot: every assigned spell (R2); the slot is owned only when all of them are (spec Q1). A slot whose spell
    IDs no longer resolve is `assigned = false`, as today (`PrepareSlotEntry` already refuses it).
- `OnSlotPressed` calls it:
  - shout branch: right after the shout cooldown gate, before `PrepareForOverwriteToSlot`;
  - spell branch: right after the spell cooldown gate, before `PrepareForOverwriteToSlot`.
- **Rationale**: the same place as the cooldown refusals (specs 012, 013). The "active slot pressed again" branches stay
  first, so an active Press slot can still be turned off. Being before the overwrite means the active slot is
  untouched (FR-006), and before `PrepareSlotEntry` means no snapshot, no session, no cooldown (FR-001, FR-004, FR-007).
  It is evaluated at every press, so a form learned again works at once (FR-008).
- **Alternatives considered**: refusing inside `PrepareSlotEntry`: it runs after the overwrite of the active slot.
  Rejected (FR-006).

## R5. How the HUD shows the slot

- **Decision**: `SlotView` gets `bool owned{true}`. `HudController` fills it from `ComputeSlotOwnership(i)` for assigned
  slots. `SlotDrawer` computes `castable = sv.owned && (!sv.hasSpells || sv.canCast)`, so an unowned slot gets the
  existing "cannot pay" look, shout slots included. When the form comes back, the existing pulse on the
  not-castable to castable edge plays, as it does when magicka refills.
- **Rationale**: FR-010 asks for the same look as a slot the character cannot pay for; that look already exists and is
  driven by `castable`.
- **Cost**: at most 64 slots × up to 2 forms per frame. Each check is `HasSpell` / `HasShout` (an engine lookup) and at
  most two short list scans; no allocation, no I/O (frame budget).
- **Not changed**: the assignment popup in the Magic Menu (only owned forms can be assigned there).

## R6. The start deadline for shout and power slots (spec Q2, FR-013)

- **Decision**: two fields in `ShoutState`: `started` (latched) and `startWaitSecs`.
  - `PumpAutomatic`, after the safety timeout check, while a shout session is active and `!finished && !started`:
    if the voice has started (below), set `started`; otherwise add `dt`. At `kMaxShoutStartSecs` (1.5 s) it ends the
    slot: release the shout input if held, `finished = true`, then `ForceExit` (restore and finalize).
  - `OnShoutStop` also sets `started` (a stop proves a start).
  - Both fields are reset by `ShoutState::Reset()`, which every exit path already calls, and explicitly by
    `PrepareSlotEntry`, which sets the shout fields one by one (Constitution II).
- **"The voice has started"** (`IsVoiceStarted(player, form)`, `Domain/CasterUtil`): the player's voice caster
  (`GetMagicCaster(CastingSource::kOther)`, which casts shouts and powers) is not in `kNone` **and** its
  `currentSpell` is the slot's form: the power itself, or one of the shout's variation spells
  (`variations[i].spell`).
  - **Why the spell must match** (analysis A1): the slot can be pressed while the voice caster is still busy with
    something else, such as a shout used with the shout key a moment before. A state test alone would latch that as
    this slot's start.
  - **Why not `HighProcessData::currentShout`** (analysis U1): spec 013 reads it after a shout is over to find which
    shout set the voice timer, so it stays set once a shout ends. After any earlier shout it would latch every later
    shout slot as started at once, and the deadline would never fire. Rejected.
  - A Hold shout being charged has its caster out of `kNone` from the first frame of the charge, so it is latched long
    before 1.5 s (spec US4 scenario 3).
  - Automatic powers already end after 0.2 s by their own rule, before the deadline.
- **Unpaused time** (US4 scenario 4): `PumpAutomatic` runs only when input is not blocked, so menu time does not count.
- **Risk**: two facts are checked in game, quickstart §0: the voice caster leaves `kNone` with `currentSpell` set to
  the shout's variation spell or the power from the first frame of the charge, and it goes back to `kNone` between
  shouts. While a shout slot waits, the debug build logs the caster state and spell (`[State] ShoutStart: ...`).
  If a shout or power that does start never matches, the deadline would end it after 1.5 s; §0 and the regression run
  (§4) catch that before merge.
- **Alternatives considered**:
  - The voice recovery timer rising: it rises only when the shout is released, after a Hold charge. Rejected.
  - The `MagicCasterStartCastHook` on the voice caster: `StartCastImpl` runs when the spell is cast, after the charge.
    Rejected for the same reason.
  - Animation events (`BeginCastVoice`, `shoutStart`): their names are not confirmed for every graph. Kept as a
    fallback idea only.

## R7. The shout input is not released on a forced exit

- **Finding**: `ForceExit` releases held attack inputs (`leftAttack`, `rightAttack`) but not a held shout input, and
  `HandleForceExitResult` dispatches no shout release. A shout slot ended by the 30 s timeout, a hand-button cancel or a
  stagger therefore never sends the shout input UP. Only `ResetShoutState` stops `PumpAutoAttack` from sending more
  held events.
- **Decision**: `ForceExit` releases a held shout like the attacks (`result.shout = StopDispatchIntent{held}`,
  `_shout.held = false`), and `HandleForceExitResult` dispatches `DispatchShout(0.0f, held)`.
- **Rationale**: Constitution III, "every synthetic attack or shout input sent DOWN MUST be released UP on every exit
  path". The new deadline (R6) exits through `ForceExit`, so it needs it; every other forced exit of a shout slot gets
  it too (spec FR-015).
- **Game load** (analysis R1): `NotifyLoadGame` also calls `ForceExit`, so a held shout sends its release during the
  load. It is one input event with value 0, the same kind the plugin sends on every normal exit, so it is expected to be
  harmless; quickstart §4.6 checks a load during a held Hold shout.

## R8. Logs

- `[State] OnSlotPressed: slot=<s> press REFUSED: <spell|shout|power>=<id> not owned (<reason>)`, reasons
  `not known`, `no first word`, `word not learned`, `word not unlocked`.
- `[State] ShoutStart: slot=<s> form=<id> started after <x>s (caster=<state> spell=<id>)`.
- `[State] ShoutStart: slot=<s> form=<id> voice busy with spell=<id> -> not this slot's start` (on the session's first
  pumped frame, when the caster is out of `kNone` with another spell).
- `[State] ShoutStart: slot=<s> form=<id> did not start in <x>s -> ForceExit`.
- `[State] ForceExit: shout input released held=<x>s`.
- No always-on line.

## R9. Docs and version

- `.claude/CLAUDE.md`: `ShoutState` fields, the ownership gate, the start deadline, the `ForceExit` shout release, the
  logs, a Common tasks row.
- Version: the `CMakeLists.txt` bump to 1.7.0.2 is already in the working tree (the user's change); nothing else.
