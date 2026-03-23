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
| AI count per stage | **Stage 1–3: 1 – 2** (small single-layer maps); **Stage 4+: 3 – 5** (determined from `stageSeed`; hard cap = `min(5, map limit)`) |
| AI alliances | **None** — all AIs always fight independently (free-for-all) |
| Opening reward popups | **5** normally; Pawn (30 % → **7**, else 50 % → **6**); Knight (60 % → **6**); Rook (30 % → **6**); +2 if EXTRA_REWARD_GROUPS bonus active |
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

**Normal popup count**: 5 per stage. Extra popups are a comeback mechanic for low-difficulty previous stages: Pawn (Easy) has 30% chance for +2 extra (total 7) and 50% chance for +1 extra (total 6); Knight (Normal) has 60% chance for +1 extra (total 6); Rook (Hard) has 30% chance for +1 extra (total 6). Higher difficulties (Queen/King) do not grant extra popups.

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
| 51 | Spell Specialty        | **1** | Returns nullopt if rarity < Uncommon, hero has no spell specialty, or already chosen twice per campaign |
| 52 | Skill Specialty        | **1** | Returns nullopt if rarity < Uncommon, hero has no secondary skill specialty, or already chosen twice per campaign |
| 53 | Ballista Specialty     | **1** | Returns nullopt if rarity < Uncommon, hero has no ballista specialty, or already chosen twice per campaign |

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

Artifacts are classified into **price-based tiers**. If the H3 artifact class is **Relic** (`ART_RELIC`), the artifact is always forced into the Relic tier regardless of gold value. Returns nullopt at Junk. War machines, Spell Scroll, Spellbook, Grail, and already-owned artifacts are always excluded.

**Combined (non-fused) artifacts** are **never offered directly** — only their individual constituents can appear. Relic-class artifacts (including constituents of combined artifacts) are available through normal tier/rarity gating.

**Constituent injection:** When the player already owns at least one part of a combined artifact, each popup group has a **5% chance** to inject one sibling constituent as an extra option. This injected slot **consumes the ARTIFACT category slot** for that group, so the total artifact appearance rate stays unchanged — no second regular artifact will appear alongside it. Within the ARTIFACT category itself, remaining constituents also receive a **+10 weight boost**. Both injection and boost **respect tier/rarity limits** — a constituent can only appear if its tier is allowed at the current rarity (e.g. a Relic-tier constituent only appears at Legendary).

| Rarity | Allowed Artifact Tiers (weight) |
|---|---|
| Junk          | *(not offered)* |
| Common        | Treasure (1×) |
| Uncommon      | Treasure (6×), Minor (1×) |
| Rare          | Treasure (4×), Minor (3×), Major (1×) |
| Epic          | Treasure (1×), Minor (3×), Major (3×) |
| Legendary     | Minor (2×), Major (3×), Relic (2×) |

| Tier | Price Range | Examples |
|---|---|---|
| Treasure | < 3 000 | Centaur's Axe, Shield of the Dwarven Lords |
| Minor    | 3 000 – 7 999 | Necklace of Swiftness, Ring of Conjuring |
| Major    | 8 000 – 14 999 | Sword of Hellfire, Staff of Wizardry |
| Relic    | ≥ 15 000 | Lion's Shield of Courage, Helm of Heavenly Enlightenment |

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
| Legendary  | (T4: +4 def / +9 HP), (T5: +5 def / +13 HP), (T6: +6 def / +18 HP), (T7: +10 def / +50 HP) |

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
| Legendary  | (T4: +4 atk / +9 dmg), (T5: +5 atk / +10 dmg), (T6: +6 atk / +11 dmg), (T7: +10 atk / +25 dmg) |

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
| COMPLETION_TICKET | Not persisted — directly increments `roguelikeTickets` (capped at 2); no persistent entry stored |
| SPELL_SPECIALTY_ENHANCE | Each pick stored as separate persistent entry (max 2); re-applied to hero each stage |
| SKILL_SPECIALTY_ENHANCE | Each pick stored as separate persistent entry (max 2); re-applied to hero each stage |
| BALLISTA_SPECIALTY_ENHANCE | Each pick stored as separate persistent entry (max 2); re-applied to hero each stage |

---

## 25b. Completion Ticket (Category: COMPLETION_TICKET)

Grants **+1 completion ticket** (maximum of 2). Completion tickets can be used from Adventure Options to instantly win any non-boss stage, identical to the "dev win" cheat but consuming one ticket.

- **Drop rate**: 2% inclusion probability at every rarity tier.
- **Rarity restriction**: None — appears at all rarity tiers (Junk through Legendary).
- **Cap**: `roguelikeTickets` is capped at 2; the bonus will not appear if the player already has 2 tickets.
- **Effect**: Immediately increments `CampaignState::roguelikeTickets` upon selection (via `addPersistentBonus`); not stored as a persistent bonus entry.

*Source: `COMPLETION_TICKET` in `BonusCategory` / `CATEGORY_INCLUDE_PROB` in `CampaignState.cpp`. Ticket spending logic in `NetPacksLobbyServer.cpp`.*

---

## 25c. Spell Specialty Enhancement (Category: SPELL_SPECIALTY)

Enhances the hero's innate spell specialty. Only available if the hero has one of the recognized spell specialty types.

- **Rarity**: Uncommon or higher (returns nullopt at Junk/Common)
- **Inclusion probability**: 1 %
- **Max picks per campaign**: 2

### Effect by specialty type

| Specialty Type | Example Heroes | Effect per pick |
|---|---|---|
| SPECIAL_SPELL_LEV | Solmyr (Chain Lightning), Deemer (Meteor Shower) | +15% spell damage (via `SPECIFIC_SPELL_DAMAGE`) |
| SPECIFIC_SPELL_DAMAGE | Ciele (Magic Arrow, base 50%) | +15% spell damage (stacks: 65% → 80%) |
| SPECIAL_PECULIAR_ENCHANT | Labetha (Stone Skin), Adela (Weakness) | +1 to tier-based buff/debuff value (via `SPECIAL_ADD_VALUE_ENCHANT`; sign matches spell positiveness) |
| SPECIAL_ADD_VALUE_ENCHANT | Aenain (Disrupting Ray, −2) | +50% of existing add-value (i.e. −1 more) via second stacking bonus |
| SPECIAL_FIXED_VALUE_ENCHANT | — | Excluded; this bonus never appears |

