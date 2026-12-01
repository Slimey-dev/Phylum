# Server and client sync

Why the server and the Darkspore client disagree about where creatures are and what heroes are
doing, and how to fix it. Found 2026-11-27 by reading Phylum, decompiling Darkspore.exe 5.3.0.103,
replaying `script-live.txt` traces, and comparing with darkspin's research (MIT). Client addresses
are virtual addresses in Darkspore.exe. "Inferred" marks a conclusion that was not checked directly.

## How the client moves creatures

- Every creature except the player's own hero is walked by the client's NavPower mover
  (tick 0x9ea1a0 -> 0x9e8700 -> Mover::GotoPos 0xa5b0e0) toward the **partial goal**
  (locomotion +0x154), along the client's own navmesh path. The object's position is copied
  from the mover every frame, so ObjectUpdate positions are overwritten on the next frame.
- Walk speed is (InCombat ? attribute 12 : attribute 11) * (1 + attribute 48) (0x9e49d0),
  the same formula as the server's GetModifiedMovementSpeed.
- ObjectPlayerMove 0x91 (0x5393d0) replaces the whole command (flags, goal, facing, stop
  distances, target) and resets the re-path timer. It is dropped for the local hero unless busy.
- LocomotionDataUnreliableUpdate 0x95 (0x539810) only moves the goal and partial goal.
- ObjectTeleport 0x90 (0x5392f0) resets locomotion and warps the transform: a hard snap.
- Flag 0x20 in a 0x91 stops the mover where it is (0x9f8de0), with no snap. Any other command
  (a walk, a turn) walks the creature on to the partial goal every frame, whatever the flags, so a
  turn must come with a partial goal where the creature stands.
- Facing (0x9e6400): with 0x040 or 0x100 and a target id, the creature faces that object; with
  0x040 alone, the target position (+0x1ac); with 0x004, the facing vector (+0x178); otherwise its
  walk direction. A turn toward a point is therefore 0x91 flags 0x042 with the point as target position.
- The remote stop distance is max(desired - |+0x160 - +0x154|, 0), and +0x160 (written only by a
  0x94 field 5) is never sent, so a remote creature walks right onto its partial goal.
- The retail server computed the partial goal from its own mover (0x9e9770): from the mover's
  position along the next two corners of its path (0x9fa610), the point 0.75 * speed along the first
  leg longer than that, measured from the leg's own start; the second corner when both legs are
  shorter. So it never cuts a corner and can be up to one leg plus 0.75 s ahead. It re-planned a goal
  every 0.2-0.3 s (+0x1a4 = rand * 0.1 + 0.2) and a walk after an object every frame. Remote clients
  walked to that point.

## What Phylum does wrong

Ordered by how much of the visible desync each one causes. Items 1-6 are fixed (see "NPC movement
now" below; item 3 was fixed first), and so are the hero items 8-15 (see "Hero actions now"; 12 and 13
first). Item 7 is still open.

1. **Pursue spins its goal around the target.** AI::Pursue measures the direction from the
   agent's server position, which MoveObject has already set to the previous goal. It then turns
   that direction by (id%4 - 1.5) rad again on every 250 ms think while the hero moves. Ranged mobs
   hop about 21 units every 250 ms, melee about 4 units (`object.cpp` Pursue). Nearly half of all
   goal hops in the traces are about ±86°.
2. **NPCs are put on their goal at once.** MoveObject's non-hero branch calls StartWalk (an
   untracked timer) and then SetPosition(goal). Casts, range checks, hero facing and hits all use
   a spot the client mob has not reached. The server is more than 3 units off in about 45% of
   moving time (p90 15 units, max 33).
3. **Every stop is a teleport.** MoveObject treats goal flag 0x20 as a teleport. Death (since the
   corpse change), behavior exits, Lua Stop and ClearExternalVelocity all send ObjectTeleport to
   the server's guess, so creatures snap. All 15 deaths in the 18:15 build snapped.
4. **A complete 0x91 on every goal.** Up to 4 times a second per mob. darkspin measured the client
   mover stalling under this and falling 28 units behind.
5. **NPC turns never reach the client.** The per-tick flush sends a reflection of mDataBits, which
   never holds goal, partial goal or facing. Mobs shoot while facing their walk direction.
6. **No navmesh.** Walks were straight lines, IsPositionReachable was always true and
   GetClosestPosition returned its input. Some client paths are 2-8 times longer than the
   server's straight line, and wander goals landed up to 20 m off the mesh. (Fixed: walks follow
   the level's mesh, see the Navmesh entry under "NPC movement now".)
7. **External velocity is not simulated.** The client slides knocked-back mobs, the server does
   not move them, and the end of the push teleports them back.

Hero actions:

8. **Animation step disagreement.** The client predicts a basic attack's swing variant from the
   userData of the server's last reply. Phylum echoes the client's value, so the client always
   predicts step 0 while the server cycles 0..n. 2 of 3 Sentinel and 4 of 5 Rogue swings change
   variant mid-swing.
9. **SetAnimationState gate is 0.** The client skips a server animation for its own hero only
   when the gate equals its action sync byte (1..255). Phylum sends 0, so every cast animation
   restarts. The scale is always 1.0, ignoring AttackSpeedScale (the native server sends the rate
   1 + AttackSpeedScale for a basic, 0xa66a50).
10. **No busy window.** The type-1 reply sets commit = start (timeImmobilized 0), so the client
    accepts move clicks mid-windup while the server keeps swinging. The FaceCast pose then arrives
    on the next tick and turns the hero back.
11. **Early held requests.** Melee basics pay cooldown at the hit, but the reply says the cooldown
    ends at accept + cooldown. The client asks early, the server holds the request unanswered,
    and the client blocks movement input meanwhile.
12. **Movement echoed to its own client.** Each player Movement goes back to the owner as 0x91,
    which re-installs old goals while the hero is busy.
13. **inputSyncStamp never checked.** Phylum bumps it on teleports but accepts every command
    position, so stale positions pull the hero back after a blink or teleporter.
14. **Cancel (type 10) kills a running swing.** darkspin reads type 10 as releasing a held input,
    and the client code agrees (0x4dfb20, below).
15. Small: reply field +8 is hardcoded to 1 instead of the ability index. Cast and animation
    timestamps use the 50 ms game clock.

## Hero actions now

Since 2026-11-28 (`game/heroaction.*`, `Server::AnswerAbilityRequest` and `AcceptRequest` in
`raknet/server.cpp`, the cast glue in `game/scriptapi.cpp`). Measured so far only by the self-checks
and tests; the next play test is to be read from the ACTION lines (below).

How the client asks (0x4dfbe0 -> 0x4df800): a request gets a new sync byte (0x1119510, 1..255) and
is sent once (0x4df4d0). 0x4df1f0 sends it early while the hero is busy or the ability cools down, a
basic within 250 ms of the end, anything else within 1 s, and predicts it only once it is free
(0x4df740 -> 0x4d5a90): it plays nAbility.GetWarmupData_New at the step in 0x1438b1c, at the time
scale 1 / (1 + AttackSpeedScale) for a basic, and keeps the request pending (+4) until the reply,
deferring moves meanwhile. A reply of type 1 for a request it has not predicted yet only takes it
(0x4dee10); it then shows the server's animation. The hero's own abilities share one queued request
(0x1438a4c); a squad ability has its own (0x1438ac0), which is sent at once, busy or not, and
played only once the hero is free (0x4df380). A channelled ability (the definition's `channelled`,
+0x154, field table 0xf895d0) frees the hero sooner than its commit: 0x4de940 reports no busy time
left 400 ms after its start, so requests go out then without being predicted, and from the start plus
its `minimumChannelTimeMs` (+0x158, default 1500; no hero channel sets it) 0x4dec20 skips the busy
test altogether, so a basic is predicted and a move taken at once.

- **Step.** The server plays the step in the command's userData (what the client predicts with) and
  replies the next one in +0x34, as native 0x9de510 picks them: a basic or a Random sequence steps
  (Sequence wraps at the count, Random picks one); anything else replies -1, which leaves the client's
  step alone (0x4dee10). A step past the count plays the first entry (inferred; after a swap to a
  hero with fewer swings). The step reaches the script as the cast's sequenceIndex
  (`nAbility.BeginCast`'s request), and +0x30 carries it as the native reply does (the client does
  not read +0x30).
- **Animation.** nAbility.PlayAnimationSequence sends the step's animation with gate = the request's
  sync byte, so the hero's own client keeps the one it predicted (0x53a1f0 skips it when the gate is
  its action's sync, the state is the predicted one and not 0), and a basic's animations play at the
  rate 1 + AttackSpeedScale (at least 0.1), the native value (0xa66a50, and 0xa01670 for
  nGameObject.SetAnimationState inside an ability, whose gate stays 0). The client's handler plays
  that rate with mode 0, its own prediction 1 / it with mode 1 (0x4f3f20): the same speed. Inside an
  ability, SetAnimationState takes the attack speed of the cast's agent (0xa01670: the instance's
  +0x34), whatever object it animates, and only on the cast's own thread (the instance's thread type
  +0xdc is 1); a thread the cast started (nThread.Create, type 2) plays at 1. Timestamps are the real
  clock.
