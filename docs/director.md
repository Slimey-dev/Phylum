# AI director

The director decides which enemies a level uses, where in the level each kind shows up, and how big
each group is. The code is `director.h` (the rules) and `level.h` (the marker and markerset data
they read). Every function is deterministic given a `DirectorRandom`, so tests script the rolls with
`ScriptedDirectorRandom`; the server uses `DefaultDirectorRandom` (`utils::random`).

The server runs it on every level (see "How the server runs it"), and the level's hordes and boss
fight with it (see "Hordes and the boss").

## Where the rules come from

- **Darkspore.exe 5.3.0.103.** The client still has the director's decision code (class
  `cAIDirector`, 0x4d0 bytes, at simulator + 0x558): sorting markers, building the level's enemy
  pool, splitting it over sections and building groups against a budget. It does not have the
  scheduler that decides *when* a group spawns. That ran on the server: the client calls
  `Director::Init(level, populate = false)` (0x4e74b6), its horde and boss triggers (0x9facb0,
  0x9facf0) return without doing anything, and Lua's `ActivateHordeSpawn` (0xa23560) is a stub.
- **Daniel Kline, "The AI Director of Darkspore", GDC 2012.** The director's designer gives the
  wander point chances and the spike table. These are the only source for the scheduler, so
  everything built from them is approximate.
