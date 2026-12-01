# Objectives, the level's end, and losing

How a level is won and lost: its objectives and medals, its way out after the boss, and what happens
when heroes and whole squads die. Every client address is Darkspore.exe 5.3.0.103. "INFERRED" marks
what the client does not show; the original server code is gone.

The code: `objectivepackets.h` (the wire records), `objectivesystem.h` (the rules), `levelobjectives.h`
(running the game's objective scripts), `levelscriptapi.cpp` (the script functions, translation only),
`levelclock.h`, `killtally.h`, `levelend.h` (boss flag, RETURN TO SHIP and the level's outcome),
`levelexit.h` (the exit agent), `squadstate.h` (living heroes and swap admission),
`engineconditions.h`, and `Instance`.

## Switches

Three `config.xml` keys, all `true` by default. Each turns off what the client newly sees, if it
misbehaves:

| Key | On | Off |
| --- | --- | --- |
| `LEVEL_OBJECTIVES` | the objective scripts run; ObjectivesInitForLevel, ObjectiveUpdated and ObjectivesComplete go out; GameState carries the level clock; touching an obelisk runs its own ability | no objective packet at all; GameState's time is the instance's age, as before; obelisks drop loot the old way |
| `LEVEL_END` | RETURN TO SHIP beaming the hero out (BeamOutModifier), LevelComplete to the vote, cash-out with its real opcode, the vote countdown kept across asks | the old stand-in: RETURN TO SHIP shows the vote screen with fixed medals |
| `SQUAD_DEATH` | swaps refused as the client refuses them, a dead hero's body does not beam out, a living hero comes in 10 s after a death if the player picks none, Game Over when every hero is dead | swaps as before, no failure |

`EXIT_CIRCLE` (false by default, and only with `LEVEL_END` on) opens the level's exit when the boss
dies: the engine answers LevelExitPoint's BossDead from the director's flag, and the exit's BeamOut puts
the beam-out circle down (below). Off, the shipped `Condition_BossDead.lua` answers, which is always
false, so the exit stays shut and RETURN TO SHIP is the way out (INFERRED that the original never opened
it; see "The level's end").

`TEST_EXIT_OPEN` (false by default, and only with `LEVEL_END` on) counts the boss as dead from the
level's start, so RETURN TO SHIP is offered at once, for testing the level's end without the boss
fight; with `EXIT_CIRCLE` on the beam-out circle is at the exit at once too (1-1: by the boss arena).
It also sends the boss-complete DirectorState, so the boss music and voice line play and RETURN TO
SHIP is ready 11 s later.

Either way a level ends only once its boss is dead (the boss-complete flag goes out with `LEVEL_END`
off too, so RETURN TO SHIP still leads to the stand-in). With `DIRECTOR_ENCOUNTERS` off no boss fight
runs and nothing marks the boss dead, so the level cannot end unless `TEST_EXIT_OPEN` is on.

## Objectives

### Which ones

The level asset names a LevelObjectives asset (`zelems_1.Level.xml`: `Default.LevelObjectives`), whose
`<objective>` list is DestroyAllDestructables, DefeatAllMonsters, LootCrystals, TouchAllObelisks,
DontUseHealthObelisks, StayAlive (`Level::GetObjectiveNames`). The original server picked from it and
that choice is lost; the client never reads the asset. INFERRED rule (`ChooseLevelObjectives`):

- FinishLevelQuickly first: the HUD shows the level clock only while it is listed (0x4231ba).
- Then the level's list in order, leaving out what the level cannot run yet, five in all at most (the
  HUD tracker 0x41d300 and the end-of-level list 0x43ed00 show five):
  - DestroyAllDestructables: the server's destructibles cannot be destroyed yet (with
    `LEVEL_DESTRUCTIBLES` they only stand, [level-objects.md](level-objects.md)), and its ObjectiveStatus
    divides by their count (`GetRegisteredDestructibles` is 0);
  - LootCrystals: quest crystals do not drop (`nGameObject.DropObject`);
  - TouchAllObelisks and DontUseHealthObelisks: only when the level has such obelisks.
- For 1-1 that is FinishLevelQuickly, DefeatAllMonsters, TouchAllObelisks, DontUseHealthObelisks and
  StayAlive. The server log names each objective left out and why.
