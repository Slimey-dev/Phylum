# Orbs and health obelisks

Enemies drop health, mana and resurrect orbs when they die, and a health obelisk drops orbs when a hero
touches it. The rule is the client's death drop, 0x9ce140. Nothing in the client starts that drop
when an NPC dies: its only caller is the Lua binding `nGameObject.DropStuffForObject` (0xa03624). EA's
server started it on a death, so Phylum does that itself (`Instance::OnObjectDeath`).

The config key `ORB_DROPS` (default `true`) turns this on. With `false`, the old stand-in stays: one
health orb from an obelisk's touch, no drop on death and no pickups. An obelisk runs its own ability
only with `LEVEL_OBJECTIVES` on; with it off, a touch falls back to a drop at the hero, which has no
challenge, so no orbs. A resurrect orb's touch needs only `ORB_DROPS`.

The rule is in `orbdrops.h`, with no Instance in it, and its doctests are in `tests/orbdrops_test.cpp`.

## The drop

- **What it is worth**: an NPC's `NonPlayerClass` challengeValue (1-1's ZelemBasicChargeup 4,
  ZelemBasicHybrid 6). An object with no NPC class uses its interactable's challengeValue. A health
  obelisk's marker gives 100 (zelems_1_Obelisk_*), which replaces the noun's 150. With neither, there
  are no orbs.
- **Points**: challengeValue times OrbDifficultyScale at the difficulty, cast to int. The scale is the
  first table of DirectorTuning (5.0 at all 72 difficulties). Past the table's end it is 1.0, not the
  last entry (`OrbScaleAt`).
- **Rolls**: while points > 0, one Below(100) draw. The draw below points gives an orb. Then points
  drops by 100. So a 1-1 minion (20 or 30 points) has one roll at 20 % or 30 %, and a 1-1 health
  obelisk (500 points) drops exactly 5 orbs.
- **Which orb** (0x9fb360): h and m are the squads' average health and mana fractions (0x9faae0).
  The deployed hero counts only while alive; a reserve hero always counts, from its labs record, a dead
  one with 0 (`SlotVitals`). Then wH = (1 - h) * HealthOrbWeight + HealthOrbBase and
  total = (1 - m) * ManaOrbWeight + ManaOrbBase + wH. One Unit() draw: mana when wH / total <= the
  draw, else health. Hurt heroes get more health orbs.
- **Resurrect orbs** (0x9faf90): a health orb becomes a resurrect orb when all of these hold:
  - a hero died and no resurrect orb has answered that death yet,
  - fewer than ResurrectOrbMax (3) resurrect orbs dropped in the level,
  - more than ResurrectOrbTime (30 s) since that death,
  - more than ResurrectOrbKilled (20) kills since that death.

  The drop clears the death, so the next resurrect orb needs a new death. The state is
  `ResurrectOrbGate`.
- **Where**: the drop point is the navmesh point nearest the dead object (0x9e8d50). Each orb lands on
  a ring around it (0x9cbde0, `OrbScatter`): rings 2.5 m apart, min(32, int(r * pi)) slots each in
  shuffled order, the radius jittered by up to 0.625 m. A slot the navmesh moves by 1 m or more is
  skipped. After 4 rings the orb goes at the centre.
- **Lifetime**: a dropped orb lives 30 s (its noun's lifetime). Placed orbs (HealthOrbPlaced,
  ManaOrbPlaced) have none.

With the default config only the orb part of the drop is built. Catalysts (crystals from
crystaltuning), loot containers and DNA objects (bits 4, 8 and 0x10) are built behind `LOOT_DROPS`
(off by default), with their pickups; see [loot.md](loot.md). With it off, a kill's DNA is collected at
the kill (`LOOT_REWARDS`) and the catalysts keep the old stand-ins. An object marked by
`nGameObject.MarkCantDropLoot` drops nothing at all on the client (0x9ce8d0, orbs included); the server
skips its orbs only with `LOOT_DROPS` on. That is the default since 2026-12-01, so a marked object (a doppler
or Shadow boss copy, a mob raised by a resurrect modifier or the rezzing affix) now drops no orbs, as in the client.

