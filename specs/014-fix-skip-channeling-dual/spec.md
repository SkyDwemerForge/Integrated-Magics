# Feature Specification: Fix Skip Channeling not applying to dual cast

**Feature Branch**: `fix/skip-channeling-dual` (from `main`)

**Created**: 2026-12-07

**Status**: Implemented (code, 2026-12-07; release and debug build with 0 warnings). In-game gates G1 (T005) and G2 (T007) and the in-game validation (T009-T014, T016) are pending; no fallback applied yet.

**Input**: User description: "Corrigir Skip Channeling patch que não esta funcionando para dual cast. O patch não esta
realizando o skip para disparar a spell imediatamente em caso de dual cast da mesma spell com o perk de dual cast para
aquela escola de magia."

## Background & Investigation Findings *(context)*

Findings from reading the current code and the user's plugin log of 2026-12-07 (`IntegratedMagic.log`, sessions at
16:43:02, 16:45:32, 16:46:05 and 16:46:28). They explain the defect and bound the scope; they do not prescribe the fix.

1. **What the user sees**: with Skip Channeling ON, a slot with the same spell in both hands and the school's
   dual-cast perk charges for the full time before the dual cast fires. The same spell in a single-hand slot fires
   instantly. In the log, single-hand Fireball and Icy Spear sessions log `SkipChanneling: applied` about 0.2 s after
   the key press and fire 0.38–0.42 s after it, about 0.22 s after the cast starts. The dual sessions fire 0.9–1.1 s
   after the key press, about 0.72 s after the cast starts, and no `SkipChanneling` line appears at all.
2. **How the patch handles dual cast today** (spec 002, FR-012): to keep both hands in sync (Constitution IV), the
   skip is applied only when **both** hands are eligible in the same frame. If only one hand is eligible, nothing is
   skipped and that hand "keeps charging naturally until the other also reaches the charging state".
3. **Why it never applies (confirmed from the log)**: with the dual-cast perk, the game charges a dual cast through
   the **left hand only**. The log shows `BeginCastLeft`, the `MLh_*` animation events, and only the left hand moving
   to the casting phase. The right hand's caster stays idle (`cast=0`) for the whole session, so the right hand never
   becomes eligible, the "both hands" condition is never met, and the charge is never skipped. Spec 002's design
   assumed that both hands charge in a dual cast, and that assumption does not hold.
4. **The rest of the session is fine**: the dual cast fires once and is a real dual cast, and both hands end
   together. Only the skip is missing.
5. **No diagnostic**: when the dual pairing does not happen, nothing is logged, so the DEBUG log does not show why
   the patch was not applied.
6. **When the plugin treats a slot as a dual cast**: the same spell in both hands, auto-attack on for both hands, and
   a dual-cast cost multiplier that shows the player has the school's dual-cast perk. Skip Channeling only acts on
   hands cast automatically (Automatic mode, or Press mode with auto-attack).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Dual cast fires instantly with Skip Channeling (Priority: P1)

A player has Skip Channeling enabled, the dual-cast perk for a school (for example Destruction Dual Casting), and a
slot with the same fire-and-forget spell (for example Fireball) in both hands, set to cast automatically. They press
the slot hotkey. The dual cast fires right away, without the charging animation, exactly as the same spell does in a
single-hand slot.

**Why this priority**: this is the reported defect. The patch currently does nothing for dual cast, which is the most
powerful way to use a spell from a slot.

**Independent Test**: enable Skip Channeling, take the Destruction dual-cast perk, assign Fireball to both hands of a
slot in Automatic mode, and press the hotkey. The dual cast must fire as fast as a single-hand Fireball from a slot, counted from the start of the casting gesture,
and the DEBUG log must show the skip applied.

**Acceptance Scenarios**:

1. **Given** Skip Channeling ON, the dual-cast perk, and the same Cast spell in both hands in Automatic mode,
   **When** the slot hotkey is pressed, **Then** a single dual cast fires without the charging animation, and the
   session ends and restores equipment normally.
2. **Given** the same setup in Press mode with auto-attack, **When** the hotkey is pressed, **Then** the dual cast
   fires instantly, as in scenario 1, and the slot stays active as Press mode does today.
3. **Given** the same setup, **When** the dual cast fires, **Then** it is one dual cast (the dual-cast projectile and
   effect), never two single casts and never a cast from one hand only.
