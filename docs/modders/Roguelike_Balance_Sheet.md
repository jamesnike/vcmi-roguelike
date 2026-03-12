# Roguelike Opening Reward — Balance Sheet

All values are from `lib/campaign/CampaignState.cpp` (the anonymous namespace at the top of the file).  
Edit the static arrays / tables there to rebalance.

---

## 0. Campaign Overview

| Parameter | Value |
|---|---|
| Lives per run | **5** (tracked in `CampaignState::roguelikeLives`; losing in-game or clicking Abandon costs 1 life) |
| Tavern hero hire cost | **1 500 gold** (`NumericConstants::HERO_GOLD_COST`) |
| Battle surrender cost | **1/4** of normal H3 price (`battleGetSurrenderCost` divides by 4 after discount) |
| AI count per stage | **3 – 5** (determined from `stageSeed`; hard cap = `min(5, map limit)`) |
| AI alliances | **None** — all AIs always fight independently (free-for-all) |
| Opening reward popups | **5** normally; Pawn (30 % → **7**, else 50 % → **6**); Knight (60 % → **6**); +2 if EXTRA_REWARD_GROUPS bonus active |
| Options per popup | Always **5** (player picks 1 out of 5) |

---

## 1. Rarity Drop Rates (%)

Each popup independently rolls one rarity based on the **previous stage's difficulty**.  
Stage 0 uses **King / Impossible (difficulty 4)** as a fixed baseline to give the player strong early rewards as a kickstart.  
Boss stages use **Queen / Expert (difficulty 3)** regardless of previous stage.

The roguelike start screen uses chess-piece names that map to the standard difficulty index:

| Roguelike Name | Index | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|---|
| Pawn   (Easy)       | 0 | 40 | 30 | 18 |  8 |  3 |  1 |
| Knight (Normal)     | 1 | 25 | 28 | 25 | 14 |  6 |  2 |
| Rook   (Hard)       | 2 | 10 | 20 | 28 | 25 | 12 |  5 |
| Queen  (Expert)     | 3 |  2 | 10 | 20 | 30 | 25 | 13 |
| King   (Impossible) | 4 |  0 |  3 | 12 | 25 | 35 | 25 |

*Source: `rarityWeightsByDifficulty`. Rows sum to 100.*

**Normal popup count**: 5 per stage. Extra popups are a comeback mechanic for low-difficulty previous stages: Pawn (Easy) has 30% chance for +2 extra (total 7) and 50% chance for +1 extra (total 6); Knight (Normal) has 60% chance for +1 extra (total 6). Higher difficulties (Rook/Queen/King) do not grant extra popups.

---

## 2. Bonus Categories & Appearance Probability

There are **36 categories** (IDs 0–35). Each stage has **5 popups** normally (extra popups possible at Pawn/Knight difficulty as a comeback mechanic), each showing exactly **5 options from distinct categories**.

### How the selection works

For each popup group, every category independently rolls its **inclusion probability** (column below). Only categories that pass AND have not been used in a previous group enter the shuffle pool. The pool is **Fisher-Yates shuffled**, then consumed left-to-right:

- The first 5 categories that return a valid bonus fill the group.
- `globallyUsedCats` tracks categories successfully placed in ANY group to maximise cross-popup variety.

Categories that cannot produce a bonus for the current context (see "Condition" column) return `nullopt` and are **skipped**. If the main pass yields fewer than 5 options, a **fallback pass** tries all categories not yet in THIS group (ignoring cross-group uniqueness). In the fallback, categories with inclusion probability < 50% still go through their probability roll to prevent low-rate categories from flooding every group. Unconditional categories (GOLD, WOOD_ORE, RARE_RES) can always fill remaining slots. Every popup always shows exactly 5 options.

### Category table

| ID | Category | Inclusion % | Condition for `nullopt` |
|---|---|---|---|
|  0 | Gold              | **65** | Always valid |
|  1 | Wood OR Ore       | **55** | Always valid (one resource chosen at random 50/50) |
|  2 | Rare Resource     | **55** | Always valid (one of Mercury/Sulfur/Crystal/Gems) |
|  3 | Primary Skill     | **30** | Returns nullopt at Junk/Common/Uncommon (value = 0 for those tiers) |
|  4 | Secondary Skill   | **30** | Returns nullopt at Junk/Common |
|  5 | Spell             | **75** | Returns nullopt if hero has **no spellbook** |
|  6 | Creature          | **65** | Always valid (falls back to full pool if exact tier exhausted); 30% suppression at Epic, 45% at Legendary |
|  7 | Artifact          | **60** (overridden per-rarity: J=50 C=45 U=30 R=20 E=10 L=5) | Returns nullopt at Junk; Common offers Treasure tier only; nullopt if filtered class pool is empty |
|  8 | Building          | **15** | Returns nullopt at Junk/Common; per-rarity suppression inside buildBonus (Uncommon=6% Rare=8% Epic=10% Legendary=12%); nullopt if faction unknown or no eligible building |
|  9 | Creature Upgrade  | **10** | Returns nullopt if no army creature has an unused upgrade; returns nullopt at Legendary |
| 10 | Spellbook         | **75** | Returns nullopt if hero already has a spellbook, or rarity > Common |
| 11 | Hero Experience   | **50** | Always valid |
| 12 | Extra Hero        | **10** | Returns nullopt if rarity < Legendary, or if already chosen once in this campaign run |
| 13 | Movement Points   | **15** | Always valid (amount scales with rarity) |
| 14 | Morale +1         | **6** | Returns nullopt if rarity < Rare, or if already chosen twice in this campaign run |
| 15 | Luck +1           | **6** | Returns nullopt if rarity < Rare, or if already chosen twice in this campaign run |
| 16 | Creature Growth   | **25** | Always valid |
| 17 | Gold Income %     | **5** | Always valid; gated at 5% in both main and fallback passes |
| 18 | Wood & Ore Inc. % | **6** | Always valid; gated at 6% in both main and fallback passes (covers wood, ore AND rare resources) |
| 19 | ~~Rare Res Inc.~~  | **0** | DEPRECATED — merged into Wood & Ore Inc. (ID 18); kept at 0 for index compat |
| 20 | Town Creatures    | **15** | Always valid (adds units directly to starting town recruitment pool) |
| 21 | Extra Hero EXP         | **10** | Legendary only; requires Extra Hero (ID 12); once per campaign |
| 22 | Extra Hero Build       | **10** | Legendary only; requires Extra Hero (ID 12); once per campaign |
| 23 | Extra Hero Fixed Choice| **10** | Epic/Legendary; requires Extra Hero (ID 12); once per campaign |
| 24 | Extra Hero Primary Sk  | **10** | Legendary only; requires Extra Hero (ID 12); once per campaign |
| 25 | Extra Hero Secondary Sk| **10** | Legendary only; requires Extra Hero (ID 12); once per campaign |
| 26 | Extra Hero Spell       | **10** | Legendary only; requires Extra Hero (ID 12); once per campaign |
| 27 | Reveal AI Range        | **10** | Returns nullopt if rarity < Rare, or if already chosen once in this campaign run |
| 28 | Reveal AI Stats        | **10** | Returns nullopt if rarity < Rare, or if already chosen once in this campaign run |
| 29 | Movement Cap           | **5**  | Legendary only; raises carry-over cap 4000→5000; once per campaign |
| 30 | Extra Hero Movement    | **10** | Legendary only; requires Extra Hero (ID 12); once per campaign; inherits main hero's movement bonuses |
| 31 | Creature Def Buff      | **8**  | Returns nullopt at Junk; +defense OR +HP for all your tier-T creatures (50/50) |
| 32 | Creature Atk Buff      | **8**  | Returns nullopt at Junk; +attack OR +damage for all your tier-T creatures (50/50) |
| 33 | Extra Hero Extra Build  | **10** | Epic/Legendary; requires Extra Hero Build (ID 22); once per campaign; extra hero grants +1 building/day in starting town (stacks with main hero) |
| 34 | Extra Hero Recruit Disc.| **10** | Epic/Legendary; requires Extra Hero Build (ID 22); once per campaign; extra hero grants 10% recruit cost reduction in starting town (stacks with main hero) |
| 35 | Extra Reward Groups    | **10** | Junk/Common; stage after next gets +2 extra opening reward groups; consumed after use |