### Timed.cpp stacking change

To support multiple `SPECIAL_ADD_VALUE_ENCHANT` bonuses on the same hero (Aenain + campaign enhancement), `Timed::apply()` was changed from `getFirstBonus` to `getBonuses` for this type, summing all matching values. This is backward-compatible.

*Source: `SPELL_SPECIALTY` in `BonusCategory` / `detectSpellSpecialty()` / `SPELL_SPECIALTY_ENHANCE` case in `CampaignState.cpp`.*

---

## 25d. Skill Specialty Enhancement (Category: SKILL_SPECIALTY)

Enhances the hero's innate secondary skill specialty. Only available if the hero has a secondary skill specialty (e.g. Archery, Offence, Logistics, Sorcery, etc.).

- **Rarity**: Uncommon or higher (returns nullopt at Junk/Common)
- **Inclusion probability**: 1 %
- **Max picks per campaign**: 2

### Detection

`detectSecondarySkillSpecialty()` iterates through all skills with non-empty `specialtyTargetBonuses` and checks if the hero's `specialty` bonus list contains a matching bonus type and subtype. Returns the skill and its Expert-level base value.

### Effect

Each pick adds a flat bonus to the skill's primary effect, computed as a percentage of the Expert-level value scaled by rarity:

| Rarity | % of Expert value |
|---|---|
| Uncommon | 15% |
| Rare | 25% |
| Epic | 35% |
| Legendary | 50% |

Formula: `max(1, round(expertVal * rarityPct / 100))` — minimum 1 to avoid 0-value cards.

### Example values for common skill specialties

| Skill | Expert Value | Uncommon | Rare | Epic | Legendary |
|---|---|---|---|---|---|
| Archery (+% ranged dmg) | 50 | +8 | +13 | +18 | +25 |
| Offence (+% melee dmg) | 30 | +5 | +8 | +11 | +15 |
| Armorer (−% dmg taken) | 15 | +2 | +4 | +5 | +8 |
| Logistics (+% movement) | 30 | +5 | +8 | +11 | +15 |
| Sorcery (+% spell dmg) | 15 | +2 | +4 | +5 | +8 |
| Intelligence (+% mana) | 100 | +15 | +25 | +35 | +50 |
| Necromancy (+% raise) | 30 | +5 | +8 | +11 | +15 |
| Estates (+gold/day) | 500 | +75 | +125 | +175 | +250 |

At application time, the enhancement creates a `PERMANENT` bonus with the same `type`/`subtype` as the skill's `specialtyTargetBonuses[0]`, using `BASE_NUMBER` valueType and `CAMPAIGN_BONUS` source. This stacks additively with the skill's own effect.

*Source: `SKILL_SPECIALTY` in `BonusCategory` / `detectSecondarySkillSpecialty()` / `SKILL_SPECIALTY_ENHANCE` case in `CampaignState.cpp`.*

---

## 25e. Ballista Specialty Enhancement (Category: BALLISTA_SPECIALTY)

Enhances the ballista for heroes who specialize in it (Gurnisson, Arlach, Pyre, Christian).

- **Rarity**: Uncommon or higher (returns nullopt at Junk/Common)
- **Inclusion probability**: 1 %
- **Max picks per campaign**: 2

### Detection

`detectBallistaSpecialty()` scans the hero's `specialty` bonuses for a `CCreatureTypeLimiter` with `creatureID == CreatureID::BALLISTA`. Returns true if found.

### Effect

Each pick grants **+3 Attack** and **+3 Defense** to the ballista creature (stacks additively, max +6/+6 with 2 picks). The bonuses are applied as `PERMANENT` `PRIMARY_SKILL` bonuses with a `CCreatureTypeLimiter` restricted to the ballista creature.

*Source: `BALLISTA_SPECIALTY` in `BonusCategory` / `detectBallistaSpecialty()` / `BALLISTA_SPECIALTY_ENHANCE` case in `CampaignState.cpp`.*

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

From **Stage 1** onwards, each stage receives random modifiers (rules) that have both a **negative** and a **positive** effect, making them dual-natured. The negative effect debuffs all players or buffs AI; the positive effect typically benefits human players only.
This dual nature increases the value of **promoting** a temporary stage rule to permanent status after each stage.
Rules are dealt from a shuffled deck of 59, so **no rule repeats** until the entire deck is exhausted.

| Stages | Rule Count |
|--------|-----------|
| 1–5    | 1         |
| 6–10   | 2         |
| 11–19  | 3         |
| 20 (Crucible boss) | 6 |
| 20 (other bosses)  | 3 |

Total picks across all stages: **5 + 10 + 27 + 6 = 48** (Crucible path) or **5 + 10 + 30 = 45** (other boss), from a pool of 56 — zero repeats guaranteed.

### Rule List (56 rules)

#### Magic Rules (10 rules)

| # | Rule ID | Display Text | Negative Effect | Positive Effect (Human) |
|---|---------|-------------|--------|--------|
| 1 | `BAN_EARTH_AIR_MAGIC` | Earth & Air cost x4 | Earth & Air spell mana cost ×4 | Fire & Water spell damage +30% |
| 2 | `BAN_FIRE_WATER_MAGIC` | Fire & Water cost x4 | Fire & Water spell mana cost ×4 | Earth & Air spell damage +30% |
| 3 | `BAN_EARTH_WATER_MAGIC` | Earth & Water cost x4 | Earth & Water spell mana cost ×4 | Fire & Air spell damage +30% |
| 4 | `BAN_EARTH_FIRE_MAGIC` | Earth & Fire cost x4 | Earth & Fire spell mana cost ×4 | Water & Air spell damage +30% |
| 5 | `BAN_WATER_AIR_MAGIC` | Water & Air cost x4 | Water & Air spell mana cost ×4 | Fire & Earth spell damage +30% |
| 6 | `BAN_FIRE_AIR_MAGIC` | Fire & Air cost x4 | Fire & Air spell mana cost ×4 | Earth & Water spell damage +30% |
| 7 | `SPELL_COST_TRIPLE` | Mana pool 1/3 | Mana pool reduced to 1/3 for all | Human heroes' Knowledge set to 8 (one-time, base stat) |
| 8 | `SPELL_DAMAGE_QUARTERED` | Spell damage 1/4 | `SPELL_DAMAGE -75` (all schools) | Human heroes learn all Lv4-5 spells |
| 9 | `MAX_SPELL_LEVEL_2` | Max spell level: 2 | Level 3-5 spells cannot be learned or cast (hard cap in `canCastThisSpell`) | Human heroes spell duration +2 |
| 10 | `MANA_REGEN_HALVED` | Mana regen halved | Daily mana gain halved for all | Human heroes Knowledge +3 |