4. **Given** the same setup, **When** the dual cast fires, **Then** the total magicka spent equals the cost of the
   same dual cast with Skip Channeling OFF, within 1 point.
5. **Given** the same setup with weapons drawn or sheathed before the press, **When** the hotkey is pressed, **Then**
   the result is the same as scenario 1.

---

### User Story 2 - Dual-cast bound weapons skip their charge too (Priority: P2)

A player with Skip Channeling ON and the Conjuration dual-cast perk puts the same bound weapon spell (for example Bound
Sword) in both hands of an automatic slot. The charging animation is skipped, the weapon is summoned once with its
normal appearing visual, and no restart loop occurs.

**Why this priority**: spec 002 brought bound weapons into the patch. Dual-cast bound weapons must follow the same
rule as single-hand bound weapons, but they are used less often than dual-cast damage spells.

**Independent Test**: as in User Story 1 with Bound Sword and the Conjuration dual-cast perk.

**Acceptance Scenarios**:

1. **Given** Skip Channeling ON, the Conjuration dual-cast perk, and the same bound weapon spell in both hands in
   Automatic mode, **When** the hotkey is pressed, **Then** the charging animation is skipped, the weapon is summoned
   once, and the session ends with no repeated cast attempts.
2. **Given** the same setup, **When** the weapon is summoned, **Then** the weapon-appearing visual plays as it does
   with the patch OFF.

---

### User Story 3 - Nothing else changes (Priority: P2)

A player who uses Skip Channeling with single-hand slots, or with two different spells in one slot, or who keeps the
patch OFF, sees no change in behavior.

**Why this priority**: the fix touches the dual-cast cast flow, which the constitution treats as non-negotiable
(Principle IV), and must not regress the cases that work today (Principle V).

**Independent Test**: repeat the single-hand, mixed-slot and patch-OFF cases from spec 002's quickstart and compare
them with the current release.

**Acceptance Scenarios**:

1. **Given** Skip Channeling ON and a single-hand Cast spell slot in Automatic mode, **When** the hotkey is pressed,
   **Then** the spell fires instantly, as today.
2. **Given** Skip Channeling ON and a slot with two different spells, **When** the hotkey is pressed, **Then** each
   hand behaves according to its own spell, as today.
3. **Given** Skip Channeling OFF and a dual-cast slot in any mode, **When** the hotkey is pressed, **Then** the dual
   cast charges and fires exactly as in the current release.
4. **Given** Skip Channeling ON and a dual-cast slot with a Concentration spell, **When** the hotkey is pressed,
   **Then** the behavior is the same as today (Concentration spells are never skipped).
5. **Given** Skip Channeling ON and a dual-cast slot in Hold mode with auto-attack, **When** the hotkey is held,
   **Then** the behavior is the same as today (the patch does not act on Hold mode).

---

### Edge Cases

- **Same spell in both hands without the dual-cast perk**: the plugin does not treat the slot as a dual cast. The
  behavior must stay as it is today.
- **Both hands do start charging** (if some game state or another mod makes both casters charge in a dual cast):
  the skip must still be applied once, to both hands together, never to one hand alone.
- **Not enough magicka for the dual cast**: the attempt must fail cleanly and end the session, with no loop, as for a
  single-hand cast after spec 002.
- **The dual cast is interrupted after the skip** (stagger, block, bash, menu open): the existing failure path for a
  skipped charge applies. Both hands end, with no retry and no extra magicka cost.
- **Spell cooldowns ON** (spec 012): the cooldown still starts once for the dual cast, and the hand rule for Press
  mode still waits for the fire and the magicka charge, as it does for a single-hand skipped charge.
- **Skip Equip Animation OFF with weapons drawn**: the draw animation pause from spec 007 still applies before the
  cast starts. The skip happens once the cast is charging.
- **A dual cast whose charge restarts** (a spurious interruption before the charge settles): the skip applies to the
  attempt that reaches the charging state, once per attempt.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: With Skip Channeling ON, a slot the plugin treats as a dual cast (Automatic mode, or Press mode with
  auto-attack) MUST skip the charging time of a Cast or Bound spell, so the dual cast fires as soon as the charge
  starts, as a single-hand cast does under the patch.
- **FR-002**: The skip MUST apply whether the game charges the dual cast through one hand's caster or through both.
  The decision MUST NOT require both hands to reach the charging state.
