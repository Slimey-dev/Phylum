# Loot and rewards

What a player earns from a level: the cash-out's items, its DNA and XP, and (later stages) the items
and DNA that drop in the level. EA's server code is gone; the rules here come from the client
(Darkspore.exe 5.3.0.103) and the game's data wherever those hold one, and are marked INFERRED where
they do not.

## Config keys

| Key | Default | What |
| --- | --- | --- |
| `LOOT_PACKAGE_PATH` | `data/../../../Data/AssetData_Binary.package` | The client package with the loot records. Opened read only, once at server start. Relative paths go through the `data` link, so the default finds `Darkspore/Data` from `DarksporeBin/Server` and from any folder whose `data` links there. |
| `LOOT_REWARDS` | `true` | The cash-out by the game's rules (below). `false` sends the old placeholders byte for byte: four random parts with no affixes, DNA 50, no XP, this level's medals, chances 50/30, the vote panel's 30+30p DNA and 40+40p XP. |
| `LOOT_DROPS` | `true` | In-level drops (below): DNA objects and item containers on enemy deaths, DNA picked up by walking over it. On by default since 2026-12-01, at the user's request before the play test; what the client shows of it has not been seen in play. With it off, a kill's DNA is collected at the kill. |
| `SAVE_REWARDS` | `true` | What a Cash Out hands over is credited to the account and saved (below), with a never-overwritten `<account>.xml.pre-loot` copy first. `false` shows the rewards only. Needs `LOOT_REWARDS`. |
| `SAVE_PROGRESSION` | `true` | A won level raises the account's `chain_progression` at the same commit (below), so the MapRoom offers the next level. `false`: no grant carries a progression and `chain_progression` is never raised, as before. Needs `SAVE_REWARDS` and `LOOT_REWARDS`. |

## The data

All loaded once by `LootTables::LoadAtStartup` (game/lootdata.h), at server start and in
`--check-scripts`. Any failure is logged on one `LOOT` line and leaves an empty set; nothing loads on
the game thread.

- **The loot records** come from the client's own package (`AssetData_Binary.package`, DBPF 3.0,
  RefPack): 2408 LootRigblock (type 0x1bced3d7), 328 LootSuffix (0x447dc2e5), 338 LootPrefix
  (0x6a1812c6). They are decoded at the offsets the client's filters read (`lootcatalog.h`). The
  server's `serverdata/lootprefix` XML lost the first letters of its first list entries, so prefix part
  masks cannot be rebuilt from it; the rigblock and suffix XML agree with the records (self-check
  `loot-catalog-agrees-with-the-xml`).
- **LootPreferences** (`serverdata/lootpreferences/lootpreferences1.LootPreferences.xml`): slot and
  science chances, minimum drop levels, the in-level rarity chances per tier, the item level terms and
  the item cost.
- **LootRules.lua** (`serverdata/lua`), the game's own bytecode, run in a Lua state of its own
  (`lootrules.h`) with only the base and math libraries. GlobalDefinitions.lua is not loaded (its first
  line needs nUtil); the wrapper defines `nObjectiveStatus` with GlobalDefinitions' values
  (InProgress 0, Failed 1, Bronze 2, Silver 3, Gold 4).
- **DifficultyTuning** `ItemLevelRange`: its y per difficulty is the Special item level and its x the
  Uncommon one, which the ported item level reproduces for d = 1..8 (self-check
  `item-levels-match-itemlevelrange`).

## The loot roll (client 0x9cd990)

The client's only loot roll, ported in `lootroll.h` (`RollLoot`). In order:

1. **Slot**: a weighted draw over the slot chances (all 100), entries whose minDropLevel is above the
   difficulty removed, normalised, sorted (0x9cc5f0) and made cumulative (0x9cd1f0). Bits: defense 1,
   offense 2, utility 4, hand 16, foot 32, weapon 64. At d = 1..8: defense, offense, utility and weapon
   25 % each; feet from d = 9, hands from d = 17.
2. **Science**: every bit at difficulty 1 or for a weapon, else a weighted draw (cyber 1, chrono 2,
   bio 4, plasma 8, necro 16).