#### Combat Rules (14 rules)

| # | Rule ID | Display Text | Negative Effect | Positive Effect (Human) |
|---|---------|-------------|--------|--------|
| 11 | `MORALE_PENALTY` | Morale -2 | Morale -2 for all players | Mixed creatures no morale penalty |
| 12 | `LUCK_PENALTY` | Luck -2 | Luck -2 for all players | Lucky strike damage doubled (3x total) |
| 13 | `NO_FLEE_NO_SURRENDER` | Cannot flee/surrender | No flee/surrender for all | Commander exp +50% |
| 14 | `CREATURES_SPEED_MINUS_2` | Speed -2 | All creatures -2 speed | Human ranged damage +30% |
| 15 | `HERO_FATIGUE_TRIPLED` | Fatigue ×3 | 60% fatigue for all heroes | Max 1 hero recruitment per turn |
| 16 | `RANDOM_TIER_STATS_HALVED` | Tier N stats halved | Random tier ATK/DEF/HP/Speed/Damage halved | That tier recruitment cost -50% |
| 17 | `NEUTRAL_CREATURE_TIER_UPGRADE` | Neutrals +1 tier | Neutral monsters upgraded one tier | Neutral kill exp +50% |
| 18 | `NEUTRAL_CREATURES_EMPOWERED` | Neutrals ×3, +1 tier | Neutral stacks ×3 and +1 tier | Neutral kill exp +70% |
| 19 | `WALL_DAMAGE_ASYMMETRY` | Tower dmg halved | Arrow tower damage halved | Garrison hero Defense +30% |
| 20 | `RANGED_DAMAGE_REDUCED` | Ranged dmg -30% | All ranged damage -30% | Human ranged creatures speed +4 |
| 21 | `MELEE_SPEED_BONUS` | Melee speed +2 | Non-ranged creatures +2 speed | Double Creature Buff cap +1 |
| 57 | `LOW_TIER_STATS_REDUCED` | T1-T4 stats -30% | T1-T4 creature ATK/DEF/HP/Speed/Damage -30% for all | — |
| 58 | `SMALL_STACK_PRAYER` | Stacks <10 get Prayer | At battle start, all creature stacks with <10 units gain Advanced Prayer (+4 ATK/DEF/Speed) for all | — |
| 59 | `FLYING_LUCK_BONUS` | Flying Luck +3 | At battle start, all flying creatures gain +3 Luck for all | — |

#### Economy Rules (8 rules)

| # | Rule ID | Display Text | Negative Effect | Positive Effect (Human) |
|---|---------|-------------|--------|--------|
| 22 | `GOLD_INCOME_HALVED` | Gold income -40% | All gold income -40% for all players | Human starting gold +60% |
| 23 | `BUILDING_COST_DOUBLED` | Building cost ×2 | Building gold cost doubled for all | AI starts with 3 fewer buildings |
| 24 | `RESOURCE_INCOME_HALVED` | Resources halved | Non-gold resource income halved | Building cost -10% for all |
| 25 | `CREATURE_GROWTH_HALVED` | Growth halved | Creature growth halved for all | Human town creature count +40% |
| 26 | `TOWN_CREATURE_COUNT_HALVED` | Town creatures halved | Town recruitment counts halved | Human creature growth +25% |
| 27 | `MOST_BUFFED_TIER_GROWTH_HALVED` | Best tier growth halved | Top-buffed tier growth halved | That tier's creature stats +30% (human) |
| 28 | `STARTING_RESOURCE_ZEROED` | Resource zeroed | One random resource set to 0 | Human resource income +10% |
| 29 | `GOLD_ZERO_CITYHALL_NO_CAPITOL` | 0 gold, City Hall | 0 gold, City Hall built | Human gold_income bonus +10% |

#### Hero Rules (11 rules)

| # | Rule ID | Display Text | Negative Effect | Positive Effect (Human) |
|---|---------|-------------|--------|--------|
| 30 | `KNOWLEDGE_CAP_2` | KN cap 2 | Knowledge capped at 2 for all | AI heroes +3 ATK +3 DEF |
| 31 | `SPELL_POWER_CAP_2` | SP cap 2 | Spell Power capped at 2 for all | AI heroes regenerate 30% max mana daily |
| 32 | `ATTACK_CAP_3` | ATK cap 3 | Attack capped at 3 for all | Human creature base Defense set to 3 |
| 33 | `DEFENSE_CAP_3` | DEF cap 3 | Defense capped at 3 for all | Human creature base Attack set to 3 |
| 34 | `XP_GAIN_HALVED` | XP halved | XP gain -50% for all | Double Hero EXP bonus cap raised to 2 |
| 35 | `SIGHT_RADIUS_REDUCED` | Sight -3 | Sight -3, lookout towers 1/3 | Human movement +30% |
| 36 | `MOVEMENT_REDUCED` | Movement -500 | Movement -500/day for all | Human terrain penalty reduced (+150 move) |
| 37 | `STARTING_ARMY_HALVED` | Army halved | Starting army counts halved | Double Stack bonus cap raised to 3 |
| 38 | `MOVEMENT_CAP_2500` | Move cap 3000 | Movement capped at 3000/day | Human sight radius +3 |
| 39 | `ATK_DEF_HALVED` | ATK/DEF -30% | Attack & Defense -30% for all | Human Spell Power & Knowledge +30% (one-time on promote) |
| 40 | `POWER_KNOWLEDGE_HALVED` | SP/KN halved | Spell Power & Knowledge -50% for all | Human Attack & Defense +30% (one-time on promote) |

#### Artifact Rule (1 rule)

