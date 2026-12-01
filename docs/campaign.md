# The campaign: the chain of levels

**Off by default.** Continue needs this line inside `<configs>` in the installed config.xml (then
restart the server):

    <config key="CHAIN_CONTINUE" value="true" />

It defaults to false since the morning of 2026-11-29, when the vote after a win in the client's own
layout had not reached a real client yet. Run 2 of that day's play test (10:34 to 10:54, the line above
in the installed config.xml) then ran it: the vote after the won 1-1 in the client's layout, and
Continue into 1-2 (zelems_3) in the same game (trace `LEVEL next prepared index=2` and `LEVEL next
from=1 index=2`; ChainPlayerMsgs [00], then [06] 1). That 1-2 could not be finished, for a reason
outside the chain: its last arena lay past the object tree's box (fixed since, docs/projectiles.md
"Searches reach the whole level"). If the vote after a won level misbehaves in the client (a crash, a
blank planet, no Cash Out), remove the line (or set it false): the vote after a won level then carries
the bytes Phylum always sent, and the client forces Cash Out after a won level, as before.

With it off the vote's countdown is also base4's: one subtype 1 of 30 s after a won level, no resend,
nothing at 0 (CHAIN_VOTE_TIMEOUT and CHAIN_VOTE_SECONDS then do nothing); and a level loaded before
anyone joined is a first visit by base4's rule. The vote before a run is the started level's own with
`PRE_RUN_VOTE_FROM_LEVEL` (default true, below), whatever this key; with both off each level's leader is
the encounter's own roll and the preload keeps 1-1's constants.
(`campaign-vote-timing-with-continue-off`, `campaign-vote-layouts`.)

How a run goes from one level to the next: the game's chain table, the vote after a won level, Continue
and Cash Out, and how one game plays a second level. Every client address is Darkspore.exe 5.3.0.103.
"INFERRED" marks what the client and the game data do not show; the original server code is gone.

## The chain

`serverdata/chainlevels/ChainLevels.ChainLevels.xml` (game/chainlevels.h) has 72 entries; entry n is
difficulty n. 1-24 are worlds 1-6, and 25-72 replay the same 24 maps at the next two tiers (world
`(n-1)/4+1`, stage `(n-1)%4+1`, the client's 0x9bcc70). The client has the same table
(AssetData_Binary.package) and clamps an index to 72 (0x9bd4f0). Index 0 is the tutorial,
Darkspore_Tutorial_cryos_1, which the table does not list (INFERRED that it is 0). Phylum's old table had
6-1 and 6-2 swapped, a tutorial name the data does not have, and nothing past 24. The demo client has
every level's assets (notes4/campaign/levels.md); its demo cap is an account rule (grant_all_access)
that does not apply to the user's account.

New accounts start at 1-1: the MapRoom offers `min(chain_progression + 1, 72)` (0x5177ac), and new
accounts now get chain_progression 0 (it was 24, which started them at 7-1). With `SAVE_PROGRESSION`
(default true, [loot.md](loot.md)) a won level's Cash Out raises it to the highest index won, so after
a won 1-1 the MapRoom offers 1-2.

## How the original progressed, and what Phylum does tonight

- The original's main progression was the MapRoom: a won level raised the account's
  chain_progression, and the MapRoom then offered the next level. Phylum does this now
  (`SAVE_PROGRESSION`): chain_progression = max(old, the highest index the run won), at most 72, at
  the commit that adds the Cash Out's DNA and parts (INFERRED when: the client does not show whether
  the original raised it at LevelComplete or at the Cash Out); a lost run keeps the levels it won
  (INFERRED; [loot.md](loot.md) "Chain progression"), and so does a player who leaves the game mid-run
  with no Cash Out (`SAVE_PROGRESSION_AT_LEAVE`, INFERRED).
- Chaining (Continue at the vote) was limited by the ship's Engine Upgrade: the client forces Cash Out
  unless the vote's cap byte (0x49) is above the levels won this run or is 5, "unlimited" (0x52971a,
  "SHIP ENGINE UPGRADE REQUIRED" 0x0b4c3a74, the Engine Upgrade texts 0x0af8ea87..89). INFERRED: that
  the server put the account's unlock_fuel_tanks (Phylum's unlocks 42..44 give 3..5) there.
- Chaining into the next tier needed the Warp Drive Upgrade (0x0af8dee8).