- **darkspin** ([github.com/darkspinnet/darkspin](https://github.com/darkspinnet/darkspin), MIT),
  a Go server, for fallback spike budgets. Its authors label these as local tuning, not retail
  values.

The difficulty used everywhere is the chain level, 1 to 72 (1 on a first run of 1-1). The tier of
a difficulty is ceil(difficulty / 4).

## Ported from the client

| Code | Client | What it does |
| --- | --- | --- |
| `ClassifySpawnMarker` | 0x9fa9b0 | Director kind of a marker's noun |
| `ChooseLevelPool` | 0x9fbd10, 0x9fb530 | The level's 3 minion and 3 special types on a first visit |
| `DefaultSectionBuckets` | SectionConfig asset | How many types each section gets |
| `AllocateSections` | end of 0x9fc430 | Splits the level's types over sections A, B and C |
| `DirectorGroup::Add` | 0x9fba70 | Adds one type to a group if it fits the budget |
| `DirectorAgentAllowed` | 0x9faa40 | Whether the player count leaves room for an agent |
| `BuildMixedGroup` | 0x9fd660 (0x9fe270 type 4) | A group of minions, specials and agents |
| `PickWanderer` | 0x9fe270 type 1 | One minion of a section |

**Marker kinds.** The client compares the noun id with fixed hashes: SpawnPoint_Director 1,
DirectorA 2, DirectorB 3, DirectorHorde 5, HordeTrigger 6, DirectorWanderer 7, DirectorSpike 8,
DirectorBoss 9. Everything else is 0, including SpawnPoint_DirectorC, whose hash appears nowhere in
the exe. The client also maps the id 4 to 1, which no known noun hashes to; that is ported as is.

**Level pool.** On a first visit (any player whose progress, player + 0x125c, is below the
difficulty) the client keeps the firstTimeConfig entries whose difficulty range holds the
difficulty. A list longer than 3 is shuffled (element i swaps with a random one at or before it)
and cut to 3, minions first, then specials. This pool is section 3, and is the same 3 + 3 list
Phylum sends in ChainVoteData.

**Sections.** SectionConfig is 72 buckets of {numMinions, numSpecials, difficulty, chance}. In
`Data/AssetData_Binary.package` (type 0xa38fa119, instance 0x45b7b07c) every tier 1 to 18 has four
buckets, (2, 1), (2, 2), (2, 1), (2, 2), with chance 0. The exported SectionConfig XML is misparsed,
so `DefaultSectionBuckets` writes the buckets out. For sections A, B and C in turn the client:

1. picks a random bucket of the tier that no earlier section took (it needs more than two buckets
   of the tier, or A, B and C stay empty);
2. for section C only, turns a bucket without specials into one minion fewer and one special;
3. draws that many minion and special types from the level pool with a bag. The bags are shared
   by the three sections and refill when they run dry, so a section can get one type twice, which
   makes that type likelier in its groups.

**Group cost.** A random candidate costs (1 + 0.2 × members) × (group challenge + its challenge),
worked out in single precision as the client does (0x9fbaff-0x9fbb26). If that is at most the
budget it joins the group; otherwise that type leaves the candidate list for this group. Groups stop
at 15 members.

**Mixed group.** First a roll caps specials and agents together: under 0.05 no cap, under 0.20 two,
under 0.70 one, otherwise none (and the section's specials are emptied). Then, until the group has
15 members, its last cost reaches the budget or the minion list it used last is empty:

- the client rolls a number and never uses it (0x9fdad2), which is kept so the rolls line up;
- minions come from the group's section while it has fewer than 4, then from the next section
  (A to B, B to C, C to A) and its own together while fewer than 8, then from the whole level;
- specials come from the section for the first 2, then from the whole level;
- a minion is added when there are no specials to take or the cap is reached. Otherwise, if
  agents exist and are allowed, a roll under 0.1 adds an agent (only from difficulty 7); anything
  else adds a special.

Agents are the planetConfig agents of the difficulty. `DirectorAgentAllowed` is the client's gate:
difficulty 7 or more, and fewer agents than one for two players, or the players minus two for more
(none for one player).

The tuning is the client's prop file (group and instance 0x3b01d7f6 in ServerData.package), read in
0x9cf190. The file's values replace the exe's compiled-in defaults:

| Value | Address | Prop |
| --- | --- | --- |
| Cost step 0.2 | 0x14cb084 | 2ccf993d |
| Specials cap rolls 0.05, 0.15, 0.5 | 0x14cb070, 0x14cb06c, 0x14cb068 | a547e347, 5b780357, 61735c75 |
| Agent chance 0.1 | 0x14cb074 | df7e68d1 |
| Specials from the section 2 | 0x14cb078 | 2edb3805 |
| Minions from the section 4, with the next section 8 | 0x14cb07c, 0x14cb080 | e0da6cd6, 9931d732 |
| Agents from difficulty 7 | 0x1164ba4 | dbae1599 |
| Start with a special: off | 0x14cafe7 | 65648990 |
| Orb weights and bases 5, 5, 2, 2 (`docs/orbs.md`) | 0x14cb0c0, 0x14cb0c4, 0x14cb0b8, 0x14cb0bc | 0fa852ca, a280a5fb, c8110459, 0d693b80 |
| Resurrect orbs: 30 s, at most 3, more than 20 kills | 0x14cb0c8, 0x14cb0cc, 0x14cb0d0 | 6f47f962, a635e885, bd1f8de2 |
| Orb shares: health 0.1, mana 0.1, resurrect 0.5 | 0x1164afc, 0x1164b00, 0x1164b04 | 0d36bc12, 159956ff, 9e4b6c55 |

### Where Phylum differs

- `ChooseLevelPool` keeps each noun once. The client does not, but no shipped firstTimeConfig lists
  a noun twice for one difficulty, so the result is the same.
- Only the first-visit pool is ported. The repeat-visit pool (0x9fc150: levelConfig, planetConfig
  and the element configs of 0x9fa7f0) is not.
- The client filters every list by difficulty again when it builds a group. `DirectorEnemy` keeps no
  range, and the pool is built for one difficulty, so that step is left out.
- `PickWanderer` takes no budget (the client checks one through AddToGroup, which every type fits
  without one). When the section has no minions it falls back to the level's minions, then the
  section's specials, then the level's; the client spawns nothing.
- A section number above 3 counts as 3.

## Approximate

These have no client code behind them. Each constant is named in `director.cpp`.

- **Wander points (`RollWanderHit`).** From the talk: a wander point spawns on 18% of first hits and
  25% of hits 2 to 5, and never after the 5th. A spawn is 2, 3 or 4 wanderers instead of one 12, 6
  and 2% of the time. The talk does not say whether hits count per point or per run (darkspin counts
  them per run and starts again after a spawn), so the caller passes the hit number.
- **Spikes (`NextSpikeIntensity`, `SpikeHistory`).** The talk's table picks the next spike from the
  last two and whether the players are doing well:

  | Last two | Doing well | Doing poorly |
  | --- | --- | --- |
  | Hard, Medium | Hard | Medium |
  | Hard, Skip | Hard | Medium |
  | Medium, Hard | Medium | Skip |
  | Medium, Medium | Hard | Skip |
  | Medium, Skip | Hard | Medium |
  | Skip, Hard | Medium | Skip |
  | Skip, Medium | Hard | Medium |

  It never gives two Hard or two Skip spikes in a row, so those pairs act as the opening, which is
  (Skip, Medium). What "doing well" means is the caller's.
- **Spike budgets (`SpikeBudget`).** Hard is 50, 80 and 110 for sections A, B and C (darkspin's
  fallback) and 80 for "any" (darkspin uses B's). Medium is half of Hard and Skip is nothing. The
  difficulty is taken but not used yet: nothing says how budgets grow with the chain level. The
  talk's spike challenge table (n enemies with L of them lieutenants cost (n + 4) × (n + 5L), which
  fits all 128 cells) and the director ints the client loads but never reads (55, 80, 80, 80, 230,
  60, 9 and 250 at 0x14cb000-0x14cb01c, same prop file) are candidates for that. What those ints
  mean is a guess.

## How the server runs it

- **The pool.** `Instance::LoadLevel` takes the level's firstTimeConfig on a first visit
  (levelConfig when it gives no minions, or on a repeat visit) through `ChooseLevelPool` and
  `AllocateSections`, with the chain level as the difficulty. The level pool's three minions and three
  specials also go to the chain vote's six enemy slots, which the client preloads; an empty slot is 0,
  not the hash of an empty name (0x449090 skips an id its table 0x9c5ff0 does not hold, but loads the
  rest unchecked, 0x503e80 -> 0x4f4140). The vote before level N is the only preload of level N's
  enemies and leader, so it is built from level N's own data ([campaign.md](campaign.md)): the level
  is prepared before its vote (`Instance::PrepareLevel`), and with `CHAIN_CONTINUE` on the boss slot
  (record +0x29) holds the prepared leader and agent. The leader is prepared on its own leader stream;
  LevelEncounters keeps its own roll (the draws stay the same) and spawns the prepared leader, tracing
  "HORDE leader override" when they differ. `FinalEncounterNoun` stays unused. For 1-1 that leader is
  ZelemSpecialHaster_Captain, which is no marker's noun, so nothing else preloads it.
- **The next level's pool** is drawn on its own director stream seeded with FNV-1 of the director seed
  and the index (a Phylum choice, INFERRED), which becomes the instance's at a chain move; the first
  level keeps `LoadLevel`'s draws on the instance's stream. A first visit is the client's rule
  (0x9fc445): any player's chain_progression below the index (no player yet, at Blaze CreateGame: a
  first visit, as before).
- **The points.** `Instance::ChooseMarkersets` runs once per game. It takes every markerset of
  group "none" and one of each other group by weight, as 0x9d6340 does: with `MARKERSET_CLIENT_ROLL` on
  (the default) by the client's own roll from the seed GamePrepareForStart sends it, so the server's
  variants are the ones the client draws ([level-objects.md](level-objects.md)); with it off by the
  server's own roll on the director's stream. The obelisks are those of the chosen "obelisks" markerset.
  Each object made from a marker faces the marker's `rotDegrees`, which is in degrees, as the client's
  field name says (0xf84ae0; `Marker::GetOrientation`). Before, `ObjectManager::Create` took it as
  radians, so obelisks and teleporters faced the wrong way. The order of x and y, which only 5 of the
  obelisk and teleporter markers use (a tilt of a few degrees), is glm's (INFERRED).
  `Instance::BuildDirectorSpawner` then makes the wander points from the Wanderer markers and one spike
  set from the Spike markers of each markerset, in the section most of them name, leaving out the spike
  points inside a horde or boss trigger's area.
- **When they fire (`DirectorSpawner`, approximate).** Four times a second, `Instance::UpdateDirector`
  passes the living heroes' positions. A wander point is hit when a hero comes within 25 m of it, but
  not if a hero was already that close when the level started, so nothing spawns on the players. A hit
  rolls `RollWanderHit`; a point that spawns, or has had five hits, is done. A spike set fires once,
  the first time a hero comes within 25 m of one of its points: `SpikeHistory` picks Hard, Medium or
  Skip, `SpikeBudget` gives the budget and `BuildMixedGroup` the group, spread over the set's points.
  "Doing well" is the heroes having half their health or more. On a level with a navmesh a creature
  is placed as the client's SpawnCreature does (0x9fb180, `ScatterSpawn`): up to 8 tries of the
  point moved by up to 10 m along +x and +y, put on the creature's navmesh layer and kept when it is
  reachable from the point (the client's physics check for a blocked spot is left out). Without a
  mesh creatures are set within 2 m of their point.
- **Spawning.** Through `Instance::SpawnCreature`, so a creature reaches the client on the next tick.
  `DIRECTOR_SPAWNS` in config.xml (true by default) turns the director's spawns off.
- **Kill percent.** Each wander and spike spawn is added to `Instance::GetKillTally()`, which
  `nGameDirector.GetKillPercent` reads for DefeatAllMonsters (docs/objectives.md). Horde and boss
  spawns must not be added: the client leaves them out (0x9fadc0). A spawn brought back by a repair
  is alive again in the tally (`Instance::OnObjectRevived`, INFERRED).
- **The boss and the level's end.** The director's boss fields (director+0x14 mBossId, +0x10
  mbBossComplete) are `BossState`. The boss fight's end calls `Instance::OnBossDefeated` (below, "How
  the boss fight runs"); a boss a script names with `nGameDirector.SetBossId` ends it by its death; and
  `Instance::OnBossDead` marks it directly. Then the flag sets, DirectorState takes it to every client
  (whose RETURN TO SHIP is then ready; the level's exit opens only with `EXIT_CIRCLE`, docs/objectives.md). Nothing spawns,
  and no horde runs, once the level is won or lost.

## Hordes and the boss

The code is `levelencounters.h` (joining the pieces to the world), `leveltriggers.h` (the level's
trigger volumes), `levelevents.h` (named events and their listeners), `hordeencounter.h` (one horde's
waves), `directorstate.h` (message 0x8B), `directortuning.h` and `captainaffixes.h`. All but
`LevelEncounters` and `CaptainAffixes` are pure and unit-tested. `DIRECTOR_ENCOUNTERS` in config.xml
(true by default) turns hordes, doors, gates, the boss fight and the level's trigger zones off; `DIRECTOR_STATE` (true), set
false, stops the hordes' and the fight's DirectorState updates after the level's start (the boss's
death still goes, since RETURN TO SHIP waits for it). Both are there in case the client misbehaves.
With `DIRECTOR_ENCOUNTERS` off no boss dies, so the level can only end with `TEST_EXIT_OPEN` on
(docs/objectives.md).
`DIRECTOR_FORCE_MARKERSETS` takes the named markersets instead of the roll for their group, for
testing: with `MARKERSET_CLIENT_ROLL` on 1-1 always has its first horde (Ai_Horde_1); with it off,
`zelems_1_Ai_Horde_1.Markerset` gives 1-1 that horde, which 5 runs in 9 of the server's roll do not have.
`zelems_1_Ai_Horde_4.Markerset` (the empty variant) takes the horde, its doors and gates out of 1-1 and
keeps the client's roll for the rest. A forced markerset changes only the server's own objects: the client
still draws its own roll, and the destructibles follow that ([level-objects.md](level-objects.md)).
`ABILITY_UNLOCKS` (true) starts a level with the abilities its tutorial unlocks locked (below,
"Ability unlocks"); it needs `DIRECTOR_ENCOUNTERS`.

### What 1-1 has

The level's group "Horde" holds `Ai_Horde_1` (weight 2), `Ai_Horde_2` (2) and `Ai_Horde_4` (5, an empty
file), so a run has at most one ordinary horde. The boss arena is in `zelems_1_design_spawners`, which
always loads.

- **Horde 1**: a 15 m sphere at (592, 11) for the first player in (activation 2), once only; three
  spawners, three gates and three doors.
- **Horde 2**: a 60 × 40 × 20 box at (-534, 561) that needs every player inside (activation 3).
- **The boss arena**: `SpawnPoint_DirectorBoss` at (948, 674), a 60 m sphere, activation 2, 2 s dwell,
  once only, event `boss triggered`, no native callback, and the Lua callback
  `nTutorial_SoloSupportUnlock.main`. Four arena spawners listen for `boss triggered`.
- **The 1-1 boss is the level's captain**, `ZelemSpecialHaster_Captain`, "Illust the Accelerator"
  (mNPCType 7, npcRank 3, challenge 75, affixes Swift and Aura Swift), not ZelemBoss, which is 2-4's.

### The levels after 1-1

Every campaign level's horde markersets use what 1-1's do: the same trigger callback
(`HordeTrigger_OnEnterPlayer`), the same listener callbacks (`CloseDoor`, `OpenDoor`,
`ActivateHordeGateTeleporter`, `DeactivateHordeGateTeleporter`, `HordeSpawner_Register`), the same gate
callback and the same door noun (`TestDoor_design_blockin_horde_open`, the cage), surveyed for all 24 levels
by `notes6/hordes/survey.py`. What differs is the count (1 to 5 doors, 1 to 5 gates, 2 to 4 spawners), the
trigger's shape and activation (some need every player inside) and the number of waves.

With the variant seed Phylum always sent, 11 of the 23 levels after 1-1 drew their empty horde variant on
every run and so had no horde. `HORDE_EVERY_LEVEL` (true by default) picks each level's first seed that
draws one ([level-objects.md](level-objects.md), "Every level has its horde"). The levels suite runs each
level's horde end to end (`campaign-level-NN-<level>-horde-runs`): the hero put in the trigger, the doors
closed and the gates on, every spawner registered, "Horde incoming!", every wave spawned and killed by the
check, "Horde defeated!", the doors open and the gates off, with no script error and no missing callback.

Running them showed two functions some horde creatures' scripts call that the server lacked (each a new gap in
the suite's gap file): `nGameObject.IsSameSpecies` (client 0xa03d10: the two objects' noun records compared;
the Zelem packfly's and Scaldron copter's passives, the rooted heal) and `nGameObject.GetAssetNameWithType`
(0xa080d0: the noun's name with its type, "ZelemBasicPackfly.Noun"; modifier_resurrect, the DefeatSameType
objective). Both are in `scriptapi.cpp`, checked by `is-same-species-compares-nouns`. Which creatures a horde
brings is random, so the suite finds such gaps only when the roll brings their creature.

### Ported from the client

| Code | Client | What it does |
| --- | --- | --- |
| `LevelTriggers` | 0xa16130, 0xa161d0 | Activation types: 0 any object, 1 a player, 2 the first player in and the last one out, 3 every player in (the client keeps one inside flag per player slot) |
| | 0xa16810, 0xa168a0, 0xa16260, 0xa163b0 | A dwell starts a timer instead of entering; an exit fires only if the dwell had run out |
| `LevelTriggers::Fire` | 0xa15fb0 | Once only; with a named event a native callback must take the fire for the event to be raised; the Lua callback after either |
| `LevelTriggerArea` | 0xa16f40 | Centred on the marker plus the offset; a box's sizes are full sizes, halved for the physics box |
| `SpawnTriggerReach`, `InSpawnTriggerArea` | 0x9fae10, 0x9fd490 | Spike points inside a horde or boss trigger's area are dropped at load: 1-1's SpikeA3 for Horde 1, one point of SpikeC for Horde 2 |
| `BuildHordeGroup` | 0x9fdd50 (0x9fe270 type 7) | A horde's group (below) |
| `PickBoss` | 0x9fd260 (0x9fe270 type 8) | The levelConfig and planetConfig boss lists in range, shuffled, the first |
| `PickCaptain` | 0x9fcb60 list kind 7 | The levelConfig captains in range |
| `DirectorTuning` | 0xf72660 | HordeDifficultyWave: 4 waves at difficulty 1 to 4, 5 from 5, 6 from 37, 7 from 61. The export calls the table DamagePercentIncrease. OrbDifficultyScale is 5.0 everywhere; the orb drop takes 1.0 past the table (`GetOrbScale`) |
| `LevelEncounters` door callbacks | 0xa64990, 0xa649c0, 0xa648d0 | OpenDoor and CloseDoor set mbHasCollision and the graphics state "door opened" / "door closed" |
| gate callbacks | 0xa64ae0, 0xa64aa0, 0xa1cb20, 0xa1c670 | A gate's box volume exists from "horde triggered" to "horde complete"; whatever enters it gets modifier HordeGateTeleporter with the destination marker's x, y, z as float properties |
| `nGameDirector.ActivateHordeSpawn` | 0xa05920, 0xa16730 | The trigger handle's owner starts its encounter (the client's own, 0xa23560, is a stub) |
| `CaptainAffixes::StartCaptain` | 0x9fe7d0, 0xa175f0, 0xa17560 | A class with elite affixes spawns as a captain: CaptainCreate.NPCAffix's modifier on it |
| `DirectorStateFields` | 0x538ee0, 0xa1d800 | Message 0x8B (below) |
| `GetNPCRank` | 0xa02340 | The class's npcRank, 1 to 3 (the +1 while an ability runs is not ported) |