| # | Rule ID | Display Text | Negative Effect | Positive Effect |
|---|---------|-------------|--------|--------|
| 41 | `NULLIFY_ARTIFACTS` | Artifacts disabled | All equipped artifacts stripped (except Spellbook) | All creature damage -30% (global) |

#### AI Rules (15 rules)

| # | Rule ID | Display Text | Negative Effect (AI Buff) | Positive Effect (Human Benefit) |
|---|---------|-------------|--------|--------|
| 42 | `AI_DOUBLE_ARMY` | AI army ×2 | AI hero stacks ×2 at start | AI gold income -30% |
| 43 | `AI_DOUBLE_EXPERIENCE` | AI exp +30% | AI hero XP +30% at start | AI cannot attack human in week 1 |
| 44 | `AI_EXTRA_GROWTH` | AI growth +60% | AI creature growth +60% | AI hero starting exp halved |
| 45 | `AI_FULL_VISION` | AI full vision | AI fog of war revealed | Player gains an AI ally (>2 players) |
| 46 | `AI_INCOME_DOUBLED` | AI income ×2 | AI income ×2 | AI movement limited in week 1 |
| 47 | `AI_DOUBLE_RESOURCE` | AI resources ×2 | AI non-gold resources ×2 | Mine guards halved |
| 48 | `AI_MOVEMENT_INCREASED` | AI move +300 | AI heroes +300 movement | AI fatigue raised to 20% |
| 49 | `AI_SPELL_POWER_INCREASED` | AI SP +6 | AI Spell Power +10 | AI Attack & Defense -30% |
| 50 | `AI_KNOWLEDGE_INCREASED` | AI KN +8 | AI Knowledge +12 | Primary Skill bonus drop rate +15% |
| 51 | `AI_ATTACK_INCREASED` | AI ATK +4 | AI Attack +8 | Double ATK bonus cap raised to 2 |
| 52 | `AI_DEFENSE_INCREASED` | AI DEF +4 | AI Defense +8 | Double DEF bonus cap raised to 2 |
| 53 | `AI_EXTRA_ARTIFACT` | AI extra artifacts | AI heroes get N random artifacts | Artifact bonus drop rate +10% |
| 54 | `AI_CREATURES_SPEED_PLUS_2` | AI speed +2 | AI creatures +2 speed | AI can't capture player mines for 2 weeks |
| 55 | `AI_FULL_MANA_REGEN` | AI full mana | AI mana fully restored daily | Player creature speed +2 |
| 56 | `AI_FATIGUE_REDUCED` | AI fatigue halved | AI fatigue halved | AI daily movement -100 |

#### Additional Rules (10 rules)

| # | Rule ID | Display Text | Negative Effect | Positive Effect (Human) |
|---|---------|-------------|--------|--------|
| 56 | `AI_FLEE_WILLINGNESS` | AI flee ↑ | AI heroes have higher flee willingness (retreatThreshold=0.3, absolute=100000) | First surrender per stage costs 0 gold |
| 57 | `MARKET_BUILDING_COSTLY` | Market cost ×2 | Marketplace building cost doubled | Market trade prices 50% cheaper (doubled market efficiency) |
| 58 | `NEUTRAL_POWER_REDUCED` | Neutral power -40% | All neutral creature stacks -40% count (stackable with other neutral modifiers) | On promote, gain 5 upgraded tier-6 creatures of locked faction |
| 59 | `AI_DAILY_EXPERIENCE` | AI daily +500 XP | All AI heroes gain 500 XP at start of each day | In subsequent stages, SECONDARY_SKILL bonus drop rate doubled |
| 60 | `AI_TIER2_STATS_BUFFED` | AI T2 stats +50% | All AI tier-2 creatures gain +50% ATK/DEF/HP/Damage | In subsequent stages, Creature Def Buff drop rate doubled |
| 61 | `AI_TIER3_STATS_BUFFED` | AI T3 stats +30% | All AI tier-3 creatures gain +30% ATK/DEF/HP/Damage | In subsequent stages, Creature Atk Buff drop rate doubled |
| 62 | `AI_LUCK_INCREASED` | AI Luck +1 | All AI heroes gain +1 Luck | Breath attack range extended from 2 to 3 hexes (via WIDE_BREATH) |
| 63 | `EXTRA_RETALIATION_ALL` | All +1 retaliation | All creatures in battle gain +1 retaliation | On promote, player chooses a tier — that tier gets BLOCKS_RETALIATION |
| 64 | `ENCHANTER_ON_RECRUIT` | Hired heroes +3 Enchanters | All newly recruited heroes (not starting hero) come with 3 Enchanters (CreatureID 136) | On promote, player chooses a creature from starting army — that creature gets Aging spell on attack (100% chance) |
| 65 | `AI_TIER4_SPEED_BUFFED` | AI T4 speed +2 | All AI tier-4 creatures gain +2 speed | On promote, player chooses a tier — that tier gets +2 speed |

### Rule Assignment Algorithm

Rules are assigned using a **deck-deal** approach to prevent repeats:

1. Use stage 0's seed to create a deterministic RNG.
2. Fisher-Yates shuffle the 54-rule pool.
3. Deal rules sequentially: stage 1 gets rule[0], stage 2 gets rule[1], etc.
4. Multi-rule stages consume multiple cards: stages 0–9 take 1 each, stages 10–19 take 2 each (Crucible boss at stage 20 takes 6).
5. If the deck is exhausted, reshuffle and continue (unlikely with 30–33 picks from 56).
6. Rules are deterministic per campaign — retrying the same stage keeps the same rules.

### Implementation Files