- Affixes are left out: a first level gets none (the AffixTuning chance tables start at 0).

### How they run

Every `lua/objective_*.lua` loads with the other scripts and registers itself
(`nObjective.RegisterObjective`, 0xa116d0). The definition is read from the script's table as the
client's reflection does (fields +0x64..+0x80: descriptionText, progressText, errorText,
groupObjective, handledEvents, requiredObjective, timeObjectiveRequires, progressVoiceOver,
completedVoiceOver). The ids are hashes of the registered names.

At level start (`Instance::StartLevelObjectives`, after the obelisks are placed) each chosen objective
starts and runs its Init; then every arriving client gets ObjectivesInitForLevel with the records as
Init left them.

HugeDamage's Init needs `nAttribute.GetHealthMultiplierForDifficulty` (docs/damage.md, "Enemy
scaling"): its threshold is 35 x the level's health factor, 21 at 1-1. Only the Daily level
objectives list it.

Each running objective has its own context, as each client objective has its own thread (instance +8,
0xa1ee80): Init, HandleEvent and ObjectiveStatus all see one private table. That table is **nil until
the script makes it** (`nThreadData.GetPrivateTable`, 0x9ff350; `CreatePrivateTable`, 0x9ff2b0, makes
a new one each call). The obelisk objectives depend on it: they count their obelisks only when
GetPrivateTable gives nil. Casts, modifiers, behaviours and loose threads follow the same rule
(`scriptapi.cpp`); the one exception is the named table `RequestModifierParams`, which keeps a `{}`
fallback when the request passed none (INFERRED: the client leaves it nil, 0xa65540, but
modifier_knockbackwithimmunity reads `.dirX` unchecked). SetInt/GetInt and the Float and GUID pairs
keep their values apart from the private table, as the client's numbered slots are.

The rules ported from the client (`ObjectiveSystem`):

- Data is `int32 data[4 players][3 slots]`. `SetObjectiveIntData(player, slot, value, send, show)`
  (0xa05e70 -> 0xa1ed60): the player is the low byte of the rounded number, 0-3 or 255 for all four;
  the slot 0-2; anything else writes nothing; the value rounds to the nearest, halves to even.
- `GetObjectiveIntData`: 255 reads player 0; out of range reads 0.
- `SetObjectiveFloatData` ignores 255 (the client tests player < 4 first). Floats and GUIDs share the
  int slots as bits.
- The `...FromSPID` setters name the objective; the others act on the one whose function runs.
- Events (`CreateObjectiveEvent` 0xa1f5c0): a type and 8 slots of any kind; an unknown event or slot
  reads 0 and writes nothing. `SendObjectiveEvent` (0xa1f110) gives it to every running objective whose
  handledEvents has the type, in start order. The client then gives it to running affixes; none run.

### Events the server raises

- **Death** (4) for every death, last in `Instance::OnObjectDeath`: GUID slot 1 the dead, slot 2 the
  killer (the hit's attacker; 0 for a script's KillObject or a basic attack with no script). INFERRED
  from what StayAlive, DefeatAllMonsters and LootCrystals read.
- The obelisk abilities raise TouchedObelisk and TouchedHealthObelisk themselves. Touching an obelisk
  (ActionCommand UseInteractableObject) now casts the object's interactable ability with the hero as
  its agent (`Instance::InteractWithObject`); loot and crystals keep the server's own pickup. The client
  predicts a touch (type 11) and a pickup (type 9) as it does an ability request (0x4e5b90 -> 0x4d5a90,
  with the object's interactable ability or PickUpCrystal) and counts its hero busy until the answer,
  3 s at most (0x4de940), so each is answered (`Server::AnswerInteraction`): a touch is accepted with
  its ability (commit at its timetorelease, InteractWithObelisk 0.6 s) and let go by the cast's
  ReleaseAgent, which the script reaches after its loot drop (about 1.4 s); a pickup is accepted with
  the ability the client predicted and let go at once, as Darkspin does; a touch of nothing is refused.
  The cast runs at once, whatever the distance: out of reach, the client walks to the obelisk by itself
  (0x4e54d0 answers 3 for an ability with shouldPursue, 0x4d5a90 then pursues with no request pending)
  and, INFERRED, sends the touch again when it gets there; then the type 1 to the first one ends that
  pursuit (0x4d64d0 case 1 clears +0x34) and the touch counts from afar (PLAN stage 2a).
- Not raised: FullClear (8), which only moves DefeatAllMonsters' HUD to 100 % (INFERRED it went out
  when everything was dead), Damage, ModifierCreated, Heal, ActivateAffix.