*Source: `CATEGORY_INCLUDE_PROB` array.*

### Spellbook ↔ Spell swap

- **Before Spellbook**: category 10 (Spellbook) can appear at Junk/Common; category 5 (Spell) always returns nullopt.
- **After Spellbook obtained**: category 10 always returns nullopt; category 5 fills its place.

---

## 3. Gold Values (Category: GOLD)

Base amount by rarity ± 50 (random), then `+30 × stage` added.

| Rarity | Base | At Stage 0 | At Stage 10 | At Stage 19 |
|---|---|---|---|---|
| Junk       |   300 | 250 – 350  | 550 – 650   | 820 – 920   |
| Common     |   400 | 350 – 450  | 650 – 750   | 920 – 1020  |
| Uncommon   |   600 | 550 – 650  | 850 – 950   | 1120 – 1220 |
| Rare       |   800 | 750 – 850  | 1050 – 1150 | 1320 – 1420 |
| Epic       |  1200 | 1150–1250  | 1450–1550   | 1720 – 1820 |
| Legendary  |  1800 | 1750–1850  | 2050–2150   | 2320 – 2420 |

*Formula: `base + rng(−1,+1)×50 + stage×30`. Source: `GOLD_BY_RARITY`.*

---

## 4. Wood OR Ore Values (Category: WOOD_ORE)

**One** resource (either Wood or Ore, 50/50) is granted per popup — **not both**.

Base amount by rarity, then `+⌊Stage/5⌋` added (same proportional growth as Gold).

| Rarity | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|
| Base (min–max) | 3–6 | 5–8 | 7–10 | 9–13 | 11–15 | 13–17 |
| At Stage 0 | 3–6 | 5–8 | 7–10 | 9–13 | 11–15 | 13–17 |
| At Stage 10 (+2) | 5–8 | 7–10 | 9–12 | 11–15 | 13–17 | 15–19 |
| At Stage 20 (+4) | 7–10 | 9–12 | 11–14 | 13–17 | 15–19 | 17–21 |

*Source: `WOODORE_BY_RARITY`. Stage bonus: `+⌊Stage/5⌋` applied after the roll.*


---

## 5. Rare Resource Values (Category: RARE_RES)

One of {Mercury, Sulfur, Crystal, Gems} is granted (chosen at random).

| Rarity | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|
| Amount (min–max) | 2–4 | 4–6 | 6–8 | 8–9 | 9–11 | 11–13 |

*Source: `RARERES_BY_RARITY`.*

---

## 6. Primary Skill Values (Category: PRIMARY_SKILL)

+N to **one** primary stat (Attack / Defense / Spell Power / Knowledge), chosen uniformly at random.  
Returns nullopt at Junk, Common, and Uncommon (value = 0). No stage scaling.

| Rarity | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|
| Bonus | — | — | +1 | +1 | +2 | +3 |

*Source: `PRIM_BY_RARITY`. Fixed values, no stage scaling.*


---

## 7. Secondary Skill (Category: SECONDARY_SKILL)

Skill drawn with 3× weight for hero-class favored skills (class `secSkillProbability ≥ 70`).

| Rarity | Result |
|---|---|
| Junk          | New skill at **Basic (1)** |
| Common        | New skill at **Basic (1)** |
| Uncommon      | New skill at **Basic (1)** |
| Rare          | **50/50**: LevelUp Existing (Basic→Advanced) OR New skill at **Basic (1)** |
| Epic          | **50/50**: LevelUp Existing (Basic→Advanced) OR New skill at **Basic (1)** |
| Legendary     | **50/50**: LevelUp Existing (Basic→Advanced) OR New skill at **Basic (1)** |

**"LevelUp Existing"**: promotes one of the hero's current Basic skills to Advanced, or current Advanced to Expert — whichever upgrade tier is available. Favored skills get 3× weight. Falls back to "New Basic" if no upgradeable skill exists. If the hero is at the **12-skill cap**, the LevelUp path is forced (no new skill slot available); returns nullopt if no upgradeable skill exists at that point.

---

## 8. Creature Counts (Category: CREATURE)

Adds creatures directly to the **hero’s army**. Primarily draws from **other factions** (not the player’s own race) — “mercenary” flavour. A creature of exactly the target tier is selected; creatures already in the hero’s army get 3× weight (to reinforce existing stacks). Exception: faction creatures already in the hero’s army ARE eligible (to allow reinforcing native troops).

Each rarity has **1–3** options; one is chosen at random. Tier selection is biased (70%) toward tiers where the player already has non-faction army creatures. At Epic rarity there is a 30% suppression chance (nullopt), and at Legendary a 45% suppression chance.

Base amount by rarity option, then `+⌊Stage/8⌋` added.

| Rarity | Option A | Option B | Option C |
|---|---|---|---|
| Junk       | 8–12, Tier 1   | 3–5, Tier 2   | — |
| Common     | 13–20, Tier 1  | 4–7, Tier 2   | 2–4, Tier 3 |
| Uncommon   | 10–15, Tier 2  | 4–7, Tier 3   | 2–4, Tier 4 |
| Rare       | 8–12, Tier 3   | 4–6, Tier 4   | 2–4, Tier 5 |
| Epic       | 6–10, Tier 4   | 4–6, Tier 5   | 2–3, Tier 6 |
| Legendary  | 5–8, Tier 5    | 3–5, Tier 6   | 1, Tier 7 |

Stage bonus `+⌊Stage/8⌋` added to the rolled amount (e.g. Stage 16 = +2, Stage 24 = +3).

*Source: `CREATURE_OPTS`. Tier is 1-indexed (Tier 1 = cheapest, Tier 7 = most expensive).*


---

## 9. Artifact (Category: ARTIFACT)

Artifacts are classified by **price-based tiers** (independent of original `EArtifactClass`). Returns nullopt at Junk. War machines, Spell Scroll, Spellbook, Grail, and already-owned artifacts are always excluded.

**Relics** (`aClass == ART_RELIC`) and **combined (non-fused) artifacts** are **never offered directly**. Players must collect the individual constituents and assemble the relic themselves.

**Constituent injection:** When the player already owns at least one part of a combined artifact, each popup group has a **5% chance** to inject one sibling constituent as an extra option. This injected slot **consumes the ARTIFACT category slot** for that group, so the total artifact appearance rate stays unchanged — no second regular artifact will appear alongside it. Within the ARTIFACT category itself, remaining constituents also receive a **10× weight boost** (bypassing tier/rarity gating). Together this means ~1–2 popups per stage will offer a constituent, letting players steadily assemble combined artifacts without flooding every choice.

| Rarity | Allowed Artifact Tiers (weight) |
|---|---|
| Junk          | *(not offered)* |
| Common        | Treasure (1×) |
| Uncommon      | Treasure (6×), Minor (1×) |
| Rare          | Treasure (5×), Minor (2×) |
| Epic          | Treasure (2×), Minor (4×), Major (2×) |
| Legendary     | Minor (3×), Major (4×) |

| Tier | Price Range | Examples |
|---|---|---|
| Treasure | < 3 000 | Centaur's Axe, Shield of the Dwarven Lords |
| Minor    | 3 000 – 7 999 | Necklace of Swiftness, Ring of Conjuring |
| Major    | 8 000 – 14 999 | Sword of Hellfire, Staff of Wizardry |

---

## 10. Spell (Category: SPELL)

Only offered once the hero owns a spellbook. Drawn uniformly from the level-filtered pool, excluding spells already granted by persistent bonuses. Falls back to the full pool if no spell matches the level range.

| Rarity | Spell Level Range |
|---|---|
| Junk       | 1 |
| Common     | 1–2 |
| Uncommon   | 1–3 |
| Rare       | 2–4 |
| Epic       | 3–5 |
| Legendary  | 4–5 |

