# Level objects: the variant roll and the destructibles

How the server picks a level's variant markersets the way the client does, and which of the level's
objects it creates because the client never builds them itself. The code is `game/markersetroll.h` (the
roll, pure and unit-tested), `game/destructibles.h` (which markers are destructibles, pure) and
`game/leveldestructibles.h` (making them). The checks are `tests/markersetroll_test.cpp`,
`tests/destructibles_test.cpp`, and the self-check verdicts `level-1-1-variants-are-the-client-roll`,
`level-1-1-machines-stand-by-the-client-plates`, `level-1-1-machines-follow-the-client-draw` and
`hero-attack-on-a-machine-is-refused`. The levels suite (`PHYLUM_CHECK_SUITE=levels`) counts each level's
destructibles.

## The variant roll (MARKERSET_CLIENT_ROLL)

A Level lists its markersets, each with a group and a weight. The client loads every markerset of group
"none" and one of each other group (obelisks, smart objects, spike sets, hordes), which it rolls itself
from the seed GamePrepareForStart sends it: the packet's second field is stored at sim+0x7490 (0x9bdbb0)
and handed with the third field, the condition mask, to the level loader (0x9d6720 -> 0x9d6340). Phylum
sends FNV-1 of `<level>_ai_1.Markerset` as the seed (`ChainVoteData::GetMarkerSet`, a name no file has)
and 1 as the mask (`variantMarkersetMask`), so the client draws the same variants on every run of a level.

The server used to roll its own pick on the director's stream, so in 1-1 it placed the obelisks, spawn
points and horde of variants the client was not showing (this morning: Smart_Objects_1 and Ai_Horde_4
on the server, Smart_Objects_2 and Ai_Horde_1 on the client). With `MARKERSET_CLIENT_ROLL` on (the
default) `Instance::ChooseMarkersets` makes the client's roll instead, from the same seed and mask:

1. Each markerset in the Level's order. One whose conditions are not all in the mask is skipped (no
   shipped markerset has a condition). Group "none" (lowercase FNV-1 0x2ca33bdb) loads at once; the
   others are put in a map keyed by the group's hash (0x9d6280).
2. The generator is seeded (0xae5280: 0 becomes 0xaaaaaaaa). Each draw (0xae52a0) multiplies the state
   by 0x278dde6d and gives int32(state) * 2^-32 + 0.5, or 0 if that reaches 1.
3. The groups roll in ascending unsigned hash order, one draw each, even a group that picks nothing.
   In a group the weights are summed in single precision, each normalised to w * (1 / sum), sorted
   ascending with ties kept in order (0x9d57a0, an insertion sort for groups of up to 28), and the first
   entry whose running sum reaches the draw is loaded (0x9d65e1-0x9d65f6).

The client takes each markerset's group and weight from its own Markerset asset; the server data has the
same values on the Level's entries (the data repair writes them from those assets). Both were compared
for every campaign level, and the roll worked out from the client's own assets, by
`notes5/machines/tools/roll_all.py`: they agree everywhere (infinity_4 names a markerset neither side
has). For 1-1 the client loads AI_SpikeB2c, Obelisk_2, Smart_Objects_2 and Ai_Horde_1 on every run. The
smallest margin between a shipped seed's draw and a pick boundary is 0.0004 (scaldron_1), so the FPU's
precision cannot change a pick; 1-1's "objects" draw is 0.3356 against the boundary at 1/3.

What the server's pick drives, and so what follows the client now: the obelisks (`OnPlayerStart`), the
director's wander points and spike sets, the hordes, their doors and gates and the level's trigger zones
(`BuildDirectorSpawner`, `LevelEncounters`), and with `CHAIN_CONTINUE` the same for a continued level
(its GamePrepareForStart carries its own seed). The destructibles (below) do not take the server's pick
but the client's draw itself (`Instance::ClientDrawnMarkersets`), so a forced markerset or the key off
does not move them. 1-1 now always has its first
horde (Ai_Horde_1), where the server's roll gave it none in 5 runs of 9. The roll takes no draw from the
director's stream, so the draws after it (the encounters' rolls, the spawns) shift; they are random per
game anyway. `DIRECTOR_FORCE_MARKERSETS` still replaces a group's pick for the server's own objects, for
testing (the client then still draws its own). With the key off, the server's own roll as before.

