# Ability costs

What a hero's cast costs in mana and cooldown, and where each rule comes from. The code is
`AbilityCost` (`abilitycost.h`, the rules), `CastPayment` (`castpayment.h`, checking and paying
for one cast) and `Instance::PayForCast` (the reply to the client).

## Where the numbers come from

Each ability script sets these, usually as a table with one value per rank:

| Field | Meaning |
| --- | --- |
| `manaCost` | The base cost. A script can replace it with its own `GetManaCost`. |
| `manaCoefficient` | Extra mana per point of the ability's attribute. |
| `cooldown` | Seconds. |
| `cooldownType` | `nCooldownType.Manual` means the script pays later, with `nAbility.PayCooldownAndMana`. |

## Mana

Cost = `nAbility.GetManaCost(namespace, agent, rank)` + `manaCoefficient` × `GetAbilityAttributeValue`.

- `nAbility.GetManaCost` is the game's own function, from `lua/global.lua`. It uses the ability's
  `GetManaCost` if it has one, and its ranked `manaCost` otherwise.
- The coefficient part is added on top for every ability. The evidence is
  `ability_firetempest_active`, whose own `GetManaCost` subtracts that part again at the end,
  which only works out if the engine adds it back.
- The attribute is the ability's `scalingAttribute`, or the caster's primary attribute when it has
  none (`Object::GetAbilityAttributeValue`).
- In overdrive a cast is free (`modifier_overdrive` sets `costReduction` to 1).

There is no mana regeneration in the game data or the scripts: mana comes back from orbs, which are
not built yet. Until they are, `TEST_FREE_MANA` set to 1 in `config.xml` makes every cast free.

## Cooldown

The client works cooldowns out itself (`Darkspore.exe` 0x9dfc70, behind its `ResetAbilityCooldown`),
and the server does the same (`AbilityCost`):

1. The ranked `cooldown`, randomly longer or shorter by up to the ranked `cooldownVariance` share of
   it. One roll picks how much, another picks longer or shorter. Only enemy abilities set a variance.
2. A basic attack's is divided by 1 + `AttackSpeedScale`, which never counts below -0.9.
   Any other's is multiplied by 1 - `CooldownScale`. Overdrive adds 0.4 to `CooldownScale`.
   A negative `CooldownScale` lengthens cooldowns.

Scripts change running cooldowns with four functions. Each does what the client's does
(`CooldownTable`):

| Function | What it does |
|---|---|
| `ResetAbilityCooldown(agent, ability, target, rank)` | Starts the ability's full cooldown at that rank, from now |
| `AddCooldownTime(agent, ability, seconds)` | Moves the end of a cooldown the ability already has |
| `RemoveCooldownTime(agent, ability)` | Ends that cooldown now. Without an ability, ends every one |
| `ScaleCooldownTime(agent, scale, ability)` | Keeps `scale` of what is left of a running cooldown. Without an ability, of every one |

Each change is sent to the client as a cooldown update.

Still approximate:

- **No global cooldown.** The client has one (it stops `ScaleCooldownTime` from going below it),
  but nothing here applies one yet.
- **A player's cooldown** may go through one more client step (0x9de410) that is not read yet.
- **The basic flag.** The client picks the attack speed rule by a flag on the ability; the server
  uses the `IsBasic` descriptor, which should be the same thing.
- **A refused cast** (still cooling down, or not enough mana) gets a reply with no cooldown and does
  not run. The client normally stops these itself, so this only happens around lag.
- **Abilities with no script** keep the old fixed reply: 500 ms, and 2000 ms for the squad ability.
- **Enemies** do not pay yet. That comes with the enemy AI in Stage 2.

## Script functions

- `nAbility.PayCooldownAndMana()` pays for the running cast of a manual ability, once, and sends
  the cooldown to the client. For any other ability it does nothing, because that cast paid when it
  began. Three abilities call it without being manual (the lightning and missile tempests and the
  sleep mushroom); they pay at the cast instead of at their first shot, which is approximate.
- `nAbility.GetAbilityAttributeValue(agent, ability)` gives the attribute described above.
- The cooldown functions are under "Cooldown" above.
- `BindAgent` and `ReleaseAgent` mark the calling cast's agent as held by it, and
  `IsControlledByAbility(id)` reports that (`Darkspore.exe` 0xa65320, 0xa65360, 0xa653d0). The client
  reads no argument. Approximate: the server does not stop a bound agent's own actions, and the
  client's check reads the agent's controller type, which the server does not have.