| File | Role |
|------|------|
| `lib/campaign/CampaignState.h` | `RoguelikeStageRuleType` enum, `getStageRules()` declaration, helper method declarations |
| `lib/campaign/CampaignState.cpp` | `generateAllStageRules()`, `getStageRules()`, `getStageRuleDisplayText()`, bonus pool cap modifications (rules 34,37,50-53) |
| `lib/gameState/CGameStateCampaign.cpp` | `applyRoguelikeStageRules()` — spell bans, bonuses, human positive effects, AI buffs/nerfs, army/town creature ops, mine guards, AI ally |
| `lib/gameState/CGameState.cpp` | `initDifficulty()` — economy handicaps, growth modifiers (rule 26) |
| `lib/mapObjects/CGTownInstance.cpp` | `getBuildingCost()` — building cost doubling + rule 24 discount; `getCreatureRecruitCost()` — rule 16 tier discount |
| `lib/mapObjects/MiscObjects.cpp` | `CGMine::onHeroVisit()` — rule 54 AI mine capture restriction |
| `lib/mapObjects/army/CArmedInstance.cpp` | `updateMoraleBonusFromArmy()` — rule 11 mixed morale prevention |
| `lib/battle/DamageCalculator.cpp` | `getAttackLuckFactor()` — rule 12 luck damage doubling |
| `lib/battle/BattleInfo.cpp` | `setupBattle()` — battle-start bonuses for rules 58 (SMALL_STACK_PRAYER) and 59 (FLYING_LUCK_BONUS) |
| `lib/callback/CGameInfoCallback.cpp` | `canBuildStructure()` — dwelling prerequisite bypass for NO_DWELLING_PREREQUISITES campaign rule |
| `server/processors/NewTurnProcessor.cpp` | Income bonuses (rules 28,29,42); AI movement restrictions (rules 46,56) |
| `server/battles/BattleResultProcessor.cpp` | Hero fatigue; neutral exp bonuses (rules 17,18); AI fatigue increase (rule 48) |
| `server/CGameHandler.cpp` | Commander exp (rule 13); AI attack block (rule 43); tier cost discount (rule 16) |
| `server/processors/HeroPoolProcessor.cpp` | Hero recruitment limit (rule 15) |
| `client/windows/GUIClasses.cpp` | Hero recruitment limit UI (rule 15) |
| `client/lobby/CBonusSelection.cpp` | UI display of stage rules |
| `client/windows/CWindowWithArtifacts.cpp` | Client-side artifact equip block |
| `lib/mapObjects/CGHeroInstance.cpp` | `canCastThisSpell()` — `maxSpellLevel` hard cap enforcement; `getSpellCost()` — banned school ×4 mana cost |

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

### Rule List (26 rules)

| # | Enum ID | Short Name | Description |
|---|---------|-----------|-------------|
| 1 | `QUARTER_GOLD_MINE_BONUS` | Gold Prospector | Starting gold ×1/4. Capturing any mine instantly grants 2000 gold. |
| 2 | `HALF_MOVEMENT_BATTLE_BONUS` | Battle March | Movement halved. Each battle (hero or neutral) grants +1000 movement. |
| 3 | `FIXED_INCOME_4000` | Steady Economy | Daily gold income fixed at 4000. Gold income bonuses ignored. Monday Gold Reserve still applies. Income buildings (Town Hall/City Hall/Capitol) and INCOME_GOLD bonuses filtered from opening rewards. |
| 4 | `AIR_EARTH_MAGIC_DOUBLE_DAMAGE` | Glass Cannon Mage | Start with Adv Air + Earth magic + random Tome of Air or Earth Magic (50/50). Own troops take double physical damage in battle (applied in `BattleActionProcessor::processAttack`). |
| 5 | `BUILDING_COST_RECRUITMENT` | Spartan Camp | Fewer starting town buildings = cheaper recruitment. 0 buildings = 5% cost, +12% per building. Building count is always read from the starting town. Discount applied on both client display (`CGTownInstance::getCreatureRecruitCost`) and server deduction (`CGameHandler::recruitCreatures`). |
| 6 | `BARRACKS_ONLY` | Barracks Commander | Only dwelling buildings can be built (Village Hall, Fort, dwellings, upgrades, and their prerequisites whitelisted; everything else forbidden). Town creature count +50%. |
| 7 | `THIRD_MOVEMENT_DIMENSION_DOOR` | Dimension Walker | Movement ×1/3. All heroes know Dimension Door (1/3 mana cost) + Basic Mysticism. Secondary skill reward appearance rate doubled in bonus pool. |
| 8 | `DOMINANCE_LIVES_NO_WALLS` | Gladiator | Dominance victory (total army > 125% of strongest AI) grants +1 life (cap 5). Non-dominance outcome costs -1 extra life. Friendly castle walls/towers deal double damage. Creature growth reduced by 25%. |
| 9 | `SINGLE_SLOT_DOUBLE_GROWTH` | One-Stack Army | Main/extra heroes can only carry 1 creature type (tavern-recruited heroes unrestricted). Creature growth +50%. Carried creature stats +50% (ATK/DEF/DMG/HP via bonuses). Opening rewards trigger a stack-removal popup if >1 type present. Invalid creature moves silently rejected. |
| 10 | `PORTAL_ARMY_LOSS_TOWN_PORTAL` | Portal Tax | Passing through portals/gates costs 15% army. Heroes know Town Portal (1/3 mana cost) + Basic Earth Magic secondary skill. |
| 11 | `DOUBLE_INCOME_NO_EARLY_GROWTH` | Investor | Daily gold income doubled. Zero creature growth for the first week (day 1–7). |
| 12 | `AUTO_CAPTURE_ZONE_MINES` | Conqueror | Capturing a town claims all same-level mines in its zone (properly registered via `addOwnedObject`). Starting resources (excl. gold) set to 0. WOOD_ORE / RARE_RES opening rewards filtered. Resource income bonus +30%. |
| 13 | `NEUTRAL_BLESSED_DOUBLE_HP` | Monster Hunter | All neutral creatures: permanent Adv Prayer (+4 ATK/DEF/SPD, displayed as spell effect icon), +1 Morale/Luck, upgraded by one tier (adventure map popup shows upgraded type). 50% chance to drop a random Treasure/Minor/Major artifact on kill (popup notification). Bonuses applied directly to each `CGCreature` object. |
| 14 | `DOUBLE_SPELL_HALF_CREATURE_DMG` | Arcane Dominion | Spell damage doubled (`SPELL_DAMAGE +100`). Creature physical damage halved (`PERCENTAGE_DAMAGE_BOOST -50` melee and ranged). Start with a random spell damage orb (Orb of Firmament/Silt/Tempestuous Fire/Driving Rain). |
| 15 | `FLY_SPELL_LATE_NO_GROWTH` | Eagle Eye | Start with Fly spell (1/3 mana cost) + Basic Air Magic secondary skill. After week 2 (day > 14), all town creature growth becomes 0. |
| 16 | `HERO_CAP_2_EXTRA_HERO` | Dynamic Duo | Hero cap is 2 (human player only; AI unaffected). Start with an extra hero + Basic Learning secondary skill. Cap enforced in `HeroPoolProcessor::hireHero`. |
| 17 | `TOWN_COUNT_GROWTH_SCALING` | Empire Builder | Base creature growth -40%. Each additional town adds +40% growth. Formula: `growth × (60 + (townCount-1) × 40) / 100`. |
| 18 | `FIRE_MAGIC_ONLY` | Pyromancer | Start with Basic Fire Magic + Tome of Fire Magic artifact + Knowledge +2. Other magic schools disabled. |
| 19 | `WATER_MAGIC_ONLY` | Hydromancer | Start with Basic Water Magic + Tome of Water Magic artifact + Knowledge +2. Other magic schools disabled. |
| 20 | `ATK_DEF_DOUBLED_SP_KN_HALVED` | Brute Force | Campaign ATK/DEF primary skill bonuses doubled (additive, only affects accumulated campaign rewards). SP/KN total halved (`PERCENT_TO_ALL -50`). Double ATK/DEF rewards can appear up to twice; Double SP/KN rewards removed from reward pool. |
| 21 | `NO_RANGED_SPEED_BONUS` | Blitz Rush | No ranged creatures allowed on main/extra hero (tavern-recruited heroes unrestricted). All creature speed +2. All friendly creatures' attacks cannot be retaliated (`BLOCKS_RETALIATION`). Non-ranged fallback added if hero army becomes empty. Opening rewards filtered for melee-only. |
| 22 | `RANGED_ONLY_ARCHERY` | Archer's Creed | Only ranged creatures allowed on main/extra hero (tavern-recruited heroes unrestricted). Main hero gets Basic Archery + Golden Bow artifact. Ranged fallback added if hero army becomes empty. Opening rewards filtered for ranged-only. |
| 23 | `AZURE_DRAGON_ONLY` | Dragon Lord | Start with 1 Azure Dragon (hero army cleared, Azure Dragon placed in slot 0). Normal recruitment and growth. |
| 24 | `OBELISK_SIGHT_MOVEMENT_CAP` | Obelisk Vision | Area around all obelisks revealed at start. Daily movement capped at 1500. |
| 25 | `NO_DWELLING_PREREQUISITES` | Free Architect | All dwellings (T1-T7 + upgrades) require no prerequisite buildings — only gold and resources. **Human-only**: AI towns still require normal prerequisites. Prerequisite bypass applies in both reward pool (`buildBonus`) and runtime building (`canBuildStructure`). |
| 26 | `STARTING_TIER7_DWELLING` | Ancient Citadel | Starting town begins with T7 dwelling pre-built. Prerequisite buildings are NOT included — the player must build or acquire them separately. |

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
| `server/processors/NewTurnProcessor.cpp` | Growth suppression (Investor, Eagle Eye), growth scaling (Empire Builder), growth +50% (One-Stack Army), growth -25% (Gladiator), income doubling (Investor), income +30% (Conqueror) |
| `server/processors/HeroPoolProcessor.cpp` | Hero cap enforcement (Dynamic Duo) |
| `server/battles/BattleActionProcessor.cpp` | Double damage taken (Glass Cannon Mage), spell/creature damage modifiers (Arcane Dominion), turret damage doubling (Gladiator) |
| `server/battles/BattleResultProcessor.cpp` | Artifact drop on neutral kill (Monster Hunter) |
| `server/NetPacksLobbyServer.cpp` | Extra life deduction on loss/abandon (Gladiator) |
| `client/lobby/CBonusSelection.cpp` | Draft UI (3-step: faction → hero → rule), rule display on bonus selection screen, single-stack overflow resolution |
| `lib/spells/adventure/AdventureSpellMechanics.cpp` | Mana cost reduction (1/3) for Fly/Dimension Door/Town Portal |
| `lib/callback/CGameInfoCallback.cpp` | UI spell cost display for reduced-cost spells |