There is also a flat chance to bundle a **second spell** in the same card: 50% at Junk–Rare, 30% at Epic/Legendary.

*Source: `SPELL_MIN_LEVEL` / `SPELL_MAX_LEVEL` / `DUAL_SPELL_CHANCE` arrays in `buildBonus`.*

---

## 11. Building (Category: BUILDING)

Only available after the faction draft is locked. Returns nullopt at Junk and Common.  
Buildings must pass prerequisite checks at runtime (see Section 19 for details).

Baseline "already built" = Village Hall + Tavern + Fort + Dwelling Lvl 1 + Dwelling Lvl 2.

| Rarity | New Buildings Unlocked at This Rarity |
|---|---|
| Junk / Common | *(not offered)* |
| Uncommon | Marketplace, Blacksmith, Resource Silo, Mages Guild 1, Town Hall, Mages Guild 2, Dwelling Lvl 3, Dwelling Lvl 4, Dwelling Lvl 1 Upgrade, Dwelling Lvl 2 Upgrade, Special 1, Special 2 |
| Rare     | Citadel, City Hall, Mages Guild 3, Mages Guild 4, Dwelling Lvl 5, Dwelling Lvl 3 Upgrade, Special 3 |
| Epic     | Castle, Mages Guild 5, Dwelling Lvl 6, Dwelling Lvl 4 Upgrade, Dwelling Lvl 5 Upgrade, Special 4 |
| Legendary | Capitol, Dwelling Lvl 7, Dwelling Lvl 6 Upgrade, Dwelling Lvl 7 Upgrade |

*Higher rarity rolls include all lower-tier buildings (cumulative pool), filtered by prerequisites.*

---

## 12. Creature Upgrade (Category: CREATURE_UPGRADE)

Upgrades one existing stack to its upgraded form (e.g. Archers → Marksmen). Returns nullopt if no army creature has an unused upgrade available, or if rarity is Legendary.  
Available at Junk through Epic. Each source creature type can only be upgraded once across the entire campaign run.

---

## 13. Spellbook (Category: SPELLBOOK)

Grants a Spellbook artifact. Only offered when the hero lacks a spellbook **and** rarity ≤ Common.  
Once the hero has a spellbook (from native equipment, persistent bonus, or this category), SPELLBOOK always returns nullopt and SPELL (ID 5) becomes available.

---

## 14. Hero Experience (Category: HERO_EXPERIENCE)

Grants raw experience at game start; normal level-up dialog fires so the player picks secondary skills.

Base amount by rarity, then `+Stage × 15` added.

| Rarity | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|
| Base (min–max) | 150–250 | 250–350 | 300–400 | 400–500 | 500–600 | 600–700 |
| At Stage 0   | 150–250 | 250–350 | 300–400 | 400–500 | 500–600 | 600–700 |
| At Stage 10  | 300–400 | 400–500 | 450–550 | 550–650 | 650–750 | 750–850 |
| At Stage 20  | 450–550 | 550–650 | 600–700 | 700–800 | 800–900 | 900–1000 |

*Source: `EXP_BY_RARITY`. Stage bonus: `+Stage × 15` applied after the roll. Accumulates across stages.*


---

## 15. Extra Hero (Category: EXTRA_HERO)

Spawns a random faction hero at each stage start (persists as a permanent campaign bonus).  
**Legendary only**. Can only be chosen **once per campaign run** — returns nullopt if already in persistent bonuses.

---

## 16. Movement Points (Category: MOVEMENT_POINTS)

Grants a permanent bonus to the hero's **land movement**. Stacks additively across stages.

| Rarity | Junk | Common | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|---|
| Bonus points | 50 | 75 | 100 | 125 | 150 | 175 |

*Source: `MOVE_BY_RARITY`. Applied as a permanent `BonusType::MOVEMENT` bonus.*

---

## 17. Creature Growth (Category: CREATURE_GROWTH)

Grants a permanent **+N creatures/week** bonus to all player-owned dwellings of the chosen tier.  
The bonus stacks additively across stages and applies immediately at the start of each new stage.  
Only effective when the player owns a dwelling of the target tier (via BUILDING bonus or map preset).

| Rarity | Option A | Option B | Option C |
|---|---|---|---|
| Junk       | **+8/wk, Tier 1** | **+4/wk, Tier 2** | — |
| Common     | **+14/wk, Tier 1** | **+8/wk, Tier 2** | **+4/wk, Tier 3** |
| Uncommon   | **+12/wk, Tier 2** | **+8/wk, Tier 3** | **+4/wk, Tier 4** |
| Rare       | **+10/wk, Tier 3** | **+6/wk, Tier 4** | **+4/wk, Tier 5** |
| Epic       | **+9/wk, Tier 4** | **+6/wk, Tier 5** | **+3/wk, Tier 6** |
| Legendary  | **+8/wk, Tier 5** | **+5/wk, Tier 6** | **+2/wk, Tier 7** |

One option is chosen uniformly at random. Multiple picks at the same tier accumulate.

*Source: `GROWTH_OPTS` array. Applied via `BonusType::CREATURE_GROWTH` (subtype = `creatureLevel(tier)`) on the player's town at game start.*

---

## 18. Morale +1 (Category: MORALE)

Grants **+1 permanent morale** to the hero.  
**Rare, Epic or Legendary**. Can only be chosen **at most twice per campaign run**.

---

## 19. Luck +1 (Category: LUCK)

Grants **+1 permanent luck** to the hero.  
**Rare, Epic or Legendary**. Can only be chosen **at most twice per campaign run**.

---

## 20. Affinity & Weighting Rules

| Category | Affinity / Weight Rule |
|---|---|
| Creature | 3× for creatures already in the hero's army; 1× for others; faction creatures eligible only if already in army |
| Secondary Skill | 3× for hero-class favored skills (`secSkillProbability ≥ 70`); 1× others |
| Primary Skill | Uniform random (one of Attack/Defense/Spell Power/Knowledge) |
| Spell | Level-filtered by rarity (see §10); uniform within eligible level range; already-known spells excluded |
| Artifact | Weighted by price-based tier (see §9); already-owned artifacts excluded |
| Building | Faction-specific by definition; filtered by prerequisite graph |
| Creature Upgrade | Inversely weighted by tier (Tier 1–2: 8×, Tier 3–4: 4×, Tier 5–6: 2×, Tier 7+: 1×); each source type upgrades at most once |
| Hero Experience | Uniform |
| Extra Hero | Single-use (nullopt after first selection) |
| Morale / Luck | Up to 2 selections each (nullopt after second) |

---

## 21. Daily Resource Income Bonuses (Categories 17–18)

Percentage bonuses to the player's daily resource income. The **effective percentage is scaled by a weighted sum of starting-town buildings (×0.5) and owned mines** — mines have full weight while buildings are halved to reduce snowball from construction. Only the starting town counts; captured towns are excluded.

> **raw = 0.5 × buildings + mines**
>
> Example: Gold Income +3%, starting town has 12 buildings, 2 mines → raw = 8, effective multiplier applied via piecewise formula.

Bonuses from multiple stages accumulate additively (percentages are summed, then the piecewise multiplier is applied once).

### Mechanic: Bresenham Integer Distribution

Because resource amounts are integers, fractional per-day bonuses are distributed using the Bresenham formula:

```
extra_today = floor(day × daily_income × effective_pct / 100) − floor((day−1) × daily_income × effective_pct / 100)
```

This gives a stateless, mathematically exact daily allocation — no carry counter stored anywhere.

**Example** (3 000 gold/day, +3% bonus, 10 buildings + 4 mines → raw = 9, effective +27%):
- Daily extra = 3 000 × 27% = 810 gold/day

### Gold Income (INCOME_GOLD)

| Rarity | Base % | Effective % (10 bldgs, 0 mines) | Effective % (10 bldgs, 4 mines) |
|---|---|---|---|
| Junk       | +1.5% | +7.5%  | +13.5% |
| Common     | +2%   | +10%   | +18%   |
| Uncommon   | +2.5% | +12.5% | +22.5% |
| Rare       | +3%   | +15%   | +27%   |
| Epic       | +3.5% | +17.5% | +31.5% |
| Legendary  | +4%   | +20%   | +36%   |