- `IsAbilityRunning(instanceId)` looks for a running cast with that id.
- `GetAbilityNamespace(ability)` and `GetDescriptors(ability)` read the ability's script, found by
  its id or given as the script itself.
- `GetProperty(name)` gives the field of that name from the cast's ability script. The client reads
  the ability's definition, which can hold more than the script does.
- `RetakeAgentSnapshot()` does nothing: the server reads the agent's attributes live.
- A cast runs the ability's Activate step (`ability[nAbilityFns.Activate]`, or else `activate`) once,
  before its tick and in the same cast, unless `hasActivate` is false. Scripts keep what the tick
  needs there, such as Soul Ravager's shot count. Before this the server never ran it.
- A cast the player cancels (`CancelAction`) ends like one that finished: its Deactivate step runs,
  where scripts take off the stat changes they made, and its thread goes back to the pool. Before
  this, a cancel stopped the thread without ending the cast, so those changes stuck. A change a
  script undoes later in its own tick, rather than in Deactivate, still stays when the cast is cut.
- A caster's casts end when it is removed from the world, before its modifiers, while it can still
  be found, as the client's removal ends the agent's ability instances (0x9d1b30 -> 0x9dea80). A
  death leaves them running (see `Instance::OnObjectDeath`), but the body's removal does not. In the
  1-1 play test a Zelem repair bot killed mid-repair, whose body went at once, kept its Repair cast,
  which then looped with no agent and froze the server.
- A script thread that runs 50,000,000 instructions in one go without waiting is stopped with
  "ran 50000000 instructions without waiting" (traced as `ERROR call` or `ERROR resume`): its cast
  ends and its thread goes back to the pool. Threads run on the game thread, so one that never
  waits stops every update and packet for every player. A count hook on the thread does it, armed
  for each run (`LuaThread::watch`); it fires again at once if the script's own pcall catches it.
- Each ability walks its own `animationSequence`, step by step for each object. Before this the step
  was shared by all of an object's abilities and ran past a shorter sequence.
- `nGameObject.GetObjectAngleRad(id, otherId)` (client 0xa0da40) is the turn from the object's facing
  to the other object about the up axis, from 0 to 2 pi; nothing when either is missing.
- `nGameObject.IsPet(id)`: the client has no such function and the original server's is not known.
  Here a pet is a creature that another creature owns, such as a summon; the melee and projectile
  templates then raise its damage by the owner's PetDamage.
- `nMathUtil.TransformVector(x, y, z, qx, qy, qz, qw)` rotates the vector by the quaternion, w last,
  as the client does (0xa0c0b0, whose helper 0x44be50 is the usual rotation matrix). The ability
  check tests it on a quarter turn.
- `nGameObject.GetCurrentSpeed(id)` is the length of the object's velocity, raised by its movement
  speed buff when it moves on its own, as in the client (0xa0b2c0).
- `GetWarmupAnimation` is not in the client either, so its one script fails there too.
  `nAbilityFns.GetWarmupData` is the slot number 5 from GlobalDefinitions.lua; the contract lists it
  as missing by mistake.

## Functions the later levels and heroes call

Found by a static scan of every server script against the functions the server binds, then read in the client
one by one. Each line gives the client address, what the client does, and what the server does. "Kept" means
the server stores the value and nothing reads it yet. Checked by the self-checks named at the end.

Off switch: `LATE_SCRIPT_FUNCTIONS` false (true by default) takes every function of this section away from
the scripts again (the C++ members they use stay, reachable by names no game script uses).
The `nGameObject` ones then give nothing and write a line to the gap file, as any name the server lacks
does, and the others are nil, so a script that calls one fails as it did before.

The Shadow boss (1-4):
- `nGameObject.MarkNotWorthXP(id)` (0xa03f70) clears the byte after the can-drop-loot one (object +0x9a; both
  are set to 1 when the object is made, 0x9d1fd6). Nothing in the client reads it. Kept
  (`Object::IsWorthXP`). INFERRED: that the original server gave no XP for a marked kill; here XP comes per
  finished level, so there is nothing to withhold. The boss's duplicates are marked.