---

## Daily Events (Roguelike Mode)

Starting from **day 2** (not the first turn), each day has a **20% chance** of triggering a random Daily Event. At most **one** event can occur per day. Events affect **all players** (human and AI) globally and are applied **last** (after all stage rules and campaign rules), making them the most authoritative modifier. Most effects last **one day** only; exceptions noted below.

All randomness is deterministic, seeded with `stageSeed ^ (day * 0x9E3779B9)` to ensure save/load consistency.

When a Daily Event fires, players see an `InfoWindow` notification after the Dominance Report, and the event is displayed in the top-left rules overlay for the duration of that day.

### Event Categories

Events are organized into 5 functional categories (33 events total):

#### Category A: Movement & Hero Effects (7 events)

| # | Enum ID | Display Name | Effect | Duration |
|---|---------|-------------|--------|----------|
| 1 | `HEROES_LOSE_MOVEMENT` | Paralysis Fog | All heroes' movement points set to **0**. No hero can move today. | One day |
| 2 | `MARATHON_DAY` | Asha's Tailwind | All heroes' movement points set to **4,000**. | One day |
| 3 | `TERRAIN_PENALTY_DOUBLED` | Crumbling Roads | All terrain movement penalties increased (rough terrain discount **-25**, roughly doubling rough terrain cost). | One day (bonus) |
| 4 | `MANA_STORM` | Mana Storm | All heroes' mana set to **0**. | Permanent (mana lost) |
| 5 | `ATK_DEF_RANDOMIZED` | Chaos Scramble | Each hero's Attack and Defense set to random values **1–10** (deterministic per hero). | One day (bonus) |
| 6 | `MIRROR_OF_FATE` | Mirror of Fate | Each hero's Attack ↔ Defense and Spell Power ↔ Knowledge are **swapped** (via ±bonuses). | One day (bonus) |
| 7 | `MOVEMENT_LOTTERY` | Wheel of Fortune | Half of all heroes (randomly selected) lose all movement; the other half get **double** movement points. | One day |

#### Category B: Combat Effects (5 events)

