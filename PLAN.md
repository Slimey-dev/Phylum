# Solo campaign plan

Goal: play the Darkspore campaign alone from start to finish, with working combat, enemies, bosses, loot and progression.

The result should play recognisably like the original. It cannot be exact, because EA's server code is gone. Where the game's files hold a rule, we use it. Where they do not, we reconstruct it from the client and from videos, and mark it as approximate.

Multiplayer, PvP and public hosting are out of scope.

## How we work

- Run the game's own scripts and data. Do not rewrite game rules that the files already contain.
- `scriptapi.cpp` only translates. Real behaviour goes in C++, in small classes with one job.
- Every change passes `verify.ps1`, which runs the build, unit tests, script check, flight tests and script contract check.
  On Linux, `scripts/linux/verify.sh` does the same: the build, `recap_tests`, and `recap_server --check-scripts`
  in a temporary folder with `AI_MOBS` false (with mob AI on, some checks fail spuriously). The check exits 0;
  139 or 134 is a crash. The contract step needs `--listing`.
- Add tests with new logic. The game is for judging look and feel, not routine checks.
- Name server crashes from dumps and the linker map. Do not guess.
- Never add game files to the repository.
- Commit small steps as `feat(scope):` or `fix(scope):`.

## Where we are

| Area | State |
| --- | --- |
| Original script bytecode on Lua 5.1 | Done |
| Script adapter | Working, some placeholders remain |
| Ability scripts registered | 479 |
| Modifier scripts started by the check | 770 started, 211 fail on engine functions the server lacks (mostly level and objective ones) |
| Abilities passing the self-check | 349 of 476; hero sweep 112 of 115 (the 3 left are the Verdanth boss, which the sweep cannot set up; 2026-11-08) |
| Basic attacks in play | Working |
| Client crash while loading a level | Believed fixed (hero matrix), being tested by hand |
| Client crash on the vote screen | Not seen since the hero matrix fix: two play tests went through a real LevelComplete, the vote and Cash Out (base4's vote bytes). The vote after a win in the client's own layout (`CHAIN_CONTINUE`, off by default) is new and not yet play-tested |
| Linux (Arch, Proton) | Working: builds, `scripts/linux/install.sh` and `play.sh`, windowed only |
| Level 1-1 | Loads; teleporters work; the AI director spawns its enemies, its hordes and its boss fight (`docs/director.md`); played to its end with the boss horde and captain (2026-11-28); the server picks its variant markersets as the client does, so every run has Smart_Objects_2, Obelisk_2, AI_SpikeB2c and Ai_Horde_1, and its 25 machines stand beside the island plates (round 5, `MARKERSET_CLIENT_ROLL`, `LEVEL_DESTRUCTIBLES`; they cannot break yet; not play-tested, `docs/level-objects.md`) |
| Enemy AI | v1 brain ported from the client, behind `AI_MOBS` (`docs/ai.md`); not yet play-tested |
| Server and client agreeing on positions | NPCs are walked on the server along the level's navmesh and streamed as retail did; each player's hero is walked on the server between its commands as its client walks it (`HERO_WALK`, on), with pursuits, server moves on the mesh and closed horde doors cutting walks (stage 2a, `docs/sync.md`); hero actions follow the client's prediction (steps, busy window, held requests, releases); all play test pending |
| Campaign flow | The game's 72-level chain table; Continue at the vote plays the next chain level in the same game (`CHAIN_CONTINUE`, off by default; checked 1-1 -> 1-2 -> 1-3 -> 1-4 in the harness; 1-1 -> 1-2 played on the real client in run 2 of 2026-11-29, 1-2 not finished then); every level 1-24, the tutorial and 25/48/72 load and start in the harness; the between-levels vote cashes out at its countdown; new accounts start at 1-1; a won level's Cash Out raises the account's chain_progression, so the MapRoom offers the next level (`SAVE_PROGRESSION`, on; not play-tested); a level started from the MapRoom has its own vote before the run (`PRE_RUN_VOTE_FROM_LEVEL`, on); a quit after a Continue keeps the levels won (`SAVE_PROGRESSION_AT_LEAVE`, on); a game its last player left goes, so a second mission in one server run is a fresh game (`GAME_REMOVE_WHEN_EMPTY`, on; round 5) (`docs/campaign.md`). Turn on with `CHAIN_CONTINUE` true |
| Loot and rewards | The cash-out comes from the game's loot rules (one item per planet completed, DNA collected from kills, XP earned) and is saved to the account at Cash Out with the run's highest won level as chain_progression, after a never-overwritten `.pre-loot` copy (`LOOT_REWARDS`, `SAVE_REWARDS`, `SAVE_PROGRESSION`, on); in-level DNA, item and crystal drops behind `LOOT_DROPS` (off); not play-tested (`docs/loot.md`) |
| Objectives and the level's end | The game's objective scripts run, with the client's packets; once 1-1's boss fight ends RETURN TO SHIP is the way out (the exit circle only with `EXIT_CIRCLE`), then LevelComplete and the vote; a dead squad gets Game Over (`docs/objectives.md`); RETURN TO SHIP play-tested on 2026-11-28; the level end with the exit circle off is new and not yet play-tested |

## Stage 1: Combat foundation

Make every hero's abilities work.

- [x] Log calls to functions the adapter does not have
- [ ] Find the cause of the load crash, starting with the data sent at login
- [x] Build `ModifierManager`, proven first on one simple effect such as a slow
- [x] Work out the `ModifierCreated`, `ModifierUpdated` and `ModifierDeleted` packets
- [x] Implement `AddAttributeModifier` and the `nModifier` functions (see `docs/modifiers.md` for what is still approximate)
- [x] Send modifiers the ability events beyond stacking, such as `TookDamage` and `DealtDamage`
- [x] Start hero and mob passive modifiers
- [x] Stop a modifier's child threads when it ends, which `modifier_cryosboss_passive` needs
- [x] Check whether stat changes made by abilities stick after an interrupted cast (they end with the cast, even if Deactivate fails)
- [x] Clear a pooled Lua thread's old cast context, so a reused thread cannot read it
- [x] Reconstruct how attribute changes combine (the order is approximate, see `docs/modifiers.md`)
- [x] Fix projectile abilities (see `docs/projectiles.md` for what is still approximate)
- [x] Implement `CreateThreadForObject` and the remaining `nAbility` functions (only `GetWarmupAnimation` is left, used once)
- [x] Work out `TransformVector`, and replace adapter placeholders such as `IsPet` (the client has no `IsPet`: a creature owned by a creature)
- [x] Apply cooldowns and mana from scripts, instead of the fixed reply cooldown
- [x] Apply armour, resistances and damage types in `TakeDamage` (see `docs/damage.md` for what is still approximate)
- [x] Build hero stats as the client does: class base and primary stat shares, and the weapon's damage range (part stats and stat caps wait for equipping, see `docs/damage.md`)
- [x] Raise the remaining ability events, such as `Dodged`, `NearbyDeath` and `UsedAbility` (still unsent: `ModifierInstanceAdded`/`Removed`, `BreakRoot`, `StartedNewAction`, `InterruptModifier`, `PlayerSwap`, `NearbyDamage`, `LostModifierOfType`, `Incorporeal`; `CrystalBonus` in stage 5)

Done when: every hero's abilities run in play, effects apply and expire, and loading is reliable.

## Stage 2: A level that fights back

Make one level, 1-1, play properly.

- [x] Spawn every enemy from the level's marker sets, removing the temporary one per group limit:
      the director's wander points and spikes, its hordes and the boss fight (docs/director.md)
- [ ] Build level triggers (spawn, teleporter, checkpoint) on `TriggerArea` and `TriggerOccupancy`, with the hero-only modes, once-only and dwell time the client keeps (see `docs/abilities.md`), then remove the old `TriggerVolume` object class
      (security teleporters work through the game's own script; horde and boss triggers and the horde gates are
      `LevelTriggers`; tunnel teleporters and checkpoint triggers remain)
- [x] Read how `aidefinition` and `phase` data drive enemies (the client holds the threat list, target choice,
      perception and the behavior tree; only the think loop, damage threat and leashing were server-only)
- [ ] Build the enemy AI: aggro, movement and using abilities
  - [x] The dead stay dead: no thinking, no heals that do not resurrect, bodies go after a while
  - [x] v1: the client's threat list and best target, perception, the behavior tree
        (pre-aggro hiding and the beam-in, first aggro and alert, combat idle, one action at a time),
        combat state on the blackboard, behaviors that keep their data between steps, gambits that keep
        a target, `shouldPursue`, the missing script functions, and the repaired `aggroType`
        (play-test pending; gaps in `docs/ai.md`)
  - [x] Spawn aggro: horde and boss spawns give every hero 5 threat, as ActivateMinionSpawn does (0x9febc0);
        wander and spike spawns get theirs from perception
  - [x] `GetNPCRank` from the class's `npcRank` (1 to 3; the 1-1 captain is 3)
  - [ ] Combat idle 2, `targetTooFar` and the AI node cooldowns; node conditions and phase changes
  - [ ] Basic attacks with no script give no damage threat (`Instance::WeaponAttack` has no snapshot)
  - [ ] Respect crowd control (stun, sleep, fear, abilities that bind their agent); `Immobilized`
        already holds a walk and the chase (stage 2a review fixes)
  - [ ] Line of sight before casting (`Ability::IsAbleToHit`)
  - [ ] Ability ranks for NPCs by NPC rank and difficulty, instead of rank 1
  - [ ] `deathAbility`, and the real corpse time: the 10 s corpse removal ignores `SetDeathTimer` and
        cuts `nBehavior_Death`'s fade short
  - [ ] Threat from healing, and what to do when heroes run away (the data never leashes 1-1's enemies)
  - [ ] Check the think cadence (the blackboard hints at a staggered 500 ms)
  - [ ] NomadDrone: placed at its owner and moved by `OrbitOwner`
  - [ ] Turn `AI_MOBS` on by default once the above is solid
- [ ] Director, the rest (see `docs/director.md`)
  - [x] Hordes: HordeTrigger, waves (`HordeDifficultyWave`), the gate teleporters and doors
  - [ ] Place the hordes' and the boss arena's waves as the director's spawns are placed (0x9fb180,
        `DirectorSpawner::Place`, ScatterSpawn on the mesh): `LevelEncounters::SpawnWave` still puts each
        member within 2 m of its spawner with no mesh, so one can start off the mesh or in a prop
        (INFERRED that native horde spawns went through SpawnCreature's placement too). The check level
        builds no director and has no mesh during the horde check, so the self-check cannot see it; in a
        play test, look at each `HORDE wave=` member's first NAV line (`route=offmesh`, or a walk that
        steps onto the mesh first)
  - [x] The boss, and the boss arena's horde spawners (1-1: its captain with the last wave, after the
        tutorial job's ActivateHordeSpawn); the fight's end ends the level (`Instance::OnBossDefeated`)
  - [ ] Play-test a horde (with `MARKERSET_CLIENT_ROLL` on every 1-1 run has Ai_Horde_1; with it off
        `DIRECTOR_FORCE_MARKERSETS` = `zelems_1_Ai_Horde_1.Markerset`) and the boss arena:
        the doors' turn and look, the banners, waves, the gate's slide back, RETURN TO SHIP 2 s after the
        last kill, then the beam-out and the vote (the boss arena was played on 2026-11-28); then the INFERRED pacing (one group per wave,
        budget 55, banners on the first and last wave)
  - [x] Play-test that the captain shows (2026-11-28 evening: object 582, killed, the level ended): the chain vote before 1-1 now preloads it in its boss slot
        (it is no marker's noun). Watch for `BOSS spawn ... noun=ZelemSpecialHaster_Captain.Noun` with no
        Illust at the boss marker, no health bar, or a hero that cannot target it. The fight waits for
        the captain's death and has no fallback, so then nothing ends the level (only `TEST_EXIT_OPEN`);
        a timeout that removes an untouched leader would be the next step. If the vote before 1-1 now
        crashes at 0x4F4146 (the preload, 0x503e80), the new boss slot is the cause: put
        `ZelemBoss.Noun` back in `ChainVoteData`'s constructor
  - [ ] Captains and elites: captains are built (CaptainCreate, `MakeElite` gives the class's affixes);
        the elite rolls (`EliteNPCGlobals`) and EliteCreate remain
  - [x] Pick markerset variants with the client's seed (0x9d6340, `MARKERSET_CLIENT_ROLL`, default on,
        docs/level-objects.md): the server makes the client's roll from GamePrepareForStart's seed and mask,
        so obelisks, spikes, hordes and the machines are those of the variants the client draws. 1-1 always
        loads AI_SpikeB2c, Obelisk_2, Smart_Objects_2 and Ai_Horde_1 (so 1-1 now always has its first
        horde). Reproduced from a reading of 0x9d6340 and checked against the client's own assets for every
        level (notes5/machines/roll_all.txt); not yet seen in game (round 5)
  - [ ] Play test (docs/level-objects.md, "Play test and rollbacks"): the plate 12.7 m east of the boss pad
        at (184, 559) (Smart_Objects_2's only) now has a tall glowing machine; so has the design plate 13.6 m
        east of the pad at (556, -38). An empty plate, or a machine standing alone with no plate, means the
        roll is wrong: `MARKERSET_CLIENT_ROLL` false gives the old server roll and leaves only the design
        set's 6 machines (the destructibles follow the client's draw, `Instance::ClientDrawnMarkersets`,
        never the server's own pick); `LEVEL_DESTRUCTIBLES` false as well removes them all. A client crash or
        error at level start right after the ObjectCreates means the destructibles (`LEVEL_DESTRUCTIBLES`
        false). Expected while they cannot break: a far click walks the hero over and swings at nothing,
        ranged shots pass through, a full health bar that never drops may show (the client's placeholder
        100, 0x9d8e60), heroes walk through them. After Continue to 1-2 its 39 machines show only that
        destructibles are made (1-2's Smart_Objects sets have no plates)
  - [ ] Every 1-1 run now has Ai_Horde_1 (rarely played). A wave member stuck in a prop or off the mesh
        would keep its doors shut (the next wave waits for every creature, no timeout; the placement item
        above). Narrow rollback that keeps the roll and the machines: `DIRECTOR_FORCE_MARKERSETS` =
        `zelems_1_Ai_Horde_4.Markerset` (the empty variant)
  - [x] Tier 2 and 3 enemies: hash-named nouns and classes are found by name
  - [ ] The repeat-visit enemy pool (planet and element configs) and planet agents in spikes
  - [x] `DirectorState` (0x8B) for the horde and boss HUD, one sender for the hordes, the fight and the
        boss's death
  - [x] `nGameDirector.GetKillPercent` (0x9fb070) over the wander and spike spawns, horde and boss
        creatures left out (`KillTally`)
  - [ ] Survivor hordes (0x9faeb0), and the boss levels' own encounters (ZelemBoss: `FirstAggro_ZelemBoss` needs
        `nGameSimulator.StartCinematic`)
  - [x] Difficulty scaling of enemy health and damage (`NpcScaling`, `ENEMY_SCALING`, `docs/damage.md`):
        health as the client's 0x9e2d20, NPC heals as 0x9e5d10, hits by DamagePercentIncrease
        (INFERRED). A snapshot keeps its source player as 0x9e3140 does, so a hero's pets are not
        scaled. Spike budgets do not read DifficultyTuning (its client readers are 0x9e1eb0,
        0x9e2430, 0x9e2d20 and 0x9e5a20)
    - [ ] Open: the damage table per player count (IgnorePlayerCount exists), and what writes the star
          level (game+0xc). `nGameObject.HealDamage` with fewer than 6 arguments scales in the client
          (0xa026bc), not here. A pet's heal gets the primary stat term in the client (0x9e53d0), not here
- [ ] Use `directortuning` and `difficultytuning` for pacing and scaling (the exported DirectorTuning
      is misnamed: it holds OrbDifficultyScale and HordeDifficultyWave, read by `DirectorTuning`, whose
      waves the hordes use; the health and damage tables are in DifficultyTuning)
- [x] Hero death, squad swapping and level failure (`docs/objectives.md`; play-test pending): swaps refused
      as the client refuses them, a dead hero's body does not beam out (nor is it deleted by a critical
      killing blow, as a mob's is), Game Over (ChainGame 1) when the
      whole squad is dead, `nPlayer.PickUpResurrectOrb`
  - [ ] Trace whether the client sends a swap while its hero is dead; drop the 10 s fallback swap if it does
  - [ ] What the server did after a squad wipe besides ChainGame 1 (timing, loot, the GameOver server event)
  - [ ] Swap cooldowns: the client refuses a slot whose deploy deadline is ahead, which the server never sets
- [x] Health obelisks and orb drops (`docs/orbs.md`, behind `ORB_DROPS`; play-test pending): an enemy's
      death and a health obelisk's touch drop orbs by the client's rule (0x9ce140: challengeValue times
      OrbDifficultyScale, one Below(100) roll per 100 points; health or mana weighted by how hurt the
      squads are, 0x9fb360; a resurrect orb in place of a health orb by 0x9faf90, at most 3), with the
      director prop file's tuning; a hero walking into a health or mana orb picks it up; a resurrect orb
      is touched and brings the first dead hero back with 50 %; dropped orbs go after 30 s. A health or
      mana orb is picked up when a hero enters its box (onEnter Orb_Pickup), not while it stays inside
  - [ ] Which deaths the server counted toward ResurrectOrbKilled (INFERRED: every enemy with an NPC
        class that is not a pet; hordes, captains and the boss included)
  - [ ] Whether dropDelay defers the drop (0x9ce8d0 stores a combatant's drop; every 1-1 class has 0)
  - [ ] The lob from the drop point to the landing point (0xa2ef00, 2.5 m high, 0.5 s): the orbs are put
        where they land; also the ring's start angle and shuffle (0x9cbde0, 0x9cbb60)
  - [ ] The drop for classes with no dropType list (INFERRED: every type) and the catalyst, loot and
        DNA parts of 0x9ce140; `nGameObject.DropStuffForObject` without types means every type in the
        client (0xa035e0), but no game script calls it so, and the binding still gives none
  - [ ] Read the director prop file (0x3b01d7f6) instead of constants
  - [ ] Whether health and mana orbs heal the whole group, how much (INFERRED: 10 % of the maximum,
        the client never reads HealthOrbPercentage), and whether a full hero leaves the orb
  - [ ] Whether the client times out orbs by itself at their noun lifetime
- [ ] Replace placeholder enemy hit reactions

Done when: 1-1 has its full enemy population, enemies fight back, and you can win or lose.

## Stage 2a: Server and client agree

Enemies shoot at empty spots, the hero attacks an enemy where the server does not have it and the
body snaps elsewhere on death, and the hero's attacks and animations feel out of step. The causes
are in [docs/sync.md](docs/sync.md), with evidence and the client addresses involved. In short:
the server spins chase goals around the hero, places NPCs on their goal at once, turns every stop
into a teleport, and tells the client's hero predictions the wrong things. The first three items
are small and need no navmesh.

NPC movement:
- [x] Stop the Pursue spin: mobs follow native MoveToRange (straight at the target, stopping both
      footprints plus the range short: the shipped GetAdjustedRange is the identity), summons keep a
      slot whose bearing is chosen once per target; resent only when the target moved at least 0.75
      units, at most every 250 ms (`game/pursuit.*`)
- [x] Stop without teleporting: 0x91 with flags 0x20 at the current position for stops, deaths and
      behavior exits; 0x90 only for real relocations (heroes keep 0x90). Fixes the corpse snap that the
      "dead stay dead" change made happen on every death.
- [x] Walk NPCs on the server (tracked walk like heroes, real elapsed time, speed re-read each tick),
      and have casts, reach and hits read the walked position
- [x] Send policy: one 0x91 per walk, then 0x95 updates only (the 0.75 s lookahead); no ObjectUpdate
      positions while walking (`game/walksends.*`)
- [x] Deliver NPC turns (0x91 flags 0x42 with facing and target point, 0x102 at a target, and a 0x95
      at the NPC so its client stops there)
- [ ] Simulate external velocity (knockbacks), ending in a stop rather than a teleport
- [x] Send attributes 11, 12 and 48 in mob creates (they already went with the create's attribute
      update; checked); mobs are InCombat while the brain has an aggroed best target (CombatSpeed)
- [x] MoveToObject walks keep after a moving target, as the retail mover re-pathed to it every frame:
      a walk with a target id (not 0x100) is re-planned every 0.2-0.3 s while it goes on, once the
      target moved 0.5 units, with no new 0x91 (`Instance::UpdateWalkers`)
- [ ] A walk after an object that has arrived starts again when the object moves on (retail kept
      following; the server waits for the behavior to ask again)
- [ ] Play-test the new NPC walks and measure them with `scripts/npc_sync.py`. The self-checks run
      AI::Pursue only for a pet; a mob's pursuit is checked by driving Pursuit and MoveObject as
      AI::Pursue does, since the brain only runs with AI_MOBS on
- [ ] Turn the server's NPC facing toward the target during MoveToPointWhileFacingTarget walks
      (its clients do; the server keeps the old orientation)
- [x] Review fixes (2026-11-28, docs/sync.md "NPC movement now"): Immobilized holds a walk and the
      chase (0x9ea1a0 -> 0x9e4a90); a pursuit is sent again when its walk ended short of the goal or
      the distance changed, and holds a goal the mesh cannot take it closer to; the reach is the range
      unchanged, in 3D; no walk moves during a jump (one asked for in the air starts at the landing),
      a jump records 0x004 and the landing spot goes as a 0x95; Lua redirects, turns, stops and jumps
      catch the walk up to now; TurnToFace and MoveToPointWhileFacingTarget refuse NaN; a goal more
      than 10 m from the island ends at its closest spot; MoveToPointWithinRange really waits
      (yielding, 0xa09fd0 / 0xa08740); a walker with no speed stays put and is not walked up; an NPC's
      TeleportAndFace turns it
- [ ] Send a walk's 0x91 reliably, or once more about a second into the walk: the 0x91 and 0x95 go
      UNRELIABLE_WITH_ACK_RECEIPT with the receipts unread (only ActionCommandResponse and the level's
      one-shot state, `RakNet::StateReliability`, go reliably), and with one 0x91 per walk a lost one
      leaves that client's NPC stopped (flags 0x020 still) for the whole walk; the old stream of 0x91s
      repaired a loss within 250 ms. (They go UNRELIABLE now; RakNet 3.902 never answers
      UNRELIABLE_WITH_ACK_RECEIPT, evening play test of 2026-11-28.) Also the end 0x95. `Server::Send` takes a reliability now
- [ ] A player who joins after NPCs exist gets no ObjectCreate for them (SendObjectCreate returns for
      anything already Created; pre-existing), so their walks name ids that client drops. A per-client
      create must also send the current command (0x91) and a 0x95, which WalkSends counts as sent
- [ ] nLocomotion.MoveToPointWhileFacingTarget is reached through nLocomotion's fallback to the C++
      table, which takes (object, vec3, target), while the scripts pass (id, x, y, z, target)
      (Behavior_SmallStrafe, ability_strafe, ...): add it to the vector wrappers in scriptapi.cpp (read
      from the code, not run)
- [ ] Pursue from the walker's spot on a slope: the goal counts the height between agent and target
      as it is now, not at the walk's end, so a mob on a slope may stop out of reach until the next
      resend (the arrived-short resend closes it; not measured)
- [ ] What the client's mover does with a goal more than 10 m from its island (the server now ends
      the walk at the island's closest spot; INFERRED)

Hero actions (`game/heroaction.*`, docs/sync.md "Hero actions now"):
- [x] Swing step: the cast plays the step in the command's userData and the reply carries the next one,
      as native 0x9de510 picks them
- [x] SetAnimationState gate = the request's sync byte for the cast's PlayAnimationSequence; a basic's
      animations carry the attack-speed rate 1 + AttackSpeedScale (the native value, not 1 / it)
- [x] Real busy window in the type-1 reply (commit at the step's release as native 0x9e0ae0, cooldown end
      after the hit for a manual cooldown), a type-4 release when the cast lets go of the hero (its end,
      or ReleaseAgent), and the FaceCast pose right after the reply
- [x] A basic sent early is held until the busy window and the cooldown are over, so the server answers
      when the client predicts it
- [x] Don't echo a player's own Movement back to them
- [x] Multiplayer: send other players a hero's 0x95 partial goal too (heroes count as steered, so
      other clients walk them toward a partial goal they were never sent). It is the move's goal: the
      server does not walk heroes, so it has no lookahead to send
- [x] Ignore hero positions from client commands sent before a server move (`inputSyncStamp`; only
      older stamps, traced as STALE; check in play that it fires after teleports). A stale command has
      the stamp sent again: the client learns it only from the ObjectUpdate after the teleport (field
      2; ObjectTeleport 0x5392f0 leaves hero+0x58 alone), and one lost update left every later command
      stale and the hero's server position at the teleporter for the rest of the level. In play, a run
      of STALE lines longer than a round trip after a teleport means the client does not take it
- [x] Cancel (type 10) releases a held input instead of killing a running swing: the client sends it
      (sync 0) when a held or repeating basic ends (0x4dfb20) and changes nothing for it (0x4e5b90); the
      server answers the held basic and forgets the chase. Check in play with the ACTION lines
- [x] Reply field +8 = ability index; cast and animation timestamps from the real clock
- [x] Review fixes after the merge with the level work (2026-11-28): touches and pickups (types 11
      and 9), which the client predicts as requests and was left busy by for up to 3 s, are answered
      (`Server::AnswerInteraction`: an obelisk's touch accepted with its ability and let go by its cast,
      a pickup accepted and let go at once, a touch of nothing refused); a request for a hero that is
      not the deployed one or is out of the world (swapped out, beamed out by RETURN TO SHIP or the
      exit) is refused, fresh or held, instead of casting the deployed hero's ability on the hidden one
- [ ] Play-test touches: `ACTION command type=11`, then `reply=1` with the obelisk's ability (commit
      +600) and `reply=4 cause=ReleaseAgent` about 1.4 s later, the hero free to move in between. Watch
      whether a touch comes from out of reach (an INTERACT with the hero far from the obelisk, or a second
      type 11 for it on arrival): the client then pursues by itself (0x4e54d0 answers 3 for shouldPursue),
      the server casts at once with no range check and its type 1 ends the client's pursuit (case 1 clears
      +0x34); `PursueBeforeCast`'s type 8 would be the fix. Also whether a pickup's type 1 and type 4 keep
      the pickup animation, and whether type 9 and 11 commands come while the hero is busy
- [ ] Play-test the hero actions: ACTION lines (`grep ACTION script-live.txt`): what type 10 comes with,
      held requests answered within a tick of their predicted time, no REFUSED between held swings,
      reply=4 `early=` only for cut casts; and whether a swing still changes variant or restarts on screen
- [ ] Hold an active sent early during its own cooldown as a basic is: the client sends one up to 1 s
      before its cooldown ends (0x4df1f0, 0x4deb10), and the server rejects it, so the click is lost (one
      sent during the busy window is held now; native 0x9e0660 answers 2, read as a hold, for a cooldown
      with 1 s or less left)
- [ ] Reset the swing step after idle as native does (agent+0x9c, time at +0xa0; reply type 0x10 sets the
      client's step to 0, 0x4dee00); where native resets it is not found
- [ ] The global cooldown in the reply (+0x28, native agent+0x230) is still sent as the start
- [x] The ability definition's +0x154/+0x158 are `channelled` and `minimumChannelTimeMs` (default 1500,
      field table 0xf895d0). For a channel the client sends requests unpredicted from 400 ms on and
      predicts basics and takes moves from start + minimumChannelTimeMs (0x4de940, 0x4dec20); the
      server's hold ends there too (`HeroAction::FreeAt`), not at the channel's commit
- [x] Review fixes (2026-11-28, docs/sync.md "Hero actions now"): every ActionCommandResponse goes
      reliable and ordered (a lost type 4 locked Quantum Blink's hero for its 1000 s commit); a manual
      request's cast that ends unpaid sends the cooldown it really has (none), not the reply's; an
      active or squad ability sent during the busy window is held as a basic is (the squad in its own
      slot, answered after the hero's own); a type 10 answers a held request the server can already
      answer instead of dropping it; SetAnimationState inside a basic takes the cast's agent's attack
      speed, on the cast's own thread only (0xa01670)
- [ ] Held answers race the client's prediction: the reply of a held request reaches the client about
      when it predicts the request, and when the reply wins (0x4dee10 takes it unpredicted) 0x53a1f0 may
      skip its animation if its state is the last predicted one (+0x30) while the last clip still plays,
      so a held chain could show every n-th swing without its animation (native likely had the same race).
      Check in play on a held Sentinel or Missile Tempest chain; if it shows, answer held requests a
      frame or two after they are ready
- [ ] A channel the hero leaves after its minimum time (a basic or a move) plays on on the server unless
      its script ends on StartedNewAction (Missile Tempest's does not), while the client shows the hero
      doing something else. Whether native ended it is not known (0x9e1540 queues a brain action,
      0xa20c30); watch Missile Tempest and Voodoo Tempest in play
- [ ] A cast whose thread never ends keeps the client busy until its commit (Quantum Blink 1000 s, the
      charges 100 s), as native would: in the play test look for reply=1 lines with no reply=4
- [ ] A type 10 in the up to 50 ms where a held basic's cooldown is over by the real clock but not by the
      50 ms game clock still drops a request the client may have predicted (LAN only)
- [ ] A request sent before the previous reply arrived (high latency) carries the old step while the client
      predicts it with the new one: the step from the server's own last reply would match then

Navmesh:
- [x] Extract `<level>!<level>.bfx` (Levels.package type 0x1999AE0B) and NavPowerTuning radii
      (`scripts/navmesh_extract.py`, run by install.sh)
- [x] Port darkspin's BFX parser, projection, path search and funnel (`game/navmesh.*`, credited in
      LICENSES.md); layer from footprint radius
- [x] Load the level's mesh in `Level::Load` and hand it to the instance (`Instance::GetNavMesh`)
- [x] Walk NPCs along mesh corners and stream the 0.75 s lookahead partial goal, as retail did:
      `PlanWalk` (`game/navigation.*`) plans once per goal on the footprint's layer, WalkTimer walks the
      corners, and the lookahead is 0x9e9770's (next two corners, each leg from its start). Straight
      line, traced as NAV, without a mesh or with the walker more than 10 m off it; a goal further from
      the walker's island ends at the island's closest spot
- [x] Back nLocomotion GetClosestPosition, GetClosestPositionFromPoint, IsPositionReachable,
      GetClosestReachablePosition, FindBallRollPosition, WalkingDistance (new) and the director spawn
      scatter (client 0x9fb180, `ScatterSpawn`) with the mesh
- [ ] Play-test on a level with a mesh: NAV routes in `scripts/npc_sync.py` (how many walks fell back
      to the straight line, and why) and the server-client distance around obstacles
- [ ] The spawn scatter's physics check (0x9fb180 drops a try whose box is blocked); the server has
      no physics, so a spawn can land on a prop
- [ ] GetPositionWithinRangeOfObject tries up to 20 points for ground in the client (0xa0dbe0); it
      could keep the first on the mesh. GetClosestSpawnPosition, FindGoodMeleePosition and
      DistanceToObstacle (0xa0a6e0) on the mesh; IsPositionReachableExact (0xa0a4d0) is not decompiled
- [x] Server-walked hero moves (charges, fears) along the mesh, re-planned after a moving target and past
      the 15 m window, slides and knockbacks landing on the mesh (`HERO_MESH_MOVES`, `HERO_MOVE_REPLAN`);
      every command's stamp checked against the server's hero (DRIFT, DRIFTSUM; refusal only with
      `HERO_POSITION_ENFORCE`, off). Overnight 2026-11-28/29, see "Hero positions" below
- [x] Closed horde doors cut hero walks, server moves on heroes and NPC walks (`game/pathcut.*`,
      `NPC_DOOR_CUT`; the door's shape, the noun's cSPBoundingBox times its scale, is INFERRED)
- [ ] Barricades as dynamic obstacles: later levels use PHYS_design_object_block_3x3 (1607 markers in 66
      sets), rocks, trees and pet cages, which the client routes around and the server's hero and NPC
      walks do not (list in notes4/positions/research-data/blockers.txt). Make them GroundBoxes like the
      horde doors before those levels are played, or turn `HERO_WALK` off there. Door cuts ignore height: 1-1's upper floor
      (z about 33) lies over the Horde_1 north doors (z 10); INFERRED harmless, as its mobs stay idle until
      the hero gets there after the arena (docs/sync.md). A height test is not built
- Teleporter links between mesh islands: not built, by decision (a teleport raises the input-sync stamp,
  so the drift check needs none, and nothing else uses them yet)

Hero positions (positions track, overnight 2026-11-28/29; docs/sync.md "Hero walks now"):
- [x] The server walks each player's hero between its commands from each command's stamp along the
      navmesh at the hero's live speed, in the client's 15 m window, re-planned every 250 ms (INFERRED),
      simulated only (`HERO_WALK`, on). Every current stamp re-anchors the hero. Pads, the exit circle,
      triggers, orbs, ranges and the AI now see the hero where it is (the evening play test's exit circle
      had it 11 m off)
- [x] Requests end, keep or turn a walk into a pursuit as the client's own prediction does (0x4d5a90 on
      0x4e54d0's result, in the client's check order: cooldown, mana, Silence, range,
      faceTargetOnCreate, busy); a copy of an accepted sync is predicted again (the gate byte moves only
      at the type 1, 0x4d64d0 case 1); HREQ traces each decision
- [x] Pursuits (`HERO_PURSUIT_WALK`, on): result 3 walks to footprints + 0.9 x the bare ranked range
      (0xa149c0, 0x9dddc0); a reply 8 re-aims only while a result 1 waits in the client's in-range slot
- [x] Stop flag 0x020, death, swap, teleport, undeploy, beam-out and level start end a walk; a knockback
      resumes it from the landing; a walk the mesh cannot place or path is held (HWALK end=nomesh), and so
      is one on a level with no loaded mesh unless `HERO_WALK_WITHOUT_MESH`
- [x] `HERO_VELOCITY` (on): GetLinearVelocity gives a hero's walk velocity for leadTarget (INFERRED
      meaning); NPCs more than 0.25 m inside a closed door's box walk out (INFERRED)
- [x] Log-only traces DRIFT, DRIFTSUM, HPOS, HNAV, HWALK, HLAND, HREQ, HMOVE, HJUMP (docs/sync.md)
- [ ] Play-test hero walks on 1-1 (checklist in "Overnight work of 2026-11-28/29" below). Fallback for
      base4 movement: `HERO_WALK`, `HERO_PURSUIT_WALK`, `HERO_MESH_MOVES`, `HERO_MOVE_REPLAN`,
      `HERO_VELOCITY` and `NPC_DOOR_CUT` all false
- [ ] HeroWalker itself (Rebase, Walk, OnRequest, Update, UpdateServerMoves, OnPursuit's slot) has no
      unit test with a stub Instance; the self-checks and key-off proof runs are its regression proof
- [ ] An arrived walk resumes on a stamp more than 0.5 m short of its end, even when the client's hero
      stopped elsewhere, which could walk a still hero onto a pad (documented in docs/sync.md Known
      limits; telling still from slow needs two stamps)
- [ ] A refusal caused by a cooldown-clock mismatch, and deferred requests never released, keep the
      server's walk going until the next command (documented)
- [ ] Not modelled from 0x4e54d0: the rank bounds, -0x270b, -0x2706, -0x2704 and the gate byte itself;
      from 0xa15240: JumpInDirection's 0.8 x footprint landing sweep (0x9e6780) and a jump started in the
      air; force emitters' speed factor (0x9bec30); NPC velocity; other clients still get the move's goal
- [ ] Review minors (round 9): a copy of an accepted sync predicted as result 1 sets the in-range slot
      after its type 1 already cleared it (client order is the reverse; up to 3 s, rare); case 8 re-aims at
      the latest predicted request's target and range (+0x3c/+0x40/+0x50), the server at the reply's;
      OnPursuit gets the command's rank while OnHeroRequest uses Player::GetAbilityRank (both 1 today);
      the in-range slot is per hero, the client's per player (0x4e4e00, a swap within 3 s); a released NPC
      skips a door's box for its whole first leg (it could cross a closed door); no self-check fails if
      the round-8 sync gate came back
- [ ] Cleanup outside this track: base4's locomotion.cpp holds pasted decompiler labels

Measuring:
- [x] Trace NPC positions every 250 ms, death, stop and teleport positions with their cause
      (POS, PARTIAL, COMMAND, GOAL, STOP, TELEPORT, PURSUIT lines; `scripts/npc_sync.py` compares
      them with a client walk model, see docs/sync.md)
- [x] Trace action command types and replies, for the hero-action items above (ACTION lines)

Done when: in a recorded fight, server and client positions of every creature stay within a step of
each other, and attacks land where they are seen.

## Stage 3: Bosses and finishing a level

- [x] Run the `lua/objective_*` scripts, replacing placeholder objectives (`docs/objectives.md`)
- [x] Remove the objective update sent on every tick
- [ ] Boss spawning, phases and boss obelisks (1-1's boss fight is built and its end,
      `Instance::OnBossDefeated`, readies RETURN TO SHIP (the exit opens only with `EXIT_CIRCLE`); a boss script's `nGameDirector.SetBossId` names a boss
      whose death does it; phase changes are unused by 1-1's captain; the boss obelisks are the loot
      obelisks and run their own ability)
- [x] The level's one-shot packets go reliable and ordered (`RakNet::StateReliability`, on channel 0 with
      ActionCommandResponse): ChainGame, ObjectivesInitForLevel, ObjectivesComplete and ObjectiveAdd,
      DirectorState, the chain vote 0xA9 and cash-out 0xAB, PlayerCharacterDeploy, ObjectCreate and
      ObjectDelete, SetObjectGfxState, the doors' ObjectUpdate and the DebugPing. Each went once, and one
      lost datagram left the run stuck (no vote, no Game Over, an AUTOSWAP that never showed, a horde
      creature or captain the client never had, a door that stayed shut, no RETURN TO SHIP). Still sent
      once and unreliably: the client's own answers (a lost answer to the vote's DebugPing leaves the vote
      without its data) and ObjectiveUpdated (the HUD's count lags until the next change)
- [x] Real level completion, ending the level from the game's rules: the client's RETURN TO SHIP
      (PlayerStatusUpdate 0x20, ready only after the boss) beams the hero out (BeamOutModifier), then
      `nGameSimulator.LevelComplete` and ChainGame 0 to the vote (waits for the boss fight's end;
      `TEST_EXIT_OPEN` offers RETURN TO SHIP at once for testing, and is the only way out with
      `DIRECTOR_ENCOUNTERS` off). LevelExitPoint's BeamOut circle opens only with `EXIT_CIRCLE` on
      (evening play test of 2026-11-28)
  - [x] Play-test RETURN TO SHIP (2026-11-28 evening: `new(32, 1)` arrived, `BEAMOUT player=0 object=3
        modifier=299`, `LEVEL complete` 1 s later, the vote and the cash-out): after the boss fight, click it away from the circle. Expect
        `BEAMOUT player=0 ... modifier=<not 0>`, the beam-out on the hero, `UNDEPLOY`, then
        `LEVEL complete` 1 s later and the vote with medals. Watch that the click arrives at all
        (`OnPlayerStatusUpdate ... new(32, 1)`), whether the client hides the button by itself once the
        hero is gone, and in a group whether one click should take everyone out (here each player
        with a living hero clicks, or stands in the circle)
- [ ] Objectives the level cannot run yet: DestroyAllDestructables (the destructibles cannot be destroyed yet),
      LootCrystals (`nGameObject.DropObject`), FullClear, affixes
- [ ] Check in play which objectives and medals the retail HUD showed, and whether the HUD medal moved
      during a level
- [x] `nEvent.Notify` is a no-op for every script (172 call it), so BeamOutModifier's exit effect and
      many others do not show (bound in C++ since the afternoon play test of 2026-11-28,
      `game/notifyevent.cpp`)
- [ ] Fix `template_ability_cone` dependents and the 23 failing scripts, or confirm the demo lacks their files

Done when: a level can be completed through its boss, with objectives and medals tracked.

## Stage 4: Campaign flow

Campaign track, overnight 2026-11-28/29 ([docs/campaign.md](docs/campaign.md)). `CHAIN_CONTINUE` is off by
default (decided 2026-11-29, final review): put `<config key="CHAIN_CONTINUE" value="true" />` in
config.xml to play the chain. Off, the vote after a win is base4's bytes and timing, and the client forces
Cash Out after a win. If the vote after 1-1 misbehaves with it on, remove the line.

- [x] The level table is the game's 72-entry chain (ChainLevels.ChainLevels.xml, `game/chainlevels.h`):
      6-1/6-2 and the tutorial name fixed, 25-72 loadable, indices outside 0..72 refused and clamped
- [x] New accounts start at 1-1 (chain_progression 0; it was 24 = 7-1). The user's account is untouched
- [x] Levels beyond world 6: 25, 48 and 72 load and start in the per-level check. Continue from 24 to 25
      is refused by default (`CHAIN_ACROSS_TIERS`, the Warp Drive rule, INFERRED), so a chain run ends at 6-4
- [x] The vote after a won level has the client's layout (`game/chainvote.h`): the next level's id and
      index, its own pool, leader and agent, the VO, the cap (`CHAIN_UNLIMITED`: 5), the finished level,
      and (with `LOOT_REWARDS`) the DNA collected and XP added
- [x] The vote before a run: base4's layout with the key on too, its nouns from the level's data
      (identical to base4 for 1-1, whose prepared leader and agent are the old constants)
- [x] A level started from the MapRoom has its own vote before the run with `CHAIN_CONTINUE` off too
      (`PRE_RUN_VOTE_FROM_LEVEL`, default true; docs/campaign.md): 0x29 the level's prepared leader and
      planet agent (the level spawns that leader), 0x45 the level's ChainLevels VO (0 for 1-1 and 1-2).
      Before, a 1-2 start preloaded 1-1's ZelemSpecialHaster_Captain while its boss fight spawned
      ZelemSpecialOne_Captain, and sent 2-3's reinfect_zelems VO. For 1-1 only 0x45 changes (reinfect_zelems
      -> 0, on purpose: it is entry 7's line). Self-checks `campaign-map-room-1-2-pre-run-vote-is-1-2s`,
      `campaign-1-1-pre-run-vote-as-before-but-its-vo` (round 5)
- [x] Continue at the vote loads the next chain level in the same game (`Instance::BeginNextLevel`: every
      level-scoped system torn down and rebuilt, the preparation rerun, the packets in the client's
      order); checked 1-1 -> 1-2 -> 1-3 -> 1-4, also with AI_MOBS on, and after the real RETURN TO SHIP path
- [x] The vote's countdown is the server's: between levels it cashes out after `CHAIN_VOTE_SECONDS` (150,
      at least 10) and resends subtype 1 at 2 s, then every 30 s; before a run one subtype 1 and nothing
      at 0 unless `CHAIN_DEPLOY_TIMEOUT` (all INFERRED)
- [x] A refused Continue cashes out (INFERRED); a second Deploy/Continue while loading, or one in the
      cash-out or Game Over, is ignored
- [x] The vote-screen crash: closed for base4's layout (two play tests went through a real LevelComplete,
      the vote, Cash Out and logout)