INFERRED: the reproduction has not been checked in game. The way to check it: in 1-1, the plate 12.7 m
east of the boss teleporter pad at (184, 559) exists only in Smart_Objects_2, and now has its machine.

INFERRED too: that the client's debug override is unset in normal play. 0x9d6340 first asks 0x9d4580,
which reads app property 0x99a6aa9 (0x9d4591). When that property names a group other than "none", the
client loads every markerset of that group and of "none" and rolls nothing (0x9d6411-0x9d642c). Nothing
in Phylum sets it.

## Every level has its horde (HORDE_EVERY_LEVEL)

The seed above is fixed per level, so each level draws the same variants on every run. For 11 of the 23
levels after 1-1 that draw is the horde group's empty variant (1-2's `zelems_3_Ai_Horde_4`, 1-3's
`nocturna_4_Ai_horde_5`, and 2-3, 3-3, 3-4, 4-1, 4-2, 4-4, 5-2, 5-3, 6-3), so those levels never had a horde,
its doors or its gates. With `HORDE_EVERY_LEVEL` on (the default) `Instance::PrepareLevel` sends, as
GamePrepareForStart's seed, the first of FNV-1 of `<level>_ai_1.Markerset`, `_ai_2`, `_ai_3` and so on whose
roll draws a markerset holding a horde trigger (a `SpawnPoint_HordeTrigger` marker with a spawnTrigger;
`PickHordeSeed` in `game/markersetroll.h`). The first is the seed sent before, so a level that already drew a
horde (1-1 among them) is as before. `ChainVoteData` keeps the seed for that level only
(`SetMarkersetSeed`), so the server's own pick (`ChooseMarkersets`), the destructibles (`ClientDrawnMarkersets`)
and GamePrepareForStart all use it. With `CHAIN_CONTINUE` a continued level gets its own.

Every campaign level finds one by its seventh seed; the picks, from the client's own Level and Markerset
assets (`notes6/hordes/seeds.py`, which the unit test `every campaign level gets a horde seed, the one the
client's assets give` compares with the server data):

| level | attempt | horde | level | attempt | horde |
|---|---|---|---|---|---|
| 1-1 zelems_1 | 1 | Ai_Horde_1 | 3-3 verdanth_2 | 4 | AI_Horde_1 |
| 1-2 zelems_3 | 2 | Ai_Horde_3 | 3-4 verdanth_4 | 2 | AI_Horde_2 |
| 1-3 nocturna_4 | 7 | Ai_horde_3 | 4-1 infinity_2 | 3 | AI_Horde_1 |
| 1-4 nocturna_1 | 1 | Ai_horde_4 | 4-2 infinity_3 | 2 | AI_Horde_3 |
| 2-1 verdanth_1 | 1 | AI_Horde_3 | 4-3 cryos_1 | 1 | AI_Horde_2 |
| 2-2 verdanth_3 | 1 | AI_Horde_2 | 4-4 cryos_2 | 2 | AI_Horde_1 |
| 2-3 zelems_2 | 3 | Ai_Horde_2 | 5-1 nocturna_3 | 1 | Ai_horde_3 |
| 2-4 zelems_4 | 1 | Ai_Horde_2 | 5-2 nocturna_2 | 4 | Ai_horde_5 |
| 3-1 cryos_4 | 1 | AI_Horde_1 | 5-3 infinity_1 | 2 | AI_Horde_3 |
| 3-2 cryos_3 | 1 | Ai_Horde_2 | 5-4 infinity_4 | 1 | AI_Horde_2 |
| | | | 6-1 scaldron_2, 6-2 scaldron_1, 6-4 scaldron_4 | 1 | AI_Horde_3 |
| | | | 6-3 scaldron_3 | 2 | AI_Horde_3 |

The tutorial has no horde group and keeps its first seed. A level whose seed moved also draws other obelisk,
machine and spike variants than before; the server follows the client's draw for all of them, as it does for
1-1.

The seed is the only thing GamePrepareForStart's second field feeds: in the client, sim+0x7490 is written by
0x9bdbd9 (and cleared by 0x9beb43, 0x9c12c0) and read only at 0x9bd334, which passes it with the mask
(+0x7494) to the level load (0x9eebc0). INFERRED: that the load uses it only for the variant roll.

