# Damage

How one hit is worked out (`Object::TakeDamage`, with the rules in `HitRoll`). Basic weapon attacks
and script calls to `nGameObject.TakeDamage` both go through it.

## Order

1. **Immune.** If the target's `Immune` attribute is above 0, nothing happens. The client is told `Immune`.
2. **Dodge or resist.** Physical hits roll against the target's `PhysicalDefense`, energy hits against
   `EnergyDefense`. Damage over time (`IsDoT`) skips this step.
   - chance = min(defense / DefenseRatingPerPercent, cap × 100) %
   - DefenseRatingPerPercent is the `RatingConversion` value for the current level (10 at 1-1).
   - The cap is `DodgePercentCap` or `ResistPercentCap` from MagicNumbers (both 0.8).
   - A dodged or resisted hit does no damage. The client is told `Dodge` or `Resist`.
3. **Base damage.** A random value in the damage range, times the damage multiplier (never below 0).
4. **Critical.** `AutoCrit` always crits. Otherwise the chance is `CriticalRating / (perPercent × 100)`.
   - For heroes, perPercent is the level's rating table value.
   - For anything else, the rating is counted in whole percents.
   - A critical hit does `CriticalDamageBonus` (2 in MagicNumbers) plus the attacker's
     `CriticalDamageIncrease`, never less than ×1.
5. **Reductions.** Each one is a fraction from 0 to 1, and each takes its share of what is left:
   - `DamageReduction`, always
   - `PhysicalDamageReduction` or `EnergyDamageReduction`, by the hit's source
   - `AoEResistance`, for area hits (`IsAoE`)
6. Health goes down, and the target dies at 0.

The Lua binding still returns `landed, damage, critical`. `landed` is false for a hit that was
dodged, resisted or stopped by immunity.

## What the client is told

Each hit and heal goes out as a CombatEvent, and the server traces each one as
`COMBAT target= source= delta= hp= flags=`. The client chooses its text by the sign of `deltaHealth`
alone (0x4e323d): above 0 it shows "-N" (or "Crit! -N"), below 0 a heal "+N".

- **A hit** names its attacker as the source, the caster or, for a modifier's or a DoT's hit, its
  snapshot's owner. The client's own hits then get its "damage done by me" text and hit sound
  (0x4e3286). `deltaHealth` is the damage. The shown number, `integerHpChange`, is the whole points
  the target lost, int(HP before) - int(HP after), so a killing blow shows what it had left
  (INFERRED from the native heal, which counts it that way; the client has no damage sender). The
  flags are as the native builder sets them (0x9e4d90): `Damage` (1) when it did any, `KillingBlow`
  (4) when it left the target at 0 health, and `Critical` (8). The builder also sets 0x200 from a
  bit of an argument it gets; which bit of the descriptors that is is not known, so it is not sent.
  A dodge, resist or immunity sends that flag alone.
- **A heal** goes out as the native heal sends it (0x9e5e80 -> 0x9e5800): nothing when the amount is
  0, else `deltaHealth` = -amount with the `Heal` flag (2), `Critical` on a critical, the healer as
  the source and `integerHpChange` = int(HP before) - int(HP after), also below 0. A heal that
  brings the dead back also sends `Resurrected` (0x100, "Resurrected!"), as 0x9e5870 does after a
  heal of a target that was at 0 health. Sent above 0, a Reparatron's revive showed "-10".

## Where the numbers come from

- **The client's stat tooltip** (`modifier_binarysentinel_passive`) shows dodge and resist percent
  with the step 2 formula. Ghostform turns a dodge percent into rating the other way around.
- **MagicNumbers.MagicNumbers.xml** holds the caps and the critical bonus.
- **The client** has `Dodge`, `Resist`, `Immune` and `Critical` combat flags.
- **Scripts** set the reductions as fractions: 0.15, 0.25 and 0.5, and 1 for a full physical shield.

## The attacker's side (from the client's tooltip)

The client works out the damage its ability tooltips show in `0x9e5b10`, called from the token
translator `0x43a9d0` once for the minimum token (t = 0, rounded to nearest) and once for the
maximum (t = 1, rounded up). That is the best record of the lost server's formula, so the server
uses the same steps (`AttackerDamage`):

1. **Weapon floor.** A basic attack that is not over time takes at least the weapon's minimum or
   maximum damage (character asset `+0xe8`, `+0xec`).
2. **Primary stat.** × (1 + (primary − `PrimaryAttributeIgnoreAmount`) × the ability's damage
   coefficient) (`0x9e4e60`). The ignored amount is MagicNumbers `+0x34`, the file's only integer, 8.