- [x] Every level 1-24, the tutorial, 25, 48 and 72 loads and starts in its own instance
      (`PHYLUM_CHECK_SUITE=levels`: 28 of 28); 5-4's infinity_4_plants is absent from server and client
- [x] The 1-3 and 2-1 tutorial jobs reach their ActivateHordeSpawn (nPlayer.UnlockCrystals, DropCrystals,
      UnlockOverdrive bound as INFERRED stubs), so those boss arenas start
- [x] Lua AddEvent's callbacks stay on the game thread ({generation, id}); a torn-down Lua's task does nothing
- [ ] Play-test the vote after 1-1, Continue and the chain move in the client (`CHAIN_CONTINUE` true), then
      decide its default: with the key on the client
      runs its won > 0 planet-info branch (0x529799..0x529bcd) for the first time
- [ ] Start new accounts properly, including the tutorial if the demo allows (a new account now starts at
      1-1 with the tutorial skipped)
- [ ] Test every level in worlds 1 to 6 in the client (the harness only loads and starts them)
- [x] The variant-markerset roll follows the client's seed on every level (`MARKERSET_CLIENT_ROLL`); a
      continued level gets its own seed in its GamePrepareForStart (round 5)
- [ ] TunnelTeleporter / Teleporter levels (1-3, 3-2, 4-1, 4-2, 4-4, 5-3, 6-2, 6-3, 6-4): INFERRED that the
      client moves the hero itself; play-test