INFERRED too: the original may have sent a seed per run, so a run could draw a level's empty variant and
have no horde. `HORDE_EVERY_LEVEL` false sends the first seed whatever it draws, as before 2026-12-01.

## The destructibles (LEVEL_DESTRUCTIBLES)

The client's level loader builds a marker itself only when 0x9d3720 gives it the client side (0x100):
terrain, props, the island plates. A noun of type DestructibleOrnament (0x13FBB4) gets the server side
(0x200), and 0x9d5d40 builds those only when the simulator runs as the server, so 1-1's tall glowing
machines beside the island plates (DEST_prefab_islands_instrument_scitech_3, _11 and _11_noShadow,
"Gravitic Regulator", and the larger _7, "Gravitic Stabilizer") appear only when the server sends their
ObjectCreate. Phylum made none. Each of 1-1's plates has its machine 3.6 to 4.9 m from its centre.

With `LEVEL_DESTRUCTIBLES` on (the default), at the first player's start, after every other level object
(so those keep their object ids), `LevelDestructibles` makes every marker whose noun is a
DestructibleOrnament in the markersets the client loads (`Instance::ClientDrawnMarkersets`). With
`MARKERSET_CLIENT_ROLL` on, that is group "none" and the client's rolled variants, whatever
`DIRECTOR_FORCE_MARKERSETS` gives the server. With it off, the server cannot tell which variants the client
drew, so it uses group "none" only: 1-1 then gets zelems_1_design's 6, whose plates the client always
draws, and no machine stands where the client drew no plate. For 1-1 with the roll that is 25: 6 of
zelems_1_design and 19 of zelems_1_Smart_Objects_2 (`level-1-1-machines-follow-the-client-draw` runs 1-1
with Smart_Objects_1 forced, with the roll on and off). Each is made from its marker as the doors are
(`ObjectManager::Create(marker)`): the marker's noun, position, orientation, scale and id, and the noun's
team (0). Unlike a door, the noun has an NPC class (`DEST_prefab_*.NonPlayerClass`, whose ClassAttributes
file the server finds), so each machine is sent:

- its ObjectCreate (the client's create path, 0x53a760 -> 0x9d6910 -> 0x9d1df0, takes any noun and
  registers one with a network component; every DestructibleOrnament noun has one);
- an attribute block (AttributeDataUpdate): MaxHealth from the class's baseHealth 1, scaled as for an NPC
  (`ENEMY_SCALING`: 0.6 in 1-1), and CriticalRating 5;
- an agent blackboard (AgentBlackboardUpdate), as every object with an NPC class gets;
- the noun's default graphics state ("alive", or the marker's own when it has one) as SetObjectGfxState,
  once the client has the object.

No CombatantData goes out, since the server makes it only for creatures, and the machine's health on the
server is 0. In client mode the client's combatant set-up (0x9d8e60) writes a placeholder 100 into its
health and max health (+0x40/+0x44), so the client holds a combatant at 100 that never changes. Its update
handlers check for the component first, so the attribute block cannot crash it. INFERRED: that the client
then draws the "alive" prefab and shows at most a full health bar that never moves.

They are level scenery (`Object::IsLevelScenery`):

- No collision. The nouns have affectsNavMesh false and the navmesh has no hole at any 1-1 machine, so
  the server's walks go through them; with collision the client's physics would stop a hero where the
  server's walk goes on. INFERRED that the client then lets heroes and mobs through the machines.
- No AI and no passive: their AI is dropped and `StartPassive` skips them (the Stabilizer's
  InstrumentSlowAura waits for the machines to be breakable).
- No area query finds them (`ObjectManager::GetObjectsInRadius`, `GetObjectsInRegion`, so also the
  sweeps, the AI's perception, area attacks, trigger volumes and death witnesses), and a script's
  TakeDamage or Heal on one does nothing and sends no damage number.
- A hero's click on one. INFERRED that the client lets it (team 0, a combatant component): no client
  code is cited for its pick or target filter, and the self-check sends the request itself. On the server
  the swing is answered, played and lets go of the hero, and the next request is answered; its hit
  reaches nothing (a machine has no health on the server, so it is no hostile target, and the swing's arc
  does not find it). The Sentinel's swing pays as one at the air does; a script that checks its target
  first pays nothing and has its announced cooldown cleared (`EndUnpaidRequest`)
  (`hero-attack-on-a-machine-is-refused`, a melee Sentinel 2 m from the machine). A click from further
  away goes through `CastPursuit`, which does not look at the target's type, so the hero walks to the
  machine and then swings. A ranged basic's shot sweeps creatures only (`Locomotion::SweepCreatures`,
  and area queries leave scenery out), so it flies through the machine and can hit a mob behind it.
  What the client shows meanwhile (the health bar, the swing at the machine) is not known.