3. **Bonuses.** × the multiplier from `0x9e4f40`. It starts at 1, or for a basic attack at
   1 + (`PhysicalDefense` + `EnergyDefense`) × `DefenseBoostBasicDamage`. Then it adds `DamageBuff`,
   the damage type's `…TypeDamage` (not for Generic), `ProjectileDamageIncrease` (`IsProjectile`),
   `EnergyDamageBuff` (energy source), `AoEDamage` (`IsAoE`), and `DoTDamageDoneIncrease` (`IsDoT`)
   or else `DirectAttackDamagePercent`. For `IsPhysicalDamage` it adds `PhysicalDamageDoneIncrease`,
   plus `PhysicalDamageDoneByAbilityIncrease` when the hit is not basic. Energy works the same way.
4. **Direct attack.** + `DirectAttackDamage`, except for `IsDoT` and `IsHoT` (`0x9e4ef0`).
5. **AutoCrit.** × (`CriticalDamageIncrease` + `CriticalDamageBonus`, MagicNumbers `+0x30`). The
   tooltip only shows the AutoCrit case; the random critical roll is step 4 above.
6. Never below 0.

`0x9c0530` scales the tooltip down for a hero below the level (game modes 2 and 3 only, with ×0.25
in mode 3). It is left out, because the modes are not identified.

Bit 2 of the descriptors is `IsBasic`. Darkspin reads it as Resonance, and replaces step 3's
defense start value, so its numbers differ there and in the ignored amount (it uses −1).

## Approximate

These are judgement calls. The client cannot settle them: it never reads the rating `Decrease`
values or the leech values from MagicNumbers, so the damage roll was server code that did not ship.
The attacker's side follows the tooltip, as above, which may differ from what the server rolled.

- The reductions multiply. They might add up instead, or have a cap.
- Damage over time is never dodged or resisted.
- `CriticalDamageIncrease` is added to the bonus, not multiplied.
- The attacker's side is applied to the range before the roll, so the minimum and maximum are each
  scaled as the tooltip scales its two tokens.
- A critical hit from a creature uses whole percents.
- `Deflect` is never sent.

## Hero stats

The client works out a hero's stats as class base + primary stat × the MagicNumbers per-point value
(`Darkspore.exe` 0x9e2580). The server does the same (`StatShares`):

| Attribute | Adds |
|---|---|
| MaxHealth | Strength × HealthPerPointofStrength (5) |
| MaxMana | Mind × ManaPerPointofMind (1) |
| PhysicalDefense | Dexterity × PhysicalDefensePerPointofDexterity (6) |
| EnergyDefense | Mind × EnergyDefensePerPointofMind (6) |
| CriticalRating | Dexterity × CritRatingPerPointofDexterity (4) |

The class base comes from the hero's ClassAttributes file. A change to Strength, Dexterity or Mind,
such as a buff, works the shares out again, as the client does each time it reads a stat.
The weapon's damage range comes from the hero's playerclass file.

Not done yet:
- Part stats. Parts carry them in their prefix and suffix, but the server cannot equip parts yet,
  and every stored part has none.
- The client then caps a stat at the class file's `max` value times a scale (0x9e2020) and at a
  per-attribute table (0x1165128). Most classes set no `max`, so this is left out for now.
- Mobs get their class values, then the level's scaling (see "Enemy scaling" below). The client's
  rule does not check for heroes.
- Darkspin uses (Strength − 10) × 5 for health. The client code reads Strength × 5, which is what
  the server uses.

## Enemy scaling

An enemy's health, heals and hits follow the level (`NpcScaling`, from the game's DifficultyTuning
file, which also has the star values 1.2 and 1.05). The config key `ENEMY_SCALING` turns it off; it
is on by default.

The inputs:
- d is the chain's level index: 1 is 1-1, 5 is 2-1. The client gets the same value in
  GamePrepareForStart and GameStart and keeps it at game+8, capped at 72 (0x9bd4f0). A d past the
  end of a table takes its last row.
- star is the chain's star level (game+0xc, 0x9bccf0). Phylum always sends 0.
- n is the player count. Phylum is solo, so n is 1.