- [x] Destructibles stand (`LEVEL_DESTRUCTIBLES`, default on): every DestructibleOrnament marker of the
      markersets the client loads (its roll; group "none" only with `MARKERSET_CLIENT_ROLL` off) is a
      networked object at level start, "alive", without collision, AI, passive or damage, not found by
      area queries (1-1: 25; the levels suite counts each level). Each is sent its ObjectCreate, the
      attribute block of its NPC class (MaxHealth 0.6 in 1-1, CriticalRating 5), its blackboard and
      SetObjectGfxState "alive"; no CombatantData (round 5)
- [ ] Breaking them: combatant data, hero target filters, the death ability (InstrumentDeath2: explosion,
      knockback, the "dead" prefab), DNA drops, their passives (InstrumentSlowAura), the kill tallies, and
      DestroyAllDestructables (notes5/machines/breaking.md). Also the nounType-0 DEST_ nouns (cryos ice
      cracks, citadel vents and plasma pools), left out now; Nocturna trees and roots as working objects
- [ ] infinity_4 names infinity_4_plants, which neither side has; whether the client's roll takes a draw
      for it is unknown (the server takes it as "none"), so 5-4's variants may differ from the client's
- [ ] The vote after a win with `CHAIN_CONTINUE` off still carries base4's after-win bytes (0x00 the minor
      difficulty, 0x04 the major, 0x08 900000.0f): the client titles it "1-1" with a star level made of
      0x08's bits, shows "***" for the next planet, and a won 1-2 is also titled 1-1 (notes5/vote; the
      layout fix was not built in round 5). Judge a win by the `LOOT hand-over` line and the account file
- [ ] The Scaldron 3-stage boss (6-x cannot end); the planet bosses beyond the 1-1 captain are unplayed
- [ ] ChainLevels unk2/unk3 (cam_fmv) and unk4 (6-4 epilogue) are not sent (`CHAIN_VOTE_FMV` not built).
      0x449090 loads 0x3D/0x41/0xDD/0xE1 beside the camera words at 0x44914a..0x44916a; harmless while
      0x39/0xD9 are 0, but review or zero them when a camera is sent
- [ ] Parties across a chain move; ReloadLevel 0xBF unused; the tutorial as a game (type 1)
- [ ] At the tier boundary (24 -> 25 refused, cap 0) the client shows "SHIP ENGINE UPGRADE REQUIRED"
      (0x0b4c3a74) where the reason is the Warp Drive (0x0af8dee8); moot until 6-4 can be won
- [ ] After a Continue the Blaze game attributes (SelectedDifficulty) and the HTTP replay API still name
      the first level (watch list in docs/campaign.md)
- [ ] Tier 2/3 nouns are found by hash only; balance at higher difficulty is unplayed
- [x] Cash Out [02] hands the chain's rewards over only from the vote after a won level (ChainVoting,
      chain completed); a stray or early one still changes the screen as base4 did, with a `LOOT hand-over
      ... skipped` line (`campaign-stray-cash-out-keeps-the-rewards`); a disconnected client's vote timer
      and cash-out flag are erased (2026-11-29)
- [ ] Review minors (round 3): a Cash Out click crossing the timeout's 0xA9 2 still sends the cash-out
      screen twice (the rewards hand-over is once only); `BeginNextLevel` is not exception-safe
      between the teardown and the rebuild;
      `PrepareNextLevel` loads the next level on the game thread (7-22 ms measured; watch `prepare_ms`);
      two terms of the move contract (oldModifiers, leaderIsPrepared) cannot fail; the case-6 guards
      apply with `CHAIN_CONTINUE` off too; the `ChainLevels::Tier` boundary of 24 cites only a text
      (the data's difficulty bands 1-24/25-48/49-72 support it); the comment on 0x0C's 1800000 misses
      the DebugPing resend

Done when: a full run through all six worlds is possible in one session.

## Stage 5: Rewards and progression

Loot track, overnight 2026-11-28/29 ([docs/loot.md](docs/loot.md)). If anything on the ship misbehaves after
a Cash Out: stop the server, copy `storage/user/a@a.xml.pre-loot` over `a@a.xml`, and set `SAVE_REWARDS`
false; `LOOT_REWARDS` false gives base4's cash-out bytes exactly.

- [x] Read `lua/LootRules.lua` and work out the `lootpreferences` tables: LootRules.lua runs in a Lua state
      of its own; the loot records (2408 rigblocks, 328 suffixes, 338 prefixes) come from the client's
      AssetData_Binary.package (`LOOT_PACKAGE_PATH`), the slot table as 0x9cd1f0 builds it
- [x] Generate items by the game's rules: the client's loot roll 0x9cd990, item level 0x9cadd0 (checked
      against DifficultyTuning ItemLevelRange), difficulty split 0x9bcc70; affixes named by the FNV of
      the asset's full name (0x9c83a0)
- [x] Real cash-out (`LOOT_REWARDS`, on): one item per planet completed, Special/Rarified/Purified =
      client rarities 4/5/6 by 0x407540's bands, chances from LootRules.lua for the chain's medal totals
      (RewardLedger); DNA collected from kills (0x9cabf0) and XP earned (INFERRED rule) on the cash-out and
      the vote panel (0x55/0x65). The whole roll is INFERRED (the client has none); a fallback is loud
- [x] Save rewards to the account (`SAVE_REWARDS`, on): handed over once at the cash-out (a click, the
      between-levels countdown or a refused Continue), committed at exitGame/getAccount/getPartList/logout,
      saved atomically with a per-run .bak and a never-overwritten `<account>.xml.pre-loot`; earned parts
      stored at rarity client + 1; updatePartStatus takes 1-based ids
- [x] Item drops and pickup (`LOOT_DROPS`, off): DNA objects picked up by walking over them, item
      containers by 0x9ce140/0x9cdf40, picked-up items into the in-level inventory and the account at the
      Cash Out
- [x] Crystals from `crystaltuning` (`LOOT_DROPS`), from difficulty 4 (none on 1-1)
- [x] nGameObject.MarkCantDropLoot as the client has it (0xa03f40, +0x99; 0x9ce8d0): a marked object
      (resurrected, cloned) gives no death drop, kill DNA or DropStuffForObject drop
- [ ] Play-test the cash-out item's name (affix words), the Arsenal and hero editor with an earned part
      (stored rarity 5/6, level 11/16, affixes; an empty prefix is served as FNV("") by getPartList but 0
      by the cash-out block), and `LOOT_DROPS`
- [ ] XP levels and `unlockstuning` (the XP award is INFERRED: one ExpectedAvatarLevel span per level).
      The user's account is level 100 at the XP cap, so every XP figure reads 0 for it; play-testing XP
      needs a lower-level account
- [x] One planet count for a chain's rewards: nLootRules[1] and the item roll take the ledger's levels
      completed, not the panel's planetsCompleted (clamped at 5 while `CHAIN_UNLIMITED` lets a chain go
      on); INFERRED past 5 (2026-11-29). The vote's "XP added" starts from the same level and XP as the
      cash-out's XP before (the mailbox's pending Cash Outs included)
- [ ] The cash-out panel still shows at most 5 planets on a chain past 5 (the vote byte's clamp, INFERRED)
- [x] Raise and save chain_progression at Cash Out (`SAVE_PROGRESSION`, default true, needs
      `SAVE_REWARDS` and `LOOT_REWARDS`; docs/loot.md "Chain progression"): the ledger keeps the highest
      chain index won (RewardLedger::RecordWon), the Cash Out's grant carries it (also with no DNA, XP
      or part), RewardCommit::Apply sets max(old, it), at most 72, never lower. A lost run keeps the
      levels it won (INFERRED, the choice that cannot lose progress: a progression-only grant at
      FailLevel); INFERRED too that the original raised it at the Cash Out and not at LevelComplete.
      Self-checks `campaign-cash-out-raises-chain-progression` (1-1 gives 1 in the saved file, a replay
      keeps 1, 1-2 gives 2), `campaign-progression-only-cash-out-raises-it`,
      `campaign-lost-run-keeps-won-progression`, `campaign-chain-cash-out-records-progression-2`, the
      account copy (dna, parts, chain_progression); doctests in rewards_test.cpp and
      rewardledger_test.cpp (round 5)