At the tier boundary (Continue refused from 24 to 25) the vote is sent cap 0, so the client shows its
Engine text "SHIP ENGINE UPGRADE REQUIRED": the vote screen has no Warp Drive message (that text is
SporeLabsChainLevelSelect's). The reason shown is therefore the wrong one; it is moot until 6-x can end.

Deliberate deviations (chosen while nothing raised chain_progression; now that the Cash Out raises it,
they stay until a play test has shown the MapRoom way on):
- `CHAIN_UNLIMITED` (default true) sends cap 5, so Continue is the way through the campaign. The user's
  account has unlock_fuel_tanks 1, which under the original rule forces Cash Out after every level.
- `CHAIN_ACROSS_TIERS` (default false) refuses Continue from 24 to 25 and 48 to 49 (INFERRED: no account
  has a Warp Drive), so a chain run ends at 6-4, where the story ends.

## The chain move, in the client's order

1. LevelComplete: ObjectivesComplete, then ChainGame 0xAD 0. The client fades out and unloads the level
   itself (0x4e6670: every object, the id map, the preload sets, the HUD). With `CHAIN_CONTINUE` on the
   server prepares the next level now (Instance::PrepareNextLevel, about 15 ms).
2. Vote Enter sends ChainPlayer [00]; the server answers 0xA9 0 (the vote data below) and 0xA9 1 (the
   countdown).
3. Continue sends ChainPlayer [01][01][squad id], the same 6 bytes as Deploy before a run. After a won
   level the server runs Instance::BeginNextLevel, then PrepareGameStart: the squad's new heroes and
   GamePrepareForStart 0xB0 {level id, seed, 1, index}. A Continue the server refuses gets 0xA9 2 (Cash
   Out), so the client is never left waiting. Cash Out sends [02], answered with 0xA9 2; the cash-out
   state then asks [04] for 0xAB.
4. PreDungeon: status 2 and 4, a second simulator wipe, the level load, status 8. The server sends
   GameStart (and the level clock starts) and a DebugPing.
5. The DebugPing answer from the Dungeon: DirectorState, QuickGame, OnPlayerStart (a new Lua state is
   initialised, the level's objects, director, exit and objectives are made), the world and the deploy.
   From GameStart on, the packets are the same kinds in the same order as a first level's
   (`campaign-continue-packets-in-client-order`).

GamePrepareForStart's second field, hash("<level>_ai_1.Markerset"), is not a markerset: it seeds the
client's variant-markerset roll (0x9bdbb0 stores it, 0x9d6720 -> 0x9d6340 seeds its generator with it).
A name no file has is only a fixed seed per level. With `MARKERSET_CLIENT_ROLL` on (the default) the
server makes the client's roll from the same seed and mask, so both load the same variants
([level-objects.md](level-objects.md)); with it off the server rolls its own.

## The vote data (0xA9 subtype 0, 0x151 bytes)

After a won level with `CHAIN_CONTINUE` on it is written by game/chainvote.h, whole (zeros where nothing
is known). Before a run, and after a won level with the key off, raknet/types.cpp writes base4's bytes,
whatever `CHAIN_CONTINUE`: that screen worked in every play test (`campaign-vote-layouts` asserts the
pre-run vote is the same bytes with the key on and off). Before a run its data is the started level's
own: the id and index (CreateGame's SetLevelByIndex), the pool (CommitLevel), and with
`PRE_RUN_VOTE_FROM_LEVEL` (default true) also the preload at 0x29 (the prepared leader and planet
agent, which the level then spawns) and the VO at 0x45 (the entry's unk5, ChainVoteData::VoiceOverOf).
The "before a run" column below is what the client layout would send there
(ChainVoteData::ClientLayoutBytes); base4's writer now sends the same values at those offsets, and its
other bytes as before (0x0C, 0x3D/0x41, 0xDD/0xE1, the six u32 10..60 at 0xED).

0x3D/0x41 (hash fmv_02_zelems.vp6) and 0xDD/0xE1 (hash fmv_03_nocturna.vp6) are base4 leftovers that
the client layout keeps for every level: no read of them was found in the vote handlers (0x449090,
0x448f70) or the planet screen fill (0x527dd0..0x52a200). They are harmless but not level data.

| offset | field | before a run | after a won level |
|---|---|---|---|
| 0x00 | u32 level id | the level | the next level, hash("<name>.Level") |
| 0x04 | u32 index | the level's | the next level's |
| 0x08 | u32 star level | 0 (INFERRED) | 0 |
| 0x0C | f32 seconds | overwritten by subtype 1 | overwritten by subtype 1 |
| 0x10 | u8 levels won this run | 0 | 1..5 (INFERRED clamp 5: CampaignRun::ClampWon at LevelComplete, and ChainVoteData::SetProgression) |
| 0x11 | u32[6] enemy nouns | the level's pool | the next level's prepared pool |
| 0x29 | u32[2] preload | the level's prepared leader and planet agent (`CHAIN_CONTINUE` or `PRE_RUN_VOTE_FROM_LEVEL`; both off: 1-1's) | the next level's prepared leader and agent |
| 0x39 / 0xD9 | u32 camera, override | 0 | 0 (INFERRED meaning; ChainLevels unk2/unk3 not sent) |
| 0x45 | u32 VO | the entry's unk5, 0 when none (`PRE_RUN_VOTE_FROM_LEVEL`; off: reinfect_zelems for every level) | the next entry's unk5 |
| 0x49 | u32 chain cap | 0 | CampaignRun::ChainCap: 0, 5, or unlock_fuel_tanks capped at 5 |
| 0x4D.. | results block | zeros | 0, index, DNA collected and XP added (`LOOT_REWARDS`, [loot.md](loot.md); else the placeholders), rows at 0x75+0x19p |
| 0xE9 | u32 last planet | the level | the level just finished |

The vote before level N is the only preload of level N's enemies and leader (the unload emptied the
preload set, 0x501b80), so it is built from level N's own data: its Level XML (firstTimeConfig on a
first visit, else levelConfig), its captain or boss, and its planet's agent. The level then spawns
exactly that leader (LevelEncounters keeps its own roll, so the draws stay the same, and uses the
prepared leader, tracing "HORDE leader override" when they differ). A first visit is the client's rule
(0x9fc445): any player's chain_progression below the index.

The next level's pool is drawn on its own director stream, seeded with FNV-1 of the game's director
seed and the index (a Phylum choice, INFERRED), never on the running level's; at the move that stream
becomes the instance's (`campaign-prepare-leaves-the-level-stream`). A run's first level is prepared on
the instance's stream with LoadLevel's draws of before (`campaign-first-level-prepared-as-before`).

## A level started from the MapRoom (`PRE_RUN_VOTE_FROM_LEVEL`)

The MapRoom offers `min(chain_progression + 1, 72)`; picking level n sends Blaze CreateGame with
SelectedDifficulty n (gamemanagercomponent.cpp), which sets the chain data to index n
(ChainLevels entry n: 2 is zelems_3, 1-2) and loads that level before anyone joins. The vote before
the run is then that level's in every field the client reads: 0x00 hash("zelems_3.Level"), 0x04 2, the
pool drawn from zelems_3's Level XML, 0x29 ZelemSpecialOne_Captain (zelems_3's levelConfig captain for
difficulty 1-24) and the planet agent, 0x45 0 (entry 2 has no VO; the client then plays none:
0x448fc0 skips the call when 0x45 is 0), 0xE9 zelems_3; and the boss fight spawns that captain.
Before this key, with `CHAIN_CONTINUE` off, a 1-2 start preloaded 1-1's captain
(ZelemSpecialHaster_Captain) while its boss fight spawned ZelemSpecialOne_Captain, and asked for
vo_ship_flow_reinfect_zelems (2-3's line) whenever the player's progress was the index - 1, which is
the case for every first 1-2 (`campaign-map-room-1-2-pre-run-vote-is-1-2s`, which also shows those
values with the key off).

For 1-1 the vote before the run is byte for byte as before at every offset base4 writes, but 0x45: 0
instead of reinfect_zelems. That is a change on purpose: reinfect_zelems is ChainLevels entry 7's
(2-3, zelems_2: the return to the Zelem planet), entry 1 has none, and the client asked for it before
1-1 only at progress 0 (0x448fd5..0x448fdf: player+0x125c == the vote's 0x04 - 1; INFERRED that
player+0x125c is the progression, LabsPlayer field 17). Whether it was audible is INFERRED. The vote
after a won 1-1 has the same gate: base4 writes 0x04 = 1 there too (the major difficulty), so it also
asks for the VO only at progress 0. Once 1-1 is won (progress 1) the client asks for it at neither 1-1
vote, whatever 0x45 holds and whatever the keys: `PRE_RUN_VOTE_FROM_LEVEL=false` brings the pre-run
line back only for an account still at progress 0, and the change can be heard only on the first 1-1
played on this build (`campaign-1-1-pre-run-vote-as-before-but-its-vo`). 1-1's prepared leader and
agent are its constants (one captain for difficulty 1), so 0x29 and the leader it spawns do not
change.

Not in this key: whether a level loaded at CreateGame is a first visit. No player has joined then, so
it is a first visit by base4's rule (key off) or Phylum's (key on). For a 1-2 start at progress 1 that
is also the client's rule (1 < 2); a 1-1 replay at progress 1 is a repeat visit by the client's rule
(0x9fc445) but is still prepared from firstTimeConfig.

Reaching 1-2 this way in play also needs a new Blaze game for the second mission. In base5 every
mission after the first in one recap_server run joined the first game's still-running instance (the
stale-game finding, notes5/findings.json), which answered with that game's level. With
`GAME_REMOVE_WHEN_EMPTY` on (the default, "When a game goes" below) the first game goes once its client
is done, so the next mission in the same run is a fresh game and no restart is needed; its player reads
the committed account (`RewardMailbox::View`), with the raised chain_progression. With
`GAME_REMOVE_WHEN_EMPTY` off, stop and restart recap_server, and log in again, before every new mission
(1-2 from the MapRoom and a 1-1 replay alike), as before.

