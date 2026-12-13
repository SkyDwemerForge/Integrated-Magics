# Contract: diagnostic trace (debug build)

Debug build only (`MAGIC_DEBUG_LOGGING`), in `IntegratedMagic.log` (`Documents\My Games\Skyrim Special Edition\SKSE`).
The release build compiles none of it (spec FR-006). Exact wording may vary; the fields in `<>` are required, because
the [quickstart](../quickstart.md) reads them.

Common fields: `f=<frame>` (the plugin's frame clock, one per input poll); `cmd=<id>` when a command is linked;
`poll=<0|1>` (1 = recorded on the thread running this frame's poll) and `tid=<thread id>` on observation lines.

## Delivery

```text
[Trace] f=<n> cmd=<id> deliver hand=<L|R> phase=<Press|Hold|Release> origin=<Start|Retry|Hold|Restart|Stop|Exit|Takeover> result=<delivered|not-delivered> reason=<handler-unavailable|handler-disabled|fighting-disabled|menu|paused|cannot-process|->
[Trace] f=<n> cmd=<id> owed hand=<L|R> reason=<reason>
[Trace] f=<n> cmd=<id> owed-release delivered hand=<L|R> after=<frames>
[Trace] f=<n> input event created for=<L|R|shout>
```

`input event created` is written once per reusable event (research R3), so a game session has at most three.

Held repeats: only the first and the last of a run (`phase=Hold first`, `phase=Hold last n=<frames>`), plus any held
repeat that ran an action or was not delivered.

## Action

```text
[Trace] f=<n> cmd=<id|-> action <RightAttack|LeftAttack|RightRelease|LeftRelease|DualAttack|...|0xFORMID> -> <accepted|refused> anim=<event|-> link=<in-scope|linked-late|unlinked> src=<mod|real|other> poll=<0|1> tid=<n>
[Trace] f=<n> cmd=<id> action none
[Trace] f=<n> cmd=<id> linked <action> -> <accepted|refused> late phase=<Press|Hold|Release>
```

A press's action normally runs after the delivery, in the player's update (research R5): it is traced as `unlinked` when
observed, then linked by the `linked ... late` line at the next drain.

`action none` is written at the end of the frame after the delivery when no action was linked to a press or a release.

## Graph, clips, annotations, casters

```text
[Trace] f=<n> notify '<event>' -> <1|0> src=<mod(<id>)|real|external> poll=<0|1> tid=<n>
[Trace] f=<n> clip <activate|deactivate> '<animationName>' poll=<0|1> tid=<n>
[Trace] f=<n> anno '<tag>' dup=<0|1> tid=<n>
[Trace] f=<n> caster hand=<L|R> <state> -> <state> spell=<id|0>
[Trace] f=<n> queue dropped=<n>
```

Caster lines are written on a change only, while observations are accepted (research R13).

## Start control (User Story 3)

```text
[Trace] f=<n> start hand=<L|R> <Pressed|Blocked|Paused> -> <Pressed|Blocked|Paused|Casting> why=<accepted|refused|none|interrupt|not-delivered:<reason>|confirm:<caster|startcast>>
[Trace] f=<n> start retry hand=<L|R> signal=<clip-end|anno|notify|weapon-state|caster|equip-end|game-hold-end|interrupt|menu-closed> dual=<0|1>
[Trace] f=<n> start safety-limit hand=<L|R> limit=<quiet|total> quiet=<s> total=<s> last=<signal|-> caster=<state> ws=<n>
[Trace] f=<n> start not-delivered hand=<L|R> reason=<reason> -> ForceExit
```

## Lines that stay

`[FLOW]`, `[State]`, `[SpellSystem]`, `[Action]`, `[Cooldown]` lines of earlier specs stay. Removed with User Story 3:
`StartRequested for <s>s → UP (DOWN next frame)`, `NotifyAttackEnabled: ... → UP (DOWN next frame)`, the
`EquipAnimGrace:` lines (replaced by `start retry ... signal=equip-end`) and `cast did not start in <s>s -> ForceExit`
(replaced by `start safety-limit`). With User Story 2, `[Action] synthetic attack dropped: ...` is replaced by the
`deliver ... result=not-delivered reason=<reason>` line.