- [ ] Play-test the MapRoom way on: win 1-1, Cash Out, see `chain_progression=1` in the LOOT lines
      and the account file; then, in the same server run (`GAME_REMOVE_WHEN_EMPTY` on; with it off, stop
      and restart recap_server and log in again before every new mission), pick 1-2 in the MapRoom, check
      the vote before it (1-2's enemies, no VO) and that zelems_3 loads; a won 1-2's vote still titles it
      "THREAT 1-1" (base4's after-win values with `CHAIN_CONTINUE` off), so judge it by `LOOT hand-over
      ... chain_progression=2` and the account file; a 1-1 replay then starts with 5 abilities unlocked.
      Undo the progression by hand-editing `<chain_progression>` with the server stopped, not by copying
      `.pre-loot` back (that also takes back every reward and account edit since the first rewarded save)
- [ ] Decide whether `CHAIN_UNLIMITED` (cap 5) should go back to the account's unlock_fuel_tanks now that
      the MapRoom is a way on (docs/campaign.md "Deliberate deviations")
- [x] A quit after a Continue (1-1 won, 1-2 quit from the menu: run 2 of 2026-11-29) lost the levels
      won: only a Game Over kept them. `SAVE_PROGRESSION_AT_LEAVE` (default true, needs
      `SAVE_PROGRESSION`): `GameManager::RemovePlayer` (removePlayer, a logout, a new login) first posts,
      for a player who won a level of the run, got no hand-over and is not at the vote after a win, a
      grant with only that chain_progression, before the logout's commit (a logout drops the User, so a
      later grant would be lost); the game's thread copies what a leave would keep every turn, so the
      Blaze/HTTP thread does not read the ledger. INFERRED that a quit keeps it. Self-check
      `campaign-quit-after-continue-keeps-won-progression` (proven by two mutant runs; docs/loot.md "A
      quit keeps them too")
- [ ] A player who quits at the vote after a win without a Cash Out keeps neither the rewards nor the
      progression (the ledger stays in the instance; a leave there posts nothing, since the Cash Out the
      client may have sent just before it, or the countdown's at a left game's close, carries it)
- [ ] Read, not run: `RefreshProgressionAtLeave` in the served loop and `KeepProgressionAtLeave`'s read
      of its copy on the Blaze/HTTP thread (the checks have no game thread, so they read the ledger)
- [ ] First visit at CreateGame ignores the creating user's chain_progression (no player has joined):
      a 1-1 replay at progress 1 is prepared from firstTimeConfig, the client's rule (0x9fc445) says
      levelConfig
- [ ] A joining player reads the account's level, XP, DNA and chain_progression under the reward
      mailbox's mutex (`RewardMailbox::View`, round 5); the parts list, which the commit also appends to
      on the HTTP thread, is still read unlocked wherever the game reads it (as in base5)
- [ ] A defeat after a Continue loses the run's rewards (tip 0x0b21ef7b): FailLevel clears the ledger
      today, check in play; the levels won before it stay won (`SAVE_PROGRESSION`)
- [ ] The cash-out tip's "up to four special items" (0x0b4c36ed) is the item rewards; whether the planets
      term applies to the item level (ItemLevelRange matches planets 1 for d = 1..8)
- [x] Overdrive (2026-11-30, `OVERDRIVE`, docs/abilities.md "Overdrive"): the meter, the lock until 2-1's
      tutorial, the HUD button (action command 6), the Overdrive ability and OverdriveModifier, the
      15 s run. The fill rate and the length are the server's own (INFERRED). Not play-tested; with
      this account (progression below 5) it is locked until 2-1, so set `OVERDRIVE_UNLOCKED` true to try
      it in 1-1. Watch: the meter rising with kills, the button lighting at full, `OVERDRIVE start`,
      free casts while it runs, `OVERDRIVE end` after 15 s.
- [x] Gate catalysts (2026-11-30, `CATALYST_GATE`, docs/loot.md "The catalyst gate"): locked until 1-3's
      tutorial, which drops its crystal by the hero; a pickup fills only the account's slots. Not
      play-tested. Open: whether a fresh account has 1 or 3 slots (ask before touching the account
      file), and whether to turn `LOOT_DROPS` on so that enemies drop crystals from difficulty 4.
- [ ] Finish hero editing and equipment (docs/loot.md "Plan: equipping earned parts"; capture an
      updateCreature with a changed part first)
- [ ] The boss obelisks' drop by the rule, 0x9ce8d0's deferred drop (+0x2cc), the 2.5 m lob, reliable
      sends for loot updates, multiplayer LootRoll, the game's PickUpLoot/PickUpCrystal abilities,
      DNA_Follow, the cash-out bonus (0x84), inventory capacity; how the original counted medals across a chain
- [ ] Review minors: with `SAVE_REWARDS` false the hand-over still posts to the mailbox, which nothing
      commits and whose XP the next cash-out panel counts; on the loud fallback the screen (placeholders)
      and the account change (ledger DNA/XP, no parts) disagree; the vote-panel XP reads the account's XP
      without the HTTP thread's lock; HandOverRewards clears the ledger before it checks the player's user;
      rewards live only in memory between the hand-over and the first commit (a "LOOT hand-over" with no
      "LOOT commit" means they were not saved); the four web-API commit hooks have no test; DNA rounding
      is double/half-away where the client is float/half-even; INFERRED marks missing on RewardLedger's
      comments; "planets 1" in RollInLevelItem is the client's 0 (0x9cdf40); the part cost formula is
      0x9cd3d0's; 0x9bf410 also tests a global byte at 0x14cafe6

Done when: playing earns gear and progress that persist between sessions.

## Stage 6: Polish

- [ ] Balance against gameplay videos and player memory
- [ ] Test each hero through the campaign
- [ ] Decide whether the full 5.3.0.127 game is needed
- [ ] Remove the remaining upstream game data from this repository
- [ ] Update the setup guide for a first-time player

Done when: someone else can follow the README and finish the campaign.

## The 1-1 play test of 2026-11-28

The server froze partway into 1-1, the squad HUD had no portraits, visible enemies played their
teleport-in when alerted, and heals showed as damage.

Fixed:
- [x] The freeze: a Zelem repair bot killed mid-repair, whose body went at once, kept its Repair cast,
      and the cast looped on `WaitForNearGoal` inside one resume (the core dump's stuck frame is
      `ability_repair.lua`'s loop, its caster gone, its corpse at 0 health). `WaitForNearGoal` now waits an
      update first, as the client's does (0xa08d40 ends in lua_yield); a removed object's casts end
      with it (0x9d1b30 -> 0x9dea80); and a script thread that runs 50,000,000 instructions without
      waiting is stopped with an error (`LuaThread::watch`). Self-checks `near-goal-wait-always-yields`,
      `removed-caster-ends-its-cast` (bounded by its own guard) and `runaway-thread-is-stopped`
- [x] Squad portraits: hero nouns' hex asset ids (above). Self-check `hero-nouns-carry-their-asset-ids`,
      doctest `assetid_test.cpp`
- [x] A ZelemBasicHybrid or NomadSnipe that started visible (Wander, the 80% start) and was alerted by an
      ally beamed in; it now casts its firstAggroAbility2 (FaceTarget), as at its own first aggro
      (INFERRED from the data, `docs/ai.md`). Doctest in `aibrain_test.cpp`
- [x] `MoveToPointExact` answers true once the walk is given (0xa09dc0): fear's GoToPoint planned a walk
      every update (Death's Embrace on three corpses: 12,700 plans in 5 s) and a live feared mob stood at
      its first point. Self-checks `fear-on-a-corpse-plans-once`, `fear-runs-from-point-to-point`
- [x] Heals go out below 0 with the Heal flag, as the native heal does, and a revive also sends
      Resurrected; hits name their attacker and set Damage and KillingBlow, and their shown number is the
      health lost (`docs/damage.md`). Each combat event is traced as `COMBAT`. Self-checks
      `heal-is-sent-as-heal`, `damage-event-names-attacker-and-kill`
- [x] The ERROR at every level start (Crushing Dread's Deactivate): the squad is sent in reserve, so no
      passive starts before the deploy's swap. Self-check `squad-start-runs-one-passive`
- [x] Review of the fixes above:
      - `WaitForNearGoal`'s first wait is one game step (50 ms), not one Lua update (about 1 ms): the
        client wakes a waiting thread once a sim step (0x8f10c0 from 0x9bf1b0). A ConsumeCorpse eater at
        a fading corpse planned a walk, a stop and a turn some 1000 times a second (475 loop turns in
        500 ms against 11 now). Self-checks `near-goal-wait-always-yields`, `near-goal-loop-turns-once-a-step`
      - A spawn a Zelem repair brings back is alive again in the kill tally (`Instance::OnObjectRevived`
        from `Object::OnResurrect`); it stayed counted as killed while it fought, so DefeatAllMonsters ran
        high (36 % became 45 % in the trace). INFERRED that the original un-counted it. Self-check
        `revived-spawn-is-not-counted-killed`
      - ObjectivesComplete's per-player bytes carry each player's gold, silver and bronze counts
        (`MedalCounts`), which the vote panel's summary tab shows (0x43ed00); they were zeros. The order is
        INFERRED. Self-check `vote-panel-gets-each-players-medals`, doctests in `objectivepackets_test.cpp`
      - The vote data's panel rows start with the player index (0x75+0x19p, 0x43e9a0); it was written last,
        at the next row's index byte, so row 1 was named after player 0. This holds for the level's own rows
        and for the stand-in rows sent without results. Self-check `vote-rows-name-their-player` reads both
      - `ObjectManager::Update` ticks a copy of the active set. A tick can make objects (a kill from a
        passive's tick now drops orbs), and an insert that rehashed the set mid-loop skipped some ticks and
        ran others twice (31 of 39 objects wrong when one tick made 400). Objects made in an update tick
        from the next one. Self-check `objects-made-in-a-tick-wait-their-turn`
      - Left: `KillTally::OnRemoved` has no caller (no path removes a living director spawn); the vote
        data's second row block from 0xED likely has the same layout (INFERRED, not changed)

Left, with what to watch in the next play test:
- [x] Ability unlocks: the server now keeps the client's unlocked-ability count (LabsPlayer field 21,
      client player +0x1370, `AbilityUnlocks`, `docs/director.md` "Ability unlocks"). An unbeaten 1-1
      starts at 3 (INFERRED; the native values are not in the client); 1-1's TriggerZone.Noun-3 (a plain
      `triggerComponent`, now a level trigger) runs `nTutorial_RandomUnlock`, whose `UnlockNextAbility`
      (0xa05120) makes it 4 and opens HUD ability 2 six seconds after the 2 s dwell; the boss trigger's job
      makes it 5, the deployed hero's own squad ability. "Beaten" is the player's chain progression
      against the level's index (0xa054c0). A locked index gets a type-2 reject (`cause=locked`).
      `ABILITY_UNLOCKS` false (or `DIRECTOR_ENCOUNTERS` false) keeps everything unlocked. As in the client
      (0xa15fb0), the zone's job gives no answer, so walking out and back in unlocks again. 1-2 (zelems_3)
      starts at 5, only the deployed hero's own squad ability, until its zone partway through
      (BossSpawnScriptClient.Noun-1, `nTutorial_SupportUnlock`) makes it 9. An update that carries the
      count goes reliably (`StateReliability`): it is sent once per change. Self-checks
      `unlock-zone-unlocks-ability-two`, `unlock-zone-fires-again-on-reentry`,
      `boss-start-unlocks-own-squad-ability`, `support-zone-unlocks-squad-abilities`,
      `locked-index-is-refused`, `ability-unlocks-off-keeps-all`; doctests `abilityunlocks_test.cpp` and
      the triggerComponent case in `marker_test.cpp`. Watch in play: with this account
      (chain_progression 0) HUD ability 2 and the squad ability are locked until the zone and the boss.
      The 1-1 zone is about halfway through the level, at (648, -11), just past the first horde's doors
      near (608, -2); `UNLOCK player=0 count=3->4` comes about 8 s after reaching it. In 1-2,
      `UNLOCK player=0 count=5->9` about 6 s after reaching its zone at (687, -1603), by the teleporter at
      (645, -1612), not at the boss
- [ ] Ability unlocks, follow-up: the native field-21 start values per level and progress.
      chain_progression is raised at the Cash Out (`SAVE_PROGRESSION`, round 5): after a won 1-1 a replay
      starts at 5 and its jobs unlock nothing; the in-game copy (field 17) is not raised during the run.
      The play test's missing cast animation is not this:
      the client never sends a locked index, and every request in the trace got its reply, cast and
      animation (Lightning Ball once, at 07:30:46). Ask which hero and button showed nothing; look for
      that request's `ACTION` line
- [ ] Director wanderers and spikes appear about 25 m from the heroes with no entrance
      (`directorWanderHitRadius`, `directorSpikeTriggerRadius`, both Darkspin's fallback, not client
      values). If mobs still pop in on screen now that the alert no longer beams in visible ones, raise
      both past the camera's view (35-40 m)
- [x] A mob's casts outlive its death (`Instance::OnObjectDeath`, on purpose for resurrects): the dead repair
      bot still finished its repair and sent BeingRepairedModifier. Whether the native server ends them at
      death is not known (0x9c34e0 is the player's side). Done in the afternoon round: the death leaf's
      stop (0xa20dd0) ends the unreleased requiresAgent casts (`EndCastsAtDeath`, below)
- [ ] `nThread.Sleep(0)` and `WaitForControlOfAgent` wait for the next Lua update, about 1 ms, while game
      time moves in 50 ms steps: a script loop on them runs some 1000 times a second against one a frame
      in the client. Watch the trace for any object with thousands of lines a minute
- [x] An OnAgentDeath modifier requested on an agent already dead (Death's Embrace's debuff on the
      bodies it killed) runs its whole duration; whether the client refused it (0xa65600) is not known.
      Refused now, INFERRED (`CorpseRefusesModifier`, below)
- [ ] CombatEvent flag 0x200: the native builder (0x9e4d90) sets it from bit 4 of an argument whose meaning
      is not known (Phylum's IsBasic is 2), so it is not sent. Damage's shown number is int(HP before) -
      int(HP after), inferred from the native heal
- [x] Enemies have their bare class health (Reparatron 18, Hybrid 22): now scaled as 0x9e2d20 does. At
      1-1 that makes them weaker (x0.6: Hybrid 13.2, Reparatron 10.8), as in the client; from 1-4 on they
      are tougher (2-1 x1.28, 3-1 x1.9). Their 1-1 hits are unchanged (DamagePercentIncrease 1.0)
- [x] NPC animation states are not traced (`SendAnimationState` traces only heroes); an `ANIM` line for
      NPCs would show which mob got gen_aggro_sp_beam_in. An NPC's line names its noun and is written
      when its state changes or for an overlay, with the sends left out counted (`repeats=K`); a hero's
      lines are as before (`AnimationTrace`, self-check `npc-animation-is-traced`). The state is
      `utils::hash_id` of the animation's name: gen_aggro_sp_beam_in is `state=3983746628`
- [ ] `LuaGetGame` builds a `sol::state_view` per binding call (two registry refs taken and dropped): not a
      leak, but the most expensive part of each `GetObject`; the Instance could sit under a registry key
- [x] The HTTP server does not log template_png or creature_png requests, so a failed image download
      never shows in the server log. Every failed request is a `[HTTP] 404 GET /path: why` line now, and
      so is a creature image that fell back to default.png; successes are counted by kind and printed at
      1, 10, 100 and so on (`HTTP::RequestLog`). A line names the request by its path and the api's
      method only, never the rest of the query: the Register page sends its password there
- [ ] The vote screen's summary tab: each player's row should show its own gold, silver and bronze
      counts, once. If the three columns look swapped, send 1, 2, 3 to read their order

### Afternoon play test (14:01-14:19, level 1-1 finished)

The whole level could be played to its end, and the enemies attacked normally. Reported: one enemy
stayed alive after it was slain; play still felt desynced and not smooth; after the level the cash-out
showed "undefined" items and an XP bar that kept filling forever; Goliath's (W) ability 2 showed nothing.
Four tracks fixed these (rewards, deaths, ability, sync), merged on branch round2.

Rewards, the post-level cash-out:
- [x] The cash-out block (0xAB) is written whole. `CashOutData::WriteTo` wrote only the planets, DNA,
      medals and chances and skipped the rest of the 712 bytes with SetWriteOffset; RakNet does not zero
      new stream space, so the client read leftover memory as XP before and after (0x14/0x24, the bar
      that never stopped), as the presence flag (roll 0's rigblock, 0x407ec9) and as the four item
      records (0x90 + 0x24*(4p+slot), GetItemName 0x406c90: "undefined"). `game/cashout.h` builds every
      byte (`CashOutBlock::Bytes`); `Instance::FillCashOutRewards` fills it per player on the LEVEL_END
      path and on the stand-in path:
      - DNA is 50 as an int; it was the float 50.0, shown as "1112014848 DNA Collected"
      - XP before and after are both the account's XP, clamped to the client table (at most 2,410,500)
      - four items: a LootRigblock part (2..1573) with no affixes, a roll 1..100 and the rarity of the
        client's roll band
- [x] Player Experience (field 16) is total XP: the client's mAvatarXP (+0x1250) is total XP as a float,
      and the server sent a wrapped level fraction (1.0000023). `game/xptable.h` holds the client's
      99-entry table (ServerData 0x3b01d7f6 / 0xc0b32f0f) and ports of 0x9cea00 and 0x9cea40
- [x] Account level and XP are normalised on load (`user.cpp`) and on registration (`api.cpp`): the
      level is clamped to 1..100, the XP into that level's range of the client table; level 100 gets
      2,410,500
- [x] The cash-out request (ChainPlayerMsgs subtype 4) no longer sets ChainCashOut again (the "Invalid
      state change ChainCashOut to ChainCashOut" line), and is still always answered: the client
      registers its 0xAB handler just before it asks (0x449850)
- [x] Tests: `tests/xptable_test.cpp`, `tests/cashout_test.cpp`; self-checks
      `cash-out-block-is-whole-and-sane` and `cash-out-request-keeps-state`. All fail with the fixes out
- [ ] INFERRED, to settle: the rarity mapping (Special = Uncommon 1, Rarified = Rare 2, Purified = Epic 3;
      rarity 6, the crit animation, is never rolled); the loot itself (random rigblock, no affixes, item
      level = account level; shown only, not added to the inventory); no XP earned and a fixed 50 DNA,
      neither credited to the account (no rule found in the game data); the cash-out bonus flags (0x84)
      always 0; a level-100 account shows level 99 at 100 % on the cash-out (the client table has no row
      for level 100); the hub now gets xp 2,410,500 instead of 10,000, and how it shows that is unchecked
- [ ] Left (stage 5): real XP and DNA earnings credited to the account; the rolled parts in the inventory
      (do not save the account in --check-scripts); the bonus flag; possibly one cash-out copy instead
      of two (the DebugPing answer and the subtype-4 answer, now byte-identical); ReallocateStream still
      leaves gaps unzeroed in ChainVoteData (0x4D-0xD8 on a vote for a level not yet completed) and in the
      Lob/Projectile padding, where verifiers found nothing the client reads (the systemic finding was
      refuted), so nothing was changed
- [ ] Watch in the next play test: 4 real part names on the cash-out, each with a colour and an icon (if
      one is still "undefined", note its rarity and the rigblock in the server log); the XP bar still,
      at level 99, "XP EARNED" 0 (review: at exactly 100 % Chain4.swf's XpBar draws the bar empty, as
      `currentXp % 100`, so expect an empty bar that does not move); "50 DNA Collected"; no "Invalid state
      change from ChainCashOut to ChainCashOut" line; the in-level HUD XP bar full, as before; the
      account file's `<xp>` becomes 2410500 after the next save; the hub's level and XP after a login;
      the 4 cash-out items are display-only and will not be in the Arsenal

Deaths, "one enemy stayed alive even after slain": most likely Reparatron 299, killed at 14:11:07, which
got up at 14:11:16 and was killed again by Goliath. Reparatron 300 raised it, already dead itself: 300
died during its Repair wait and the cast ran on on its corpse. The same bug made 14 ranged Zelems that
died during Blink teleport, attack and fire 0.45-3.2 s after their death (8 hits on heroes), and left
them standing in the attack pose.
- [x] A dead mob's casts that need their agent end at its death (`Instance::EndCastsAtDeath`,
      `deathrules.h` `EndsWithAgentDeath`), before its death animation goes out, as the client's death
      leaf does (0xa21160 takes the agent, the runner calls the ability action type's stop 0xa20dd0 ->
      0x9e12d0). Heroes are left as before. A cast that already called nAbility.ReleaseAgent runs on:
      0xa65360 clears the cast instance's +0x2c and 0xa20dd0 skips a cast with it clear. The Lua
      ReleaseAgent sets cast.agentReleased for every requiresAgent cast; in the data that is
      FourShotHail (after 0.17 s), NocturnaBasicHealthDrain, Split, 0xB0071453, 0xC1F4DF46 and the PBAoE
      template when timetoStartEffect > 0 (only LightningStorm sets it; the NPC novas, slams and
      ZelemSpecialTwo_Push never release and still end at death). INFERRED: the client stops only the
      cast its brain started (+0x23c), Phylum every unreleased requiresAgent cast of the agent; pets are
      gated as mobs (0x9d6860 gives them the creature tree; not stepped). CitadelMinionSuicide_Suicide
      checks its own agent's hit points after its wait, a hint that EA's server let a cast outlive its
      agent for up to a think; ending at the death is a deliberate tightening
- [x] A script's RequestAbility of a requiresAgent ability on a dead mob is refused (the brain queue
      0x9e1540 -> 0xa20c30, which a corpse never serves). Leaves room for deathAbility (not built yet)
- [x] OnAgentDeath modifiers asked for on a corpse are refused (`MODIFIER refused-dead`): the killing
      hit's Death's Embrace fear walked 12 corpses; Pummel, EnergySentinelHealDebuff and Shock also landed
      on corpses. INFERRED, not the client's own rule: natively the brain's death leaf freezes the corpse
      before the modifier's first step. finishOnDeath modifiers (knockbacks, pulls, resurrects) and
      BeingRepaired (OnAgentDestroyed) still apply. Healing-reduction and other stat debuffs of the
      killing hit are dropped too, unlike the client if a repair lands inside their time
- [x] A revive leaves nBehavior_Death at once (`AI::OnRevived` from `Object::OnResurrect`), so
      RepairResurrected's get-up animation is not reset to idle 50 ms later
- [x] A revived creature gets gfx state 0 and its pre-death collision back (`OnObjectRevived`,
      `mCollisionAtDeath`). Its end-of-level kill is given back, so a re-kill counts once (`KillCredit`,
      INFERRED). Both forget an id at its removal (`Instance::OnObjectRemoved`; ids are reused), and
      KillCredit also at a death no player is credited with
- [x] A mob whose brain runs nBehavior_Death (AI_MOBS on) gets only the behavior's death animation (the
      client sends none of its own), is not deleted at once on a critical kill (Behavior_Death keeps it
      0.1 s + 3 s; the 1-1 captain is NPC type 7, not Boss), and the server's corpse list waits for the
      behavior's 10 s timer (with SetDeathTimer extensions) + 5 s fade + 1 s (INFERRED margin) before it
      removes the body itself. With AI_MOBS off the old path (engine death animation, crit delete,
      10 s) stays
- [x] Self-checks `dead-caster-cast-ends`, `dead-repairer-repairs-nothing`, `released-cast-outlives-agent`,
      `dead-agent-refuses-requested-cast`, `revive-clears-dead-state`, `re-kill-counts-once`,
      `revive-plays-resurrected`, `crit-corpse-stays`, `corpse-outlasts-death-timer` (times the
      behavior's MarkForDelete at about 15.1 s, before the 16 s fallback); `fear-on-a-corpse-plans-once`
      expects the fear refused, so it no longer covers the 12,700-walk regression, now unreachable (a
      fear on a living mob ends at its death; the finishOnDeath knockbacks and pulls do not use
      MoveToPointExact or GoToPoint; `fear-runs-from-point-to-point` still checks the walk wait). The
      brain-only checks use `AI::SetDeathBehaviorForCheck`, which reaches only Die, OnRevived and
      RunsDeathBehavior (`AI::RunsBrainDeath`), not UsesBrain. Fail-before patches:
      `notes2/deaths2/disable-all.patch`, `notes2/deaths2/disable-released.patch`
- [ ] The finishOnDeath hold-off (0x9def90): the death leaf waits while a requiresAgent + finishOnDeath
      modifier (a knockback, a pull) runs on the agent; Phylum starts nBehavior_Death on the next update,
      so a knockback kill gets its death pose in flight. Needs requiresAgent on ModifierSpec and a check
      in AI::OnTick's death branch
- [ ] The previous behavior (Wander, CombatIdle) still runs one step on the death update (walk commands
      at speed 0, a 0x102 face); invisible on the client per the verifiers
- [ ] The revived health (CombatantDataUpdate) goes out after the get-up animation in the same update.
      INFERRED harmless; check whether the client's SetAnimationState handler skips a creature it still
      holds at 0 health, or watch whether a repaired robot's get-up is missing
- [ ] A body raised without OnResurrect (SetHealth, FullHealObject) and killed again before the next AI
      tick keeps mDead, so its second death plays no animation and lies until the 16 s fallback (review)
- [ ] MoveToObject/WaitForNearGoal on a corpse (INFERRED, optional): not needed once the cast ends
- [ ] Phylum sends gfx "dead" and clears mbHasCollision at every creature death, which the client never
      does (no hash of "dead" in the exe); now undone at a revive, removing it at death is cleaner
- [ ] common_death_*_effect / crit_fadeaway_generic ServerEventDefs are never sent
- [ ] The trace's COMBAT hp= is whole hit points lost, not health left (not a bug; two self-checks and
      `docs/damage.md` parse it)
- [ ] Watch in the next play test (AI_MOBS on): no "TELEPORT ... ability=543395600" or CAST/COMBAT
      source=<id> from a mob after its "STOP cause=death"; "CAST ended by death" at Zelem and Reparatron
      deaths; no "MODIFIER started guid=3025391257" from a dead initiator; no flags=0x100 unless a living
      Reparatron did it, and then ANIM state=0 before ANIM 1980855751; one death ANIM per death (from
      nBehavior_Death, about 50 ms after the kill); crit kills stay about 3.1 s, other bodies fade at
      about 10 s and go at about 15 s; DeathsEmbraceDebuff (guid=3676264161) on a corpse is "refused-dead"

Ability, "his ability 2 was not seen" (Goliath's Zeta Beam, TechRandom 0xcc1e09d0: its damage and arm
animation reached the client, the beam cyber_randomAbility_1 and the hit sparks cyber_common_hit_large
did not):
- [x] nEvent.Notify and nEvent.NotifyPlayer are bound; Notify was an empty Lua stub, so every effect the
      scripts send through it was lost (130 Notify and 3 NotifyPlayer call sites: the melee, projectile,
      point-blank, nova and trap templates, TargetUtils.ChainHitTargets). Notify (0xa11560) sends one
      ServerEvent to every player, NotifyPlayer (0xa115d0) to one player's client (INFERRED: retail
      broadcasts with ignore bits ~(1 << n)); neither takes an effect slot. `game/notifyevent.cpp` reads
      the table's keys in any case (0xad9b60 mode 1: objectID, secondaryObjectID, bCritical,
      bForceAttach, simpleSwarmEffectID), plus clientEventID (ServerEvent field 15), objectFxIndex,
      textValue and clientIgnoreFlags, and skips keys that name no field and orientation. An objectId of
      an object that is gone is kept (INFERRED). Game.Notify and Player.Notify use the same reader and no
      longer take effect slots nothing frees. `SetIgnoredPlayerBits` stores its bits. Unit tests
      `tests/notifyevent_test.cpp`, self-check `zeta-beam-shows`
- [x] A `SERVEREVENT` trace line for every ServerEvent and ClientEvent sent: `SERVEREVENT asset=<id>
      object=<id> index=<n> [secondary= attacker= swarm= event= remove= ... target=x,y,z]
      to=all|playerN|dropped`, a ClientEvent as `SERVEREVENT event=<id> object= text=`. Loot and catalyst
      pickups go through `Instance::SendServerEvent` and are traced too. The horde check matches the
      HordeIncoming event, not any ServerEvent packet
- [x] The client's resend of a request already accepted is dropped silently (`ACTION ignored ...
      cause=resend of accepted`). The pursuit sends type 7 again with the same sync once it reaches the
      target (0x4d5f50: target 0, rank 0, the index of the first slot holding the ability, 4 for the
      hero's own squad ability); within the busy window for that sync (INFERRED span) it is the same
      request. Before, it was refused "no ability" (index 4), or held and dropped or cast again (seen:
      EnergySentinelActive, sync 211). Unit test in `heroaction_test.cpp`, self-check
      `resend-of-accepted-is-ignored`
- [x] Key mapping, from the client: Q/W/E send SwitchCharacter 0/1/2 (0x451d50 -> 0x4e5910; fr-fr A/Z/E).
      UseCharacterAbility index 0 = basic attack (left mouse, command 0x10000010), 2 = key 1
      (specialAbility2), 3 = key 2 (specialAbility3), 6/7/8 = keys 3/4/5 (passiveAbility of squad slots
      0/1/2), 4 = the deployed hero's own squad ability (0x9c25c0), sent only by the pursuit resend.
      Index 1 and 4 are not mapped in Player::GetAbilityId
- [ ] Index 4 in Player::GetAbilityId (0x9c25c0 maps it to the deployed hero's passive): needed only for
      a pursuit of a squad ability answered reply=8, which AnswerSquadRequest never sends
- [ ] A pursuit resend after the busy window ends (freeAt) but before the release is answered as before;
      the client should ignore its type 2 (0x4d64d0 case 2 does not end the accepted action, the client
      verifier's reading)
- [ ] nEvent.NotifyObjects (0xa057b0) and NotifyOptionalInteractibleEvent (0xa05810) are not bound; the
      watcher records them in missing.txt if a script calls them
- [ ] EffectList hands out indexes up to 255, the client keeps only 1..16 (0x506d90): AddEffect past 16
      on one object gives effects the client cannot remove
- [ ] Whether the client aims Zeta Beam by targetPoint: 0x506d90 reads +0x4c only for attached effects,
      so the beam may point the way Goliath faces (INFERRED); the server sends what the script gives
- [ ] For the damage track: TechRandom hit the boss for 103.17 and object 331 for 95.62, against damage
      {20,30} with coefficient 0.05
- [ ] Watch in the next play test: Zeta Beam (W, then 2) shows a beam and a hit spark; basic attacks show
      hit sparks; Ghostform its enter and exit; the Electron Sphere its muzzle, impact and lash-out; Plasma
      Wreath orbs show beams. Grep live.txt for `asset=1408572010` (the beam) and `asset=1556380108` (its
      hit). One ServerEvent per hit or impact now, and one flushed trace line each: watch for stutter and
      for effects in odd places (a bad position from a script). `ACTION ignored ... cause=resend of
      accepted` where the trace showed `reply=2 ... cause=no ability` or a held resend. Tunnel
      teleporters and cages send PlayerEnteredTunnel / PlayerTrapped (NotifyPlayer was nil, so the tunnel
      modifier raised a Lua error)

Sync, "still feels desynced, not smooth":
- [x] Hero pursuit retries are known by their sync. The client can send its pursuit-arrival retry twice
      with the same sync (0x4d5f50 refills its slot through 0x4d5a90's local range check, result 3), and
      it retries requests it judged out of range itself after the server ran them. A type-7/8 command
      shaped as a retry (target 0, flag byte 1) whose sync got a type 1 in the last 3 s is dropped
      unanswered (`ACTION duplicate ... cause=accepted`); before, it displaced the real queued swing with
      "held dropped", and once ran as a 0.9 s targetless swing (sync 151). A retry for a live chase casts
      the chased ability, index and rank whatever index it names (0x4d50e0: squad slot 7 came back as 4;
      `ACTION retry ... index=a->b`). One for a chase the server already ended gets type 2 at once
      (`cause=chase ended`). A retry-shaped copy whose sync the server still holds (busy or cooldown) is
      dropped (`cause=held`); before, it displaced the held one or got "chase ended" for a sync still
      held. A retry held for cooldown keeps the target its chase resolved. Records: `Game::RequestSyncs`
      per client on the game clock, `CastPursuit::Chase` holds sync, index and rank. The sync rules are
      confirmed (0x4d64d0 cases 1, 2 and 8, 0x4d5a90 gate byte, 0x4d5f50, 0x4d53c0); the 3 s and 8 s
      windows are INFERRED
- [x] The chase is kept through type 10 (Cancel): 0x4dfb20 does not touch the client's pursuit slot. It
      ends on a move or stop (0x4e5b90 tail), any type 1, or a type 2 for its sync. A fresh request at the
      chased target after a type 10 gets the 1 m slack; after a move it does not
- [x] The player's own StopMovement is not echoed to its client; other clients get it as an LDU 0x94. A
      server-driven hero walk or jump is stopped on the owner and sent to everyone as before (a jump cut
      short is a teleport down to the ground)
- [x] A script's nLocomotion.Stop on a hero is an ObjectPlayerMove 0x020 (native 0xa00610 sends message
      0x12) plus the one LocomotionDataUpdate the owner always takes, not an ObjectTeleport to the last
      command's position (teleporter start, obelisk, beam-out, about 2 units at the exit). The debug
      click-teleport uses TeleportAndFace. INFERRED: that EA's server sent the owner that LDU; a late
      script Stop on a walking hero (cast end) can stop the next walk
- [x] Dead NPCs' casts end at death (merged with the deaths track's rule above: the requiresAgent casts
      that have not released their agent). No ability sets finishOnDeath; only modifiers do (26 Modifiers
      files; nModifier_QuantumKnockback is a modifier in QuantumState's file; field table 0xf895d0 is
      shared). Side effect: what a cast does after its next wait is dropped, so a shot fired just before
      its shooter dies can show and deal no damage. Self-checks `npc-death-ends-casts`,
      `dead-repair-bot-stops`
- [x] The death animation is sent once: OnObjectDeath gets the killing hit's bits, sends the death
      0xa018d0 picks from them (with AI_MOBS on, nBehavior_Death sends it instead) and keeps the bits on
      the victim; SetAnimationStateToDeath skips a state already playing (INFERRED: native 0xa018d0 always
      sends, but there it is the only send). Self-check `npc-death-animates-once`
- [x] Director spawns pass over a try on a live creature or on one placed earlier in the same wave (sum
      of footprints, 2D; `IsClearOf`, `Instance::mDirectorWave`): DirectorSpawner::Update places a whole
      wave before any of it is created, which was the reported case (objects 88 and 92). If every try is
      refused, the first is used. The search margin is 15 m beyond the bounding-box query (INFERRED
      stand-in for 0x9fb180's physics box test). Unit test in `navigation_test.cpp`; no self-check runs a
      director wave
- [x] A `[NET] client=N ...` line per client once a minute from RakNet's statistics
      (`raknet/netreport.*`, evening play test). The send-receipt counter first written here
      (`[NET] receipts lost/acked`) could never print: RakNet 3.902 gives no receipt for
      UNRELIABLE_WITH_ACK_RECEIPT. Nothing is resent yet
- [x] `PLAYER left=1 clients=N` is traced when a client leaves; `scripts/npc_sync.py` stops reading there
      (`--after-exit` reads on)
- [ ] NPC pursuit stop-go at the range edge: the client walks to each new partial goal and stands there.
      A smooth follow needs the partial goal to lead the walker every update (or an 0x400/0x001+target
      follow), and whether a 0x95 alone restarts an arrived remote creature is unconfirmed: check
      0x9ea1a0 / 0x539810 first (PLAN item "A walk after an object that has arrived starts again")
- [ ] Resending a lost walker 0x91: ID_SND_RECEIPT_LOSS cannot work with RakNet 3.902 (no receipts for
      unreliable sends). Either patch 3.902 to answer unreliable receipts from its datagram history,
      or move walker 0x91s to RELIABLE_ORDERED / RELIABLE_SEQUENCED on their own ordering channel (not 0;
      the client's RakNet takes channels < 32). The `[NET]` lines show only resends of reliable traffic
- [ ] The owner's LDU for a hero's script Stop: check whether native code marks locomotion for
      replication after 0xa14d70; if not, send it to the owner only as ObjectPlayerMove
- [ ] A pursuit retry held for busy (not cooldown) still stores target 0 and needs its chase to live
      until the release; a long walk plus a 3 s busy hold can pass the chase's 8 s timeout (review)
- [ ] Corpse walks from nBehavior_Wander's one-think lag (2 cases, both invisible); AI::OnDeath at the
      moment of death would remove them
- [ ] The instance runs on for minutes after the last client left (no stop on mPlayers.empty())
- [ ] The multiplayer side of the stop changes is untested (one client in the self-check rig): a
      two-player run should see the player's own stop as 0x94 only and a script stop as 0x91 plus 0x94
- [ ] The hero's chase is not forgotten on hero death; the sync match and the 8 s timeout cover it
- [ ] Watch in the next play test: in live.txt `ACTION duplicate` (about 9 a session, no "held dropped"
      next to it), `ACTION retry`, `cause=chase ended`, `cause=held` (with no `chase ended` for the same
      sync), no `CAST ... target=0` right after a type 10, `CAST ended by death`, `MODIFIER refused-dead`;
      no TELEPORT for a dead object, no COMBAT with a dead source, no `MODIFIER started` on a body but
      BeingRepairedModifier. In server.log one SetAnimationState per NPC death, no ObjectTeleport for a
      hero at teleporters, obelisks or beam-out but the warp itself, and the `[NET]` loss lines. Does the
      hero still stop right at teleporters and obelisks, and does a stop followed quickly by a move still
      walk? A walking hero stopped right after a cast ends; no two spawns of one wave closer than their
      footprints

Merge notes: the deaths and sync tracks fixed the same corpse casts, corpse modifiers and death
animation. The merge keeps one rule for each: the deaths track's `EndCastsAtDeath` (it spares a cast that
released its agent, which the sync track's end-every-cast pass did not), its `CorpseRefusesModifier`
(which lets finishOnDeath modifiers start; the sync track's check refused those too), and the sync
track's hit-picked death animation, not sent for a mob that runs nBehavior_Death. The sync track's
retry-shape drop (`ACTION duplicate`) runs before the ability track's resend drop (`ACTION ignored`), so a
resend that has the retry shape is traced as `duplicate ... cause=accepted`.

### Evening play test (17:20-17:32, base3, level 1-1 finished)

"tp kinda broken i dont think it even should be there". Screenshot: the boss arena just after "Horde
defeated!", a large round ringed pad with a glowing centre, and to its left a cluster of yellow hexagons,
thin blue vertical streaks and a pink chevron. Squad PC_LF_Mage (1), PC_EL_Tank (2, deployed first),
PC_EL_Rogue (3); the boss horde's 4 waves and captain 582 were killed and RETURN TO SHIP ended the level.
New since the afternoon: 19 Lua "attempt to compare nil with number" errors. Three tracks (tp, errors,
session), merged on branch round3.

The "tp", the level exit's beam-out circle:
- [x] The "tp" was the exit's beam-out circle (BeamOutCircleEffect.Noun, warp_out_circle), put down at
      941.0,672.3 when the boss died (`EXIT object=16 condition=BossDead`, CAST 378225108). It opened
      only because Phylum answered LevelExitPoint's BossDead from the director's flag: the shipped
      Condition_BossDead.lua is a constant false, Darkspore.exe evaluates conditions only through their
      Lua (0xa33170 dispatches only to 0xa330c0, one entry at 0x102a2f4; RegisterCondition 0xa67e10 alone
      fills the registry), and only 8 of the 24 campaign levels have the marker. New config key
      `EXIT_CIRCLE`, false by default: the override is not installed (`Lua::SetExitOpensOnBossDeath`,
      `ConditionRegistry::RemoveOverride`, `EngineConditions::Erase`) and `LevelExit::Update` does not
      run, so no BeamOut and no circle. RETURN TO SHIP is the way out. INFERRED that the original never
      opened the exit; counter-hint: the binary registers `nGameDirector.IsBossDead` (0xa05850), which
      no shipped script calls. `EXIT_CIRCLE=true` brings the old circle back for comparison
- [x] RETURN TO SHIP clicked while the deployed hero is dead or in reserve is kept, and honoured once a
      living hero is deployed (`ReturnToShip::IsPending`). INFERRED, a deliberate deviation: the
      game-server code in Darkspore.exe (0x9be450) requests BeamOutModifier on the deployed hero
      whatever its state and keeps nothing; Phylum keeps the click because the client sends it only once
      per level and what BeamOutModifier does to a corpse is not known
- [x] LevelComplete is re-checked every update (`ReturnToShip::Update(livingHeroes)` from
      `Instance::UpdateReturnToShip`): once a hero has beamed out and no player that has not beamed out
      has a living hero deployed. A player whose hero dies or who leaves no longer holds the level open
      (INFERRED, modelled on the circle, which waits only for living heroes)
- [x] `TEST_EXIT_OPEN` now means "boss dead at start, RETURN TO SHIP offered"; the circle comes too only
      with `EXIT_CIRCLE`
- [x] Teleporter pads (comment only): the client builds every SecurityTeleporter and
      BossSecurityTeleporter pad itself from the markerset (0x9d3720 mask 0x300, built by 0x9d5d40) at
      the marker's scale, so the networked copy stays at scale 0; at scale 1 a second pad would be drawn
      (INFERRED: no client merge by marker id was found)
- [x] Self-checks `exit-stays-closed-after-boss`, `exit-circle-opens-when-switched-on` (replacing
      `boss-death-opens-the-exit`) and `boss-defeat-return-to-ship-completes-the-level` (replacing
      `boss-defeat-beams-out-and-completes-the-level`); the two default-path checks are wrong with the
      fix out (tp3-srv0). Doctests in `levelend_test.cpp` (the kept click, the per-update re-check; they
      use API new in this change, so the fail-before proof is the self-check run)
- [x] (Built overnight 2026-11-28/29 as `HERO_WALK`, stage 2a "Hero positions"; play test pending.) Why the circle "did nothing": not its 6 m radius. Phylum does not walk heroes, so a hero's server
      position is the start of its last move command (server.cpp, `Instance::MoveObject`). The last
      click aimed 1.6 m from the exit centre, and 1.2 s later the server still had the hero 11.4 m away.
      This stale position affects every script that measures distance to heroes (trigger volumes,
      teleporters, obelisks). Fix idea (INFERRED): walk a player's hero from the command stamp toward
      movement.goalPosition at walk speed. See the Stage 2a item "Server-walked hero moves"
- [ ] The yellow hexagons, the blue streaks and the pink chevron are not explained by any packet.
      warp_out_circle decodes to one model, beam_down_column_short.bmdl (pale blue vertical streaks),
      plus a sound, and no SG_shields; but the exit centre maps to the pad's centre, while the streaks
      sit 10-25 m to its left, so they are probably not the circle either. The two ServerEvents sent near
      the exit just before the screenshot (asset 2901457477 on the dead captain, 2563636399 on object 580)
      are common throughout the level (96 and 50 sends), so not exit-specific; their names are not in the
      registry lists. The large round pad is level art (LevelExitPoint has no network component; a
      SpotLight marker sits above it) and stays
- [ ] Multiplayer edge of the per-update re-check: a player whose deployed hero just died but who still
      has living reserves (waiting for the AUTOSWAP or a revive) no longer holds the level open, so
      LevelComplete can fire 1 s later. Consider counting a player with a living squad member or a
      pending revive as still out there
- [ ] `Instance::BeamOutAtLevelEnd` and `UpdateReturnToShip` call each other (bounded today: Request
      clears the pending bit first and mPlayers does not change). Split out a beam-out helper and re-check
      completion once after the loop
- [ ] Server data lacks zelem_teleporter.ServerEventDef (SecurityTeleporter's active effect); not checked
      further. NomadDrone objects (344, 345, 379, 583) spawn "at=0.0,0.0,0.0 by script" and wander near
      the origin: worth a check of its own
- [ ] Watch in the next play test: after the boss horde, the round pad (level art) stays, but no beam-out
      column or glow at its centre, and in live.txt no `EXIT ... condition=BossDead`, no
      `CAST ability=378225108` and no BEAMOUT before RETURN TO SHIP. RETURN TO SHIP appears about 2 s after
      "Horde defeated!" (10 s or 5 s without the boss horde, 0x4e2740); the trace shows BEAMOUT, then
      `LEVEL complete` about 1 s later. If the hexagons or the chevron are still there, take a screenshot
      of the same spot on arrival in the boss arena, before the boss (level art or a render problem; also
      try with the DOF option off). Optional: `EXIT_CIRCLE=true` with `TEST_EXIT_OPEN=true` shows the
      circle at the level's start

Errors, the 19 "attempt to compare nil with number": all from PC_EL_Tank's Plasma Sentinel
(PlasmaSentinelActive, ability 2664879357), one per hit while it was up. Its HandleEvent makes its hit
counter only when GetPrivateTable gives nil, and the server's `nThreadData.GetPrivateTable()` always made
an empty table (since 2026-11-06). The ability summoned no pets, sent no rocks effect and kept its shield
the full 10 s. Not a base3 regression: the afternoon squad had no PC_EL_Tank. "cast=12" in the EVENT line
was the session's 12th cast, not modifier 12 (the BossSecurityTeleporter passive).
- [x] `GetPrivateTable(name)` follows 0x9ff350 for casts, modifiers, behaviours, loose threads and
      objectives: the owner's table, nil until `CreatePrivateTable` (0x9ff2b0, a new table each call).
      `RequestModifierParams` keeps its fill and a `{}` fallback (INFERRED: the client leaves it nil,
      0xa65540, but modifier_knockbackwithimmunity reads `.dirX` unchecked). SetInt/GetInt,
      SetFloat/GetFloat and SetGUID/GetGUID keep their values in `owner.threadValues`, apart from the
      private table (the client's numbered slots at thread context +0xe0). The objectives' own override
      (`privateTableUntilCreated`) is gone. Risk check on the bytecode string constants: no shipped
      script indexes the table without ever making it (unluac drops some CreatePrivateTable calls)
- [x] EVENT lines name their script and agent (`cast=N ability=X agent=A`, `modifier=N guid=G agent=A`);
      CAST lines get ` id=N` after object=
- [x] Self-checks `cast-private-table-nil-until-created`, `modifier-private-table-nil-until-created`,
      `hit-counter-creates-its-table-once`, `plasma-sentinel-active-spawns-pets` (the real script: 2 pets,
      2 rocks effects, the shield off at the 2nd hit, no ERROR) and `event-trace-names-its-script`, all
      wrong at base3
- [ ] INFERRED, open: an unset GetInt/GetFloat/GetGUID slot reads nil here, where the client reads 0 past
      the end of its slot array; the slot count is unbounded here and what fills a cast's slots
      (instance+0x168) is not traced. A named table nobody made can read a shared global through
      __index in the client; here it is nil. Child threads share the parent's owner here, while the
      client gives each its own env that falls back to the parent's through __index (0x8ef2c0)
- [ ] Watch: several shipped modifiers create their table in Tick and index it unguarded in HandleEvent
      or Deactivate (zelemboss_passive, the 1-1 boss; cryosboss_passive, nocturnaspecialmunch,
      nomadbiospecialtwo/three_passive, modifier_gravitystorm, the Lightning/VoodooTempest and
      NocturnaSpecialDrift passives, the Terrify debuffs). The first Tick comes one update after Activate,
      so an event in that window now raises "attempt to index a nil value". Check live.txt for those
      errors (AI on) before adding any guard, and compare the client's Activate -> Tick delay
- [ ] Watch in the next play test: with PC_EL_Tank cast Plasma Sentinel (third ability) and take hits:
      two pets (`MODIFIER started guid=2514276441`), the rocks effect (`SERVEREVENT asset=3824519493`)
      twice, the shield dropping at the 2nd hit, no "attempt to compare nil" ERROR; no new "attempt to
      index" errors from boss scripts (Scaldron twin laser, turret laser sweep) or captain affixes

Session sweep. What base3 got right: no casts, moves, repairs or revives from corpses, one death
animation per death, corpses fade at +10 s (143 of 146); the cash-out (DNA 50, xp 2410500 before and
after, 4 LootRigblock items, the block whole); 1592 SERVEREVENTs, all with existing assets, none at 0,0,0
(the 12 `to=dropped` are template_ability_cone checking 'hitEffect' while the template sets 'hitEvent',
game data); missing.txt a subset of the afternoon's; no server hitch (one-step gaps 50 or 51 ms only);
all 96 hero ObjectTeleports legitimate (23 swaps, 48 NPC Blinks, 21 LightningRogueActive, 4 pads), and
the player's own move or stop no longer echoed (66 -> 0); retry dedupe fired 12 times, each correctly.
- [x] Missed shots stuck at their range end for ever: the last step left a rest of a few 1e-6 m about a
      third of the time, the script never reached its miss and a hero walking onto the spot was hit,
      credited to the dead shooter (390 +20.9 s, 400 +46.2 s, 428 +10.7 s past range). Range left at or
      below 1e-3 m counts as spent (`projectilerange.*`, INFERRED size) in `Locomotion::Projectile` and
      WaitForProjectile's resume test. Unit test: 189 of 400 shots stuck before, 0 after
- [x] Effect indexes stay in the client's 1..16 (0x506d90; 17..20 are the client's own). With all 16
      held, the oldest copy of an effect held more than once goes first (SecurityTeleporter's script
      leaks one powerdown per lock), else the oldest copy (INFERRED); its remove (hardStop) goes before
      the new add, and each eviction is traced `EFFECT evicted object= index= effect= for=`. A script
      still holding an evicted handle would remove the new copy at that index (the client knows only the
      index). The remove and add both go unreliable, relying on in-order delivery
- [x] `[NET] client=N ...` once a minute from RakNet statistics (`raknet/netreport.*`): RakNet 3.902 gives
      no receipt for UNRELIABLE_WITH_ACK_RECEIPT, so the afternoon's counter could never print, and each
      such send stranded one InternalPacket. Unreliable sends go UNRELIABLE (same bytes on the wire).
      `resent=` is approximate (INFERRED: split unreliable messages are resent as reliable, SendBroadcast
      is not counted per client); `resentOfAll=` is its lower bound
- [x] The cash-out is traced: one `CASHOUT player=N ... digest=0x...` line per player, read back from the
      bytes, and `[CASHOUT] sent client=N bytes=714 digest=0x...` in server.log
- [x] A hero's teleport is traced (`TELEPORT ... cause=TeleportObject`). Self-check
      `hero-teleport-is-traced`
- [x] A pursuit retry after the player's own move was answered "chase ended" (17:30:53.9, sync 210, the
      Rogue did not swing). A move or stop now only marks the chase (`CastPursuit::EndByMove`): a retry for
      its sync still casts. INFERRED: how long the marked chase lasts (a newer request, a swap, type 2 for
      the sync, or the 8 s timeout, itself a server choice), the no-slack choice, and the stop (type 4)
      case, assumed by analogy with the move. Self-check `move-keeps-chase-for-retry`
- [x] Spawn overlap: a director spawn takes the point itself when it is clear (0x9fb180, 0x9fe7d0), else
      the candidate with the most room (INFERRED). Horde members keep the +-2 m draw, are put on the mesh
      and drawn again (up to 8 tries) while they would stand on a live creature or an earlier member; a try
      the mesh puts on another island than the spawner's is refused (INFERRED); all refused: the spawner
- [ ] Reviving a fading corpse: a repair can finish 4.9 s into a corpse's 5 s fade, and the revived NPC
      fades at once at its next death. Retail does the same (0x9e5640 zeroes +0x38 only, never the
      fading flag +0x34); not changed
- [ ] WaitForProjectile ignores the homingTargetValidator (the homing mover 0xa30450 calls it each tick);
      also check its resume values against 0xa08a50 (hit id, a bool, x, y, z as three values, remaining)
- [ ] Pets re-send 0x400 every 200 ms while trailing a walking hero (19 pets made about 335 0x91 and 705
      0x95). Fix idea (INFERRED): no new command for a follow of the same kind after a walk merely ended;
      the 0x95 stream must stay
- [ ] NPC stop-go at range, measured per pursuing NPC (a walk end and a new walk within 1 s): 19 over 13
      NPCs (afternoon 17 over 12). A follow command would not help: the client walks remote creatures
      only to the 0x95 partial goal
- [ ] A move in a basic's cooldown tail: RejectPendingBasicAttack answers a held request type 2, where the
      client would keep it and swing after the move (same root as the chase fix)
- [ ] The marked chase of a hero that dies lives until the timeout or the next request (no death path
      forgets it); castpursuit.h's "or a death" end condition is not in the code
- [ ] Pre-existing (upstream 2022 "Stuff" commit): decompiled fragments with Ghidra auto-labels in
      locomotion.cpp (~94 lines), luafunctions.cpp (~48), server.cpp, client.h and heroaction.h break the
      repo rule; they want a separate cleanup commit
- [ ] Watch in the next play test: server.log `[NET] client=` once a minute (read `resent=` next to
      `resentOfAll=`) and `[CASHOUT] sent` with the CASHOUT trace's digest; live.txt no COMBAT from a
      shooter dead longer than its shot's flight, ineffective_common_small (3805399841) at each missed
      shot's range end, no effect index above 16 and any `EFFECT evicted` line, no `cause=chase ended`
      right after a move, TELEPORT lines for heroes, no two director or horde spawns closer than their
      footprints

Merge notes: the three tracks touched different code; the only shared files were modifiercheck.cpp,
levelscriptapi.cpp, instance.h and instancelevel.cpp, which merged without conflicts. The errors track
removed the objectives' private-table override from levelscriptapi.cpp, where the tp track moved the
BossDead override into `Lua::SetExitOpensOnBossDeath`; both are kept. docs/objectives.md, docs/director.md
and the level-end lines above were reworded for `EXIT_CIRCLE` and the nil-until-created private table at
the merge.

## Overnight work of 2026-11-28/29

Three tracks, each on base4 (69074c570) in its own clone, merged in the order positions, campaign, loot
(branch round4 of work-1128/merged; patch work-1128/final4.patch). Nothing is play-tested yet. The keys
below are not in the installed config.xml, so their defaults apply at the next play test.

**Before the first play test:** copy `storage/user/a@a.xml` somewhere outside `storage/` by hand. With
the defaults the first Cash Out saves the account (`SAVE_REWARDS`); afterwards compare the saved file
with that copy: only `<dna>`, `<xp>`/`<level>` and one new `<part>` at the end should differ (the
self-check `account-copy-save-changes-only-the-reward` shows exactly that for a copy of the account,
through the server's own load and save).

**The campaign's Continue is off by default** (`CHAIN_CONTINUE` false, decided after the final review:
the vote after a win in the client's own layout has never reached a client, and every 1-1 finish goes
through it). Play 1-1 once with the defaults, then add `<config key="CHAIN_CONTINUE" value="true" />` for
the second run; if the vote after 1-1 then misbehaves (a crash, a blank planet, no Cash Out), take the line
out again. With it on, `CHAIN_VOTE_TIMEOUT` false turns off only the 150 s automatic cash-out.

**If the end of 1-1 must work as before, start here.** Add these lines to config.xml one at a time,
in this order, if the matching part misbehaves:
- the cash-out screen (one item and three empty slots, where it only ever had four):
  `<config key="LOOT_REWARDS" value="false" />` (base4's cash-out bytes exactly);
- the ship, the Arsenal or the hero editor after a Cash Out: stop the server, copy
  `storage/user/a@a.xml.pre-loot` over `a@a.xml`, and add `<config key="SAVE_REWARDS" value="false" />`;
- a horde wave that never ends (an enemy held outside a closed horde door; live.txt has
  `NAV ... cut=1` lines): `<config key="NPC_DOOR_CUT" value="false" />`;
- a trigger, a pad or the RETURN TO SHIP circle that does not fire while the hero stands in it: click
  once inside it; if that fixes it, the server's walk stopped short (compare the HPOS and DRIFT lines),
  and `<config key="HERO_WALK" value="false" />` is the fallback;
- a hero teleported, beamed out or starting a horde where the player did not walk:
  `<config key="HERO_WALK" value="false" />`; for base4 movement also set `HERO_PURSUIT_WALK`,
  `HERO_MESH_MOVES`, `HERO_MOVE_REPLAN`, `HERO_VELOCITY` and `NPC_DOOR_CUT` false.

Round 5's keys (all default on; see "Round 5 of 2026-11-29" below), in the same way:
- a crash, freeze or error popup right after a level loads (the new machines):
  `<config key="LEVEL_DESTRUCTIBLES" value="false" />`;
- an empty island plate in 1-1, or a machine standing with no plate (the variant roll):
  `<config key="MARKERSET_CLIENT_ROLL" value="false" />` (the old server roll; only the design set's 6
  machines stand);
- 1-1's first horde (now in every run) stuck with its doors shut:
  `<config key="DIRECTOR_FORCE_MARKERSETS" value="zelems_1_Ai_Horde_4.Markerset" />` (the empty variant;
  the roll and the machines stay);
- the vote before a run (a crash at its preload, a wrong leader): `<config key="PRE_RUN_VOTE_FROM_LEVEL"
  value="false" />`;
- a client error when a finished game goes (after a Cash Out or a quit), or a second mission that fails:
  `<config key="GAME_REMOVE_WHEN_EMPTY" value="false" />` and restart recap_server between missions;
  `<config key="GAME_START_CHECK" value="false" />` as well gives base5's game handling exactly;
- the ship or the MapRoom after a raised chain_progression: `<config key="SAVE_PROGRESSION" value="false" />`
  stops further raises; to undo one, stop the server and set `<chain_progression>` back in a@a.xml by
  hand (copying `.pre-loot` back would also undo every reward and squad edit since the first save);
- a problem right at a quit or a logout from a level (a `LOOT progression kept after a leave` line just
  before it): `<config key="SAVE_PROGRESSION_AT_LEAVE" value="false" />` (a quit then keeps nothing, as
  before; a Game Over still keeps the levels won).

### Positions (stage 2a, docs/sync.md "Hero walks now")

Built: the server walks each player's hero between its commands as its client walks it (along the mesh,
in the 15 m window, at its live speed, simulated only), so pads, the exit circle, triggers, orbs,
ranges and the AI see the hero where it is; requests end, keep or turn the walk into a pursuit as the
client's prediction does; closed horde doors cut hero and NPC walks; charges and fears on heroes go on
the mesh and follow a moving target; knockbacks and slides land on the mesh; DRIFT/DRIFTSUM measure
every stamp. 16 commits, 33 unit tests, 52 new self-check verdicts.

| key | default | what |
| --- | --- | --- |
| `HERO_WALK` | true | walk each player's hero between its commands (held on its stamps where the mesh cannot place or path it) |
| `HERO_PURSUIT_WALK` | true | walk a pursuing hero after its target (footprints + 0.9 x the bare ranked range) |
| `HERO_MESH_MOVES` | true | charges and fears on heroes on the mesh, cut at closed doors; landings on the mesh (0xa15240) |
| `HERO_MOVE_REPLAN` | true | server walks on heroes re-planned after a moving target and past 15 m; resume after a knockback |
| `HERO_POSITION_ENFORCE` | false | refuse a TooFast/OffMesh stamp and snap the client back |
| `HERO_VELOCITY` | true | GetLinearVelocity is a hero's walk velocity (enemy leadTarget aim) |
| `NPC_DOOR_CUT` | true | NPC walks stop a footprint short of closed horde doors |
| `HERO_WALK_WITHOUT_MESH` | false | walk heroes in a straight line on a level with no loaded navmesh (the self-checks set it) |

INFERRED: the 250 ms re-plan interval; the 0.5 m resume rule and 5 cm arrived tolerance; the 3 m rule for
stale moves; ending walks at death, undeploy and level start; the door's collision shape and that doors
held NPCs; the 0.25 m NPC door release; the drift margins; that a pursuit goes on after its target dies;
that a charge goes on after a knockback; the abilities' rank for the range check (all 1); the meaning of
GetLinearVelocity; that the original enforced nothing.

Next play test: with `EXIT_CIRCLE` on, one click onto the exit pad should give BEAMOUT within about 1 s;
security pads fire on the first walk-on; DRIFTSUM median about 0.2-0.4 m (it was 1.6-2.1 m), and any
flag=fast/offmesh not after a teleport, jump or swap is news; HJUMP gaps after a knockback; HREQ
when=reply8 result=noslot is the common case; an ability on cooldown while walking gives HREQ
result=refused effect=keep and the hero still arrives; a basic at a fresh corpse in reach stops the hero;
walk at a closed horde door from inside the arena (HNAV cut=1, no GATE teleport); a large DRIFT after
walking into a scitech instrument; with AI on, enemy shots at a walking hero should lead it (else
`HERO_VELOCITY` false) and a wave that never ends next to NAV ... cut=1 means `NPC_DOOR_CUT` false.

### Campaign (stage 4, docs/campaign.md)

Built: the game's 72-level chain table; the next level prepared at LevelComplete; the vote after a win in
the client's own layout naming the next level with Continue enabled; Continue plays the next chain level
in the same game; the between-levels countdown cashes out at 0; every campaign level loads and starts in
the harness; the 1-3 and 2-1 tutorial jobs reach their hordes; Lua timed events stay on the game thread;
new accounts start at 1-1. 11 commits, 22 unit tests, 23 new self-check verdicts plus the `levels` suite.

| key | default | what |
| --- | --- | --- |
| `CHAIN_CONTINUE` | false | true: prepare the next level, show it at the vote after a win, Continue loads it in the same game; false (the default since the final review): base4's votes and timing |
| `CHAIN_UNLIMITED` | true | chain cap 5 (unlimited) whenever Continue is allowed; false: unlock_fuel_tanks capped at 5 |
| `CHAIN_ACROSS_TIERS` | false | refuse Continue 24 -> 25 and 48 -> 49 (the Warp Drive rule) |
| `CHAIN_VOTE_TIMEOUT` | true | the between-levels vote cashes out when its countdown ends |
| `CHAIN_VOTE_SECONDS` | 150 | that countdown, at least 10 s |
| `CHAIN_DEPLOY_TIMEOUT` | false | the vote before a run resends its countdown and deploys at 0 |
| `PHYLUM_CHECK_SUITE` (env) | all | `campaign` or `levels` for `--check-scripts` only |

INFERRED: the cap as unlock_fuel_tanks and no Warp Drive; levels won clamped at 5, star level 0; the 150 s
and 30 s countdowns, the 10 s floor, the resend cadence and the timeout actions; the next level's seeds;
results and the cash-out block per level; the vote's second preload; full health and per-level ability
unlocks at a move; the tutorial job stubs; that the client moves heroes through TunnelTeleporters; a
refused Continue cashes out.

Next play test (the second run, with `CHAIN_CONTINUE` true): the vote before 1-1 should be as before
(base4's bytes, the ship VO line). Finish 1-1: the vote should name 1-2 with Continue enabled and 150 s ("LEVEL next prepared index=2 name=zelems_3 ...").
Continue: the loading screen, then 1-2 ("LEVEL continue", "LEVEL next from=1 index=2 ...", GameStart, no
ObjectCreate between the Continue and GameStart); in 1-2 the HUD, objectives, enemies, the hero, the
SecurityTeleporters, the obelisks and the captain fight. Other runs: Cash Out after 1-1 with Continue
offered; leaving the vote alone (after 150 s "VOTE timeout client=0 action=cashout"); a countdown that
jumps or flickers is the subtype 1 resend.

### Loot (stage 5, docs/loot.md)

Built: the client's loot records and LootPreferences read at startup; the client's loot roll, item level
and difficulty split ported; the cash-out by the game's rules (one item per planet, rarity by the chain's
medals through LootRules.lua, DNA collected from kills, XP earned) on the cash-out and vote panels; the
rewards handed over at the cash-out and saved to the account (atomic save, .bak, a never-overwritten
.pre-loot copy first); in-level DNA, item containers and crystals behind `LOOT_DROPS`;
nGameObject.MarkCantDropLoot. 12 commits, 94 unit tests, 18 new self-check verdicts.

| key | default | what |
| --- | --- | --- |
| `LOOT_PACKAGE_PATH` | data/../../../Data/AssetData_Binary.package | the client package with the loot records, read once at start |
| `LOOT_REWARDS` | true | cash-out by the game's rules, kill DNA and XP on the cash-out and vote panels; false: base4's bytes |
| `SAVE_REWARDS` | true | commit and save the cash-out's DNA, XP and parts (after the .pre-loot copy); false: shown only |
| `LOOT_DROPS` | false | in-level DNA objects, item containers, crystals and their pickups |

INFERRED: the whole cash-out roll (unique 1, 0x64/0x74 chances, no bonus, planets completed, the retries
and fallbacks); the LootRules arguments (tier ceil(d/4), no bonus, lootFind 0); the XP rule (one
ExpectedAvatarLevel span per level, 1-1: 3000); that rewards move only at the cash-out; earned parts'
market_status, usage, status and cost; the in-level gate flag, DNA reach and ids; skipping a marked
object's orbs only with `LOOT_DROPS` on.

Next play test: server.log at start "LOOT loaded rigblocks=2408 suffixes=328 prefixes=338 skipped=0
preferences=yes rules=yes crystals=192". After 1-1 and Cash Out: ONE item in Special or Rarified colours
at level 11 or 16 with its affix words in the name, "CASHOUT player=0 ... chances=17/0" for 2/1/2 medals,
no "LOOT cash-out fell back"; "~n~ DNA Collected" equal to the kill DNA, the vote panel the same, XP 0 for
a@a (level 100 at the cap: XP EARNED and the vote's XP read 0 on every panel, so the XP part cannot be
checked with this account); "LOOT hand-over player=0 dna=.. parts=1", then "LOOT commit at exitGame: grants=1 ...
parts=2408->2409" (a hand-over with no commit means nothing was saved); storage/user then holds
a@a.xml.pre-loot and a@a.xml.bak. Open the Arsenal right after the first cash-out: one more part, the
ship's DNA higher.

### The merge

Conflicts were all two tracks adding beside each other (config keys, CMake lists, new functions,
new ChainVoteData members); each kept both sides. Where the tracks meet:
- `HeroWalker` and `HeroPositionCheck` are per-level systems (created in `CreateLevelSystems`, torn
  down first in `TearDownLevelSystems`), so a chain move starts the next level with no walks, in-range
  slots or drift anchors of the last.
- `Server::CashOut` (campaign: the click, the countdown's end and a refused Continue all go through it)
  hands the chain's rewards over (`Instance::HandOverRewards`, loot), where loot had it on the click only.
  A Continue keeps the RewardLedger, so the cash-out after a chain counts the chain's medals, DNA, XP
  and one item per planet completed (loot's design; campaign's "cash-out per level" now covers only
  the cash-out block's kills and damage).
- The vote after a win in the client's layout (`ChainVoteData::ClientLayoutBytes`) carries the DNA
  collected and XP added from `SetRewards`, as base4's layout does; `vote-block-carries-dna-and-xp` reads
  both layouts now.
- `ResetLevelValues` drops the last level's LOOT_DROPS objects (`mDnaDrops`, `mItemDrops`) at a chain move.
- With `LOOT_DROPS` on, DNA pickups and in-level containers see the walked hero (`HERO_WALK`).

Checks of the merged HEAD: recap_tests 660 of 660 (511 + 33 + 22 + 94; also with DARKSPORE_DATA and
DARKSPORE_ACCOUNT_COPY set). Self-check merged4-srv4 (AI off): exit 0, 758 verdicts against main3-srv's
665, 1 changed (FirstAggro_Roar33 IDLE -> PASS, the known random flip) and 93 new (the tracks' 52 + 23 +
18): all good but campaign-continue-with-ai-mobs, skipped by design with AI off. The known-wrong
thorns-hits-melee-attacker-back and wreath-orbs-strike-and-end are unchanged, and
boss-defeat-return-to-ship-completes-the-level is good, so 1-1 still finishes. PHYLUM_CHECK_SUITE=campaign
with AI on: 23 of 23 good; PHYLUM_CHECK_SUITE=levels: 28 of 28 good (both 0 changed against the campaign
track's own runs). Full run with AI on (merged4-srv5ai) against
the positions track's last AI-on run: 5 changed, all in the base4 AI-on flake set
(notes4/positions/s0-baselines.txt: ability-unlocks-off-keeps-all and within-range-wait-ends-with-walk
good -> wrong; fear-on-a-corpse-plans-once, jump-sends-landing-spot and turn-sends-player-move-0x42
wrong -> good), and the campaign and loot tracks' 41 checks all good. A mutant without the client
layout's rewards (merged4-srv6mut, never committed) reads vote-block-carries-dna-and-xp wrong
(clientLayout=30/40).

What to try first in the next play test, in this order: the manual copy of a@a.xml; the vote before 1-1
as before; 1-1 to its end with the hero walks (exit pad, security pads, DRIFTSUM); the vote after 1-1
(base4's vote: Cash Out only, `CHAIN_CONTINUE` is off); Cash Out (one item, the DNA collected, the
hand-over and the commit lines, the Arsenal; compare a@a.xml with the copy). Then a second run with
`CHAIN_CONTINUE` true: the vote after 1-1 (1-2 named, Continue enabled) and Continue into 1-2. Each
track's full checklist is above.

### After the final review (2026-11-29 morning)

The two final reviews' majors and minors, fixed on round4 after the merge:
- `CHAIN_CONTINUE` defaults to false (major). The rule lets a key default on when the tests and the
  self-check show 1-1 still finishing, and they do, but no check can show how the client parses the vote
  after a win in its own layout, and every 1-1 finish goes through that vote. Off, the end of 1-1 is
  base4's (its vote bytes and 30 s countdown, the encounter's own leader roll); the campaign checks set
  the key on for their own instances, so they still run. Turn it on for the second play-test run.
- `SAVE_REWARDS` stays on (major). The account file was already rewritten by base4's `User::Save` at
  every logout (a@a.xml's time is play test 6's logout), and the new self-check
  `account-copy-save-changes-only-the-reward` (run with env `DARKSPORE_ACCOUNT_COPY` naming a copy; skipped
  otherwise) runs the server's own `User::Load`/`User::Save` on a copy of the user's account under
  ./storage/check: a save with nothing to commit gives the copy's 1,080,212 bytes back exactly, and one
  committed grant changes only `<dna>` (XP is at the cap) and appends one `<part>` (2408 -> 2409); the
  pre-loot copy holds the old bytes. Still: copy a@a.xml by hand before the play test (above).
- A Cash Out [02] hands the chain's rewards over only from the vote after a won level (the client in
  ChainVoting, the chain completed). A stray or early [02] still changes the screen, as base4 did, and
  logs `LOOT hand-over client=.. skipped=not at the vote after a win`.
- A dropped client's vote timer and cash-out flag are erased (`Server::RemoveClient`).
- One planet count: nLootRules[1] and the cash-out item roll take the ledger's levels completed, so the
  medal average past 5 levels stays an average (INFERRED; the panel still shows at most 5).
- The vote's "XP added" starts from the level the cash-out's XP before uses (the mailbox's pending Cash
  Outs included).
- The loot preferences unit test uses made-up values in the file's shape instead of an excerpt of the
  game's file. The chainlevels and difficultytuning tests keep their few lines of element names and
  level names, which are shapes, not tuning.
- New campaign-suite checks: `campaign-chain-cash-out-credits-both-levels` (win 1-1, Continue, win 1-2,
  Cash Out: 2 levels in the ledger, 2 planets and 2 items, the account gets 7 + 11 DNA, both levels' XP and
  2 parts once), `campaign-stray-cash-out-keeps-the-rewards`, `campaign-vote-timeout-hands-over-the-rewards`
  (the countdown's Cash Out, then the commit, once).

Checks after these fixes: recap_tests 660 of 660 (also with DARKSPORE_DATA and DARKSPORE_ACCOUNT_COPY).
Self-check merged4-srv10 (AI off, the final binary): exit 0, 762 verdicts, 0 changed against
merged4-srv4 and 4 new (the three checks above good, account-copy-save-changes-only-the-reward skipped
without its env); against main3-srv still only FirstAggro_Roar33 changed; boss-arena-spawns-captain and
boss-defeat-return-to-ship-completes-the-level good, the two known-wrong checks unchanged. PHYLUM_CHECK_SUITE=campaign with DARKSPORE_ACCOUNT_COPY set (merged4-srv8camp):
26 good, account-copy-save-changes-only-the-reward good; with AI_MOBS on (merged4-srv9ai): 26 good,
campaign-continue-with-ai-mobs good, 0 changed against merged4-srv2ai.

### Morning checks before the play test (2026-11-29)

The patch was applied to the main checkout uncommitted. A read-only pre-play review (1-1's finish with
AI_MOBS on, the account file, crashes and hangs) found no blocker or major, and a verifier confirmed
three minors, now fixed, each with a self-check that reads wrong without its fix (mutant runs):
- An arrived hero that a jump moved (a knockback, a slide, a leap, a pull) was walked back toward its
  old click goal by the next stamp that keeps a walk (a Cancel, a refused request): the arrived walk's
  end now moves to the landing, a jump between two ticks is seen by the jump count, and a stamp in the
  air does not resume an arrived walk (`hero-walk-arrived-stays-after-knockback`, `-after-short-pull`,
  `-with-stamp-in-air`). Open: a client landing later than the server (latency) that sends a stamp from
  its own flight.
- Account saves are flushed to the disk (fsync of the .tmp before the rename, of the folder after, of
  the .bak and the .pre-loot copy; a .pre-loot copy that could not be flushed is removed so the next
  commit makes it again). Not on Windows.
- Cash Outs handed over and not yet committed by a web API call are committed and saved at a Blaze
  logout and at the server's exit, with `SAVE_REWARDS` on only (`campaign-leave-commits-the-rewards`
  drives the real logout and reads the file back; the exit loop is covered by reading only).
- Docs: 1-1 does have an upper floor (z about 33) over the Horde_1 north doors; door cuts ignore height,
  INFERRED harmless there (docs/sync.md).

Checks of the main checkout: recap_tests 660 of 660; self-check work-1128/main4c-srv (AI off): 766
verdicts, against main3-srv only FirstAggro_Roar33 changed (the known flip), all new good but the two
skipped by design; PHYLUM_CHECK_SUITE=campaign with the account copy (main4c-camp): 28 good. Nothing was
written under the install's Server folder. Not yet installed or play-tested.

## Round 5 of 2026-11-29 (after the morning play test)

The morning play test (notes5/log; the findings and their verification in notes5/findings.json) played
1-1 to its end and its Cash Out: the account got 170 DNA and one Special part, as designed. Three things
went wrong. The MapRoom never offered 1-2 (nothing raised chain_progression). The second mission of the
same server run joined the first game's finished instance, so the client got game 1's after-win vote and
cash-out block again (nothing was granted twice). And the machines beside 1-1's island plates were
missing (their DEST_ markers are server-only, and the server never made them). A second run (10:34 to
10:54, `CHAIN_CONTINUE` true in the installed config.xml) showed the vote after 1-1 in the client's
layout and went from 1-1 into 1-2 by Continue inside game 1 (ChainPlayerMsgs [00], [01] and [06], no
Blaze or web call between); its 1-2 could not be finished ("Play test 2 ... and the main checkout's
fixes after it" below).

Three tracks, each on base5 (13246567f, the build installed that morning) in its own clone, merged in
the order game, progress, machines, then merged onto the main checkout's later fixes (main5h, below;
the server installed at 11:32 is main5c, an earlier build of those fixes), with one fix of the final
review on top (branch round5 of work-1128/merged; patch work-1128/final5.patch against base5, and
work-1128/final5-main.patch against the main checkout's current files). Nothing of it is play-tested.
The new keys are not in the installed config.xml, so their defaults apply; the fallbacks are in "If the
end of 1-1 must work as before" above.

| key | default | what | off |
| --- | --- | --- | --- |
| `GAME_REMOVE_WHEN_EMPTY` | true | a game its last player left (removePlayer, a logout, a new login) goes once its client is done (10 s at most, never while a between-levels countdown could still hand over); a new mission first removes every left game | base5's stale game: the Instance keeps UDP 35910; the next mission then fails loudly unless `GAME_START_CHECK` is off too |
| `GAME_START_CHECK` | true | a RakNet Startup failure on the game port is logged and fails finalizeGameCreation (INFERRED: "Unable to start planet") | the silent failure, as in base5 |
| `SAVE_PROGRESSION` | true | a won level's Cash Out raises chain_progression to the highest index won (needs `SAVE_REWARDS`, `LOOT_REWARDS`) | never raised |
| `SAVE_PROGRESSION_AT_LEAVE` | true | a player who leaves mid-run (removePlayer, a logout, a new login) after a won level, with no hand-over and not at the vote, keeps that progression (a grant with only it, at the leave; needs `SAVE_PROGRESSION`) | only a Game Over keeps it, as in the merge before the final review |
| `PRE_RUN_VOTE_FROM_LEVEL` | true | the vote before a run is the started level's own (0x29 leader preload, 0x45 VO) with `CHAIN_CONTINUE` off too | 1-1's constants at 0x29, the encounter's own leader roll, reinfect_zelems at 0x45 |
| `MARKERSET_CLIENT_ROLL` | true | the variant markersets are the client's roll (0x9d6340) from the seed and mask the server sends | the server's own roll on the director's stream; the machines then only from group "none" |
| `LEVEL_DESTRUCTIBLES` | true | the DestructibleOrnament markers of the markersets the client loads stand as networked objects (1-1: 25) | no destructibles |

Both `GAME_` keys false is base5's game handling exactly; each other key false restores base5 for its
part (the tracks' key-off and mutant runs are in notes5/game, notes5/progress and notes5/machines).

### Games that end (track game, docs/campaign.md "When a game goes")

- [x] A second mission in the same server run joined the first mission's still-running game:
      removePlayer only cleared the user's game, the Instance kept its RakNet server on the client's UDP
      port 35910, ResetDedicatedServer removed only the user's current game (none by then), and the next
      game's RakNet Startup failed in silence, so the client reached the old Instance and got its after-win
      vote and cash-out again. Fixed behind `GAME_REMOVE_WHEN_EMPTY`: GameManager keeps a roster of who
      Blaze put in which game (game/gameroster.h); when the last player leaves (removePlayer, a Blaze or
      web logout, a new login), the game is removed once its client has disconnected from RakNet, or 10 s
      on (a Phylum choice), and on its own never while a between-levels countdown could still hand rewards
      over; the game's thread only posts, the Blaze/HTTP thread removes it. A new mission first removes
      every game all players have left, and a joinGame of such a game removes it and finds none; these do
      not wait for a countdown, whose client then cashes out as the game stops
      (`Server::HandOverBeforeClose`, as at the countdown's end), so a client that crashed at the vote
      after a win still gets the chain's rewards. The Instance forgets a leaving player on its own thread
      (`Instance::RemovePlayerOnItsThread`). The RakNet Startup failure is loud behind `GAME_START_CHECK`:
      the log names the port and any game of ours holding it (or a socket error), the game is removed and
      finalizeGameCreation gets GAMEMANAGER_ERR_INVALID_GAME_ID. Self-checks
      `campaign-second-mission-is-a-fresh-game` and eight more, `campaign-login-leaves-the-game-of-a-crashed-client`,
      `campaign-left-game-in-its-countdown-hands-over-when-removed`,
      `campaign-logout-leaves-its-game-through-the-blaze-thread` (all proven by mutant runs);
      tests/gameroster_test.cpp
- [x] The login rejoin: the client's joinGame at every login asks for GID 1 (its account's
      current_game_id, which the server always writes as 1) and waits about 11 s for an answer that never
      comes, as it always has. With `GAME_REMOVE_WHEN_EMPTY` on a new login takes the player out of any game
      it is still in (a client that crashed or was closed in it), and that game goes. INFERRED: that the
      client would have rejoined a kept game 1 (no saved log shows that join answered), and that
      loginPersona never comes while the client plays a live game of the same session
- [x] Continue never leaves the game (run 2 above); api.game.exitGame stays out of the leave paths
      because removePlayer always comes first
- [ ] A [02] from the Spaceship state (a real pre-run Cash Out) still opens the cash-out screen, now with
      the fresh game's empty block; what the original showed there is unknown
- [ ] A RakNet connection lost mid-level without a Blaze leave keeps its game (RakNet's timeout is
      infinite here); only removePlayer, a logout or a new login take a player out
- [ ] Read, not run (no check opens a socket or runs a served game's thread): the RakNet failure path,
      the served loop's UpdateClose and HandOverBeforeClose calls, the erase as a game-thread task, the
      Blaze/web handlers' one-line calls into GameManager::LeaveAllGames, JoinGame and RemovePlayer, and
      StartGame's sweep
- [ ] Whether an error reply to the login joinGame would end the client's 11 s wait sooner (untested)

### Progression (track progress, docs/loot.md "Chain progression", docs/campaign.md)

Stage 5's chain_progression item and stage 4's pre-run vote item above, with the play-test item and
the open ones under them.

### Machines (track machines, docs/level-objects.md)

Stage 2's markerset item and stage 4's destructibles items above. INFERRED on the client's side: that
it lets a hero click a machine, that it draws the "alive" prefab for the ObjectCreate (0x53a760 ->
0x9d6910 -> 0x9d1df0 takes any networked noun), and that its debug markerset override (0x9d4580, app
property 0x99a6aa9) is unset in normal play. The ObjectCreate of a DestructibleOrnament with a combatant
component but no CombatantData has never reached a client; 1-1 sends 25 at level start (3-2 sends
175). With the client's roll the director's stream takes four fewer draws in 1-1, so every later
director draw differs from base5's (they are random per game anyway). A per-run random seed (variety
per run) needs sim+0x7490's other uses checked first.

### Play test 2 of 2026-11-29 (run 2, `CHAIN_CONTINUE` on) and the main checkout's fixes after it

Run 2: 1-1 finished, the new vote layout and Continue worked on the real client, 1-2 (zelems_3) loaded and
was played for about 8 minutes, until its last horde arena could not be cleared. The user quit there (no
Cash Out, so that run's rewards were not handed over). The fixes below were made in the main checkout
(fix5.patch on base5; tag main5h in work-1128/merged, built as main5h-srv's binary; the installed server
of 11:32 is main5c, which has the first three) and merged into round 5:

- [x] Objects outside the object tree's +-2500 box were dropped from it, so in 1-2's last arena (y -2800)
      no shot hit, nothing aggroed by range, and the boss pad, boss spawn and obelisks out there could
      not work. They stay in the root's list now (`game/octree.cpp`, MODIFIER
      `objects-past-world-box-are-found`). Six levels reach past the box: zelems_2, zelems_3, zelems_4,
      tnx173_3, TNX_173, infinity_1. Round 5's machines out there are in the tree too; area queries
      still skip them (`ObjectManager` filters level scenery after the tree's search).
- [x] `nLocomotion.MoveToPointWhileFacingTarget(id, x, y, z, target)` was missing from the list that turns
      a script's x, y, z into a vec3: every strafe ended in a Lua error (156 in that run). MODIFIER
      `strafe-move-takes-numbers`. Strafing mobs are new to the live game: not play-tested.
- [x] Shots stopped at corpses until they faded (10 to 15 s). `nPhysics.SetObjectAsCollidable` was an empty
      stub; the client's shot only finds physics bodies (0xa2f990) and Behavior_Death switches the body off.
      `Object::IsBodyCollidable`, FLIGHT `corpse-is-passed`, `body-switched-off-is-passed`,
      `dead-target-is-passed` (docs/projectiles.md). In run 1 about a third of SoulRavagerBasic's shots did
      no damage, most of them ending at a corpse right in front of the hero.
- [x] `nThread.MoveTowardObject` (0xa08fd0), `nThread.MoveTowardPoint` (0xa08ea0) and
      `nLocomotion.DistanceToObstacle` (0xa0a6e0) exist now (docs/sync.md, Charges): ten charge and pounce
      abilities ended in a Lua error at the call. MODIFIER `move-toward-object-waits-for-reach`,
      `move-toward-point-waits-for-walk`. Not play-tested.
- [x] `nGameSimulator.StartCinematic` answers (a traced stand-in; the camera move is not sent), so the eight
      boss first-aggro scripts run on to hide and show their boss instead of ending in a Lua error.
- [x] A check run (`--check-scripts`) can be stopped by SIGTERM and Ctrl-C again (`timeout` did nothing).
- [x] The ability check's stand-in object has RemoveEffect, UseAbility, MirrorBaseAttributes and
      GetRightDirection, which the real object has: their absence failed abilities here that run in play.
- [x] A run that is quit after a Continue handed over nothing, not even the levels it won: it keeps them
      now (`SAVE_PROGRESSION_AT_LEAVE`, stage 5 above; the final review of round 5). The loot is still
      lost, as at a Game Over.
- [ ] Play-test 1-2 to its end with these (ranged hits in the last arena, the boss pad, the Acid Shell
      strafing), then Continue into 1-3.
- [ ] A held attack request is still cast when its target died while it was held (about 1% of casts in
      run 1 and 2): a wasted swing at a corpse.
- [ ] Still failing in the ability check after this round: GetCurrentThreadID (ThinIce),
      GetQuaternionFromFacingAndPosition (CitadelSpecialThree_LaserZone), StartOverdrive (Overdrive),
      PickupCrystal, NotifyOptionalInteractibleEvent, and the scripts that never finish there. Also
      missing: `nGameObject.GetGraphicsScale` (client 0xa01230: the noun's `graphicsScale` times the
      object's scale; the server's Noun does not read `graphicsScale` yet), which TwinLaser and
      ScaldronBoss_TwinLaser need, and `nThread.WakeUp`, which ThinIce calls with its thread id.
      Checked on levels 1-2 to 2-4 (`work-1128/notes5/solo/level_abilities.py`): every ability their
      enemies and leaders use passes there now, but StealthAttack (1-4's stealther) and
      ShadowBossDuplicate (1-4's boss), which fail on limits of the check itself (a loop it cannot
      end, and a modifier its stand-in objects do not carry).

### The merge

Conflicts were all two tracks adding beside each other (config keys at the end of ConfigKey, CMake
lists, the campaign suite's check list, the key table, the watch list and "Not done" in
docs/campaign.md, the progression and game-removal paragraphs in docs/loot.md); each kept both sides.
Where the tracks meet:
- A left game removed during its between-levels countdown cashes its client out through
  `Server::CashOut` -> `Instance::HandOverRewards`, so that hand-over carries the chain_progression too.
- The progress track's "stop and restart recap_server before every new mission" (it was written before
  the game track's fix) is gone from docs/campaign.md: with `GAME_REMOVE_WHEN_EMPTY` on the next mission
  in the same server run is a fresh game, whose joining player reads the committed account through
  `RewardMailbox::View`. With that key off the restart is needed, as before.
- `Instance::KeepProgressionOfLostRun` walks the players on the game thread, where a leaving player's
  erase now goes too (`RemovePlayerOnItsThread`).
- The destructibles are made after every other level object, so the other level objects keep the ids
  they always had.

The final review found the merge built on base5 while the installed server was already a later build
of the main checkout: installed as it was, the merge would have brought back the 1-2 octree bug (1-2
could not be won) and four more fixed bugs. So round 5 was merged onto the main checkout's state at
12:12 (base5 plus fix5.patch: tag main5h, its 16 files cmp-identical to the main checkout). Git merged
it without conflicts; object.h keeps both round 5's `mLevelScenery` and the main checkout's
`mBodyCollidable`. Where they meet: the octree now keeps objects past its box, so 1-2's machines out
there are in the tree, and `ObjectManager`'s area queries still drop level scenery after the tree's
search; a shot's sweep (`ObjectManager::SweepObjects`, now with `IsBodyCollidable`) takes creatures
only, through that same area query, so a machine still stops no shot. The same review's minor findings: a quit after a
Continue lost the levels won (fixed, `SAVE_PROGRESSION_AT_LEAVE` above), docs/campaign.md still called
the client-layout vote and Continue untried (run 2 ran both), and the checklist below had its log lines
out of order.

Checks of the merged HEAD before the final review (binary sha256 1550fa2e..., on base5): recap_tests 681 of 681 (660 + 6 + 8 + 7; also
with DARKSPORE_DATA and DARKSPORE_ACCOUNT_COPY set). Self-check merged5-srv (AI off): exit 0, 788
verdicts, 0 changed against main4c-srv (the installed build's run) and 22 new, all good (the game
track's 12, progress's 6, machines' 4); 0 changed against each track's own final run; combat PASS 349,
IDLE 58, FAIL 69 as before; FirstAggro_Roar33 PASS; thorns-hits-melee-attacker-back and
wreath-orbs-strike-and-end wrong as known; boss-arena-spawns-captain and
boss-defeat-return-to-ship-completes-the-level good, so 1-1 still finishes. PHYLUM_CHECK_SUITE=campaign
with DARKSPORE_ACCOUNT_COPY (merged5-camp): 49 verdicts, 0 changed against main4c-camp and the three
tracks' final campaign runs, 21 new, all good; account-copy-save-changes-only-the-reward good with
accountChanged=[chain_progression,dna], parts 2408->2409, chain_progression 0->1;
campaign-continue-with-ai-mobs skipped with AI off, as before. Their detail text differs from the
tracks' runs only in game ids, timings, the random next seed and the chain moves' object counts (the
machines track's, with its destructibles). A left game stopped in its countdown hands over with
`chain_progression=1` and commits it (merged5-camp's script-report.txt). PHYLUM_CHECK_SUITE=levels
(merged5-levels): 28 of 28, 0 changed against merged4-srv3levels and both tracks' runs, the same
destructiblesMade on every level. Nothing was written under the install's Server/data.

Checks after the final review (round 5 on main5h with `SAVE_PROGRESSION_AT_LEAVE`; binary sha256
e6f752a8...): recap_tests 681 of 681, also with DARKSPORE_DATA and DARKSPORE_ACCOUNT_COPY. Self-check
merged5-final-srv (AI off): exit 0, 796 verdicts; against main5h-srv (the main checkout's own run) 0
changed and 23 new, all good (round 5's 22 and `campaign-quit-after-continue-keeps-won-progression`);
combat PASS 385, IDLE 62, FAIL 29, as main5h's. Against main4c-srv 40 changed, all FAIL -> PASS (36) or
FAIL -> IDLE (4), the same 40 as main4c-srv -> main5h-srv (the main checkout's charge, StartCinematic
and stand-in fixes), and 30 new (those 23 and the main checkout's 7: `objects-past-world-box-are-found`,
`strafe-move-takes-numbers`, `move-toward-object-waits-for-reach`, `move-toward-point-waits-for-walk`,
FLIGHT `corpse-is-passed`, `body-switched-off-is-passed`, `dead-target-is-passed`). Against main5c-srv
(the installed build's run) no verdict is lost: the 5 the review saw go missing are good, the 40 combat
changes are the same FAIL -> PASS or IDLE, and 25 are new. FirstAggro_Roar33
PASS; thorns-hits-melee-attacker-back and wreath-orbs-strike-and-end wrong as known;
boss-arena-spawns-captain and boss-defeat-return-to-ship-completes-the-level good. Campaign suite with
DARKSPORE_ACCOUNT_COPY (merged5-final-camp): 50 verdicts, 0 changed against merged5-camp and
main5h-campaign, the new check good; account-copy-save-changes-only-the-reward good as before
(chain_progression 0->1, parts 2408->2409). Levels suite (merged5-final-levels): 28 of 28, 0 changed
against main5h-levels and merged5-levels, the same destructiblesMade on every level. The new check
reads wrong with the leave's call removed and, with the at-the-vote guard removed, it and three game
checks read wrong (a doubled grant): merged5-mut2-camp, merged5-mut3-camp. Nothing was written under
the install's Server/data.

### Play test after round 5

Copy storage/user/a@a.xml outside storage/ by hand first. With the installed config.xml
(`CHAIN_CONTINUE` and `AI_MOBS` true):
1. At 1-1's start the log has `Director: markerset ... (client roll ...)` lines and `Level:
   destructibles made=25 failed=0 missingNouns=0`. A crash, freeze or error popup right after the level
   loads: `LEVEL_DESTRUCTIBLES` false.
2. The plate about 12.7 m east of the boss pad at (184, 559) has a tall glowing machine (only
   Smart_Objects_2 has that plate), and so has the design plate 13.6 m east of the pad at (556, -38). An
   empty plate or a machine with no plate: `MARKERSET_CLIENT_ROLL` false.
3. Click a machine up close: the hero swings and nothing happens; from far away: the hero walks there and
   swings; a ranged hero's shots pass through; a full health bar that never drops is expected; heroes
   walk through it. The next attack on a mob works normally.
4. 1-1's first horde (Ai_Horde_1, in every run now): its doors and waves, and 1-1 still finishes (boss
   arena, RETURN TO SHIP, the vote). Stuck: `DIRECTOR_FORCE_MARKERSETS` = `zelems_1_Ai_Horde_4.Markerset`.
5. Cash Out at the vote after the won 1-1 (not Continue). The log then has, in this order (the client
   sends [02], [04], removePlayer, exitGame, then disconnects): `LOOT hand-over player=0 ...
   chain_progression=1`; `GameManager: game 1 has no player (its last player left); it goes once its
   client disconnects`; `LOOT commit at exitGame: ... chain_progression=1`; `GameManager: game 1 is done
   (...)`; `GameManager: game 1 removed (...)`. One hand-over and one commit, and no `LOOT progression
   kept after a leave` line; a@a.xml then holds `<chain_progression>1</chain_progression>`.
6. Without restarting the server, the MapRoom offers 1-2. Pick it: no `RakNet: Startup failed` line; the
   vote before it shows 1-2's own enemies and no VO, with no MISSION COMPLETE and no forced Cash Out;
   zelems_3 (Gnarled Plateau) loads; its boss fight is led by ZelemSpecialOne_Captain. Its 39 machines
   show only that destructibles are made (1-2 has no plates to check the roll against).
7. 1-2's last horde arena and its boss (y about -2800, past the old object-tree box): ranged hits land,
   enemies aggro, the horde's spawners are found (`HORDE start ... spawners=` above 0 in script-live.txt),
   and no `Object outside of root region` line is in the log. Mobs that strafe (the Acid Shell) move
   instead of standing still, with no MoveToPointWhileFacingTarget Lua error. A won 1-2 (with
   `CHAIN_CONTINUE` off) still has a vote titled "DARKSPORE THREAT 1-1" with an odd star level (base4's
   after-win values, not fixed this round): judge it by `LOOT hand-over ... chain_progression=2` and the
   account file.
8. At every login the client waits about 11 s on its joinGame, as it always has: not a hang.
9. A 1-1 replay then starts with 5 abilities unlocked, and the halfway zone and the boss unlock nothing
   more. The pre-1-1 ship VO (reinfect_zelems) is gone only on the first 1-1 played on this build; once
   1-1 is won the client plays no VO at either 1-1 vote, whatever the keys.
10. If the client crashes at the vote after a win and you log in again: `game N goes before its vote
    countdown ended; client 0 cashes out now`, then one LOOT hand-over.
11. With `CHAIN_CONTINUE` on (the installed config.xml): Cash Out after 1-1 first (item 5), so the
    progression is saved whatever comes next. Then a Continue from a won level and a quit in the next one
    from the menu: at the removePlayer `LOOT progression kept after a leave player=0 chain_progression=N`
    (N the highest level won), then `LOOT commit at logout: grants=1 ... chain_progression=N` (or `at
    logout (blaze)`); a@a.xml holds N and the MapRoom offers the level after it. The run's DNA and items
    are lost, as at a Game Over. A quit at the vote after a win without its Cash Out still loses
    that level, unless the countdown's Cash Out comes as the game goes.

### Play test of 2026-11-30 (the round-5 build installed) and the fixes after it

Played: 1-1 (679 s), Continue, 1-2 (zelems_3, 749 s, its last arena and boss finished), Continue, 1-3
(nocturna_4) started, then quit. No Lua error in the run. The trace and the server log are in
`backups/play-1130` (outside the repo). Confirmed working on the real client: the machines stand by the
plates, 1-2's last arena, Continue twice with no server restart, the horde warning.

Reported, with what the trace shows:
- [x] "Squad abilities are probably unlocked too early." 1-1's unlock zone ran its job three times in
      ten seconds (`UNLOCK 3->4`, `4->5`, `5->9`): each hero swap inside the zone is a new object
      entering. A started job now spends its once-only zone (docs/director.md "Once only"; self-check
      `unlock-zone-fires-once-only`, was `unlock-zone-fires-again-on-reentry`).
- [x] "Projectiles of some units in level two go slow and then stop and I don't see when they hit me."
      ZelemBasicRangedHoming's shot is stop-and-go in the client (homingDelay is a period: fly, hang,
      aim again); the server flew it straight. `homingflight.h` now flies it as the client does
      (docs/projectiles.md; doctests `homingflight_test.cpp`). Watch in play: the hit should land when
      the shot reaches the hero.
- [x] "I can unlock the pylons from far away." The touches came from 10 and 15 m and were cast at once.
      A touch from out of the obelisk ability's range (1 to 1.5 m, plus 1 m slack) now waits until the
      server's walk of the hero is there, 2.8 s at most (`Server::HoldInteraction`, `INTERACT_REACH`
      false is the old behaviour). INFERRED: the native reply for a touch out of range was not found.
      Watch in play: `ACTION held ... cause=reach`, then `INTERACT` when the hero arrives; if an obelisk
      can no longer be used, set `INTERACT_REACH` false.
- [x] "It lags when I click the machines." The server answered the swing or shot at once and it hit
      nothing; nothing slow shows in the trace. The machines now break (`LEVEL_BREAKABLES`,
      docs/level-objects.md "Breaking them"): health, hits by clicks, shots and untyped script queries,
      the death ability's explosion and chain, the broken prefab, the DNA, the Stabilizers' slow aura
      and the DestroyAllDestructables objective. Not play-tested: what the client shows at a break is
      not known, and nothing drives the objective in a check.
- [ ] "Sometimes the character bugs out when attacking." Not identified. In the trace 184 of 991
      attack requests were answered `reply=2 cause=held dropped` (a newer request took a held one's
      place); whether that type 2 resets the swing on screen is not known. Ask what it looks like.
- [x] "On level 2 some units don't die properly": "they die and just get stuck instead of playing the
      death animation", "the weird white spider in 1-2" (user, 2026-11-30). Every death sent its death
      state, so the server skipped nothing. Cause found in the client's own state tables
      (Creatures.package type 0x00339479, text): zlm_minn_sp_3_death_melee and _crit, the death of
      ZelemBasicRangedHoming and ZelemBasicMelee, have no `shouldInterruptOthers`, as 16 other deaths
      (the rest of the Zelem spacetime family's and every generic critical death but the melee one), so
      the client's state player (0x4d8e70) does not start them over another animation. Their attacks
      (zlm_minn_sp_05_attack, zlm_minn_sp_3_attack, 1.1 to 1.2 s) do interrupt. A spider killed during its
      attack animation kept standing. Fixed 2026-12-01: such a death is sent again every 300 ms for 2.1 s
      (`DEATH_ANIMATION_RESEND`, game/animstates.h, docs/sync.md "Deaths that cannot interrupt"); the
      table comes from `scripts/animstate_extract.py`, which install.sh runs. INFERRED: that the dropped
      request is the freeze seen (it fits "sometimes" and the monster; not seen on screen), and that the
      native server did something of the kind. Watch in play: a spider killed mid-attack falls within
      about a second; `ANIM ... repeats=` on its death line is the resend. Older leads, not followed: 21
      VerdanthBasicPlunge mobs cast their FirstAggro drop-in two or three times, and 72 died with that
      cast still counted as running.
- [ ] "Should I have just one unlocked catalyst slot?" The slots are an account upgrade bought with DNA
      (unlock_catalysts); this account has 1, and the server's purchase code goes to 4 at the first
      upgrade, so 3 was probably the intended start (docs/loot.md "The catalyst gate"). Not changed.

Checked at the end of the night of 2026-11-30 (build 08c977ed: the three fixes, breakable machines with
their slow aura and objective, overdrive, the catalyst gate): recap_tests 689/689; self-check
`work-1128/main13-srv` 807 verdicts, against main6-srv only FirstAggro_Roar33 changed (it flips at random),
Overdrive went FAIL -> PASS and 13 checks are new and good; campaign suite 50 with AI off and with AI on,
levels suite 28 (`work-1128/main11-*`, run before the last check-only change), none changed, no Lua error.
Nothing of it is installed, play-tested or committed.

Checked on 2026-12-01 (build dd96ef23: the above plus the death resend, nPlayer.PickupCrystal and the
machine objective's count): recap_tests 692/692; self-check `work-1128/main16-srv` 808 verdicts, against
main13-srv one new good and PickUpCrystal FAIL -> IDLE; campaign suite 50 with AI off and with AI on, levels
suite 28 (`work-1128/main16-*`), none changed against main6, no Lua error. Not installed. At the install,
`scripts/animstate_extract.py` must run (install.sh does it) or the death resend stays off.

### The levels after 1-1 (2026-12-01, the user's "check structures and the hordes with the cage for levels after 1-1")

- [x] Hordes: every level's horde markersets use 1-1's callbacks and its door noun (the cage), but the fixed
      variant seed made 11 of the 23 levels after 1-1 draw their empty horde variant on every run (1-2, 1-3,
      2-3, 3-3, 3-4, 4-1, 4-2, 4-4, 5-2, 5-3, 6-3). `HORDE_EVERY_LEVEL` sends each level the first of its
      `<level>_ai_<n>.Markerset` seeds whose roll draws a horde; 1-1 keeps its seed and every pick
      (docs/level-objects.md "Every level has its horde"). The levels suite runs every level's horde end to end
      (`campaign-level-NN-<level>-horde-runs`).
- [x] Structures: about 15 breakable kinds besides 1-1's machines; the levels suite breaks one of each in every
      level (`-structures-break`): each runs its death ability with no script error.
- [x] Tunnels (1-3 and six later levels): the client's `TunnelTeleporter_OnEnter` does nothing in client mode,
      so tunnels did nothing. `LEVEL_TUNNELS` runs the game's TunnelTeleporterModifier from the tunnel's
      trigger; the levels suite walks every tunnel (`-tunnels-work`, 32 tunnels).
- [x] Two functions horde creatures' scripts call: `nGameObject.IsSameSpecies` (0xa03d10) and
      `GetAssetNameWithType` (0xa080d0); self-check `is-same-species-compares-nouns`.
- [ ] Not made: Nocturna's roots (no combatant, TreeRootPassive and the tree death events not run) and the
      type-0 hazards (Cryos ice cracks, Citadel vents and plasma pools, whose passives no object runs).
- [ ] Past 6-4 the `_2`/`_3` enemy nouns are not in the server data by name: they spawn with no health
      (18-4's horde always, 12-4's when rolled). Needs the hash-named tier files read.
- [x] Engine functions the game's scripts call that the server lacks, found by a static scan of every server
      script (`work-1128/notes6/hordes/unbound-for-later.txt`, 37 after leaving out client drawing and test
      scripts): 29 bound in the next section, 8 left with their reasons.

Checked on 2026-12-01 (build 59420008: the above): recap_tests 695/695 (the seed per level against the
client's assets); self-check `work-1128/main21-srv` 809 verdicts, against main16-srv none changed and
is-same-species-compares-nouns new and good; campaign suite 50 with AI off and with AI on (`main21-campaign*`),
none changed, no Lua error; levels suite `work-1128/main20-levels` (build cadf0c50, the same but for the Continue
checks' seed test) 90 verdicts, 89 good: every level starts, every horde runs from 1-1 to 12-4, every structure kind
breaks, all 32 tunnels work; 18-4's horde is wrong (its tier-3 creatures, above). Not installed, play-tested or
committed.

### The 37 unbound script functions (2026-12-01, the user's "start on the functions 1-4's Shadow boss needs, then continue down the list")

Each was read in the client first (its address from the registration code, `work-1128/notes7/tools/luareg.py`;
the notes and the decompiled scripts stay in `work-1128/notes7`, outside the repo). The full list with what the
client does and what the server does is in docs/abilities.md "Functions the later levels and heroes call".
`LATE_SCRIPT_FUNCTIONS` false takes all 29 away again.

- [x] 1-4's Shadow boss: `nGameObject.MarkNotWorthXP` (0xa03f70; kept, nothing reads it: XP is per level here,
      INFERRED that the original gave none for a marked kill), `nMathUtil.DistanceToLine` (0xa0c490) and
      `ClosestPointOnLine` (0xa0c570), which treat the line as a segment (`game/linepoint.h`, doctests).
      The boss's own scripts run end to end in the self-check: below two thirds of its health the passive
      readies a duplicate, the ShadowBossDuplicate cast makes one ShadowBoss owned by the boss that drops no
      loot and is not worth XP, and both slide apart; a minion on the line from the boss to its target moves
      off it (PositionShadowBossMinion, BetweenOwnerAndTarget). Not seen in play.
- [x] In the order they are met after that. Any hero: `nTuning.CriticalRatingPerCritPercent` (one client
      function with DefenseRatingPerPercent), `nTuning.CrystalBonus`, `nPlayer.GetHealthOfCreatureAtDeckIndex`
      and `Max`, `nGameObject.TriggerFalseCollision` (Missile Tempest), `IsVaporized` (beast pet),
      `Set/ResetOverrideMoveAnimationState` (pulls), `GetDanceEmoteAnimationState`, `nPhysics.ApplyImpulse` and
      `ForceClientUpdate`, `nGameSimulator.IsGameSidekicking`. Zelem levels: `SetGravityForce` (kept only),
      `HasAbilityWithDescriptor`. Cryos: `nThread.GetCurrentThreadID`,
      `nMathUtil.GetQuaternionFromFacingAndPosition` (up is +Z, approximate). Citadel: `IsChanneling`,
      `nPhysics.DistanceToTerrain` (always a miss, approximate). Scaldron: `CompareIDs`,
      `nObjectManager.GetObjectsOfType`. Loot and the rest: `DNAPickup` (INFERRED: the server's own pickup),
      `GetTriggerOwner`, `GetAssetID`, `SetOverlayAnimationState`, `nPlayer.UnlockSecondCreature` (tutorial),
      `nBehaviorTree.GetTargetObjectID` (INFERRED).
- [ ] Not bound: `nGameDirector.ActivateMinionSpawn` and `ActivateLieutenantSpawn` (0xa059b0, 0xa05a30 into
      0x9febc0: a random creature of a level config's minions or specials for the difficulty, made at the
      portal, with 5 spawn aggro for every hero). Only the Scaldron boss's enemy portals (6-4) ask. Needs a
      level config loaded by its asset and the director's pick by rank. ActivateMinionSpawn was missing from
      the list of 37 by mistake.
- [ ] Not bound, their scripts are not run by the server and no level or creature names them:
      `nPlayer.PlayersRollForLoot`, `nGameSimulator.SetFirstLootPickedUp` (PickUpLoot: the server has its own
      pickup), `nGameObject.PressSwitch`, `ToggleDoor`, `PickupObject` (no such client function),
      `nGameSimulator.SendActionCancelMessage` (Behavior_MoveToRange: the server has its own walk into range).
      `nGameObject.IntersectsLine` is only in the client's script.
- [ ] Still approximate after this: the gravity orb's and the sinkhole's pull (the client's physics; the server
      keeps the force and moves nothing), the turret beam through walls, slopes for placed walls. The deck
      health check runs with the check's empty squad (0 of 0).

Checked on 2026-12-01, first build (253f2fba: the Shadow boss functions and their four checks): recap_tests
699/699 (four new line tests); self-check `work-1128/main22-srv` 813 verdicts, against main21-srv none changed
and 4 new, all good; campaign suite 50 with AI off and with AI on (`main22-campaign*`), none changed against
main21; levels suite `main22-levels` 90 verdicts, 89 good, none changed against main20 (18-4's horde, as
before); no Lua error in any.

An independent review of the diff then found that `GetTriggerOwner` looked in the wrong volume store (it
could never answer in play); fixed to read the script volumes, with the smaller points it raised (overlay
state 0 sends nothing, a stopped shot's velocity is zeroed, arguments may be missing, a hero in reserve is not
listed, DNA only for a living hero). The new bindings take their arguments as a list, so they share no
destructor with another binding (`script-bindings-keep-their-own-destructor`).

Checked on 2026-12-01, final build (c374b90e: all of the above): recap_tests 699/699; self-check
`work-1128/main24-srv` 824 verdicts, against main21-srv none changed and 15 new (13 checks, all good, and the
two test abilities of the channel check, idle); campaign suite 50 with AI off and with AI on
(`main24-campaign*`), none changed against main21; levels suite `main24-levels` 90 verdicts, 89 good, none
changed against main20 (18-4's horde, as before); no Lua error in any, the gap file five names shorter. One
earlier levels run (`main23-levels`) had 12-4's horde wrong with no kill counted: its tier-2 creatures, which
come by the roll (the open item above), not this work. With `LATE_SCRIPT_FUNCTIONS` false the switch's own
check passes (0 of 15 bound, 0 of 6 answers) and the other twelve are skipped. Not installed, play-tested or
committed.

### Before the next play test: enemy loot, the machines objective, the gravity orb (2026-12-01, the user's "can we do the loot from enemies and machine objective and gravity orb before I test")

- [x] Enemy loot: `LOOT_DROPS` is now true by default (docs/loot.md "In-level drops"): DNA objects and item
      containers on enemy deaths, picked up by walking over them or by a click. Nothing new was built: the
      drop, pickup and cash-out checks already ran with it forced on. With it on by default the full and
      both campaign suites changed no verdict. The DNA noun's own trigger is `DNA_Pickup` at radius 2, which
      is the server's walk-over pickup; DNA_Follow belongs to something else. Catalysts drop from enemies
      only from difficulty 4, so none in 1-1 to 1-3, as in the client's rule. Not seen in play: what the
      client shows of a container and of the pickup. Not built: the lob of a drop.
- [x] The "destroy the machines" objective, end to end: `campaign-level-NN-<level>-machines-objective-counts`
      in the levels suite, for every level with breakable structures (docs/level-objects.md). The game's
      script counted every break and sent the percent, and gave gold with all broken, in 1-1 to 3-1. In six
      later levels (3-2, 4-1, 4-2, 4-3, 5-3, 5-4) it stayed short of gold with everything broken: the server
      gave it every breakable as its starting count, and the script counts only those of NPC type
      Destructible with a marker (Cryos stalagmites and most Citadel structures are Interactable). Fixed:
      `Instance::CountObjectiveDestructibles` (INFERRED rule). All 27 levels with structures now reach gold. `PHYLUM_CHECK_LEVELS_MAX=<n>` runs the levels suite up to level n only.
- [x] The gravity orb (docs/abilities.md "The gravity pull"): read in the client by a research agent
      (`work-1128/notes8/gravity.md`). The client only stores the three numbers (radius, force,
      forceForMover) and moves nothing: the pull was the original server's. The server now keeps them on the
      nouns that have gravityData and, with `GRAVITY_PULL` true, pulls enemy heroes inside the radius by an
      external velocity. Off by default: the whole rule is INFERRED and the server does not follow external
      velocities, so it has to be seen at the Zelem boss (2-4) first. The orb is not in 1-1 or 1-2 (their
      bosses are ZelemSpecialHaster_Captain and ZelemSpecialOne_Captain); it is the Zelem boss's and the
      Scaldron boss's.

An independent review of this round's diff found that the pull could be walked out of (the server compared
with its own note of the pull, not with what the hero still had), that the objective check failed levels with
few structures, and that two doc lines about the orb drop were stale with loot on; all fixed. It also
confirmed that `GRAVITY_PULL` on stops a hero walking normally inside the radius, which is why it stays off.
With loot on, DNA nobody walks over is lost at the level's end, and it goes to whoever picks it up.

Checked on 2026-12-01 (build b95b6721): recap_tests 699/699; self-check `work-1128/main28-srv` 825 verdicts,
against main24-srv none changed and gravity-force-pulls-heroes-in-its-radius new and good; campaign suite 50
with AI off and with AI on (`main27-campaign*`, build 4b469de4, which differs only in one check of the full
suite), none changed; levels suite `main27-levels` 117 verdicts: the 27 new machines-objective checks all
good, and wrong only 18-4's horde (as before) and 12-4's (its tier-2 creatures, by the roll: wrong in three of
the last five runs, good in two). No Lua error in any. Loot drops on by default changed no verdict; one check
(`dna-is-picked-up-by-walking-over-it`) took stray DNA from another check once and now counts only its own.

## Server health

Bugs and gaps noticed along the way that belong to no stage. Pick them up between stages.

- [x] Seed `utils::random`: its generator is never seeded, so every game rolls the same crits,
      catalysts and damage (the director already has its own seeded generator). Seeded now: the server
      takes `RANDOM_SEED` from `config.xml`, or a new seed when it is empty or 0, and prints
      `Random seed: N` at start, so a session's rolls can be played again. Each game's thread takes its
      own stream of that seed when it starts (`utils::random::use_new_stream`, numbered 1, 2, 3 in the
      order games start), so one game does not roll what the game before it rolled. The seed also goes
      to C `rand()`, which is the game scripts' `math.random` in Lua 5.1, and a sign-up no longer
      reseeds `rand()` with the time (`SporeNet::NewAccountId`). `--check-scripts` and
      `--check-heroes` seed only `utils::random`, with std::mt19937's default (5489), the seed the
      unseeded generator had, so their verdicts did not move (`tests/random_test.cpp`,
      `tests/accountid_test.cpp`). Limits: `rand()` is one stream for the whole process, so two games
      at once share it, and a replay needs the same games in the same order
- [x] The server crashes (segfault or abort) when stopped with Ctrl-C. From the core: `~RoomManager`
      destroys `mRoomCategories` before `mRooms`, and the last room's category ran
      `RoomCategory::~RoomCategory`, which erased itself from the map already gone. The room, category
      and view destructors no longer call back into the manager, which owns them; the same callback let
      a room dropped late remove the room that took its id (self-check
      `dropped-room-keeps-its-successor`). `OnExit` also stops every game first. Ctrl-C exits 0 now
- [x] `--check-scripts` crashes at exit in `lua_close`, freeing the `ScriptGaps.Record` closure, after
      every report is written; the d5dbbaf4b build does it too. It exits 139 (segfault) or 134 (abort,
      "double free or corruption", in the same `luaH_free` under `close_state`), which varies from run to
      run since the encounter checks; neither is a regression. Three causes, named from a core and
      AddressSanitizer: (1) sol2 names a lambda's metatable by its function and signature only, so
      `ScriptGaps.Record` (two shared_ptrs) and `ScriptTrace` (`this`) shared one destructor, which read
      past `ScriptTrace`'s block and released garbage. This ran whenever a game's Lua closed, so every
      game's end corrupted the heap in play too. Record captures only `this` now. The self-check
      `script-bindings-keep-their-own-destructor` reports bindings of different sizes under one
      destructor, other than 13 it lists whose captures (`this` and the idOf, aiOf and objectOf helpers)
      have nothing to destroy; same-sized types under one destructor it cannot see. (2) The helper
      `GlobalLua` was a static, closed after sol2's own static names were gone; it is never destroyed
      now. (3) The check's games stayed in `GameManager`'s static map, with the same problem;
      `GameManager::RemoveAllGames` stops them before exit. The check exits 0 now
- [ ] "Creating account…" never finishes in the client, though the account is saved. Not fixed; the
      likely cause, INFERRED and not yet seen in play: the client opens the dialog at its web host +
      `/web/sporelabsgame/register` (0x4a10e0). That host defaults to darkspore.com, and the server's
      `liferay_host` is `SERVER_HOST` with no port; RecapHooks sends either to the server on 8081. So the
      page's origin has no :8081. Its script calls `http://{{host}}/recap/api`, and the server fills
      `{{host}}` with `SERVER_HOST:SERVER_HTTP_PORT` (127.0.0.1:8081), another origin. The browser sends the request,
      so the account is saved, but hides the answer (status 0, no CORS header). The page's error handler
      parses the empty body with JSON.parse, which throws, so it never leaves "Creating account…".
      Next: the `[HTTP]` log now shows the registration's 200 (`recap/api api.game.registration: 1
      served`). If it does and the page still hangs, fill `{{host}}` from the request's Host header, or
      answer /recap/api with `Access-Control-Allow-Origin`
- [ ] The hub chat shows "Network connection was lost" from a service the server does not answer
- [x] Noun `assetId` is written in hex but read as decimal, so it is always 0 (`utils/functions.h:68`):
      read as hex now (`utils::parse_hex_id`); it left the squad HUD without portraits (1-1 play test below)
- [ ] Marker `assetOverrideId` has the same base-10 read (`level.cpp`, 4 nonzero overrides in all markersets).
      Fixing it changes those props to their authored look, so it is a change of its own
- [x] `0x3681d755!GlobalDefinitions.lua not found` at start, from the helper Lua state that only compiles abilities.
      The helper no longer runs global.lua; each game's Lua runs it with the searcher that finds it
      (self-check `helper-lua-runs-no-game-script`)
- [x] Marker rotations are degrees but are given to glm as radians in `ObjectManager::Create(marker)`.
      The client names the field `rotDegrees` (0xf84ae0), and the data runs from -180 to 180.
      `Marker::GetOrientation` converts it, and every user takes it (self-check
      `marker-objects-face-their-degrees`, `tests/marker_test.cpp`). Objects that turn: health obelisks
      (161 of 162 markers turned), boss obelisks (235 of 238), SecurityTeleporter (21 of 35, not drawn),
      BossSecurityTeleporter (12 of 35), LevelExitPoint (6 of 11) and Teleporter.Noun (5 of 14). Doors,
      encounter leaders and spikes already converted. In 1-1, 6 health and 9 boss obelisks now face their
      authored yaw. All but 5 of these markers turn about z alone (the 5 tilt a few degrees); for them
      the order of x and y is glm's, INFERRED, since the client's reader was not found
- [ ] Two self-checks fail since before the Linux work: `thorns-hits-melee-attacker-back`, `wreath-orbs-strike-and-end`
- [x] A Linux `verify.sh` doing what `scripts/windows/verify.ps1` does (build, tests, script check, flight, contract):
      `scripts/linux/verify.sh`. The contract step runs only with `--listing`, as on Windows; Linux has no
      luac for the game's 32-bit, float-number bytecode to make that listing
- [ ] Run the data repair (`phase_gambits.py`, `serverdata_fix.py`) after the server's first extraction by itself,
      not only from `install.sh`, and give `serverdata_fix.py` tests
- [ ] Linux: fullscreen crashes under XWayland and gamescope freezes the intro, so only windowed works
- [x] A second mission in one server run joined the first mission's still-running game, and a game's
      failed RakNet Startup was silent (play test of 2026-11-29): fixed in round 5 behind
      `GAME_REMOVE_WHEN_EMPTY` and `GAME_START_CHECK` ("Round 5 of 2026-11-29" above, "Games that end")

## Risks

- **Enemy AI:** smaller than feared: the client holds most of the AI. The think loop, damage threat and
  leashing must be reconstructed.
- **Movement sync:** the server needs the client's navmesh and its walking rules, or NPCs and heroes keep
  drifting apart. This may be the largest technical job left.
- **Packet formats:** a wrong field can crash the client, as the ability reply did.
- **Lost formulas:** drop rates look recoverable, but cash-out and stat maths may be approximate.
- **The demo:** it may lack some content, which would mean moving to the full game.
- **Unverified data:** several files here have only been identified by name so far.

## Open decisions

- Whether the fork should enable GitHub issues.
- Whether to send fixes to the ReCap project, and the Linux and data fixes to Phylum upstream.
- When to move from the demo to the full game, if a legitimate copy can be found.