- `nMathUtil.DistanceToLine` (0xa0c490) and `nMathUtil.ClosestPointOnLine` (0xa0c570) take nine numbers: the
  point, then a segment's start and end. The "line" is a segment (helpers 0x7b2010 and 0x7b0ed0): past an end
  the nearest point is that end, and a segment of no length is its start (`game/linepoint.h`). The boss's
  minions place themselves off the line from the boss to its target with them.

Tuning:
- `nTuning.CriticalRatingPerCritPercent()` is the same client function as `DefenseRatingPerPercent`
  (0xa06f40, registered under both names at 0xa07040), so the server binds it to the same answer.
- `nTuning.CrystalBonus()` (0xa06fa0) gives the first number of `CrystalTuning.CrystalTuning`, which the game
  file names `threeInARowBonusPercent` (INFERRED: that the record's first field is the file's first). Only
  the crystal scripts' tooltips read it.

Objects:
- `nGameObject.CompareIDs(a, b)` (0xa03d70): 1, -1 or 0 as the first id is greater, smaller or the same,
  compared unsigned. Two Scaldron copters use it to decide which helps the other.
- `nGameObject.GetAssetID(id)` (0xa08070): the object's 64-bit asset id as a decimal string, "0" for none.
- `nGameObject.IsVaporized(id)` (0xa02ac0): the combatant data's corpse state is 2. The server never sets
  that state, so it is false.
- `nGameObject.IsChanneling(id)` (0xa03200): the agent's current ability instance still holds its agent
  (instance +0x2c, which `ReleaseAgent` clears) and its definition is channelled (+0x154). The Citadel silence
  asks it and then binds the agent for a frame. Approximate: the server's `BindAgent` stops no cast, so the
  silence does not cut a channel short here; and a channel's own child thread counts as the cast while it lives.
- `nGameObject.SetOverrideMoveAnimationState(id, state)` and `ResetOverrideMoveAnimationState(id)` (0xa01f00,
  0xa02210) write the object's +0xc0, the animation it moves and idles with, which goes to clients as object
  field 12. `modifier_pull` sets it on what it drags.
- `nGameObject.SetOverlayAnimationState(id, state)` (0xa01810) sends the state as an overlay at rate 1
  (0xa1fdd0). The server sends nothing for state 0.
- `nGameObject.SetGravityForce(id, radius, force, forceForMover)` (0xa03670) writes the object's gravity
  component (below, "The gravity pull").
- `nGameObject.TriggerFalseCollision(id)` (0xa03700) tells a projectile it hit something that is no object,
  where it is now (its +0x298 part). The server ends the shot's flight as a hit on the ground and stops it.
  The Missile Tempest's support ability stops enemy shots with it. Approximate: a lobbed shot
  (`WaitForLobbedProjectile`) does not look at the flag and flies on.
- `nGameObject.GetTriggerOwner(volume)` (0xa03ea0): the object a script's trigger volume follows
  (`AttachTriggerVolume`), 0 for one that stays put. Only DNA_Follow asks, which the server does not run.
- `nGameObject.HasAbilityWithDescriptor(id, descriptors)` (0xa03930): whether any ability in the object's AI
  definition (each gambit of each phase) shares a bit with the descriptors (0x9ddd00). False for a hero.
- `nGameObject.GetDanceEmoteAnimationState(id)` (0xa02060): the noun's `danceEmoteAnimState`, 0 for none.
- `nGameObject.DNAPickup(dna, hero)` (0xa03fa0): empty in the client. INFERRED: the pickup the server
  already makes when a hero stands on DNA (`Instance::PickUpDna`), for a living hero. DNA_Follow is the DNA
  noun's own trigger script, which the server does not run, so nothing calls it in play yet.
- `nObjectManager.GetObjectsOfType(type or list)` (0xa10060): the ids of every object whose noun has one of
  the types, 516 at most. A hero waiting in the squad is left out, as for the server's other queries.

Physics and math (the server has no physics bodies and no ground):
- `nPhysics.ApplyImpulse` (0xa096a0) does nothing.
- `nPhysics.ForceClientUpdate(id)` (0xa00360) marks position, orientation and velocity to be sent again.
- `nPhysics.DistanceToTerrain(x, y, z, dx, dy, dz, most)` (0xa09830): the client gives the distance to the
  ground along the ray, and on a miss its last argument. The server always gives the miss. Approximate: the
  Citadel boss turret's beam does not stop at walls.