3. **Roll** = ceil(Unit() * 100). Rarity by nested tails: not unique, Common 0; Uncommon 1 when
   roll > 100 - pU; then Rare 2 when roll > 100 - pR; then Epic 3 when roll > 100 - pE. Unique: Special
   4, Rarified 5 when roll > 100 - pR, Purified 6 when roll > 100 - pE.
4. **Item level** (0x9cadd0), with tier = ceil(d / 4) and sub = d - 4 (tier - 1) (0x9bcc70):
   (r < 4 ? r - 1 : r - 4) * 5 + 10 tier + sub, + 6 with the bonus flag, + 6 for a unique item on a
   tier's last level, + min(planets - 1, 3) when planets > 1 and not on a tier's last level. 1-1:
   Common 6, Uncommon 11, Rare 16, Epic 21; Special 11, Rarified 16, Purified 21.
5. **Rigblock**: uniform among the records with the same isUnique, the slot in their part mask, the
   science in their science mask and the level in their range (0x9cce60).
6. **Suffix**: uniform among isUnique == (rarity > 3), basic ones only for Common, the slot, the
   rigblock's science and the level (0x9ccf80).
7. **Prefix** for rarities 2, 3, 5 and 6, from the record's masks at +0x224/+0x22c (0x9cd0d0); 3 and 6
   draw a second one with another index (with one candidate, the same twice).
8. No rigblock, suffix or needed prefix: no item.

The hero is not an input: the client's rule never reads the class masks.

## The cash-out (`LOOT_REWARDS`)

The cash-out block (ChainCashOut 0xAB subtype 0, 712 bytes, `cashout.h`), as `Instance::FillLootRewards`
fills it at each LevelComplete:

- **Items**: one per planet completed, at most 4. Evidence: Chain4.swf's parts sequence plays
  onePart..fourPart from `clamp(numPlanetsCompleted - 1, 0, 3)`, and sprite 344's frames place
  mc_partClip1 only, then 2, 3, 4, one more per frame set; nLootRules[1]'s first result is
  min(planets, 4). After 1-1 alone the client shows one item. The records past it are 0.
- **Bands**: the client's roll text (0x407540) is "1-(100-a)" Special, "(101-a)-(100-b)" Rarified,
  "(101-b)-100" Purified, with a = block 0x64 and b = block 0x74. That is the unique roll's tails, so
  a is the rare chance pR, b the epic chance pE, and the items have client rarities 4, 5 and 6.
- **Chances**: 0x64 and 0x74 are nLootRules[1]'s second and third results. Its arguments are
  (planets, tier, gold, silver, bronze, noMedal, bonus, lootFind); gold, silver and bronze count 6, 3
  and 1, divided by planets, then + 4 per planet past the first, .5 rounded up. 1-1 with 2 gold,
  1 silver, 2 bronze: 17 and 0. EpicChance at tier 1 is 0, so no Purified item comes from 1-1.
- **Medals** (0x34/0x44/0x54) are the chain's totals: the client's medal tooltips and nLootRules[1]
  both divide them by the planets, so the original block held the whole chain's. The `RewardLedger`
  keeps them per player. The planets passed to nLootRules[1] and to the item roll are the ledger's
  count of levels those totals were summed over, not the block's planetsCompleted, which the vote's
  won count clamp holds at 5 (CampaignRun::ClampWon) while `CHAIN_UNLIMITED` lets a chain go past 5.
  INFERRED: what the original counted past 5 is not known; this keeps the medal average an average.
  Up to 5 levels the two are the same.