**Health** (0x9e2d20, the simulator's attribute rule for an NPC when it runs as the server):

  max health = class health x (1 + PlayerHealth[n] x playerCountHealthScale)
               x HealthPercentIncrease[d] x StarModeHealthMult ^ star

- HealthPercentIncrease multiplies; it is not a percent that is added. It is 0.6 at 1-1, so a 1-1
  Hybrid has 13.2 (class 22) and a Reparatron 10.8 (class 18). It passes 1 at 1-4 (1.03); 2-1 is
  x1.28, 3-1 x1.9.
- PlayerHealth is 0, 1, 2, 3 for 1 to 4 players (prop 0xe9eb96d1 in the client's ServerData.package,
  0x9ce960). playerCountHealthScale comes from the NPC's NonPlayerClass file (1 for most).
- It is set when the NPC is made (`Object::Initialize`) and goes to the client in the attribute
  block. Modifiers and elite affixes come on top. `TEST_MOB_HEALTH` replaces it, unscaled.
- The shipped client does not work it out itself. It makes its simulator in client mode
  (0x9c2320 -> 0x9c21d0 with 1, kept at simulator+0x1b and read by 0x9bcf80). In that mode an
  attribute read (0x9e3490) returns the attribute block as the server sent it (0x5399d0 ->
  0xa1dc80), and a new object shows placeholder health and mana of 100 until then (0x9d8e60). So
  the health bar shows the server's MaxHealth.
- There is no captain, elite or rank term. A summon that mirrors its source (0x9e2b40) takes the
  source's shares instead.
- Scripts get HealthPercentIncrease[d] x StarModeHealthMult ^ star as
  `nAttribute.GetHealthMultiplierForDifficulty` (0xa044d0 -> 0x9e2430). The CitadelBasicShield
  passive sizes its shields by it. objective_HugeDamage sets its damage threshold to 35 x it
  (21 at 1-1); only the Daily level objectives list HugeDamage.

**Whose hit or heal it is.** A snapshot keeps a source player index (+0x10), filled as it is
taken (0x9e3140, the client's `nAttribute.CreateAttributeSnapshot_FromObject`, 0xa043a0):
- a player-controlled object (0x9e4970, obj+0x5c) gets its own index (obj+0x55);
- else an NPC whose NonPlayerClass is a pet class (`playerPet`, read at +0x78 by 0x9e4ac0) gets
  its owner's index (owner id at obj+0x50);
- else 0xFF.

So a hero's pet (BeastSentinelPet, PlasmaSentinelPet, SentryDrone, TurretTrap, HelperMelee,
RangedElementalPet, SpritePet) counts as its hero. An owned creature whose class is not a pet class
counts as an enemy. The index stays on the snapshot when its owner is gone. Phylum keeps it on
`Attributes` (`GetSourcePlayerIndex`, set by `GetAttributeSnapshot`); the rule is
`NpcScaling::SourcePlayerIndex`.

**Heals** (0x9e5d10). A heal whose snapshot's source index is 0xFF, or with no healer's snapshot,
is multiplied after the healer's bonuses and before the critical roll by PlayerHeal[n] (1, 1.4,
1.8, 2.2; prop 0xdd13d570, 0x9ce9b0) and by DamagePercentIncrease[d] x StarModeDamageMult ^ star
(0x9e5a20). This only happens when the heal's scale flag is set (`Object::Heal`'s
allowMultipliers). The client's binding (0xa026bc) sets that flag when a script passes fewer than 6
arguments; Phylum's `nGameObject.HealDamage` leaves it off then. That difference is older than this
rule and not fixed here.

**Hits** (`ScaleForAttacker`). An enemy's hit range is multiplied, after the attacker's own side, by

  DamagePercentIncrease[d] x StarModeDamageMult ^ star

DamagePercentIncrease is 1.0 at 1-1, so 1-1 hits stay as the scripts give them (Hybrid melee 2-6,
ranged 7-14, Reparatron arc weld 4-7). At 2-1 they are x1.39. A hit from a hero or a hero's pet
is not scaled.

INFERRED:
- The hit rule. The client has no damage code, and 0x9e5a20 is the only client code that reads
  DamagePercentIncrease, for NPC heals. The scripts' `IgnoreDifficulty` (0x8000) and
  `IgnorePlayerCount` (0x4000) descriptors show the server scaled hits. The thorns scripts set
  `IgnoreDifficulty` on the damage they send back.
- `IgnoreDifficulty` turns the hit rule off. There is no player count term on hits: its table is not
  known, and solo it would be 1.
- Whose hit it is: its snapshot's source index, else its attacker's by the same rule. This is the
  heal's rule (0x9e5d10, 0x9e5a20 read the snapshot's +0x10). A hit with no snapshot and no
  attacker is not scaled; the heal rule would scale a heal with no snapshot.
- A heal's primary stat term (0x9e53d0) also reads the snapshot's +0x10 in the client, so a pet's
  heal gets it there. Phylum still gives that term only to a snapshot whose owner is a hero. Which
  primary stat a pet's snapshot holds (+0x11) is not traced.
- Level index 0 (the tutorial, and the script check's game) scales nothing. For heals and hits this
  is the client's rule (0x9e5a20 gives 1 for d = 0); for health the client's unsigned index would
  take the last row (x851), which cannot have been meant.

