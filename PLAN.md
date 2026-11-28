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
| Client crash on the vote screen | Believed fixed (hero matrix), being tested by hand |
| Linux (Arch, Proton) | Working: builds, `scripts/linux/install.sh` and `play.sh`, windowed only |
| Level 1-1 | Loads; teleporters work; the AI director spawns its enemies, its hordes and its boss fight (`docs/director.md`); played to its end with the boss horde and captain (2026-11-28) |
| Enemy AI | v1 brain ported from the client, behind `AI_MOBS` (`docs/ai.md`); not yet play-tested |
| Server and client agreeing on positions | NPCs are walked on the server along the level's navmesh and streamed as retail did (stage 2a, `docs/sync.md`); play test pending; hero actions follow the client's prediction (steps, busy window, held requests, releases), play test pending |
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
  - [ ] Play-test a horde (`DIRECTOR_FORCE_MARKERSETS` = `zelems_1_Ai_Horde_1.Markerset`) and the boss arena:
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
  - [ ] Pick markerset variants with the client's seed (0x9d6340), so server and client agree, including obelisks
        (the obelisks now follow the server's pick)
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
- [ ] Server-walked hero moves (charges) along the mesh; hero positions from commands checked against it
- [ ] Later: gates and barricades as dynamic obstacles, teleporter links between mesh islands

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
- [ ] Objectives the level cannot run yet: DestroyAllDestructables (no destructibles placed),
      LootCrystals (`nGameObject.DropObject`), FullClear, affixes
- [ ] Check in play which objectives and medals the retail HUD showed, and whether the HUD medal moved
      during a level
- [x] `nEvent.Notify` is a no-op for every script (172 call it), so BeamOutModifier's exit effect and
      many others do not show (bound in C++ since the afternoon play test of 2026-11-28,
      `game/notifyevent.cpp`)
- [ ] Fix `template_ability_cone` dependents and the 23 failing scripts, or confirm the demo lacks their files

Done when: a level can be completed through its boss, with objectives and medals tracked.

## Stage 4: Campaign flow

- [ ] Fix the vote-screen crash (the malformed ObjectivesInit and the per-tick ObjectiveUpdated are gone;
      test the vote after a real LevelComplete)
- [ ] Chain voting between levels, and moving to the next level (cash-out now sends 0xAB on request;
      `Instance::ResetLevelEnd` resets the boss and the level's outcome, but the objectives, the clock,
      the encounters and BeamOutModifier's hidden heroes must be reset too; the vote's timeout does nothing).
      Until then, pick Cash Out at the vote: Continue loads a level the same instance cannot run (no
      director, hordes, exit or objectives, the clock stopped, `LoadLevel` not rerun). The next level's
      enemies and boss must also reach the vote before it: the vote before a run's first level carries
      `ChainVoteData`'s 1-1 defaults, since `LoadLevel` runs after it
- [ ] Support all campaign levels in the level table
- [ ] Fix new accounts starting at 7-1
- [ ] Start new accounts properly, including the tutorial if the demo allows
- [ ] Handle levels beyond world 6, or remove them from the choice
- [ ] Test every level in worlds 1 to 6

Done when: a full run through all six worlds is possible in one session.

## Stage 5: Rewards and progression

- [ ] Read `lua/LootRules.lua` and work out the `lootpreferences` tables
- [ ] Generate items from `lootprefix`, `lootsuffix` and `lootrigblock`
- [ ] Item drops and pickup
- [ ] Real cash-out, replacing the fixed 50 DNA (the medal counts and each player's kills and damage now
      come from the level; DNA, XP, loot chances and healing do not)
- [ ] Crystals from `crystaltuning`
- [ ] XP, levels and `unlockstuning`
- [ ] Save rewards to the account
- [ ] Finish hero editing and equipment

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
- [ ] Ability unlocks, follow-up: the native field-21 start values per level and progress; the account's
      chain_progression is never raised at LevelComplete, so every 1-1 run replays the tutorial unlocks
      (saving it writes the account, its own item). The play test's missing cast animation is not this:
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
- [ ] Why the circle "did nothing": not its 6 m radius. Phylum does not walk heroes, so a hero's server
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