## The tuning

The director prop file (group and instance 0x3b01d7f6 in ServerData.package) replaces the compiled
defaults (0x9cf190). Names come from their hashes. They are constants in `OrbTuning`; the server does
not read the prop file.

| Name | Value | Address | Compiled default |
| --- | --- | --- | --- |
| HealthOrbBase | 2.0 | 0x14cb0b8 | |
| ManaOrbBase | 2.0 | 0x14cb0bc | |
| HealthOrbWeight | 5.0 | 0x14cb0c0 | |
| ManaOrbWeight | 5.0 | 0x14cb0c4 | |
| ResurrectOrbTime | 30 s | 0x14cb0c8 | |
| ResurrectOrbMax | 3 | 0x14cb0cc | |
| ResurrectOrbKilled | 20 | 0x14cb0d0 | 30 |
| HealthOrbPercentage | 0.1 | 0x1164afc | 0.25 |
| ManaOrbPercentage | 0.1 | 0x1164b00 | 0.25 |
| ResurrectOrbPercentage | 0.5 | 0x1164b04 | 0.25 |

## The nouns

| Noun | Type | How it is picked up |
| --- | --- | --- |
| HealthOrb.Noun | 0x75B43FF2 | triggerVolume box, onEnter Orb_Pickup; lifetime 30 s |
| ManaOrb.Noun (file manaorb.Noun.xml) | 0xF402465F | the same |
| ResurrectOrb.Noun | 0xC035AAAD | interactable PickUpResurrectOrb, 1 use; lifetime 30 s |
| HealthOrbPlaced.Noun, ManaOrbPlaced.Noun | as above | as above, no lifetime |
| prefab_health_obelisk.Noun, health_obelisk.Noun | 0x0977AF61 | interactable InteractHealthObelisk, 1 use, challengeValue 150 |

The noun's `lifetime`, its `SharedComponentData/interactable` and its box `triggerVolume` are read
(`Noun::GetLifetime`, `GetInteractable`, `GetTriggerBox`). With useGameObjectDimensions the box is
the noun's cSPBoundingBox: for the orbs, centred 1 m up, 1 m wide and 3 m high.

## Pickup