- **Busy window.** The type-1 reply's commit (+0x18) is the start plus the step's release (scaled for a
  basic), as native 0x9e0ae0 sends it (GetTimeToRelease 0x9de410; `AbilityApi.StepTiming` follows
  global.lua's GetTimeToReleaseLua and the ability's own GetTimeToRelease). The server's window ends
  when the client counts the hero free (`HeroAction::FreeAt`): at the commit, or for a channel at the
  start plus its minimumChannelTimeMs if that is sooner (Missile Tempest: commit +4500, free +1500). It
  used to hold basics to a channel's commit, so the swing the client predicted at +1.5 s was answered
  only when the channel ended or cut by the 3 s expiry's type 2. The channel itself plays on, as it
  does unless its script ends on StartedNewAction (which a new cast of the hero raises, 0x9e1540); what
  native did with it then is not known. The cooldown end (+0x20) is when the server takes the ability
  again: the start plus the cooldown for one paid at its start, the
  start plus the hit plus the cooldown for a manual one (melee basics pay at the hit). The native
  server sent the start for a manual one and the cooldown when it was paid; the CooldownUpdate at the
  hit still goes out and replaces this one. A request's cast of a manual ability that ends without
  paying (a stun or a swap cancels it before the hit; a script error; a Targeted melee ability whose
  target is no longer hostile at the hit returns first, template_ability_melee, though most melee
  basics set no interfaceType) sends a CooldownUpdate with what the server really has, none (the
  start with no length: 0x4d6320 sets the entry's end to it); the client used to keep the announced
  cooldown and refuse basics while more than 250 ms of it was left (`Instance::EndUnpaidRequest`,
  traced `ACTION unpaid`). Field +8 is the ability index (above 0 it sets a byte at
  [0x11bec40 + 0x3a + index], inferred to be a per-slot use flag). The global cooldown (+0x28) stays
  the start. All of it is real-clock.
- **Release.** When a request's cast lets go of the hero the server sends type 4 with its sync
  (0x4d64d0 case 4 ends the client's action if the sync matches): at the cast's end, whatever ended it
  (`Lua::ReturnThreadToPool`, as native 0x9e09d0 -> 0x9bdae0), or at nAbility.ReleaseAgent for an
  ability that requiresAgent (0xa65360; the definition's +0x5a is requiresAgent, field table
  0xf895d0), once. Every ActionCommandResponse goes reliable and ordered (`ActionResponseReliability`
  in server.cpp; the level's one-shot state goes the same way, `RakNet::StateReliability` in server.h,
  on the same channel; the rest is still unreliable, receipts unread): Quantum Blink commits 1000 s
  on and lets go only by its type 4, so one lost type 4 refused every move and request for that long.
  Ordered, so that a type 4 cannot overtake the type 1 whose action it ends. Darkspin sends everything
  that way.
- **Held requests.** Any request that comes while the hero's last accepted request is inside its busy
  window waits (`PendingBasicAttack`, up to 3 s), a basic also during its cooldown or unpaid swing, so
  the server answers it when the client predicts it, not before: answered sooner, it started a cast
  the client had not predicted, whose reply became the client's action at once and cut the swing still
  playing while that swing's hit landed (a Rogue's last swing lets go at 0.8 s, its cooldown is over at
  0.6; an active pressed mid-swing). The hero's own abilities share one slot, as the client's queue
  does, and a squad ability has its own; the hero's is answered first, as the client plays its queued
  request before its squad ability (0x4df800). The reply's real cooldown end stops the early requests
  that were held for the length of the hit (Sentinel 0.2 s) with movement input blocked.
- **Pose.** FaceCast's turn (0x91 0x42 pose, LocomotionDataUpdate) goes out right after the reply,
  before the script's animation, not on the next update up to 50 ms later.
- **Type 10.** The client sends it (sync 0) from 0x4dfb20, which its input code calls when a held
  or repeating basic ends: the button let go (0x44d2e0), a press that starts something else (0x44d3a0),
  a switch to moving (0x44d740, 0x44d470). It sets no new request, and the client's own handling of
  it changes nothing (0x4e5b90 has no case 10), so its swing plays on. The server forgets the chase
  for a cast and no longer ends the running cast. A held request the server could answer now is
  answered (type 1): the client, whose clock runs behind, may have predicted it, and a type 2 would cut
  that swing (case 2 resets its animation). One that still waits is answered type 2: the client cannot
  have predicted it, and the type 10 took its place in the client's queue.
- **Touches and pickups.** The client predicts a touch (type 11) and a crystal pickup (type 9) as it
  does an ability request (0x4e5b90 cases 0xb and 9 -> 0x4d5a90, with the object's interactable ability
  through 0x9d8a40, or PickUpCrystal) and counts its hero busy while the request is pending (0x4de940
  reports 100000 ms while 0x4d5250 has it), until an answer or the 3 s deadline, whose reset also cuts
  the animation. Nothing answered them, so every touch or pickup deferred moves and requests for 3 s.
  `Server::AnswerInteraction` now answers each: an interactable whose ability the server casts (an
  obelisk's) is accepted with that ability (`AcceptRequest`, so the busy window is the ability's
  timetorelease) and the cast is told the request, so its ReleaseAgent or its end sends the type 4; the
  server's own pickup is accepted with the ability the client predicted and let go at once (Darkspin's
  Accept then ReleaseResponse), so the pickup animation plays on; with nothing the client could have
  predicted, type 2. The reply's ability must be one the client has (0x9dac00 is not null-checked), and
  its index is 0 (the command's union holds the target where a request has its index). The cast runs at
  once whatever the distance; out of reach the client pursues by itself (0x4e54d0 answers 3 for
  shouldPursue), and the type 1 ends that pursuit (case 1 clears +0x34): PLAN stage 2a.
- **A hero out of the world.** A request (7, 8, 9, 11), fresh or held, for a hero that is not the
  player's deployed one or is InSquadReserve is answered type 2 and not cast. A swap parks the outgoing
  hero and RETURN TO SHIP or the exit's circle undeploy one (`UndeployHero`) while the client can still
  send for it: a request built before the client handled PlayerCharacterDeploy, a held basic that came
  due after the beam-out. Answered, the deployed hero's ability ran on the hidden one and could still hit.
- **Stale stamps.** A teleport raises the hero's inputSyncStamp (0xa09b39) and the client stamps every
  command with hero+0x58 (0x4ded90), which only field 2 of an ObjectUpdate sets (ObjectTeleport's
  0x5392f0 does not, nor do 0xa14d70, 0x9d9690, 0x4dfad0 and 0x507550 under it). That update went once and unreliably, so one lost left every later command stale:
  refused, and the hero's server position stayed where the teleport put it. A stale command now has the
  stamp sent again with the next update (traced STALE as before).

Measuring. The Lua trace has `ACTION command type=T object=N sync=S bytes=b1,b2 stamp=...` for every
command (abilities add index, rank, userData and target; moves and type 10 the goal and flags; type
10 the held request's sync), and one line for every answer: `ACTION reply=1 ... step= userData=
commit=+ms free=+ms cooldown=+ms basic= manual= hit= release= speed=` (free: when the client counts
the hero free, sooner than the commit for a channel), `ACTION held ... index= cause=busy|cooldown`,
`ACTION reply=2 ... cause=` (refused, no ability, held dropped), `ACTION reply=8` (pursue),
`ACTION reply=4 ... cause=end|ReleaseAgent early=Nms|no` (early: before the commit it announced) and
`ACTION unpaid object= ability= cooldown=+ms` (a manual request's cast ended unpaid; the cooldown sent).
ANIM lines carry `gate=`. An NPC's ANIM line also names its noun (`ANIM object=N noun=ZelemBasicHybrid.Noun
state=S ...`). It is written when the NPC's state changes, and for every overlay; the sends of the
same state in between are counted on its next line (`repeats=K`). The state is `utils::hash_id` of the
animation's name: gen_aggro_sp_beam_in is `state=3983746628` (`AnimationTrace`, self-check
`npc-animation-is-traced`). A hero's lines are as before, one per send.
Self-checks, on the Sentinel's basic (three swings, hit 0.2/0.2/0.3, release 0.5/0.5/0.9, cooldown 0.5
at the hit), driven as the client sends them (`Instance::DriveActionCommand`):
`hero-request-step-gate-commit` (a request with step 1 is answered with step 1 and userData 2, commit
+500, cooldown +700, index 0; the animation is step 1's with gate = its sync at rate 1; the pose goes
between the reply and the animation; the release comes at about 500 ms),
`hero-held-request-waits-for-ready` (the next request at once is held and answered 650-900 ms later,
with step 2, userData 0, commit +900, cooldown +800), `hero-attack-speed-scales-reply`
(AttackSpeedScale 0.5: commit +333, cooldown +466, rate 1.5) and `hero-cancel-keeps-swing` (type 10
drops the held request that still waits, type 2, and the swing goes on to its release). After them,
on test abilities: `hero-channel-frees-at-minimum` (a channel committing at +1000 with a 300 ms
minimum: a basic sent at once is held and answered 280-450 ms in, while the channel plays on to its
end), `hero-active-waits-for-swing` and `hero-squad-waits-for-action` (an active 50 ms into a swing
is held and answered as the swing lets go; a squad ability during the active likewise),
`hero-unpaid-swing-clears-cooldown` (a Sentinel swing cancelled 100 ms in, before its hit, as a stun
or a swap ends one: the reply said +700, a CooldownUpdate of length 0 follows the type 4 and the next
swing is ready),
`hero-cancel-answers-ready-request` (a type 10 for a held request the server could already answer is
answered with type 1, not dropped) and `hero-basic-animates-at-agent-speed` (a basic's SetAnimationState
on its target plays at the hero's 1.5, one from a thread the cast started at 1),
`hero-request-refused-out-of-world` (a held basic of a hero UndeployHero takes out is answered type 2,
not type 1, and a fresh one is refused at once), `interact-answers-the-request` (a health obelisk's
touch: type 1 with its ability and commit +600, type 4 from ReleaseAgent 1.3-1.7 s on; a crystal
pickup: type 1 with PickUpCrystal and its type 4 at once; a touch of nothing: type 2) and
`stale-command-resends-stamp` (after a teleport whose update is taken as lost, a command with the old
stamp leaves the hero where it was put and has the next ObjectUpdate carry field 2 again; a current one
does not). Unit tests:
tests/heroaction_test.cpp (step choice, reply times, a channel's FreeAt, the reply's and
SetAnimationState's byte layout).

Known gaps: an active sent early during its own cooldown is still refused (the click is lost; native
0x9e0660 answers 2 for a cooldown with 1 s or less left, read here as a hold, INFERRED); the step is
never reset after idle (native resets agent+0x9c somewhere not found, and reply type 0x10 sets the
client's step to 0); a request sent before the previous reply arrived carries the old step while the
client predicts with the new one (high latency only); the global cooldown is not sent. A held request
is answered as it becomes ready on the server, and its reply reaches the client about when the client
predicts it (both one delay after the server's time): when the reply wins, 0x4dee10 takes the request
unpredicted, and 0x53a1f0 may then skip its animation if the step's state equals the last predicted
one (+0x30, stale then) while the previous clip still plays, so a held chain could lose every n-th
swing's animation; native likely had the same race (INFERRED: it too answered on its own tick once
the agent was free). Whether it happens is for the play test; answering a
frame or two after ready would make the prediction win. A type 10 in the up to 50 ms where a held
basic's cooldown is over by the real clock but not yet by the game clock still drops one the client
may have predicted (LAN only). A cast whose thread never ends keeps the client busy until its commit
(Quantum Blink: 1000 s), as native would. Not yet measured in a play test.

## NPC movement now

Since 2026-11-27 (after the 21:50 play test). Measured so far only by the self-checks; the next play
test is to be measured with `scripts/npc_sync.py` (below).

- **Pursuit** (`game/pursuit.*`, AI::Pursue). A mob walks as the client's MoveToRange does
  (Behavior_MoveToRange.lua, nThread.MoveTowardObject 0xa08fd0 -> 0xa149c0): straight at the target,
  stopping both footprints plus the range from its centre, on the line from where the server walked
  it. The shipped script's GetAdjustedRange returns the range unchanged; the range - 1 past 10, else
  0.8 * range formula is GetAdjustedRange2, which nothing calls (Darkspin's notes have the formula
  as GetAdjustedRange). The arrival test 0xa15170 measures the centres in 3D, so the goal is that far
  counting the height between the two (a mob on the mesh stands about 0.4 above a hero's ground),
  0.01 inside so rounding never leaves it out of reach. A hero's summon takes a slot around the target, turned (id % 4 - 1.5) rad from the side it came in
  on, so two pets do not stand in each other; the bearing is chosen once per target and kept. The
  goal is sent again at most every 250 ms: while the walk goes on, when the target moved 0.75 units
  or the distance changed (another gambit's range); once the agent stands, also when the target moved
  at all or the agent is not at the goal (a knockback, slide, push, stop or teleport, a walk the mesh
  ended short). A goal its last walk got nowhere toward (the mesh cannot take it closer) is asked once
  more, then held until it moves 0.75 units, so an unreachable goal is no stream of 0x91s. The goal no
  longer spins: it moves as far as the target does. Immobilized or in the air, the agent pursues
  nothing: MoveToRange's update returns while Immobilized is not 0, and the client walks nothing
  before a jump ends; it goes again from where it stands afterwards.
- **Reach.** GambitRunner's reach reads both walked positions, so a pursuing agent casts on its way
  as soon as it is in range, where its client has it. The waits for "the client still walks" are gone.
- **Server walks** (`Locomotion::StartTrackedWalk`, WalkTimer). Every NPC walk (IsNpcWalker: not a
  hero, not a projectile, pathfinding) is followed on the server instead of putting the NPC on its
  goal. Each update moves it on by the real time since the last (utils::get_milliseconds), at the
  speed read again each time (GetWalkSpeed, the client's formula; the old pet fallback to the bare
  attribute is gone, it walked fully slowed creatures). Walks stop short by their stop distance, where
  the retail mover stopped (a follow's partial goal stops short already). The walker faces its way
  unless its move faces something. Something with no speed attribute at all (the VerdanthBasicRanged
  plant) stays where it is, as on its client, and GambitRunner does not walk it up to a target; it
  used to be put on the walk's end, beside its target. One held at speed 0 waits, as its client does,
  and so does one that is Immobilized (attribute 15: stuns, roots, cages, sleep, a pet's spawn cast):
  the client freezes its mover then and only turns it (0x9ea1a0: 0x9e4a90, 0x9f8f70 ->
  Mover::FreezeTranslation 0xa5d540), but for a jump; its lookahead falls back onto it. A jump or a
  push ends the walk. No walk moves while a jump flies (the client plays it and walks only after,
  0x9e9a30): one asked for in the air is planned from the landing point and starts at the landing.
  A redirect, turn, stop or jump from a Lua thread first moves the walk on to now
  (`Locomotion::CatchUpWalk`): Lua runs between the 50 ms updates, and each one lost up to 50 ms of
  walk. nLocomotion.MoveToPointWithinRange waits as the client's does (0xa09fd0 yields; its
  continuation 0xa08740 lets go once the object is gone, its mover arrived (+0x1a8: the walk is over,
  cut short too) or its centre is within the footprint plus the range of the point in 3D). It used to
  return at once and leave its wait on the finished thread, which, pooled and still queued, ran its
  script again from the start once the wait came true, or held the next script on that thread.
  WalkTimer holds the walk as a path of corners: GetPosition (where it is now) and GetPointAhead
  (the lookahead) read it, and the walker faces its next corner.
- **InCombat.** A mob is in combat while its brain has a best target and HasAggroed (mbInCombat,
  docs/ai.md); the blackboard goes out (0x99) before the think's walks, so both sides walk it at
  CombatSpeed (attribute 12) then and NonCombatSpeed (11) otherwise. Summons never set it, so both
  sides use NonCombatSpeed for them. Mob creates carry 11 and 12 (the AttributeDataUpdate after the
  create sends every attribute set; 48 goes when a slow or haste sets it).
- **Send policy** (`game/walksends.*`). A walk gets one 0x91 when it starts (none under way) or its
  kind changes (flags, target, stop distance), followed at once by a 0x95. After that only 0x95, each
  update (UpdateWalkers), with the point 0.75 s * speed ahead of the server's walked position along
  the walk, clamped to its end, sent when it moved 0.75 units (or a slow walker closes on the last
  one, or it is the end) and at most every 250 ms; once the walk ended, where the walker stands.
  Walking NPCs get no ObjectUpdate positions (their walk and their stops set the position without the
  data bit). Stops are as before: 0x91 0x020 at the walked position, 0x90 only for real relocations
  (a walker's TeleportAndFace turns it first, as the 0x90 carries the orientation). A jump (ObjectJump)
  is recorded as a 0x004 command, so no partial goal of the walk it cut goes out (one did: the cut
  walk's end). ObjectJump leaves the client's command as it was, and after the landing its mover walks
  to its partial goal again, so the landing spot goes as a 0x95 then (the retail server streamed its
  stopped mover's position, 0x9f97a0 -> 0x9f95c0), unless a walk asked for in the air has its own.
- **Turns.** The AI's turn before a cast, CombatIdle's nLocomotion.TurnToFace, Lua
  TurnToFaceTargetObject (template_ability_projectile's turn, which used to be lost) and
  MoveToPointWhileFacingTarget go to every client at once as 0x91 (0x042 with a normalized facing
  and the point, or 0x102 with the target id), ahead of the cast's own packets, and with a 0x95 at
  the NPC's position when the clients' partial goal was elsewhere. A turn ends the walk where the
  server has the NPC. A turn the update finds by itself (the AI_MOBS-off facing, which also no longer
  turns a walking NPC) waits for 0.1 rad and 250 ms since the last command. TurnToFace and
  MoveToPointWhileFacingTarget refuse a point that is not a number (`BAD POSITION`), as the other
  movement bindings do: the client faces +0x1ac every frame (0x9e6400 -> 0x9f9340).
- **Strafes.** Behavior_Strafe, SmallStrafe, StrafeOrIdle, ability_strafe and three more scripts call
  nLocomotion.MoveToPointWhileFacingTarget(id, x, y, z, target) with three numbers. Until 2026-11-29
  the name was missing from the list that turns a script's x, y, z into the engine's vec3, so every
  strafe ended in a Lua error (156 from one Acid Shell in a 1-2 run) and the mob stood still. It now
  walks as any tracked walk does, with goal flags 0x101 and its target set (MODIFIER
  `strafe-move-takes-numbers`). Not play-tested yet: strafing mobs are new to the live game.
- **Charges.** `nThread.MoveTowardObject(agent, target, [distance, face, flag, timeout, flag800, stuck])`
  (client 0xa08fd0) and `nThread.MoveTowardPoint(agent, x, y, z, [distance])` (0xa08ea0) did not exist
  until 2026-11-29, so every script that waits on them ended in a Lua error at the call: ability_swipe,
  ability_nomadspecialone_charge, ability_verdanthbasicpicky_charge,
  ability_nocturnaspecialhaunt_lockdown, the two boss charges, ability_pickupweapon,
  ability_circle_target, ability_followowner and ability_nomadspacetimeagent_blink. MoveTowardObject
  sets the walk at the target through MoveToObject's setter (0xa149c0; both footprints are added to
  the distance, its two flags are goal flags 0x040 and 0x080) and the thread sleeps until the wake
  test (0xa08830) answers: true within both footprints plus the distance of the target (0xa15170),
  false when the target is gone or dead or the timeout ran out. The walk being over stands for the
  client mover's done flag (+0x1a8, INFERRED), and then the answer is whether it is within reach.
  `stuck`, the thread losing its agent and 0x9e4970 (which forces `flag` on) are not modelled.
  MoveTowardPoint is MoveToPointExact's walk with MoveToPointWithinRange's wait (0xa08740).
  `nLocomotion.DistanceToObstacle(agent, dx, dy, dz)` (0xa0a6e0, a cast of 1000 on the mesh) gives
  how far the agent gets along a direction before its layer ends; charges and hops shorten themselves
  to it. MODIFIER `move-toward-object-waits-for-reach` and `move-toward-point-waits-for-walk`, and the
  navigation unit test "distance to obstacle". Not play-tested: these abilities never ran before.
- **Multiplayer.** Other players get a hero's walk as 0x91 plus a 0x95 with the move's goal (they
  walk every creature but their own hero to its partial goal); the hero's own player gets neither.
  The server does not walk heroes, so this is the goal, not a lookahead.
- **Navmesh** (`game/navigation.*` on `game/navmesh.*`). `Level::Load` reads the level's `<navMesh>`
  file from `data/serverdata/navmesh` and the instance keeps it (`Instance::GetNavMesh`). Every NPC
  walk is planned once when its goal changes (`PlanWalk`, from `Instance::PlanWalkerWalk`): on the
  layer for its footprint radius (0x9e6160), from its spot on that layer (within 10 m) to the
  closest spot of the same island to the goal (within 10 m, as CreatePolylinePath 0x9f58e0 takes
  the closest reachable area; further, below), along the funnel's corners, stopped where it first comes within its
  stop distance of the goal (straight distance, so a ranged mob stops as soon as it is in reach
  around a corner). A walker beside the mesh steps onto it first, and keeps its own height above
  the mesh (the mesh floats about 0.4 above the ground heroes report). The lookahead streamed as
  0x95 is 0x9e9770's (above), so the clients walk the server's corners. A goal asked again while
  its walk is under way is not planned again. A walk after an object (a follow, MoveToObject: a
  target id without 0x100) is planned again every 0.2-0.3 s while it goes on, once the object moved
  0.5 units from its goal; the clients were told the walk already, so only 0x95 follows. Planning
  takes about 5 microseconds on zelems_1 (3,000 random walks, worst 16), so walks are not
  rationed further. A goal more than 10 m from the walker's island (across a chasm, past a
  teleporter) ends at the island's closest spot, at any distance (INFERRED: what the client's mover
  does past 10 m is not known; it cannot get closer); the straight line went through walls or over
  the void. Without a mesh, with the walker more than 10 m off its layer, or past the search cap, the
  walk is the straight line, as before.
- **Queries on the mesh.** nLocomotion.GetClosestPosition (agent's layer; global.lua's random wander
  point goes through it, so wander goals land on the mesh), GetClosestPositionFromPoint (second to
  last layer), IsPositionReachable (on the agent's island within 0.01), GetClosestReachablePosition,
  FindBallRollPosition (the straight line until it leaves the mesh) and the new WalkingDistance (path
  length, at most 150, else -1) answer on the mesh, through Game.Nav* in luafunctions.cpp. With no
  mesh they answer as before (the point itself, always reachable).
- **Director spawns.** On a level with a mesh a director spawn is placed as SpawnCreature 0x9fe7d0
  -> 0x9fb180 does: up to 8 tries of the point moved by rand * 10 along +x and +y, put on the
  creature's layer, kept when reachable from the point; else the point. The client also drops a try
  its physics finds blocked; the server has none, so that is left out. Without a mesh spawns stay
  within 2 m, as before.

Measuring. The Lua trace (`script-live.txt`) now has, for each NPC walker:
`GOAL object=N goal=... from=... redirect=0|1` (a walk starts, or takes over from one under way),
`COMMAND object=N flags=0x...`
(every 0x91), `PARTIAL object=N at=... speed=...` (every 0x95), `POS object=N at=... speed=...
left=...` (the walked position every 250 ms, and once when the walk ends; speed is what the walk moves
at, 0 while the walker is Immobilized), `STOP|TELEPORT object=N
at=... cause=...` (the cause names the function and the behavior or ability that called it, or
`death`), and `PURSUIT object=N target=T distance=...` when a pursuit starts, and on levels with a mesh
`NAV object=N route=mesh|offmesh|nopath layer=L points=K length=... straight=... goalOff=... cut=0|1` for
each walk planned (anything but mesh is the straight fallback; a re-plan after a moving object is a
GOAL line with `redirect=1 after=T`). `python3 -I
scripts/npc_sync.py script-live.txt [--session last|all|N] [--object N]` splits the file into
sessions (a gap over 60 s) and reports per NPC the server POS against a client that walks at the
traced speed toward the latest partial goal, the redirect hop sizes (the goal's jump when a walk is
redirected, which the old pursuit made 8-24 units), the 0x91 and 0x95 counts, and the NAV routes.
Self-checks: `create-sends-walk-speeds`, `walker-stays-on-its-line` (after 500 ms the NPC is on its
line, as far as its speed took it, with no position update), `mob-pursuit-sends-one-command` (one
0x91 then only 0x95 while the target walks, the goal hopping no more than the target moved; it
drives Pursuit and MoveObject as AI::Pursue does, since the brain needs AI_MOBS),
`summon-pursuit-casts-in-reach` (Tork's pet runs AI::Pursue through its gambits, walks up and bites
once the server has it in reach) and `turn-sends-player-move-0x42`. Held and thrown walkers:
`immobilized-walker-holds` (Immobilized 1 mid-walk: no drift for 500 ms, the walk still under way, the
last partial goal on the walker; it walks on once free), `immobilized-summon-waits-to-pursue` (Tork's
pet held for 1 s starts no pursuit and does not move, then pursues once free),
`pursuit-goes-again-after-knockback` (a mob knocked 8 units back from a target that stands still walks
again), `jump-sends-landing-spot` (a jump that cut a walk: every partial goal after it is the landing
spot, never the cut walk's end), `walk-in-air-starts-at-landing` (a MoveToPointExact in the air: the
server keeps the jump's position, the walk is planned from the landing point and starts there, one
0x91). Lua: `lua-walk-keeps-walked-time` (a redirect and a turn 40 ms after an update find the walker
as far along as the real time took it), `turn-refuses-bad-point` (TurnToFace and
MoveToPointWhileFacingTarget with NaN: two BAD POSITION lines, no 0x91),
`within-range-wait-ends-with-walk` (MoveToPointWithinRange's thread waits while the walk goes on, goes
on after a Stop, and runs its script once), `speedless-walker-stays-put` (the VerdanthBasicRanged plant
stays where it is when asked to walk, casts in reach, and its gambit out of reach is no walk up) and
`walker-teleport-and-face-turns` (TeleportAndFace turns an NPC before the ObjectTeleport). Fear:
`fear-on-a-corpse-plans-once` (Death's Embrace on a corpse plans one walk in 500 ms; it planned one
every Lua update, some 40 a server tick in the 1-1 play test, because MoveToPointExact answered
nothing and fear's GoToPoint never waited) and `fear-runs-from-point-to-point` (a feared mob walks
to several points in 3 s with a handful of 0x91; it re-sent the same walk every update, 125 0x91 in
3 s in the check, and stood at its first point). On zelems_1's mesh, loaded for
the check (the check level has none): `walker-goes-around-wall` (a Hybrid on layer 2 walks a 12.3 m
path where the straight line is 8.1 m and leaves the mesh; every server position and partial goal is
on the mesh, it goes 3.4 units off the straight line, one 0x91) and `nav-queries-use-mesh` (random
points 30 units out come back on the agent's layer through the Lua GetClosestPosition, a point in
the void is unreachable, and without the mesh the point comes back unchanged); and, with no mesh,
`walk-after-object-keeps-after-it` (a MoveToObject walk after a target walking sideways ends where
the target is, with one 0x91 and re-plans every 0.2-0.3 s). Unit tests on a synthetic mesh with a
wall: tests/navigation_test.cpp (also a goal on another island or out in the void ending at the
island's closest spot); the pursuit's resends, its 3D reach and the hold for a goal the mesh cannot
reach: tests/pursuit_test.cpp.

Known gaps: every 0x91 and 0x95 goes unreliable (UNRELIABLE; the bundled RakNet 3.902 answers no
receipt for an unreliable send, so a lost one cannot be seen or resent, see source/raknet/netreport.h), and a
walk now gets one 0x91: lost, the client keeps the creature stopped (its flags still 0x020) for the
whole walk while the 0x95s move only +0x154, where the old stream of 0x91s repaired a loss within
250 ms; a player who joins after NPCs exist gets no ObjectCreate for them (SendObjectCreate returns
for anything already Created), so their walks name ids that client drops (pre-existing); client
movers avoid each other, which the server does not model; knockbacks are still
not simulated; a walk after an object that has already arrived waits for its behavior to ask again
(retail kept following); gates, barricades and teleporter links are not on the server's mesh; a hero
charge the server walks is still a straight line; nGameObject.GetPositionWithinRangeOfObject takes
its first random point (the client tries up to 20 for ground), so a wander goal there lands on the
mesh only through the walk's planning; GetClosestSpawnPosition, FindGoodMeleePosition and
DistanceToObstacle do not ask the mesh. Not yet measured in a play test.

## Hero walks now

Stage 2a's open item from the evening play test of 2026-11-28: the server never moved a player's
hero between that player's commands. Every command stamps where the hero is (header +0x18, with
inputSyncStamp +0x58), the server copied it (SetPositionSimulated) and then held the hero there until
the next command. Everything that measures distance to a hero read that frozen point: script trigger
volumes (security pads), level triggers (hordes, the boss, tutorial zones), orbs, the exit's BeamOut
circle, CastPursuit, AI aggro and targeting, pet follow and enemy aim. In the evening session the exit
circle never took the hero: the server had it 11-12 m from the pad while it stood on it. Measured over
play5 and play6, the frozen point is a median 1.6-2.1 m behind by the next command (p90 3.2-3.7 m,
max 9-13 m), while a straight walk from each stamp toward its goal predicts the next stamp to a median
0.2-0.36 m.

With `HERO_WALK` on (config.xml, `source/game/config.*`; the default), the server walks each player's hero between
its commands as the client walks it (`game/herowalk.*`, `game/herowalker.*`):

- **How the client walks its own hero.** With the authority branch of the same mover the native
  server runs for every creature (0x4e64d0 -> 0x9bf1b0 -> 0x9ea1a0). A type 3 is applied by 0x4e5b90
  case 3 -> 0xa147d0: a point goal, stop distance 0. The mover plans again every 0.2 + rand * 0.1 s
  (at once on the first frame) until it arrives (+0x1a8), each time toward the goal clamped to 15 m
  from the hero (0x9e82c0, 0x9e7e70) when it is a player avatar's point goal with no target
  (0x9e8700). 0x9e7e70 measures and clamps in 3D; the server clamps across the ground (`WindowGoal`), a
  deliberate deviation (INFERRED harmless: 7 cm of 15 m at a 10 % slope). Speed is NonCombatSpeed (attribute 11; CombatSpeed 12 in combat, which Phylum never
  sets on heroes) times 1 + MovementSpeedBuff (48), read at each plan (0x9e49d0, 0x9e6640).
  Immobilized (15) > 0 freezes the translation and keeps the command.
- **What the server does.** A type 3 starts a player walk (`WalkOrigin::Player`) from the stamp,
  along the level's navmesh on the layer for the hero's footprint (LayerForRadius, as 0x9e6160),
  toward the goal clamped to 15 m, planned again every 250 ms (INFERRED: the mean of the client's
  interval, with no random draw) until it reaches the goal. The walk keeps the stamp's height against
  the mesh (the mesh lies about 0.4 m above the ground the stamps give). The speed is re-read every
  tick (the client re-reads it at each plan: at most 0.3 s of difference after a change); a root
  holds the walk and it goes on after. Nothing of the walk is sent to the hero's own client: no 0x91,
  0x94, 0x95, and no ObjectUpdate position (the owner drops it anyway, 0x538e40). Other clients keep
  getting the 0x91 and the 0x95 at the move's goal, as before.
- **Re-anchoring.** The client is authoritative for its own hero. Every command with a current stamp
  places the hero on it (`HeroWalker::Rebase`); a walk under way is planned again at once from there
  toward the same goal. On a walk that arrived the stamp only places the hero, unless it is more than
  0.5 m short of where the walk ended (INFERRED): then the client is still on its last plan and the
  walk resumes. A stale stamp (older than a teleport's raise) is refused as before; a stale move walks
  from the server's position when its stamp is within 3 m of it (built after the teleport), else
  starts no walk (built before it; the teleport stopped the hero on its client, 0x5392f0 ->
  0x4dfad0(1)). Both 3 m and the rule are INFERRED.
- **Requests.** What a request (types 7, 8, 9, 11) does to the walk is decided by the client's own
  prediction (0x4d5a90), not by the server's reply, so `HeroWalker::OnRequest` runs before any answer,
  hold, refusal or duplicate drop, and repeats the client's check (0x4e54d0) in its order with the
  facts the server has (`PredictClientRequest`, `ClientInRange`, `DecideRequestEffect` in
  `game/herowalk.*`). 0x4d5a90 touches the client's mover only on results 1 and 3:
  - **Refused** (no definition, Silence on a non-basic ability: attribute 14 above 0 and the IsBasic bit
    clear (0x9ddd10); a cooldown, -9999 (0x4d67e0); not enough mana, -0x270d) and **out of range
    without shouldPursue** (-9996): nothing; the walk goes on. Cooldown and mana are the server's
    (`Instance::IsCastReady`), the same ones the replies told the client. A touch of an object with no
    interactable ability is no request the client predicts at all (0x4e5b90 case 11 returns).
    0x4e54d0 does not test the target's health: the -0x2705 refusal of a basic ability at a target that
    is gone or at or below 0 health is in the native cast check 0x9e0660, which the prediction does not
    run. So a basic clicked at a corpse in reach is a result 1 and stops the hero as at a living enemy
    (self-check hero-walk-basic-at-dead-target-stops).
  - **In range** (result 1): if the ability's faceTargetOnCreate (+0x15c, default true in the field
    table) is set and the target point is not exactly zero, the client turns its hero to the point
    (0xa15610: flags 0x42, the goal at its own position), which stops it. Otherwise it stops it
    (0xa14d70) unless allowsMovement (+0x5c) is 1 (nAllowsMovement Always: PlasmaSentinelActive,
    PlasmaSentinelSupport, BinarySentinel_Support_Channel, TimeRavagerSupport; none sets
    faceTargetOnCreate false, so they keep walking only with a zero point). Stopped, the walk ends at
    the request's stamp.
  - **Out of range with shouldPursue** (result 3): the client replaces the move by a pursuit, after the
    target object to both footprints + 0.9 x range (0xa149c0, flags 0x81) or to a ground point to the
    hero's footprint + range (0xa148c0, flags 1, windowed as any point goal). That range is the slot's
    (+0x50 = 0x9dddc0(rank)): the bare ranked range, with the rank-1 fallback and the melee 2.0, but
    without the RangeIncrease and AoeRadius factors the in-range test applies (`ClientPursuitRange`;
    a reply 8 that re-aims uses the same). A hero with RangeIncrease starts pursuing later than its pursuit
    stops would suggest; self-check hero-pursuit-stops-at-bare-range. With `HERO_PURSUIT_WALK`
    on (the default) the server walks the same pursuit from the stamp (a Follow re-planned every tick
    toward the target's live position, or a point walk); off, the walk ends at the stamp (the frozen
    stamp it always had). A type 1 or 2 for the request, or a hold, only clears the client's slots
    (0x4d64d0 cases 1 and 2): its mover walks on, and so does the server's. A reply 8 changes
    nothing then: 0x4d64d0 case 8 re-aims only while the in-range slot (+4) is set, which 0x4d5a90 sets
    only for a result 1 (kept 3 s, +0x10; cleared by any type 1 and by a type 2 with its sync). So only
    after a result 1 the server did not answer yet (the client found the target in reach, the server
    did not) does a reply 8 start a pursuit, to footprints + range (0xa149c0, flags 0x41, re-planned
    every frame, never windowed, 0x9e8700; `HeroWalker::OnPursuit`); after a result 3 the client's own
    0.9 x pursuit goes on (`HREQ ... when=reply8 result=noslot effect=keep`). The retry the client sends on arrival (0x4d5f50)
    carries target 0 and is checked against its point only (the distance less the hero's footprint):
    in range it stops the hero; else (a point further than that, as at footprints + range from the
    target) it pursues the point, the case that sends the retry twice (`RequestSyncs`). A follow ends
    by such a request, a move, a stop, a teleport, or the target going away; a target that died is
    still followed to its corpse, as nothing on the client's arrival path (0x4d5f50) tests for a
    death (INFERRED).
  The range test is 0x9de710's: the range at the rank, rank 1's when it is 0 at a higher rank (types 9
  and 11: rank 1 and the target object's position as the point, 0x4e5b90), 2 m for a melee ability with
  none (the float at 0x1164b20 in the client's static data is 2.0),
  times 1 + RangeIncrease for a basic that is not melee and times 1 + AoeRadius for an AoE; with a
  target object it passes at the 3D distance less both footprints, else (or when that fails) at the
  distance to the point less the hero's footprint. Result 4 (IsAbleToHit false, 0x9dd800) cannot happen
  for a hero: 0x9dd800 returns 1 at once when the caster is a player avatar (object +0x5c), without
  running IsAbleToHit, so in range is exact there. The rank: the command's rank field is not the one
  the client checks with (it is 0 in 1066 of the 1074 type 7 and 8 commands of play5 and play6, and
  0x4e54d0 refuses rank 0), so a hero ability is checked at the rank the server gave the client in the
  character data (`Player::GetAbilityRank`, all 1 today) and a squad ability at rank 1 (INFERRED). Not
  modelled: the rank bounds, the checks the server has no state for (-0x2706, -0x2704), the -0x270b
  list check (0x9e01c0), and 0x9e4990's per-player waiver of cooldown and mana (INFERRED off).
  0x4d5a90 first predicts only a request whose sync is newer than its slot's gate byte (within 0x32,
  wrapping), but the gate moves to a sync only when the type 1 for it reaches the client (0x4d64d0
  case 1). A copy of a request that reaches the server after the server accepted it was sent before
  the client had that type 1, so the client predicted it (unless its hero was busy), and the server
  predicts it too; only its answer is dropped (`RequestSyncs`). The gate itself is not modelled (a
  sync older than it, which the client refuses, is predicted as any). A request the server counts the hero
  busy for is predicted by the client only when the busy time ends (0x4df1f0 against 0x4de940): it
  changes nothing when it comes (`HREQ ... result=deferred`; a touch or pickup, types 9 and 11, is
  never held by the server, so no release would come for it: it is predicted when it comes, busy or
  not, INFERRED to be at most the short busy time early), and when the server lets it go
  (`AnswerPendingIfReady`) the walk is decided again from where the server has the hero
  (`HeroWalker::OnReleased`); a held cooldown request the same, as the cast its answer starts stands the
  hero (INFERRED timing: that the client's prediction comes at about the server's release). A dead
  hero's client predicts no request (0x4df1f0) and sends no move (0x4df140): neither starts a walk.
- **No straight-line fallback for heroes.** PlanWalk walks an NPC straight when it cannot be placed on
  the mesh (`offmesh`) or the search gives up (`nopath`). A player walk on a level with a mesh is not:
  the hero stays where the server has it (`HWALK ... end=nomesh`), as before HERO_WALK, until the next
  command places it again; walked straight, it could cross walls or the void into a trigger on another
  island. Nor on a level without a loaded mesh (its navmesh missing or failed to load: every campaign
  level has one): the hero is held there too (`HWALK ... end=nomesh`), as base4 held it, unless
  `HERO_WALK_WITHOUT_MESH` (default false; the self-checks set it for their open ground). Self-check
  hero-walk-off-mesh-holds.
  A reply 1 does not stop a hero still walking a result 3 pursuit through the native cast start: its
  only caller chain (0x9e0ae0 <- 0x9e1540 <- 0xa67920) starts at the script binding RequestAbility
  (0xa67920 is registered under that name by 0xa682f0, the name string at 0x102d474), which a script
  calls, not the reply handler; so the server goes by the prediction only. In
  the logs, 109 of 195 pursuits in play6 began mid-walk with up to 12.9 m of the old walk left; 50
  requests were held for a cooldown and 40 refused, which used to freeze a walking hero.
- **Other ends.** Type 4 (stop): at the stamp, as before (playersStop now tests `IsServerWalk`, which
  equals the old test while no player walk is tracked). Type 5 (swap): at the stamp, the client stops
  the commanding hero (0x4e5b90 case 5). Type 10 (cancel) leaves the walk: 0x4e5b90 has no case 10 and
  0x4dfb20 touches neither the mover nor the pursuit slot. A teleport (pads, Blitz, the exit's
  TeleportAndFace) stops it (Locomotion::Stop). A death, a swap, the level start, an undeploy and a
  beam-out end it where the walk has it by then (INFERRED: no client stop at a death was found). A jump
  the server gives the hero leaves the walk, which goes on toward the same goal after the landing
  (ObjectJump 0x5390f0 leaves the client's command): the jump ends the tracked walk, so the first tick
  on the ground plans it again at once, however short the hop (a hop that landed before the next
  250 ms plan was due used to read as an arrived walk and leave the server's hero at the landing).
- **Server walks stay the server's.** A charge or fear the server gives the hero (`WalkOrigin::Server`)
  replaces the player walk, is never re-anchored or ended by HeroWalker, and ends only by its own stop
  paths, with the key on or off. A player's move during one replaces it, as the untracked walk that
  took its place did before, and starts from the move's stamp (the client's word), not from where the
  charge had the hero. Where that untracked walk had no length, the player walk does: a script's
  MoveToPointWithinRange counts a player walk in its place as the end of its move (it went on at once
  before; INFERRED what the native server's script saw), but the generic nThread.WaitForNearGoal reads
  whatever walk the hero has, as the client's 0xa08610 reads its mover's current command, so a charge
  script's WaitForNearGoal waits for the player's walk (up to its 10 s cap) and its closing hit lands
  where that walk ends. A WaitForNearGoal on a hero with no timeout would wait for the whole player
  walk; the ability scripts were not searched for one. Whether the busy client sends or applies a move during a charge is
  not known; no 1-1 squad of the evening had a charge hero. A server move that goes nowhere (a script's
  turn given as a move to where the hero stands) plans nothing on the mesh, writes no HNAV and does not
  excuse the next stamp's DRIFT.
- **Server walks and landings on the mesh** (`HERO_MESH_MOVES`, default on). A walk the server gives a
  player's hero (a charge's MoveToObject or MoveToCircleEdge, a fear's MoveToPointExact) is planned on
  the level's mesh on the hero's layer (PlanWalk, stopping its stop distance short along the path), not
  straight through walls; a goal off the hero's island ends at the island's closest spot, so the
  charge's WaitForNearGoal ends there instead of waiting out its 10 s cap. A closed horde door cuts it
  a footprint short, as it cuts the hero's own walks (INFERRED, as there), and its WaitForNearGoal ends
  there.
- **Server walks re-planned as the client's mover does** (`HERO_MOVE_REPLAN`, default on). The hero's
  client walks a server-given move with its own mover after the locomotion update (0x539900 ->
  0x9ea1a0), so the server keeps its walk going the same way (`ServerMoveTrack`, HeroWalker):
  - after a target object (a target id without 0x100: a charge's MoveToObject), toward where the target
    is now: the client plans to the target every frame; the server plans again every 250 ms once the
    target moved 0.5 m from the walk's goal (INFERRED, as an NPC's walk after an object). Never
    windowed (0x9e8700 windows only a goal with no target). A target that is gone stops the walk where
    the hero is (the mover's target-gone stop), `HWALK ... end=target ... server=1`;
  - toward a point with no target (MoveToPointExact, MoveToCircleEdge), clamped to 15 m at each plan
    (0x9e8700 -> 0x9e82c0, with the mesh) and planned again every 250 ms while the last plan was
    clamped (INFERRED: the mean of the client's 0.2-0.3 s), so a long fear still arrives;
  - toward a point with a target it only faces (0x100): planned once (a plan again finds the same).
  The walk is the server's (a player's move, a stop, a teleport or a jump ends it, as before); nothing
  new is sent. Each re-plan writes `HMOVE object=<id> goal=x,y,z end=x,y,z window=<0|1> after=<target
  id or 0>`. Off: planned once at the start, so a charge ends where its target stood when it started.
  A jump in the middle (a knockback) ends the walk in flight, but the client's command stays through it
  (ObjectJump 0x5390f0), so once the hero lands the walk is planned again from the landing, unless
  something took its place (a player's move, a stop). INFERRED: the native server's own jump start
  (0xa15240) cleared its mover's command (+0x144, +0x1a4, +0x1a8), so whether its charge went on after
  a knockback is not known; the server follows the hero's client, which is authoritative for its hero.
  A jump shorter than a tick (started and landed between two of HeroWalker's looks) is caught by the
  locomotion's jump count. The straight-line fallback (no mesh, or
  HERO_MESH_MOVES off) is re-planned after a target too, but never windowed.
  A slide or knockback of a hero (SlideToPoint 0xa09bb0 -> 0xa15b50, JumpInDirection 0xa09c50) comes
  down on the mesh as the native jump start does (0xa15240, `LandOnMesh`): the target is tested, then
  points 0.2 m at a time back toward the start (never the last 0.2 m before it), and the first with mesh
  of the hero's layer within 3 m (0x9e8d50) lands on the spot of the mesh that test found (the test's
  output point becomes the land point, +0x1b8), so the landing is on the mesh, not up to 3 m off it.
  When no step finds mesh, 0xa15240 returns false and sends no ObjectJump: no jump starts (the script
  call returns false), and the walk the server tracks for the hero goes on (its client heard nothing).
  The search starts where a walking hero is at that moment (the walk caught up first), so the arc
  ends on the spot found. INFERRED deviations from 0xa15240: the landing keeps the stepped line's
  height (0xa15240 takes the mesh point's, but the mesh lies about 0.4 m above the ground the stamps
  report), and the steps are counted across the ground, where 0xa15240 steps along the 3D line; at
  most 1000 steps (200 m).
  The flight itself stays straight. Not modelled: JumpInDirection passes 0xa15240 its last argument 1
  (0xa09d53), which also sweeps the landing with 0.8 x the footprint along the facing (0x9e6780);
  SlideToPoint passes 0; and a jump started in the air takes its start from the mesh. Traces:
  `HNAV ... server=1` for a planned server walk, `HLAND object=<id> target=x,y,z landed=x,y,z` when a
  landing moved, `landed=none` when there was none. Off: straight lines, as before.

- **Closed horde doors.** The horde doors are not in the navmesh (affectsNavMesh false); only the
  client's physics keeps a hero behind a closed one. So a hero walk is cut where its footprint meets a
  closed door (`game/pathcut.*`, `LevelEncounters::GetClosedDoorBoxes`): the door noun's
  cSPBoundingBox (13.1 x 2.3 m for TestDoor_design_blockin_horde_open) times the object's scale,
  turned as the object. INFERRED: that the door's collision is that box (its model is
  builtins!sphere, its physics DefaultPhysics.prop) and that the hero stops at its footprint. A cut walk
  keeps planning every 250 ms (the client's mover pushes on), and walks on once the door opens. Without
  the cut a hero inside 1-1's first horde arena that clicked past door 775498973 (608.46, -1.95, rotZ
  -101) would have been walked through it into gate 2142959329 (611.03, -2.36, a 15 x 1 box at rotZ
  -99.9, 2.6 m outside the door), and teleported back to the arena's middle (595.16, 2.27). A hero
  outside pressed against the door has its centre in that gate's box (door face + footprint, about
  2.2-2.6 m from the door's centre), which is how the gate takes it in. Horde 2: door 2848944365 at
  (-538.7, 547.36), scale 1.18, gate 244909030 at (-540.54, 546.5), a 12 x 2 box.
- **NPCs and closed doors** (`NPC_DOOR_CUT`, default on). An NPC's walk (PlanWalkerWalk) is cut the
  same way a footprint short of a closed horde door, so a mob outside a running horde does not walk
  through the door on the server while its client's physics holds it outside. INFERRED: that a closed
  door held NPCs on the native server at all (the server walks NPCs itself; only the client's physics
  is known to have the doors). The walk's `NAV` line ends with `cut=1` when a door cut it, so a mob
  stuck at a door in an AI-on play test shows why. An NPC that stands more than 0.25 m inside a door's
  grown box (it was in the doorway when the door closed; a walker the cut stopped stands on the face)
  is not held by that door on its first leg and walks out by its path, whichever face that leaves by
  (`npcDoorReleaseDepth`, INFERRED): held, such a mob never entered the arena and its wave could stall.
  Hero walks keep the hold (their client re-anchors them). A mob a cut holds outside a closed door
  stands in the gate's box (2.1-3.1 m outside door 775498973, about 1-3 m outside door 2848944365), so
  the gate's GatherOccupants still pulls it in; in a play test look for `GATE` lines with NPC ids next
  to `NAV ... cut=1`.
- **Velocity** (`HERO_VELOCITY`, default on). nGameObject.GetLinearVelocity of a player's hero gives its
  walk's heading times the speed it walks at now (0 while it stands, is held or flies), which
  TargetUtils' leadTarget aims ahead with (template_ability_projectile and a few enemy shots). It was
  0, 0, 0 for everything; it still is for anything but a player's hero. INFERRED: that the native call
  gave the mover's walk velocity in m/s; the native server would give a walking NPC one too, so a
  hero's leadTarget shot at a walking mob still does not lead here. With AI_MOBS on, enemy leadTarget
  shots now lead walking heroes, and lead into empty space when the server walks a hero its client
  has stopped (a click the client threw away, a push); set `HERO_VELOCITY=false` if enemy shots at a
  walking hero look badly aimed.
- **Every consumer reads the moving position.** Script trigger volumes and level triggers (evaluated
  after the object ticks), orbs (UpdateOrbs), the exit's BeamOut circle (its script tests every 1 s),
  CastPursuit and the AI read `GetPosition`, which the walk moves every tick. Self-checks: a pad-like
  volume gets one enter and one exit from one click through it; a stamp 0.3 m behind just after the
  edge leaves the hero inside with at most two enters, and a pad fires once; an orb on the way is taken;
  one click toward the exit's circle gets BeamOutModifier within a second; 1-1's first horde fires once
  however the hero re-anchors and walks out and back (a unit test on LevelTriggers).

With `HERO_WALK` off every HeroWalker method is a no-op but Rebase, which is then exactly the old
`SetPositionSimulated(stamp)`, and MoveObject's player branch keeps its zero-length untracked walk and
`SetPosition(stamp)`.

**Back to base4.** `HERO_WALK=false` alone does not give the movement of base4: four other keys default
on and change behaviour without it. For base4 behaviour set all of these in config.xml: `HERO_WALK`,
`HERO_PURSUIT_WALK`, `HERO_MESH_MOVES`, `HERO_MOVE_REPLAN`, `HERO_VELOCITY` and `NPC_DOOR_CUT` to false
(`HERO_POSITION_ENFORCE` and `HERO_WALK_WITHOUT_MESH` are false already). The traces (DRIFT, DRIFTSUM) stay on. If a hero is
teleported, beamed out or starts a horde without walking there, `HERO_WALK=false` is the first switch
to try; if a horde wave never ends and one of its members has `NAV ... cut=1` lines, `NPC_DOOR_CUT=false`.

Known limits: force emitters (0x9bec30) scale the client's hero speed by a factor it recomputes every
0.25 s for the local hero, clamped to 0.1-2.0; the server does not model it, so DRIFT grows near force
emitters. Closed horde doors cut walks across the ground only (`CutPathAtBoxes` ignores height):
on a level with stacked floors a closed door cuts walks on the other floor too. 1-1 has one: an upper
floor (z about 33) lies over the Horde_1 north doors (z about 10, the Horde_1 variant, 2 runs in 9), with
director spawns and a security pad above them. INFERRED harmless there: the mobs up there stay idle until
the hero reaches that floor, which the level's path does only after the arena, when the doors are open
again (the evening trace of 2026-11-28 agrees). A height test in the cut is not built yet. A click the client walks but throws away (within 200 ms of the last sent move, 0x4df800;
no stop is sent) and enemy repulsors pushing the hero make the server's walk differ from the client's
until the next command. A request the server and the client judge differently because their cooldown
or busy clocks differ by a little (the client finds an active ready and in reach and stops its hero,
the server still counts the cooldown) is predicted `refused`, keeps the server's walk going, and is
then refused (only basics are held, so no release follows): the server walks the hero on toward the
old goal until the next command re-anchors it. On a local server the clocks differ by about a
millisecond; in a log it is an `HREQ ... result=refused effect=keep` followed by an `ACTION reply=2`
for the same sync. Likewise a request deferred while the hero is busy (`result=deferred`) that the
server never holds or never releases (refused before the hold, replaced in the one pending slot, or
expired) is never predicted on the server, while the client predicts it when its busy time ends and
may stop its hero: the server walks on until the next command. A re-anchor can step the hero back across a trigger volume's edge it just
crossed (enter, exit, enter): accepted, the client is authoritative, pads teleport on the first enter
and level triggers fire once; a dwell trigger (persistentTimer false) whose edge a re-anchor steps
back over starts its dwell again, as it did on the stamps before (no hysteresis, INFERRED; unit test in
herowalk_test). A click the client throws away also means the server can walk the hero to an older
goal and through a pad, gate, horde trigger or the exit circle the player never walked into (none in
the replays of play5 and play6, but a replay cannot see a dropped click). In DRIFT, dropped clicks
look like a burst of type 3 commands about 200 ms apart and then a large drift on the next command;
a single click walked to its end should not drift. An arrived walk resumes on a stamp more than
0.5 m from where it ended (the client still on its last plan): a hero its client's repulsors pushed
that far after it arrived is walked back toward the old goal on the server, until the next command
(the push itself is small). A jump (a knockback, a slide, a leap, a pull) on an arrived hero moves the
arrived walk's end to the landing, so a later stamp there does not walk the hero back
(`hero-walk-arrived-stays-after-knockback`); a jump that starts and lands between two ticks is seen by
the locomotion's jump count (`hero-walk-arrived-stays-after-short-pull`), and a stamp while the arrived
hero is still in the air does not resume the walk (`hero-walk-arrived-stays-with-stamp-in-air`; INFERRED
that a client sends one). Not covered: a client that lands later than the server (latency) and sends a
stamp from its own flight after the server's landing. The same holds when the client's hero stopped
short somewhere else (a click goal off the mesh its own graph snaps differently, a destructible): each
command re-plans the server's still hero toward the old goal, which near a 2 m security pad or a gate
can put it on one the player stands beside. Not changed: telling a still client hero from a slow one
needs two stamps, and the first resumed walk has already moved; the checklist asks for it. A
knockback or slide of a walking hero starts from the server's walked position (ObjectJump carries an
absolute landing), so where the server's walk differs from the client's, the client hero flies from a
spot it was not standing on; `HJUMP` gives that gap (the DRIFT before a jump is excused). With `HERO_PURSUIT_WALK` off, a
pursuing hero stands at its request's stamp, as before, and so does a touch or pickup out of reach. A
server walk on a hero (a charge) is re-planned only every 250 ms after a moving target, where the
client plans every frame (HERO_MOVE_REPLAN; off, it is planned once).
Teleporter links between mesh islands are not modelled: a stamp after a pad is excused by the raised
input-sync stamp, which is all the drift check needs. Only horde doors are dynamic obstacles. A survey of
the nouns that are not in the navmesh (affectsNavMesh false) but have a body (physicsType 1, fixed,
over 1.5 m) or are NavPower dynamic walls (dynamicWall true), against every markerset:
- zelems_1 (1-1) has no dynamicWall noun. It does have the destructible scitech instruments
  (DEST_prefab_islands_instrument_scitech_3, 2.8 x 3.4 m, and _7, 8 x 10 m, at about 40 markers over its
  Smart_Objects sets), standing on mesh (the zelems_1 mesh is not holed under them). With dynamicWall
  false the client's planner does not avoid them, so whether its hero is held or slid by their bodies is
  not known; the server walks through them. A large DRIFT near one (for example -157.5,52.7 or
  198.7,627.6) is this.
- Other levels: PHYS_design_object_block_3x3 (dynamicWall, 1607 markers in 66 sets, many in Obelisk,
  Route and Teleporter sets of Spectra, infinity, tnx173, scaldron, cryos, verdanth and zelems_3/4),
  rocks, trees and pet cages (dynamicWall), and the horde door's use on nocturna and cryos. NavPower
  routes the client around a dynamic wall; the server's hero and NPC walks go through them. Before those
  levels are played, treat them as GroundBoxes as the horde doors are (`CutPathAtBoxes`), or turn
  `HERO_WALK` off there if a walk fires a once-only trigger it should not. Multiplayer: other clients still get the 0x91 and 0x95 at
the move's goal, not the server's walk; and with `HERO_WALK` on, MoveObject no longer raises the
position bit at the stamp, so other clients no longer get the stamp position in an ObjectUpdate either
(single player is unaffected: the owner drops it, 0x538e40).

### Hero position traces (for the next play test)

Written to the server's script trace (live.txt) with `HERO_WALK` on or off; none of them changes
anything. `scripts/npc_sync.py` ignores them (they are not in its KINDS).

- `DRIFT object=<id> type=<cmd> held=<0|1> dt=<ms> drift=<m> dz=<m> server=x,y,z stamp=x,y,z
  speed=<m/s> walk=<none|point|arrived|follow|server|jump> flag=<ok|fast|offmesh|excused> [stale=1]`,
  on every command of a player's own hero, before its stamp is taken (`game/heropositioncheck.*`).
  `drift` is across the ground (x, y) between where the server has the hero at that moment (the walk
  read at the real time, `Locomotion::PositionNow`, not the last 50 ms tick) and the stamp; `dz` is
  the stamp's height against the server's. `held` is the command's +0x3c (1 while a move is held
  down). `dt` is the time since the last stamp taken. Flags (`game/herodrift.*`): `fast` when the stamp
  is further from the last one than 1.25 x the hero's fastest speed (max of attributes 11 and 12,
  times max(1, 1 + attribute 48)) x dt + 1.5 m; `offmesh` when the stamp is more than 1 m sideways
  from the hero's mesh layer; `excused` after a server move (a teleport, seen as a raised input-sync
  stamp; a jump; a server walk; a swap) or for a stale stamp, which is not judged. Both margins are
  INFERRED, with no false positive in play5 and play6.
- `DRIFTSUM object=<id> n=<count> median=<m> p90=<m> max=<m> over3=<n> fast=<n> offmesh=<n>
  excused=<n>`, once a minute per hero: the DRIFT statistics of the minute (excused ones left out of
  the drift numbers).
- `HPOS object=<id> at=x,y,z goal=x,y,z speed=<m/s> left=<m> kind=<point|follow target=<id>|arrived>`,
  every 250 ms while a player walk is under way (a follow re-planned every tick too) and once when it
  arrived (HERO_WALK on only). A follow's goal is its target's position now.
- `HREQ object=<id> ability=<id> when=<request|released> result=<refused|outofrange|pursue|inrange|deferred>
  effect=<keep|end|follow>`, for a request of a walking hero (or one that starts a pursuit): what the
  server predicts the client's check returned and what that does to the walk. `released` is a held
  request the server let go; `deferred` one that came while the hero was busy.
  `HREQ object=<id> ability=<id> when=reply8 result=noslot effect=keep`: a reply 8 the client re-aims
  nothing for (no result 1 waits in its in-range slot), so the pursuit or walk goes on as it was.
- `HNAV object=<id> route=<mesh|nomesh|offmesh|nopath> layer=<n> points=<n> window=<0|1> cut=<0|1>`,
  when a player walk's route kind, window or door cut changes (not on every re-plan); `cut=1` when a
  closed horde door cut it. A walk the server gives a hero (HERO_MESH_MOVES) writes one with
  `server=1` when it is first planned (`window=1` when its point goal was clamped, HERO_MOVE_REPLAN).
- `HMOVE object=<id> goal=x,y,z end=x,y,z window=<0|1> after=<id|0>`, each time a server walk on a
  hero is planned again (HERO_MOVE_REPLAN): after its moving target (`after=` the target), or on past
  its 15 m window.
- `HWALK object=<id> end=<cause> at=x,y,z`, when HeroWalker ends a player walk: `request` (in range),
  `pursuit` (out of range: the pursuit replaces it, or with HERO_PURSUIT_WALK off the hero stays),
  `swap`, `death`, `dead` (a move for a dead hero), `undeploy`, `beamout`, `levelstart`, `stale`,
  `nomesh` (the mesh could not place the hero or found no path, or no mesh is loaded and
  `HERO_WALK_WITHOUT_MESH` is off: it stays put), `stopflag` (a type 3 with the stop flag 0x020),
  `target` (a follow's target went away; with `server=1`, a charge's target, HERO_MOVE_REPLAN).
- `HLAND object=<id> target=x,y,z landed=<x,y,z|none>`, when a hero's slide or knockback lands
  somewhere other than its target (HERO_MESH_MOVES), or nowhere (no jump).
- `HJUMP object=<id> kind=<jump|slide> from=x,y,z stamp=x,y,z gap=<m> age=<ms>`, when a script starts
  a jump (JumpInDirection, a knockback) or a slide (SlideToPoint) of a player's hero: `from` is where
  the server has the hero (its walk caught up), `stamp` its last command stamp, `age` how old that is.
  A large `gap` with a small `age` means the client's hero flew from a spot it was not on.

- `ENFORCE object=<id> flag=<fast|offmesh> at=x,y,z`, with `HERO_POSITION_ENFORCE` on only (default
  off): the stamp was refused, the hero kept at `at` and its client snapped there by ObjectTeleport
  (which raises the input-sync stamp, so the commands already on their way are stale and refused as
  any after a teleport). INFERRED that the original server enforced anything; it is there to try if a
  play test shows the client's hero somewhere the server's walk cannot follow.

Reading them: with HERO_WALK off, DRIFTSUM's median is the frozen stamp's error (1.6-2.1 m in play5
and play6); with it on it should drop to the walk's (0.2-0.4 m), with a tail from unsent clicks and
repulsors. A `fast` or `offmesh` flag on a stamp that is not after a teleport is worth a look: either a
margin is too tight or the client moved its hero in a way the server does not know (a jump, a push).
A run of DRIFT lines with `walk=point` and a growing drift on the same goal means the server walks a
different way than the client (a door, a repulsor, a click the client threw away).

## Fix order

The Stage 2a list in PLAN.md follows this order. Items 1-3 are small and need no navmesh. Done:
1-6, 7 (but for dynamic obstacles and teleporters), the speed attributes of 8, and 9.

1. Stop the Pursue spin: fix the slot bearing once per pursuit, or follow native MoveToRange
   (goal = target, stop distance = radii + range). Resend only when the target moved
   at least 0.75 units, at most every 250 ms.
2. Stop without teleporting: send 0x91 with flags 0x20 at the current position for stops,
   deaths and behavior exits, and 0x42 with facing and target for attack turns. Keep 0x90 for
   real relocations only.
3. Walk NPCs on the server (StartTrackedWalk, as heroes do), advanced by real elapsed time, with
   speed re-read every tick. Casts, reach and hits read the walked position.
4. Send policy: one 0x91 when a walk starts or changes kind, then 0x95 only, when the point moved
   at least 0.75 units and at most every 250 ms. No ObjectUpdate positions for walking NPCs.
5. Deliver NPC turns (0x91 flags 0x42, a normalized facing, target point).
6. Hero casts: step from userData and the next step in the reply, gate = request sync byte,
   attack-speed scale, real commit and cooldown times, a type-4 release, and the pose in the same
   batch as the reply. Don't echo the owner's own moves. Check inputSyncStamp.
7. Navmesh: extract `<level>!<level>.bfx` (Levels.package type 0x1999AE0B), port darkspin's BFX
   parser, projection, A* and funnel, pick the layer from the footprint radius (radii 0.71, 1.06,
   1.24, 1.41, 1.59, 1.77, 3.89). Walk NPCs along the corners, stream the 0.75 s lookahead
   partial goal, and back the nLocomotion queries and director spawn scatter with it.
8. Simulate external velocity. Send attributes 11, 12 and 48 in mob creates.
9. Tracing: NPC positions every 250 ms, death, stop and teleport positions with their cause,
   command types and replies, so each fix can be measured against the client.

## Open questions

- Which field 0x9e9770 reads as the first corner when the mover gives it two (+0x2cc, through
  0x9f9720; with one corner it uses the corner itself). Phylum takes it to be the next corner.
- Whether a 0x95 alone restarts a remote creature whose last 0x91 walk had arrived. 0x9ea1a0 walks
  it to +0x154 every frame for any command but a stop or a push, so it should; Darkspin found a 0x95
  could not start a walk, probably after a stop. Phylum sends a new 0x91 for every walk that starts.
- What locomotion +0x160 (the replicated goal, written only by a 0x94 field 5) starts as. It
  sets the client's stop distance for remote creatures.
- The retail send rate and reliability of 0x95. 100-250 ms is a judgement call.
- Whether client movers avoid each other and the hero (repulsors, flocking). That would cause
  crowd drift the server cannot copy.
- Whether retail mobs walked at CombatSpeed in fights. Phylum's brain sets InCombat with a best
  target that has aggroed (both sides then use CombatSpeed); when retail set it is not known.
- Whether type 10 comes only as the client code says (sync 0, when a held or repeating basic ends);
  the ACTION lines of the next play test show it. Where native code resets its per-agent swing step
  after idle (agent+0x9c, time at +0xa0), and whether it sent reply type 0x10 for it.
- Whether the client's CooldownUpdate (0xc1, 0x4d6320) replaces the cooldown entry a type-1 reply made,
  as the server relies on for a manual cooldown (paid at the hit, or never). The code says it does: it
  takes the ability's entry (0x421f50, read as find-or-insert by ability id, INFERRED) and sets its start
  and end from the update, or with no start and no length its end to now. Not yet seen in play.
- Whether the client sends a touch or a pickup (types 11 and 9) from out of reach, or only once it has
  walked there: it pursues one out of reach by itself (0x4e54d0 answers 3 for shouldPursue), while the
  server casts the first one at once and its type 1 ends that pursuit. The ACTION lines show it.
- How the native server answered a request that came while the hero was bound by a cast. 0x9e0660
  returns -0x270b only while an instance of the same ability still holds its agent (0x9e01c0 lists the
  agent's instances of that ability id), and 2 for a cooldown with 1 s or less left; for an ability
  that requiresAgent, 0x9e1540 raises UsedAbility and StartedNewAction and queues a brain action
  (0xa20c30, type 1) instead of starting it, and its Lua caller nAbility.RequestAbility (0xa67920)
  drops the answer. So native likely held such a request until the agent was free, as Phylum now does
  (INFERRED); when that queued action runs, and whether it ends a channel past its minimum time, is
  not known.

The investigation's scripts and measurements (orbit.py, cursor.py, clientsim.py, the nav/bfx.py
navmesh prototype, decompiles and findings.md) are kept outside the repo, next to the checkout in
`../research/sync/`. They contain decompiled game code, so they stay out of the repo.

## Deaths that cannot interrupt (DEATH_ANIMATION_RESEND)

The client plays an animation state by its definition in three text tables of Creatures.package (type
0x00339479: `animstate <name>`, its `anim` lines, `playbackMode`, `shouldInterruptSelf`,
`shouldInterruptOthers`). Its state player (0x4d8e70, reached from the SetAnimationState handler 0x53a1f0
through 0x4f3f20) starts a state over another animation only when the state has `shouldInterruptOthers`;
a state it has no definition of does nothing, and nothing asks again later.

Of the 54 death states 18 have neither flag: zlm_minn_sp_1, zlm_minn_sp_3 and zlm_lieu_sp_1's melee and
critical deaths, zlm_boss_sp_death, and the generic critical deaths (cyber, plasma, bio, necro, spacetime,
with and without knockback, and the melee critical knockback). gen_death_melee and gen_death_melee_crit
interrupt. So a Zelem spider killed while its attack animation played (they interrupt, and last 1.1 to
1.2 s) stood still until its body went: the play test's white spider of 1-2.

`scripts/animstate_extract.py` (run by install.sh) writes every animstate's two flags to
`data/serverdata/animstate/states.tsv`, which the server reads once (`AnimStates`). A creature's death
state that has neither flag is sent again every 300 ms for 2.1 s (`DeathAnimationResends`,
`Instance::SendDeathAnimation`): a repeat of a state already playing does nothing without
`shouldInterruptSelf`, and the first one that comes after the attack animation starts the death. It stops
when the body is gone, revived or shows another state. Heroes are left alone. Without the file, or with
`DEATH_ANIMATION_RESEND` false, a death is sent once as before.

INFERRED: that this dropped request is the freeze the play test saw (not confirmed on screen), and the
2.1 s. Self-check `death-that-cannot-interrupt-is-sent-again`; doctests `animstates_test.cpp`.