**The horde group (0x9fdd50).** The client never calls it; only the server did. Rolls, in order: a
Unit for the neighbour section (under 0.5 the one below, else the one above; A's below is C and C's
above is A, but the level, 3, goes up to 4, which is no section), Below(3) for the section whose
specials it uses, a Unit for the specials cap, then one unused Unit per pass.

- Specials cap: under 0.2 by difficulty (2 below 9, 3 below 21, 4 below 33, then no cap), under 0.25
  two, under 0.6 one, otherwise none and the specials are emptied.
- Specials come first while the cap allows; after three the level's specials are used.
- Minions come from the section while fewer than 7, from the neighbour and the section together while
  fewer than 13, then from the level. A list with no types falls back on the level's horde-legal
  minions, and with none of those on all of the level's (0x9fdcc0).
- Only hordeLegal types join. A neighbour past the sections reads the level's asset lists
  (levelConfig, planetConfig and an element config). Phylum keeps only the pool's own six nouns from
  them, since the client preloads only those, and leaves the element config out.
- The tuning comes from the same prop file: 0.35, 0.05, 0.2, 9, 21, 33, 3, 7 and 13 at
  0x14cb104-0x14cb124.

### How a horde runs

1. **Load.** `BuildDirectorSpawner` hands the chosen markersets to `LevelEncounters`: each horde or
   boss marker's spawnTrigger becomes a level trigger, every eventListenerDef a listener of its
   markerset, the doors are made (networked objects, collision off, their defaultGfxState "default
   opened" sent as SetObjectGfxState once the client has them) and the spike points inside a trigger's
   area are dropped.
2. **Trigger.** Every 50 ms the living, deployed heroes (and, near an open gate, creatures) are tested
   against the triggers. Horde 1's native callback `HordeTrigger_OnEnterPlayer` starts its encounter
   and takes the fire, so `horde triggered` is raised in its markerset: the doors close, the gates open
   and the spawners register (`HordeSpawner_Register`, INFERRED to add the spawner to the encounter whose
   event it heard).
3. **Waves.** `HordeDifficultyWave`, or the trigger's waveOverride. For each wave one group of
   `BuildHordeGroup` with the trigger's challengeOverride, else 55, is spread over the registered
   spawners, 2 m around each and not put on the mesh as the director's spawns are (PLAN stage 2). The
   next wave comes when every creature of the last is dead or gone.
   Every new creature gets 5 threat from each hero (Spawn Aggro, 0x9febc0) once the client knows it, if
   its brain runs (AI_MOBS). Horde and boss creatures are not added to the kill tally, so
   DefeatAllMonsters does not count them (the client leaves them out, 0x9fadc0).
4. **End.** When the last wave is gone: "Horde defeated!", the trigger's deathEvent `horde complete`
   (doors open, gates off).

ClientEvent HordeIncoming ("Horde incoming!", 0x1d42121d) shows for the first and the last wave;
HordeDefeated (0x8047eaf4) at the end.

### How the boss fight runs

1. The hero arrives through the BossSecurityTeleporter. After 2 s in the 60 m sphere the trigger fires:
   `boss triggered` registers the four arena spawners and `nTutorial_SoloSupportUnlock.main(handle,
   hero)` runs on a thread of its own.
2. The tutorial job waits 6 s and unlocks the next ability for every player who has not beaten the
   level (below, "Ability unlocks"), waits 9 s more and calls `nGameDirector.ActivateHordeSpawn(handle)`:
   15 s in all, 2 s when every player has beaten the level.
3. That starts the boss encounter: the leader is `FinalEncounterNoun` (below), DirectorState
   mbBossHorde is set, and the waves run as a horde's.
4. A captain comes with the last wave at the boss marker; a planet boss with the first. Once the client
   has it, a captain gets CaptainCreateModifier, which calls `nGameObject.MakeElite` (the class's elite
   affixes, Swift_NPCAffixModifier and Aura_Swift_NPCAffixModifier for Illust) and requests
   CaptainModifier (more health, damage and crowd control resistance). DirectorState then gets
   mbCaptainSpawned (mbBossSpawned for a boss) and mBossId.
5. When the leader is dead and its wave is gone: "Horde defeated!" and `Instance::OnBossDefeated`.
   That marks the boss dead in `BossState` (the level's end, docs/objectives.md), which sets
   DirectorState mbBossComplete (`IsBossDead`, the client's RETURN TO SHIP 2 s later). RETURN TO SHIP
   beams the player's hero out where it stands and then LevelComplete follows (docs/objectives.md).
   Only with `EXIT_CIRCLE` on does the arena's LevelExitPoint open too: its BeamOut takes the heroes
   standing in its circle out the same way. The leader goes
   into `BossState` only then, so its death alone, with its wave still fighting, does not end the
   level. A boss a script named with `nGameDirector.SetBossId` that still lives (Scaldron's second
   stage) ends it instead, by its own death (INFERRED).

### Ability unlocks

The client keeps how many abilities a player has unlocked: LabsPlayer field 21 (client player +0x1370,
its reflection calls it mLockedAbilityMin). Nothing in the client works out that count; it only keeps
what the server sends. The code is `abilityunlocks.h` (pure, unit-tested) and `Player`.

- **The test (0x9c2a60, `AbilityUnlocks::IsUnlocked`).** Index i can be used when i is below the count.
  At a count of exactly 5, index 6 + the current deck index (LabsPlayer field 1) also can: the deployed
  hero's own squad ability, which moves with a swap. 9 unlocks everything; the player's constructor
  sets 9 (0x9c3917). The HUD (0x422820) and the request path (0x4df1f0) use the same test.
- **The unlock (0xa05120, `nPlayer.UnlockNextAbility(i)`).** The player at index i gets one more, and
  anything above 5 becomes 9. The server sends the new count in that player's next LabsPlayerUpdate,
  traced as `UNLOCK player=<i> count=<old>-><new>`. The count is sent once per change and never
  again, so an update that carries it goes reliably (`RakNet::StateReliability`, as the level's
  one-shot state in docs/objectives.md). Lost, the client would keep its old count all level: an
  unlocked button shown locked, or, if the first update were lost, the constructor's 9 with every
  button open while the server refuses the locked ones.
- **Beaten (0xa054c0, `nPlayer.HasBeatenThisLevel(i)`).** The player's chain progression (LabsPlayer
  field 17, the account's chain_progression) at or above the chain level's index, compared signed. 1-1
  is index 1, so an account at 0 has not beaten it. The client's own blink scripts test the same
  field, so the server's unlock and the client's blink agree. The director's first-visit pool still
  uses `ChainVoteData::IsCompleted`.
- **The start (INFERRED, `AbilityUnlocks::StartCount`).** In 1-1 and 1-2 (zelems_3) a player starts
  with what their progress has earned: 3 at chain progression 0, 5 once 1-1 is beaten (1 or more), 9
  once 1-2 is (2 or more); in 1-2 at least 5. Every other level, the Cryos tutorial too, starts at 9:
  a level past 1-2 is reached by the MapRoom only at progress 2 or more (where Earned is 9 anyway) or by
  Continue from 1-1 and 1-2, whose zones already gave 9. The native server's values are not in the
  client. With this table each tutorial unlock opens the button its client script blinks, a beaten
  level starts with what its scripts would have given, and a new account (registered at progress 24)
  has everything everywhere. `Player::ResetAbilityUnlocks` sets it when the player is made; the chain
  level is set before that (CreateGame, then the client connects). The account's chain_progression is
  raised at a won level's Cash Out (`SAVE_PROGRESSION`, docs/loot.md), read when the player is made:
  an account at 0 plays 1-1 from 3; after its first won 1-1 (1) a 1-1 replay starts at 5 and its
  tutorial jobs, which test HasBeatenThisLevel, unlock nothing; 1-2 starts at 5, where only the deployed
  hero's own squad ability is open until its zone, partway through; after a won 1-2 (2) both start at 9.
  With `SAVE_PROGRESSION` off an account at 0 replays both tutorials on every run, as before.
- **The zones.** A plain `triggerComponent` marker (SharedComponentData +0x20) is a level trigger in
  `LevelEncounters`, built as a spawnTrigger's, traced as `ZONE marker=...`. 1-1's
  `TriggerZone.Noun-3` (20 m at 648, -11, 15, 2 s, first player in) runs `nTutorial_RandomUnlock`: 6 s
  after it fires, 3 becomes 4, which opens HUD ability 2 (index 3). The zone is about halfway through
  1-1, just past the first horde's doors near (608, -2), so HUD ability 2 is locked for the first half
  of the level. The boss trigger's `nTutorial_SoloSupportUnlock` takes 4 to 5, the deployed hero's
  squad ability. 1-2's `BossSpawnScriptClient.Noun-1` (marker 2750774706, 20 m at 687.5, -1602.7, no
  dwell, first player in) runs `nTutorial_SupportUnlock`: 6 s after it fires, 5 becomes 9, every squad
  ability. Despite its name it is not at the boss (3307, -3152): it is partway through the level, by
  the teleporter at (645, -1612) and Horde 2's area near (726, -1615). The zones are made whether serverOnly or not (INFERRED), since the server's
  RandomUnlock sits on one that is not. A zone whose Lua is the client's own (RandomUnlockClient and
  SoloSupportUnlockClient in 1-1, SupportUnlockClient in 1-2) finds no function on the server, which
  is reported once. On the Cryos tutorial the zones that run server Lua are IntroOverdriveActivate (it
  does nothing), IntroAbilitySecond (`UnlockNextAbility`, 9 stays 9) and IntroSecondCreatureUnlock,
  which calls the unbound `nPlayer.UnlockSecondCreature` on every entry (not once only).
- **Once only.** The client's fire (0xa15fb0) marks a once-only trigger spent only when a native
  callback or an event took the fire, or its Lua answered true. The tutorial jobs answer nothing, and
  until 2026-11-30 the server did the same, so their zone fired again each time a player walked out and
  back in. In that day's play test, swapping heroes inside 1-1's zone (each swap is a new object
  entering) ran the job three times in ten seconds: 3, 4, 5, 9, every squad ability half a level early.
  Now a zone whose Lua job was started is spent (`LevelEncounters::CallLua` answers true). INFERRED that
  the native server did not unlock again on a re-entry either.
- **A locked index.** The client never asks for one (0x4df1f0 returns -0x2704 first). One that comes,
  before the first update for example, gets a type-2 reject before it is held or paid for, traced as
  `cause=locked`, for a hero's own ability and a squad ability alike. `Object::CanUseAbility` gives
  -9988 for it, as 0x9e0660 does. The native reply code is not known.
- **Config.** `ABILITY_UNLOCKS` (true by default) turns it on. False, or `DIRECTOR_ENCOUNTERS` false
  (no zones would exist to unlock the rest), starts every level at 9, which is what the server sent
  before (it sent 0xFF, which the test treats the same). `AbilityUnlocks::StartCount` takes both.
- **Checks.** Self-checks `unlock-zone-unlocks-ability-two`, `unlock-zone-fires-again-on-reentry`
  (each also needs every field-21 update to go reliably), `ability-unlocks-off-keeps-all` (both keys),
  `boss-start-unlocks-own-squad-ability`, `support-zone-unlocks-squad-abilities` (1-2's zone, 5 to 9
  about 6 s after entry, reliably; a beaten 1-2 starts at 9 and its job unlocks nothing) and
  `locked-index-is-refused`; doctests in `abilityunlocks_test.cpp` and `marker_test.cpp`.
- **UnlocksTuning.** serverdata's `UnlocksTuning.UnlocksTuning` holds the 48 account upgrades (each
  with a LabsUpgrades title, level, cost and image), not ability counts, so it does not give the start.