### Wood, Ore & Rare Resource Income (INCOME_WOODORE)

Applied to **wood, ore, and all rare resources** (Mercury/Sulfur/Crystal/Gems) independently.

| Rarity | Base % | Effective % (10 bldgs, 0 mines) | Effective % (10 bldgs, 4 mines) |
|---|---|---|---|
| Junk       | +3%  | +15%  | +27%  |
| Common     | +4%  | +20%  | +36%  |
| Uncommon   | +5%  | +25%  | +45%  |
| Rare       | +6%  | +30%  | +54%  |
| Epic       | +8%  | +40%  | +72%  |
| Legendary  | +10% | +50%  | +90%  |

*Source: `INCOME_GOLD_PCT`, `INCOME_WOODORE_PCT` in `CampaignState.cpp`. (`INCOME_RARE_PCT` is deprecated — rare resources are now covered by `INCOME_WOODORE_PCT`.)*
*Building multiplier: `NewTurnProcessor::generatePlayerIncome()` uses `0.5 × startTown->getBuildings().size() + owned mines` from `campState->getRoguelikeStartingTownObjectID()`.*

---

## 21b. Monday Gold Reserve (Category: MONDAY_GOLD_RESERVE)

Every Monday (day 1, 8, 15, 22, ...), **after** all daily income has been applied, the player's current gold is increased by X%. The total number of times this bonus has triggered is capped by the number of towns the player currently owns.

- **Trigger**: Each Monday, if `timesUsed < ownedTownCount`.
- **Stacking**: Multiple instances merge additively (percentages summed into a single entry).
- **Counter**: `timesUsed` is per-stage (stored in `CGameState::roguelikeMondayGoldUsedCount`; resets when a new stage begins).
- **Drop rate**: 6% inclusion probability at every rarity tier.

| Rarity | Percentage |
|---|---|
| Junk       | +8%  |
| Common     | +10% |
| Uncommon   | +12% |
| Rare       | +14% |
| Epic       | +16% |
| Legendary  | +18% |

**Example** (accumulated 18% across picks, starting with 1 town):
- Day 1 (Monday): 1 town, used=0 → triggers (+18% of current gold), used=1
- Day 8 (Monday): 1 town, used=1 → skipped (1 >= 1)
- Day 15 (Monday): 3 towns, used=1 → triggers (+18%), used=2
- Day 22 (Monday): 3 towns, used=2 → triggers (+18%), used=3
- Day 29 (Monday): 3 towns, used=3 → skipped (3 >= 3)
- Day 36 (Monday): 4 towns, used=3 → triggers (+18%), used=4

**Design intent**: Rewards aggressive expansion — capturing more towns unlocks more Monday triggers, providing an economic snowball for rush-oriented play.

*Source: `MONDAY_GOLD_RESERVE_PCT` in `CampaignState.cpp`. Trigger logic in `NewTurnProcessor::onNewTurn()`.*

---

## 22. Town Starting Creatures (Category: TOWN_CREATURES)

Adds units directly to the **starting town's recruitment pool** at the beginning of each stage. This is distinct from the CREATURE bonus (which goes into the hero's army) — these are extra troops waiting in the town hall for immediate hire.

One option is chosen at random from the rarity's list. **Not persisted across stages** — each stage independently applies the bonus to the current map's starting town.

| Rarity | Option A | Option B | Option C | Option D |
|---|---|---|---|---|
| Junk       | 4–6, Tier 1   | 2–3, Tier 2  | — | — |
| Common     | 6–9, Tier 1   | 4–6, Tier 2  | 2–3, Tier 3 | — |
| Uncommon   | 8–12, Tier 1  | 5–9, Tier 2  | 4–6, Tier 3 | 2–3, Tier 4 |
| Rare       | 8–12, Tier 2  | 5–8, Tier 3  | 4–6, Tier 4 | 2–3, Tier 5 |
| Epic       | 7–11, Tier 3  | 6–9, Tier 4  | 3–5, Tier 5 | 1–3, Tier 6 |
| Legendary  | 4–7, Tier 5   | 2–4, Tier 6  | 1, Tier 7   | — |

Tier is 1-indexed (Tier 1 = cheapest, Tier 7 = most expensive).

*Source: `TOWN_CREATURE_OPTS`. Applied at stage init via `initTowns()` → `startTown->creatures[tierIdx].first += amount`.*

---

## 23. Creature Defensive Buff (Category: CREATURE_DEF_BUFF)

Grants a permanent **+defense** OR **+HP** buff (50/50 coin flip) to **all your Tier-T creatures** (any faction, not just own-faction).  
**Common or higher**. Stacks additively across stages.

| Rarity | Options (tier, +defense, +HP) |
|---|---|
| Junk       | *(not offered)* |
| Common     | (T1: +1 def / +1 HP), (T2: +1 def / +2 HP), (T3: +1 def / +4 HP) |
| Uncommon   | (T1: +2 def / +1 HP), (T2: +1 def / +3 HP), (T3: +2 def / +5 HP), (T4: +2 def / +6 HP) |
| Rare       | (T2: +2 def / +3 HP), (T3: +2 def / +5 HP), (T4: +3 def / +8 HP), (T5: +3 def / +12 HP) |
| Epic       | (T3: +2 def / +6 HP), (T4: +3 def / +8 HP), (T5: +4 def / +12 HP), (T6: +5 def / +16 HP) |
| Legendary  | (T4: +4 def / +9 HP), (T5: +5 def / +13 HP), (T6: +6 def / +18 HP), (T7: +8 def / +30 HP) |

One option is chosen at random, then a 50% coin flip zeroes out either defense or HP, so only one stat is granted per pick.

*Source: `CREATURE_DEF_BUFF_OPTS`.*

---

## 24. Creature Offensive Buff (Category: CREATURE_ATK_BUFF)

Grants a permanent **+attack** OR **+damage** buff (50/50 coin flip) to **all your Tier-T creatures** (any faction, not just own-faction).  
**Common or higher**. Stacks additively across stages.

| Rarity | Options (tier, +attack, +damage) |
|---|---|
| Junk       | *(not offered)* |
| Common     | (T1: +1 atk / +1 dmg), (T2: +1 atk / +2 dmg), (T3: +1 atk / +3 dmg) |
| Uncommon   | (T1: +2 atk / +1 dmg), (T2: +1 atk / +3 dmg), (T3: +2 atk / +4 dmg), (T4: +2 atk / +5 dmg) |
| Rare       | (T2: +2 atk / +3 dmg), (T3: +2 atk / +5 dmg), (T4: +3 atk / +6 dmg), (T5: +3 atk / +7 dmg) |
| Epic       | (T3: +2 atk / +6 dmg), (T4: +3 atk / +7 dmg), (T5: +4 atk / +8 dmg), (T6: +5 atk / +9 dmg) |
| Legendary  | (T4: +4 atk / +9 dmg), (T5: +5 atk / +10 dmg), (T6: +6 atk / +11 dmg), (T7: +8 atk / +15 dmg) |

One option is chosen at random, then a 50% coin flip zeroes out either attack or damage, so only one stat is granted per pick.

*Source: `CREATURE_ATK_BUFF_OPTS`.*

---

## 25. Persistent Bonus Deduplication Rules

When a bonus is added to `persistentBonuses` across stages, these merging rules apply:

| Bonus Type | Merge Behaviour |
|---|---|
| RESOURCE | Accumulated by resource type (amounts summed) |
| PRIMARY_SKILL | Accumulated by hero (all four stat amounts summed) |
| MONSTER | Accumulated by hero + creature type (amounts summed) |
| SECONDARY_SKILL | Highest mastery kept; no duplicate skill entries per hero |
| SPELL / ARTIFACT / BUILDING | Idempotent (duplicates silently discarded) |
| CREATURE_UPGRADE | Idempotent per source creature type |
| HERO_EXPERIENCE | Accumulated by hero (experience summed) |
| MOVEMENT_POINTS | Accumulated (all movement bonuses stack) |
| MORALE / LUCK | Up to 2 entries each (nullopt guard prevents a third selection) |
| EXTRA_HERO | Single-entry (nullopt guard prevents a second selection) |
| EXTRA_HERO_MOVEMENT | Single-entry; copies main hero's campaign movement bonuses to extra hero at stage init |
| CREATURE_GROWTH | Accumulated by tier (same-tier picks sum their amounts) |
| INCOME_GOLD / INCOME_WOODORE | Accumulated — percentages summed into a single entry per type (INCOME_RARE deprecated, merged into INCOME_WOODORE) |
| MONDAY_GOLD_RESERVE | Accumulated — percentages summed into a single entry |
| CREATURE_DEF_BUFF / CREATURE_ATK_BUFF | Accumulated by hero + tier (same-tier picks sum their stat values) |
| TOWN_CREATURES | Not persisted — applied directly to starting town recruitment pool at stage init; no cross-stage accumulation |
| EXTRA_REWARD_GROUPS | Accumulated (groups count summed); delayed by 1 stage (applies at stage after next); consumed after being applied |

---

## 26. Building Prerequisite Checks (Detail)

When a building is offered, all of the following must hold at the moment of the offer:

1. Building exists for the player's locked faction.
2. `BUILD_NORMAL` mode (not special/grail/auto-built).
3. Not already in `alreadyBuilt` (Village Hall + Tavern + Fort + Dwelling 1 + Dwelling 2 + all previously chosen buildings + their implicit prerequisites).
4. Upgrade prerequisite (`bld->upgrade`) must be in `alreadyBuilt`.
5. All entries in `bld->requirements` must be in `alreadyBuilt`.

When a building is **chosen**, `expandPrereqs()` immediately adds it and all implicitly auto-built prerequisites to `alreadyBuilt`, so subsequent popups in the same stage see the full dependency chain.

---

---

## Stage Rules (Random Modifiers)

From **Stage 6** onwards, each stage receives random modifiers (rules) that debuff **all players (human and AI alike)** or provide AI-only buffs.  
Rules are dealt from a shuffled deck of 56, so **no rule repeats** until the entire deck is exhausted.

| Stages | Rule Count |
|--------|-----------|
| 0–5    | 0         |
| 6–10   | 1         |
| 11–15  | 2         |
| 16–19  | 3         |
| 20 (Crucible boss) | 6 |
| 20 (other bosses)  | 3 |

Total picks across all stages: **5 + 10 + 12 + 6 = 33** (Crucible path) or **5 + 10 + 15 = 30** (other boss), from a pool of 56 — zero repeats guaranteed.

### Rule List (56 rules)

#### Magic Debuffs (10 rules)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 1 | `BAN_EARTH_AIR_MAGIC` | Earth and Air magic banned | Earth & Air school spells removed from `allowedSpells`, purged from hero spellbooks. Cannot be cast from any source (scrolls included). |
| 2 | `BAN_FIRE_WATER_MAGIC` | Fire and Water magic banned | Fire & Water school spells removed from `allowedSpells`, purged from hero spellbooks. Cannot be cast from any source (scrolls included). |
| 3 | `BAN_EARTH_WATER_MAGIC` | Earth and Water magic banned | Earth & Water school spells removed and purged. Cannot be cast from any source. |
| 4 | `BAN_EARTH_FIRE_MAGIC` | Earth and Fire magic banned | Earth & Fire school spells removed and purged. Cannot be cast from any source. |
| 5 | `BAN_WATER_AIR_MAGIC` | Water and Air magic banned | Water & Air school spells removed and purged. Cannot be cast from any source. |
| 6 | `BAN_FIRE_AIR_MAGIC` | Fire and Air magic banned | Fire & Air school spells removed and purged. Cannot be cast from any source. |
| 7 | `SPELL_COST_TRIPLE` | Mana pool reduced to 1/3 | `MANA_PER_KNOWLEDGE_PERCENTAGE -667` on all PlayerStates, reducing all hero mana pools to 1/3. |
| 8 | `SPELL_DAMAGE_QUARTERED` | Spell damage reduced to 1/4 | `SPELL_DAMAGE -75` (SpellSchool::ANY) on all PlayerStates. All heroes' spells deal 25% of normal damage. |
| 9 | `MAX_SPELL_LEVEL_2` | Max spell level: 2 | `MAX_LEARNABLE_SPELL_LEVEL` capped at 2 via `INDEPENDENT_MIN` on all PlayerStates. Level 3–5 spells cannot be learned or cast. |
| 10 | `MANA_REGEN_HALVED` | Mana regeneration halved | All mana gain at day start is halved for all heroes. Covers daily regeneration, Mysticism, and town mage guild full-restoration. Enforced in `NewTurnProcessor::updateHeroesManaPoints()`. |

#### Combat Debuffs (11 rules)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 11 | `MORALE_PENALTY` | Morale -2 | `MORALE -2` on all PlayerStates. Propagates to all heroes/stacks. |
| 12 | `LUCK_PENALTY` | Luck -2 | `LUCK -2` on all PlayerStates. Propagates to all heroes/stacks. |
| 13 | `NO_FLEE_NO_SURRENDER` | Cannot flee or surrender | `BATTLE_NO_FLEEING` on all PlayerStates. No player (human or AI) can flee or surrender in any battle. |
| 14 | `CREATURES_SPEED_MINUS_2` | Creature speed -2 | `STACKS_SPEED -2` on all PlayerStates. All creatures move 2 tiles slower. |
| 15 | `HERO_FATIGUE_TRIPLED` | Hero fatigue ×3 (60%) | Base fatigue is −20% per battle. When active, all heroes (human and AI) suffer −60% instead. Applied to all four primary skills (ATK/DEF/SP/KN). |
| 16 | `RANDOM_TIER_STATS_HALVED` | Tier N stats halved | A random creature tier (1–7, seeded per stage) has ATK/DEF/HP/Speed/Damage halved (`PERCENT_TO_ALL -50%` with `CreatureLevelLimiter`). Affects all players. |
| 17 | `NEUTRAL_CREATURE_TIER_UPGRADE` | Neutral creatures upgraded | All neutral monsters on the map are upgraded by one tier within their faction (e.g. 100 Pikemen → 100 Archers). Tier 7 and faction-less creatures are unaffected. |
| 18 | `NEUTRAL_CREATURES_EMPOWERED` | Neutrals ×3 power, +1 tier | All neutral monster stack counts tripled AND upgraded by one tier within their faction. Combines count boost with tier upgrade. Tier 7 and faction-less creatures only get count tripled. |
| 19 | `WALL_DAMAGE_ASYMMETRY` | Arrow tower damage halved | Arrow tower damage (side towers and keep) halved for all towns (human and AI). Applied in `getTowerDamageRange()` / `getKeepDamageRange()`. |
| 20 | `RANGED_DAMAGE_REDUCED` | Ranged damage -30% | `PERCENTAGE_DAMAGE_BOOST -30` (damageTypeRanged) on all PlayerStates. All ranged creature attacks deal 30% less damage. |
| 21 | `MELEE_SPEED_BONUS` | Non-ranged creature speed +2 | `STACKS_SPEED +2` with `NoneOfLimiter(SHOOTER)` on all PlayerStates. All non-ranged creatures gain +2 speed. |