- **Health and mana orbs** are the server's. Their box's onEnter names Orb_Pickup, a native trigger
  callback that the client registers by name (0xf53c10, through 0xa173a0) and leaves empty
  (0x9c98a0 does nothing). So the pickup comes when a hero enters the box. Each orb keeps who is inside
  (`TriggerOccupancy`, as the client's volumes do): a hero who stays inside does not pick it up again
  until it steps out and comes back in. A living deployed hero who enters gets HealthOrbPercentage or
  ManaOrbPercentage of its maximum, times 1 + OrbEffectiveness, at most what it is missing
  (`OrbRestore`). Then health_orb_pickup or mana_orb_pickup goes out (object = hero, the amount in
  field 14) and the orb is deleted. A full hero who enters gets health_orb_full or mana_orb_full, at
  most every 2 s, and the orb stays. An orb made on top of a hero counts as an entry on its first tick.
- **Resurrect orbs** are touched. The client sends ACTION type 11 (value = orb id) and predicts
  PickUpResurrectOrb (range 2, castTime 0.3). The server answers reply=1 with that ability. Its script
  calls `nPlayer.PickUpResurrectOrb` and deletes the orb. Each player's first dead hero comes back with
  ResurrectOrbPercentage (50 %) of its health, times 1 + OrbEffectiveness of the deployed hero
  (0xa082c0). resurrect_orb_pickup goes out with the amount in field 14. This needs no
  `LEVEL_OBJECTIVES`.
- **Health obelisks** are made from the chosen markerset variant. A touch runs InteractHealthObelisk:
  its script waits 1 s and calls `nGameObject.DropStuffForObject(obelisk, hero, nDropTypes.Orb)`, so
  the obelisk drops by its marker's challenge (5 orbs at 1-1).

The client uses the pickup and full events only for display (0x4dffb0), keyed on the event's object.

## Packets

- Drop: ObjectCreate for the orb, a ServerEvent with health_orb_drop, mana_orb_drop or
  resurrect_orb_drop at the drop point, and the resurrect orb's InteractableData.
- Health or mana pickup: the client sends nothing. The server sends the hero's ObjectUpdate, the
  pickup ServerEvent and the orb's ObjectDelete.
- Resurrect pickup: ACTION type 11, reply=1 with PickUpResurrectOrb, the labs update, ObjectGfxState 0,
  resurrect_orb_pickup, the orb's ObjectDelete, reply=4 at the cast's release.

## INFERRED and APPROXIMATE

- INFERRED: the client never writes the kill count or the death time the resurrect rule reads
  (director +0x488, +0x498, +0x4a0). Every enemy with an NPC class that is not a pet counts as a kill.
  A hero's death sets the time and takes the kill count then (`Instance::OnHeroDeath`).
- INFERRED: every such enemy drops on death by its class's dropType bits. An empty list means every
  type, as the Lua binding defaults its types to -1 (0xa035e0). 529 of 586 classes have none.
  Bosses list loot and catalysts, so they drop no orbs; fakes and death jobs list None.
- INFERRED: what a health or mana orb gives, and that it goes only to the hero who touched it. The
  client writes HealthOrbPercentage and ManaOrbPercentage but never reads them.
- INFERRED: a full hero leaves the orb where it is, and only a living deployed hero takes an orb
  (the box's activation type is 0, any object, so the server's callback chose).
- INFERRED: an orb made on top of a hero is entered on its first tick, and the full message goes at
  most every 2 s per hero, as the resurrect orb's does (0x9bce10).
- INFERRED: the server deletes a dropped orb at its noun's lifetime.
- APPROXIMATE: the orbs are put where they land; the client's lob (0xa2ef00, 2.5 m high, 0.5 s) is not
  sent. The ring's start angle and the shuffle's generator are not the client's.
- Not done: the drop delay (0x9ce8d0 defers a combatant's drop by its class's dropDelay, 0 for every
  1-1 class), deploying a revived hero at the orb in a group (0xdf3160), the critical-kill bonus.

## Traces

`script-live.txt` lines: `ORB drop object=... orb=... kind=... challenge=... points=...`,
`ORB pickup object=... orb=... health=...` (or `mana=`), `ORB full object=... orb=...`, `RESURRECT`.

## Self-checks

All are in `CheckOrbDrops`:

- `orb-drops-held-for-other-checks`: the other checks run with the orb drops held off
  (`Instance::SetOrbDropsForCheck`), as with `ORB_DROPS` false, so they run as before the orbs. A kill
  then draws nothing and drops nothing.
- `kill-drops-health-orbs-for-the-hurt`: the kind follows how hurt the squad is.
- `dead-squad-member-makes-a-resurrect-orb`: a deployed hero dies as in play, so `OnHeroDeath` sets the
  death. Its time is put back 31 s (`ResurrectOrbGate::AgeDeathForCheck`) and 20 kills are added, so the
  mob's own death is the 21st and opens the gate.
- `resurrect-orb-pickup-revives-the-hero`: touched with `LEVEL_OBJECTIVES` off.
- `health-orb-pickup-heals-and-full-keeps-it` and `full-hero-takes-the-orb-on-its-next-entry`: a full
  hero who is hurt inside an orb takes it only when it comes back in.
- `health-obelisk-drops-by-challenge`.
- `dropped-orb-goes-at-its-lifetime`: still there at 29 s, gone at 30 s (`Instance::AgeOrbsForCheck`).