- `nMathUtil.GetQuaternionFromFacingAndPosition(fx, fy, fz, x, y, z)` (0xa0c3a0): the orientation that looks
  along the facing with the ground's normal as up. The server takes +Z as up. Approximate on slopes.

Players and threads:
- `nPlayer.GetHealthOfCreatureAtDeckIndex(player, place)` and `GetMaxHealthOfCreatureAtDeckIndex` (0xa05280,
  0xa05310): whole numbers; the deployed hero's from its object, another's from the squad data, 0 past the
  third place. A missing argument counts as 0, as in the client.
- `nPlayer.UnlockSecondCreature(player)` (0xa050c0) raises the player's count of open squad places
  (the client's mLockedDeckIndexMin) by one while it is 1 or less. The server opens every place from the
  start, so in play nothing changes; only the tutorial calls it.
- `nGameSimulator.IsGameSidekicking(player)` (0xa05d30 -> 0x9bf410): with more than one player in a chain
  game, a player at least 4 levels ahead of the game's level (the client's default at 0x1164b6c) is a
  sidekick. INFERRED: that the game's number counts levels as the progression does.
- `nThread.GetCurrentThreadID()` (0xa00120): a number for the calling cast. The server numbers a cast the
  first time it asks.
- `nBehaviorTree.GetTargetObjectID()` (0xa003d0): the behavior's target. INFERRED: the agent's best target,
  as the server's behaviors carry none. Only `Behavior_MoveToRange` asks, which the server does not run.

### The gravity pull (`GRAVITY_PULL`, off by default)