#### Economy Debuffs (8 rules)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 22 | `GOLD_INCOME_HALVED` | All income halved | Bresenham-style integer halving in `NewTurnProcessor` for all players. E.g. 1 wood/day → 1 every other day. |
| 23 | `BUILDING_COST_DOUBLED` | Building gold cost doubled | `CGTownInstance::getBuildingCost()` multiplies gold cost ×2 for all towns (resources unchanged). |
| 24 | `RESOURCE_INCOME_HALVED` | Resource income halved (excl. gold) | Bresenham-style halving for non-gold resources for all players. Gold income is unaffected. |
| 25 | `CREATURE_GROWTH_HALVED` | Creature growth halved | `handicap.percentGrowth = 50` for all players in `initDifficulty()`. |
| 26 | `TOWN_CREATURE_COUNT_HALVED` | Town creatures halved | All creature recruitment counts in all towns halved (min 0) at stage start. |
| 27 | `MOST_BUFFED_TIER_GROWTH_HALVED` | Top-buffed tier growth halved | The creature tier with the most accumulated growth-rate bonuses has its weekly growth halved in `NewTurnProcessor` for all towns. |
| 28 | `STARTING_RESOURCE_ZEROED` | Starting resource zeroed | One random resource (Wood/Ore/Mercury/Sulfur/Crystal/Gems, seeded per stage) is set to 0 for all players at stage start, ignoring all starting bonuses. |
| 29 | `GOLD_ZERO_CITYHALL_NO_CAPITOL` | 0 gold, City Hall, no Capitol | All players start with 0 gold. City Hall (and prerequisites) is force-built in all owned towns. Capitol is added to `forbiddenBuildings`, permanently preventing construction. |

#### Hero Debuffs (11 rules)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 30 | `KNOWLEDGE_CAP_2` | Knowledge capped at 2 | `PRIMARY_SKILL(KNOWLEDGE)` capped at 2 via `INDEPENDENT_MIN` on all PlayerStates. Affects all heroes (human and AI) including newly recruited. |
| 31 | `SPELL_POWER_CAP_2` | Spell Power capped at 2 | `PRIMARY_SKILL(SPELL_POWER)` capped at 2 via `INDEPENDENT_MIN` on all PlayerStates. Affects all heroes (human and AI). |
| 32 | `ATTACK_CAP_3` | Attack capped at 3 | `PRIMARY_SKILL(ATTACK)` capped at 3 via `INDEPENDENT_MIN` on all PlayerStates. Affects all heroes (human and AI). |
| 33 | `DEFENSE_CAP_3` | Defense capped at 3 | `PRIMARY_SKILL(DEFENSE)` capped at 3 via `INDEPENDENT_MIN` on all PlayerStates. Affects all heroes (human and AI). |
| 34 | `XP_GAIN_HALVED` | XP gain halved | `HERO_EXPERIENCE_GAIN_PERCENT -50` on all PlayerStates. All heroes (human and AI) gain 50% XP. |
| 35 | `SIGHT_RADIUS_REDUCED` | Sight -3, lookout towers 1/3 | `SIGHT_RADIUS -3` on all PlayerStates. Additionally: Tower faction Lookout Tower bonus reduced from +15 to +5 (`SIGHT_RADIUS -10` on all Tower towns). Redwood Observatory and Pillar of Fire reveal radius reduced from 20 to 6 (1/3). |
| 36 | `MOVEMENT_REDUCED` | Movement -500/day | `MOVEMENT -500` (land) on all PlayerStates. All heroes have 500 fewer movement points per day. |
| 37 | `STARTING_ARMY_HALVED` | Starting army halved | All hero (human and AI) starting army creature counts halved (min 1) at stage start. |
| 38 | `MOVEMENT_CAP_2500` | Movement capped at 2500 | Movement capped at 2500 in `NewTurnProcessor`. All heroes cannot exceed 2500 land movement points per day regardless of bonuses. |
| 39 | `ATK_DEF_HALVED` | Attack & Defense halved | `PRIMARY_SKILL(ATTACK)` and `PRIMARY_SKILL(DEFENSE)` both receive `PERCENT_TO_ALL -50%` on all PlayerStates. Affects all heroes (human and AI) throughout the stage. |
| 40 | `POWER_KNOWLEDGE_HALVED` | Spell Power & Knowledge halved | `PRIMARY_SKILL(SPELL_POWER)` and `PRIMARY_SKILL(KNOWLEDGE)` both receive `PERCENT_TO_ALL -50%` on all PlayerStates. Affects all heroes (human and AI) throughout the stage. |

#### Artifact Debuff (1 rule)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 41 | `NULLIFY_ARTIFACTS` | Artifacts disabled | All equipped artifacts (except Spellbook) stripped from all heroes (human and AI) at stage start. Equipping blocked for the entire stage (server + client checks). |

#### AI Buffs (15 rules)

| # | Rule ID | Display Text | Effect |
|---|---------|-------------|--------|
| 42 | `AI_DOUBLE_ARMY` | AI army doubled | All AI hero stacks ×2 at stage start (one-time). |
| 43 | `AI_DOUBLE_EXPERIENCE` | AI experience doubled | AI **starting** hero XP ×2 at stage start (one-time). Tavern-recruited AI heroes are unaffected (start at level 1). |
| 44 | `AI_EXTRA_GROWTH` | AI creature growth +100% | `handicap.percentGrowth += 100` for AI players in `initDifficulty()`. |
| 45 | `AI_FULL_VISION` | AI has full map vision | AI fog of war fully revealed in `initRoguelikeStageVision()`. |
| 46 | `AI_INCOME_DOUBLED` | AI income doubled | `handicap.percentIncome *= 2` for AI players in `initDifficulty()`. |
| 47 | `AI_DOUBLE_RESOURCE` | AI resource income doubled | Non-gold resource income ×2 for AI in `NewTurnProcessor`. Wood, stone, and rare resources doubled. |
| 48 | `AI_MOVEMENT_INCREASED` | AI movement +500/day | `MOVEMENT +500` (land) on AI PlayerState. All AI heroes gain 500 extra movement per day. |
| 49 | `AI_SPELL_POWER_INCREASED` | AI Spell Power +10 | `PRIMARY_SKILL(SPELL_POWER) +10` on AI PlayerState. All AI heroes gain +10 Spell Power. |
| 50 | `AI_KNOWLEDGE_INCREASED` | AI Knowledge +12 | `PRIMARY_SKILL(KNOWLEDGE) +12` on AI PlayerState. All AI heroes gain +12 Knowledge. |
| 51 | `AI_ATTACK_INCREASED` | AI Attack +8 | `PRIMARY_SKILL(ATTACK) +8` on AI PlayerState. All AI heroes gain +8 Attack. |
| 52 | `AI_DEFENSE_INCREASED` | AI Defense +8 | `PRIMARY_SKILL(DEFENSE) +8` on AI PlayerState. All AI heroes gain +8 Defense. |
| 53 | `AI_EXTRA_ARTIFACT` | AI heroes get extra artifacts | Each AI hero receives N random artifacts at stage start, where N = their current equipped artifact count (excluding Spellbook and Catapult). |
| 54 | `AI_CREATURES_SPEED_PLUS_2` | AI creature speed +2 | `STACKS_SPEED +2` on AI PlayerState. All AI creatures gain +2 speed. |
| 55 | `AI_FULL_MANA_REGEN` | AI mana fully restored daily | AI heroes' mana restored to `manaLimit()` at the start of each day. Enforced in `NewTurnProcessor::updateHeroesManaPoints()`. |
| 56 | `AI_FATIGUE_REDUCED` | AI fatigue halved | AI hero fatigue reduced: hero battles −10% (from −15%), neutral battles −5% (from −10%). Enforced in `BattleResultProcessor`. |

### Rule Assignment Algorithm

Rules are assigned using a **deck-deal** approach to prevent repeats:

1. Use stage 0's seed to create a deterministic RNG.
2. Fisher-Yates shuffle the 54-rule pool.
3. Deal rules sequentially: stage 6 gets rule[0], stage 7 gets rule[1], etc.
4. Multi-rule stages consume multiple cards: stages 11–15 take 2 each, stages 16+ take 3 each (Crucible boss at stage 20 takes 6).
5. If the deck is exhausted, reshuffle and continue (unlikely with 30–33 picks from 56).
6. Rules are deterministic per campaign — retrying the same stage keeps the same rules.

### Implementation Files