### Kill percent

`nGameDirector.GetKillPercent` (0xa058f0 -> 0x9fb070) is `1 - (A + B) / (N + A)` over the director's
spawn records in the client, whose record pool is compiled out. INFERRED (`KillTally`): killed /
(killed + alive) over the director's wander and spike spawns, 0 when nothing spawned. Hordes, the boss
and summons do not count (the client leaves horde and boss records out, 0x9fadc0). The director spawns
as heroes come near, so parts of the level nobody reached do not count.

A killed spawn that is brought back (a Zelem repair minion's resurrect heal, which reaches
`Object::OnResurrect`) is alive again in the tally (`Instance::OnObjectRevived`), and its next death
counts again. It stayed counted as killed while it fought, so the percent and the medal ran high.
INFERRED: the client's 0x9fb070 works the percent out from the state at each call, and its live-health
count (0x9fa8c0) hints that it followed who is alive now; whether the original server un-counted a
revive is not known. Self-check `revived-spawn-is-not-counted-killed`.

### Packets

Layouts from the client readers; the tests check the bytes (`tests/objectivepackets_test.cpp`).

| Packet | Bytes after the id | Reader |
| --- | --- | --- |
| ObjectivesInitForLevel 0xB7 | u8 n, n records | 0x537aa0 |
| ObjectiveAdd 0xCA | one record | 0x537bf0 |
| ObjectiveUpdated 0xB8 | u32 id, u8 player (0-3 or 0xFF), u8 state, u32 voiceover, u8 show, i32 data[3] (23 bytes) | 0x536da0 |
| ObjectivesComplete 0xB9 | u8 n, n records, then per player 0-3: u8 0, u8 gold, u8 silver, u8 bronze | 0x536ee0 |
| GameState 0x8A | u64 game time, u64 objective ms, u8, u32 game type, u32 | 0x537ce0 |

A record is u32 id, u8 state[4], i32 data[4][3]: 56 bytes. The client does not check the update's
player byte (4-254 write outside the record), so the server never builds such an update.

ObjectivesComplete's last 16 bytes are four per player. The client stores them at list+0x454+4p (a
u32), +0x464+p, +0x468+p and +0x46c+p, and nothing else writes them but the clears. The vote's
end-of-level panel (0x43ed00, PlanetResults.swf's RequestLevelResults) shows the last three as that
player's three medal columns on its summary tab (reads at 0x43f7e5, 0x43f872, 0x43f8fc). The server
sends each player's gold, silver and bronze counts there, the ones the cash-out gets
(`MedalCounts`). INFERRED: the order. The same panel gives the level's own totals as gold, silver,
bronze (0x43fc3e, 0x43fcb2, 0x43fd28). The first byte has no reader found and is sent as 0. They
were all 0 before, so every row showed 0 medals. Self-check `vote-panel-gets-each-players-medals`.

ObjectiveUpdated goes out only when a script writes with send set (the client's send is an empty stub,
0x6a2250, so what retail put in it is INFERRED): the state stays in progress (the medals come with
ObjectivesComplete), the voiceover is the definition's progressVoiceOver when show is set, else 0, and
the data is that player's (player 0's for 0xFF). With show the client pops the notification and plays
the voiceover (0x5194d0). Nothing is sent on a tick any more.

The HUD clock is GameState's second u64 (0x537ce0 -> simulator+0x10, shown by 0x423130): ms since the
level's first GameStart, frozen at LevelComplete (`LevelClock`). FinishLevelQuickly scores the same
time (`nGameSimulator.GetGameObjectiveCompletionTime`, 0xa05bc0). GameState still goes out every 50 ms.

### Medals