Left out and listed by the levels suite: DEST_ markers whose noun the server does not have (scaldron_3's
DEST_scaldron_plant_small_3, absent from the client's packages too) and DEST_ nouns of another type (the
cryos ice cracks, the citadel factory vents and plasma pools have nounType 0; the vent without an NPC class
is drawn by the client itself). Per level (levels suite, with `HORDE_EVERY_LEVEL`'s seeds): 1-1 25, 1-2 25,
1-3 45, 1-4 32, 2-1 25, 2-2 39, 2-3 14, 2-4 49, 3-1 12, 3-2 175, 3-3 20, 3-4 42, 4-1 69, 4-2 47, 4-3 42, 4-4 8,
5-1 60, 5-2 25, 5-3 76, 5-4 77, 6-1 36, 6-2 43, 6-3 9, 6-4 22, the tutorial none (with the first seeds 1-2 had
39, 2-3 17, 3-4 20, 4-1 70, 4-2 40, 5-2 22, 6-3 10).

With the key off, none are made, as before.

## Play test and rollbacks

- In 1-1 the plate 12.7 m east of the boss pad at (184, 559) (Smart_Objects_2's only) has its machine,
  and so has the design plate 13.6 m east of the security pad at (556, -38) (there whatever is rolled).
- The roll is wrong if a plate is empty, or if a machine stands alone with no plate under or beside it
  (with another Smart_Objects drawn by the client, the boss-pad machine 3352690090 at (197.4, 556.1)
  would stand on bare ground: the nearest plate of Smart_Objects_1 is 27.4 m from it, of Smart_Objects_3
  72.6 m). Then set `MARKERSET_CLIENT_ROLL` false: the server's own roll comes back and the machines
  shrink to the design set's 6, which are right whatever the client drew. `LEVEL_DESTRUCTIBLES` false as
  well takes them all away, as in base5.
- A crash, freeze or error right after the level loads points to the destructibles' ObjectCreates
  (25 in 1-1, 175 in 3-2): set `LEVEL_DESTRUCTIBLES` false.
- With the roll, every 1-1 run has Ai_Horde_1 (the horde behind three doors near (608, -2)), which play
  has rarely seen. The horde's next wave waits until every creature of the last one is gone, with no
  timeout, and wave members are still placed within 2 m of their spawner with no mesh (PLAN, director),
  so one stuck in a prop would keep the doors shut. To take only the horde out and keep the roll and the
  machines: `DIRECTOR_FORCE_MARKERSETS` = `zelems_1_Ai_Horde_4.Markerset` (the empty variant; the server
  then makes no doors or gates, as when its own roll picked Horde_4). `MARKERSET_CLIENT_ROLL` false also
  takes the horde out in 5 runs of 9, but brings back random variants and leaves only 6 machines.
- Expected while the machines cannot break: a click walks the hero over and swings at nothing; ranged
  shots pass through; the machine may show a full health bar that never drops; the hero walks through it.
- After a Continue to 1-2 (`CHAIN_CONTINUE`, on in the installed config) its 39 machines show only that
  the destructibles are made: 1-2's Smart_Objects sets hold machines only (no plates), so nothing there
  shows whether the roll is right. The full and levels self-checks run with `AI_MOBS` off; only the
  campaign suite's `campaign-continue-with-ai-mobs` has mobs thinking near them (their perception
  leaves scenery out).

## Not built yet

- What the client shows on its own at a machine's death is not known (below, "Breaking them").
- A per-run seed: GamePrepareForStart could send a random seed to bring back variety; whether the client
  uses sim+0x7490 for anything else has not been checked.
- infinity_4 lists infinity_4_plants, which neither side has. The server takes its empty group as "none";
  what the client does with a markerset it cannot load (whether it takes a draw) is not known.

## Breaking them (LEVEL_BREAKABLES)

Built on 2026-11-30, after the play test's "I saw the machines, cannot destroy them yet, and it lags when I
click them". Not play-tested. With `LEVEL_BREAKABLES` on (the default) a machine whose noun has
`hasCombatantComponent` and an NPC class is made breakable (`Object::MakeBreakable`):

- It gets combatant data at full health, which is its MaxHealth attribute: the class's baseHealth (1 for
  every instrument) scaled as an NPC's, 0.6 in 1-1. So any hit that lands breaks it. The client is sent a
  CombatantDataUpdate for it, which replaces the placeholder 100 of its own set-up.