Read from the client: an object whose noun names a `gravityData` asset (noun +0x134, checked at 0xa233d2: the
Zelem gravity orb, the Scaldron sinkhole) gets a gravity component at object +0x2ec, made with the object
(0xa23380). Its three numbers are named in its reflection table (0xf9b950): `radius` (+8), `force` (+0xc) and
`forceForMover` (+0x10), all 0 at the start. `nGameObject.SetGravityForce` writes them and does nothing for an
object without the component. The scripts pass (their bytecode, not the garbled decompile) the radius (8 for
the orb, 10 for the sinkhole's well), the ranked projectile force (-200, -250, -300) and the ranked player
force (-2, -2.5, -3), and all zeros at their end. Nothing in the client reads the numbers back: no code
moves anything with them. A message carries them to clients (game message 0x41, wire id 0xC0, handler
0x53a450: the object id, a field mask, a float per set bit), and the client only stores what it gets. The
orb's and well's "wind" modifiers are effects only. So the pull was the original server's.

What Phylum does: it keeps the three numbers on objects whose noun has `gravityData`. With `GRAVITY_PULL`
true, each update every living deployed hero of another team within `radius` of such an object (centre to
centre, across the ground) is given an external velocity of |forceForMover| toward it (away for a positive
number). It is given again when the way to go has turned by about 10 degrees, when the speed has changed, or
when the hero's own walk has taken it off. A hero still moved by it is stopped when it leaves every radius,
the force is 0 again or the object is gone (`Instance::UpdateGravityPulls`, trace `GRAVITY force`, `pull`, `release`;
self-check `gravity-force-pulls-heroes-in-its-radius`).

INFERRED, all of the pull: that a negative number pulls in, that forceForMover is a speed in metres per
second with no falloff inside the radius, that only other teams' heroes are moved, and that an external
velocity is how to move them. Known to be approximate: the server does not follow an external velocity
(sync.md, "External velocity is not simulated"): each pull ends the hero's own walk on the server and on the
client, the server's copy of the hero stays where the pull began, and the release puts the hero back there
with a visible snap. So with it on a hero inside the radius cannot walk normally. It needs the server to
follow external velocities first. That is why it is off until it has
been seen in play at the Zelem boss (2-4). Not done: shots are not bent (`force`), and the 0xC0 message is not
sent (the client does nothing with it).

Not bound, with the reason:
- `nGameDirector.ActivateMinionSpawn` and `ActivateLieutenantSpawn` (0xa059b0, 0xa05a30, both into 0x9febc0):
  the enemy portals of the Scaldron boss (6-4) ask the director for a creature from a level config. Needs
  the director's pool by rank; not made yet.
- `nPlayer.PlayersRollForLoot`, `nGameSimulator.SetFirstLootPickedUp` (PickUpLoot), `nGameObject.PressSwitch`,
  `ToggleDoor`, `PickupObject`, `nGameSimulator.SendActionCancelMessage`: their scripts are not run by the
  server (it has its own loot pickup and its own walk into range), and no creature or level names them.
- `nGameObject.IntersectsLine` is only in the client's own script.

Self-checks: `mark-not-worth-xp-marks-one-object`, `line-functions-treat-the-line-as-a-segment`,
`shadow-boss-duplicate-is-marked`, `shadow-boss-minion-finds-its-place`, `script-functions-compare-and-read`,
`script-functions-move-and-overlay-animation`, `script-functions-gravity-collision-trigger-owner`,
`script-functions-objects-of-type`, `script-functions-tuning-terrain-facing`,
`script-functions-ability-descriptor-and-dance`, `is-channeling-follows-the-cast`,
`player-functions-deck-health-unlock-sidekick`, and `late-script-functions-follow-the-switch` for the switch;
doctests `linepoint_test.cpp`. The deck health check runs with the check's empty squad, so it compares 0 with 0.

## Creatures from scripts

Pets, drones, summons, clones and boss adds come from `nObjectManager.CreateCreature`. It reads its
arguments the way the client's own version does (`Darkspore.exe` 0xa0aa00):

`CreateCreature(noun, creatureId, x, y, z, [value, dx, dy, dz, extra])`

- `noun` is a noun name such as `NomadDrone.Noun`, or the id `nUtil.GetAsset` gives for one.
- `x, y, z` is where it appears. The new creature is shown to every client, and its passive starts.
- `dx, dy, dz` turns it to face that way. Which way the engine counts as forward is not known,
  so +Y is taken as forward (approximate, only how it looks).
- The return value is the new creature's id, or `kObjIDNone`. Scripts then give it an owner and team.

Not used yet:
- `creatureId`, which the client reads as a 64-bit number. Every hero script passes `"0"`.
- `value`, which the client only uses when it is not 0.
- `extra`, which the client only reads for a player's creature.

`nLocomotion.GetClosestSpawnPosition` gives back the position it is asked about. The game moves it to
the nearest free spot on the navigation mesh, which the server does not have yet (Stage 2).


## Trigger volumes

Auras, charges, healing zones, thin ice and fire walls use trigger volumes: a shape that calls a
script when something touches it. About 30 of the game's scripts make them through `nObjectManager`:

| Function | Arguments |
|---|---|
| `AttachTriggerVolume` | object, radius, enter, exit, stay. The sphere moves with the object. |
| `CreateTriggerVolume` | x, y, z, radius, enter, exit, stay. |
| `CreateTriggerVolumeBox` | x, y, z, width, length, height, facing x, y, z, enter, exit, stay. |
| `DetachTriggerVolume` | object, volume. Ends the volume. |
| `DestroyTriggerVolume` | volume. |

Each one returns the volume's handle, and enter, exit and stay may each be left out.

In the client a volume is a physics phantom, not a game object, so the server never sends one to a
client (`ScriptTriggerVolumes`). What the client does (`Darkspore.exe`):

- Enter runs once when an object starts touching the volume, exit once when it stops, and stay on
  each tick in between, but only when the script gave a stay function (0xa24f90, 0xa16810,
  0xa168a0, 0xa16960).
- Each one gets the volume's handle and the object's id (0xa15f00).
- Any object counts. The hero-only rules and "once only" are settings for triggers placed in a
  level, and scripts cannot set them (0xa16130, 0xa161d0).
- The true or false a callback returns only matters for those once-only triggers. A script volume
  ignores it, so an aura that turns a target down on the way in does not try again until the
  target leaves and comes back.
- Detaching or destroying a volume calls nothing: the client drops its functions first (0xa15d10).
- An object that leaves the world exits every volume it is in first (0xa270a0).
- The functions run in the script that made the volume, so they can still ask about its cast.

Approximate:
- A body is a sphere at the object's position, of half the width of its size class: 2.25 m for
  most bosses, 0.75 to 1 m for heroes. The physics used the creature's real collision shape.
  The footprint radius reaches the corner of that square, about 40% further, which let bosses
  touch volumes a metre early. Darkspin tests the centre point only, which would almost never
  meet the 0.1 m fire wall.
- The box sizes are half sizes, as physics box shapes take them. The firewall gives its scale as
  the length and 0.1 as the width and height.
- A volume skips the object it is attached to. The client's trigger code has no such check, so
  it would come from its physics, which cannot be read. Allies still count: an aura with no
  filter, such as the Zelem slow aura, slows them too, as its script asks.
- A volume goes when its object does. The client may keep it until the script detaches it.

## Jumps and slides

Charges, leaps, knockbacks and pulls move with `nLocomotion.JumpInDirection` and `SlideToPoint`,
then wait with `nThread.WaitForJumpComplete`. The client reads the jump as (`Darkspore.exe`
0xa09c50, 0xa15240):

`JumpInDirection(object, direction x, y, z, distance, speed, facing x, y, z, lowest, highest, range to highest)`

`SlideToPoint(object, x, y, z, speed)` is a jump to that point with no height.

The server builds a `JumpArc`, sends every client an `ObjectJump` packet so the client plays the
move itself, and moves its own copy of the object along the arc each tick without sending
positions. Both return true when the move starts. `WaitForJumpComplete` waits until it lands, and a
teleport or a stop ends a jump early.

Approximate:
- The client fits the jump to its navigation mesh, so it can stop short at a wall. The server has
  no mesh yet and always covers the whole distance (Stage 2).
- The height: it grows from the lowest to the highest as the distance reaches the range to the
  highest, on a parabola. The client's curve is not known; it only matters for where the server
  thinks the object is in the air.
- Before this, `JumpInDirection` read its direction as a position and teleported the object there.

## Players, walking and recent damage

- A player id is the player's slot, 0 to 3. `nPlayer.GetPlayerIds()` lists the slots in use (scripts
  walk it from 0 to its length - 1), `GetTotalNumberOfPlayers()` counts them,
  `GetPlayerControlledObjectID(player)` gives the deployed hero and `GetPlayerControlledObjects()`
  all of them. `GetPlayerIdForObject(id)` gives the slot of the player that controls the object, or
  0 for any other object, as the client does (`Darkspore.exe` 0xa04910).
  `IsOverdriveActive(player)` is true while the player's overdrive is charged.