At the level's end each running objective's ObjectiveStatus(player) runs for every player in the game;
the answer is that player's state. A script that fails or gives no medal counts as Failed (INFERRED).
A group objective's medal is player 0's (0x43ed00). The 1-1 thresholds, from the scripts:

| Objective | Gold | Silver | Bronze |
| --- | --- | --- | --- |
| FinishLevelQuickly | 10 min | 15 min | 20 min |
| DefeatAllMonsters | 95 % | 75 % | 50 % |
| TouchAllObelisks | 3 | 2 | 1 |
| DontUseHealthObelisks | 0 used | 1 | 2 |
| StayAlive (per player) | 0 deaths | 1 | 2 |

## The level's end

The level ends through RETURN TO SHIP (step 7) once the boss is dead. The game data also has an exit
agent, which stays shut unless `EXIT_CIRCLE` is on. The marker **LevelExitPoint** (zelems_1_design_spawners, at 941,
672, beside SpawnPoint_DirectorBoss) is an AI agent only the server runs: its noun has no network
component, so it is never sent (`Object::IsServerOnly`). Its phase has one gambit, condition BossDead,
ability BeamOut.

1. **The boss dies.** The director keeps the boss's id and a boss-complete flag (director+0x14,
   +0x10; `BossState`). In 1-1 the boss fight (docs/director.md, "How the boss fight runs") ends when
   its leader, the captain, is dead and its wave is gone, and calls `Instance::OnBossDefeated`, which
   marks the boss dead. A boss a script named with `nGameDirector.SetBossId` marks it by its own death,
   and `Instance::OnBossDead` marks it directly. The flag then goes to every client in DirectorState
   (mbBossComplete, mask bit 0x08, reader 0x538ee0) with the hordes' state, on the next update
   (`Instance::UpdateEncounters`, the one sender). The client then changes
   its music and UI variables (0x4e64d0) and plays the boss-defeated voice about 10 s later (0x4e2740);
   nothing in the client ends the level by itself. `nGameDirector.IsBossDead` and `SetBossId` read and
   set the same state.
2. **The exit stays shut.** `Condition_BossDead.lua` always returns false, and Darkspore.exe
   evaluates conditions only through their Lua (the evaluator 0xa33170 dispatches only to the Lua call
   0xa330c0, one entry at 0x102a2f4; RegisterCondition 0xa67e10 alone fills the registry), so as
   shipped the exit never opens. Only 8 of the 24 campaign levels have the marker. INFERRED that the
   original never opened it: the binary does register `nGameDirector.IsBossDead` (0xa05850), which no
   shipped script calls, so a live server's script may have differed. With `EXIT_CIRCLE` on, the engine
   answers BossDead itself from the flag (`EngineConditions`, `Lua::SetExitOpensOnBossDeath`), and
   `LevelExit` checks the agent's gambits once a second, whatever AI_MOBS says, and casts BeamOut once
   through the normal cast path, so the game's own script runs (steps 3 on). The play test of
   2026-11-28 evening reported that circle as a teleporter that "should not be there".
3. **BeamOut** (only with `EXIT_CIRCLE`; Abilities/ability_beamout.lua) creates BeamOutCircleEffect at the exit, waits until at
   least one hero lives and every living hero stands within 6 m, puts BeamOutModifier on each (stop,
   Immobilized, the beam-out animation, `nGameObject.UndeployPlayerObject` after 0.5 s), waits 1 s and
   calls `nGameSimulator.LevelComplete`, which only the server ever had.