A won 1-2's vote (with `CHAIN_CONTINUE` off) still carries base4's after-win values: 0x00 the minor
difficulty (2), 0x04 the major (1) and 0x08 900000.0, so the client, which reads 0x04 as the level
index (0x9bcc70), titles it "DARKSPORE THREAT 1-1" with a star level made of 0x08's bits, as it does
after 1-1 (the vote track's layout fix is separate). The planet named is right (0xE9 zelems_3, Gnarled
Plateau). Judge that 1-2 was won by the `LOOT hand-over ... chain_progression=2` line and the account
file, not by that title.

## The vote's countdown

The flash counts down by itself and sends nothing at 0 (Planet_Room.swf); the timeout is the server's
(game/votetimer.h). Subtype 1 sent before the planet screen exists only sets the starting value, so it
is sent again 2 s after the vote's data and then every 30 s (INFERRED cadence). Between levels the
countdown is `CHAIN_VOTE_SECONDS` (150, INFERRED from ChainLevels' unkFloat) and its end cashes out
(`CHAIN_VOTE_TIMEOUT`, "Time until automatic Reward", INFERRED); that cash-out hands the chain's rewards
over as a click does (`Server::CashOut`, [loot.md](loot.md)). Before a run it stays 30 s and does
nothing at 0 unless `CHAIN_DEPLOY_TIMEOUT` is on ("DEPLOYMENT IN:", INFERRED). Continue, Deploy and Cash
Out stop it. `CHAIN_VOTE_SECONDS` has a floor of 10 s (a Phylum choice): a 0 or 1 would cash out before
anyone could choose.

The server keeps a countdown (resends, acts at 0) only where it has a reason to: after a won level with
`CHAIN_CONTINUE` on, before a run with `CHAIN_DEPLOY_TIMEOUT` on (Server::VoteTimerActive). Otherwise the
client counts down alone from the one subtype 1 it was sent, as in base4; so by default the vote before
1-1 is sent subtype 1 once, as always. Before a run the real client stays in the Spaceship state
(OnNewIncomingConnection sets it; the DebugPing answer there changes only the state it reports), so the
pre-run countdown counts the client as voting in Spaceship or ChainVoting, until it deploys. INFERRED:
the client does not tell the server when it leaves the planet screen for the ship, so with
`CHAIN_DEPLOY_TIMEOUT` on a player who backed out would still be deployed at 0.
`campaign-pre-run-vote-waits-by-default` starts from Spaceship as a connection leaves it.

A Continue that arrives when the level cannot be left for the next one is refused and cashes out: the
key off, no next level, a cap the client would not allow, or no player, user or squad for the squad id
it names (checked before level 1 is torn down); that a refused Continue cashes out is INFERRED (a Phylum
choice). A second Deploy or Continue while the client is already loading or in the level is ignored
(`LEVEL deploy ignored`), and so is one in the cash-out or Game Over: a Continue clicked as the countdown
cashed out (`campaign-vote-timeout-cashes-out` sends one).

## One game, a second level: the leak contract

Instance::BeginNextLevel (game/instancecampaign.cpp) runs on the RakNet thread, outside any Lua call:
1. the level's scheduler tasks are cancelled; the server is muted (the client already unloaded
   everything, so nothing of the teardown is sent) and forgets each client's held requests and the vote
   countdowns (Server::EndLevel);
2. ReleaseLevelObjects empties every container holding an ObjectPtr or a Lua reference, and the players
   drop their hero objects (Player::EndLevel). Before the teardown: Object holds sol references
   (mTickOverride), which must let go while their Lua state exists;