| File | Role |
|------|------|
| `lib/campaign/CampaignState.h` | `RoguelikeStageRuleType` enum, `getStageRules()` declaration, helper method declarations |
| `lib/campaign/CampaignState.cpp` | `generateAllStageRules()`, `getStageRules()`, `getStageRuleDisplayText()`, `getMostBuffedGrowthTier()`, `getZeroedResourceType()`, `getNerfedCreatureTier()` |
| `lib/gameState/CGameStateCampaign.cpp` | `applyRoguelikeStageRules()` — applies spell bans, bonuses, artifact stripping, AI buffs, army/town creature halving, observatory sight reduction, neutral creature tier upgrade |
| `lib/gameState/CGameState.cpp` | `initDifficulty()` — economy handicaps; `initRoguelikeStageVision()` — AI full vision |
| `lib/mapObjects/CGTownInstance.cpp` | `getBuildingCost()` — building cost doubling |
| `server/processors/NewTurnProcessor.cpp` | Income halving (Bresenham distribution); AI resource doubling; most-buffed tier growth halving |
| `server/battles/BattleResultProcessor.cpp` | Hero fatigue tripling |
| `client/lobby/CBonusSelection.cpp` | UI display of stage rules |
| `server/CGameHandler.cpp` | Server-side artifact equip block |
| `client/windows/CWindowWithArtifacts.cpp` | Client-side artifact equip block |
| `lib/mapObjects/CGHeroInstance.cpp` | `canCastThisSpell()` — banned spell enforcement |

---

*To change any values: edit the static arrays at the top of `lib/campaign/CampaignState.cpp` (inside the anonymous namespace).  
Surrender cost: `lib/battle/CBattleInfoCallback.cpp` → `battleGetSurrenderCost()`.  
Tavern hero cost: `lib/constants/NumericConstants.h` → `HERO_GOLD_COST`.*

---

## Doubling Bonuses (One-Time)

Ten ultra-rare bonuses that each double a specific accumulated value. Each can be selected **at most once per campaign**; if skipped, it remains in the pool for future stages.

### Appearance Rate

Per-rarity inclusion probability (CATEGORY_INCLUDE_PROB override):

| Junk | Common | Uncommon | Rare | Epic | Legendary |
|------|--------|----------|------|------|-----------|
| 1%   | 2%     | 3%       | 4%   | 5%   | 6%        |

A doubling bonus only appears if the player already has at least one matching source bonus to double. For "weighted" bonuses (items 7–10), the tier/type with the most accumulated value is most likely to appear.

### Bonus List

| # | Category ID | CampaignBonusType | Effect | Notes |
|---|-------------|-------------------|--------|-------|
| 1 | DOUBLE_ATK | DOUBLE_PRIMARY_SKILL (skill=0) | Double base Attack (excl. artifacts) | Inherited via EXTRA_HERO_PRIMARY_SKILL |
| 2 | DOUBLE_DEF | DOUBLE_PRIMARY_SKILL (skill=1) | Double base Defense (excl. artifacts) | Inherited via EXTRA_HERO_PRIMARY_SKILL |
| 3 | DOUBLE_POWER | DOUBLE_PRIMARY_SKILL (skill=2) | Double base Spell Power (excl. artifacts) | Inherited via EXTRA_HERO_PRIMARY_SKILL |
| 4 | DOUBLE_KNOWLEDGE | DOUBLE_PRIMARY_SKILL (skill=3) | Double base Knowledge (excl. artifacts) | Inherited via EXTRA_HERO_PRIMARY_SKILL |
| 5 | DOUBLE_HERO_EXP | DOUBLE_HERO_EXP | Double accumulated hero experience | Inherited via EXTRA_HERO_EXP |
| 6 | DOUBLE_CREATURE_STACK | DOUBLE_CREATURE_STACK | Double one hero creature stack count | Player chooses which stack after selection |
| 7 | DOUBLE_CREATURE_GROWTH | DOUBLE_CREATURE_GROWTH | Double creature growth for one tier | Weighted toward most-buffed tier |
| 8 | DOUBLE_TOWN_CREATURES | DOUBLE_TOWN_CREATURES | Double in-town creature count for one tier | Weighted toward most-buffed tier |
| 9 | DOUBLE_CREATURE_BUFF | DOUBLE_CREATURE_BUFF | Double all creature stat buffs for one tier | Weighted toward most-buffed tier; doubles both ATK and DEF buffs |
| 10 | DOUBLE_INCOME | DOUBLE_INCOME | Double gold or resource income % | Weighted toward whichever income type has more accumulated % |

### Wonder (Grail) Auto-Grant on Full Construction

When a player completes **every buildable building** in the starting town (excluding Ship, Grail, and Special-mode buildings), the Grail building ("Wonder") is automatically constructed for free:

- A modal dialog congratulates the player.
- The Grail building is force-built at zero cost with no artifact requirement.
- All Grail bonuses apply immediately (+50% creature growth, faction-specific bonus, +5000 gold/day).
- Only triggers in roguelike campaigns and only for the starting town.

*Source: `CGameHandler::buildStructure()` — check after `sendAndApply(ns)`.*

### Implementation Files

| File | Role |
|------|------|
| `lib/campaign/CampaignConstants.h` | 7 new `CampaignBonusType` enum values |
| `lib/campaign/CampaignBonus.h` | 7 new data structs, variant extension |
| `lib/campaign/CampaignState.cpp` | 10 `BonusCategory` entries, `buildBonus()` cases, `ONE_TIME_CATS`, `DOUBLE_BONUS_PROB_BY_RARITY`, `addPersistentBonus()`, `applyExtraCreatureChoices()` |
| `lib/gameState/CGameStateCampaign.cpp` | Doubling application in `giveCampaignBonusToHero()` (skills, exp, stacks) and `initTowns()` (growth, creature buffs) and `applyTownCreatures()` (town creatures) |
| `server/processors/NewTurnProcessor.cpp` | Income % doubling in `generatePlayerIncome()` |
| `server/CGameHandler.cpp` | Wonder auto-grant on full starting-town construction |
| `client/lobby/CBonusSelection.cpp` | Display text, creature stack sub-selection popup |
| `lib/networkPacks/PacksForLobby.h` | `extraCreatureChoiceByIndex` in `LobbySetCampaignBonus` |

---

## Campaign Rules (Built-In Rules)

At the start of Stage 1, the player selects **one campaign rule** from 3 random candidates as the third step of the roguelike draft (faction → hero → campaign rule). The chosen rule persists for the **entire campaign run** and cannot be changed.

Campaign rules are global modifiers that fundamentally alter gameplay — each one presents a distinct trade-off or playstyle constraint.

### Selection

- 3 candidates are drawn without replacement from the pool of 24 rules.
- Player picks exactly 1 via a popup (`CObjectListWindow`); right-click shows the full description.
- The choice is stored in `CampaignState::builtInRule` and serialized with the campaign save.

### Rule List (24 rules)