4. **LevelComplete** (`Instance::CompleteLevel`, once per level): the clock stops, the objectives are
   scored, every client gets ObjectivesComplete and then **ChainGame 0xAD subtype 0**, which fades it
   to the chain vote (Dungeon handler 0x450e20 -> 0x4506a0). The vote reads its data once it is in the
   vote state, so 1.5 s later a DebugPing makes the client answer, and the answer gets the vote data
   (as the old stand-in did). These go once, so they go reliable and ordered (`RakNet::StateReliability`,
   server.h): ObjectivesComplete before ChainGame 0, then the DebugPing, the vote's 0xA9 and the
   cash-out's 0xAB, as do ChainGame 1 and an AUTOSWAP's PlayerCharacterDeploy; one lost datagram left
   the client in the level, without Game Over, or with the dead hero. The chain is marked completed, one level further on, with each player's
   kills and damage (the vote's end-of-level panel, record +0x4d+0x29) and the medal counts for the
   cash-out. With `LOOT_REWARDS` on (the default) the DNA collected, the XP earned and the loot chances
   come from the game's rules and the chain's RewardLedger, and the vote's end-of-level panel carries
   the same DNA and XP (0x55/0x65; [loot.md](loot.md)); with it off they keep their old fixed values.
   With `CHAIN_CONTINUE` on, the next chain level is prepared here for the vote ([campaign.md](campaign.md)).
   Each of the panel's rows is 0x19 bytes from record+0x75: the player index first, then kills, an
   unknown u32 and four floats (0x43e9a0; its loop at 0x43ec90 reads the index). The panel shows a row
   only for an index that names a player. The server wrote the index last, at the next row's index
   byte, so row 1 was named after player 0 and row 0 after an unwritten byte. The stand-in rows, sent
   when there are no level results (the BeamOut path with `LEVEL_END` off), had the same fault and use
   the same layout now. Self-check `vote-rows-name-their-player` reads both.
5. **Cash-out.** The cash-out state reads only ChainCashOut **0xAB** subtype 0 with 712 bytes
   (0x4499d0). It is now sent with that opcode when the client asks for it (ChainPlayerMsgs subtype 4),
   not with ChainVote's opcode on every DebugPing. Whatever starts the cash-out (the Cash Out click, the
   between-levels countdown running out, or a refused Continue), the chain's rewards are handed over to
   the account then, once (`Server::CashOut` -> `Instance::HandOverRewards`; saved with `SAVE_REWARDS`,
   [loot.md](loot.md)).
6. **The vote's countdown** (0xA9 subtype 1) is the server's own now (`game/votetimer.h`). Between
   levels (`CHAIN_CONTINUE` on) it is `CHAIN_VOTE_SECONDS` (150, at least 10) and the vote cashes out at 0
   (`CHAIN_VOTE_TIMEOUT`); subtype 1 is resent 2 s in, then every 30 s. Before a run it is 30 s and
   nothing happens at 0 (`CHAIN_DEPLOY_TIMEOUT` off). All INFERRED. With `CHAIN_CONTINUE` off the vote
   after a win counts 30 s from the first ask, once, and nothing happens at 0, as before. Continue after
   a won level is [campaign.md](campaign.md)'s.
7. **RETURN TO SHIP** (PlayerStatusUpdate 0x88 {u32 0x20, f32 1.0}). Its only sender is HUD_BeamOut.swf's
   button (MaxisBeamOut.OnBeamOutClicked, 0x41b9f0 -> 0x4e4f80), at most once per level (game+0x3da8).
   The client makes the button ready only after mbBossComplete has held for 2 s with mbBossHorde, 11 s
   without (0x4e2740 sets hud+0xab, read by 0x41b9a0), when the boss-defeated voice plays. So it is the
   player's way out at the level's end, not a way to leave early. `Instance::BeamOutAtLevelEnd` puts
   BeamOutModifier on that player's living hero (the beam-out plays and the hero is undeployed after
   0.5 s). `Instance::UpdateReturnToShip` re-checks every update, and 1 s after a hero has beamed out
   and no player that has not beamed out still has a living hero deployed, it calls LevelComplete
   (INFERRED: as the circle, which waits only for living heroes). A request before the boss is dead or
   after the level's end is traced (`BEAMOUT refused`) and does nothing. A deliberate deviation
   (INFERRED): a click while the player's deployed hero is dead or in reserve is kept and honoured once
   a living hero is deployed. The game-server code in Darkspore.exe (0x9be5e0 -> 0x9be450) requests
   BeamOutModifier on the deployed hero whatever its state and keeps nothing; Phylum keeps the click
   because the client sends it only once per level and what BeamOutModifier does to a corpse is not
   known. In a group, a player whose hero has just died but who still has living reserves no longer
   holds the level open while waiting for the AUTOSWAP (open item). QuickGame subtype 0 (a fade to the
   spaceship, Dungeon handler 0x451040) is no longer sent in a level.