**Which leader (INFERRED).** Every Zelem levelConfig lists only a captain, and the planet's boss list
gives ZelemBoss to all of them, so the data alone cannot choose. The walkthrough darkspin documented
ends 1-1 with "Illust the Accelerator, Swift Aura, Swift", and the rosters put the planet bosses at
the fourth level of each planet. So a difficulty divisible by 4 gets the planet boss (0x9fd260) and
every other level its captain; when the one it should be has nothing in range the other is taken.

### DirectorState (0x8B)

The client reads it at 0x538ee0 through its reflection reader 0xa1d800: one u8 mask, then each field
whose bit is set, in field order, little-endian. A field that is not sent keeps its value.

| Bit | Field | Bytes | Director | Client readers |
| --- | --- | --- | --- | --- |
| 0 | mbBossSpawned | 1 | +0x0d | HUD parameter and telemetry (0x4e64d0) |
| 1 | mbBossHorde | 1 | +0x0e | Beam-out HUD 2 s after mbBossComplete instead of 11 s (0x4e2740) |
| 2 | mbCaptainSpawned | 1 | +0x0f | HUD parameter (0x4e64d0) |
| 3 | mbBossComplete | 1 | +0x10 | IsBossDead (0xa05850) and the beam-out HUD (0x4e2740) |
| 4 | mbHordeSpawned | 1 | +0x48c | IsHordeActive (0xa05ab0) |
| 5 | mBossId | 4 | +0x14 | A tObjID, mapped to the client's own object (0x538d50); unknown ids become 0 |
| 6 | mActiveHordeWaves | 4 | +0x47c | HUD parameter read as a float (0x4e64d0) |