| # | Enum ID | Short Name | Description |
|---|---------|-----------|-------------|
| 1 | `QUARTER_GOLD_MINE_BONUS` | Gold Prospector | Starting gold ×1/4. Capturing any mine instantly grants 2000 gold. |
| 2 | `HALF_MOVEMENT_BATTLE_BONUS` | Battle March | Movement halved. Each battle (hero or neutral) grants +1000 movement. |
| 3 | `FIXED_INCOME_4000` | Steady Economy | Daily gold income fixed at 4000. Gold income bonuses ignored. Monday Gold Reserve still applies. Income buildings (Town Hall/City Hall/Capitol) and INCOME_GOLD bonuses filtered from opening rewards. |
| 4 | `AIR_EARTH_MAGIC_DOUBLE_DAMAGE` | Glass Cannon Mage | Start with Adv Air + Earth magic + random Tome of Air or Earth Magic (50/50). Own troops take double physical damage in battle (applied in `BattleActionProcessor::processAttack`). |
| 5 | `BUILDING_COST_RECRUITMENT` | Spartan Camp | Fewer starting town buildings = cheaper recruitment. 0 buildings = 5% cost, +12% per building. Building count is always read from the starting town. Discount applied on both client display (`CGTownInstance::getCreatureRecruitCost`) and server deduction (`CGameHandler::recruitCreatures`). |
| 6 | `BARRACKS_ONLY` | Barracks Commander | Only dwelling buildings can be built (Village Hall, Fort, dwellings, upgrades, and their prerequisites whitelisted; everything else forbidden). Town creature count +50%. |
| 7 | `THIRD_MOVEMENT_DIMENSION_DOOR` | Dimension Walker | Movement ×1/3. All heroes know Dimension Door (1/3 mana cost). Secondary skill reward appearance rate doubled in bonus pool. |
| 8 | `DOMINANCE_LIVES_NO_WALLS` | Gladiator | Dominance victory (total army > 125% of strongest AI) grants +1 life (cap 5). Non-dominance outcome costs -1 extra life. Friendly castle walls/towers deal double damage. Creature growth reduced by 25%. |
| 9 | `SINGLE_SLOT_DOUBLE_GROWTH` | One-Stack Army | Main/extra heroes can only carry 1 creature type (tavern-recruited heroes unrestricted). Creature growth +50%. Carried creature stats +50% (ATK/DEF/DMG/HP via bonuses). Opening rewards trigger a stack-removal popup if >1 type present. Invalid creature moves silently rejected. |
| 10 | `PORTAL_ARMY_LOSS_TOWN_PORTAL` | Portal Tax | Passing through portals/gates costs 15% army. Heroes know Town Portal (1/3 mana cost) + Basic Earth Magic secondary skill. |
| 11 | `DOUBLE_INCOME_NO_EARLY_GROWTH` | Investor | Daily gold income doubled. Zero creature growth for the first week (day 1–7). |
| 12 | `AUTO_CAPTURE_ZONE_MINES` | Conqueror | Capturing a town claims all mines in its zone (properly registered via `addOwnedObject`). Starting resources (excl. gold) set to 0. All resource income +60%. |
| 13 | `NEUTRAL_BLESSED_DOUBLE_HP` | Monster Hunter | All neutral creatures: permanent Adv Prayer (+4 ATK/DEF/SPD, displayed as spell effect icon), +1 Morale/Luck, double HP, upgraded by one tier (adventure map popup shows upgraded type). 50% chance to drop a random Treasure/Minor/Major artifact on kill (popup notification). Bonuses applied directly to each `CGCreature` object. |
| 14 | `DOUBLE_SPELL_HALF_CREATURE_DMG` | Arcane Dominion | Spell damage doubled (`SPELL_DAMAGE +100`). Creature physical damage halved (`PERCENTAGE_DAMAGE_BOOST -50` melee and ranged). Start with a random spell damage orb (Orb of Firmament/Silt/Tempestuous Fire/Driving Rain). |
| 15 | `FLY_SPELL_LATE_NO_GROWTH` | Eagle Eye | Start with Fly spell (1/3 mana cost) + Basic Air Magic secondary skill. After week 2 (day > 14), all town creature growth becomes 0. |
| 16 | `HERO_CAP_2_EXTRA_HERO` | Dynamic Duo | Hero cap is 2 (human player only; AI unaffected). Start with an extra hero + Basic Learning secondary skill. Cap enforced in `HeroPoolProcessor::hireHero`. |
| 17 | `TOWN_COUNT_GROWTH_SCALING` | Empire Builder | Base creature growth -40%. Each town owned adds +40% growth. Formula: `growth × (60 + townCount × 40) / 100`. |
| 18 | `FIRE_MAGIC_ONLY` | Pyromancer | Start with Basic Fire Magic + Tome of Fire Magic artifact + Knowledge +2. Other magic schools disabled. |
| 19 | `WATER_MAGIC_ONLY` | Hydromancer | Start with Basic Water Magic + Tome of Water Magic artifact + Knowledge +2. Other magic schools disabled. |
| 20 | `ATK_DEF_DOUBLED_SP_KN_HALVED` | Brute Force | Campaign ATK/DEF primary skill bonuses doubled (additive, only affects accumulated campaign rewards). SP/KN total halved (`PERCENT_TO_ALL -50`). Double ATK/DEF rewards can appear up to twice; Double SP/KN rewards removed from reward pool. |
| 21 | `NO_RANGED_SPEED_BONUS` | Blitz Rush | No ranged creatures allowed on main/extra hero (tavern-recruited heroes unrestricted). All creature speed +2. All friendly creatures' attacks cannot be retaliated (`BLOCKS_RETALIATION`). Non-ranged fallback added if hero army becomes empty. Opening rewards filtered for melee-only. |
| 22 | `RANGED_ONLY_ARCHERY` | Archer's Creed | Only ranged creatures allowed on main/extra hero (tavern-recruited heroes unrestricted). Main hero gets Basic Archery + Golden Bow artifact. Ranged fallback added if hero army becomes empty. Opening rewards filtered for ranged-only. |
| 23 | `AZURE_DRAGON_ONLY` | Dragon Lord | Start with 1 Azure Dragon (hero army cleared, Azure Dragon placed in slot 0). Normal recruitment and growth. |
| 24 | `OBELISK_SIGHT_MOVEMENT_CAP` | Obelisk Vision | Area around all obelisks revealed at start. Daily movement capped at 1500. |

### Creature Restriction Enforcement (Rules 9, 21, 22)

Rules that restrict creature types on main/extra heroes enforce at multiple levels:

| Check Point | Mechanism |
|-------------|-----------|
| **Game init** | `applyRoguelikeBuiltInRule()` removes invalid creatures, adds fallback if army empty |
| **Opening rewards** | `buildRoguelikeBonuses()` filters bonus pool to eligible creature types/tiers |
| **Bonus selection** | `doArmyOverflowStep()` forces stack removal popup (maxSlots=1 for One-Stack Army) |
| **Army movement** | `CGameHandler::arrangeStacks()` silently rejects swap/merge/split violating rules |
| **Recruitment** | `CGameHandler::recruitCreatures()` silently rejects invalid creature recruitment |
| **Garrison swap** | `CGameHandler::garrisonSwap()` blocks visiting→garrisoned if town garrison has invalid creatures |

Restricted heroes are identified by `campState->getLockedHero()` (main hero) and `gameState().roguelikeExtraHeroType` (extra hero). Tavern-recruited heroes are unrestricted.

### Implementation Files

| File | Role |
|------|------|
| `lib/campaign/CampaignState.h` | `RoguelikeBuiltInRuleType` enum, `getBuiltInRule()`, `hasBuiltInRule()`, `generateBuiltInRuleCandidates()` |
| `lib/campaign/CampaignState.cpp` | `getBuiltInRuleShortText()`, `getBuiltInRuleDisplayText()`, `generateBuiltInRuleCandidates()`, bonus pool filtering for active rules |
| `lib/gameState/CGameStateCampaign.cpp` | `applyRoguelikeBuiltInRule()` — applies all init-time effects (skills, spells, artifacts, army manipulation, neutral creature buffs) |
| `server/CGameHandler.cpp` | `arrangeStacks()` / `recruitCreatures()` / `garrisonSwap()` — runtime creature restriction enforcement |
| `server/processors/NewTurnProcessor.cpp` | Growth suppression (Investor, Eagle Eye), growth scaling (Empire Builder), growth +50% (One-Stack Army), growth -25% (Gladiator), income doubling (Investor), income +60% (Conqueror) |
| `server/processors/HeroPoolProcessor.cpp` | Hero cap enforcement (Dynamic Duo) |
| `server/battles/BattleActionProcessor.cpp` | Double damage taken (Glass Cannon Mage), spell/creature damage modifiers (Arcane Dominion), turret damage doubling (Gladiator) |
| `server/battles/BattleResultProcessor.cpp` | Artifact drop on neutral kill (Monster Hunter) |
| `server/NetPacksLobbyServer.cpp` | Extra life deduction on loss/abandon (Gladiator) |
| `client/lobby/CBonusSelection.cpp` | Draft UI (3-step: faction → hero → rule), rule display on bonus selection screen, single-stack overflow resolution |
| `lib/spells/adventure/AdventureSpellMechanics.cpp` | Mana cost reduction (1/3) for Fly/Dimension Door/Town Portal |
| `lib/callback/CGameInfoCallback.cpp` | UI spell cost display for reduced-cost spells |