- It is targetable (the blackboard's flag), and with health above 0 on team 0 it passes
  `ValidateHostileTarget` for a hero and for an enemy alike.
- A script's `TakeDamage` on it lands (the gate in `luafunctions.cpp` lets a breakable one through).
- A shot's sweep takes it as a body (`Locomotion::SweepCreatures` asks for Creature and
  DestructibleOrnament with the breakables): a shot aimed at it or crossing it hits it, by the shot
  noun's own target rule (enemies: another team than the shot's).
- A script's own area query (`nObjectManager.GetObjectsInRadius`, both forms) finds it when the script
  asks for no type or for its type. Most area attacks ask for creatures only and so still miss it.
  INFERRED: which of the client's queries took destructibles in was not read.
- The server's own queries still leave it out: the AI's perception (by type), trigger volumes, the death
  witnesses, the spawn placement. It still has no AI and no collision.
- It runs its AIDefinition's passive (`Instance::StartPassive`). Only the Gravitic Stabilizers have one
  (scitech_7 and _8): InstrumentSlowAura, a 12.5 m volume that puts ZelemSlow on the machine's enemies
  (`IsEnemy`, so heroes and mobs alike, INFERRED from the script's helper) and an effect on the machine.
  It ends with the machine (`machine-slow-aura-slows-until-broken`).
- The DestroyAllDestructables objective is no longer left out when the level has breakable machines.
  The script counts each Death whose object has NPC type Destructible and a marker id: gold at 90 %, silver
  at 70 %, bronze at 50 %. `nObjective.GetRegisteredDestructibles` is the number of standing breakables of
  that kind (`Instance::CountObjectiveDestructibles`; INFERRED: the native count's rule was not read). Some
  breakable structures are of another NPC type (Interactable: Cryos stalagmites, most of the Citadel's):
  they break, and the objective does not count them. Counting every breakable, as the server did until
  2026-12-01, left the objective short of gold with everything broken in six levels (3-2, 4-1, 4-2, 4-3,
  5-3, 5-4), which the levels suite showed. The self-checks cover
  what the script reads (`machine-is-found-by-shots-and-scripts-only`: the count, the NPC type, the marker
  id; `machine-explosion-breaks-its-neighbour`: the count going down). The levels suite runs the objective
  end to end in every level with breakable structures (`campaign-level-NN-<level>-machines-objective-counts`):
  it scores the objective where the level stands (no medal below half broken), breaks every structure still
  standing, and expects each break counted and sent as the script sends it (the percent broken, or the next
  25 % step as a shown report when the percent has reached it; with fewer than four structures the steps lag
  behind, so the last number sent is below 100), and gold. Not seen in play: how the client shows the progress and the medal.

Its death (`Instance::OnObjectDeath`): it stays where it stood, at no health, in its "dead" graphics state
(the broken prefab), whatever the hit (a critical kill deletes a creature's body, not a machine). Its DNA
drops or is credited as a kill's is (`DropDeathLoot`, `CreditKillDna`: dropType 16 is DNA only, worth its
challengeValue 3). Then its AIDefinition's death ability runs, traced as
`BREAK object=<id> noun=<noun> killer=<id> ability=<name>`: InstrumentDeath2 for the Regulators (an explosion
event, 1 to 3 damage to what `ValidateFriendlyTarget` passes for the machine's own team within 6 m, so to
the machines around it and not to heroes or mobs: a row of machines breaks together), InstrumentDeath for
the larger ones (15 m, with InstrumentKnockbackModifier). The script sets "dead" again and waits for ever.
It is not a kill: no kill count, no kill percent, no director cost.

Self-checks: `hero-breaks-a-machine` (a Sentinel's swing at one 2 m away), `machine-explosion-breaks-its-
neighbour` (the one 4.5 m behind it breaks too, the one 30 m off and the hero do not),
`machine-is-found-by-shots-and-scripts-only`, and `hero-attack-on-a-machine-is-refused` for the key off.

Watch in play: a click on a machine breaks it with one hit and it turns into its broken form; machines
close together go in a chain; a DNA pickup drops; ranged shots stop at a standing machine and pass a
broken one. If a machine vanishes, stays whole on screen after `BREAK`, or the game stutters or crashes
when one breaks, set `LEVEL_BREAKABLES` false: they stand as scenery again.

### The other levels' structures

1-1's machines are one kind of many. The breakables the client draws in the campaign levels (with
`HORDE_EVERY_LEVEL`'s seeds; `notes6/hordes/structures.py`) and the death ability each one's AIDefinition
names: the Zelem instruments (InstrumentDeath2, InstrumentDeath), Nocturna's exploding hero trees
(ExplodingTreeDeath), eggs (NocturnaEggDeath) and supernatural plants (NocturnaSuperNatEggDeath), the Cryos
stalagmites (StalagmiteDeath), AC units (AcDeath, and AcDeathFreeze with the AcMalfunction passive) and
shascope mushrooms (MushroomDeath, MushroomPassive), Verdanth's thorn plants (ExplodingThornDeath) and head
statues (HeadstatueDeath), the Citadel's factory pipes (SentiosPipeDeath), lights (FactoryLightDeath) and fuel
canisters (SentiosFuelCanisterDeath), and Scaldron's plants (ScaldronPlantDeath, ScalDiseasePlant) and temple
columns (ScaldronColumnDeath, ScaldronTempleColumn passive). Each is a DestructibleOrnament with a combatant
component and an NPC class, so `LEVEL_BREAKABLES` makes it breakable as it does the machines.

The levels suite breaks one of each kind in every level (`campaign-level-NN-<level>-structures-break`): its
BREAK, its death ability run, no script error and no global or require the server lacks. INFERRED: that each
looks right on screen; nothing here shows what the client draws.

Not made breakable, and listed by the suite as scenery: Nocturna's roots (`DEST_prefab_nocturna_root_*`, no
combatant component; their TreeRootPassive and the tree death events they listen for are not run). Not made at
all: the DEST_ nouns of type 0 (Cryos ice cracks with CryosGeyserPassive, Citadel vents with VentFlameCone,
plasma pools with CitadelPlasmaAura), hazards whose passives no server object runs yet.

## Tunnels (LEVEL_TUNNELS)

1-3 (four), 3-2 (six), 4-1 (four), 4-2 (four), 4-4 (six), 5-3 (four) and 6-2 (two) have tunnels: a
`TunnelTeleporter` marker in the design set whose teleporter trigger (a 7 or 10 m box, any object, not once
only, made with the level) calls `TunnelTeleporter_OnEnter`. The client's callback (0xa1c820) returns at once
in client mode (0x9bcf80, simulator +0x1b), so the server must run it; Phylum did nothing, and a hero walked
through a tunnel's mouth as through air.

With `LEVEL_TUNNELS` on (the default) `LevelEncounters` makes each tunnel's trigger, and a deployed hero that
enters it gets `TunnelTeleporterModifier` (GUID 0x591ef6f8) with the callback's eight float properties: the far
end's x, y, z, the tunnel's own x, y, z, and each one's facing (the object's rotation about z, +0x30, in
degrees times 2 pi / 360, the constant at 0x15ad4e4 set by 0xf912c0). A mob in the box is not taken (the
callback asks 0x9e4970 and 0x9e4ac0 first; INFERRED that both are about a player's object). The game's own
modifier script then walks the hero to the tunnel and 6 m on along its facing, notifies the player
PlayerEnteredTunnel, waits 2 s, teleports it to the far end (`nLocomotion.TeleportObject`), walks it 6 m out along
the far end's facing and notifies PlayerExitedTunnel. Traced as `TUNNEL marker=<id> object=<hero> to=<x,y,z>
modifier=<id>`.

The levels suite sends the hero through every tunnel of every level (`campaign-level-NN-<level>-tunnels-work`):
one request per tunnel, both events, and the hero 6 m out from the far end. INFERRED: what the client draws
meanwhile (its events presumably fade the screen); not seen in game. If a hero is stuck or snaps back at a
tunnel, set `LEVEL_TUNNELS` false: the tunnels do nothing again.