- `nPlayer.LockCamera(player)` and `UnlockCamera(player)` set the player's `mLockCamera` flag, which
  the client reads (client 0xa05020, 0xa05070). Quantum Blink locks it while it blinks.
- `nThread.WaitForNearGoal(id, distance, fraction, timeout, giveUpIfNotCloser)` (client 0xa08d40)
  waits until the object's walk comes within distance of its goal and gives true, or gives false
  when the object is gone or the timeout (seconds, none when below 0) runs out. The server places a
  walking object on its goal at once, so `Locomotion` counts down the ground distance the client
  still walks, at the object's move speed. The fraction and the give-up flag are not used.
  Like the client's (it ends in `lua_yield`, 0x8f3fe0, and tests at the resume, 0xa08610), it always
  waits one game step (50 ms) before its first test, also for an object that is gone or already
  there. The client's scheduler (0x8f10c0, called once a sim update from 0x9bf1b0) wakes a waiting
  thread at most once a sim step. Repair (`ability_repair.lua`) and ConsumeCorpse loop on it with no
  other wait: one whose caster was removed spun inside one resume and froze the whole server. A wait
  of one Lua update (about 1 ms) was still too short: a ConsumeCorpse eater at a corpse it may not eat
  (fading, or eaten by enough others) stands at its goal, and its loop planned a walk, a stop and a
  turn some 1000 times a second. The client's sim step length is not known; 50 ms is the server's
  game step. Self-checks `near-goal-wait-always-yields`, `near-goal-loop-turns-once-a-step`.
- `nGameObject.GetRecentDamage(id, cap, seconds, includeAll)` (client 0xa03460, 0xa22cc0) adds up
  the damage the object took in the last seconds and stops at the cap. Like the client, the server
  keeps the last 1024 hits of the game (`RecentDamage`). The client leaves out some marked hits
  unless includeAll is true; what marks them is not known, so every hit counts.
- `nLocomotion.MoveToPointExact(id, x, y, z)` answers whether the script controls the agent, as the
  client does (0xa09dc0 pushes its control check 0x9ffa90): true once the walk is given, false for
  an object that is gone, cannot walk or was given a bad point. Agent control is not shared out on
  the server. Fear's `GoToPoint` (`template_modifier_fear.lua`) waits for the walk only on true. On
  nothing it planned a new walk every update: a feared mob stood at its first point, and each
  corpse Death's Embrace feared planned about 40 walks a server tick for 5 s.