3. the level's world goes in Stop's order without the server (TearDownLevelSystems: encounters,
   events, modifiers, trigger volumes, objectives, exit, objects, AddEvent's callbacks, Lua);
4. ResetLevelValues puts every level value back (a new level-scoped Instance member must be added to it
   or to ReleaseLevelObjects);
5. a new world (CreateLevelSystems, with the Instance's Lua trace settings), the prepared level
   committed, the chain data at the new index, not completed, no results, the levels won kept, the
   players' ability unlocks reset for the new index;
6. the level then starts as a first level does when the client is in (OnPlayerStart). The catalysts the
   player holds stay ("Catalysts persist through an entire chain", tip 0x0b4c36f9) and are resent with
   the next labsPlayer update after the deploy. New heroes start at full health (INFERRED).

`campaign-continue-loads-1-2-clean` and `campaign-second-continue-1-2-to-1-3` assert it: no object of
the last level, no modifier on one, no trace line naming one, a new Lua (and the new level's SPAWN
lines as the positive control), DirectorState zero, the director built, the boss fight found and not
started with the voted leader, the objectives initialised, the clock under 2 s at the DebugPing, the
level not over, the chain data at the new index, the catalyst kept and resent, no held client state (a pending basic
and squad request, a busy window and an answered request sync are set before the move and must be gone
after it), new heroes, and no ObjectCreate, ObjectDelete or ObjectivesInit between Continue and
GameStart. The new level's own objects are counted against what its data gives, worked out by the
check from the level's design markersets and its chosen markersets rather than from the Instance's
once-per-level flags: the teleporters (a teleporter noun with a passive and a destination in the level),
the obelisks, and the exit agents (`teleporters=9/9 obelisks=5/5 exits=0/0` for 1-2). With the three
flags left unreset (a mutation run), all four move checks fail. Only 1-1 and 1-4 of world 1 have a
LevelExitPoint, so `campaign-continue-1-3-to-1-4-makes-its-exit` moves from 1-3 to 1-4 to show the exit
made again.

The mute is a guard, not something the checks see work: in every run nothing was held (`muted=0`),
because the teardown sends nothing anyway. What proves the client gets nothing of the teardown is the
no-ObjectCreate/ObjectDelete-before-GameStart assertion, whichever of the two keeps it so.

`campaign-repeat-visit-prepared-from-levelconfig` wins 1-1 as a player at chain_progression 24: 1-2 is
then a repeat visit and its vote's enemies all come from 1-2's levelConfig (the two configs differ for
1-2). A player reaches it now that the Cash Out raises chain_progression (`SAVE_PROGRESSION`): a chain
1-1 to 1-2 once 1-2 has been won.
`campaign-continue-with-ai-mobs` does the same with AI_MOBS on, in its own process (the key is read
once into statics), and needs mob brains to have run before and after the move.

`campaign-continue-after-return-to-ship` ends 1-1 the way the player does: the boss dead, RETURN TO
SHIP (PlayerStatusUpdate 0x20), BeamOutModifier undeploys the hero (hidden, in reserve), LevelComplete
from UpdateReturnToShip; then Continue at once, and the same contract holds, with the new hero deployed
and visible.

The level's results and the cash-out block are per level (INFERRED): the cash-out after a chain shows the
last level's kills and damage, while planetsCompleted counts the levels won in the run. Whether the
original summed the run is not known (PLAN stage 5).

A squad wipe in a level reached by Continue goes to today's Game Over. The original lost all of the
run's rewards then (0x0b21ef7b); Phylum clears the ledger, but with `SAVE_PROGRESSION` the levels the
run won stay won (a grant with only that chain_progression, INFERRED: [loot.md](loot.md);
`campaign-lost-run-keeps-won-progression`). A quit in such a level (removePlayer from the menu, a
logout) keeps them the same way, at the removePlayer (`SAVE_PROGRESSION_AT_LEAVE`;
`campaign-quit-after-continue-keeps-won-progression`).

AddEvent (a Phylum global no game script calls) keeps its callbacks on the game thread by {generation,
id} (game/luaevents.h), so a task of a torn-down Lua finds nothing.

## When a game goes (GAME_REMOVE_WHEN_EMPTY, GAME_START_CHECK)

The 2026-11-29 play test (notes in work-1128/notes5/log) ran two missions in one server run, and the
second joined the first's still-running game. Blaze removePlayer only cleared the user's game, so game
1's Instance ran on with its RakNet server on the client's UDP port (35910, the port the client names
in ResetDedicatedServer's HNET, which the server opens for the game). ResetDedicatedServer removed only
the user's current game, which was by then none; game 2's RakNet Startup failed in silence (RakPeer's
IsPortInUse pre-check prints only in _DEBUG builds, and Server::start returned without a word), and
the client's connection reached game 1, which answered with game 1's after-win vote and its cash-out
block (digest 0x9c81c946 both times). Nothing was granted twice: game 1's one hand-over had been
committed at exitGame, and the [02] from the Spaceship state is skipped. Dead games also piled up in
GameManager's list.

Now (both keys default on, game/gamemanager.cpp, game/gameroster.h):
- GameManager keeps a roster of who Blaze put in which game: ResetDedicatedServer's creator, joinGame.
  removePlayer, a logout (Blaze or web API) and a new login (loginPersona; a client that crashed or was
  closed never sent removePlayer) take the player out (GameManager::LeaveAllGames for the logouts and
  the login).
  INFERRED: the client sends loginPersona only when a session starts, never while it plays a live game
  of the same session (no saved log has a second loginPersona in one server run); if it ever did, that
  game would be closed under it. api.game.exitGame does not take the player out: it names no game, and
  the client sends removePlayer before it. A Continue between levels never leaves the game either: on
  the real client (run 2 of 2026-11-29, CHAIN_CONTINUE on) 1-1 to 1-2 was only ChainPlayerMsgs [01] and
  [06] inside game 1; between finalizeGameCreation and the removePlayer at the end of 1-2 there was no
  Blaze call and no web call but api.status.getBroadcastList. A RakNet disconnect alone does not take a player out (the client disconnects after
  removePlayer; a drop mid-level keeps the game, as before).
- With the key on the Instance forgets a leaving player on its own thread (a task, Server::add_task):
  the game thread walks its players every turn, and at a login after a crash that game is still fully
  live. With the key off the erase stays on the Blaze/HTTP thread, as before.
- When the last player leaves, a game with no running server is removed at once. A running one is asked
  to close and its own thread decides when (Server::UpdateClose, GameClose::Ready, each loop turn): not
  while a vote countdown that could cash out a connected client still runs (the between-levels countdown
  with CHAIN_CONTINUE and CHAIN_VOTE_TIMEOUT on: it hands the rewards over at 0); then as soon as its
  client has disconnected from RakNet (after which nothing, a Cash Out [02] included, can come from it),
  or 10 s after the leave with the client still connected (RakNet never times one out here; the 10 s
  is a Phylum choice, GameClose::graceMs: in every saved log the disconnect follows removePlayer within
  milliseconds). It then posts to the Blaze/HTTP thread, which removes the game (Instance::Stop joins
  the game thread, so the game's own thread never does; RakPeer::Shutdown(300) still sends what is
  queued). In today's flow the
  client sends [02], [04], removePlayer, exitGame (the reward commit), then disconnects: the game goes at
  the disconnect, with nothing pending.
- The rewards never needed the Instance after the [02]: HandOverRewards posts the grant to the user's
  RewardMailbox (sporenet/rewards.h) in the same game-thread step that answers the [02] with 0xA9 2
  (Server::CashOut; a stop waits for that step to end), and exitGame, getAccount, getPartList and
  logout commit it from the user, whether the game is still there or not.
- The second line of defence: a new game (ResetDedicatedServer, GameManager::CreateGameFor) first
  removes every game all players have left, whether or not its client disconnected, and so does a game
  about to open its port (StartGame, in finalizeGameCreation). A game nobody was put in (the checks'
  own) is never taken. These, and a joinGame of a left game, do not wait for a countdown: a client whose
  between-levels countdown could still cash it out cashes out as its game stops
  (Server::HandOverBeforeClose, on the game's thread in the loop's last turn: `VOTE close client=0
  action=cashout`), as the countdown would at 0, so the chain's rewards still reach the account. That
  is the case of a client that crashed at the vote after a win: base5 kept its game, and the countdown
  handed the rewards over; now the login's joinGame or the next mission removes the game, and the
  rewards go at that moment instead.
- A joinGame finds no game once it is removed. The client sends joinGame at every login, for GID 1:
  its account's current_game_id, which the server always writes as 1 (game/api.cpp). In every saved
  log (the 2026-11-29 one at 09:28:06, on a server that had made no game yet) it got no answer: the
  client waits about 11 s for one (11.05-11.07 s from joinGame to its next Blaze call, Rooms
  selectViewUpdates, in all of them), then goes on to the ship and plays. That wait is the client's,
  as it always was, not a hang of this fix; whether an error reply would end it sooner is untested. A
  joinGame of a game every player has left but that still waits for its client is treated the same:
  the game is removed and the join gets no answer. So a game 1 kept from an earlier session (a client
  that crashed or was closed in it) is never joined again at login. That the client would have
  rejoined such a game is INFERRED from the request; no saved log shows the join answered.
- GAME_START_CHECK: Server::start (from finalizeGameCreation's StartGame) waits, at most 5 s, for
  RakNet's Startup. A failure is logged (`RakNet: Startup failed on UDP port 35910 for game N (the port
  is in use by another game or program, or a socket error)`: RakPeer::Startup also fails on a socket
  it cannot create or bind, then `GameManager: game N could not open UDP port 35910; held by game M (k
  player(s))` or `by no game of this server (another program, or a socket error)`),
  the game is removed and finalizeGameCreation gets GAMEMANAGER_ERR_INVALID_GAME_ID (INFERRED: the
  client's "Unable to start planet. Returning to ship.", from the error list in ResetDedicatedServer).
  Simplest safe choice: with the first key on, no game of this server holds the port when a new one
  starts, so a failure means another program, or another player's live game, holds it; neither may be
  stopped, and moving the game to another port would need the client to take the port from the game
  data's HNET instead of its own, which no play test has shown. Failing loudly is all that is left.

The self-checks play it offline (`campaign-second-mission-is-a-fresh-game` and the eight next to it;
the port is only the games' field, no socket is opened): mission 1 won with CHAIN_CONTINUE off, Cash
Out, removePlayer, exitGame's commit, the disconnect; mission 2 for the same player.
`campaign-left-game-waits-for-its-client` (kept while connected), `campaign-left-game-is-removed-when-
its-client-goes` (removed, stopped, its Instance freed), `campaign-second-mission-is-a-fresh-game` (the
only game on the port, a fresh cash-out block, its own pre-run vote: 0x00 the level's id and 0x10 0
where mission 1's after-win vote had 1 and 1, and its [02] from the ship hands nothing over and its [04]
gets its own block), `campaign-first-mission-rewards-committed-once`, `campaign-left-game-swept-at-the-
next-mission`, `campaign-left-game-removed-after-the-grace`, `campaign-rejoin-of-a-left-game-finds-none`,
`campaign-left-game-waits-for-the-vote-countdown` (CHAIN_CONTINUE on, 1 s countdown) and the control
`campaign-game-kept-with-remove-when-empty-off` (today's behaviour: kept, two games on the port, the
join finds it). The login and logout paths (`CheckLoginAndLogoutLeaveTheirGames`; the Blaze and web
requests cannot be made offline, so it calls GameManager::LeaveAllGames as they do):
`campaign-login-leaves-the-game-of-a-crashed-client` (1-1 won with CHAIN_CONTINUE on, the client still
connected at the vote with its countdown running, then a new login: left, close asked for, the user has
no game, the Instance has forgotten the player, kept for the countdown),
`campaign-left-game-in-its-countdown-hands-over-when-removed` (the login's joinGame of it: refused, the
game removed, `VOTE close` cashes the client out, one hand-over, committed once) and
`campaign-logout-leaves-its-game-through-the-blaze-thread` (a logout, the client's disconnect, and the
removal posted through the real io_context, which the check polls). tests/gameroster_test.cpp covers
the roster and GameClose::Ready. Read, not run (no check opens a socket or runs a served game's
thread): the RakNet failure path, the served game's loop calling UpdateClose and HandOverBeforeClose,
the erase as a game-thread task, and the Blaze/web handlers' one-line calls into GameManager.

## Config keys

| key | default | what it does |
|---|---|---|
| CHAIN_CONTINUE | false | the next level is prepared at LevelComplete, the vote shows it in the client's layout with the cap, and Continue loads it in the same game. false: base4's bytes on both votes (forced Cash Out after a win), base4's 30 s countdown with no resend or timeout, the encounter's own leader roll |
| CHAIN_UNLIMITED | true | cap 5 (unlimited) whenever Continue is allowed; false: the account's unlock_fuel_tanks capped at 5 (the original rule; 1 for the user's account) |
| CHAIN_ACROSS_TIERS | false | false refuses Continue from 24 to 25 and 48 to 49 (Warp Drive) |
| CHAIN_VOTE_TIMEOUT | true | between levels the vote cashes out at 0 (only with CHAIN_CONTINUE on) |
| CHAIN_VOTE_SECONDS | 150 | the between-levels countdown, at least 10 s (only with CHAIN_CONTINUE on; else 30) |
| CHAIN_DEPLOY_TIMEOUT | false | before a run the vote deploys the selected squad at 0 |
| GAME_REMOVE_WHEN_EMPTY | true | a game its last player left goes once its client is done, and a new game first removes every left one; false: removePlayer only clears the user's game, the Instance keeps the port and dead games stay until the server stops. The next mission then joins the stale game only with GAME_START_CHECK false too; with it true that mission's creation fails loudly. Both false is the old behaviour exactly |
| GAME_START_CHECK | true | a RakNet Startup failure (port in use, or a socket error) is logged with the port and fails the game's creation; false: silent, as before |
| PRE_RUN_VOTE_FROM_LEVEL | true | the vote before a run preloads the level's own leader and agent (0x29), sends its own VO (0x45, 0 when none) and the level spawns that leader, with CHAIN_CONTINUE off too; false: with CHAIN_CONTINUE off 1-1's constants at 0x29, the encounter's own leader roll, and reinfect_zelems at 0x45 for every level, as before (the client asks for that VO only when the progress is the index - 1, so at 1-1 only at progress 0) |
| SAVE_PROGRESSION | true | a won level's Cash Out raises the account's chain_progression to the highest index won (at most 72, never lower; INFERRED that the original raised it then and not at LevelComplete), and a lost run keeps the levels it won; needs SAVE_REWARDS and LOOT_REWARDS; false: never raised, as before ([loot.md](loot.md)) |
| SAVE_PROGRESSION_AT_LEAVE | true | a player who leaves the game (removePlayer, a logout, a new login) after winning levels of its run, with no Cash Out handed over and not at the vote after a win, keeps those levels: at the leave, before the logout's commit, a grant with only that chain_progression is posted (INFERRED); at the vote the Cash Out carries it instead; needs SAVE_PROGRESSION; false: only a Game Over keeps them, a quit after a Continue loses them, as in the round-5 merge ([loot.md](loot.md)) |

The checks set their own values per instance (Instance::SetCampaignKeysForCheck), never Config::Set.
PHYLUM_CHECK_SUITE (an environment variable for `--check-scripts` only): unset or `all` runs every
check, the campaign checks last; `campaign` only the campaign checks (the AI_MOBS=true folder);
`levels` only the per-level start walk.

## Every level starts (PHYLUM_CHECK_SUITE=levels)

Each level in a fresh offline instance, started as the client starts one (the vote, Deploy, status 2, 4
and 8, the DebugPing answer), then its boss fight started by hand. Good means: the Level and navmesh
load with spawn points, every markerset the Level names loads from its file (one absent from the game's
own data on both sides, the client's packages too, is reported as `absentInGame` and does not fail the
level: infinity_4_plants for 5-4), the director has points and a pool, one
boss fight whose leader is the prepared one, the objectives initialise, no script error, the level's
SPAWN lines traced, the client in the Dungeon. What a level needs that the server lacks is listed, not
failed. The markerset variants, and so the horde and spawn-point counts, are rolled per run.

After each level's start the suite (2026-12-01) also runs, for every level but the tutorial: its horde end to
end (`campaign-level-NN-<level>-horde-runs`, docs/director.md "The levels after 1-1"), one of each breakable
structure kind (`-structures-break`, docs/level-objects.md "The other levels' structures") and, where the level
has any, every tunnel (`-tunnels-work`, docs/level-objects.md "Tunnels"). With `HORDE_EVERY_LEVEL` every
campaign level has one horde (the "hordes" column below is from before it, with the first seed).

| idx | w-l | level | verdict | spawn points | wander/spike sets | hordes (this roll) | leader | objectives | needs |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 1-1 | zelems_1 | good | 4 | 341/10 | 0 | ZelemSpecialHaster_Captain.Noun | 5 | 61 DEST_ markers |
| 2 | 1-2 | zelems_3 | good | 4 | 465/8 | 1 | ZelemSpecialOne_Captain.Noun | 5 | 97 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 3 | 1-3 | nocturna_4 | good | 4 | 349/9 | 0 | NocturnaSpecialLeech_Captain.Noun | 5 | 4 TunnelTeleporter, 128 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 4 | 1-4 | nocturna_1 | good | 4 | 247/8 | 1 | ShadowBoss.Noun | 5 | 104 DEST_ markers |
| 5 | 2-1 | verdanth_1 | good | 4 | 137/11 | 0 | VerdanthSpecialOne_Captain.Noun | 5 | 55 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 6 | 2-2 | verdanth_3 | good | 4 | 389/8 | 1 | NomadSpecialOne_Captain.Noun | 5 | 101 DEST_ markers |
| 7 | 2-3 | zelems_2 | good | 4 | 362/9 | 1 | NomadSnipe_Captain.Noun | 5 | 34 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 8 | 2-4 | zelems_4 | good | 4 | 510/12 | 1 | ZelemBoss.Noun | 5 | 154 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 9 | 3-1 | cryos_4 | good | 4 | 181/10 | 0 | CryosElementalSpecialThree_Captain.Noun | 5 | 58 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 10 | 3-2 | cryos_3 | good | 4 | 287/13 | 1 | NomadRuption_Captain.Noun | 5 | 12 TunnelTeleporter, 385 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 11 | 3-3 | verdanth_2 | good | 4 | 300/10 | 0 | CryosSpecialThree_Captain.Noun | 5 | 65 DEST_ markers |
| 12 | 3-4 | verdanth_4 | good | 4 | 248/9 | 0 | verdanthboss.Noun | 5 | 81 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 13 | 4-1 | infinity_2 | good | 4 | 370/12 | 1 | CitadelSpecialFour_Captain.Noun | 5 | 4 TunnelTeleporter, 245 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 14 | 4-2 | infinity_3 | good | 4 | 247/12 | 0 | NomadShielder_Captain.Noun | 5 | 6 TunnelTeleporter, 125 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 15 | 4-3 | cryos_1 | good | 4 | 265/10 | 1 | CryosSpecialTwo_Captain.Noun | 5 | 76 DEST_ markers |
| 16 | 4-4 | cryos_2 | good | 4 | 231/7 | 1 | cryosboss.Noun | 5 | 6 TunnelTeleporter, 40 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 17 | 5-1 | nocturna_3 | good | 4 | 241/11 | 0 | NocturnaSpecialMunch_Captain.Noun | 5 | 184 DEST_ markers |
| 18 | 5-2 | nocturna_2 | good | 4 | 309/8 | 0 | Rezzer_Captain.Noun | 5 | 50 DEST_ markers |
| 19 | 5-3 | infinity_1 | good | 4 | 238/10 | 1 | CitadelSpecialThree_Captain.Noun | 5 | 4 TunnelTeleporter, 178 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only) |
| 20 | 5-4 | infinity_4 | good | 4 | 304/11 | 1 | citadelboss.Noun | 5 | 212 DEST_ markers, no LevelExitPoint (RETURN TO SHIP only); names infinity_4_plants.Markerset, absent from the server data and the client's packages (absentInGame=1) |
| 21 | 6-1 | scaldron_2 | good | 4 | 352/8 | 0 | NomadBioSpecialTwo_Captain.Noun | 5 | 56 DEST_ markers, Scaldron 3-stage boss, no LevelExitPoint (RETURN TO SHIP only) |
| 22 | 6-2 | scaldron_1 | good | 4 | 268/9 | 1 | NomadScope_Captain.Noun | 5 | 2 TunnelTeleporter, 103 DEST_ markers, Scaldron 3-stage boss, no LevelExitPoint (RETURN TO SHIP only) |
| 23 | 6-3 | scaldron_3 | good | 4 | 217/8 | 1 | NomadWithDrone_Captain.Noun | 5 | 26 DEST_ markers, Scaldron 3-stage boss, no LevelExitPoint (RETURN TO SHIP only) |
| 24 | 6-4 | scaldron_4 | good | 4 | 554/12 | 0 | scaldronboss.Noun | 5 | 59 DEST_ markers, Scaldron 3-stage boss |
| 0 | tut | Darkspore_Tutorial_cryos_1 | good | 1 | 0/0 | 0 | cryosboss.Noun | 1 | no LevelExitPoint (RETURN TO SHIP only) |
| 25 | 7-1 | cryos_1 | good | 4 | 265/7 | 1 | CryosSpecialOne_Captain_2.Noun | 5 | 76 DEST_ markers |
| 48 | 12-4 | scaldron_1 | good | 4 | 220/10 | 0 | ScaldronBoss_2.Noun | 5 | 2 TunnelTeleporter, 103 DEST_ markers, Scaldron 3-stage boss, no LevelExitPoint (RETURN TO SHIP only) |
| 72 | 18-4 | scaldron_3 | good | 4 | 217/7 | 1 | ScaldronBoss_3.Noun | 5 | 26 DEST_ markers, Scaldron 3-stage boss, no LevelExitPoint (RETURN TO SHIP only) |

The "N DEST_ markers" of the table count every DEST_ marker of every markerset the Level names. With
`LEVEL_DESTRUCTIBLES` on, those of type DestructibleOrnament in the markersets the client loads are made
(the suite's `destructiblesMade`, 25 for 1-1; [level-objects.md](level-objects.md) has every level), and
each level must make all of them for its verdict to be good.

1-3 (nocturna_4) and 2-1 (verdanth_1) start their boss arena from a tutorial job that calls
nPlayer.UnlockCrystals, DropCrystals or UnlockOverdrive; these are now bound as INFERRED stubs (a flag
and a trace), so the jobs reach their ActivateHordeSpawn (`tutorial-catalyst-job-starts-its-horde`,
`tutorial-overdrive-job-starts-its-horde`). The tutorial (index 0) has no director points: it is a
scripted level (game type 1), not run as a chain level.

## Not done

- A level loaded at CreateGame is a first visit whatever the creator's chain_progression (no player has
  joined yet): a 1-1 replay at progress 1 is prepared from firstTimeConfig, where the client's rule
  (0x9fc445) makes it a repeat visit (levelConfig).
- A player who quits at the vote after a win without a Cash Out keeps neither the rewards nor the
  progression of that level (the ledger stays in the instance), unless the countdown's Cash Out comes at
  the left game's close. A quit in a level reached by Continue loses the run's rewards, but with
  `SAVE_PROGRESSION_AT_LEAVE` (the default) the levels it won stay won. A server stopped while a player
  is still in a game (Ctrl-C mid level) keeps nothing of that run, as before.
- The variant-markerset roll follows the client's seed only with `MARKERSET_CLIENT_ROLL` on (the
  default; [level-objects.md](level-objects.md)). Not yet seen in game.
- Teleporter_OnEnter (two levels' Teleporter markers, no network component): not run. TunnelTeleporter now
  runs on the server (`LEVEL_TUNNELS`, [level-objects.md](level-objects.md)); the client's callback does nothing.
- Past 6-4 (tier 2 and 3, from index 25): the `_2` and `_3` enemy nouns (ScaldronBasicCopter_3, NomadScope_3)
  are not in the server data by name (the hash-named tier files are not read), so a creature of one spawns with
  no class and no health: the modifier system refuses its passive as dead (`refused-dead`) and a horde or boss
  wave of them empties at once (18-4 always, 12-4 when its roll picks them). Nobody can reach those levels yet.
- Destructibles (DEST_*) stand only (`LEVEL_DESTRUCTIBLES`, [level-objects.md](level-objects.md)): breaking
  them, Nocturna trees and roots as working objects, the DestroyAllDestructables objective.
- The Scaldron 3-stage boss: 6-x cannot end.
- ChainLevels unk4 (the 6-4 epilogue) and unk2/unk3 (cam_fmv_*): not sent; what the client does with
  them is not traced.
- The HTTP getGame and getRandomGame replies name zelems_1 as the planet (a replay API never seen
  called).
- Parties of more than one player across a chain move are untested (the per-player loops are kept).
- A [02] from the Spaceship state (a real pre-run Cash Out) still goes to the cash-out screen with the
  game's own block; with games removed when empty that block is a fresh game's (all zero), not the last
  mission's. What the original showed there is not known.
- A client that loses its RakNet connection mid-level without leaving Blaze keeps its game (RakNet never
  times out here); only removePlayer, a logout or a new login take it out.

## Play-test watch list

0. Two missions in one server run (no restart in between): after the first, the log shows `GameManager:
   game 1 has no player (its last player left); it goes once its client disconnects`, then `GameManager:
   game 1 is done (its client disconnected, ...)` and `GameManager: game 1 removed`. The second
   mission's vote is a pre-run vote of the level picked (with SAVE_PROGRESSION on, 1-2 after a 1-1 Cash
   Out; no MISSION COMPLETE, no forced Cash Out) and its level loads; finalizeGameCreation logs no
   `RakNet: Startup failed` line. Rewards: one `LOOT hand-over` and one `LOOT commit` per Cash Out (a
   continued chain hands over once, at its Cash Out); a quit without Cash Out (removePlayer, logout)
   hands over no reward, as before, but in a level reached by Continue the removePlayer logs `LOOT
   progression kept after a leave player=0 chain_progression=N` (`SAVE_PROGRESSION_AT_LEAVE`), which the
   logout's (or the next getAccount's) commit saves. At every login the client waits about 11 s on its joinGame, as it
   always has: not a reason to turn a key off. If the client shows an error when the first game goes,
   set GAME_REMOVE_WHEN_EMPTY to false and restart the server between missions, as before (without the
   restart, GAME_START_CHECK makes the next mission's creation fail loudly; both keys false is the old
   behaviour exactly). A `RakNet: Startup failed` line means something else holds UDP 35910, or a
   socket error.

1. The vote before 1-1 is base4's bytes with either key value but its VO byte, the countdown sent
   once. With `PRE_RUN_VOTE_FROM_LEVEL` (default) 0x45 is 0, so the ship's vo_ship_flow_reinfect_zelems
   line (2-3's) is no longer asked for before 1-1; if a VO played there before and is now missing, that
   is this change, not a fault. This shows only on the first 1-1 played on this build: once 1-1 is won
   (chain_progression 1) the client asks for no VO at either 1-1 vote, whatever 0x45 holds and whatever
   the keys (0x448fd9; INFERRED that player+0x125c is the progression), so `PRE_RUN_VOTE_FROM_LEVEL=false`
   brings the line back only for an account still at 0. Its preload at 0x29 is the prepared leader and
   agent (1-1's constants), and 1-1 spawns that leader.
2. The vote after 1-1: the planet screen with 1-2 named, Continue enabled, the 150 s countdown, and the
   countdown corrected 2 s in. If anything is wrong, the fallback line at the top. Run 2 of the
   2026-11-29 play test reached it and Continued into 1-2 (the top of this page), so the client's
   planet-info fill with a real level after a win (the won > 0 branch at 0x529799..0x529bcd: loot levels
   through 0x9cadd0, DifficultyTuning, InitForNewPlanet; base4's after-win bytes made 0x9c5ff0 fail and
   skip it) has run once without a crash. What the screen showed was not recorded; watch its level name,
   countdown and Continue button.
3. Continue: the loading screen, 1-2 loading, the HUD, the squad deployed, objectives listed, enemies
   and the boss of 1-2.
4. The catalysts held at 1-1's end on the HUD in 1-2.
5. Cash Out after 1-1 with Continue offered: the cash-out screen as before.
6. Letting the countdown run out after a won level: the cash-out screen.
7. 1-3: its TunnelTeleporters, and its boss arena starting from the tutorial job.
8. After a Continue, the Blaze game attributes (the game's SelectedDifficulty) and the HTTP replay API
   still name the run's first level. Nothing in the play-test logs reads them mid-game; a web-UI page
   or a reconnect that shows the wrong level would come from there.
9. Use the existing account to compare with today. A new account now starts at 1-1 (chain_progression
   0): its 1-1 is a first visit, so its abilities start locked until the tutorial job unlocks them.
10. The MapRoom after a won 1-1 and its Cash Out (`SAVE_PROGRESSION`): the server log's `LOOT hand-over
   ... chain_progression=1` and `LOOT commit at exitGame: ... chain_progression=1`; the account file's
   `<chain_progression>1</chain_progression>`; the MapRoom then offers 1-2. With
   `GAME_REMOVE_WHEN_EMPTY` on (the default) pick it in the same server run (item 0); with that key off,
   stop and restart recap_server and log in again before every new mission (1-2, and a 1-1 replay too),
   or the mission joins the first game's finished instance. Then the vote before 1-2 shows its own
   enemies and 1-2 loads (zelems_3, Gnarled Plateau). The vote after a won 1-2 still
   titles it "DARKSPORE THREAT 1-1" with an odd star level (base4's after-win values, above); judge the
   win by `LOOT hand-over ... chain_progression=2` and the account file. A 1-1 replay now starts with
   five abilities unlocked (HUD ability 2 and the hero's own squad ability open from the start, the
   tutorial jobs unlock nothing more), as a beaten level should. To undo only the progression: stop the
   server and set `<chain_progression>` back by hand. Do not copy the `.pre-loot` file back for that: it
   is the account before the first rewarded save, so it also takes back every reward (DNA, XP, parts)
   and every account edit (squads) since then (loot.md). `SAVE_PROGRESSION=false` stops further raises.