The server sends all of it at the level's start, and all of it again after any change (the form the
level start has always sent; sending only the changed fields would do the same). One tracker
(`DirectorStateTracker`, in `LevelEncounters`) holds it and `Instance::UpdateEncounters` is its one
sender after the start, for the hordes, the boss fight and the boss's death alike. mBossId is set only
after the leader's ObjectCreate went out (or by `nGameDirector.SetBossId`). mbBossComplete comes from
`Instance::OnBossDead`, with `LEVEL_END` on or off: it is what readies the client's RETURN TO SHIP
button, the way out of both the level's end and the old stand-in. With `DIRECTOR_STATE` off only that
change still goes, as boss complete and the boss id. The old debug reply to a client 0x8B is gone.
It goes reliable and ordered (`RakNet::StateReliability`, server.h), as the leader's ObjectCreate, the
doors' collision update and their SetObjectGfxState do: each goes once, so a lost mbBossComplete left
RETURN TO SHIP unoffered and a lost door update kept the heroes in the horde. On one ordered channel
mBossId always reaches the client after the object it names (0x538d50 maps an unknown id to 0).

### Approximate and INFERRED

- What `HordeSpawner_Register` did (server only, not in the exe).
- The budget 55: the first of the director ints the client loads and never reads (0x14cb000).
- One group per wave spread over the spawners, as a spike set's is, not one group per spawner.
- 2 s from a banner to its creatures, and the next wave as soon as the last is gone (the walkthrough).
- Banners only for the first and last wave: the walkthrough shows two in the arena where the data gives
  four waves.