8. **After the end** no ObjectiveUpdated goes out: it would write an in-progress state over the medal
   that ObjectivesComplete put in the same record (0x536da0, 0x536ee0), which the vote's panel reads.

### Hooks for the boss and hordes

- The boss fight (`LevelEncounters`) calls `Instance::OnBossDefeated(leaderId)` once, when its leader
  is dead and its wave is gone. The leader goes into `BossState` only then, so its death alone, while
  its wave still fights, does not end the level. If a script named another boss that still lives
  (`nGameDirector.SetBossId`, Scaldron's second stage), that one's death ends the level instead
  (INFERRED).
- Boss scripts call `nGameDirector.SetBossId` (`Instance::SetBossId`): the level ends when that object
  dies. `Instance::OnBossDead()` marks the boss dead without an object (a scripted ending, a test,
  `TEST_EXIT_OPEN`).
- Objectives that count kills hear every death through the Death event. Kill percent counts only what
  is added to `Instance::GetKillTally()`; the director adds its wander and spike spawns. Horde and boss
  spawns must not be added, as the client leaves them out.

## Hero death, swaps and losing

- **The squad as the client sees it** (`SquadState`, `Instance::GetSquadState`): the deployed hero by
  its object's health, the others by their labs record (0x9c23f0).
- **Swaps** the player asks for are refused where the client refuses them (0x9c2b30, in its order):
  4 past the squad, 3 a dead hero or slot 3+, 2 SwapDisabled on the deployed hero, 5 silenced, 1 the
  slot's deploy deadline ahead (never set yet), 6 the deployed slot or no hero there. A swap does not
  need the deployed hero alive. Refusals are traced (`SWAP refused`).
- **A hero dies**: the Death event (StayAlive counts it), the time is kept for the death drop's
  resurrect orbs (director+0x498, 0x9faf90; `ResurrectOrbGate`, `docs/orbs.md`), and its labs record
  goes to 0 at once.
- **The body stays**, even after a critical killing blow, which deletes a mob's body: its player still
  holds it, the next hero comes in where it lies and a resurrect orb brings it back.
- **Swapping from a dead hero**: the new hero comes in where the body lies (the original's
  DeployNextCreature, 0xa04610) with the swap beam-in; the body does not beam out (INFERRED) and leaves
  the world as a reserve hero. Whether the client sends that swap at all while its hero is dead is not
  settled (darkspin saw none), so 10 s after a death with no swap the first living hero comes in by
  itself (INFERRED; traced `AUTOSWAP`, while a swap from a dead hero is traced `DEAD-SWAP`).
- **Squad wipe**: when no player has a hero alive for 2.5 s (INFERRED, for the last death to play),
  every client gets **ChainGame subtype 1**: a fade to Game Over (0x450700, HUD_Death.swf), whose only
  button, Exit, takes the client to the spaceship by itself (0x41b510, 0x41b540). There is no retry.
  The chain ends without its rewards (INFERRED) and the director stops.
- **Resurrect orbs** (`nPlayer.PickUpResurrectOrb`, 0xa082c0): for each player, the first dead hero of
  the squad comes back with 50 % of its health (ResurrectOrbPercentage from the director prop file; the
  compiled default is 25 %) times (1 + OrbEffectiveness) of the deployed hero (0x9c3270), then
  resurrect_orb_pickup with the amount; with nobody to revive, resurrect_orb_full, at most every 2 s.
  A revived reserve hero stays in reserve. The client also deploys a revived hero at the orb when it is
  that player's only living one, which only happens in a group; that is left out. How resurrect orbs
  drop is in `docs/orbs.md`.

## Traces

`script-live.txt` lines: `OBJECTIVE start/update/score`, `INTERACT`, `EXIT`, `BOSS defeated/waits/dead`,
`LEVEL complete/failed`, `HERO dead`, `SWAP refused`, `DEAD-SWAP`, `AUTOSWAP`, `UNDEPLOY`,
`RESURRECT`, `BEAMOUT`, and the orbs' `ORB drop/pickup/full` (`docs/orbs.md`).

## The self-check

`recap_server --check-scripts` drives what it can without a client (`script-modifier.txt`):
`objectives-start-from-scripts` (five objectives start; TouchAllObelisks counts 3 obelisks through the
nil private table; Init sends nothing), `obelisk-touch-counts-once`, `hero-death-counts-for-stay-alive`,
`kill-percent-moves-defeat-all-monsters`, `revived-spawn-is-not-counted-killed` (a repaired spawn is
alive again in the tally, and its second death counts), `exit-stays-closed-after-boss` (with `EXIT_CIRCLE` off the
boss's death casts no BeamOut and puts no circle down), `exit-circle-opens-when-switched-on` (with it on
BossDead holds only after the boss dies, BeamOut puts its circle at the exit, the exit is never sent),
`boss-defeat-return-to-ship-completes-the-level` (a dead hero's click is kept, a living hero swapped in
beams out, then LevelComplete with ObjectivesComplete before ChainGame 0, and no circle),
`beam-out-modifier-undeploys-the-hero` (BeamOutModifier holds the hero and takes it out of the world),
`level-complete-scores-and-goes-to-vote` (the clock stops, the medals, ObjectivesComplete and ChainGame),
`vote-panel-gets-each-players-medals` (ObjectivesComplete ends with player 0's 0, 2 gold, 1 silver,
2 bronze), `level-packets-have-the-client-layout` (the server's Write gives the same byte order as the
objective records, and the cash-out is 1 + 1 + 712 bytes) and `vote-rows-name-their-player` (the vote
data's row p has index p at 0x75+0x19p and its kills after it, for the level's results and for the
stand-in rows). `interact-answers-the-request` drives a touch of a
health obelisk, a crystal pickup and a touch of nothing as the client sends them (type 1 with
InteractHealthObelisk, commit +600, type 4 from ReleaseAgent 1.3-1.7 s later; type 1 with PickUpCrystal
and its type 4 at once; type 2). After the level's checks, `level-state-packets-go-reliably` counts how
every packet they sent went: ObjectCreate, ObjectDelete, DirectorState, ObjectivesComplete, ChainGame,
SetObjectGfxState and the DebugPing all reliable, and each door's ObjectUpdate.
`boss-defeat-beams-out-and-completes-the-level` plays the whole end from 1-1's boss arena (after the
director's boss checks, docs/director.md): the level's end starts over (`Instance::ResetLevelEnd`, since
the checks share one instance), the arena's own LevelExitPoint waits while the fight runs, the captain's
death and its wave's end mark the boss dead through `OnBossDefeated`, BeamOut takes the hero standing in
its circle out (`UNDEPLOY`), and LevelComplete sends ObjectivesComplete and then ChainGame 0. The
check's player has no squad, so for this check BeamOut is shown the check's hero as the player's
(`nPlayer.GetPlayerControlledObjects`).
The squad rules, the failure timing and RETURN TO SHIP's rule (`ReturnToShip`) are unit tests; the
check has no player with a squad, so `Instance::BeamOutAtLevelEnd` itself is not driven by it.

## Not settled, or not built

- How many objectives a level got and how they were chosen; whether the HUD medal moved during play.
- What a retail ObjectiveUpdated carried as state and voiceover.
- The order of ObjectivesComplete's three medal bytes (sent as gold, silver, bronze, INFERRED), and
  the first byte, which has no reader found (sent as 0). A play test can send 1, 2, 3 to see the order.
- Whether the original server un-counted a revived spawn in the kill percent (done here, INFERRED).
- The exact kill-percent counting.
- What set the boss-complete flag in retail: here the boss fight's end (its leader dead and its wave
  gone), or a script-named boss's death.
- What LevelComplete did beyond ObjectivesComplete and ChainGame 0 (rewards, delays).
- Whether the client sends a swap while its hero is dead.
- Whether a touch comes from out of reach (the server casts at once; the client pursues by itself).
- What the server did on a squad wipe besides ChainGame 1.
- Whether one player's RETURN TO SHIP took the whole group out; here each player with a living hero
  must click it (or stand in the circle, with `EXIT_CIRCLE` on).
- The vote's length and what happens when it runs out; moving on to the next level (stage 4) needs the
  objectives, the clock and the level's end reset for it.
- FullClear, destructibles (`GetRegisteredDestructibles`), quest crystals and LootCrystals, affixes.