| # | Enum ID | Display Name | Effect | Duration |
|---|---------|-------------|--------|----------|
| 8 | `SPEED_RANDOMIZED` | Temporal Distortion | All creatures' combat speed randomized between **2** and **15**. Checked via `CGameState::currentDailyEvent` flag in battle setup. | One day (flag) |
| 9 | `BLOOD_MOON` | Blood Moon | All physical damage **doubled** in combat (`CREATURE_DAMAGE +100%`, subtype `creatureDamageBoth`). | One day (bonus) |
| 10 | `GRAVITY_COLLAPSE` | Gravity Collapse | All creatures gain **flying** in combat. | One day (bonus) |
| 11 | `SILENCE` | Arcane Silence | All heroes' magic **blocked** in combat (`BLOCK_ALL_MAGIC`). Creature abilities unaffected. | One day (bonus) |
| 12 | `SPELL_TARGET_CHAOS` | Wild Magic Surge | Every spell in combat has a **50% chance** to hit the wrong side. Checked via `CGameState::currentDailyEvent` flag. | One day (flag) |

#### Category C: Economy & Resources (7 events)

| # | Enum ID | Display Name | Effect | Duration |
|---|---------|-------------|--------|----------|
| 13 | `GOLD_SET_10000` | Royal Decree | Every player's gold set to exactly **10,000**. | Permanent (gold set) |
| 14 | `TAX_DAY` | Tax Collection | Every player loses **50%** of their gold. | Permanent (gold lost) |
| 15 | `ALL_RESOURCES_PLUS_4` | Trade Caravan | Every player receives **+4** of every resource type. | Permanent (resources gained) |
| 16 | `WEALTH_REDISTRIBUTION` | Wealth Redistribution | All players' gold is pooled and divided **equally**. | Permanent (gold set) |
| 17 | `TREASURE_RAIN` | Bountiful Earth | All resource income **doubled** today (extra income grant). | One day |
| 18 | `GOLD_PLUS_50_PERCENT` | Golden Harvest | Every player's gold increased by **50%**. | Permanent (gold gained) |
| 19 | `MINES_RESET` | Mine Rebellion | All owned resource mines become **neutral** (lose their owners). | Permanent (ownership reset) |

#### Category D: Recruitment & Town Effects (7 events)

| # | Enum ID | Display Name | Effect | Duration |
|---|---------|-------------|--------|----------|
| 20 | `PLAGUE_DAY` | Plague | All unrecruited creature pools in every town **halved**. | Permanent (creatures lost) |
| 21 | `FREE_TIER_RECRUITMENT` | Guild Discount | All Tier **N** creatures (random 1–7) can be recruited for **free** today. | One day (flag) |
| 22 | `RECRUITMENT_BAN` | Sacred Truce | **No creatures** may be recruited from any town today. | One day (flag) |
| 23 | `FREE_BUILDING` | Master Builders | In each town, one random unbuilt building is constructed for **free**. Only buildings that pass prerequisite checks are eligible. | Permanent (building built) |
| 24 | `WALLS_NO_DAMAGE` | Siege Strike | Arrow towers and keeps deal **0 damage** in all siege battles. | One day (flag) |
| 25 | `CREATURE_POOL_SURGE` | Creature Surge | All unrecruited creature pools in every town grow by **50%**. | Permanent (creatures added) |
| 26 | `ANGELIC_INVASION` | Celestial & Necrotic Summons | Human heroes gain **+2 Angels**; AI heroes gain **+2 Bone Dragons** (if a free army slot exists). | Permanent (creatures added) |

#### Category E: Map & World Effects (7 events)

| # | Enum ID | Display Name | Effect | Duration |
|---|---------|-------------|--------|----------|
| 27 | `DIPLOMACY_DAY` | Day of Peace | All neutral creature groups **join for free** — no combat required. | One day (flag) |
| 28 | `HERO_TELEPORT` | Dimensional Rift | One random hero per player is **teleported** to a random walkable tile (uses `DIMENSION_DOOR` move mode). | Permanent (position changed) |
| 29 | `CHESTS_TO_ARTIFACTS` | Treasure Transmutation | All **treasure chests** on the map are replaced with random **artifacts**. | Permanent (map objects replaced) |
| 30 | `TIER4_MONSTER_SURGE` | Monster Surge | **5–15** Tier 4 monster groups (10–30 units each) spawn at random map locations. | Permanent (monsters placed) |
| 31 | `EARTHQUAKE` | Earthquake | A random **50×50 area** is affected: neutral monsters destroyed, mines neutralized, random town buildings razed. | Permanent (map damage) |
| 32 | `PORTALS_CLOSED` | Portal Shutdown | All monolith teleporters, subterranean gates, and whirlpools are **non-functional**. | One day (flag) |
| 33 | `ROADBLOCKS` | Roadblocks | Magical barriers block many paths across the map. Heroes must find alternative routes. | One day (flag) |

### Implementation Details

- **One-Day Bonuses** (Categories A/B): Applied via `BonusDuration::ONE_DAY` bonuses on each hero, automatically removed at next day's `NewTurn`.
- **Game State Flags** (Categories D/E): Checked via `CGameState::currentDailyEvent` in the relevant game logic (recruitment, battle, movement).
- **Permanent Effects** (Categories C/D/E): State mutations (gold changes, mine ownership, creature pool modifications, map object operations) that persist beyond the event day.
- **RNG**: `CRandomGenerator` seeded with `stageSeed ^ (day * 0x9E3779B9)` for event selection and parameters; `^ heroID` added for per-hero randomness.

### Implementation Files

| File | Role |
|------|------|
| `lib/constants/Enumerations.h` | `EDailyEventType` enum (33 events + `NONE` + `COUNT`) |
| `lib/gameState/CGameState.h` | `currentDailyEvent`, `dailyEventParam` fields |
| `server/processors/NewTurnProcessor.h` | `pickDailyEvent()`, `applyDailyEventBonuses()`, `applyDailyEventImmediate()`, `createDailyEventInfoWindow()` |
| `server/processors/NewTurnProcessor.cpp` | All event logic implementation |
| `server/CGameHandler.cpp` | Flag checks for recruitment ban, free recruitment, diplomacy, portals, walls |
| `server/battles/BattleFlowProcessor.cpp` | `WALLS_NO_DAMAGE` tower damage suppression |
| `server/battles/BattleActionProcessor.cpp` | `SPELL_TARGET_CHAOS` spell target alteration |
| `lib/gameState/CGameState.cpp` | `SPEED_RANDOMIZED` battle speed randomization |
| `client/adventureMap/RoguelikeRulesOverlay.cpp` | Overlay short text for each event |
| `lib/callback/CGameInfoCallback.h/.cpp` | `getCurrentDailyEvent()`, `getDailyEventParam()` public accessors |