- When the leader comes, and which of mbCaptainSpawned and mbBossSpawned a captain sets.
- mbBossHorde for the 1-1 arena, from the 2 s beam-out the walkthrough shows.
- mActiveHordeWaves is the number of encounters with a wave running.
- A once-only trigger is spent when it fires as 0xa15fb0 says (a native callback that declines leaves
  it armed).
- Activation 3 counts the players with a living hero in the world.
- Doors are made at the level's start, open; darkspin made them when a horde started. The server does
  not stop walkers at a closed door; the client stops heroes.
- That SetObjectGfxState (0xA6) is what 0xa1fec0 sends: its 16 bytes {id, state, time} match.
- MakeElite applies the class's elite affixes. The client's is a stub, and CaptainCreateModifier is
  the only caller in 1-1.
- `nPlayer.HasBeatenThisLevel` takes the chain level index for the client's game + 8 (0xa054c0
  compares the player's progress with it; the 0..72 range and the tier maths at 0x9bccb0 fit).
- The ability count each level starts with (above, "Ability unlocks").
- The shipped `Condition_BossDead` always says no, so the level's exit stays shut and RETURN TO SHIP
  is the way out. Only with `EXIT_CIRCLE` on does the engine answer BossDead from `BossState`
  (`EngineConditions`), as `nGameDirector.IsBossDead` does (docs/objectives.md, "The level's end").