- `nLocomotion.FindGoodMeleePosition(agent, target)` gives true and the spot touching the target on
  the agent's side (the two body radii apart). Approximate: the client picks it on its navigation
  mesh, away from other creatures.
- `nGameObject.GetModifiedMoveSpeed(id)` is the move speed with modifiers, in or out of combat.
- With no terrain, moving navmesh obstacles or physics on the server yet: `nLocomotion.GetTerrainHeight`
  gives the point's own height, `nGameObject.SetNavCollision` does nothing, `nPhysics.IsDynamic`
  is false (creatures have no moving physics body in the client either), and `AddPhysicsForObject`,
  `RemovePhysicsForObject` and `SetObjectAsCollidable` do nothing.
- `nObjectManager.GetObjectsInRadius_SortedByFurthestDistance` is the nearest-first list turned
  around.

## Overdrive (OVERDRIVE)

Built on 2026-11-30, not play-tested. The code is `game/overdrive.h` (the meter, pure, `tests/overdrive_test.cpp`),
`Player` (the three LabsPlayer fields) and `Instance::RequestOverdrive`, `StartOverdrive`, `UpdateOverdrive`.

What the client holds, and the server now follows:

- The meter is LabsPlayer field 10, mEnergyPoints (client player +0x123c). A player starts at 20 (0x9c33ed)
  and may start overdrive at 100 (0x1164ae8), when it is not locked (field 19, mbLockedOverdrive, +0x136c)
  and not running (field 11, mbIsCharged, +0x1244): CanUseOverdrive, 0x9c29f0. The HUD raises its own
  OverdriveReady when its copy of the meter allows it (0x4e29f0).
- The HUD's button (MaxisOverdrive.OnOverdriveClicked, 0x4e84f0) sends action command 6 with one byte and
  installs no request, so nothing is predicted and no reply is owed.
- `nPlayer.StartOverdrive(i)` (0xa04fd0 -> 0x9c34e0) sets the running flag; `nPlayer.IsOverdriveActive(i)`
  reads it (0x9c2a20); `nPlayer.UnlockOverdrive(i)` (0xa051be) clears the lock and fills the meter.
- ability_overdrive.lua ("Overdrive"): the hero stops and stands 0.4 s with overdrive_initiate, and
  StartOverdrive comes 0.3 s in. modifier_overdrive.lua ("OverdriveModifier"): half the damage taken, free
  casts, cooldowns 40% shorter, attack speed +20%, immunities, no swap; its tick ends when
  IsOverdriveActive is false.

INFERRED, the server's own choices, since the client has no code for them:

- Command 6 runs the Overdrive ability on the commanding hero (`OVERDRIVE request`), refused when the
  player may not (`OVERDRIVE refused ... energy= active= locked=`).
- StartOverdrive asks for OverdriveModifier on that hero and sends overdrive_start.ServerEventDef on it
  (`OVERDRIVE start ... modifier=`). The client's 0x9c34e0 does something with its deployed hero's
  modifiers after setting the flag; what was not read.
- The meter fills by kills counted for the player (its heroes' and their pets'): 3.3 each, times
  1 + the hero's OverdriveBuildup, so 25 kills from a fresh 20 (`OVERDRIVE ready`). 3.3 is the client's
  unnamed player float at +0x1240, set beside the 20; that it is the kill's share is a guess.
- It runs 15 s times 1 + OverdriveDuration, the meter draining from 100 to 0, then ends with
  overdrive_end.ServerEventDef (`OVERDRIVE end cause=ran out`), or at once when the hero dies. The HUD
  code reads the meter against 3.3 x (1 - OverdriveDuration) while it runs (0x4e2a3e, parameter
  0xb221faad), which the server's 100-to-0 drain does not match: what that parameter draws is not known.
- The lock: an account that has not beaten 2-1 (chain progression below 5) starts locked, and 2-1's
  tutorial job unlocks it with a full meter. `ABILITY_UNLOCKS` false opens it for everyone, and
  `OVERDRIVE_UNLOCKED` true does so without touching the ability unlocks (for testing before 2-1). The
  meter is kept through a chain; a running overdrive ends at a Continue.

`OVERDRIVE` false: an empty, unlocked meter that nothing moves and a button that does nothing, as before.

Self-checks: `overdrive-is-locked-until-its-tutorial`, `overdrive-button-starts-it-and-it-runs-out`,
`overdrive-meter-fills-by-kills`.