---

## First Week Daily Events (Roguelike Mode)

A special subset of Daily Events that only appear during **days 1–5** (the first week). At least **one** First Week event is **guaranteed** to fire by day 5 (forced if none has fired by then). These events replace the normal daily event pool during days 1–5; normal events (the 33 above) only start appearing from **day 6** onwards.

Purpose: make the early game more interesting with interactive choices and strategic trade-offs.

### Event List (9 events)

#### Non-Interactive Events (applied automatically)

| # | Enum ID | Display Name | Effect |
|---|---------|-------------|--------|
| 1 | `FW_GOLD_BONUS` | Royal Subsidy | All players receive **+3,000 gold**. |
| 2 | `FW_FREE_BUILDING` | Master Builders | Each player's first town receives **one random unbuilt building** for free. Only buildings passing `canBuildStructure` checks (`ALLOWED`, `NO_RESOURCES`, or `CANT_BUILD_TODAY`) are eligible. |

#### Interactive Events (Yes/No dialog for human players)

| # | Enum ID | Display Name | Cost | Reward | Duration |
|---|---------|-------------|------|--------|----------|
| 3 | `FW_AI_CEASEFIRE` | Peace Offering | **3,000 gold** | AI cannot attack human heroes or towns for **5 days** | Tracked via `aiCeaseFireUntilDay`; enforced in `moveHero()` |
| 4 | `FW_WANDERING_MERCHANT` | Wandering Merchant | **2,000 gold** | **+2 of every resource** | Immediate |
| 5 | `FW_NO_COMBAT_CHALLENGE` | Pacifist's Wager | Accept challenge | If human initiates **no combat** until day 5, receive **5,000 gold** on day 6 | Tracked via `noCombatChallengeActive/Violated`; reward on day 6 |
| 6 | `FW_NO_MINES_CHALLENGE` | Prospector's Gamble | Accept challenge | If human captures **no mines** until day 5, receive **+5 of every resource** on day 6 | Tracked via `noMinesChallengeActive/Violated`; reward on day 6 |
| 7 | `FW_PORTAL_PEACE` | Portal Warding | **5,000 gold** | AI cannot use monoliths or subterranean gates for **2 weeks** (14 days) | Tracked via `aiPortalBanUntilDay`; enforced in `moveHero()` transit |
| 8 | `FW_MINE_PROTECTION` | Mine Protection Pact | **All wood + all ore** | AI cannot capture human-owned mines for **2 weeks** (14 days) | Tracked via `aiMineBanUntilDay`; enforced in `setOwner()` |
| 9 | `FW_LEAN_TO_VISIT` | Roadside Shelter | **All movement** | **1–5 units** of a random non-gold resource (simulating a Lean-To visit). Reward popup shown after acceptance. | Immediate |

### Selection Logic

- **Days 1–5**: `pickDailyEvent()` draws from the FW pool (9 events) only; normal events are blocked.
- **Day 5 guarantee**: If no FW event has fired by day 5, one is forced (overriding the 20% probability roll).
- **Day 6+**: Normal daily event pool (33 events) is used; FW events no longer appear.
- **Challenge payouts**: On day 6, `checkFirstWeekChallengeRewards()` evaluates `noCombatChallengeActive` and `noMinesChallengeActive`. If not violated, rewards are granted to human players.

### AI Behavior Restrictions

FW events that restrict AI are enforced as **hard server-side blocks** (AI literally cannot perform these actions):

| Restriction | Enforcement Point | Mechanism |
|-------------|-------------------|-----------|
| AI ceasefire | `CGameHandler::moveHero()` | AI hero movement toward human heroes/towns blocked if `day <= aiCeaseFireUntilDay` |
| AI portal ban | `CGameHandler::moveHero()` | AI transit through monoliths/subterranean gates blocked if `day <= aiPortalBanUntilDay` |
| AI mine ban | `CGameHandler::setOwner()` | AI capture of human-owned mines blocked if `day <= aiMineBanUntilDay` |

### Game State Tracking Fields

All fields are in `CGameState` and serialized under `FIRST_WEEK_EVENTS` version:

| Field | Type | Purpose |
|-------|------|---------|
| `firstWeekEventFired` | `bool` | Whether at least one FW event has fired (for day-5 guarantee) |
| `aiCeaseFireUntilDay` | `int32_t` | AI ceasefire expiry day (inclusive) |
| `aiPortalBanUntilDay` | `int32_t` | AI portal ban expiry day (inclusive) |
| `aiMineBanUntilDay` | `int32_t` | AI mine capture ban expiry day (inclusive) |
| `noCombatChallengeActive` | `bool` | Whether the no-combat challenge is active |
| `noCombatChallengeViolated` | `bool` | Whether the human player initiated combat |
| `noMinesChallengeActive` | `bool` | Whether the no-mines challenge is active |
| `noMinesChallengeViolated` | `bool` | Whether the human player captured a mine |

### Implementation Files

| File | Role |
|------|------|
| `lib/constants/Enumerations.h` | 8 `FW_*` values in `EDailyEventType` enum |
| `lib/gameState/CGameState.h` | 8 tracking fields + serialization |
| `lib/serializer/ESerializationVersion.h` | `FIRST_WEEK_EVENTS` version |
| `server/processors/NewTurnProcessor.h` | `isFirstWeekEvent()`, `applyFirstWeekEventNonInteractive()`, `applyFirstWeekEventInteractive()`, `checkFirstWeekChallengeRewards()` |
| `server/processors/NewTurnProcessor.cpp` | FW event logic, dialog callbacks, challenge reward evaluation |
| `server/CGameHandler.cpp` | AI ceasefire/portal ban/mine ban enforcement, combat/mine challenge violation tracking |
| `client/adventureMap/RoguelikeRulesOverlay.cpp` | Overlay short text for FW events |