- The boss fight's end is the boss's death for the level's end (`OnBossDefeated`), not the leader's
  own death.

## Level data

- `Marker::GetSpawnSection` and `Marker::ActivatesSpike` read the marker's
  `<SharedComponentData><spawnPointDef>` (`sectionType` and `activatesSpike`). Either can be
  missing; then they are 3 (any) and true, the defaults of the SpawnPoint_Director* nouns. Every
  director marker in the shipped data sets activatesSpike.
- `Level::GetMarkersetEntries` lists every markerset the level names, in order, with its group and
  weight. An entry's own `<group>` and `<weight>` come first, then the ones after the markers in the
  markerset file, then "" and 1. The client loads every markerset of group "none" and one of each
  other group, chosen by weight (0x9d6340). The level still loads every markerset it lists.
- `LevelConfig::GetMinions`, `GetSpecials`, `GetAgents`, `GetBosses` and `GetCaptains` give the lists
  the director takes as `DirectorClassEntry`. The level's planetConfig (Zelem.LevelConfig) is read too,
  from `levelconfig/0x4119DB14.LevelConfig.xml` when it is filed under its hash.
- `Marker::GetSpawnTrigger` (spawnTrigger: the volume, deathEvent, challengeOverride, waveOverride),
  `GetEventListeners` (eventListenerDef) and `GetDefaultGfxState` read the rest of a horde's markers.