- **Item records**: rigblock, suffix, prefix, second prefix as asset hashes, then level, rarity, roll.
  The hash is FNV-1 of the lower-cased `_Generated/LootRigblock<n>.LootRigblock` (`LootSuffix`,
  `LootPrefix` the same). For the rigblock this is proven (the API's parts and the old cash-out). For
  the affixes: the roll stores the value at +0x5c of each asset handle (0x9cd990, near 0x9cde20); the
  asset table's entries are made by 0x9c83a0, which puts the FNV of the asset's full name there, and
  0x9c5f20/0x9c5ff0 look assets up by that hash. So the affixes use the same full-path form. "No affix"
  is 0.
- **Fallbacks**: when the loot data or the rules failed to load, the old placeholders are sent and a
  `LOOT cash-out fell back: <reason>` line goes to the console and the trace (self-check
  `cash-out-used-the-game-rules` fails then). When an item cannot be rolled, `RollCashOutItem` tries 16
  times, then once with every science bit, then takes the first eligible unique rigblock with its
  first eligible unique suffix, then the old placeholder part; each is logged as `LOOT cash-out item
  ... source=`. At 1-1 none of this happens (every eligible rigblock has a suffix and a prefix).

## DNA and XP (`LOOT_REWARDS`)

- **DNA collected** (block 0x04, "~dnaAmount~ DNA Collected"; the vote panel's dnaCollected at
  0x55 + 4p): the DNA the kills dropped, by the client's rule 0x9cabf0 (`lootdrops.h`). A death drops
  DNA only if the victim is not a hero, not a pet, not on the players' team (1) and its class drops DNA
  (dropType DNA, or no list at all). Then: nothing below difficulty 1; a 25 % chance; amount =
  max(1, round(4 * value * 0.1 * g(L) * r * (1 + DNADropped))), with value the class's challengeValue
  (+30 for an Elite), L = sub + 10 tier, g = 1.03^L up to 70, then 1.02 and 1.01 per level, r uniform in
  0.5..1.5. A 1-1 minion (value 4) gives 1..3, value 6 gives 2..5. Each drop is a `LOOT dna` trace line.
- **XP**: before (0x14) is the account's, after (0x24) adds one award per completed level of the chain
  (`xpaward.h`), capped at the client table's top (2,410,500); the vote panel's XP added (0x65 + 4p) is
  this level's part of it, from the same level and XP the cash-out's before is taken at (the account's
  with any Cash Out not committed yet). An account at the cap earns 0: the user's own account (level
  100, 2,410,500 XP) shows XP 0 on every panel, so checking the XP part in play needs a lower-level
  account.

## Rewards to the account (`SAVE_REWARDS`)

- **When**: everything a chain earned (its DNA collected, its XP, its cash-out items, and later its
  picked-up items) is staged per player in the instance's `RewardLedger` and handed over once, when the
  chain is cashed out (`Server::CashOut` -> `Instance::HandOverRewards`, a `LOOT hand-over` line): the
  player's Cash Out click (ChainPlayerMsgs subtype 2), and with the campaign track's `CHAIN_CONTINUE` on
  also the between-levels countdown running out (`CHAIN_VOTE_TIMEOUT`, "Time until automatic Reward")
  and a refused Continue ([campaign.md](campaign.md); INFERRED). Only a Cash Out from the vote after a
  won level hands over (the client in ChainVoting, the chain completed): a stray or early [02] anywhere
  else still takes the client to the cash-out screen, as base4 did, but logs `LOOT hand-over client=..
  skipped=not at the vote after a win` and keeps the chain's one hand-over for the real Cash Out
  (`campaign-stray-cash-out-keeps-the-rewards`). A Continue keeps the ledger, so a chain
  of levels is cashed out together (`campaign-chain-cash-out-credits-both-levels`). It goes into the user's `RewardMailbox`. A lost chain (Game Over), the LEVEL_END=false stand-in
  or leaving without a Cash Out hands over nothing (a lost chain still keeps the levels it won, with
  `SAVE_PROGRESSION`: below).
- **Commit**: the web API commits the mailbox to the account before it answers api.game.exitGame,
  api.account.getAccount, api.inventory.getPartList and api.account.logout (the client calls them in
  that order after a cash-out; play test server.logs of 2026-11-28), on the HTTP thread, under the
  mailbox's lock (`User::CommitRewards`, a `LOOT commit` line). DNA is added (saturating), XP and level
  by the XP rule (never lowered, XP capped at 2,410,500, level at most 100), the parts appended: their
  API ids are their 1-based positions, so they are known only then. A user who leaves before any of
  those calls has the waiting grants committed and saved all the same, with `SAVE_REWARDS` on only
  (`User::CommitRewardsOnLeave`): at a Blaze logout, and at the server's exit (Ctrl-C; after its games
  are removed; not in `--check-scripts`). `campaign-leave-commits-the-rewards` drives the real Blaze
  logout and reads the saved file back; the exit's loop runs only when a real server stops, so it is
  covered by reading only.