- **FR-003**: The result MUST be one dual cast. The patch MUST NOT make the game leave dual-cast mode, fire two single
  casts, or fire from one hand before the other (Constitution Principle IV).
- **FR-004**: The magicka spent per dual cast with the patch ON MUST equal the cost of the same dual cast with the
  patch OFF, within 1 point. The unpaid part of a skipped charge MUST be charged only after the spell fires, never
  during the charge (spec 002, R2).
- **FR-005**: An interruption after a dual-cast skip MUST end both hands with no retry and no extra magicka cost, as
  the existing single-hand rule does.
- **FR-006**: The skip MUST be applied at most once per cast attempt for the dual cast as a whole.
- **FR-007**: With Skip Channeling OFF, dual-cast behavior in every activation mode MUST remain identical to the
  current release (Constitution Principle V).
- **FR-008**: Single-hand slots, slots with two different spells, Concentration spells, and Hold mode MUST behave
  exactly as they do today, with the patch ON or OFF.
- **FR-009**: The DEBUG log MUST show, for each dual-cast attempt with the patch ON, whether the skip was applied, and
  if not, why (Constitution Principle VI).
- **FR-010**: The spec's `quickstart.md` MUST include the dual-cast cases of this spec: dual Cast spell in Automatic
  and in Press with auto-attack, dual bound weapon, the magicka parity check, a dual cast interrupted after the skip,
  the patch OFF baseline, and the Constitution IV regression cases (both hands go DOWN together, a restart releases
  and presses both hands, the spell fires as one dual cast).
- **FR-011**: The documentation of the patch (`.claude/CLAUDE.md`, Skip Channeling and dual-cast sections) MUST
  describe how the dual-cast skip works after the fix, and correct the statement that both hands must be eligible in
  the same frame.

### Key Entities

- **Dual-cast slot session**: a slot activation with the same spell in both hands that the plugin casts as one dual
  cast (requires the school's dual-cast perk and auto-attack on both hands).
- **Skip Channeling setting**: the existing global patch flag (default OFF) in the Patches tab and the INI. No new
  option is introduced.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: With Skip Channeling ON and the dual-cast perk, 20 out of 20 activations of a dual-cast Fireball slot
  (10 in Automatic, 10 in Press with auto-attack) fire the dual cast at most 0.3 seconds after the casting gesture
  starts. That is the same range as a single-hand Fireball slot under the patch (about 0.22 s in the 2026-12-07 log),
  against about 0.72 s for the dual cast today. The time before the gesture starts (equipping, drawing) depends on
  the game, not on the patch, and is not counted.
- **SC-002**: In 100% of those activations the charging animation is not held: at most the first frames of the cast
  start are visible before the spell fires.
- **SC-003**: In 100% of those activations exactly one dual cast fires, and zero sessions end through the 30-second
  safety timeout or the cast retry bound.
- **SC-004**: For a dual-cast Fireball and a dual-cast Bound Sword, the magicka spent per cast with the patch ON is
  within 1 point of the magicka spent with the patch OFF.
- **SC-005**: With the patch OFF, dual-cast activations give the same timing and results as the current release.
- **SC-006**: With the patch ON, the DEBUG log of every dual-cast activation whose charge is skipped or completes
  contains one line saying the skip was applied, or one line giving the reason it was not. An attempt interrupted
  before its charge completes, with no skip, writes neither line.

## Assumptions

- The log of 2026-12-07 is representative: with the dual-cast perk, the game charges a dual cast through the
  left-hand caster, and the right-hand caster stays idle. The plugin always presses the left hand first, so the order
  cannot be reversed in a test. The fix does not assume which caster charges: gate G1 records it, for a damage spell
  and for a bound weapon.
- The scope of the patch does not change: Cast and Bound spells with a charge time, in Automatic mode or Press mode
  with auto-attack. Concentration spells and Hold mode stay out of scope.
- "Dual cast" means what the plugin already detects as one (same spell, auto-attack on both hands, dual-cast perk).
  A slot with the same spell in both hands that the plugin does not treat as a dual cast is out of scope.
- The first frames of the cast start can still be visible, as for single-hand casts under the patch (spec 002,
  SC-006).
- The magicka a dual cast costs with the patch OFF (the game's dual-cast cost) is the reference for parity.
- No new configuration option is introduced.