- `Marker::GetTriggerComponent` reads a plain trigger zone's volume (triggerComponent, +0x20).

## Data it depends on

`scripts/serverdata_fix.py` repairs all of the following from Data/AssetData_Binary.package, and
`scripts/linux/install.sh` runs it. Run it again after the installer re-exports the data.

- **challengeValue.** The exported NonPlayerClass XML leaves out challengeValue (NonPlayerClass +
  0x24). Until it is repaired every challenge is 0, every type costs nothing, and every group with
  a budget above 0 fills up to 15. The raw values for 1-1 include ZelemBasicRanged 6,
  ZelemBasicRepair 4, ZelemSpecialHaster 30, NomadSnipe 27 and NomadWithDrone 30.
- **Noun tails.** Nouns with eliteAssetIds are misparsed from that field on, losing
  hasNetworkComponent, isCreature and aiDefinition. That does not change the pool, but those nouns
  will not spawn properly until it is repaired.
- **Markerset groups.** Choosing markersets by group needs the group and weight of each level
  entry, from the data repair or the markerset files.
- **SectionConfig.** Misparsed in the export, which is why `DefaultSectionBuckets` exists.
- **Hash-named nouns.** The export files 195 nouns and 185 NPC classes under the hash of their name
  (`noun/0xFC016279.Noun.xml` is ZelemSpecialHaster_Captain). The noun database gives such a noun the
  name of the class it names when that name hashes to the file's hash (183 of them), and finds a class
  by the hash of the name a noun gives it. That brings in the captains and the tier 2 and 3 enemies.

## Not built yet

- **The client's own scheduler parts:** its spawn records (0x9fb420). Its seeded markerset choice
  (0x9d6340) is followed now (`MARKERSET_CLIENT_ROLL`, [level-objects.md](level-objects.md)).
- **The repeat-visit pool** (0x9fc150), which mixes in the planet and element configs, and the element
  configs in the horde group's asset lists.
- **Survivor hordes** (DirectorTrigger_SpawnSurvivorHorde, 0x9faeb0): none in 1-1.
- **Elites:** SpawnCreature's elite rolls (0x9fe7d0, EliteNPCGlobals) and EliteCreate. Captains are
  built (above).
- The other group types of 0x9fe270 (one special, minions only, level specials, one agent,
  victims), ActivateMinionSpawn and ActivateLieutenantSpawn, and the spawn scatter (0x9fb180) for the
  hordes' and the boss arena's waves: `LevelEncounters::SpawnWave` spawns them itself, 2 m around each
  spawner with no mesh, while the director's wander and spike spawns go through
  `DirectorSpawner::Place` (ScatterSpawn on the mesh; PLAN stage 2).
- Ability unlocks, what is left: the native start counts (the table is INFERRED); the account's
  chain_progression is raised only at the Cash Out's commit (`SAVE_PROGRESSION`), so the in-game copy
  (LabsPlayer field 17) keeps the run's starting value until the next game; a trigger's triggerIfNotBeaten (0xa15fb0, record +0x3d) is not read, and no unlock
  zone sets it; the Cryos tutorial starts at 9, so its two unlocks change nothing; UnlockOverdrive,
  UnlockCrystals and the second creature (fields 19, 20, 22) are not built.
- A late joiner gets no ObjectCreate for the doors, nor for anything else already created
  (`Instance::SendObjectCreate` returns for anything Created; PLAN stage 2a); a per-client create must
  also send each door's collision and graphics state as a horde left them.
- **Orbs**: built (`docs/orbs.md`), apart from the lob and the drop delay.
- **A way out of a stuck boss fight:** the fight waits for its leader's death, so a leader the heroes
  cannot see or reach holds the level up (PLAN, the captain play-test).
- **Difficulty scaling** of enemy health and damage (0x9e2d20) and of spike budgets.