- **The game may go before the commit**: the grant is in the user's mailbox from the [02] on, so the
  commit does not need the Instance. With GAME_REMOVE_WHEN_EMPTY on a game its last player left is
  removed once its client disconnects (in the client's order: [02], [04], removePlayer, exitGame, then
  the disconnect), and on its own never while a between-levels countdown could still hand over; a
  sweep or joinGame that removes it sooner cashes that client out as the game stops, as the countdown
  would at 0 ([campaign.md](campaign.md), "When a game goes"; `campaign-first-mission-rewards-committed-once`,
  `campaign-left-game-waits-for-the-vote-countdown`, `campaign-left-game-in-its-countdown-hands-over-when-removed`).
- **Chain progression** (`SAVE_PROGRESSION`): the MapRoom offers `min(chain_progression + 1, 72)`
  from the account copy getAccount gives the client (0x5177ac; the labs player's +0x2a18), so
  `chain_progression` is the highest level cleared. Phylum raises it with the Cash Out (INFERRED when:
  the client does not show whether the original raised it at LevelComplete instead). CompleteLevel records each won level's chain index
  in the ledger (`RewardLedger::RecordWon`, per player, kept over a chain); the hand-over puts the
  highest into the grant (`RewardGrant::chainProgression`, ` chain_progression=N` at the end of the
  `LOOT hand-over` line), also when the chain earned no DNA, XP or part (a hand-over that is empty as a
  reward still goes when it carries a progression); the commit sets `chain_progression = max(old,
  N)`, at most 72 (`RewardCommit::maxChainProgression`), never lower (an account set past 72 by hand
  keeps its value), and the `LOOT commit` line ends with ` chain_progression=`. So after a won 1-1's
  Cash Out the exitGame commit saves 1 and the getAccount right after it returns 1: the MapRoom offers
  1-2 (SelectedDifficulty 2, zelems_3). A 1-1 replay keeps 1; with `CHAIN_CONTINUE` on, 1-1 won,
  Continue, 1-2 won and a Cash Out give 2 in the one grant. `campaign-cash-out-raises-chain-progression`
  (1-1 gives 1 in the saved check file, a replay keeps 1, 1-2 gives 2),
  `campaign-progression-only-cash-out-raises-it` (no DNA, XP or part; and with the key off nothing is
  posted, as before), `campaign-chain-cash-out-records-progression-2`, the account copy check
  (`chain_progression` is the only field besides dna, xp/level and the new part that changes), and the
  doctests in rewards_test.cpp and rewardledger_test.cpp.
- **A lost run keeps the levels it won** (INFERRED: the client does not say what the original did;
  this is the choice that cannot lose the player's progress). A squad wipe after a Continue still loses
  the run's DNA, XP and items (the ledger is cleared, tip 0x0b21ef7b), but FailLevel first posts, per
  player who won a level of the chain and had nothing handed over, a grant with only that progression
  (`Instance::KeepProgressionOfLostRun`, a `LOOT progression kept after a loss player=0
  chain_progression=1` line), which the next commit saves (`campaign-lost-run-keeps-won-progression`).
  With `CHAIN_CONTINUE` off a run is one level, so a lost one has won nothing.
- **A quit keeps them too** (`SAVE_PROGRESSION_AT_LEAVE`, default true; INFERRED, the same choice). In
  run 2 of the 2026-11-29 play test the user won 1-1, Continued, and quit 1-2 from the menu
  (removePlayer REAS 6, then api.account.logout): nothing was handed over, so chain_progression stayed 0
  and the MapRoom kept offering 1-1 only, where a squad wipe would have kept 1. Now
  `GameManager::RemovePlayer` (removePlayer, a Blaze or web logout, a new login) first calls
  `Instance::KeepProgressionAtLeave`: a player who won a level of the run, got no hand-over and is not at
  the vote after a win gets a grant with only that progression (a `LOOT progression kept after a leave
  player=0 chain_progression=1` line), once. It is posted before the call returns, so the logout's
  commit right after the removePlayer saves it: a logout drops the User (`User::Logout` ->
  `UserManager::RemoveUser`), and a grant posted to it later would never be committed. The Blaze/HTTP
  thread does not read the ledger: the game's thread copies what a leave would keep every turn
  (`Instance::RefreshProgressionAtLeave`, under its own mutex), and with no game thread (an offline check)
  the ledger is read directly. At the vote after a win (the level completed, no Continue yet) a leave
  posts nothing: the Cash Out the client may have sent just before its removePlayer, or the countdown's
  hand-over at a left game's close, carries the progression, and a grant at the leave would double it.
  Off: only a Game Over keeps the levels, as in the round-5 merge
  (`campaign-quit-after-continue-keeps-won-progression`: a quit after a Continue, the same with the stale
  game of `GAME_REMOVE_WHEN_EMPTY` off, a Cash Out then a leave, a leave at the vote whose Cash Out is
  read after it, and the key off).
- **What the user sees from it**: the HUD's ability unlocks follow the account's progression
  (`AbilityUnlocks::StartCount`, docs/director.md). At progress 0 (today) 1-1 starts with 3 unlocked
  and its tutorial jobs open HUD ability 2 at the halfway zone and the hero's own squad ability at the
  boss (5). After the first won 1-1 (progress 1) a 1-1 replay starts at 5 and stays there: the
  tutorial jobs test `HasBeatenThisLevel` and unlock nothing (`boss-arena-spawns-captain`'s
  beatenKeepsFive), the same 5 a first 1-1 ends with, so nothing is less open than before. 1-2 starts
  at 5 as before and its support zone opens every squad ability (9). Once 1-2 is won (progress 2) 1-1
  and 1-2 start with everything. Every other level starts with everything, as before.
- **Not covered**: a player who quits at the vote after a win without a Cash Out (with `CHAIN_CONTINUE`
  off the vote's countdown does nothing at 0): the ledger stays in the instance, so that level's
  rewards are lost, as before, and so is its progression unless a Cash Out still comes (the leave
  posts nothing at the vote, above). A server stopped with a player still in a game keeps nothing of
  that run. The players' in-game copy
  (`Player::mChainProgression`, LabsPlayer field 17) is not raised during the run; the next game reads
  the committed account. A joining player reads the account's level, XP, DNA and chain_progression
  under the reward mailbox's mutex (`RewardMailbox::View`), since the commit writes them on the HTTP
  thread; the parts list is not covered by it.
- **Parts**: `Part::FromLoot`: the item's records, its level, stored rarity = client rarity + 1 (the
  client's part parser 0x4acc60 subtracts 1, so a Special item is stored and served as 5). INFERRED:
  market_status 1 (owned), usage 1, status 0, not flair, on no creature, created now, cost =
  round(20 * 1.03^level / 10) * 10 (LootPreferences itemCost).
- **Saving**: before the first rewards save of an account file, ever, the file is copied to
  `<file>.pre-loot`, which is never overwritten; without that copy nothing is committed. Saves are atomic
  (`<file>.tmp`, flushed to the disk with fsync, then a rename, then the folder flushed; not on Windows) and the first save of a file in a server run keeps the old file as
  `<file>.bak` (`storagefile.h`). In `--check-scripts`, saves go only to `./storage/check`, never under
  `data` or `data/..`.
- **To undo the rewards**: stop the server and copy `storage/user/<account>.xml.pre-loot` over
  `storage/user/<account>.xml` (the user's: `a@a.xml.pre-loot` over `a@a.xml`, in
  `DarksporeBin/Server/storage/user`). `<account>.xml.bak` is the file as it was when the last server run
  first saved it. Then, to keep rewards display-only, set `SAVE_REWARDS` to `false` in config.xml.
  Copying `.pre-loot` back takes back everything since the first rewarded save: every Cash Out's DNA,
  XP and parts, the chain_progression, and every account edit made since (squads, for one).
- **To undo only the chain progression**: stop the server and set `<chain_progression>` in
  `storage/user/<account>.xml` back by hand; do not copy `.pre-loot` back for it (above). Then
  `SAVE_PROGRESSION=false` stops further raises.
- **Unverified until a play test**: whether the Arsenal and the hero editor show parts with stored
  rarity 5/6, levels 11/16 and non-zero affixes (the user's 2408 parts all store rarity 1, level 5, no
  affix, so the client has never been served one).
- The web API's `updatePartStatus` takes getPartList's 1-based ids (it indexed one past, unbounded).
- The account file's format is unchanged: a file saved by base4 reads and writes back byte for byte
  (tests/accountcopy_test.cpp on a copy of the user's account, with `DARKSPORE_ACCOUNT_COPY`).

## In-level drops (`LOOT_DROPS`, on by default since 2026-12-01)

0x9ce140, the client's death drop, after its orb branch (docs/orbs.md), with the constants the client
loads from ServerData resource 0x3b01d7f6 (loot scale 0.45 property 0x8c6d9f60, DNA chance 0.25
0x95189906, DNA value scale 0.1 0x29259e01, Elite bonus 30 0x52356bef):

- Only an enemy's death drops (not a hero, a pet or the players' team), by its class's dropType bits
  (no list: every type). value = challengeValue, + 30 for an Elite.
- **DNA** (bit 16): the DNA rule above; one `DNA.Noun` object with its LootData DNA amount, put on the
  navmesh at the victim. A living deployed hero within its trigger's sphere (radius 2) takes it: the
  amount goes to its player's ledger, a `dna_pickup` server event shows "DNA +n", the object goes
  (`Instance::UpdateDnaPickups`, `LOOT dna pickup`).
- **Loot** (bit 8): chance = players * value * 0.45 * 0.01, times (1 + the killer's LootFind). Draws by
  NpcType: Minion, Special, Agent one; Boss Below(2n + 1) + 3n; Interactable, Captain n; Destructible,
  Victim none. Each passing draw rolls an in-level item (0x9cdf40: not unique, the tier's
  npcDropRarityChances), dropped in the container of its rarity (white, green, Loot_Drop, purple), with
  LootData (the asset hashes, level, client rarity, instance id 0) and a PickUpLoot interactable with one
  use (`LOOT drop item`). 1-1: a minion of value 4 1.8 %, the captain 33.75 %.
- **Item pickup**: a container is picked up through the server's own pickup (InteractWithObject, as
  for every Loot noun): its item goes into the picker's ledger with an in-level id (1, 2, ...) and a
  LootPickup event carries that id as both lootReferenceId and lootInstanceId (the client's in-level
  inventory, 0x4e1d98, keys on them; with 0 every pickup fell onto one item), the asset hashes, level
  and client rarity (`LOOT pickup`). The items reach the account with the Cash Out, before the cash-out's.
- **Crystals** (bit 4, 0xa18600/0xa184e0): rounds by NpcType (one per player, a boss 1 or 2 per player);
  each from difficulty 4 (property 0x35820747) with chance % = value * 0.15 * (1 + the killer's
  CrystalFind) against a Below(100) draw; the level is sub + 10 tier plus a CrystalLevel offset
  (0xa17970), the noun one of crystaltuning's by weight among those whose level range holds it (0xa18390).
  It drops with its catalyst's LootData and is picked up by the server's own crystal pickup. None drop on
  1-1. All 192 crystaltuning nouns name a Catalyst (type, rarity, prismatic).
- **MarkNotWorthXP** (0xa03f70) clears the next byte (+0x9a), which nothing in the client reads. Phylum keeps
  it and nothing reads it: XP is given per finished level. **DNAPickup** (0xa03fa0), which the game's
  DNA_Follow calls when its DNA reaches a hero, is empty in the client; Phylum gives it the pickup it already
  makes when a hero stands on DNA (INFERRED). Both with `LATE_SCRIPT_FUNCTIONS`
  ([abilities.md](abilities.md), "Functions the later levels and heroes call").
- **MarkCantDropLoot** (0xa03f40): clears the object's can-drop byte (+0x99; set to 1 when an object is
  made, 0x9d1df0). The drop entry 0x9ce8d0 (nGameObject.DropStuffForObject's path into 0x9ce140) does
  nothing for a marked object, orbs included. modifier_resurrect, modifier_nomadbiospecialtwo_resurrect,
  modifier_persistent_npcaffix_rezzing and the doppler and shadow-boss clones mark theirs. Phylum binds
  it always (the scripts already ran past the call before: nGameObject's by-name lookup turns a missing
  name into a no-op), and a marked object gets no death drop (LOOT_DROPS), no kill DNA (LOOT_REWARDS) and
  no DropStuffForObject drop. Its death orbs are skipped only with LOOT_DROPS on, which is the default since
  2026-12-01: a marked object now drops no orbs either, as in the client.
- With `LOOT_DROPS` on a kill's DNA is no longer credited at the kill: it lies where the enemy died until a
  hero walks over it, and it goes to that hero's player. DNA nobody picks up is lost when the level ends, and
  a drop has no lifetime (it stays until taken or the level goes). INFERRED: the original's rule for DNA left
  lying was not found.
- Not built: the lob (2.5 m over 0.5 s; drops are placed where they land), the boss obelisks' drop by
  the rule (1-1's markers have challengeValue 0, so they would drop nothing; they keep the old catalyst),
  reliable sends for the loot updates, 0x9ce8d0's deferred drop (an object with a pending-drop record at
  +0x2cc stores the drop's arguments there instead of dropping at once).

## INFERRED (every section above)

- The cash-out roll itself: the client has no cash-out roll. Phylum uses the client's roll 0x9cd990
  with unique = 1, pR = block 0x64, pE = block 0x74, no bonus, planets = the planets completed (which
  gives levels above ItemLevelRange's y for planets > 1, d not a tier's last). The retries and the
  whole fallback chain.
- LootRules' arguments: tier = ceil(d / 4) (EpicChance has 18 entries, 72 levels / 4), bonus false
  (the cash-out bonus 0x84 is not built), lootFind 0 (no gear stats yet), noMedal = the objectives
  without a medal.
- How the original counted medals across a chain (Stage 4's to settle; the ledger keeps the totals).
- The item level is not raised in single player (0x9cb050 applies only in game modes 2 and 3).
- **XP, all of it**: neither the client nor the data holds an XP rule. One completed level gives the XP
  span of level E in the client's table, E = DifficultyTuning's ExpectedAvatarLevel for the difficulty
  (1-1: E = 4, 6000 - 3000 = 3000). A fresh account's first award lands exactly on a level's top, which
  the cash-out's XP bar draws as an empty bar (cosmetic; not nudged, since +1 would be a second invented
  number).
- No DNA reward for finishing a level: the block's DNA is what was collected.
- Until DNA objects drop in the level, a kill's DNA is collected at the kill. The player it goes to is
  the killer's (a pet's or a shot's owner); with nobody credited, in single player, the only player.
  The DNADropped is the credited player's deployed hero's. The Elite test is the EliteModifier
  (Elite.NPCAffix's) running on the victim. r is drawn as 0.5 + Unit().
- Rewards move on the Cash Out choice, all at once; a lost chain, the LEVEL_END=false stand-in and
  leaving without a Cash Out credit nothing (the client keeping in-level pickups in an inventory of
  their own, 0x4e1d98, points that way; not proven).
- chain_progression = the highest chain index won, raised at the Cash Out's commit (every client use
  reads it as "highest level cleared": the MapRoom's p + 1, the first visit p < index at 0x9fc445, the
  VO when p = index - 1 at 0x448fd9, HasBeatenThisLevel p >= index at 0xa054c0; whether the original
  raised it at LevelComplete or at the Cash Out is not in the client), and kept for the levels a lost
  run won.
- The earned parts' market_status, usage, status and cost (above). The inventory cap (unlock_inventory)
  is not enforced.
- The game thread reads the account's level and XP for the cash-out panel without the HTTP thread's
  lock (aligned u32 fields: at worst a stale figure).
- In-level drops: the client's gate (config flag 0x33184138) on; an empty roll drops nothing (the
  client would drop an empty container); the DNA object's reach is its trigger's sphereRadius 2; the
  picker's player gets the DNA; the in-level roll's planets 1; r drawn as 0.5 + Unit().
- Picked-up items: in-level ids are a per-instance counter (not account ids); single player only (the
  multiplayer LootRoll is not built); they are lost with a lost chain.

## Not built yet

- Multiplayer loot rolls (PlayersRollForLoot, LootRoll events), the game's own PickUpLoot and
  PickUpCrystal abilities (they call bindings the server lacks), DNA homing (DNA_Follow), the drops' lob,
  the cash-out bonus (block 0x84, cashout_bonus_time), unlockstuning, inventory capacity.

## Plan: equipping earned parts (Stage 5, "Finish hero editing and equipment")

What is known:
- The client's hero editor saves through api.creature.updateCreature. Its call (the comment in
  `API::game_creature_updateCreature`) carries `parts` (a number, 6 in the captured call), `stats`
  (`STR,14,3;DEX,23,5;...`: the client sends the stats it computed), `stats_ability_keyvalues`,
  `points`, `gear`, `cost` and the creature's images. The server today saves the images and the
  version, nothing about parts.
- Each part already has `creature_id` (Part::mEquippedToCreatureId), saved in the account file and
  served by getPartList; the user's 2408 parts all have 0.
- No updateCreature call was made in the play tests of 2026-11-28 (the editor was not used).

Steps for a later night:
1. Capture an updateCreature call with a part changed (a play test with the hero editor) and find what
   `parts` holds; read the client's request builder (0x4aa4b0 family) to confirm.
2. Equip: Creature::Update sets creature_id on the parts it names (and clears it on the ones it no
   longer has); getPartList honours its `creature_id-<id>;` filter; getCreature with include_parts serves
   them.
3. Stats: the client sends its own stat totals; first trust them (store and serve), then port the stat
   computation (LootPreferences pointValue_*, pointCost_*, baseStatScale_*, the affixes' Dist fields)
   to check them.
4. Apply a hero's equipped stats at deploy through the attribute system (AttributeFromScript), behind a
   config key, after the 1-1 play test shows the parts in the Arsenal.
- Crystals: the crystal level is not sent (LootData's catalyst level carries the rarity, as the
  server's pickup reads it back); who gets a crystal in multiplayer is not settled.

## The catalyst gate (CATALYST_GATE)

Built on 2026-11-30, not play-tested. Self-checks `catalysts-are-locked-until-their-tutorial`,
`tutorial-drops-a-crystal-by-the-hero`, `pickup-fills-only-the-accounts-slots`.

- **The lock.** LabsPlayer field 20, mbLockedCrystals (client player +0x136d). `nPlayer.UnlockCrystals(i)`
  clears it (0xa051e0), which 1-3's tutorial job (nTutorial_CatalystUnlock, at its boss arena) calls for
  a player who has not beaten the level. INFERRED: that an account which has not beaten 1-3 (chain
  progression below 3) starts locked; the native start value is not in the client. `ABILITY_UNLOCKS`
  false opens it for everyone.
- **The tutorial's drop.** `nPlayer.DropCrystals(i)` (0xa0bb10): for each player in the game one crystal,
  at a random point 1 to 3 m beyond half the hero's footprint (0x9ead40), rolled for the level's
  difficulty, 2 at least, and dropped for sure (the 1000 it passes to 0x9ca3d0). The server makes it as
  a death drop's crystal is made (crystaltuning's noun by level, its catalyst's LootData, a PickUpLoot
  interactable), traced as `CRYSTALS drop object= player= noun= level= at=`. It does not need
  `LOOT_DROPS`, which still decides whether enemies drop crystals (from difficulty 4).
- **The slots.** A pickup fills the first free slot among those the account has: its `unlock_catalysts`,
  1 to 9, read when the player is made. Before, all nine took a crystal whatever the account had. The
  server's own purchase (`User::UnlockUpgrade`) sets 4 to 9 for the six catalyst upgrades, so a fresh
  account was probably meant to have 3; `api.cpp` gives a new account 1, and the play-test account has 1.
  Not changed: the client's own table (unlockstuning) did not export cleanly, so 3 is not confirmed.

- **The game's own pickup.** `nPlayer.PickupCrystal(i, crystal)`, which the PickUpCrystal ability ends in,
  is bound to the server's pickup (`Instance::PickupCatalyst`). The server still answers a crystal's
  touch with its own pickup; the binding is there for a script that calls it.

`CATALYST_GATE` false: never locked, the tutorial drops nothing, nine slots, as before.

