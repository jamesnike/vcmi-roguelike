/*
 * CCampaignHandler.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CampaignState.h"

#include "../Point.h"
#include "../filesystem/ResourcePath.h"
#include "../GameLibrary.h"
#include "../entities/faction/CTownHandler.h"
#include "../entities/faction/CTown.h"
#include "../entities/building/CBuilding.h"
#include "../entities/faction/CFaction.h"
#include "../entities/hero/CHeroHandler.h"
#include "../entities/hero/CHero.h"
#include "../entities/hero/CHeroClass.h"
#include "../entities/artifact/CArtHandler.h"
#include "../bonuses/BonusParameters.h"
#include "../texts/CGeneralTextHandler.h"
#include "../mapping/CMapService.h"
#include "../mapping/CMapInfo.h"
#include "../mapping/CMap.h"
#include "../rmg/CMapGenOptions.h"
#include "../rmg/CRmgTemplateStorage.h"
#include "../rmg/CMapGenerator.h"
#include "../mapping/MapFormatSettings.h"
#include "../mapObjects/CGHeroInstance.h"
#include "../mapObjects/CGCreature.h"
#include "../CCreatureHandler.h"
#include "../CSkillHandler.h"
#include "../spells/CSpellHandler.h"
#include "../serializer/JsonDeserializer.h"
#include "../serializer/JsonSerializer.h"
#include "../json/JsonUtils.h"
#include "../CRandomGenerator.h"
#include "../bonuses/Limiters.h"

VCMI_LIB_NAMESPACE_BEGIN

namespace
{
// Six rarity tiers. Values 0-5 fit in int8_t roguelikeRarity.
enum class RoguelikeBonusRarity : int
{
	JUNK      = 0,
	COMMON    = 1,
	UNCOMMON  = 2,
	RARE      = 3,
	EPIC      = 4,
	LEGENDARY = 5,
};

static const std::array<std::string, 6> RARITY_NAMES = {
	"Junk", "Common", "Uncommon", "Rare", "Epic", "Legendary"
};

// 5 difficulty levels × 6 rarity tiers. Rows must sum to 100.
// Higher difficulty → more weight on the right (better rarities).
static const std::array<std::array<int, 6>, 5> rarityWeightsByDifficulty = {{
	{40, 30, 18,  8,  3,  1},  // 0 – Rough
	{25, 28, 25, 14,  6,  2},  // 1 – Normal
	{10, 20, 28, 25, 12,  5},  // 2 – Hard
	{ 2, 10, 20, 30, 25, 13},  // 3 – Expert
	{ 0,  3, 12, 25, 35, 25},  // 4 – Impossible
}};

RoguelikeBonusRarity rollRarity(CRandomGenerator & rng, ui8 difficulty)
{
	const int d = std::clamp<int>(difficulty, 0, 4);
	const auto & w = rarityWeightsByDifficulty[d];
	const int roll = rng.nextInt(0, 99);
	int acc = 0;
	for(int i = 0; i < 6; ++i)
	{
		acc += w[i];
		if(roll < acc)
			return static_cast<RoguelikeBonusRarity>(i);
	}
	return RoguelikeBonusRarity::LEGENDARY;
}

// Artifact price tier for roguelike bonus weighting.
// If the H3 artifact class is Relic, force tier 3 regardless of gold value.
static int artPriceTier(const CArtifact * art)
{
	if(art->aClass == EArtifactClass::ART_RELIC)
		return 3;
	const uint32_t p = art->getPrice();
	if(p <  3000) return 0;
	if(p <  8000) return 1;
	if(p < 15000) return 2;
	return 3;
}

// Returns the base weight for a given artifact tier at a given rarity (0–5).
// Zero means the tier is not allowed at that rarity.
static int artTierWeightAtRarity(int tier, int rarity)
{
	switch(rarity)
	{
		case 1:
			if(tier == 0) return 1;
			break;
		case 2:
			if(tier == 0) return 6;
			if(tier == 1) return 1;
			break;
		case 3:
			if(tier == 0) return 4;
			if(tier == 1) return 3;
			if(tier == 2) return 1;
			break;
		case 4:
			if(tier == 0) return 1;
			if(tier == 1) return 3;
			if(tier == 2) return 3;
			break;
		case 5:
			if(tier == 1) return 2;
			if(tier == 2) return 3;
			if(tier == 3) return 1;
			break;
		default: break;
	}
	return 0;
}

// Category identifiers — each popup shows exactly one bonus per category.
enum class BonusCategory : int
{
	GOLD             = 0,
	WOOD_ORE         = 1,
	RARE_RES         = 2,
	PRIMARY_SKILL    = 3,
	SECONDARY_SKILL  = 4,
	SPELL            = 5,  // only offered once hero has a spellbook (persistent)
	CREATURE         = 6,
	ARTIFACT         = 7,
	BUILDING         = 8,  // faction building with prerequisite awareness
	CREATURE_UPGRADE = 9,  // upgrade an existing creature stack to its upgraded form
	SPELLBOOK        = 10, // gives a spellbook; only at JUNK/COMMON, only if hero lacks one
	HERO_EXPERIENCE  = 11, // raw experience granted to the hero (level-up popup fires at game start)
	EXTRA_HERO       = 12, // LEGENDARY only; spawns a random faction hero each stage; can only appear once
	MOVEMENT_POINTS  = 13, // permanent land movement bonus; value scales with rarity
	MORALE           = 14, // Rare/Epic/Legendary; +1 permanent morale; can appear at most twice per campaign
	LUCK             = 15, // Rare/Epic/Legendary; +1 permanent luck;   can appear at most twice per campaign
	CREATURE_GROWTH  = 16, // +N weekly growth to all tier-T dwellings; stacks additively
	INCOME_GOLD      = 17, // +X% daily gold income (Bresenham daily distribution); stacks additively
	INCOME_WOODORE   = 18, // +X% daily wood, ore AND rare resource income (Bresenham); stacks additively
	INCOME_RARE      = 19, // DEPRECATED — merged into INCOME_WOODORE; kept for old-save compat
	TOWN_CREATURES   = 20, // +N creatures of tier T added to starting town's recruitment pool
	EXTRA_HERO_EXP         = 21, // extra hero gains same exp as main hero; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_BUILD       = 22, // extra hero grants 20% building discount; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_FIXED_CHOICE   = 23, // extra hero: player picks 1 of 5 heroes; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_PRIMARY_SKILL  = 24, // extra hero inherits main hero primary skills; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_SECONDARY_SKILL = 25, // extra hero inherits main hero secondary skills; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_SPELL       = 26, // extra hero inherits main hero campaign-granted spells; once per campaign; requires EXTRA_HERO
	REVEAL_AI_RANGE        = 27, // Rare/Epic/Legendary; reveals AI hero movement range on right-click; once per campaign
	REVEAL_AI_STATS        = 28, // Rare/Epic/Legendary; reveals AI hero primary skills on right-click; once per campaign
	MOVEMENT_CAP           = 29, // Legendary only; raises carry-over movement cap from 4000→5000; once per campaign
	EXTRA_HERO_MOVEMENT    = 30, // extra hero inherits main hero movement bonuses; once per campaign; requires EXTRA_HERO
	CREATURE_DEF_BUFF      = 31, // Junk+; +defense OR +HP for all your tier-T creatures (50/50)
	CREATURE_ATK_BUFF      = 32, // Junk+; +attack OR +damage for all your tier-T creatures (50/50)
	EXTRA_HERO_EXTRA_BUILD = 33, // Epic/Legendary; extra hero grants +1 building/day in starting town; requires EXTRA_HERO_BUILD
	EXTRA_HERO_RECRUIT_DISCOUNT = 34, // Epic/Legendary; extra hero grants 10% recruit cost reduction in starting town; requires EXTRA_HERO_BUILD
	DOUBLE_ATK             = 35, // double hero base Attack; once per campaign
	DOUBLE_DEF             = 36, // double hero base Defense; once per campaign
	DOUBLE_POWER           = 37, // double hero base Spell Power; once per campaign
	DOUBLE_KNOWLEDGE       = 38, // double hero base Knowledge; once per campaign
	DOUBLE_HERO_EXP        = 39, // double hero accumulated experience; once per campaign
	DOUBLE_CREATURE_STACK  = 40, // double one hero creature stack count (player chooses); up to twice per campaign
	DOUBLE_CREATURE_GROWTH = 41, // double creature growth for one tier; once per campaign
	DOUBLE_TOWN_CREATURES  = 42, // double in-town creature count for one tier; once per campaign
	DOUBLE_CREATURE_BUFF   = 43, // double all creature stat buffs for one tier; once per campaign
	DOUBLE_INCOME          = 44, // double gold or resource income percentage; once per campaign
	DOUBLE_STARTING_RESOURCE = 45, // double one starting resource bonus (player chooses); once per campaign
	RETREAT_RECOVERY       = 46, // hero recovers 50% movement & mana when re-hired after surrender/escape; once per campaign
	EXTRA_REWARD_GROUPS    = 47, // Junk/Common; stage after next gets +2 extra opening reward groups; consumed after use
	MONDAY_GOLD_RESERVE   = 48, // +X% of current gold on Monday (after income); trigger count capped by owned town count
	COMPLETION_TICKET     = 49, // +1 completion ticket (cap 2); usable for instant stage victory
	SPELL_SPECIALTY       = 50, // Uncommon+; enhance hero spell specialty; up to twice per campaign
	SKILL_SPECIALTY       = 52, // Uncommon+; enhance hero secondary skill specialty; up to twice per campaign
	BALLISTA_SPECIALTY    = 53, // Uncommon+; enhance ballista for ballista specialists; up to twice per campaign
	DRAGON_DEF_BUFF       = 54, // Epic/Legendary; Azure Dragon +15 DEF & +150 HP; requires AZURE_DRAGON_ONLY; 3%
	DRAGON_ATK_BUFF       = 55, // Epic/Legendary; Azure Dragon +15 ATK & +40 DMG; requires AZURE_DRAGON_ONLY; 3%
	COUNT                  = 56,
};

// Buildings eligible per rarity tier.
// Each entry is a list of BuildingID Type values to consider at that tier.
// Prerequisites are checked at runtime; this is just the candidate set.
// Each entry lists buildings NEWLY UNLOCKED at that rarity tier.
// At runtime the candidates are CUMULATIVE: rolling rarity R includes all tiers 0..R.
// Fort is omitted because it is always treated as pre-built (see alreadyBuilt baseline).
// DWELL_LVL_1 and DWELL_LVL_2 are omitted because the game starts with them already built
// (same as Fort); they ARE added to alreadyBuilt so upgrade prerequisites resolve correctly.
// Tavern/Marketplace/Resource Silo are omitted from COMMON because they are already in JUNK
// (Tavern is also in the alreadyBuilt baseline and would always be filtered out anyway).
static const std::array<std::vector<BuildingIDBase::Type>, 6> BUILDING_CANDIDATES = {{
	// JUNK (0) – basic economy
	{BuildingIDBase::MARKETPLACE, BuildingIDBase::BLACKSMITH, BuildingIDBase::RESOURCE_SILO},
	// COMMON (1) – first mage guild (tier-1/2 dwellings are pre-built; omitted)
	{BuildingIDBase::MAGES_GUILD_1},
	// UNCOMMON (2) – town hall, guild 2, tier-3/4 dwellings + tier-1/2 upgrades
	{BuildingIDBase::TOWN_HALL, BuildingIDBase::MAGES_GUILD_2,
	 BuildingIDBase::DWELL_LVL_3, BuildingIDBase::DWELL_LVL_4, BuildingIDBase::DWELL_LVL_1_UP,
	 BuildingIDBase::DWELL_LVL_2_UP, BuildingIDBase::SPECIAL_1, BuildingIDBase::SPECIAL_2},
	// RARE (3) – citadel, city hall, guild 3/4, tier-5 dwellings + tier-3 upgrade
	{BuildingIDBase::CITADEL, BuildingIDBase::CITY_HALL, BuildingIDBase::MAGES_GUILD_3,
	 BuildingIDBase::MAGES_GUILD_4, BuildingIDBase::DWELL_LVL_5, BuildingIDBase::DWELL_LVL_3_UP,
	 BuildingIDBase::SPECIAL_3},
	// EPIC (4) – late game
	{BuildingIDBase::CASTLE, BuildingIDBase::MAGES_GUILD_5, BuildingIDBase::DWELL_LVL_6,
	 BuildingIDBase::DWELL_LVL_4_UP, BuildingIDBase::DWELL_LVL_5_UP, BuildingIDBase::SPECIAL_4},
	// LEGENDARY (5) – endgame
	{BuildingIDBase::CAPITOL, BuildingIDBase::DWELL_LVL_7, BuildingIDBase::DWELL_LVL_6_UP,
	 BuildingIDBase::DWELL_LVL_7_UP},
}};

// Value tables indexed by rarity 0-5.
// Gold (base; stage scaling added separately).
static const std::array<int32_t, 6> GOLD_BY_RARITY    = {300, 400, 600, 800, 1200, 1800};
// One of wood OR ore (chosen randomly). Each entry is {min, max} inclusive.
static const std::array<std::pair<int32_t,int32_t>, 6> WOODORE_BY_RARITY = {{
	{3,6}, {5,8}, {7,10}, {9,13}, {11,15}, {13,17}
}};
// One rare resource (mercury/sulfur/crystal/gems, chosen randomly). Each entry is {min, max} inclusive.
static const std::array<std::pair<int32_t,int32_t>, 6> RARERES_BY_RARITY = {{
	{2,4}, {4,6}, {6,8}, {8,9}, {9,11}, {11,13}
}};
// Primary skill bonus (+N to one stat). 0 = does not appear at that rarity.
static const std::array<int32_t, 6> PRIM_BY_RARITY    = {  0,   0,    1,    1,    2,    3};
// (MASTERY_BY_RARITY removed — secondary skill mastery is now determined by bonus type, not rarity.)
// Creature bonus options per rarity.
// Each rarity has 1 or 2 options {minAmt, maxAmt, tier}; one is chosen at random (50/50).
// Tier is 1-indexed (1=lowest, 7=highest).
struct CreatureOption { int minAmt, maxAmt, tier; };
static const std::array<std::vector<CreatureOption>, 6> CREATURE_OPTS = {{
	// Junk:      Tier-1  OR  Tier-2
	{{ {8, 12, 1}, {3, 5, 2} }},
	// Common:    Tier-1  OR  Tier-2  OR  Tier-3
	{{ {13, 20, 1}, {4, 7, 2}, {2, 4, 3} }},
	// Uncommon:  Tier-2  OR  Tier-3  OR  Tier-4
	{{ {10, 15, 2}, {4, 7, 3}, {2, 4, 4} }},
	// Rare:      Tier-3  OR  Tier-4  OR  Tier-5
	{{ {8, 12, 3}, {4, 6, 4}, {2, 4, 5} }},
	// Epic:      Tier-4  OR  Tier-5  OR  Tier-6
	{{ {6, 10, 4}, {4, 6, 5}, {2, 3, 6} }},
	// Legendary: Tier-5  OR  Tier-6  OR  Tier-7
	{{ {5, 8, 5}, {3, 5, 6}, {1, 1, 7} }},
}};
// Hero experience granted per rarity. 0 = does not appear at that rarity.
static const std::array<std::pair<TExpType,TExpType>, 6> EXP_BY_RARITY = {{
	{150,  250},  // Junk
	{250,  350},  // Common
	{300,  400},  // Uncommon
	{400,  500},  // Rare
	{500,  600},  // Epic
	{600,  700},  // Legendary
}};
// Land movement bonus granted per rarity (permanent, stacks across stages).
static const std::array<int32_t, 6>  MOVE_BY_RARITY   = {50, 75, 100, 125, 150, 175};

// Creature growth bonus options per rarity.
// Each rarity has 1–3 options {amount, tier}; one is chosen at random.
// Tier is 1-indexed (1=cheapest, 7=most expensive).
// Growth is a flat weekly bonus to all player-owned dwellings of that tier.
struct GrowthOption { int amount; int tier; };
static const std::array<std::vector<GrowthOption>, 6> GROWTH_OPTS = {{
	// Junk:       +8/wk Tier 1  OR  +4/wk Tier 2
	{{ {8, 1}, {4, 2} }},
	// Common:     +14/wk Tier 1  OR  +8/wk Tier 2  OR  +4/wk Tier 3
	{{ {14, 1}, {8, 2}, {4, 3} }},
	// Uncommon:   +20/wk Tier 1  OR  +12/wk Tier 2  OR  +8/wk Tier 3  OR  +4/wk Tier 4
	{{ {20, 1}, {12, 2}, {8, 3}, {4, 4} }},
	// Rare:       +15/wk Tier 2  OR  +10/wk Tier 3  OR  +6/wk Tier 4  OR  +4/wk Tier 5
	{{ {15, 2}, {10, 3}, {6, 4}, {4, 5} }},
	// Epic:       +12/wk Tier 3  OR  +9/wk Tier 4  OR  +6/wk Tier 5  OR  +3/wk Tier 6
	{{ {12, 3}, {9, 4}, {6, 5}, {3, 6} }},
	// Legendary:  +8/wk Tier 5  OR  +5/wk Tier 6  OR  +2/wk Tier 7
	{{ {8, 5}, {5, 6}, {2, 7} }},
}};

// Daily income percentage bonus per rarity (Junk … Legendary).
// Applied via Bresenham integer distribution so fractional per-day values
// accumulate correctly without storing carry state.
// Gold: small % on a large daily value → stable bonus even at low stages.
static const std::array<int32_t, 6> INCOME_GOLD_PCT    = {15, 20, 25, 30, 35, 40}; // deci-percent: 15 = 1.5%
// Wood, Ore & Rare resources: each resource independently boosted.
// Higher % needed because typical income is 1-3/day per mine.
static const std::array<int32_t, 6> INCOME_WOODORE_PCT = {30, 40, 50, 60, 80, 100}; // deci-percent: 30 = 3%

// Monday Gold Reserve: percentage of current gold added on Monday (after income).
// Trigger count capped by owned town count; stacks additively across picks.
static const std::array<int32_t, 6> MONDAY_GOLD_RESERVE_PCT = {8, 10, 12, 14, 16, 18};

// Town starting creature bonus options per rarity.
// Each rarity has 2–4 options {minAmt, maxAmt, tier}; one is chosen at random.
// Tier is 1-indexed. The amount is added directly to the starting town's recruitment pool.
struct TownCreatureOption { int minAmt; int maxAmt; int tier; };
static const std::array<std::vector<TownCreatureOption>, 6> TOWN_CREATURE_OPTS = {{
	// Junk:      Tier 1  OR  Tier 2
	{{ {4, 6, 1}, {2, 3, 2} }},
	// Common:    Tier 1  OR  Tier 2  OR  Tier 3
	{{ {6, 9, 1}, {4, 6, 2}, {2, 3, 3} }},
	// Uncommon:  Tier 1  OR  Tier 2  OR  Tier 3  OR  Tier 4
	{{ {8, 12, 1}, {5, 9, 2}, {4, 6, 3}, {2, 3, 4} }},
	// Rare:      Tier 2  OR  Tier 3  OR  Tier 4  OR  Tier 5
	{{ {8, 12, 2}, {5, 8, 3}, {4, 6, 4}, {2, 3, 5} }},
	// Epic:      Tier 3  OR  Tier 4  OR  Tier 5  OR  Tier 6
	{{ {7, 11, 3}, {6, 9, 4}, {3, 5, 5}, {1, 3, 6} }},
	// Legendary: Tier 5  OR  Tier 6  OR  Tier 7
	{{ {4, 7, 5}, {2, 4, 6}, {1, 1, 7} }},
}};

// Creature defensive buff options per rarity.
// Each option has {tier, defense, hp}; at generation time a 50% coin flip
// zeroes out one of the two stats so only +def OR +hp is granted.
// Common = Tier 1–3, Uncommon = Tier 1–4, Rare = Tier 2–5, Epic = Tier 3–6, Legendary = Tier 4–7.
struct CreatureDefBuffOption { int tier; int defense; int hp; };
static const std::array<std::vector<CreatureDefBuffOption>, 6> CREATURE_DEF_BUFF_OPTS = {{
	// Junk
	{{ {1,1,1} }},
	// Common
	{{ {1,1,1}, {2,1,2}, {3,1,4} }},
	// Uncommon
	{{ {1,2,1}, {2,1,3}, {3,2,5}, {4,2,6} }},
	// Rare
	{{ {2,2,3}, {3,2,5}, {4,3,8}, {5,3,12} }},
	// Epic
	{{ {3,2,6}, {4,3,8}, {5,4,12}, {6,5,16} }},
	// Legendary
	{{ {4,4,9}, {5,5,13}, {6,6,18}, {7,10,50} }},
}};

// Creature offensive buff options per rarity.
// Each option has {tier, attack, damage}; at generation time a 50% coin flip
// zeroes out one of the two stats so only +atk OR +dmg is granted.
// Common = Tier 1–3, Uncommon = Tier 1–4, Rare = Tier 2–5, Epic = Tier 3–6, Legendary = Tier 4–7.
struct CreatureAtkBuffOption { int tier; int attack; int damage; };
static const std::array<std::vector<CreatureAtkBuffOption>, 6> CREATURE_ATK_BUFF_OPTS = {{
	// Junk
	{{ {1,1,1} }},
	// Common
	{{ {1,1,1}, {2,1,2}, {3,1,3} }},
	// Uncommon
	{{ {1,2,1}, {2,1,3}, {3,2,4}, {4,2,5} }},
	// Rare
	{{ {2,2,3}, {3,2,5}, {4,3,6}, {5,3,7} }},
	// Epic
	{{ {3,2,6}, {4,3,7}, {5,4,8}, {6,5,9} }},
	// Legendary
	{{ {4,4,9}, {5,5,10}, {6,6,11}, {7,10,25} }},
}};

// Per-category inclusion probability (0–100) for the main-pass shuffle pool.
// Each category is independently rolled before the shuffle; only categories that pass
// their roll enter the pool. This controls how often each category appears as an option.
// Conditional categories (SPELL, ARTIFACT, BUILDING, CREATURE_UPGRADE, SPELLBOOK) still
// go through their own nullopt logic in buildBonus on top of this roll.
// Order must match BonusCategory enum: GOLD=0 … HERO_EXPERIENCE=11.
static const std::array<int, static_cast<int>(BonusCategory::COUNT)> CATEGORY_INCLUDE_PROB = {
	65, // GOLD
	55, // WOOD_ORE
	55, // RARE_RES
	30, // PRIMARY_SKILL
	30, // SECONDARY_SKILL
	75, // SPELL          (also requires spellbook via buildBonus nullopt)
	65, // CREATURE
	60, // ARTIFACT       (per-rarity effective rates: J=40% C=36% U=24% R=16% E=8% L=4%)
	15, // BUILDING       (per-rarity effective rates handled inside buildBonus: Uncommon=6% Rare=8% Epic=10% Legendary=12%)
	10, // CREATURE_UPGRADE (also requires upgradeable army creature via buildBonus nullopt)
	75, // SPELLBOOK      (also requires no spellbook + rarity ≤ Common via buildBonus nullopt)
	50, // HERO_EXPERIENCE
	10, // EXTRA_HERO     (very rare; LEGENDARY only; blocked if already chosen once)
	15, // MOVEMENT_POINTS
	6,  // MORALE         (very rare; Rare/Epic/Legendary; blocked after chosen twice)
	6,  // LUCK           (very rare; Rare/Epic/Legendary; blocked after chosen twice)
	25, // CREATURE_GROWTH (25 % chance; always valid when dwellings exist)
	 5, // INCOME_GOLD    ( 5 % chance; daily gold income percentage bonus)
	 6, // INCOME_WOODORE ( 6 % chance; daily wood, ore & rare resource income percentage bonus)
	 0, // INCOME_RARE    (DEPRECATED — merged into INCOME_WOODORE; kept at 0 for index compat)
	15, // TOWN_CREATURES (15 % chance; +N creatures of tier T in starting town recruitment pool)
	10, // EXTRA_HERO_EXP         (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	10, // EXTRA_HERO_BUILD       (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	10, // EXTRA_HERO_FIXED_CHOICE   (10 % chance; Epic/Legendary; requires EXTRA_HERO; once per campaign)
	10, // EXTRA_HERO_PRIMARY_SKILL  (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	10, // EXTRA_HERO_SECONDARY_SKILL (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	10, // EXTRA_HERO_SPELL (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	10, // REVEAL_AI_RANGE  (10 % chance; Rare/Epic/Legendary; once per campaign)
	10, // REVEAL_AI_STATS  (10 % chance; Rare/Epic/Legendary; once per campaign)
	 5, // MOVEMENT_CAP    ( 5 % chance; LEGENDARY only; once per campaign; raises carry-over cap 4000→5000)
	10, // EXTRA_HERO_MOVEMENT (10 % chance; LEGENDARY only; requires EXTRA_HERO; once per campaign)
	 8, // CREATURE_DEF_BUFF  ( 8 % chance; Common+; +defense OR +HP for all your tier-T creatures)
	 8, // CREATURE_ATK_BUFF  ( 8 % chance; Common+; +attack OR +damage for all your tier-T creatures)
	10, // EXTRA_HERO_EXTRA_BUILD (10 % chance; Epic/Legendary; requires EXTRA_HERO_BUILD; once per campaign)
	10, // EXTRA_HERO_RECRUIT_DISCOUNT (10 % chance; Epic/Legendary; requires EXTRA_HERO_BUILD; once per campaign)
	 6, // DOUBLE_ATK             (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_DEF             (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_POWER           (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_KNOWLEDGE       (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_HERO_EXP        (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_CREATURE_STACK  (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_CREATURE_GROWTH (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_TOWN_CREATURES  (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_CREATURE_BUFF   (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_INCOME          (per-rarity: 1/2/3/4/5/6 %; once per campaign)
	 6, // DOUBLE_STARTING_RESOURCE (per-rarity: same as other doubling bonuses; once per campaign)
	 3, // RETREAT_RECOVERY       ( 3 % chance; once per campaign; hero recovers 50% move/mana on same-day re-hire)
	10, // EXTRA_REWARD_GROUPS   (10 % chance; Junk/Common; stage after next gets +2 opening reward groups; consumed after use)
	 6, // MONDAY_GOLD_RESERVE   ( 6 % chance; +X% of current gold on Monday; capped by town count)
	 2, // COMPLETION_TICKET    ( 2 % chance; +1 completion ticket capped at 2; all rarities)
	 2, // SPELL_SPECIALTY     ( 2 % chance; Uncommon+; enhance hero spell specialty; up to twice per campaign)
	 2, // SKILL_SPECIALTY    ( 2 % chance; Uncommon+; enhance hero secondary skill specialty; up to twice per campaign)
	 2, // BALLISTA_SPECIALTY ( 2 % chance; Uncommon+; enhance ballista for ballista specialists; up to twice per campaign)
	20, // DRAGON_DEF_BUFF   (20 % chance; Epic/Legendary; Azure Dragon +15 DEF & +150 HP; requires AZURE_DRAGON_ONLY)
	20, // DRAGON_ATK_BUFF   (20 % chance; Epic/Legendary; Azure Dragon +15 ATK & +40 DMG; requires AZURE_DRAGON_ONLY)
};

// Per-rarity inclusion probability for doubling bonuses (Junk…Legendary), in per-mille (‰).
// 5 = 0.5%.  Rolled against rng.nextInt(0, 999).
static const std::array<int, 6> DOUBLE_BONUS_PROB_BY_RARITY_PERMILLE = {5, 5, 5, 5, 5, 5};

// Affinity weight categories — used to index roguelikeAffinityWeights in CampaignState.
static constexpr int AFFINITY_CAT_PRIMARY_SKILL     = 0;
static constexpr int AFFINITY_CAT_CREATURE_GROWTH   = 1;
static constexpr int AFFINITY_CAT_TOWN_CREATURES    = 2;
static constexpr int AFFINITY_CAT_CREATURE_STAT_BUFF = 3;
static constexpr int AFFINITY_CAT_CREATURE          = 4;

static constexpr int AFFINITY_BASE = 100; // default weight when no history exists

// Per-rarity affinity parameters (indexed by RoguelikeBonusRarity 0-5: Junk…Legendary).
// Lower rarity → stronger effect, helping weaker players lock in preferred sub-options.
//                                     Junk  Common  Uncommon  Rare  Epic  Legendary
static const std::array<int, 6> AFFINITY_BOOST = { 18,   15,     12,   10,    7,    4 }; // added when chosen
static const std::array<int, 6> AFFINITY_DECAY = {  8,    7,      6,    5,    3,    2 }; // subtracted when skipped
static const std::array<int, 6> AFFINITY_MAX   = {160,  150,    140,  130,  120,  115 }; // ceiling per update
static const std::array<int, 6> AFFINITY_MIN   = { 55,   60,     65,   70,   75,   80 }; // floor per update

// Non-removing weighted random selection by index.
// getWeight(i) returns the integer weight for index i (higher = more likely).
template<typename Fn>
int weightedRandomIndex(CRandomGenerator & rng, int count, Fn getWeight)
{
	int total = 0;
	for(int i = 0; i < count; ++i)
		total += getWeight(i);
	if(total <= 0)
		return rng.nextInt(0, count - 1);
	int roll = rng.nextInt(0, total - 1);
	int acc = 0;
	for(int i = 0; i < count; ++i)
	{
		acc += getWeight(i);
		if(roll < acc)
			return i;
	}
	return count - 1;
}

// Extract the affinity category and sub-option ID from a bonus, if it belongs
// to one of the tracked categories. Returns nullopt for all other types.
std::optional<std::pair<int, int>> extractAffinityKey(const CampaignBonus & bonus)
{
	switch(bonus.getType())
	{
		case CampaignBonusType::PRIMARY_SKILL:
		{
			const auto & val = bonus.getValue<CampaignBonusPrimarySkill>();
			for(int i = 0; i < 4; ++i)
				if(val.amounts[i] > 0)
					return std::make_pair(AFFINITY_CAT_PRIMARY_SKILL, i);
			return std::nullopt;
		}
		case CampaignBonusType::CREATURE_GROWTH:
		{
			const auto & val = bonus.getValue<CampaignBonusCreatureGrowth>();
			return std::make_pair(AFFINITY_CAT_CREATURE_GROWTH, val.tier);
		}
		case CampaignBonusType::TOWN_CREATURES:
		{
			const auto & val = bonus.getValue<CampaignBonusTownCreatures>();
			return std::make_pair(AFFINITY_CAT_TOWN_CREATURES, val.tier);
		}
		case CampaignBonusType::CREATURE_DEF_BUFF:
		{
			const auto & val = bonus.getValue<CampaignBonusCreatureDefBuff>();
			return std::make_pair(AFFINITY_CAT_CREATURE_STAT_BUFF, val.tier);
		}
		case CampaignBonusType::CREATURE_ATK_BUFF:
		{
			const auto & val = bonus.getValue<CampaignBonusCreatureAtkBuff>();
			return std::make_pair(AFFINITY_CAT_CREATURE_STAT_BUFF, val.tier);
		}
		case CampaignBonusType::MONSTER:
		{
			const auto & val = bonus.getValue<CampaignBonusCreatures>();
			return std::make_pair(AFFINITY_CAT_CREATURE, val.creature.getNum());
		}
		default:
			return std::nullopt;
	}
}

// Weighted pick without replacement from a pool (pool must be non-empty).
// getWeight(item) returns the integer weight for each item (higher = more likely).
template<typename T, typename Fn>
T weightedPickRemove(CRandomGenerator & rng, std::vector<T> & pool, Fn getWeight)
{
	int total = 0;
	std::vector<int> weights;
	weights.reserve(pool.size());
	for(const auto & item : pool)
	{
		int w = getWeight(item);
		weights.push_back(w);
		total += w;
	}
	int roll = rng.nextInt(0, total - 1);
	int acc = 0;
	for(size_t i = 0; i < pool.size(); ++i)
	{
		acc += weights[i];
		if(roll < acc)
		{
			T result = pool[i];
			pool.erase(pool.begin() + static_cast<int>(i));
			return result;
		}
	}
	T result = pool.back();
	pool.pop_back();
	return result;
}

static const std::array<const char *, 5> AFFINITY_CAT_NAMES = {"PRIMARY_SKILL", "CREATURE_GROWTH", "TOWN_CREATURES", "CREATURE_STAT_BUFF", "CREATURE"};
static const std::array<const char *, 4> PRIMARY_STAT_NAMES = {"ATK", "DEF", "SP", "KN"};

// Returns (spellId, specialtyKind) if the hero has a spell specialty.
// kind 0 = damage (SPECIAL_SPELL_LEV / SPECIFIC_SPELL_DAMAGE)
// kind 1 = peculiar buff/debuff (SPECIAL_PECULIAR_ENCHANT)
// kind 2 = add-value buff/debuff (SPECIAL_ADD_VALUE_ENCHANT)
static std::optional<std::tuple<SpellID, int, int>> detectSpellSpecialty(const CHero * hero)
{
	static const std::array<BonusType, 4> SPELL_SPECIALTY_TYPES = {
		BonusType::SPECIAL_SPELL_LEV,
		BonusType::SPECIFIC_SPELL_DAMAGE,
		BonusType::SPECIAL_PECULIAR_ENCHANT,
		BonusType::SPECIAL_ADD_VALUE_ENCHANT,
	};
	for(const auto & bonus : hero->specialty)
	{
		for(int i = 0; i < static_cast<int>(SPELL_SPECIALTY_TYPES.size()); ++i)
		{
			if(bonus->type == SPELL_SPECIALTY_TYPES[i])
			{
				SpellID spellId = bonus->subtype.as<SpellID>();
				int kind = (i <= 1) ? 0 : (i == 2 ? 1 : 2);
				int existingAddInfo = (bonus->parameters) ? static_cast<int>(bonus->parameters->toNumber()) : 0;
				return std::make_tuple(spellId, kind, existingAddInfo);
			}
		}
	}
	return std::nullopt;
}

// Returns (skill, expertVal) if the hero has a secondary skill specialty.
// Matches hero specialty bonuses against each skill's specialtyTargetBonuses.
static std::optional<std::pair<SecondarySkill, int>> detectSecondarySkillSpecialty(const CHero * hero)
{
	for(size_t i = 0; i < LIBRARY->skillh->objects.size(); ++i)
	{
		const auto & skillPtr = LIBRARY->skillh->objects[i];
		if(skillPtr->specialtyTargetBonuses.empty())
			continue;
		for(const auto & targetBonus : skillPtr->specialtyTargetBonuses)
		{
			for(const auto & heroBonus : hero->specialty)
			{
				if(heroBonus->type == targetBonus->type
					&& heroBonus->subtype == targetBonus->subtype)
				{
					int expertVal = 0;
					const auto & expertEffects = skillPtr->at(3).effects; // mastery 3 = Expert
					for(const auto & eff : expertEffects)
						if(eff->type == targetBonus->type && eff->subtype == targetBonus->subtype)
							expertVal = eff->val;
					return std::make_pair(SecondarySkill(static_cast<int>(i)), expertVal);
				}
			}
		}
	}
	return std::nullopt;
}

static bool detectBallistaSpecialty(const CHero * hero)
{
	for(const auto & bonus : hero->specialty)
	{
		const auto * creatureLimiter = dynamic_cast<const CCreatureTypeLimiter *>(bonus->limiter.get());
		if(creatureLimiter && creatureLimiter->creatureID == CreatureID::BALLISTA)
			return true;
	}
	return false;
}

static constexpr int REFRESH_POOL_ROUNDS = 20; // pool groups per original group rarity

void buildRoguelikeBonuses(const CampaignState & state, CampaignScenarioID scenarioId, CampaignTravel & travelOut)
{
	const auto strongestHero = HeroTypeID::CAMP_STRONGEST;
	const int  stage = scenarioId.getNum();
	auto & rng = CRandomGenerator::getDefault();

	// Log current affinity weights entering this stage's bonus generation.
	{
		const auto & affinityWeights = state.getAffinityWeights();
		bool hasAny = false;
		for(int c = 0; c <= 4; ++c)
		{
			auto catIt = affinityWeights.find(c);
			if(catIt != affinityWeights.end())
				for(const auto & [sub, w] : catIt->second)
					if(w != AFFINITY_BASE) { hasAny = true; break; }
		}
		if(hasAny)
		{
			logGlobal->info("Roguelike AFFINITY state entering stage %d:", stage);
			for(int c = 0; c <= 4; ++c)
			{
				auto catIt = affinityWeights.find(c);
				if(catIt == affinityWeights.end())
					continue;
				std::string line = "  " + std::string(AFFINITY_CAT_NAMES[c]) + ": ";
				bool any = false;
				for(const auto & [sub, w] : catIt->second)
				{
					if(w == AFFINITY_BASE)
						continue;
					if(c == AFFINITY_CAT_PRIMARY_SKILL && sub >= 0 && sub < 4)
						line += PRIMARY_STAT_NAMES[sub] + std::string("=") + std::to_string(w) + " ";
					else if(c == AFFINITY_CAT_CREATURE)
					{
						const auto * cr = CreatureID(sub).toCreature();
						line += (cr ? cr->getNameSingularTranslated() : ("cid" + std::to_string(sub))) + "=" + std::to_string(w) + " ";
					}
					else
						line += "tier" + std::to_string(sub) + "=" + std::to_string(w) + " ";
					any = true;
				}
				if(any) logGlobal->info("%s", line);
			}
		}
		else
		{
			logGlobal->info("Roguelike AFFINITY state entering stage %d: all weights at baseline (%d)", stage, AFFINITY_BASE);
		}
	}

	// Determine difficulty for the rarity distribution.
	// Stage 0 has no previous stage, so rarity is fixed at Impossible (difficulty 4)
	// to give the player strong early rewards as a kickstart.
	// Boss stage: rarity is fixed at Queen (difficulty 3) regardless of previous stage.
	// Later stages use the difficulty of the just-completed previous stage.
	const bool isBossNow = CampaignState::isBossStage(CampaignScenarioID(stage));
	ui8 previousDifficulty = 4; // Impossible
	if(isBossNow)
	{
		previousDifficulty = 3; // Queen — fixed rarity for boss prep
	}
	else if(stage > 0)
	{
		CampaignScenarioID prev(stage - 1);
		previousDifficulty = state.getScenarioDifficulty(prev).value_or(state.scenario(prev).difficulty);
	}

	// Bonus group count: normally 5. Boss stage always gets 8 groups for extra preparation.
	// Low previous-stage difficulty gives extra popups as a comeback mechanic:
	//   Pawn  (0): 30% → +2 extra, else 50% → +1 extra
	//   Knight(1): 60% → +1 extra
	//   Rook  (2): 30% → +1 extra
	int groupCount = 5;
	if(isBossNow)
	{
		groupCount = 8;
	}
	else if(stage > 0)
	{
		if(previousDifficulty == 0)
		{
			const int roll = rng.nextInt(0, 99);
			if(roll < 30)
				groupCount = 7;
			else if(roll < 80)
				groupCount = 6;
		}
		else if(previousDifficulty == 1)
		{
			if(rng.nextInt(0, 99) < 60)
				groupCount = 6;
		}
		else if(previousDifficulty == 2)
		{
			if(rng.nextInt(0, 99) < 30)
				groupCount = 6;
		}
	}

	// EXTRA_REWARD_GROUPS persistent bonus: add extra groups only when delayStages == 0.
	for(const auto & pb : state.getPersistentBonuses())
	{
		if(pb.getType() == CampaignBonusType::EXTRA_REWARD_GROUPS)
		{
			const auto & erg = pb.getValue<CampaignBonusExtraRewardGroups>();
			if(erg.delayStages > 0)
			{
				logGlobal->info("Roguelike EXTRA_REWARD_GROUPS: %d groups delayed (%d stages remaining)", erg.groups, erg.delayStages);
				continue;
			}
			groupCount += erg.groups;
			logGlobal->info("Roguelike EXTRA_REWARD_GROUPS: adding %d extra groups (total=%d)", erg.groups, groupCount);
		}
	}

	// Roll one rarity per popup group.
	std::vector<RoguelikeBonusRarity> groupRarities;
	groupRarities.reserve(groupCount);
	for(int i = 0; i < groupCount; ++i)
		groupRarities.push_back(rollRarity(rng, previousDifficulty));

	// Stage 0 has no previous victory difficulty as reference, so guarantee
	// at least one Legendary group to give the player a meaningful early reward.
	if(stage == 0)
	{
		bool hasLegendary = std::any_of(groupRarities.begin(), groupRarities.end(),
			[](RoguelikeBonusRarity r){ return r == RoguelikeBonusRarity::LEGENDARY; });
		if(!hasLegendary)
		{
			int idx = rng.nextInt(0, groupCount - 1);
			groupRarities[idx] = RoguelikeBonusRarity::LEGENDARY;
			logGlobal->info("Roguelike stage 0: no Legendary rolled; forced popup %d to Legendary", idx + 1);
		}
	}

	{
		std::string rarityLog;
		for(int i = 0; i < groupCount; ++i)
		{
			if(i) rarityLog += ' ';
			rarityLog += "popup" + std::to_string(i + 1) + "=" + RARITY_NAMES[static_cast<int>(groupRarities[i])];
		}
		logGlobal->info("Roguelike bonus rarities (stage=%d prevDiff=%d groups=%d): %s",
			stage, static_cast<int>(previousDifficulty), groupCount, rarityLog);
	}

	// ---------- Affinity data ----------
	const bool  draftLocked   = state.isDraftLocked();
	const FactionID lockedFaction = draftLocked ? state.getLockedFaction() : FactionID::RANDOM;
	const HeroTypeID lockedHero   = draftLocked ? state.getLockedHero()    : HeroTypeID::RANDOM;

	// Set of creatures belonging to the player's chosen faction (for 3× creature weight).
	std::set<CreatureID> factionCreatures;
	if(lockedFaction.isValid())
	{
		const auto * faction = lockedFaction.toFaction();
		if(faction && faction->town)
			for(const auto & tierList : faction->town->creatures)
				for(const auto & cid : tierList)
					factionCreatures.insert(cid);
	}

	// Hero's specialty creature(s) — always eligible for CREATURE bonus even if native.
	std::set<CreatureID> specialtyCreatures;
	if(lockedHero.hasValue())
	{
		const auto * hero = lockedHero.toHeroType();
		if(hero)
		{
			for(const auto & bonus : hero->specialty)
			{
				const auto * cl = dynamic_cast<const CCreatureTypeLimiter *>(bonus->limiter.get());
				if(!cl) continue;
				specialtyCreatures.insert(cl->creatureID);
				const auto * cr = cl->creatureID.toCreature();
				if(cr)
					for(const auto & upg : cr->upgrades)
						specialtyCreatures.insert(upg);
			}
		}
		if(!specialtyCreatures.empty())
			logGlobal->info("Roguelike CREATURE bonus: hero specialty creatures eligible regardless of faction");
	}

	// Secondary skills that the hero's class gains most frequently (secSkillProbability >= 70).
	// Pathfinding is always favored because roguelike stages use mixed-terrain RMG maps
	// and the hero often starts with off-faction creatures that suffer terrain penalties.
	std::set<SecondarySkill> favoredSkills;
	favoredSkills.insert(SecondarySkill::PATHFINDING);
	if(lockedHero.hasValue())
	{
		const auto * hero = lockedHero.toHeroType();
		if(hero && hero->heroClass)
			for(const auto & [skill, prob] : hero->heroClass->secSkillProbability)
				if(prob >= 70)
					favoredSkills.insert(skill);
	}

	// ---------- Shared pools (consumed without replacement across all 4 popups) ----------
	std::vector<SecondarySkill> skillsPool;
	for(const auto & skill : LIBRARY->skillh->objects)
	{
		// Roguelike maps are always waterless, so Navigation is useless.
		if(skill->getId() == SecondarySkill::NAVIGATION)
			continue;
		skillsPool.push_back(skill->getId());
	}

	// Collect spells already granted by persistent bonuses so we never offer them again.
	std::set<SpellID> alreadyKnownSpells;
	for(const auto & pb : state.getPersistentBonuses())
		if(pb.getType() == CampaignBonusType::SPELL)
			alreadyKnownSpells.insert(pb.getValue<CampaignBonusSpell>().spell);

	// Also exclude spells the hero starts with innately (e.g. from spell specialty).
	if(lockedHero.hasValue())
	{
		const auto * hero = lockedHero.toHeroType();
		if(hero)
			for(const auto & spellId : hero->spells)
				alreadyKnownSpells.insert(spellId);
	}

	if(!alreadyKnownSpells.empty())
	{
		std::string excluded;
		for(const auto & s : alreadyKnownSpells)
			excluded += std::to_string(s.getNum()) + " ";
		logGlobal->info("Roguelike spell pool (stage={}): excluding already-known spells [{}]", stage, excluded);
	}

	std::vector<SpellID> spellsPool;
	for(const auto & spell : LIBRARY->spellh->objects)
	{
		if(spell->isCreatureAbility() || spell->isSpecial())
			continue;
		if(spell->getLevel() < 1)
			continue;
		// Titan's Lightning Bolt is granted by the combo artifact Titan's Thunder;
		// it should never appear as a standalone spell bonus.
		if(spell->getId() == SpellID::TITANS_LIGHTNING_BOLT)
			continue;
		if(spell->getId() == SpellID(0) || spell->getId() == SpellID(1))
			continue;
		if(!alreadyKnownSpells.count(spell->getId()))
			spellsPool.push_back(spell->getId());
	}

	const bool rangedOnly = state.hasBuiltInRule(RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY);
	const bool meleeOnly  = state.hasBuiltInRule(RoguelikeBuiltInRuleType::NO_RANGED_SPEED_BONUS);
	const bool creatureTypeRestricted = rangedOnly || meleeOnly;

	std::vector<CreatureID> creaturesPool;
	for(const auto & creature : LIBRARY->creh->objects)
	{
		if(!creature)
			continue;
		if(creature->warMachine != ArtifactID::NONE)
			continue;
		const bool isShooter = creature->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER);
		if(rangedOnly && !isShooter)
			continue;
		if(meleeOnly && isShooter)
			continue;
		creaturesPool.push_back(creature->getId());
	}

	// Tiers that have at least one eligible creature in the player's faction (for tier-based filtering).
	std::set<int> eligibleFactionTiers;
	if(creatureTypeRestricted && lockedFaction.isValid())
	{
		const auto * fac = lockedFaction.toFaction();
		if(fac && fac->town)
		{
			for(const auto & tierList : fac->town->creatures)
				for(const auto & cid : tierList)
				{
					const auto * cr = cid.toCreature();
					if(!cr) continue;
					const bool isShooter = cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER);
					if(rangedOnly && isShooter)
						eligibleFactionTiers.insert(cr->getLevel());
					else if(meleeOnly && !isShooter)
						eligibleFactionTiers.insert(cr->getLevel());
				}
		}
	}

	static const std::vector<ArtifactID> WAR_MACHINES = {
		ArtifactID::SPELL_SCROLL, ArtifactID::SPELLBOOK, ArtifactID::GRAIL,
		ArtifactID::AMMO_CART,    ArtifactID::BALLISTA,  ArtifactID::CATAPULT,
		ArtifactID::FIRST_AID_TENT,
	};
	// Collect artifacts already granted by persistent bonuses so we never offer them again.
	std::set<ArtifactID> alreadyOwnedArtifacts;
	for(const auto & pb : state.getPersistentBonuses())
		if(pb.getType() == CampaignBonusType::ARTIFACT)
			alreadyOwnedArtifacts.insert(pb.getValue<CampaignBonusArtifact>().artifact);

	// Build a set of constituent siblings whose combined-artifact parents are partially
	// collected.  When the player already owns at least one part of a combined artifact,
	// the remaining parts receive a large weight boost so the player can assemble it.
	std::set<ArtifactID> wantedConstituents;
	for(const auto & ownedId : alreadyOwnedArtifacts)
	{
		const auto * ownedArt = ownedId.toArtifact();
		if(!ownedArt)
			continue;
		for(const auto * combinedParent : ownedArt->getPartOf())
		{
			// Power of the Dragon Father (9 components) — too many to chase via injection
			if(combinedParent->getId() == ArtifactID(134))
				continue;
			for(const auto * sibling : combinedParent->getConstituents())
			{
				if(!alreadyOwnedArtifacts.count(sibling->getId()))
					wantedConstituents.insert(sibling->getId());
			}
		}
	}

	std::vector<ArtifactID> artifactsPool;
	for(const auto & artifact : LIBRARY->arth->objects)
	{
		if(!artifact)
			continue;
		if(vstd::contains(WAR_MACHINES, artifact->getId()))
			continue;
		if(alreadyOwnedArtifacts.count(artifact->getId()))
			continue;
		// Only standard artifact classes (Treasure/Minor/Major/Relic) are allowed.
		if(artifact->aClass < EArtifactClass::ART_TREASURE
			|| artifact->aClass > EArtifactClass::ART_RELIC)
			continue;
		// Must have at least one hero equipment slot to be equippable.
		if(!artifact->getPossibleSlots().count(ArtBearer::HERO)
			|| artifact->getPossibleSlots().at(ArtBearer::HERO).empty())
			continue;
		// Combined (non-fused) artifacts are never offered whole; only their
		// individual constituents can appear.
		if(artifact->isCombined() && !artifact->isFused())
			continue;
		// Angel Wings (and any modded equivalent) would let the hero bypass all
		// terrain barriers, breaking roguelike map balance.
		if(artifact->hasBonusOfType(BonusType::FLYING_MOVEMENT))
			continue;
		artifactsPool.push_back(artifact->getId());
	}

	// ---------- Derive "already built" set for building prerequisite checks ----------
	// Baseline: village hall, tavern, fort, and tier-1/2 dwellings are always present at
	// game start.  Tier-1/2 dwellings are included so that DWELL_LVL_1_UP / DWELL_LVL_2_UP
	// correctly resolve their upgrade prerequisites even though the base dwellings are never
	// offered as bonus choices.
	std::set<BuildingID> alreadyBuilt = {
		BuildingID::VILLAGE_HALL, BuildingID::TAVERN, BuildingID::FORT,
		BuildingID(BuildingIDBase::DWELL_LVL_1), BuildingID(BuildingIDBase::DWELL_LVL_2)
	};
	for(const auto & pb : state.getPersistentBonuses())
	{
		if(pb.getType() == CampaignBonusType::BUILDING)
			alreadyBuilt.insert(pb.getValue<CampaignBonusBuilding>().buildingDecoded);
	}

	// ---------- Derive projected starting army for creature upgrade logic ----------
	// Start with the hero's default initial army (creature types only, ignoring amounts).
	std::vector<CreatureID> projectedArmy;
	if(lockedHero.hasValue())
	{
		const auto * heroType = lockedHero.toHeroType();
		if(heroType)
			for(const auto & stack : heroType->initialArmy)
				if(stack.minAmount > 0 && stack.creature.getNum() >= 0)
					projectedArmy.push_back(stack.creature);
	}
	// Apply persistent creature bonuses to the projected army.
	for(const auto & pb : state.getPersistentBonuses())
	{
		if(pb.getType() == CampaignBonusType::MONSTER)
		{
			const CreatureID cid = pb.getValue<CampaignBonusCreatures>().creature;
			// Only add a new slot if this creature type isn't already present.
			bool already = false;
			for(const auto & ac : projectedArmy)
				if(ac == cid) { already = true; break; }
			if(!already && static_cast<int>(projectedArmy.size()) < 7) // 7 = GameConstants::ARMY_SIZE
				projectedArmy.push_back(cid);
		}
		else if(pb.getType() == CampaignBonusType::CREATURE_UPGRADE)
		{
			const auto & uv = pb.getValue<CampaignBonusCreatureUpgrade>();
			for(auto & ac : projectedArmy)
				if(ac == uv.fromCreature) { ac = uv.toCreature; break; }
		}
	}
	// RANGED_ONLY_ARCHERY: strip non-ranged creatures from the projected army so that
	// creature upgrade offers and reinforcement logic only consider ranged stacks.
	if(creatureTypeRestricted)
	{
		projectedArmy.erase(
			std::remove_if(projectedArmy.begin(), projectedArmy.end(), [rangedOnly, meleeOnly](CreatureID cid) {
				const auto * cr = cid.toCreature();
				if(!cr) return false;
				const bool isShooter = cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER);
				if(rangedOnly && !isShooter) return true;
				if(meleeOnly && isShooter) return true;
				return false;
			}),
			projectedArmy.end());
	}

	// Set of creature types already marked for upgrade (to avoid offering the same upgrade twice).
	// upgradeMap maps base → upgraded form so MONSTER bonuses automatically give the upgraded version.
	std::set<CreatureID> alreadyUpgraded;
	std::map<CreatureID, CreatureID> upgradeMap;
	for(const auto & pb : state.getPersistentBonuses())
		if(pb.getType() == CampaignBonusType::CREATURE_UPGRADE)
		{
			const auto & uv = pb.getValue<CampaignBonusCreatureUpgrade>();
			alreadyUpgraded.insert(uv.fromCreature);
			upgradeMap[uv.fromCreature] = uv.toCreature;
		}

	// If the projected army already contains an upgraded creature (e.g. Marksmen),
	// populate upgradeMap so that future CREATURE bonuses never offer the base form
	// (e.g. Archers) and always substitute the upgraded version instead.
	for(const auto & armyCid : projectedArmy)
	{
		const auto * armyCr = armyCid.toCreature();
		if(!armyCr)
			continue;
		for(const auto & creature : LIBRARY->creh->objects)
		{
			if(!creature || creature->getId() == armyCid)
				continue;
			if(creature->upgrades.count(armyCid) && !upgradeMap.count(creature->getId()))
			{
				upgradeMap[creature->getId()] = armyCid;
				alreadyUpgraded.insert(creature->getId());
			}
		}
	}

	// ---------- Effective secondary skills currently held by the hero ----------
	// Used for "LevelUp Existing" mode at Uncommon/Epic rarities.
	// Start from hero type's initial skills, then apply persistent skill bonuses (higher mastery wins).
	std::map<SecondarySkill, int> heroCurrentSkills; // skill → mastery (1=Basic, 2=Advanced, 3=Expert)
	if(lockedHero.hasValue())
	{
		const auto * heroType = lockedHero.toHeroType();
		if(heroType)
			for(const auto & [skill, mastery] : heroType->secSkillsInit)
				heroCurrentSkills[skill] = mastery;
	}
	for(const auto & pb : state.getPersistentBonuses())
	{
		if(pb.getType() != CampaignBonusType::SECONDARY_SKILL)
			continue;
		const auto & sv = pb.getValue<CampaignBonusSecondarySkill>();
		auto & cur = heroCurrentSkills[sv.skill];
		cur = std::max(cur, sv.mastery);
	}

	// Also account for secondary skills granted by the active built-in rule,
	// so the bonus pool won't offer a skill the hero already receives from the rule.
	const auto activeRule = state.getBuiltInRule();
	if(activeRule)
	{
		auto applyRuleSkill = [&](SecondarySkill skill, int mastery) {
			auto & cur = heroCurrentSkills[skill];
			cur = std::max(cur, mastery);
		};
		switch(*activeRule)
		{
			case RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE:
				applyRuleSkill(SecondarySkill::AIR_MAGIC, 2);
				applyRuleSkill(SecondarySkill::EARTH_MAGIC, 2);
				break;
			case RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR:
				applyRuleSkill(SecondarySkill::MYSTICISM, 1);
				break;
			case RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH:
				applyRuleSkill(SecondarySkill::AIR_MAGIC, 1);
				break;
			case RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO:
				applyRuleSkill(SecondarySkill::LEARNING, 1);
				break;
			case RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY:
				applyRuleSkill(SecondarySkill::FIRE_MAGIC, 1);
				break;
			case RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY:
				applyRuleSkill(SecondarySkill::WATER_MAGIC, 1);
				break;
			case RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL:
				applyRuleSkill(SecondarySkill::EARTH_MAGIC, 1);
				break;
			case RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY:
				applyRuleSkill(SecondarySkill::ARCHERY, 1);
				break;
			default:
				break;
		}
	}

	// Remove ALL skills the hero already has from the "new skill" pool.
	// Skills at Basic/Advanced are handled by the separate LevelUp Existing path;
	// offering them here again as a "new" skill would be a duplicate.
	vstd::erase_if(skillsPool, [&](SecondarySkill s) {
		return heroCurrentSkills.count(s) > 0;
	});

	// Faction town pointer for building pool (only valid if draft is locked).
	const CTown * factionTown = nullptr;
	if(lockedFaction.isValid())
	{
		const auto * faction = lockedFaction.toFaction();
		if(faction)
			factionTown = faction->town.get();
	}

	// Helper: recursively add a building AND all buildings that would have been
	// auto-built as prerequisites (via buildWithPrereqs) into alreadyBuilt.
	// This ensures that if a player chose DWELL_LVL_3 (which auto-builds FORT),
	// subsequent stages see FORT as available and can offer CITADEL etc.
	// Only meaningful when factionTown is known (draft locked).
	std::function<void(BuildingID)> expandPrereqs = [&](BuildingID bid)
	{
		if(alreadyBuilt.count(bid))
			return;
		if(!factionTown)
			return;
		if(!factionTown->buildings.count(bid) || !factionTown->buildings.at(bid))
			return;
		alreadyBuilt.insert(bid);
		const auto * bld = factionTown->buildings.at(bid).get();
		if(bld->upgrade != BuildingID::NONE)
			expandPrereqs(bld->upgrade);
		bld->requirements.test([&](BuildingID req) -> bool {
			expandPrereqs(req);
			return true;
		});
	};

	// Expand alreadyBuilt: for each explicitly chosen building in persistent bonuses,
	// also pull in every building that buildWithPrereqs would have auto-built.
	if(factionTown)
	{
		const auto explicitBuildings = alreadyBuilt; // snapshot to avoid modifying while iterating
		for(const auto & bid : explicitBuildings)
			expandPrereqs(bid);
	}

	// Whether the hero already owns a spellbook.
	// Controls two categories: SPELLBOOK is only offered when false,
	// SPELL is only offered when true.
	// This flag is also set to true inside buildBonus(SPELLBOOK) so that subsequent
	// groups and the fallback re-roll pass never generate a second spellbook.
	bool hasSpellbook = false;
	// 1) Hero's native starting spellbook (e.g. magic hero classes).
	if(lockedHero.hasValue())
	{
		const auto * heroType = lockedHero.toHeroType();
		if(heroType)
		{
			// haveSpellBook: set when the hero JSON has a "spellbook" field (magic heroes).
			// Also treat non-empty starting-spell set as an equivalent signal.
			if(heroType->haveSpellBook || !heroType->spells.empty())
				hasSpellbook = true;
		}
		logGlobal->info("Roguelike spellbook check (stage=%d): draftLocked=%d hero=%d heroType=%d haveSpellBook=%d spells=%d hasSpellbook=%d",
			stage, draftLocked ? 1 : 0, lockedHero.getNum(),
			heroType ? 1 : 0,
			(heroType && heroType->haveSpellBook) ? 1 : 0,
			heroType ? static_cast<int>(heroType->spells.size()) : -1,
			hasSpellbook ? 1 : 0);
	}
	else
	{
		logGlobal->warn("Roguelike spellbook check (stage=%d): draftLocked=%d hero.num=%d hero.hasValue=false - cannot detect native spellbook",
			stage, draftLocked ? 1 : 0, lockedHero.getNum());
	}
	// 2) Spellbook granted as a persistent bonus from a previous stage.
	if(!hasSpellbook)
	{
		for(const auto & pb : state.getPersistentBonuses())
		{
			if(pb.getType() == CampaignBonusType::ARTIFACT
				&& pb.getValue<CampaignBonusArtifact>().artifact == ArtifactID::SPELLBOOK)
			{
				hasSpellbook = true;
				logGlobal->info("Roguelike spellbook check (stage=%d): found spellbook in persistentBonuses - hasSpellbook=true", stage);
				break;
			}
		}
	}
	// 3) Spellbook selected as opening bonus in a previous group during this very call
	//    (handled by hasSpellbook = true inside buildBonus(SPELLBOOK)).
	logGlobal->info("Roguelike spellbook final (stage=%d): hasSpellbook=%d persistentBonuses=%d", stage, hasSpellbook ? 1 : 0, static_cast<int>(state.getPersistentBonuses().size()));

	// ---------- Per-category bonus builder ----------
	// Returns nullopt when no valid bonus can be generated (e.g. BUILDING with unknown faction).
	const auto buildBonus = [&](BonusCategory cat, RoguelikeBonusRarity rarity) -> std::optional<CampaignBonus>
	{
		const int r = static_cast<int>(rarity);
		switch(cat)
		{
			case BonusCategory::GOLD:
			{
			const int32_t base = GOLD_BY_RARITY[r];
			const int32_t amt  = base + rng.nextInt(-1, 1) * 50 + stage * 30;
				return CampaignBonusStartingResources{GameResID(EGameResID::GOLD), amt};
			}
		case BonusCategory::WOOD_ORE:
		{
			// Pick wood or ore individually (50/50) instead of giving both at once.
			const EGameResID picked = rng.nextInt(0, 1) == 0 ? EGameResID::WOOD : EGameResID::ORE;
			const auto [lo, hi] = WOODORE_BY_RARITY[r];
			// Stage scaling: +1 resource per 5 stages (same proportional growth as gold).
			const int32_t stageBonus = stage / 5;
			return CampaignBonusStartingResources{GameResID(picked), rng.nextInt(lo, hi) + stageBonus};
		}
		case BonusCategory::RARE_RES:
		{
			// Pick one rare resource at random instead of giving all four at once.
			static const std::array<EGameResID, 4> RARE_RESOURCES = {
				EGameResID::MERCURY, EGameResID::SULFUR, EGameResID::CRYSTAL, EGameResID::GEMS
			};
			const EGameResID picked = RARE_RESOURCES[rng.nextInt(0, 3)];
			const auto [lo, hi] = RARERES_BY_RARITY[r];
			return CampaignBonusStartingResources{GameResID(picked), rng.nextInt(lo, hi)};
		}

		case BonusCategory::BUILDING:
		{
			// Buildings only appear at Uncommon+. Per-rarity effective probability
			// (base pool entry = 12%, suppressed inside here to hit target rates):
			//   Uncommon=6%, Rare=8%, Epic=10%, Legendary=12%
			if(r < static_cast<int>(RoguelikeBonusRarity::UNCOMMON))
				return std::nullopt;
			if(r == static_cast<int>(RoguelikeBonusRarity::UNCOMMON) && rng.nextInt(0, 99) >= 50) return std::nullopt;
			if(r == static_cast<int>(RoguelikeBonusRarity::RARE)     && rng.nextInt(0, 99) >= 67) return std::nullopt;
			if(r == static_cast<int>(RoguelikeBonusRarity::EPIC)     && rng.nextInt(0, 99) >= 83) return std::nullopt;
			// Legendary: no suppression → full 12%
			if(!factionTown)
				return std::nullopt; // no faction known yet

			// Candidates are cumulative: rolling rarity R includes all tiers 0..R so that
			// higher rarity never locks out lower-tier buildings that are still useful.
			std::vector<BuildingID> valid;
			std::set<BuildingIDBase::Type> seenTypes;
			for(int tier = 0; tier <= r; ++tier)
			{
				for(const auto bidType : BUILDING_CANDIDATES[tier])
				{
					if(!seenTypes.insert(bidType).second)
						continue; // already evaluated from a lower tier

					const BuildingID bid(bidType);
					if(!factionTown->buildings.count(bid))
						continue; // building doesn't exist for this faction
					const auto * bld = factionTown->buildings.at(bid).get();
					if(!bld)
						continue;
					// Skip special/grail/auto buildings
					if(bld->mode != CBuilding::BUILD_NORMAL)
						continue;
				// Skip already-built buildings
				if(alreadyBuilt.count(bid))
					continue;
				// Steady Economy: income-generating buildings are useless
				if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::FIXED_INCOME_4000)
					&& (bidType == BuildingIDBase::TOWN_HALL || bidType == BuildingIDBase::CITY_HALL || bidType == BuildingIDBase::CAPITOL))
					continue;
				// Free Architect: dwellings skip all prerequisite checks
				const bool skipPrereqs = bid.isDwelling()
					&& state.hasBuiltInRule(RoguelikeBuiltInRuleType::NO_DWELLING_PREREQUISITES);
				if(!skipPrereqs)
				{
					if(bld->upgrade != BuildingID::NONE && !alreadyBuilt.count(bld->upgrade))
						continue;
					const bool reqsMet = bld->requirements.test([&](BuildingID req) {
						return alreadyBuilt.count(req) > 0;
					});
					if(!reqsMet)
						continue;
				}
				valid.push_back(bid);
				}
			}
			if(valid.empty())
				return std::nullopt; // no valid building at this rarity

			const BuildingID chosen = valid[rng.nextInt(0, static_cast<int>(valid.size()) - 1)];
			// Track this building AND all of its implicit prerequisites immediately
			// so subsequent popups in this stage can build on the full dependency set.
			expandPrereqs(chosen);
			logGlobal->info("ROGUELIKE buildBonus: BUILDING chosen id=%d (rarity=%d)", chosen.getNum(), static_cast<int>(r));
			return CampaignBonusBuilding{BuildingID::NONE, chosen};
			}
		case BonusCategory::PRIMARY_SKILL:
		{
			const int32_t val = PRIM_BY_RARITY[r];
			if(val == 0)
				return std::nullopt;
			int w0 = state.getAffinityWeight(AFFINITY_CAT_PRIMARY_SKILL, 0);
			int w1 = state.getAffinityWeight(AFFINITY_CAT_PRIMARY_SKILL, 1);
			int w2 = state.getAffinityWeight(AFFINITY_CAT_PRIMARY_SKILL, 2);
			int w3 = state.getAffinityWeight(AFFINITY_CAT_PRIMARY_SKILL, 3);
			int statIdx = weightedRandomIndex(rng, 4, [&](int i){
				return state.getAffinityWeight(AFFINITY_CAT_PRIMARY_SKILL, i);
			});
			logGlobal->info("Roguelike AFFINITY PRIMARY_SKILL: weights ATK=%d DEF=%d SP=%d KN=%d → picked %s (+%d)",
				w0, w1, w2, w3, PRIMARY_STAT_NAMES[statIdx], val);
			std::array<uint8_t, 4> amounts = {0, 0, 0, 0};
			amounts[statIdx] = static_cast<uint8_t>(val);
			return CampaignBonusPrimarySkill{strongestHero, amounts};
			}
		case BonusCategory::SECONDARY_SKILL:
		{
			static constexpr int MAX_SECONDARY_SKILLS = 12;
			const bool heroAtSkillCap = static_cast<int>(heroCurrentSkills.size()) >= MAX_SECONDARY_SKILLS;

			// Junk/Common/Uncommon: always New Basic (mastery = 1).
			if(r <= static_cast<int>(RoguelikeBonusRarity::UNCOMMON))
			{
				if(heroAtSkillCap || skillsPool.empty())
					return std::nullopt;
				const SecondarySkill skill = weightedPickRemove(rng, skillsPool,
					[&](SecondarySkill s){ return favoredSkills.count(s) > 0 ? 3 : 1; });
				return CampaignBonusSecondarySkill{strongestHero, skill, 1};
			}

		// Rare/Epic/Legendary: 50/50 between LevelUp Existing and New Basic skill.
		// New skills are always Basic (mastery=1) regardless of rarity —
		// higher rarities grant upgrade of existing skills via LevelUp, not direct high-mastery grants.
		// LevelUp: promote any existing skill by one mastery level (Basic→Advanced or Advanced→Expert).
		// Falls back to New Basic if no upgradeable skill exists.

		// If hero is at skill cap, force LevelUp path (no new slot available).
		const bool tryLevelUp = heroAtSkillCap || rng.nextInt(0, 1) == 0;
			if(tryLevelUp)
			{
				std::vector<SecondarySkill> upgradeable;
				for(const auto & [skill, mastery] : heroCurrentSkills)
					if(mastery == 1 || mastery == 2) // Basic or Advanced
						upgradeable.push_back(skill);

				if(!upgradeable.empty())
				{
					const SecondarySkill skill = weightedPickRemove(rng, upgradeable,
						[&](SecondarySkill s){ return favoredSkills.count(s) > 0 ? 3 : 1; });
					const int currentMastery = heroCurrentSkills.at(skill);
					CampaignBonusSecondarySkill bonus{strongestHero, skill, currentMastery + 1};
					bonus.isLevelUp = true;
					return bonus;
				}
				// No upgradeable skill — fall through to New skill (only if not at cap).
			}

		// New skill — always Basic (mastery=1).
		// If the hero is at the 12-skill cap there is no slot for a new one.
		if(heroAtSkillCap || skillsPool.empty())
			return std::nullopt;
		const SecondarySkill skill = weightedPickRemove(rng, skillsPool,
			[&](SecondarySkill s){ return favoredSkills.count(s) > 0 ? 3 : 1; });
		return CampaignBonusSecondarySkill{strongestHero, skill, 1};
		}
		case BonusCategory::SPELL:
		{
			// Spells require the hero to own a spellbook first.
			if(!hasSpellbook)
				return std::nullopt;

			// Spell level range per rarity:
			//   Junk(0): 1   Common(1): 1-2   Uncommon(2): 1-3
			//   Rare(3): 2-3   Epic(4): 3-4   Legendary(5): 4-5
			static const std::array<int, 6> SPELL_MIN_LEVEL = {1, 1, 1, 2, 3, 4};
			static const std::array<int, 6> SPELL_MAX_LEVEL = {1, 2, 3, 3, 4, 5};
			const int minLvl = SPELL_MIN_LEVEL[r];
			const int maxLvl = SPELL_MAX_LEVEL[r];

			// Pick a spell from the level-filtered pool; fall back to full pool if none match.
			auto pickSpell = [&]() -> SpellID
			{
				std::vector<SpellID> eligible;
				for(const auto & sid : spellsPool)
					if(LIBRARY->spellh->getById(sid)->getLevel() >= minLvl &&
					   LIBRARY->spellh->getById(sid)->getLevel() <= maxLvl)
						eligible.push_back(sid);
				// Fall back to the entire remaining pool if no spell fits the level range.
				const auto & pickFrom = eligible.empty() ? spellsPool : eligible;
				if(pickFrom.empty())
					return SpellID(SpellID::MAGIC_ARROW);
				SpellID picked = pickFrom[rng.nextInt(0, static_cast<int>(pickFrom.size()) - 1)];
				spellsPool.erase(std::find(spellsPool.begin(), spellsPool.end(), picked));
				return picked;
			};

			SpellID spell(SpellID::MAGIC_ARROW);
			if(!spellsPool.empty())
				spell = pickSpell();
			logGlobal->info("Roguelike SPELL bonus (stage=%d): picked spell=%d poolRemaining=%d", stage, spell.getNum(), static_cast<int>(spellsPool.size()));

			// Small chance to bundle a second spell; decreases with rarity.
			static const std::array<int, 6> DUAL_SPELL_CHANCE = {20, 15, 10, 5, 3, 1};
			SpellID spell2 = SpellID::NONE;
			if(!spellsPool.empty() && rng.nextInt(0, 99) < DUAL_SPELL_CHANCE[r])
			{
				spell2 = pickSpell();
				logGlobal->info("Roguelike SPELL bonus (stage=%d): dual-spell2=%d poolRemaining=%d", stage, spell2.getNum(), static_cast<int>(spellsPool.size()));
			}
			return CampaignBonusSpell{strongestHero, spell, spell2};
		}
		case BonusCategory::CREATURE:
		{
			// Slightly reduce creature bonus frequency at Epic/Legendary rarities —
			// high-tier creature bundles are very strong and shouldn't dominate those slots.
			// Epic: 30% suppression, Legendary: 45% suppression.
			if(r == static_cast<int>(RoguelikeBonusRarity::EPIC)      && rng.nextInt(0, 99) < 30) return std::nullopt;
			if(r == static_cast<int>(RoguelikeBonusRarity::LEGENDARY) && rng.nextInt(0, 99) < 45) return std::nullopt;

			const auto & opts = CREATURE_OPTS[r];

			// Build the "already in army" set from projectedArmy (includes upgrades).
			std::set<CreatureID> armyCreatureIDs(projectedArmy.begin(), projectedArmy.end());

			// Compute tiers occupied by NON-FACTION army creatures (acquired in previous stages
			// via earlier CREATURE bonuses) so we can bias the tier selection toward reinforcing them.
			std::set<int> nonFactionArmyTiers;
			for(const auto & cid : armyCreatureIDs)
			{
				if(factionCreatures.count(cid)) continue; // skip native troops — not relevant
				const auto * cr = cid.toCreature();
				if(cr) nonFactionArmyTiers.insert(cr->getLevel());
			}

			// Select which CREATURE_OPTS option to use.
			// Prefer tiers where the player already has non-faction creatures (70% bias)
			// so they can reinforce those mercenary stacks.  Fall back to random otherwise.
			int optIdx = rng.nextInt(0, static_cast<int>(opts.size()) - 1);
			if(!nonFactionArmyTiers.empty())
			{
				std::vector<int> matchingIndices;
				for(int i = 0; i < static_cast<int>(opts.size()); ++i)
					if(nonFactionArmyTiers.count(opts[i].tier))
						matchingIndices.push_back(i);
				if(!matchingIndices.empty() && rng.nextInt(0, 99) < 70)
					optIdx = matchingIndices[rng.nextInt(0, static_cast<int>(matchingIndices.size()) - 1)];
			}

			const auto & opt   = opts[optIdx];
			const int amt      = rng.nextInt(opt.minAmt, opt.maxAmt);
			const int exactTier = opt.tier; // 1-indexed

			// CREATURE bonus normally offers creatures from OTHER factions only.
			// Exceptions:
			//   - faction creatures already in the hero's army (reinforce existing stacks)
			//   - hero's specialty creature (always eligible even if native & not in army)
			auto isEligible = [&](CreatureID cid) -> bool {
				if(!factionCreatures.count(cid)) return true;        // non-faction: always OK
				if(armyCreatureIDs.count(cid))   return true;        // faction but already in army: OK
				if(specialtyCreatures.count(cid)) return true;       // hero specialty: always OK
				return false;
			};

			// Build an eligible sub-pool restricted to exactly the target tier.
			std::vector<CreatureID> eligible;
			for(const auto & cid : creaturesPool)
			{
				const auto * cr = cid.toCreature();
				if(cr && cr->getLevel() == exactTier && isEligible(cid))
					eligible.push_back(cid);
			}

			// If the exact tier is exhausted, fall back to eligible creatures with tier < exactTier
			// only — never allow higher-tier creatures to appear with lower-tier amounts.
			std::vector<CreatureID> lowerTierFallback;
			if(eligible.empty())
			{
				for(const auto & cid : creaturesPool)
				{
					const auto * cr = cid.toCreature();
					if(cr && cr->getLevel() < exactTier && isEligible(cid))
						lowerTierFallback.push_back(cid);
				}
			}
			const bool usingLowerFallback = eligible.empty() && !lowerTierFallback.empty();
			std::vector<CreatureID> & pickFrom = !eligible.empty() ? eligible
			                                   : usingLowerFallback ? lowerTierFallback
			                                   : creaturesPool; // last resort: faction-agnostic

		if(pickFrom.empty())
			return std::nullopt;

		// Weight = armyMultiplier × affinityWeight.
		// Army creatures get 3× base; affinity adds a persistent per-creature bias.
		const CreatureID chosen = weightedPickRemove(rng, pickFrom,
			[&](CreatureID c) -> int {
				int base = armyCreatureIDs.count(c) ? 3 : 1;
				int affinity = state.getAffinityWeight(AFFINITY_CAT_CREATURE, c.getNum());
				return base * affinity;
			});

		// When we picked from the tier-specific sub-pool, the global pool still holds the
		// chosen creature — remove it there too to keep pools consistent.
		if(!eligible.empty())
			creaturesPool.erase(std::remove(creaturesPool.begin(), creaturesPool.end(), chosen), creaturesPool.end());
		// If the player has already upgraded this creature type via a CREATURE_UPGRADE bonus,
		// give the upgraded version so the army stays merged into a single stack.
		CreatureID effectiveCreature = chosen;
			{
				const auto it = upgradeMap.find(chosen);
				if(it != upgradeMap.end())
				{
					effectiveCreature = it->second;
					// Also remove the upgraded creature from the global pool so it won't
					// appear as a separate option in the same stage.
					creaturesPool.erase(
						std::remove(creaturesPool.begin(), creaturesPool.end(), effectiveCreature),
						creaturesPool.end());
					logGlobal->info("Roguelike MONSTER bonus: substituting %d→%d (already upgraded)",
						chosen.getNum(), effectiveCreature.getNum());
				}
			}

			return CampaignBonusCreatures{strongestHero, effectiveCreature, amt};
			}
			case BonusCategory::CREATURE_UPGRADE:
		{
			if(r >= static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			// Find upgradeable creatures in the projected army not already scheduled for upgrade.
			std::vector<std::pair<CreatureID, CreatureID>> candidates;
			for(const auto & cid : projectedArmy)
			{
				if(alreadyUpgraded.count(cid))
					continue;
				const auto * cr = cid.toCreature();
				if(!cr || cr->upgrades.empty())
					continue;
				for(const auto & upg : cr->upgrades)
					candidates.emplace_back(cid, upg);
			}
			if(candidates.empty())
				return std::nullopt;

			// Weight inversely by tier so high-tier upgrades appear less often:
			//   Tier 1-2 → weight 8, Tier 3-4 → weight 4, Tier 5-6 → weight 2, Tier 7+ → weight 1
			const auto picked = weightedPickRemove(rng, candidates,
				[](const std::pair<CreatureID, CreatureID> & p) -> int {
					const auto * cr = p.first.toCreature();
					const int tier = cr ? cr->getLevel() : 1;
					if(tier <= 2) return 8;
					if(tier <= 4) return 4;
					if(tier <= 6) return 2;
					return 1;
				});
			// Mark so subsequent popups in this generation won't offer the same upgrade again,
			// and populate upgradeMap so CREATURE bonuses in later popups automatically yield
			// the upgraded form instead of the base creature.
			alreadyUpgraded.insert(picked.first);
			upgradeMap[picked.first] = picked.second;
			return CampaignBonusCreatureUpgrade{strongestHero, picked.first, picked.second};
		}
		case BonusCategory::ARTIFACT:
		default:
		{
			// Junk yields no artifact.
			if(r <= 0)
				return std::nullopt;

			// Combined (non-fused) artifacts are excluded from the pool (see pool
			// construction above).  When the player already owns part of a combined
			// artifact, the remaining siblings get a weight boost (but still must
			// belong to a tier allowed at the current rarity).
			//
			// Artifact tier (see static artPriceTier / artTierWeightAtRarity):
			//   Tier 0  TREASURE : price <  3 000  (or non-Relic class)
			//   Tier 1  MINOR    : price <  8 000
			//   Tier 2  MAJOR    : price < 15 000
			//   Tier 3  RELIC    : price >= 15 000, or H3 class == ART_RELIC
			//
			// Weight table per rarity:
			//   Common    (1): Treasure(1)
			//   Uncommon  (2): Treasure(6) Minor(1)
			//   Rare      (3): Treasure(4) Minor(3) Major(1)
			//   Epic      (4): Treasure(1) Minor(3) Major(3)
			//   Legendary (5): Minor(2)    Major(3) Relic(2)
			constexpr int CONSTITUENT_BOOST = 10;
			const auto getArtWeight = [&](ArtifactID aid) -> int
			{
				const auto * art = aid.toArtifact();
				if(!art) return 0;

				const int base = artTierWeightAtRarity(artPriceTier(art), r);
				if(base <= 0)
					return 0;

				if(wantedConstituents.count(aid))
					return base + CONSTITUENT_BOOST;

				return base;
			};

			std::vector<ArtifactID> filtered;
			filtered.reserve(artifactsPool.size());
			for(const auto & aid : artifactsPool)
				if(getArtWeight(aid) > 0)
					filtered.push_back(aid);

			if(filtered.empty())
				return std::nullopt;

			const ArtifactID art = weightedPickRemove(rng, filtered, getArtWeight);
			artifactsPool.erase(std::remove(artifactsPool.begin(), artifactsPool.end(), art), artifactsPool.end());
			return CampaignBonusArtifact{strongestHero, art};
		}
		case BonusCategory::SPELLBOOK:
		{
			// Only offered at JUNK or COMMON rarity, and only when the hero lacks a spellbook.
			if(hasSpellbook)
				return std::nullopt;
			if(r > static_cast<int>(RoguelikeBonusRarity::COMMON))
				return std::nullopt;
			// Mark as "has spellbook" immediately so that subsequent groups and the
			// fallback re-roll pass within this same buildRoguelikeBonuses() call
			// cannot generate a second spellbook.
			hasSpellbook = true;
			return CampaignBonusArtifact{strongestHero, ArtifactID::SPELLBOOK};
		}
		case BonusCategory::HERO_EXPERIENCE:
		{
			const auto & [lo, hi] = EXP_BY_RARITY[r];
			// Stage scaling: +15 exp per stage.
			const TExpType stageBonus = static_cast<TExpType>(stage * 15);
			const TExpType expVal = static_cast<TExpType>(rng.nextInt(static_cast<int>(lo), static_cast<int>(hi))) + stageBonus;
			return CampaignBonusHeroExperience{strongestHero, expVal};
		}
		case BonusCategory::EXTRA_HERO:
		{
			if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO))
				return std::nullopt;
			// Only at Legendary rarity and only once per campaign run.
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)
					return std::nullopt;
			// PlayerColor(0) is a placeholder; the actual human color is resolved at game start.
			return CampaignBonusExtraHero{PlayerColor(0)};
		}
		case BonusCategory::MOVEMENT_POINTS:
		{
			return CampaignBonusMovementPoints{strongestHero, MOVE_BY_RARITY[r]};
		}
		case BonusCategory::MORALE:
		{
			// Available at Rare, Epic, or Legendary; can be chosen at most twice per campaign.
			if(r < static_cast<int>(RoguelikeBonusRarity::RARE))
				return std::nullopt;
			{
				int count = 0;
				for(const auto & pb : state.getPersistentBonuses())
					if(pb.getType() == CampaignBonusType::MORALE)
						++count;
				if(count >= 2)
					return std::nullopt;
			}
			return CampaignBonusMorale{strongestHero, 1};
		}
		case BonusCategory::LUCK:
		{
			// Available at Rare, Epic, or Legendary; can be chosen at most twice per campaign.
			if(r < static_cast<int>(RoguelikeBonusRarity::RARE))
				return std::nullopt;
			{
				int count = 0;
				for(const auto & pb : state.getPersistentBonuses())
					if(pb.getType() == CampaignBonusType::LUCK)
						++count;
				if(count >= 2)
					return std::nullopt;
			}
			return CampaignBonusLuck{strongestHero, 1};
		}
		case BonusCategory::CREATURE_GROWTH:
		{
			const auto & opts = GROWTH_OPTS[r];
			int idx = weightedRandomIndex(rng, static_cast<int>(opts.size()), [&](int i){
				if(creatureTypeRestricted && !eligibleFactionTiers.count(opts[i].tier)) return 0;
				return state.getAffinityWeight(AFFINITY_CAT_CREATURE_GROWTH, opts[i].tier);
			});
			const auto & opt = opts[idx];
			if(creatureTypeRestricted && !eligibleFactionTiers.count(opt.tier))
				return std::nullopt;
			{
				std::string wLog;
				for(int i = 0; i < static_cast<int>(opts.size()); ++i)
					wLog += "T" + std::to_string(opts[i].tier) + "=" + std::to_string(state.getAffinityWeight(AFFINITY_CAT_CREATURE_GROWTH, opts[i].tier)) + " ";
				logGlobal->info("Roguelike AFFINITY CREATURE_GROWTH: weights [%s] → picked tier %d (+%d/wk)", wLog, opt.tier, opt.amount);
			}
			return CampaignBonusCreatureGrowth{opt.tier, opt.amount};
		}
		case BonusCategory::INCOME_GOLD:
			return CampaignBonusIncomeGold{INCOME_GOLD_PCT[r]};
		case BonusCategory::INCOME_WOODORE:
			return CampaignBonusIncomeWoodOre{INCOME_WOODORE_PCT[r]};
		case BonusCategory::INCOME_RARE:
			return std::nullopt; // deprecated — merged into INCOME_WOODORE
		case BonusCategory::TOWN_CREATURES:
		{
			const auto & opts = TOWN_CREATURE_OPTS[r];
			int idx = weightedRandomIndex(rng, static_cast<int>(opts.size()), [&](int i){
				if(creatureTypeRestricted && !eligibleFactionTiers.count(opts[i].tier)) return 0;
				return state.getAffinityWeight(AFFINITY_CAT_TOWN_CREATURES, opts[i].tier);
			});
			const auto & chosen = opts[idx];
			if(creatureTypeRestricted && !eligibleFactionTiers.count(chosen.tier))
				return std::nullopt;
			const int32_t amount = rng.nextInt(chosen.minAmt, chosen.maxAmt);
			{
				std::string wLog;
				for(int i = 0; i < static_cast<int>(opts.size()); ++i)
					wLog += "T" + std::to_string(opts[i].tier) + "=" + std::to_string(state.getAffinityWeight(AFFINITY_CAT_TOWN_CREATURES, opts[i].tier)) + " ";
				logGlobal->info("Roguelike AFFINITY TOWN_CREATURES: weights [%s] → picked tier %d (×%d)", wLog, chosen.tier, amount);
			}
			return CampaignBonusTownCreatures{chosen.tier, amount};
		}
		case BonusCategory::EXTRA_HERO_EXP:
		{
			// LEGENDARY only; requires EXTRA_HERO chosen (or Dynamic Duo rule); once per campaign.
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)      hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_EXP)  return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroExp{};
		}
		case BonusCategory::EXTRA_HERO_BUILD:
		{
			// LEGENDARY only; requires EXTRA_HERO chosen (or Dynamic Duo rule); once per campaign.
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)       hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_BUILD) return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroBuild{};
		}
		case BonusCategory::EXTRA_HERO_FIXED_CHOICE:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::EPIC))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)            hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_FIXED_CHOICE) return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;

			const FactionID faction = state.getLockedFaction();
			const HeroTypeID lockedHero = state.getLockedHero();

			std::vector<HeroTypeID> factionPool;
			std::vector<HeroTypeID> nonFactionPool;
			for(const auto & heroEntityPtr : LIBRARY->heroh->objects)
			{
				const auto * heroEntity = heroEntityPtr.get();
				if(!heroEntity || heroEntity->special) continue;
				HeroTypeID hero = heroEntity->getId();
				if(!hero.hasValue()) continue;
				if(hero == lockedHero) continue;
				if(hero.toHeroType()->getNameTranslated().empty()) continue;

				if(hero.toHeroType()->heroClass->faction == faction)
					factionPool.push_back(hero);
				else
					nonFactionPool.push_back(hero);
			}
			if(factionPool.size() < 3 || nonFactionPool.size() < 2)
				return std::nullopt;

			CampaignBonusExtraHeroFixedChoice result;
			for(int i = 0; i < 3; ++i)
			{
				const int idx = rng.nextInt(0, static_cast<int>(factionPool.size()) - 1);
				result.candidates[i] = factionPool[idx];
				factionPool.erase(factionPool.begin() + idx);
			}
			for(int i = 0; i < 2; ++i)
			{
				const int idx = rng.nextInt(0, static_cast<int>(nonFactionPool.size()) - 1);
				result.candidates[3 + i] = nonFactionPool[idx];
				nonFactionPool.erase(nonFactionPool.begin() + idx);
			}
			return result;
		}
		case BonusCategory::EXTRA_HERO_PRIMARY_SKILL:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)             hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL) return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroPrimarySkill{};
		}
		case BonusCategory::EXTRA_HERO_SECONDARY_SKILL:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)              hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL) return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroSecondarySkill{};
		}
		case BonusCategory::EXTRA_HERO_SPELL:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)         hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_SPELL)   return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroSpell{};
		}
		case BonusCategory::REVEAL_AI_RANGE:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::RARE))
				return std::nullopt;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::REVEAL_AI_RANGE) return std::nullopt;
			return CampaignBonusRevealAIRange{};
		}
		case BonusCategory::REVEAL_AI_STATS:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::RARE))
				return std::nullopt;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::REVEAL_AI_STATS) return std::nullopt;
			return CampaignBonusRevealAIStats{};
		}
		case BonusCategory::MOVEMENT_CAP:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::MOVEMENT_CAP) return std::nullopt;
			return CampaignBonusMovementCap{5000};
		}
		case BonusCategory::EXTRA_HERO_MOVEMENT:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::LEGENDARY))
				return std::nullopt;
			bool hasExtraHero = state.hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO)             hasExtraHero = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_MOVEMENT)    return std::nullopt;
			}
			if(!hasExtraHero) return std::nullopt;
			return CampaignBonusExtraHeroMovement{};
		}
		case BonusCategory::CREATURE_DEF_BUFF:
		{
			const auto & opts = CREATURE_DEF_BUFF_OPTS[r];
			if(opts.empty())
				return std::nullopt;
			int idx = weightedRandomIndex(rng, static_cast<int>(opts.size()), [&](int i){
				if(creatureTypeRestricted && !eligibleFactionTiers.count(opts[i].tier)) return 0;
				return state.getAffinityWeight(AFFINITY_CAT_CREATURE_STAT_BUFF, opts[i].tier);
			});
			auto opt = opts[idx];
			if(creatureTypeRestricted && !eligibleFactionTiers.count(opt.tier))
				return std::nullopt;
			{
				std::string wLog;
				for(int i = 0; i < static_cast<int>(opts.size()); ++i)
					wLog += "T" + std::to_string(opts[i].tier) + "=" + std::to_string(state.getAffinityWeight(AFFINITY_CAT_CREATURE_STAT_BUFF, opts[i].tier)) + " ";
				logGlobal->info("Roguelike AFFINITY CREATURE_DEF_BUFF: weights [%s] → picked tier %d", wLog, opt.tier);
			}
			if(rng.nextInt(0, 1) == 0)
				opt.hp = 0;
			else
				opt.defense = 0;
			return CampaignBonusCreatureDefBuff{strongestHero, opt.tier, opt.defense, opt.hp};
		}
		case BonusCategory::CREATURE_ATK_BUFF:
		{
			const auto & opts = CREATURE_ATK_BUFF_OPTS[r];
			if(opts.empty())
				return std::nullopt;
			int idx = weightedRandomIndex(rng, static_cast<int>(opts.size()), [&](int i){
				if(creatureTypeRestricted && !eligibleFactionTiers.count(opts[i].tier)) return 0;
				return state.getAffinityWeight(AFFINITY_CAT_CREATURE_STAT_BUFF, opts[i].tier);
			});
			auto opt = opts[idx];
			if(creatureTypeRestricted && !eligibleFactionTiers.count(opt.tier))
				return std::nullopt;
			{
				std::string wLog;
				for(int i = 0; i < static_cast<int>(opts.size()); ++i)
					wLog += "T" + std::to_string(opts[i].tier) + "=" + std::to_string(state.getAffinityWeight(AFFINITY_CAT_CREATURE_STAT_BUFF, opts[i].tier)) + " ";
				logGlobal->info("Roguelike AFFINITY CREATURE_ATK_BUFF: weights [%s] → picked tier %d", wLog, opt.tier);
			}
			if(rng.nextInt(0, 1) == 0)
				opt.damage = 0;
			else
				opt.attack = 0;
			return CampaignBonusCreatureAtkBuff{strongestHero, opt.tier, opt.attack, opt.damage};
		}
		case BonusCategory::EXTRA_HERO_EXTRA_BUILD:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::EPIC))
				return std::nullopt;
			bool hasExtraHeroBuild = false;
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_BUILD)        hasExtraHeroBuild = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_EXTRA_BUILD)  return std::nullopt;
			}
			if(!hasExtraHeroBuild) return std::nullopt;
			return CampaignBonusExtraHeroExtraBuild{};
		}
		case BonusCategory::EXTRA_HERO_RECRUIT_DISCOUNT:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::EPIC))
				return std::nullopt;
			bool hasExtraHeroBuild = false;
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_BUILD)             hasExtraHeroBuild = true;
				if(pb.getType() == CampaignBonusType::EXTRA_HERO_RECRUIT_DISCOUNT)  return std::nullopt;
			}
			if(!hasExtraHeroBuild) return std::nullopt;
			return CampaignBonusExtraHeroRecruitDiscount{};
		}
		// ── Doubling bonuses (once per campaign each) ──────────────────────
		case BonusCategory::DOUBLE_ATK:
		case BonusCategory::DOUBLE_DEF:
		case BonusCategory::DOUBLE_POWER:
		case BonusCategory::DOUBLE_KNOWLEDGE:
		{
			const int skillIdx = static_cast<int>(cat) - static_cast<int>(BonusCategory::DOUBLE_ATK); // 0–3
			const bool bruteForceActive = state.hasBuiltInRule(RoguelikeBuiltInRuleType::ATK_DEF_DOUBLED_SP_KN_HALVED);
			const int maxAllowed = (bruteForceActive && (cat == BonusCategory::DOUBLE_ATK || cat == BonusCategory::DOUBLE_DEF)) ? 2 : 1;
			int existingCount = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_PRIMARY_SKILL
				   && pb.getValue<CampaignBonusDoublePrimarySkill>().skill == skillIdx)
					++existingCount;
			if(existingCount >= maxAllowed)
				return std::nullopt;
			bool hasAny = false;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::PRIMARY_SKILL
				   && pb.getValue<CampaignBonusPrimarySkill>().amounts[skillIdx] > 0)
					hasAny = true;
			if(!hasAny)
				return std::nullopt;
			return CampaignBonusDoublePrimarySkill{skillIdx};
		}
		case BonusCategory::DOUBLE_HERO_EXP:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_HERO_EXP)
					return std::nullopt;
			bool hasExp = false;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::HERO_EXPERIENCE)
					hasExp = true;
			if(!hasExp)
				return std::nullopt;
			return CampaignBonusDoubleHeroExp{};
		}
		case BonusCategory::DOUBLE_CREATURE_STACK:
		{
			int count = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_CREATURE_STACK)
					++count;
			if(count >= 2)
				return std::nullopt;
			return CampaignBonusDoubleCreatureStack{CreatureID::NONE};
		}
		case BonusCategory::DOUBLE_CREATURE_GROWTH:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_CREATURE_GROWTH)
					return std::nullopt;
			bool hasGrowth = false;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::CREATURE_GROWTH)
					hasGrowth = true;
			if(!hasGrowth)
				return std::nullopt;
			return CampaignBonusDoubleCreatureGrowth{0}; // tier=0: player chooses after
		}
		case BonusCategory::DOUBLE_TOWN_CREATURES:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_TOWN_CREATURES)
					return std::nullopt;
			bool hasTownCre = false;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::TOWN_CREATURES)
					hasTownCre = true;
			if(!hasTownCre)
				return std::nullopt;
			return CampaignBonusDoubleTownCreatures{0}; // tier=0: player chooses after
		}
		case BonusCategory::DOUBLE_CREATURE_BUFF:
		{
			int maxAllowed = state.hasPromotedStageRule(RoguelikeStageRuleType::MELEE_SPEED_BONUS) ? 2 : 1;
			int existing = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_CREATURE_BUFF)
					++existing;
			if(existing >= maxAllowed)
				return std::nullopt;
			bool hasBuff = false;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::CREATURE_DEF_BUFF ||
				   pb.getType() == CampaignBonusType::CREATURE_ATK_BUFF)
					hasBuff = true;
			if(!hasBuff)
				return std::nullopt;
			return CampaignBonusDoubleCreatureBuff{0}; // tier=0: player chooses after
		}
		case BonusCategory::DOUBLE_INCOME:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_INCOME)
					return std::nullopt;
			// Weighted pick: whichever income type has more accumulated % is more likely.
			int goldTotal = 0, resTotalWO = 0;
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::INCOME_GOLD)
					goldTotal += pb.getValue<CampaignBonusIncomeGold>().percent;
				if(pb.getType() == CampaignBonusType::INCOME_WOODORE)
					resTotalWO += pb.getValue<CampaignBonusIncomeWoodOre>().percent;
			}
			if(goldTotal == 0 && resTotalWO == 0)
				return std::nullopt;
			bool pickGold;
			if(goldTotal == 0) pickGold = false;
			else if(resTotalWO == 0) pickGold = true;
			else pickGold = rng.nextInt(0, goldTotal + resTotalWO - 1) < goldTotal;
			return CampaignBonusDoubleIncome{pickGold};
		}
		case BonusCategory::DOUBLE_STARTING_RESOURCE:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
					return std::nullopt;
			bool hasNonGoldRes = false;
			for(const auto & pb : state.getPersistentBonuses())
			{
				if(pb.getType() != CampaignBonusType::RESOURCE)
					continue;
				const auto r = pb.getValue<CampaignBonusStartingResources>().resource.toEnum();
				if(r != EGameResID::GOLD)
					hasNonGoldRes = true;
			}
			if(!hasNonGoldRes)
				return std::nullopt;
			return CampaignBonusDoubleStartingResource{GameResID(EGameResID::NONE)};
		}
		case BonusCategory::RETREAT_RECOVERY:
		{
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::RETREAT_RECOVERY)
					return std::nullopt;
			return CampaignBonusRetreatRecovery{50};
		}
		case BonusCategory::EXTRA_REWARD_GROUPS:
		{
			if(isBossNow)
				return std::nullopt;
			if(r > static_cast<int>(RoguelikeBonusRarity::COMMON))
				return std::nullopt;
			return CampaignBonusExtraRewardGroups{2, 1};
		}
		case BonusCategory::MONDAY_GOLD_RESERVE:
			return CampaignBonusMondayGoldReserve{MONDAY_GOLD_RESERVE_PCT[r]};
		case BonusCategory::COMPLETION_TICKET:
		{
			if(state.getRoguelikeTickets() >= 2)
				return std::nullopt;
			return CampaignBonusCompletionTicket{};
		}
		case BonusCategory::SPELL_SPECIALTY:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::UNCOMMON))
				return std::nullopt;

			int existingCount = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::SPELL_SPECIALTY_ENHANCE)
					++existingCount;
			if(existingCount >= 2)
				return std::nullopt;

			if(!lockedHero.hasValue())
				return std::nullopt;
			const CHero * heroType = lockedHero.toHeroType();
			if(!heroType)
				return std::nullopt;

			auto detected = detectSpellSpecialty(heroType);
			if(!detected)
				return std::nullopt;

			auto [spellId, kind, existingAddInfo] = *detected;

			int32_t addInfo = 0;
			if(kind == 0)
			{
				addInfo = 15;
			}
			else if(kind == 1)
			{
				const auto * spell = spellId.toSpell();
				addInfo = (spell && spell->isNegative()) ? -1 : 1;
			}
			else
			{
				addInfo = existingAddInfo / 2;
				if(addInfo == 0)
					addInfo = (existingAddInfo < 0) ? -1 : 1;
			}

			return CampaignBonusSpellSpecialty{strongestHero, spellId, kind, addInfo};
		}
		case BonusCategory::SKILL_SPECIALTY:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::UNCOMMON))
				return std::nullopt;

			int existingCount = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::SKILL_SPECIALTY_ENHANCE)
					++existingCount;
			if(existingCount >= 2)
				return std::nullopt;

			if(!lockedHero.hasValue())
				return std::nullopt;
			const CHero * heroType = lockedHero.toHeroType();
			if(!heroType)
				return std::nullopt;

			auto detected = detectSecondarySkillSpecialty(heroType);
			if(!detected)
				return std::nullopt;

			auto [skill, expertVal] = *detected;
			static const std::array<int, 6> SKILL_SPEC_PCT = {0, 0, 15, 25, 35, 50};
			int enhance = std::max(1, (expertVal * SKILL_SPEC_PCT[r] + 50) / 100);
			return CampaignBonusSkillSpecialty{strongestHero, skill, enhance};
		}
		case BonusCategory::BALLISTA_SPECIALTY:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::UNCOMMON))
				return std::nullopt;

			int existingCount = 0;
			for(const auto & pb : state.getPersistentBonuses())
				if(pb.getType() == CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE)
					++existingCount;
			if(existingCount >= 2)
				return std::nullopt;

			if(!lockedHero.hasValue())
				return std::nullopt;
			const CHero * heroType = lockedHero.toHeroType();
			if(!heroType)
				return std::nullopt;

			if(!detectBallistaSpecialty(heroType))
				return std::nullopt;

			return CampaignBonusBallistaSpecialty{strongestHero, 3, 3};
		}
		case BonusCategory::DRAGON_DEF_BUFF:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::EPIC))
				return std::nullopt;
			if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
				return std::nullopt;
			return CampaignBonusCreatureDefBuff{strongestHero, 7, 15, 150};
		}
		case BonusCategory::DRAGON_ATK_BUFF:
		{
			if(r < static_cast<int>(RoguelikeBonusRarity::EPIC))
				return std::nullopt;
			if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
				return std::nullopt;
			return CampaignBonusCreatureAtkBuff{strongestHero, 7, 15, 40};
		}
		}
	};

	// ---------- Build 4 popups, each with 3 bonuses from distinct categories ----------
	//
	// Main pass (per group):
	//   Build a shuffled pool from categories NOT yet globally used and that pass their
	//   per-category inclusion-probability roll.  The first 5 that produce a valid bonus
	//   fill the group.  globallyUsedCats tracks categories that have been successfully
	//   placed in ANY previous group so the main pass always prefers fresh categories,
	//   maximising cross-popup variety.
	//
	// Fallback pass (per group, only if main pass yielded < 5):
	//   Try every category NOT yet placed in THIS group (ignoring globallyUsedCats).
	//   This relaxes the cross-group uniqueness constraint to guarantee exactly 5 choices.
	//   GOLD (and normally WOOD_ORE / RARE_RES) can NEVER return nullopt, so this
	//   pass is always able to fill any remaining slots — even for the last group
	//   when all fresh categories have been exhausted by earlier groups.
	static constexpr int OPTIONS_PER_GROUP = 5; // player chooses 1 out of 5 per popup

	std::vector<std::vector<CampaignBonus>> bonusGroups(groupCount);
	std::vector<std::set<int>> usedCats(groupCount);
	std::map<int, int> globallyUsedCats; // cat → usage count (main-pass dedup)

	for(int g = 0; g < groupCount; ++g)
	{
		const auto rarity = groupRarities[g];

		// --- Main pass: prefer categories not yet used in any group ---
		static const std::array<int, 6> ARTIFACT_PROB_BY_RARITY = {40, 36, 24, 16, 8, 4};

		std::vector<int> pool;
		pool.reserve(static_cast<int>(BonusCategory::COUNT));
		const bool bruteForceRule = state.hasBuiltInRule(RoguelikeBuiltInRuleType::ATK_DEF_DOUBLED_SP_KN_HALVED);
		auto hasPermRule = [&](RoguelikeStageRuleType rule) {
			return state.hasPromotedStageRule(rule);
		};

		for(int c = 0; c < static_cast<int>(BonusCategory::COUNT); ++c)
		{
			auto cat = static_cast<BonusCategory>(c);

			if(bruteForceRule && (cat == BonusCategory::DOUBLE_POWER || cat == BonusCategory::DOUBLE_KNOWLEDGE))
				continue;

			int maxUses = 1;
			if(bruteForceRule && (cat == BonusCategory::DOUBLE_ATK || cat == BonusCategory::DOUBLE_DEF))
				maxUses = 2;
			if(hasPermRule(RoguelikeStageRuleType::XP_GAIN_HALVED) && cat == BonusCategory::DOUBLE_HERO_EXP)
				maxUses = std::max(maxUses, 2);
			if(hasPermRule(RoguelikeStageRuleType::STARTING_ARMY_HALVED) && cat == BonusCategory::DOUBLE_CREATURE_STACK)
				maxUses = std::max(maxUses, 3);
			if(hasPermRule(RoguelikeStageRuleType::MELEE_SPEED_BONUS) && cat == BonusCategory::DOUBLE_CREATURE_BUFF)
				maxUses = std::max(maxUses, 2);
			if(hasPermRule(RoguelikeStageRuleType::AI_ATTACK_INCREASED) && cat == BonusCategory::DOUBLE_ATK)
				maxUses = std::max(maxUses, 2);
			if(hasPermRule(RoguelikeStageRuleType::AI_DEFENSE_INCREASED) && cat == BonusCategory::DOUBLE_DEF)
				maxUses = std::max(maxUses, 2);
			if(globallyUsedCats[c] >= maxUses)
				continue;

			if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::BARRACKS_ONLY)
				&& cat == BonusCategory::BUILDING)
				continue;
			if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::FIXED_INCOME_4000)
				&& cat == BonusCategory::INCOME_GOLD)
				continue;
			if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
				&& (cat == BonusCategory::CREATURE || cat == BonusCategory::CREATURE_UPGRADE))
				continue;
			if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES)
				&& (cat == BonusCategory::WOOD_ORE || cat == BonusCategory::RARE_RES))
				continue;
			if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
				&& (cat == BonusCategory::DRAGON_DEF_BUFF || cat == BonusCategory::DRAGON_ATK_BUFF))
				continue;

			// DOUBLE_* bonuses only appear from stage 5 onward.
			if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
			   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE)
			   && state.conqueredScenarios().size() < 4)
				continue;

			// DOUBLE_* categories use per-mille (‰) probability; others use percent.
			if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
			   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE))
			{
				int probPermille = DOUBLE_BONUS_PROB_BY_RARITY_PERMILLE[static_cast<int>(rarity)];
				if(rng.nextInt(0, 999) < probPermille)
					pool.push_back(c);
				continue;
			}

			int prob = CATEGORY_INCLUDE_PROB[c];
			if(c == static_cast<int>(BonusCategory::ARTIFACT))
				prob = ARTIFACT_PROB_BY_RARITY[static_cast<int>(rarity)];

			if(c == static_cast<int>(BonusCategory::SECONDARY_SKILL)
				&& state.hasBuiltInRule(RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR))
				prob = std::min(prob * 2, 99);

			if(hasPermRule(RoguelikeStageRuleType::AI_KNOWLEDGE_INCREASED)
			   && cat == BonusCategory::PRIMARY_SKILL)
				prob = std::min(prob + 15, 99);

			if(hasPermRule(RoguelikeStageRuleType::AI_EXTRA_ARTIFACT)
			   && cat == BonusCategory::ARTIFACT)
				prob = std::min(prob + 10, 99);

			if(hasPermRule(RoguelikeStageRuleType::AI_DAILY_EXPERIENCE)
			   && cat == BonusCategory::SECONDARY_SKILL)
				prob = std::min(prob * 2, 99);

			if(hasPermRule(RoguelikeStageRuleType::AI_TIER2_STATS_BUFFED)
			   && cat == BonusCategory::CREATURE_DEF_BUFF)
				prob = std::min(prob * 2, 99);

			if(hasPermRule(RoguelikeStageRuleType::AI_TIER3_STATS_BUFFED)
			   && cat == BonusCategory::CREATURE_ATK_BUFF)
				prob = std::min(prob * 2, 99);

			if(rng.nextInt(0, 99) < prob)
				pool.push_back(c);
		}
		for(int i = static_cast<int>(pool.size()) - 1; i > 0; --i)
			std::swap(pool[i], pool[rng.nextInt(0, i)]);

		std::vector<CampaignBonus> group;
		group.reserve(OPTIONS_PER_GROUP);

		// --- Constituent injection: if the player partially owns any combined
		// artifact(s), there is a single 5% chance per popup group to inject
		// one sibling constituent as an extra option.  Only one roll is made
		// regardless of how many combined artifacts are being assembled.
		// The injected constituent counts as the ARTIFACT slot for this
		// group — the ARTIFACT category is marked as used so the total
		// artifact appearance rate stays unchanged.
		// Constituents must belong to a tier allowed at the current rarity. ---
		constexpr int CONSTITUENT_INJECT_PCT = 5;
		const int rarityInt = static_cast<int>(rarity);
		if(!wantedConstituents.empty() && rng.nextInt(0, 99) < CONSTITUENT_INJECT_PCT)
		{
			std::vector<ArtifactID> constituentCandidates;
			for(const auto & aid : artifactsPool)
			{
				if(!wantedConstituents.count(aid))
					continue;
				const auto * art = aid.toArtifact();
				if(!art)
					continue;
				if(artTierWeightAtRarity(artPriceTier(art), rarityInt) <= 0)
					continue;
				constituentCandidates.push_back(aid);
			}

			if(!constituentCandidates.empty())
			{
				constexpr int CONSTITUENT_BOOST = 10;
				const ArtifactID picked = weightedPickRemove(rng, constituentCandidates,
					[&](ArtifactID) -> int { return CONSTITUENT_BOOST; });
				artifactsPool.erase(std::remove(artifactsPool.begin(), artifactsPool.end(), picked), artifactsPool.end());
				wantedConstituents.erase(picked);

				CampaignBonus constituentBonus = CampaignBonusArtifact{strongestHero, picked};
				constituentBonus.roguelikeRarity = static_cast<int8_t>(rarity);
				group.push_back(std::move(constituentBonus));

				const int artCat = static_cast<int>(BonusCategory::ARTIFACT);
				usedCats[g].insert(artCat);
				++globallyUsedCats[artCat];
			}
		}

		for(const int cat : pool)
		{
			if(static_cast<int>(group.size()) >= OPTIONS_PER_GROUP)
				break;
			if(usedCats[g].count(cat))
				continue;
			auto opt = buildBonus(static_cast<BonusCategory>(cat), rarity);
			if(!opt.has_value())
				continue;
			opt->roguelikeRarity = static_cast<int8_t>(rarity);
			group.push_back(std::move(*opt));
			usedCats[g].insert(cat);
			++globallyUsedCats[cat];
		}

		// --- Fallback pass: if still < OPTIONS_PER_GROUP, try ALL categories not yet in this group ---
		// Cross-group uniqueness is relaxed here so that unconditional categories
		// (GOLD, and normally WOOD_ORE / RARE_RES) can fill remaining slots even
		// when every "fresh" category has already been consumed by earlier groups.
		// One-time categories (once-per-campaign) are NEVER relaxed — they must
		// appear in at most one group to prevent duplicate selection within a stage.
		static const std::set<int> ONE_TIME_CATS = {
			static_cast<int>(BonusCategory::EXTRA_HERO),
			static_cast<int>(BonusCategory::EXTRA_HERO_EXP),
			static_cast<int>(BonusCategory::EXTRA_HERO_BUILD),
			static_cast<int>(BonusCategory::EXTRA_HERO_FIXED_CHOICE),
			static_cast<int>(BonusCategory::EXTRA_HERO_PRIMARY_SKILL),
			static_cast<int>(BonusCategory::EXTRA_HERO_SECONDARY_SKILL),
			static_cast<int>(BonusCategory::EXTRA_HERO_SPELL),
			static_cast<int>(BonusCategory::REVEAL_AI_RANGE),
			static_cast<int>(BonusCategory::REVEAL_AI_STATS),
			static_cast<int>(BonusCategory::MOVEMENT_CAP),
			static_cast<int>(BonusCategory::EXTRA_HERO_EXTRA_BUILD),
			static_cast<int>(BonusCategory::EXTRA_HERO_RECRUIT_DISCOUNT),
			static_cast<int>(BonusCategory::DOUBLE_ATK),
			static_cast<int>(BonusCategory::DOUBLE_DEF),
			static_cast<int>(BonusCategory::DOUBLE_POWER),
			static_cast<int>(BonusCategory::DOUBLE_KNOWLEDGE),
			static_cast<int>(BonusCategory::DOUBLE_HERO_EXP),
			static_cast<int>(BonusCategory::DOUBLE_CREATURE_STACK),
			static_cast<int>(BonusCategory::DOUBLE_CREATURE_GROWTH),
			static_cast<int>(BonusCategory::DOUBLE_TOWN_CREATURES),
			static_cast<int>(BonusCategory::DOUBLE_CREATURE_BUFF),
			static_cast<int>(BonusCategory::DOUBLE_INCOME),
			static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE),
			static_cast<int>(BonusCategory::RETREAT_RECOVERY),
			static_cast<int>(BonusCategory::EXTRA_REWARD_GROUPS),
			static_cast<int>(BonusCategory::MORALE),
			static_cast<int>(BonusCategory::LUCK),
			static_cast<int>(BonusCategory::SKILL_SPECIALTY),
		};
		if(static_cast<int>(group.size()) < OPTIONS_PER_GROUP)
		{
			logGlobal->warn("Roguelike bonus group %d has only %d options - running fallback (cross-group reuse allowed)", g, static_cast<int>(group.size()));

			std::vector<int> fallbackPool;
			fallbackPool.reserve(static_cast<int>(BonusCategory::COUNT));
			for(int c = 0; c < static_cast<int>(BonusCategory::COUNT); ++c)
			{
				if(usedCats[g].count(c))
					continue;
				auto fbCat = static_cast<BonusCategory>(c);
				if(bruteForceRule && (fbCat == BonusCategory::DOUBLE_POWER || fbCat == BonusCategory::DOUBLE_KNOWLEDGE))
					continue;
				if(ONE_TIME_CATS.count(c))
				{
					int fbMaxUses = 1;
					if(bruteForceRule && (fbCat == BonusCategory::DOUBLE_ATK || fbCat == BonusCategory::DOUBLE_DEF))
						fbMaxUses = 2;
					if(hasPermRule(RoguelikeStageRuleType::XP_GAIN_HALVED) && fbCat == BonusCategory::DOUBLE_HERO_EXP)
						fbMaxUses = std::max(fbMaxUses, 2);
					if(hasPermRule(RoguelikeStageRuleType::STARTING_ARMY_HALVED) && fbCat == BonusCategory::DOUBLE_CREATURE_STACK)
						fbMaxUses = std::max(fbMaxUses, 3);
					if(hasPermRule(RoguelikeStageRuleType::MELEE_SPEED_BONUS) && fbCat == BonusCategory::DOUBLE_CREATURE_BUFF)
						fbMaxUses = std::max(fbMaxUses, 2);
					if(hasPermRule(RoguelikeStageRuleType::AI_ATTACK_INCREASED) && fbCat == BonusCategory::DOUBLE_ATK)
						fbMaxUses = std::max(fbMaxUses, 2);
					if(hasPermRule(RoguelikeStageRuleType::AI_DEFENSE_INCREASED) && fbCat == BonusCategory::DOUBLE_DEF)
						fbMaxUses = std::max(fbMaxUses, 2);
					if(globallyUsedCats[c] >= fbMaxUses)
						continue;
				}
				if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::BARRACKS_ONLY)
					&& fbCat == BonusCategory::BUILDING)
					continue;
				if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::FIXED_INCOME_4000)
					&& fbCat == BonusCategory::INCOME_GOLD)
					continue;
				if(state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
					&& (fbCat == BonusCategory::CREATURE || fbCat == BonusCategory::CREATURE_UPGRADE))
					continue;
				if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
					&& (fbCat == BonusCategory::DRAGON_DEF_BUFF || fbCat == BonusCategory::DRAGON_ATK_BUFF))
					continue;
				// DOUBLE_* bonuses only appear from stage 5 onward.
				if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
				   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE)
				   && state.conqueredScenarios().size() < 4)
					continue;
				// DOUBLE_* use per-mille roll; others use percent.
				if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
				   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE))
				{
					if(rng.nextInt(0, 999) >= DOUBLE_BONUS_PROB_BY_RARITY_PERMILLE[static_cast<int>(rarity)])
						continue;
				}
				else if(CATEGORY_INCLUDE_PROB[c] < 50 && rng.nextInt(0, 99) >= CATEGORY_INCLUDE_PROB[c])
					continue;
				fallbackPool.push_back(c);
			}
			for(int i = static_cast<int>(fallbackPool.size()) - 1; i > 0; --i)
				std::swap(fallbackPool[i], fallbackPool[rng.nextInt(0, i)]);

			for(const int cat : fallbackPool)
			{
				if(static_cast<int>(group.size()) >= OPTIONS_PER_GROUP)
					break;
				auto opt = buildBonus(static_cast<BonusCategory>(cat), rarity);
				if(!opt.has_value())
					continue;
				opt->roguelikeRarity = static_cast<int8_t>(rarity);
				group.push_back(std::move(*opt));
				usedCats[g].insert(cat);
				++globallyUsedCats[cat];
			}
		}

		bonusGroups[g] = std::move(group);
	}

	// --- Generate refresh pool: per-rarity round-robin for reroll support ---
	// For each original group's rarity, generate REFRESH_POOL_ROUNDS pool groups.
	// This ensures each rarity has enough diverse options for repeated refreshes.
	const int refreshPoolSize = groupCount * REFRESH_POOL_ROUNDS;
	const int totalGroups = groupCount + refreshPoolSize;
	bonusGroups.resize(totalGroups);
	usedCats.resize(totalGroups);

	std::vector<RoguelikeBonusRarity> allGroupRarities = groupRarities;
	allGroupRarities.reserve(totalGroups);
	for(int round = 0; round < REFRESH_POOL_ROUNDS; ++round)
		for(int g = 0; g < groupCount; ++g)
			allGroupRarities.push_back(groupRarities[g]);

	for(int g = groupCount; g < totalGroups; ++g)
	{
		const auto rarity = allGroupRarities[g];
		std::vector<int> pool;
		pool.reserve(static_cast<int>(BonusCategory::COUNT));
		for(int c = 0; c < static_cast<int>(BonusCategory::COUNT); ++c)
		{
			if(globallyUsedCats.count(c) && globallyUsedCats[c] >= 2)
				continue;
			const auto cat = static_cast<BonusCategory>(c);
			if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
				&& (cat == BonusCategory::DRAGON_DEF_BUFF || cat == BonusCategory::DRAGON_ATK_BUFF))
				continue;
			if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
			   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE)
			   && state.conqueredScenarios().size() < 4)
				continue;
			const int prob = CATEGORY_INCLUDE_PROB[c];
			if(prob < 100 && rng.nextInt(0, 99) >= prob)
				continue;
			pool.push_back(c);
		}
		for(int i = static_cast<int>(pool.size()) - 1; i > 0; --i)
			std::swap(pool[i], pool[rng.nextInt(0, i)]);

		std::vector<CampaignBonus> group;
		std::set<int> usedInGroup;
		for(int c : pool)
		{
			if(static_cast<int>(group.size()) >= OPTIONS_PER_GROUP)
				break;
			if(usedInGroup.count(c))
				continue;
			auto bonus = buildBonus(static_cast<BonusCategory>(c), rarity);
			if(bonus.has_value())
			{
				group.push_back(std::move(*bonus));
				usedInGroup.insert(c);
			}
		}
		// Fallback: fill remaining slots from any unused category
		if(static_cast<int>(group.size()) < OPTIONS_PER_GROUP)
		{
			std::vector<int> fallbackPool;
			for(int c = 0; c < static_cast<int>(BonusCategory::COUNT); ++c)
			{
				if(usedInGroup.count(c))
					continue;
				const auto fbCat = static_cast<BonusCategory>(c);
				if(!state.hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY)
					&& (fbCat == BonusCategory::DRAGON_DEF_BUFF || fbCat == BonusCategory::DRAGON_ATK_BUFF))
					continue;
				if(c >= static_cast<int>(BonusCategory::DOUBLE_ATK)
				   && c <= static_cast<int>(BonusCategory::DOUBLE_STARTING_RESOURCE)
				   && state.conqueredScenarios().size() < 4)
					continue;
				fallbackPool.push_back(c);
			}
			for(int i = static_cast<int>(fallbackPool.size()) - 1; i > 0; --i)
				std::swap(fallbackPool[i], fallbackPool[rng.nextInt(0, i)]);
			for(int c : fallbackPool)
			{
				if(static_cast<int>(group.size()) >= OPTIONS_PER_GROUP)
					break;
				auto bonus = buildBonus(static_cast<BonusCategory>(c), rarity);
				if(bonus.has_value())
				{
					group.push_back(std::move(*bonus));
					usedInGroup.insert(c);
				}
			}
		}
		bonusGroups[g] = std::move(group);
	}

	// Flatten all groups (original + refresh pool) into bonusesToChoose
	std::vector<CampaignBonus> result;
	result.reserve(totalGroups * OPTIONS_PER_GROUP);
	for(const auto & group : bonusGroups)
		result.insert(result.end(), group.begin(), group.end());

	travelOut.bonusesToChoose = std::move(result);
	travelOut.originalGroupCount = groupCount;
	travelOut.groupRarities.clear();
	travelOut.groupRarities.reserve(allGroupRarities.size());
	for(const auto & r : allGroupRarities)
		travelOut.groupRarities.push_back(static_cast<int8_t>(r));

	logGlobal->info("Roguelike bonuses generated: %d original groups + %d refresh pool groups (%d rounds) = %d total options",
		groupCount, refreshPoolSize, REFRESH_POOL_ROUNDS, static_cast<int>(travelOut.bonusesToChoose.size()));
}

// Build a CMapGenOptions with all player/water/size constraints set, but NO template.
// The caller is responsible for calling options->setMapTemplate(ptr) with the chosen template.
// setMapTemplate auto-adjusts levels to match the template's requirements.
// aiCount:      number of AI opponents (3..5).
// aiGroupCount: number of AI alliance groups (1=all together, 2=two alliances, aiCount=free-for-all).
// stageSeed:    used to deterministically shuffle AI team assignments.
std::shared_ptr<CMapGenOptions> createRoguelikeMapGenOptions(
	const CampaignState * state, CampaignScenarioID scenarioId,
	int aiCount, int aiGroupCount, int32_t stageSeed)
{
	auto options = std::make_shared<CMapGenOptions>();
	options->setMonsterStrength(EMonsterStrength::GLOBAL_STRONG);
	options->setWidth(CMapHeader::MAP_SIZE_SMALL);
	options->setHeight(CMapHeader::MAP_SIZE_SMALL);
	options->setWaterContent(EWaterContent::NONE);
	options->setCompOnlyPlayerCount(0);

	// 1 human + aiCount AI players
	options->setHumanOrCpuPlayerCount(static_cast<si8>(1 + aiCount));
	// teamCount=0: each player that lacks an explicit team gets their own team.
	// Since we assign all teams explicitly below, this value is effectively unused.
	options->setTeamCount(0);

	const PlayerColor humanColor(0);
	options->setPlayerTypeForStandardPlayer(humanColor, EPlayerType::HUMAN);
	for(int i = 1; i <= aiCount; ++i)
		options->setPlayerTypeForStandardPlayer(PlayerColor(i), EPlayerType::AI);

	// Human always fights alone on team 0.
	options->setPlayerTeam(humanColor, TeamID(0));

	// Distribute AIs across aiGroupCount alliance groups (TeamID 1..aiGroupCount).
	// Round-robin ensures every group gets at least one AI, then shuffle randomly.
	std::vector<TeamID> aiTeams;
	for(int i = 0; i < aiCount; ++i)
		aiTeams.push_back(TeamID(i % aiGroupCount + 1));

	// Deterministic shuffle so the same stage always produces the same alliance layout.
	std::mt19937 teamRng(static_cast<uint32_t>(stageSeed) ^ 0xC0FFEE42u);
	std::shuffle(aiTeams.begin(), aiTeams.end(), teamRng);

	for(int i = 0; i < aiCount; ++i)
		options->setPlayerTeam(PlayerColor(i + 1), aiTeams[i]);

	const char * allianceDesc =
		(aiGroupCount == 1)       ? "all together (2 factions)" :
		(aiGroupCount == aiCount) ? "free-for-all"               :
		                            "split alliances";
	logGlobal->info("Roguelike map options: %d AI(s) in %d group(s) — %s",
		aiCount, aiGroupCount, allianceDesc);

	if(state->isDraftLocked())
	{
		const auto lockedFaction = state->getLockedFaction();
		const auto lockedHero    = state->getLockedHero();
		logGlobal->info("Roguelike map options lock: scenario=%d faction=%d hero=%d",
			scenarioId.getNum(), lockedFaction.getNum(), lockedHero.getNum());

		if(lockedFaction.isValid())
			options->setStartingTownForPlayer(humanColor, lockedFaction);
		else
			logGlobal->warn("Roguelike map options lock has invalid faction=%d, skipping forced town", lockedFaction.getNum());

		if(lockedHero.hasValue())
			options->setStartingHeroForPlayer(humanColor, lockedHero);
		else
			logGlobal->warn("Roguelike map options lock has invalid hero=%d, skipping forced hero", lockedHero.getNum());
	}

	return options;
}

// Collect all RMG templates that are native to small maps (minSize ≤ 36×36) and
// that match our player count / water constraints. Returns an empty vector only if
// there are literally no templates installed — which should never happen.
// Results are shuffled deterministically using stageSeed so the same stage always
// starts from the same template order, providing reproducible behaviour on the first
// attempt while cycling through variety when retrying.
// When singleLayerOnly is true, only templates without underground (maxSize.z == 1)
// are returned — used for early stages to guarantee faster, smaller maps.
std::vector<const CRmgTemplate *> collectSmallRoguelikeTemplates(CampaignScenarioID scenarioId, int32_t stageSeed, int aiCount, bool singleLayerOnly = false)
{
	// Use a probe options object purely to get a player-count-aware filtered list.
	// For single-layer mode we probe with levels=1; otherwise levels=2 (S+U) which
	// is the larger of the two valid small sizes and also matches S-only templates
	// whose total area falls within the range.
	CMapGenOptions probe;
	probe.setWidth(CMapHeader::MAP_SIZE_SMALL);
	probe.setHeight(CMapHeader::MAP_SIZE_SMALL);
	probe.setLevels(singleLayerOnly ? 1 : 2);
	probe.setWaterContent(EWaterContent::NONE);
	probe.setCompOnlyPlayerCount(0);
	probe.setHumanOrCpuPlayerCount(static_cast<si8>(1 + aiCount));

	auto candidates = probe.getPossibleTemplates();

	// Keep only templates whose minimum size is at most Small (36×36) — this
	// excludes "any-size" templates whose minSize is Medium or larger, which would
	// cram too many large zones into a tiny 36×36 map and cause connectivity failures.
	// When singleLayerOnly is set, also reject any template whose max size includes
	// underground (z > 1).
	candidates.erase(
		std::remove_if(candidates.begin(), candidates.end(),
			[singleLayerOnly](const CRmgTemplate * t)
			{
				const auto [minSz, maxSz] = t->getMapSizes();
				if(minSz.x > CMapHeader::MAP_SIZE_SMALL || minSz.y > CMapHeader::MAP_SIZE_SMALL)
					return true;
				if(singleLayerOnly && maxSz.z > 1)
					return true;
				return false;
			}),
		candidates.end());

	// Deterministic shuffle: same stage always starts from the same ordering.
	CRandomGenerator rng(stageSeed);
	for(int i = static_cast<int>(candidates.size()) - 1; i > 0; --i)
		std::swap(candidates[i], candidates[rng.nextInt(0, i)]);

	return candidates;
}

// Find a template by its display name by iterating all loaded templates.
// We cannot use CRmgTemplateStorage::getTemplate(name) because templates are
// stored under a "scope:name" composite key, not the bare name.
const CRmgTemplate * findTemplateByName(const std::string & name)
{
	for(const auto * tmpl : LIBRARY->tplh->getTemplates())
		if(tmpl->getName() == name)
			return tmpl;
	return nullptr;
}
}

void CampaignScenario::loadPreconditionRegions(ui32 regions)
{
	for (int i=0; i<32; i++) //for each bit in region. h3c however can only hold up to 16
	{
		if ( (1 << i) & regions)
			preconditionRegions.insert(static_cast<CampaignScenarioID>(i));
	}
}

bool CampaignHeader::playerSelectedDifficulty() const
{
	return difficultyChosenByPlayer;
}

bool CampaignHeader::isRoguelikeMode() const
{
	return roguelikeMode;
}

CampaignVersion CampaignHeader::getFormat() const
{
	return version;
}

std::string CampaignHeader::getDescriptionTranslated() const
{
	return description.toString();
}

std::string CampaignHeader::getNameTranslated() const
{
	return name.toString();
}

std::string CampaignHeader::getAuthor() const
{
	return authorContact.toString();
}

std::string CampaignHeader::getAuthorContact() const
{
	return authorContact.toString();
}

std::string CampaignHeader::getCampaignVersion() const
{
	return campaignVersion.toString();
}

time_t CampaignHeader::getCreationDateTime() const
{
	return creationDateTime;
}

std::string CampaignHeader::getFilename() const
{
	return filename;
}

std::string CampaignHeader::getModName() const
{
	return modName;
}

std::string CampaignHeader::getEncoding() const
{
	return encoding;
}

AudioPath CampaignHeader::getMusic() const
{
	return music;
}

ImagePath CampaignHeader::getLoadingBackground() const
{
	return loadingBackground;
}

ImagePath CampaignHeader::getVideoRim() const
{
	return videoRim;
}

VideoPath CampaignHeader::getIntroVideo() const
{
	return introVideo;
}

VideoPath CampaignHeader::getOutroVideo() const
{
	return outroVideo;
}

const CampaignRegions & CampaignHeader::getRegions() const
{
	return campaignRegions;
}

TextContainerRegistrable & CampaignHeader::getTexts()
{
	return textContainer;
}

bool CampaignState::isConquered(CampaignScenarioID whichScenario) const
{
	return vstd::contains(mapsConquered, whichScenario);
}

bool CampaignState::isAvailable(CampaignScenarioID whichScenario) const
{
	//check for void scenraio
	if (!scenario(whichScenario).isNotVoid())
	{
		return false;
	}

	if (vstd::contains(mapsConquered, whichScenario))
	{
		return false;
	}
	//check preconditioned regions
	for (auto const & it : scenario(whichScenario).preconditionRegions)
	{
		if (!vstd::contains(mapsConquered, it))
			return false;
	}
	return true;
}

bool CampaignScenario::isNotVoid() const
{
	return !mapName.empty();
}

std::set<HeroTypeID> CampaignState::getReservedHeroes() const
{
	std::set<HeroTypeID> result;

	// Roguelike campaign maps are generated dynamically.
	// Scanning all scenario headers here would generate every stage map during startup,
	// which is expensive and can destabilize generation flow.
	if(isRoguelikeCampaign())
		return result;

	for (auto const & scenarioID : allScenarios())
	{
		if (isConquered(scenarioID))
			continue;

		auto header = getMapHeader(scenarioID);

		result.insert(header->reservedCampaignHeroes.begin(), header->reservedCampaignHeroes.end());
	}

	return result;
}

std::shared_ptr<CGHeroInstance> CampaignState::strongestHero(CampaignScenarioID scenarioId, const PlayerColor & owner) const
{
	std::function<bool(const JsonNode & node)> isOwned = [&](const JsonNode & node)
	{
		auto h = CampaignState::crossoverDeserialize(node, nullptr);
		bool result = h->tempOwner == owner;
		return result;
	};
	auto ownedHeroes = scenarioHeroPool.at(scenarioId) | boost::adaptors::filtered(isOwned);

	if (ownedHeroes.empty())
		return nullptr;

	return CampaignState::crossoverDeserialize(ownedHeroes.front(), nullptr);
}

/// Returns heroes that can be instantiated as hero placeholders by power
const std::vector<JsonNode> & CampaignState::getHeroesByPower(CampaignScenarioID scenarioId) const
{
	static const std::vector<JsonNode> emptyVector;

	if (scenarioHeroPool.count(scenarioId))
		return scenarioHeroPool.at(scenarioId);

	return emptyVector;
}

/// Returns hero for instantiation as placeholder by type
/// May return empty JsonNode if such hero was not found
const JsonNode & CampaignState::getHeroByType(HeroTypeID heroID) const
{
	static const JsonNode emptyNode;

	if (!getReservedHeroes().count(heroID))
		return emptyNode;

	if (!globalHeroPool.count(heroID))
		return emptyNode;

	return globalHeroPool.at(heroID);
}

int CampaignState::getAffinityWeight(int category, int subOption) const
{
	auto catIt = roguelikeAffinityWeights.find(category);
	if(catIt == roguelikeAffinityWeights.end())
		return AFFINITY_BASE;
	auto subIt = catIt->second.find(subOption);
	if(subIt == catIt->second.end())
		return AFFINITY_BASE;
	return subIt->second;
}

void CampaignState::updateAffinityWeights(CampaignScenarioID mapId)
{
	const auto & bonuses = scenario(mapId).travelOptions.bonusesToChoose;
	if(bonuses.empty())
	{
		logGlobal->info("Roguelike AFFINITY update (scenario=%d): no bonuses to process", mapId.getNum());
		return;
	}

	const auto chosenIds = getBonusIDs(mapId);
	if(chosenIds.empty())
	{
		logGlobal->info("Roguelike AFFINITY update (scenario=%d): no chosen bonus IDs", mapId.getNum());
		return;
	}

	logGlobal->info("Roguelike AFFINITY update START (scenario=%d): %d groups, %d total bonuses",
		mapId.getNum(), static_cast<int>(chosenIds.size()), static_cast<int>(bonuses.size()));

	static constexpr int OPTIONS_PER_GROUP = 5;
	const int groupCount = static_cast<int>(chosenIds.size());

	for(int g = 0; g < groupCount; ++g)
	{
		const int groupStart = g * OPTIONS_PER_GROUP;
		const int groupEnd = std::min(groupStart + OPTIONS_PER_GROUP, static_cast<int>(bonuses.size()));
		const int chosenFlat = static_cast<int>(chosenIds[g]);

		for(int flatIdx = groupStart; flatIdx < groupEnd; ++flatIdx)
		{
			auto key = extractAffinityKey(bonuses[flatIdx]);
			if(!key.has_value())
				continue;

			auto & [cat, sub] = *key;
			const bool wasChosen = (flatIdx == chosenFlat);

			// CREATURE category: skip untracked or at-baseline creatures on miss.
			// Only decay creatures previously boosted above AFFINITY_BASE.
			if(cat == AFFINITY_CAT_CREATURE && !wasChosen)
			{
				auto catIt = roguelikeAffinityWeights.find(cat);
				if(catIt == roguelikeAffinityWeights.end())
					continue;
				auto subIt = catIt->second.find(sub);
				if(subIt == catIt->second.end() || subIt->second <= AFFINITY_BASE)
					continue;
			}

			int & weight = roguelikeAffinityWeights[cat][sub];
			const int oldWeight = (weight == 0) ? AFFINITY_BASE : weight;
			if(weight == 0)
				weight = AFFINITY_BASE;

			const int rIdx = std::clamp(static_cast<int>(bonuses[flatIdx].roguelikeRarity), 0, 5);

			if(wasChosen)
			{
				if(weight < AFFINITY_MAX[rIdx])
					weight = std::min(weight + AFFINITY_BOOST[rIdx], AFFINITY_MAX[rIdx]);
			}
			else
			{
				const int floor = (cat == AFFINITY_CAT_CREATURE) ? AFFINITY_BASE : AFFINITY_MIN[rIdx];
				if(weight > floor)
					weight = std::max(weight - AFFINITY_DECAY[rIdx], floor);
			}

			const char * catName = (cat >= 0 && cat <= 4) ? AFFINITY_CAT_NAMES[cat] : "?";
			std::string subName;
			if(cat == AFFINITY_CAT_PRIMARY_SKILL && sub >= 0 && sub < 4)
				subName = PRIMARY_STAT_NAMES[sub];
			else if(cat == AFFINITY_CAT_CREATURE)
			{
				const auto * cr = CreatureID(sub).toCreature();
				subName = cr ? cr->getNameSingularTranslated() : ("cid" + std::to_string(sub));
			}
			else
				subName = "tier" + std::to_string(sub);

			logGlobal->info("  group %d idx %d [%s]: %s %s=%s %d → %d (%s%d, clamp [%d,%d])",
				g, flatIdx, RARITY_NAMES[rIdx].c_str(), catName, subName,
				wasChosen ? "CHOSEN" : "skipped",
				oldWeight, weight,
				wasChosen ? "+" : "-",
				wasChosen ? AFFINITY_BOOST[rIdx] : AFFINITY_DECAY[rIdx],
				AFFINITY_MIN[rIdx], AFFINITY_MAX[rIdx]);
		}
	}

	logGlobal->info("Roguelike AFFINITY state after update (scenario=%d):", mapId.getNum());
	for(const auto & [cat, subs] : roguelikeAffinityWeights)
	{
		const char * catName = (cat >= 0 && cat <= 4) ? AFFINITY_CAT_NAMES[cat] : "?";
		std::string line = "  " + std::string(catName) + ": ";
		for(const auto & [sub, w] : subs)
		{
			if(cat == AFFINITY_CAT_PRIMARY_SKILL && sub >= 0 && sub < 4)
				line += std::string(PRIMARY_STAT_NAMES[sub]) + "=" + std::to_string(w) + " ";
			else if(cat == AFFINITY_CAT_CREATURE)
			{
				const auto * cr = CreatureID(sub).toCreature();
				line += (cr ? cr->getNameSingularTranslated() : ("cid" + std::to_string(sub))) + "=" + std::to_string(w) + " ";
			}
			else
				line += "tier" + std::to_string(sub) + "=" + std::to_string(w) + " ";
		}
		logGlobal->info("%s", line);
	}
}

void CampaignState::initAffinityFromHeroSpecialty()
{
	if(!isDraftLocked())
		return;

	const HeroTypeID heroId = getLockedHero();
	if(!heroId.hasValue())
		return;

	const CHero * hero = heroId.toHeroType();
	if(!hero)
		return;

	static constexpr int SPECIALTY_INITIAL_WEIGHT = 140;

	for(const auto & bonus : hero->specialty)
	{
		const auto * creatureLimiter = dynamic_cast<const CCreatureTypeLimiter *>(bonus->limiter.get());
		if(!creatureLimiter)
			continue;

		const auto * creature = creatureLimiter->creatureID.toCreature();
		if(!creature)
			continue;

		int tier = creature->getLevel();
		if(tier < 1 || tier > 7)
			continue;

		roguelikeAffinityWeights[AFFINITY_CAT_CREATURE_GROWTH][tier] = SPECIALTY_INITIAL_WEIGHT;
		roguelikeAffinityWeights[AFFINITY_CAT_TOWN_CREATURES][tier] = SPECIALTY_INITIAL_WEIGHT;
		roguelikeAffinityWeights[AFFINITY_CAT_CREATURE_STAT_BUFF][tier] = SPECIALTY_INITIAL_WEIGHT;

		roguelikeAffinityWeights[AFFINITY_CAT_CREATURE][creatureLimiter->creatureID.getNum()] = SPECIALTY_INITIAL_WEIGHT;
		for(const auto & upg : creature->upgrades)
			roguelikeAffinityWeights[AFFINITY_CAT_CREATURE][upg.getNum()] = SPECIALTY_INITIAL_WEIGHT;

		logGlobal->info("Roguelike AFFINITY: hero '%s' specialty creature '%s' (tier %d, cid %d) → initial weight %d for GROWTH/TOWN/BUFF/CREATURE",
			hero->getNameTranslated(), creature->getNameSingularTranslated(), tier,
			creatureLimiter->creatureID.getNum(), SPECIALTY_INITIAL_WEIGHT);
		return;
	}

	logGlobal->info("Roguelike AFFINITY: hero '%s' has no creature specialty, affinity starts at base %d",
		hero->getNameTranslated(), AFFINITY_BASE);
}

void CampaignState::setCurrentMapAsConquered(std::vector<CGHeroInstance *> heroes)
{
	boost::range::sort(heroes, [](const CGHeroInstance * a, const CGHeroInstance * b)
	{
		return CGHeroInstance::compareCampaignValue(a, b);
	});

	logGlobal->info("Scenario %d of campaign %s (%s) has been completed", currentMap->getNum(), getFilename(), getNameTranslated());
	logGlobal->info("[PromoteTrace] setCurrentMapAsConquered ENTRY: promotedStageRules.size()=%d stageRulePromotionDone=%d",
		static_cast<int>(promotedStageRules.size()), stageRulePromotionDone ? 1 : 0);

	if(isRoguelikeCampaign())
	{
		stageRulePromotionDone = false;
		mergedStageRules.clear();
		updateAffinityWeights(*currentMap);

		// EXTRA_REWARD_GROUPS lifecycle:
		// 1) Remove entries with delayStages == 0 (applied this stage, now consumed).
		// 2) Decrement delayStages for entries still waiting.
		persistentBonuses.erase(
			std::remove_if(persistentBonuses.begin(), persistentBonuses.end(),
				[](const CampaignBonus & b){
					return b.getType() == CampaignBonusType::EXTRA_REWARD_GROUPS
						&& b.getValue<CampaignBonusExtraRewardGroups>().delayStages == 0;
				}),
			persistentBonuses.end());
		for(auto & pb : persistentBonuses)
		{
			if(pb.getType() != CampaignBonusType::EXTRA_REWARD_GROUPS)
				continue;
			auto erg = pb.getValue<CampaignBonusExtraRewardGroups>();
			if(erg.delayStages > 0)
			{
				--erg.delayStages;
				const int8_t savedRarity = pb.roguelikeRarity;
				pb = CampaignBonus(erg);
				pb.roguelikeRarity = savedRarity;
			}
		}

		const auto currentBonusList = getBonuses(*currentMap);
		logGlobal->info("ROGUELIKE setCurrentMapAsConquered: scenario=%d, bonuses=%d",
			currentMap->getNum(), static_cast<int>(currentBonusList.size()));

		// Snapshot persistent bonuses BEFORE adding current-stage bonuses.
		// DOUBLE_* bonuses use this snapshot to calculate a one-time additive bonus
		// (they must NOT include current-stage base bonuses in the snapshot).
		const auto snapshotBonuses = persistentBonuses;

		// Pass 1: add all non-DOUBLE bonuses first.
		for(const auto & bonus : currentBonusList)
		{
			const auto t = bonus.getType();
			if(t == CampaignBonusType::DOUBLE_PRIMARY_SKILL
			   || t == CampaignBonusType::DOUBLE_HERO_EXP
			   || t == CampaignBonusType::DOUBLE_CREATURE_STACK
			   || t == CampaignBonusType::DOUBLE_CREATURE_GROWTH
			   || t == CampaignBonusType::DOUBLE_TOWN_CREATURES
			   || t == CampaignBonusType::DOUBLE_CREATURE_BUFF
			   || t == CampaignBonusType::DOUBLE_INCOME
			   || t == CampaignBonusType::DOUBLE_STARTING_GOLD
			   || t == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
				continue;
			logGlobal->info("  -> addPersistentBonus type=%d", static_cast<int>(bonus.getType()));
			addPersistentBonus(bonus);
		}

		// Pass 2: process DOUBLE_* bonuses using the snapshot.
		// Each DOUBLE_* is persisted for dedup AND an equivalent base bonus
		// is added with the snapshot amount so doubling is a one-time effect.
		for(const auto & bonus : currentBonusList)
		{
			const auto t = bonus.getType();
			if(t == CampaignBonusType::DOUBLE_PRIMARY_SKILL)
			{
				const auto & val = bonus.getValue<CampaignBonusDoublePrimarySkill>();
				int32_t total = 0;
				for(const auto & pb : snapshotBonuses)
					if(pb.getType() == CampaignBonusType::PRIMARY_SKILL)
					{
						const auto & ps = pb.getValue<CampaignBonusPrimarySkill>();
						if(val.skill >= 0 && val.skill < static_cast<int>(ps.amounts.size()))
							total += ps.amounts[val.skill];
					}
				if(total > 0)
				{
					CampaignBonusPrimarySkill extra;
					extra.hero = HeroTypeID::CAMP_STRONGEST;
					extra.amounts = {};
					extra.amounts[val.skill] = static_cast<uint8_t>(total);
					addPersistentBonus(CampaignBonus(extra));
					logGlobal->info("  DOUBLE_PRIMARY_SKILL: skill=%d snapshot=+%d", val.skill, total);
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_HERO_EXP)
			{
				int64_t totalExp = 0;
				for(const auto & pb : snapshotBonuses)
					if(pb.getType() == CampaignBonusType::HERO_EXPERIENCE)
						totalExp += pb.getValue<CampaignBonusHeroExperience>().experience;
				if(totalExp > 0)
				{
					CampaignBonusHeroExperience extra;
					extra.hero = HeroTypeID::CAMP_STRONGEST;
					extra.experience = totalExp;
					addPersistentBonus(CampaignBonus(extra));
					logGlobal->info("  DOUBLE_HERO_EXP: snapshot=+%lld exp", static_cast<long long>(totalExp));
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_CREATURE_STACK)
			{
				const auto & val = bonus.getValue<CampaignBonusDoubleCreatureStack>();
				if(val.creature != CreatureID::NONE)
				{
					// Build upgrade map from ALL persistent bonuses (snapshot + current-stage Pass 1).
					std::map<CreatureID, CreatureID> upgradeMap;
					for(const auto & pb : persistentBonuses)
						if(pb.getType() == CampaignBonusType::CREATURE_UPGRADE)
						{
							const auto & upg = pb.getValue<CampaignBonusCreatureUpgrade>();
							upgradeMap[upg.fromCreature] = upg.toCreature;
						}

					auto resolveUpgrade = [&](CreatureID cid) -> CreatureID {
						for(int i = 0; i < 10; ++i)
						{
							auto it = upgradeMap.find(cid);
							if(it != upgradeMap.end()) cid = it->second;
							else break;
						}
						return cid;
					};

					// Accumulate full projected army: hero innate + fixedArmy + MONSTER bonuses.
					std::map<CreatureID, int32_t> armyMap;

					if(hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
					{
						armyMap[CreatureID::AZURE_DRAGON] = 1;
						for(const auto & pb : snapshotBonuses)
						{
							if(pb.getType() != CampaignBonusType::MONSTER) continue;
							const auto & m = pb.getValue<CampaignBonusCreatures>();
							if(m.creature == CreatureID::AZURE_DRAGON)
								armyMap[CreatureID::AZURE_DRAGON] += m.amount;
						}
					}
					else
					{
						const HeroTypeID lockedHero = getLockedHero();
						if(lockedHero.hasValue() && hasFixedHeroArmy(lockedHero))
						{
							for(const auto & [cid, cnt] : getFixedHeroArmy(lockedHero))
								armyMap[resolveUpgrade(cid)] += cnt;
						}
						else if(lockedHero.hasValue())
						{
							const CHero * heroType = LIBRARY->heroh->objects[lockedHero.getNum()].get();
							if(heroType)
								for(const auto & stack : heroType->initialArmy)
									if(stack.creature.hasValue())
										armyMap[resolveUpgrade(stack.creature)] +=
											static_cast<int32_t>((stack.minAmount + stack.maxAmount + 1) / 2);
						}

						for(const auto & pb : snapshotBonuses)
						{
							if(pb.getType() != CampaignBonusType::MONSTER) continue;
							const auto & m = pb.getValue<CampaignBonusCreatures>();
							armyMap[resolveUpgrade(m.creature)] += m.amount;
						}

						// Remove excluded creatures.
						for(const auto & pb : snapshotBonuses)
							if(pb.getType() == CampaignBonusType::EXCLUDE_CREATURE)
								armyMap.erase(pb.getValue<CampaignBonusExcludeCreature>().creature);
					}

					auto it = armyMap.find(val.creature);
					if(it != armyMap.end() && it->second > 0)
					{
						CampaignBonusCreatures extra;
						extra.hero = HeroTypeID::CAMP_STRONGEST;
						extra.creature = val.creature;
						extra.amount = it->second;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_CREATURE_STACK: creature=%s snapshot=+%d",
							val.creature.toCreature()->getNamePluralTranslated(), it->second);
					}
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_CREATURE_GROWTH)
			{
				const int tier = bonus.getValue<CampaignBonusDoubleCreatureGrowth>().tier;
				if(tier > 0)
				{
					int32_t total = 0;
					for(const auto & pb : snapshotBonuses)
						if(pb.getType() == CampaignBonusType::CREATURE_GROWTH
						   && pb.getValue<CampaignBonusCreatureGrowth>().tier == tier)
							total += pb.getValue<CampaignBonusCreatureGrowth>().amount;
					if(total > 0)
					{
						CampaignBonusCreatureGrowth extra;
						extra.tier = tier;
						extra.amount = total;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_CREATURE_GROWTH: tier=%d snapshot=+%d", tier, total);
					}
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_TOWN_CREATURES)
			{
				const int tier = bonus.getValue<CampaignBonusDoubleTownCreatures>().tier;
				if(tier > 0)
				{
					int32_t total = 0;
					for(const auto & pb : snapshotBonuses)
						if(pb.getType() == CampaignBonusType::TOWN_CREATURES
						   && pb.getValue<CampaignBonusTownCreatures>().tier == tier)
							total += pb.getValue<CampaignBonusTownCreatures>().amount;
					if(total > 0)
					{
						CampaignBonusTownCreatures extra;
						extra.tier = tier;
						extra.amount = total;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_TOWN_CREATURES: tier=%d snapshot=+%d", tier, total);
					}
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_CREATURE_BUFF)
			{
				const int tier = bonus.getValue<CampaignBonusDoubleCreatureBuff>().tier;
				if(tier > 0)
				{
					for(const auto & pb : snapshotBonuses)
					{
						if(pb.getType() == CampaignBonusType::CREATURE_DEF_BUFF
						   && pb.getValue<CampaignBonusCreatureDefBuff>().tier == tier)
						{
							addPersistentBonus(pb);
							logGlobal->info("  DOUBLE_CREATURE_BUFF: duplicating DEF_BUFF tier=%d", tier);
						}
						if(pb.getType() == CampaignBonusType::CREATURE_ATK_BUFF
						   && pb.getValue<CampaignBonusCreatureAtkBuff>().tier == tier)
						{
							addPersistentBonus(pb);
							logGlobal->info("  DOUBLE_CREATURE_BUFF: duplicating ATK_BUFF tier=%d", tier);
						}
					}
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_INCOME)
			{
				const auto & val = bonus.getValue<CampaignBonusDoubleIncome>();
				if(val.isGold)
				{
					int32_t total = 0;
					for(const auto & pb : snapshotBonuses)
						if(pb.getType() == CampaignBonusType::INCOME_GOLD)
							total += pb.getValue<CampaignBonusIncomeGold>().percent;
					if(total > 0)
					{
						CampaignBonusIncomeGold extra;
						extra.percent = total;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_INCOME gold: snapshot=+%d deci-pct", total);
					}
				}
				else
				{
					int32_t total = 0;
					for(const auto & pb : snapshotBonuses)
						if(pb.getType() == CampaignBonusType::INCOME_WOODORE)
							total += pb.getValue<CampaignBonusIncomeWoodOre>().percent;
					if(total > 0)
					{
						CampaignBonusIncomeWoodOre extra;
						extra.percent = total;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_INCOME resource: snapshot=+%d deci-pct", total);
					}
				}
				addPersistentBonus(bonus);
			}
			else if(t == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
			{
				const auto & val = bonus.getValue<CampaignBonusDoubleStartingResource>();
				if(val.resource != GameResID(EGameResID::NONE))
				{
					int32_t total = 0;
					for(const auto & pb : snapshotBonuses)
					{
						if(pb.getType() != CampaignBonusType::RESOURCE) continue;
						const auto & rv = pb.getValue<CampaignBonusStartingResources>();
						bool match = false;
						switch(rv.resource.toEnum())
						{
							case EGameResID::COMMON:
								match = (val.resource == GameResID(EGameResID::WOOD) || val.resource == GameResID(EGameResID::ORE));
								break;
							case EGameResID::RARE:
								match = (val.resource == GameResID(EGameResID::MERCURY) || val.resource == GameResID(EGameResID::SULFUR)
								      || val.resource == GameResID(EGameResID::CRYSTAL) || val.resource == GameResID(EGameResID::GEMS));
								break;
							default:
								match = (rv.resource == val.resource);
								break;
						}
						if(match)
							total += rv.amount;
					}
					if(total > 0)
					{
						CampaignBonusStartingResources extra;
						extra.resource = val.resource;
						extra.amount = total;
						addPersistentBonus(CampaignBonus(extra));
						logGlobal->info("  DOUBLE_STARTING_RESOURCE: res=%d snapshot=+%d", val.resource.getNum(), total);
					}
				}
				addPersistentBonus(bonus);
			}
		}
	}

	mapsConquered.push_back(*currentMap);
	auto reservedHeroes = getReservedHeroes();

	for (auto * hero : heroes)
	{
		JsonNode node = CampaignState::crossoverSerialize(hero);

		if (reservedHeroes.count(hero->getHeroTypeID()))
		{
			logGlobal->info("Hero crossover: %d (%s) exported to global pool", hero->getHeroTypeID(), hero->getNameTranslated());
			globalHeroPool[hero->getHeroTypeID()] = node;
		}
		else
		{
			logGlobal->info("Hero crossover: %d (%s) exported to scenario pool", hero->getHeroTypeID(), hero->getNameTranslated());
			scenarioHeroPool[*currentMap].push_back(node);
		}
	}

	logGlobal->info("[PromoteTrace] setCurrentMapAsConquered EXIT: promotedStageRules.size()=%d stageRulePromotionDone=%d conqueredCount=%d",
		static_cast<int>(promotedStageRules.size()), stageRulePromotionDone ? 1 : 0,
		static_cast<int>(mapsConquered.size()));
}

std::optional<CampaignBonus> CampaignState::getBonus(CampaignScenarioID which) const
{
	auto bonuses = getBonuses(which);
	if(bonuses.empty())
		return std::nullopt;
	return bonuses.front();
}

std::vector<CampaignBonus> CampaignState::getBonuses(CampaignScenarioID which) const
{
	std::vector<CampaignBonus> result;
	const auto & bonuses = scenario(which).travelOptions.bonusesToChoose;
	const auto ids = getBonusIDs(which);
	logGlobal->info("ROGUELIKE getBonuses: scenario=%d, bonusesToChoose.size=%d, selectedIds=%d",
		which.getNum(), static_cast<int>(bonuses.size()), static_cast<int>(ids.size()));
	for(const auto & bonusId : ids)
	{
		logGlobal->info("  bonusId=%d, valid=%d", static_cast<int>(bonusId), bonusId < bonuses.size() ? 1 : 0);
		if (bonusId < bonuses.size())
		{
			logGlobal->info("    -> type=%d", static_cast<int>(bonuses[bonusId].getType()));
			result.push_back(bonuses[bonusId]);
		}
	}
	return result;
}

std::optional<ui8> CampaignState::getBonusID(CampaignScenarioID which) const
{
	auto groupSelections = getBonusIDs(which);
	if(!groupSelections.empty())
		return groupSelections.front();

	if (!chosenCampaignBonuses.count(which))
		return std::nullopt;

	return chosenCampaignBonuses.at(which);
}

std::vector<ui8> CampaignState::getBonusIDs(CampaignScenarioID which) const
{
	if(chosenCampaignBonusesGroups.count(which))
		return chosenCampaignBonusesGroups.at(which);

	if(chosenCampaignBonuses.count(which))
		return {chosenCampaignBonuses.at(which)};

	return {};
}

std::unique_ptr<CMap> CampaignState::getMap(CampaignScenarioID scenarioId, IGameInfoCallback * cb)
{
	// FIXME: there is certainly better way to handle maps inside campaigns
	if(scenarioId == CampaignScenarioID::NONE)
		scenarioId = currentMap.value();

	if(isRoguelikeCampaign())
	{
		const int32_t stageSeed = getOrCreateStageSeed(scenarioId);
		const std::string mapStageName = isBossStage(scenarioId)
			? "Boss Stage: " + getBossDisplayName(getRoguelikeBossType())
			: "Roguelike Stage " + std::to_string(scenarioId.getNum() + 1);

		// --- Derive AI count and alliance mode.
		const uint32_t seed32 = static_cast<uint32_t>(stageSeed);
		int aiCount;
		int aiGroupCount;

		if(isBossStage(scenarioId))
		{
			switch(getRoguelikeBossType())
			{
				case RoguelikeBossType::SHADOW_LORD:
					aiCount = 1; aiGroupCount = 1; break;
				case RoguelikeBossType::COUNCIL_OF_LORDS:
					aiCount = 5; aiGroupCount = 1; break;
				case RoguelikeBossType::DARK_MIRROR:
					aiCount = 1; aiGroupCount = 1; break;
				case RoguelikeBossType::CRUCIBLE:
					aiCount = static_cast<int>((seed32 >> 16) % 3) + 3;
					aiGroupCount = aiCount; break;
				case RoguelikeBossType::DRAGON_SIEGE:
					aiCount = 1; aiGroupCount = 1; break;
				default:
					aiCount = 1; aiGroupCount = 1; break;
			}
		}
		else if(scenarioId.getNum() < 3)
		{
			// Early stages (Stage 1–3): 1 or 2 AI for faster, smaller games.
			aiCount = static_cast<int>((seed32 >> 16) % 2) + 1;
			aiGroupCount = aiCount;
		}
		else
		{
			const int roll = static_cast<int>((seed32 >> 16) % 10);
			if(roll < 1)
			{
				aiCount = 1;
				aiGroupCount = 1;
			}
			else if(roll < 2)
			{
				aiCount = 2;
				aiGroupCount = 2;
			}
			else
			{
				aiCount = static_cast<int>((seed32 >> 16) % 3) + 3;
				aiGroupCount = aiCount;
			}
		}

		logGlobal->info("Roguelike stage %d: stageSeed=%d → %d AI(s), %d AI group(s)",
			scenarioId.getNum(), stageSeed, aiCount, aiGroupCount);

		// --- Build the ordered candidate list (by template pointer, never by name string).
		// Templates are shuffled deterministically using stageSeed, so the first attempt
		// always uses the same template for a given stage (reproducible), while failures
		// automatically cycle to the next candidate without re-seeding stageSeed.
		// Early stages (0–2) are restricted to single-layer (no underground) templates
		// so the maps are smaller and play out faster.
		const bool earlyStage = scenarioId.getNum() < 3;
		std::vector<const CRmgTemplate *> candidates = collectSmallRoguelikeTemplates(scenarioId, stageSeed, aiCount, earlyStage);

		// --- Guaranteed fallback: the built-in roguelike template, found by name iteration
		// (CRmgTemplateStorage stores keys as "scope:name" so a bare-name lookup fails).
		// Append it at the END so it is used only after all random candidates are exhausted.
		// Early stages use "7SB0b" (single-layer, supports 2-6 players).
		// For later stages: ≤4 total players use the richer vcmi roguelike template;
		// for 5+ players fall back to the wider heroes3 "Small Ring" (2-8 players on S maps).
		const char * fallbackName =
			earlyStage            ? "7SB0b"
			: (1 + aiCount <= 4)  ? "Small Ring (Rich, High Guard, Small U Pocket)"
			                      : "Small Ring";
		const CRmgTemplate * reliableTemplate = findTemplateByName(fallbackName);
		if(reliableTemplate)
		{
			// Remove from candidates if already present (avoid duplicating it mid-list)
			candidates.erase(
				std::remove(candidates.begin(), candidates.end(), reliableTemplate),
				candidates.end());
			candidates.push_back(reliableTemplate);
		}

		if(candidates.empty())
			throw std::runtime_error("No valid small-map RMG templates found — cannot start roguelike");

		// --- Generation loop: try each template with TRIES_PER_TEMPLATE content seeds.
		// setMapTemplate(ptr) automatically adjusts levels to match the template (S or S+U).
		static constexpr int TRIES_PER_TEMPLATE = 15;
		int totalAttempt = 0;
		for(const auto * tmpl : candidates)
		{
			for(int t = 0; t < TRIES_PER_TEMPLATE; ++t)
			{
				const int32_t contentSeed = getOrCreateStageContentSeed(scenarioId);
				++totalAttempt;
				try
				{
				auto options = createRoguelikeMapGenOptions(this, scenarioId, aiCount, aiGroupCount, stageSeed);
				if(isBossStage(scenarioId) && getRoguelikeBossType() == RoguelikeBossType::DARK_MIRROR)
				{
					if(isDraftLocked() && getLockedFaction().isValid())
						options->setStartingTownForPlayer(PlayerColor(1), getLockedFaction());
				}
				options->setLevels(earlyStage ? 1 : 2);
				options->setMapTemplate(tmpl);
					logGlobal->info("Roguelike generation attempt %d: template='%s' contentSeed=%d",
						totalAttempt, tmpl->getName(), contentSeed);
				CMapGenerator generator(*options, cb, contentSeed);
				auto result = generator.generate();
				result->name = MetaString::createFromRawString(mapStageName);
				mapTranslations[scenarioId] = result->texts;

			// Scale neutral creature (guard) stack counts with stage.
			// Players accumulate bonuses each stage, so guards must grow to stay challenging.
			// Hybrid linear+quadratic formula:
			//   scaleFactor = 1.0 + stage×2/maxStage + stage²×5/maxStage²
			const int stage    = scenarioId.getNum();
			const int maxStage = 20;
			if(stage > 0)
			{
				const float s  = static_cast<float>(stage);
				const float ms = static_cast<float>(maxStage);
				const float scaleFactor = 1.0f + s * 2.0f / ms + s * s * 5.0f / (ms * ms);
				logGlobal->info("Roguelike stage %d: scaling neutral creatures ×%.2f", stage, scaleFactor);
					for(const auto & obj : result->objects)
					{
						if(!obj) continue;
						auto * creature = dynamic_cast<CGCreature *>(obj.get());
						if(!creature) continue;
						for(auto & [slot, stack] : creature->stacks)
						{
							const int newCount = static_cast<int>(stack->getCount() * scaleFactor + 0.5f);
							stack->setCount(std::max(1, newCount));
						}
					}
				}

			const auto & stageRulesForScaling = getStageRules(scenarioId);
			if(std::find(stageRulesForScaling.begin(), stageRulesForScaling.end(),
			             RoguelikeStageRuleType::NEUTRAL_POWER_REDUCED) != stageRulesForScaling.end())
			{
				logGlobal->info("Roguelike stage %d: NEUTRAL_POWER_REDUCED: applying -40%% to neutral creatures", scenarioId.getNum());
				for(const auto & obj : result->objects)
				{
					if(!obj) continue;
					auto * creature = dynamic_cast<CGCreature *>(obj.get());
					if(!creature) continue;
					for(auto & [slot, stack] : creature->stacks)
					{
						const int newCount = static_cast<int>(stack->getCount() * 0.6f + 0.5f);
						stack->setCount(std::max(1, newCount));
					}
				}
			}

				// Append stage rules to the map description so they're visible in the scenario info panel.
				const auto & stageRulesList = getStageRules(scenarioId);
				if(!stageRulesList.empty())
				{
					std::string desc = result->description.toString();
				desc += "\n\nStage Rules:";
				for(const auto & rule : stageRulesList)
				{
					if(rule == RoguelikeStageRuleType::RANDOM_TIER_STATS_HALVED)
					{
						int tier = getNerfedCreatureTier(scenarioId);
						desc += "\n- Tier " + std::to_string(tier) + " creature stats halved";
					}
					else if(rule == RoguelikeStageRuleType::MOST_BUFFED_TIER_GROWTH_HALVED)
					{
						int tier = getMostBuffedGrowthTier(scenarioId);
						desc += "\n- Tier " + std::to_string(tier) + " creature growth halved";
					}
					else if(rule == RoguelikeStageRuleType::STARTING_RESOURCE_ZEROED)
					{
						static const std::map<EGameResID, std::string> resNames = {
							{EGameResID::WOOD, "Wood"}, {EGameResID::ORE, "Ore"},
							{EGameResID::MERCURY, "Mercury"}, {EGameResID::SULFUR, "Sulfur"},
							{EGameResID::CRYSTAL, "Crystal"}, {EGameResID::GEMS, "Gems"}
						};
						EGameResID res = getZeroedResourceType(scenarioId);
						auto it = resNames.find(res);
						std::string name = (it != resNames.end()) ? it->second : "Unknown";
						desc += "\n- Starting " + name + " zeroed";
					}
					else
					{
						desc += "\n- " + getStageRuleDisplayText(rule);
					}
				}
				result->description = MetaString::createFromRawString(desc);
					logGlobal->info("Roguelike stage %d: appended %d stage rules to map description",
						scenarioId.getNum() + 1, static_cast<int>(stageRulesList.size()));
				}

				return result;
				}
				catch(const std::exception & e)
				{
					logGlobal->warn("Roguelike generation attempt %d failed (template='%s'): %s",
						totalAttempt, tmpl->getName(), e.what());
					refreshStageContentSeed(scenarioId);
				}
			}
		}

		throw std::runtime_error("Roguelike map generation failed after " +
			std::to_string(totalAttempt) + " attempts across " +
			std::to_string(candidates.size()) + " templates");
	}

	CMapService mapService;
	std::string scenarioName = getFilename().substr(0, getFilename().find('.'));
	boost::to_lower(scenarioName);
	scenarioName += ':' + std::to_string(scenarioId.getNum());

	if(!mapPieces.count(scenarioId))
		return nullptr;

	const auto & mapContent = mapPieces.find(scenarioId)->second;
	auto result = mapService.loadMap(mapContent.data(), mapContent.size(), scenarioName, getModName(), getEncoding(), cb);

	mapTranslations[scenarioId] = result->texts;
	return result;
}

std::unique_ptr<CMapHeader> CampaignState::getMapHeader(CampaignScenarioID scenarioId) const
{
	if(scenarioId == CampaignScenarioID::NONE)
		scenarioId = currentMap.value();

	if(isRoguelikeCampaign())
	{
		auto it = cachedRoguelikeMapHeaders.find(scenarioId);
		if(it != cachedRoguelikeMapHeaders.end())
			return std::make_unique<CMapHeader>(*it->second);

		auto mutableThis = const_cast<CampaignState*>(this);
		auto generatedMap = mutableThis->getMap(scenarioId, nullptr);
		auto header = std::make_shared<CMapHeader>(*generatedMap);
		cachedRoguelikeMapHeaders[scenarioId] = header;
		return std::make_unique<CMapHeader>(*header);
	}

	CMapService mapService;
	std::string scenarioName = getFilename().substr(0, getFilename().find('.'));
	boost::to_lower(scenarioName);
	scenarioName += ':' + std::to_string(scenarioId.getNum());
	const auto & mapContent = mapPieces.find(scenarioId)->second;
	return mapService.loadMapHeader(mapContent.data(), mapContent.size(), scenarioName, getModName(), getEncoding());
}

std::shared_ptr<CMapInfo> CampaignState::getMapInfo(CampaignScenarioID scenarioId) const
{
	if(scenarioId == CampaignScenarioID::NONE)
		scenarioId = currentMap.value();

	auto mapInfo = std::make_shared<CMapInfo>();
	if(isRoguelikeCampaign())
		mapInfo->fileURI = getFilename() + "#roguelike:" + std::to_string(scenarioId.getNum());
	else
		mapInfo->fileURI = getFilename();
	mapInfo->mapHeader = getMapHeader(scenarioId);
	mapInfo->countPlayers();
	return mapInfo;
}

JsonNode CampaignState::crossoverSerialize(CGHeroInstance * hero) const
{
	JsonNode node;
	JsonSerializer handler(nullptr, node);
	hero->serializeJsonOptions(handler);
	node.setModScope(ModScope::scopeGame());
	logGlobal->info(node.toString());
	return node;
}

std::shared_ptr<CGHeroInstance> CampaignState::crossoverDeserialize(const JsonNode & node, CMap * map) const
{
	JsonDeserializer handler(nullptr, const_cast<JsonNode&>(node));
	auto hero = std::make_shared<CGHeroInstance>(map ? map->cb : nullptr);
	hero->ID = Obj::HERO;
	hero->serializeJsonOptions(handler);
	if (map)
	{
		hero->serializeJsonArtifacts(handler, "artifacts", map);
	}
	return hero;
}

void CampaignState::setCurrentMap(CampaignScenarioID which)
{
	assert(scenario(which).isNotVoid());

	const bool switchingScenario = !currentMap.has_value() || currentMap.value() != which;
	if(switchingScenario && isRoguelikeCampaign() && scenario(which).travelOptions.startOptions == CampaignStartOptions::START_BONUS)
	{
		if(roguelikeAffinityWeights.empty())
			initAffinityFromHeroSpecialty();

		auto & currentScenario = const_cast<CampaignScenario &>(scenario(which));
		buildRoguelikeBonuses(*this, which, currentScenario.travelOptions);
	}

	currentMap = which;
}

void CampaignState::setCurrentMapBonus(ui8 which)
{
	setCurrentMapBonuses({which});
}

void CampaignState::setCurrentMapBonuses(const std::vector<ui8> & which)
{
	if(which.empty())
	{
		chosenCampaignBonuses.erase(*currentMap);
		chosenCampaignBonusesGroups.erase(*currentMap);

		// On roguelike retry, roll a fresh set for this stage.
		if(isRoguelikeCampaign() && currentMap.has_value() && scenario(*currentMap).travelOptions.startOptions == CampaignStartOptions::START_BONUS)
		{
			auto & currentScenario = const_cast<CampaignScenario &>(scenario(*currentMap));
			buildRoguelikeBonuses(*this, *currentMap, currentScenario.travelOptions);
		}
		return;
	}

	chosenCampaignBonuses[*currentMap] = which.front();
	chosenCampaignBonusesGroups[*currentMap] = which;

	if(isRoguelikeCampaign() && currentMap.has_value())
	{
		const auto & bonuses = scenario(*currentMap).travelOptions.bonusesToChoose;
		for(const auto & id : which)
		{
			if(id < bonuses.size() && bonuses[id].getType() == CampaignBonusType::COMPLETION_TICKET)
				gainRoguelikeTicket();
		}
	}
}

void CampaignState::applyExtraHeroFixedChoices(CampaignScenarioID mapId, const std::map<int, HeroTypeID> & choices)
{
	if(choices.empty())
		return;
	auto & sc = const_cast<CampaignScenario &>(scenario(mapId));
	auto & bonuses = sc.travelOptions.bonusesToChoose;
	for(const auto & [bonusIndex, chosenHero] : choices)
	{
		if(bonusIndex < 0 || bonusIndex >= static_cast<int>(bonuses.size()))
			continue;
		auto & bonus = bonuses[bonusIndex];
		if(bonus.getType() != CampaignBonusType::EXTRA_HERO_FIXED_CHOICE)
			continue;
		const int8_t savedRarity = bonus.roguelikeRarity;
		auto val = bonus.getValue<CampaignBonusExtraHeroFixedChoice>();
		val.hero = chosenHero;
		bonus = CampaignBonus(val);
		bonus.roguelikeRarity = savedRarity;
	}
}

void CampaignState::applyExtraCreatureChoices(CampaignScenarioID mapId, const std::map<int, CreatureID> & choices)
{
	if(choices.empty())
		return;
	auto & sc = const_cast<CampaignScenario &>(scenario(mapId));
	auto & bonuses = sc.travelOptions.bonusesToChoose;
	for(const auto & [bonusIndex, chosenCreature] : choices)
	{
		if(bonusIndex < 0 || bonusIndex >= static_cast<int>(bonuses.size()))
			continue;
		auto & bonus = bonuses[bonusIndex];
		if(bonus.getType() != CampaignBonusType::DOUBLE_CREATURE_STACK)
			continue;
		const int8_t savedRarity = bonus.roguelikeRarity;
		CampaignBonusDoubleCreatureStack val;
		val.creature = chosenCreature;
		bonus = CampaignBonus(val);
		bonus.roguelikeRarity = savedRarity;
	}
}

void CampaignState::applyExtraTierChoices(CampaignScenarioID mapId, const std::map<int, int32_t> & choices)
{
	if(choices.empty())
		return;
	auto & sc = const_cast<CampaignScenario &>(scenario(mapId));
	auto & bonuses = sc.travelOptions.bonusesToChoose;
	for(const auto & [bonusIndex, chosenTier] : choices)
	{
		if(bonusIndex < 0 || bonusIndex >= static_cast<int>(bonuses.size()))
			continue;
		if(chosenTier < 1 || chosenTier > 7)
			continue;
		auto & bonus = bonuses[bonusIndex];
		const int8_t savedRarity = bonus.roguelikeRarity;
		if(bonus.getType() == CampaignBonusType::DOUBLE_CREATURE_GROWTH)
		{
			bonus = CampaignBonus(CampaignBonusDoubleCreatureGrowth{chosenTier});
			bonus.roguelikeRarity = savedRarity;
		}
		else if(bonus.getType() == CampaignBonusType::DOUBLE_TOWN_CREATURES)
		{
			bonus = CampaignBonus(CampaignBonusDoubleTownCreatures{chosenTier});
			bonus.roguelikeRarity = savedRarity;
		}
		else if(bonus.getType() == CampaignBonusType::DOUBLE_CREATURE_BUFF)
		{
			bonus = CampaignBonus(CampaignBonusDoubleCreatureBuff{chosenTier});
			bonus.roguelikeRarity = savedRarity;
		}
		else if(bonus.getType() == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
		{
			CampaignBonusDoubleStartingResource val;
			val.resource = GameResID(chosenTier);
			bonus = CampaignBonus(val);
			bonus.roguelikeRarity = savedRarity;
		}
	}
}

std::optional<CampaignScenarioID> CampaignState::currentScenario() const
{
	return currentMap;
}

void CampaignState::addPersistentBonus(const CampaignBonus & bonus)
{
	// For mergeable types, accumulate into an existing entry rather than appending a duplicate.
	switch(bonus.getType())
	{
		case CampaignBonusType::RESOURCE:
		{
			const auto & newVal = bonus.getValue<CampaignBonusStartingResources>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::RESOURCE)
					continue;
				auto merged = existing.getValue<CampaignBonusStartingResources>();
				if(merged.resource == newVal.resource)
				{
					merged.amount += newVal.amount;
					const int8_t savedRarity = existing.roguelikeRarity;
					existing = CampaignBonus(merged);
					existing.roguelikeRarity = savedRarity;
					return;
				}
			}
			break;
		}
		case CampaignBonusType::PRIMARY_SKILL:
		{
			const auto & newVal = bonus.getValue<CampaignBonusPrimarySkill>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::PRIMARY_SKILL)
					continue;
				auto merged = existing.getValue<CampaignBonusPrimarySkill>();
				if(merged.hero == newVal.hero)
				{
					for(size_t i = 0; i < merged.amounts.size(); ++i)
						merged.amounts[i] += newVal.amounts[i];
					const int8_t savedRarity = existing.roguelikeRarity;
					existing = CampaignBonus(merged);
					existing.roguelikeRarity = savedRarity;
					return;
				}
			}
			break;
		}
		case CampaignBonusType::MONSTER:
		{
			const auto & newVal = bonus.getValue<CampaignBonusCreatures>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::MONSTER)
					continue;
				auto merged = existing.getValue<CampaignBonusCreatures>();
				if(merged.hero == newVal.hero && merged.creature == newVal.creature)
				{
					merged.amount += newVal.amount;
					const int8_t savedRarity = existing.roguelikeRarity;
					existing = CampaignBonus(merged);
					existing.roguelikeRarity = savedRarity;
					return;
				}
			}
			break;
		}
		case CampaignBonusType::SECONDARY_SKILL:
		{
			// Keep highest mastery; never add duplicates.
			const auto & newVal = bonus.getValue<CampaignBonusSecondarySkill>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::SECONDARY_SKILL)
					continue;
				auto merged = existing.getValue<CampaignBonusSecondarySkill>();
				if(merged.hero == newVal.hero && merged.skill == newVal.skill)
				{
					if(newVal.mastery > merged.mastery)
					{
						merged.mastery = newVal.mastery;
						const int8_t savedRarity = existing.roguelikeRarity;
						existing = CampaignBonus(merged);
						existing.roguelikeRarity = savedRarity;
					}
					return; // already present at >= mastery; skip
				}
			}
			break;
		}
		case CampaignBonusType::SPELL:
		{
			// Dual-spell bonuses are split into two separate persistent entries so that
			// each spell is tracked independently for future deduplication.
			const auto & newVal = bonus.getValue<CampaignBonusSpell>();
			auto spellAlreadyKnown = [&](SpellID sid) -> bool {
				for(const auto & existing : persistentBonuses)
				{
					if(existing.getType() != CampaignBonusType::SPELL)
						continue;
					const auto & ev = existing.getValue<CampaignBonusSpell>();
					if(ev.hero == newVal.hero && ev.spell == sid)
						return true;
				}
				return false;
			};

			// If both spells are already known we can skip; otherwise fall through to
			// push_back at least the primary entry. For the secondary spell we push a
			// separate single-spell bonus so it can be deduplicated independently.
			if(spellAlreadyKnown(newVal.spell) &&
			   (newVal.spell2 == SpellID::NONE || spellAlreadyKnown(newVal.spell2)))
				return; // nothing new to add

			// Push individual entries so deduplication works per-spell.
			if(!spellAlreadyKnown(newVal.spell))
				persistentBonuses.push_back(CampaignBonusSpell{newVal.hero, newVal.spell, SpellID::NONE});
			if(newVal.spell2 != SpellID::NONE && !spellAlreadyKnown(newVal.spell2))
				persistentBonuses.push_back(CampaignBonusSpell{newVal.hero, newVal.spell2, SpellID::NONE});
			return; // we handled everything above; skip the generic push_back
		}
		case CampaignBonusType::ARTIFACT:
		{
			// Idempotent – only one copy per artifact+hero.
			const auto & newVal = bonus.getValue<CampaignBonusArtifact>();
			for(const auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::ARTIFACT)
					continue;
				const auto & ev = existing.getValue<CampaignBonusArtifact>();
				if(ev.hero == newVal.hero && ev.artifact == newVal.artifact)
					return;
			}
			break;
		}
		case CampaignBonusType::BUILDING:
		{
			// Idempotent – only one copy per building.
			const auto & newVal = bonus.getValue<CampaignBonusBuilding>();
			for(const auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::BUILDING)
					continue;
				const auto & ev = existing.getValue<CampaignBonusBuilding>();
				if(ev.buildingDecoded == newVal.buildingDecoded)
					return;
			}
			break;
		}
		case CampaignBonusType::CREATURE_UPGRADE:
		{
			// Idempotent – only upgrade each fromCreature once.
			const auto & newVal = bonus.getValue<CampaignBonusCreatureUpgrade>();
			for(const auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::CREATURE_UPGRADE)
					continue;
				const auto & ev = existing.getValue<CampaignBonusCreatureUpgrade>();
				if(ev.fromCreature == newVal.fromCreature)
					return; // already upgraded this creature type
			}
			break;
		}
		case CampaignBonusType::HERO_EXPERIENCE:
		{
			// Accumulate into a single entry per hero.
			const auto & newVal = bonus.getValue<CampaignBonusHeroExperience>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::HERO_EXPERIENCE)
					continue;
				auto merged = existing.getValue<CampaignBonusHeroExperience>();
				if(merged.hero == newVal.hero)
				{
					merged.experience += newVal.experience;
					const int8_t savedRarity = existing.roguelikeRarity;
					existing = CampaignBonus(merged);
					existing.roguelikeRarity = savedRarity;
					return;
				}
			}
			break;
		}
		case CampaignBonusType::EXCLUDE_CREATURE:
		{
			// Idempotent – only one exclusion per creature.
			const auto & newVal = bonus.getValue<CampaignBonusExcludeCreature>();
			for(const auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::EXCLUDE_CREATURE)
					continue;
				if(existing.getValue<CampaignBonusExcludeCreature>().creature == newVal.creature)
					return; // already excluded
			}
			break;
		}
		case CampaignBonusType::CREATURE_GROWTH:
		{
			// Accumulate by tier — multiple picks of the same tier stack additively.
			const auto & newVal = bonus.getValue<CampaignBonusCreatureGrowth>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::CREATURE_GROWTH)
					continue;
				auto merged = existing.getValue<CampaignBonusCreatureGrowth>();
				if(merged.tier == newVal.tier)
				{
					merged.amount += newVal.amount;
					const int8_t savedRarity = existing.roguelikeRarity;
					existing = CampaignBonus(merged);
					existing.roguelikeRarity = savedRarity;
					return;
				}
			}
			break;
		}
		case CampaignBonusType::INCOME_GOLD:
		{
			const int32_t newPct = bonus.getValue<CampaignBonusIncomeGold>().percent;
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::INCOME_GOLD) continue;
				auto merged = existing.getValue<CampaignBonusIncomeGold>();
				merged.percent += newPct;
				const int8_t savedRarity = existing.roguelikeRarity;
				existing = CampaignBonus(merged);
				existing.roguelikeRarity = savedRarity;
				return;
			}
			break;
		}
		case CampaignBonusType::INCOME_WOODORE:
		{
			const int32_t newPct = bonus.getValue<CampaignBonusIncomeWoodOre>().percent;
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::INCOME_WOODORE) continue;
				auto merged = existing.getValue<CampaignBonusIncomeWoodOre>();
				merged.percent += newPct;
				const int8_t savedRarity = existing.roguelikeRarity;
				existing = CampaignBonus(merged);
				existing.roguelikeRarity = savedRarity;
				return;
			}
			break;
		}
		case CampaignBonusType::INCOME_RARE:
		{
			// Old saves may still have INCOME_RARE bonuses; fold them into INCOME_WOODORE.
			const int32_t newPct = bonus.getValue<CampaignBonusIncomeRare>().percent;
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::INCOME_WOODORE) continue;
				auto merged = existing.getValue<CampaignBonusIncomeWoodOre>();
				merged.percent += newPct;
				const int8_t savedRarity = existing.roguelikeRarity;
				existing = CampaignBonus(merged);
				existing.roguelikeRarity = savedRarity;
				return;
			}
			// No existing INCOME_WOODORE to merge into — create one.
			CampaignBonusIncomeWoodOre converted;
			converted.percent = newPct;
			persistentBonuses.push_back(CampaignBonus(converted));
			persistentBonuses.back().roguelikeRarity = bonus.roguelikeRarity;
			return;
		}
		case CampaignBonusType::MONDAY_GOLD_RESERVE:
		{
			const int32_t newPct = bonus.getValue<CampaignBonusMondayGoldReserve>().percent;
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::MONDAY_GOLD_RESERVE) continue;
				auto merged = existing.getValue<CampaignBonusMondayGoldReserve>();
				merged.percent += newPct;
				const int8_t savedRarity = existing.roguelikeRarity;
				existing = CampaignBonus(merged);
				existing.roguelikeRarity = savedRarity;
				return;
			}
			break;
		}
	case CampaignBonusType::EXTRA_HERO_FIXED_CHOICE:
	case CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL:
	case CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL:
	case CampaignBonusType::EXTRA_HERO_SPELL:
	case CampaignBonusType::DOUBLE_HERO_EXP:
	case CampaignBonusType::DOUBLE_CREATURE_GROWTH:
	case CampaignBonusType::DOUBLE_TOWN_CREATURES:
	case CampaignBonusType::DOUBLE_INCOME:
	case CampaignBonusType::DOUBLE_STARTING_GOLD:
	case CampaignBonusType::DOUBLE_STARTING_RESOURCE:
	case CampaignBonusType::RETREAT_RECOVERY:
	{
		// Once per campaign; defensive dedup.
		for(const auto & existing : persistentBonuses)
			if(existing.getType() == bonus.getType())
				return;
		break;
	}
	case CampaignBonusType::DOUBLE_CREATURE_BUFF:
	{
		int maxCount = hasPromotedStageRule(RoguelikeStageRuleType::MELEE_SPEED_BONUS) ? 2 : 1;
		int count = 0;
		for(const auto & existing : persistentBonuses)
			if(existing.getType() == bonus.getType())
				++count;
		if(count >= maxCount)
			return;
		break;
	}
	case CampaignBonusType::DOUBLE_CREATURE_STACK:
		{
			// Up to 2 per campaign.
			int count = 0;
			for(const auto & existing : persistentBonuses)
				if(existing.getType() == bonus.getType())
					++count;
			if(count >= 2)
				return;
			break;
		}
		case CampaignBonusType::EXTRA_REWARD_GROUPS:
		{
			const auto & newVal = bonus.getValue<CampaignBonusExtraRewardGroups>();
			for(auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::EXTRA_REWARD_GROUPS) continue;
				auto merged = existing.getValue<CampaignBonusExtraRewardGroups>();
				if(merged.delayStages != newVal.delayStages) continue;
				merged.groups += newVal.groups;
				const int8_t savedRarity = existing.roguelikeRarity;
				existing = CampaignBonus(merged);
				existing.roguelikeRarity = savedRarity;
				return;
			}
			break;
		}
		case CampaignBonusType::DOUBLE_PRIMARY_SKILL:
		{
			// Once per skill per campaign; dedup by skill index.
			const auto & newVal = bonus.getValue<CampaignBonusDoublePrimarySkill>();
			for(const auto & existing : persistentBonuses)
			{
				if(existing.getType() != CampaignBonusType::DOUBLE_PRIMARY_SKILL)
					continue;
				if(existing.getValue<CampaignBonusDoublePrimarySkill>().skill == newVal.skill)
					return;
			}
			break;
		}
		case CampaignBonusType::COMPLETION_TICKET:
			return;
		default:
			break;
	}
	persistentBonuses.push_back(bonus);
}

void CampaignState::removePersistentBonus(int index)
{
	if(index >= 0 && index < static_cast<int>(persistentBonuses.size()))
		persistentBonuses.erase(persistentBonuses.begin() + index);
}

const std::vector<CampaignBonus> & CampaignState::getPersistentBonuses() const
{
	return persistentBonuses;
}

bool CampaignState::isRoguelikeCampaign() const
{
	return isRoguelikeMode() || boost::iequals(campaignSet, "roguelike");
}

void CampaignState::setDraftChoice(FactionID faction, HeroTypeID hero)
{
	logGlobal->info("setDraftChoice: faction=%d hero=%d", faction.getNum(), hero.getNum());
	if(!faction.isValid())
		logGlobal->warn("setDraftChoice received invalid faction=%d", faction.getNum());
	if(!hero.hasValue())
		logGlobal->warn("setDraftChoice received invalid hero=%d", hero.getNum());
	lockedFaction = faction;
	lockedHero = hero;
	draftLocked = true;
	// Invalidate cached headers — draft lock changes which faction's starting town is
	// pre-placed, so any previously cached header needs to be regenerated.
	cachedRoguelikeMapHeaders.clear();
}

bool CampaignState::isDraftLocked() const
{
	return draftLocked;
}

int8_t CampaignState::getRoguelikeStartDifficulty() const
{
	return roguelikeStartDifficulty;
}

void CampaignState::setRoguelikeStartDifficulty(int8_t d)
{
	roguelikeStartDifficulty = d;
}

FactionID CampaignState::getLockedFaction() const
{
	return lockedFaction;
}

HeroTypeID CampaignState::getLockedHero() const
{
	return lockedHero;
}

const std::vector<FactionID> & CampaignState::getDraftFactionChoices()
{
	if(draftFactionChoices.size() >= 3)
		return draftFactionChoices;

	std::vector<FactionID> choices;
	for(const auto & factionId : LIBRARY->townh->getDefaultAllowed())
	{
		if(!factionId.hasValue())
			continue;
		const auto * faction = LIBRARY->townh->getById(factionId);
		if(!faction)
			continue;
		choices.push_back(factionId);
	}

	while(!choices.empty() && draftFactionChoices.size() < 3)
	{
		const auto index = CRandomGenerator::getDefault().nextInt(0, static_cast<int>(choices.size()) - 1);
		draftFactionChoices.push_back(choices[index]);
		choices.erase(choices.begin() + index);
	}

	return draftFactionChoices;
}

static bool isHeroDisplayable(const CHero * h)
{
	return h
		&& h->heroClass
		&& h->getIconIndex() >= 0
		&& !h->getNameTranslated().empty();
}

const std::vector<HeroTypeID> & CampaignState::getDraftHeroChoices(FactionID faction)
{
	if(draftHeroChoicesByFaction.count(faction) && draftHeroChoicesByFaction.at(faction).size() >= 3)
		return draftHeroChoicesByFaction.at(faction);

	auto & result = draftHeroChoicesByFaction[faction];
	std::vector<HeroTypeID> candidates;
	std::vector<HeroTypeID> safeFallbacks;
	for(const auto & heroEntityPtr : LIBRARY->heroh->objects)
	{
		const auto * heroEntity = heroEntityPtr.get();
		if(!heroEntity)
			continue;
		if(heroEntity->special && heroEntity->getJsonKey().find("portrait") != std::string::npos)
			continue;
		HeroTypeID hero = heroEntity->getId();
		if(!hero.hasValue())
			continue;
		if(!isHeroDisplayable(heroEntity))
			continue;
		if(heroEntity->heroClass->faction != faction)
			continue;
		candidates.push_back(hero);
		if(!heroEntity->special)
			safeFallbacks.push_back(hero);
	}

	while(!candidates.empty() && result.size() < 3)
	{
		const auto index = CRandomGenerator::getDefault().nextInt(0, static_cast<int>(candidates.size()) - 1);
		result.push_back(candidates[index]);
		vstd::erase(safeFallbacks, candidates[index]);
		candidates.erase(candidates.begin() + index);
	}

	for(size_t i = 0; i < result.size(); ++i)
	{
		const auto * h = result[i].toHeroType();
		if(isHeroDisplayable(h))
			continue;

		logGlobal->warn("Roguelike draft: hero %d failed display validation, replacing", result[i].getNum());
		if(!safeFallbacks.empty())
		{
			const auto idx = CRandomGenerator::getDefault().nextInt(0, static_cast<int>(safeFallbacks.size()) - 1);
			result[i] = safeFallbacks[idx];
			safeFallbacks.erase(safeFallbacks.begin() + idx);
		}
		else
		{
			result.erase(result.begin() + static_cast<std::ptrdiff_t>(i));
			--i;
		}
	}

	return result;
}

void CampaignState::recordScenarioDifficulty(CampaignScenarioID scenario, ui8 difficulty)
{
	selectedScenarioDifficulty[scenario] = difficulty;
}

std::optional<ui8> CampaignState::getScenarioDifficulty(CampaignScenarioID scenario) const
{
	if(selectedScenarioDifficulty.count(scenario))
		return selectedScenarioDifficulty.at(scenario);
	return std::nullopt;
}

bool CampaignState::hasFixedHeroArmy(HeroTypeID heroId) const
{
	return roguelikeFixedArmy.count(heroId) > 0;
}

const std::vector<std::pair<CreatureID, int32_t>> & CampaignState::getFixedHeroArmy(HeroTypeID heroId) const
{
	return roguelikeFixedArmy.at(heroId);
}

void CampaignState::setFixedHeroArmy(HeroTypeID heroId, std::vector<std::pair<CreatureID, int32_t>> army)
{
	roguelikeFixedArmy[heroId] = std::move(army);
}

int CampaignState::getAutoAdventureWinChance(int difficulty) const
{
	static constexpr std::array<int, 5> baseWinChance = {90, 75, 50, 25, 12};
	int d = std::clamp(difficulty, 0, 4);
	return std::clamp(baseWinChance[d] + autoAdventureWinAdjust[d], 5, 95);
}

void CampaignState::onManualVictory(int difficulty)
{
	static constexpr std::array<int, 5> baseWinChance = {90, 75, 50, 25, 12};
	int d = std::clamp(difficulty, 0, 4);
	for(int i = 0; i <= d; ++i)
	{
		int effective = std::clamp(baseWinChance[i] + autoAdventureWinAdjust[i], 5, 95);
		int increase = (100 - effective) / 3;
		autoAdventureWinAdjust[i] += increase;
		int maxAdjust = 95 - baseWinChance[i];
		if(autoAdventureWinAdjust[i] > maxAdjust)
			autoAdventureWinAdjust[i] = maxAdjust;
	}
}

void CampaignState::onAutoAdventureVictory(int difficulty)
{
	//                            Pawn  Knight  Rook  Queen  King
	static constexpr std::array<int, 5> penalty = {2, 3, 5, 8, 10};
	int d = std::clamp(difficulty, 0, 4);
	for(int i = 0; i <= d; ++i)
		autoAdventureWinAdjust[i] -= penalty[i];
}

void CampaignState::onAbandonOrLoss(int difficulty)
{
	static constexpr std::array<int, 5> baseWinChance = {90, 75, 50, 25, 12};
	int d = std::clamp(difficulty, 0, 4);
	for(int i = 0; i <= d; ++i)
	{
		int effective = std::clamp(baseWinChance[i] + autoAdventureWinAdjust[i], 5, 95);
		int reduction = effective / 3;
		autoAdventureWinAdjust[i] -= reduction;
	}
}

int32_t CampaignState::getOrCreateStageSeed(CampaignScenarioID scenario)
{
	if(stageSeeds.count(scenario))
		return stageSeeds.at(scenario);

	stageSeeds[scenario] = CRandomGenerator::getDefault().nextInt();
	return stageSeeds.at(scenario);
}

int32_t CampaignState::getOrCreateStageContentSeed(CampaignScenarioID scenario)
{
	if(stageContentSeeds.count(scenario))
		return stageContentSeeds.at(scenario);

	stageContentSeeds[scenario] = CRandomGenerator::getDefault().nextInt();
	return stageContentSeeds.at(scenario);
}

void CampaignState::refreshStageSeed(CampaignScenarioID scenario)
{
	stageSeeds[scenario] = CRandomGenerator::getDefault().nextInt();
	cachedRoguelikeMapHeaders.erase(scenario);
}

void CampaignState::refreshStageContentSeed(CampaignScenarioID scenario)
{
	stageContentSeeds[scenario] = CRandomGenerator::getDefault().nextInt();
	// Invalidate the cached map header so the lobby rebuilds it with the new seed.
	cachedRoguelikeMapHeaders.erase(scenario);
}

void CampaignState::generateAllStageRules() const
{
	static constexpr int POOL_SIZE = static_cast<int>(RoguelikeStageRuleType::COUNT);
	static constexpr int FIRST_ONE_RULE_STAGE = 0;
	static constexpr int FIRST_TWO_RULE_STAGE = 10;
	static constexpr int MAX_STAGE = 20;

	int32_t seed = 0;
	auto seedIt = stageSeeds.find(CampaignScenarioID(0));
	if(seedIt != stageSeeds.end())
		seed = seedIt->second;
	else
		seed = 42;

	CRandomGenerator rng(seed);

	std::vector<int> pool(POOL_SIZE);
	for(int i = 0; i < POOL_SIZE; ++i)
		pool[i] = i;

	for(int i = POOL_SIZE - 1; i > 0; --i)
	{
		int j = rng.nextInt(0, i);
		std::swap(pool[i], pool[j]);
	}

	int cursor = 0;
	for(int stage = 0; stage <= MAX_STAGE; ++stage)
	{
		CampaignScenarioID id(stage);
		if(stage < FIRST_ONE_RULE_STAGE)
		{
			stageRules[id] = {};
			continue;
		}

		int ruleCount;
		if(stage == MAX_STAGE && roguelikeBossType == RoguelikeBossType::CRUCIBLE)
			ruleCount = 6;
		else if(stage == MAX_STAGE)
			ruleCount = 0;
		else if(stage >= FIRST_TWO_RULE_STAGE)
			ruleCount = 2;
		else
			ruleCount = 1;
		std::vector<RoguelikeStageRuleType> rules;
		for(int i = 0; i < ruleCount; ++i)
		{
			if(cursor >= POOL_SIZE)
			{
				for(int k = POOL_SIZE - 1; k > 0; --k)
				{
					int j = rng.nextInt(0, k);
					std::swap(pool[k], pool[j]);
				}
				cursor = 0;
			}
			rules.push_back(static_cast<RoguelikeStageRuleType>(pool[cursor++]));
		}
		stageRules[id] = std::move(rules);
	}
}

const std::vector<RoguelikeStageRuleType> & CampaignState::getStageRules(CampaignScenarioID scenario) const
{
	if(stageRules.empty())
		generateAllStageRules();

	if(promotedStageRules.empty())
	{
		auto it = stageRules.find(scenario);
		if(it != stageRules.end())
			return it->second;
		static const std::vector<RoguelikeStageRuleType> empty;
		return empty;
	}

	auto mit = mergedStageRules.find(scenario);
	if(mit != mergedStageRules.end())
		return mit->second;

	auto & merged = mergedStageRules[scenario];
	merged = promotedStageRules;
	auto it = stageRules.find(scenario);
	if(it != stageRules.end())
		merged.insert(merged.end(), it->second.begin(), it->second.end());
	return merged;
}

const std::vector<RoguelikeStageRuleType> & CampaignState::getRawStageRules(CampaignScenarioID scenario) const
{
	if(stageRules.empty())
		generateAllStageRules();

	auto it = stageRules.find(scenario);
	if(it != stageRules.end())
		return it->second;

	static const std::vector<RoguelikeStageRuleType> empty;
	return empty;
}

void CampaignState::promoteStageRule(RoguelikeStageRuleType rule)
{
	if(std::find(promotedStageRules.begin(), promotedStageRules.end(), rule) == promotedStageRules.end())
		promotedStageRules.push_back(rule);
	stageRulePromotionDone = true;
	mergedStageRules.clear();
	logGlobal->info("[PromoteTrace] promoteStageRule: rule=%d total=%d",
		static_cast<int>(rule), static_cast<int>(promotedStageRules.size()));
}

void CampaignState::skipStageRulePromotion()
{
	stageRulePromotionDone = true;
	logGlobal->info("[PromoteTrace] skipStageRulePromotion: promotedRules=%d",
		static_cast<int>(promotedStageRules.size()));
}

bool CampaignState::hasPromotedStageRule(RoguelikeStageRuleType rule) const
{
	return std::find(promotedStageRules.begin(), promotedStageRules.end(), rule) != promotedStageRules.end();
}

void CampaignState::setPromotedRuleTierChoice(RoguelikeStageRuleType rule, int choice)
{
	promotedRuleTierChoices[rule] = choice;
	logGlobal->info("[PromoteTrace] setPromotedRuleTierChoice: rule=%d choice=%d",
		static_cast<int>(rule), choice);
}

int CampaignState::getPromotedRuleTierChoice(RoguelikeStageRuleType rule) const
{
	auto it = promotedRuleTierChoices.find(rule);
	if(it != promotedRuleTierChoices.end())
		return it->second;
	return -1;
}

bool CampaignState::hasPromotedRuleTierChoice(RoguelikeStageRuleType rule) const
{
	return promotedRuleTierChoices.count(rule) > 0;
}

int CampaignState::getNerfedCreatureTier(CampaignScenarioID scenario) const
{
	auto seedIt = stageSeeds.find(scenario);
	int32_t seed = (seedIt != stageSeeds.end()) ? seedIt->second : 42;
	CRandomGenerator rng(seed ^ 0x7A5C);
	return rng.nextInt(1, 7);
}

int CampaignState::getMostBuffedGrowthTier(CampaignScenarioID scenario) const
{
	std::array<int, 8> growthByTier = {}; // index 1-7 used
	for(const auto & bonus : persistentBonuses)
	{
		if(bonus.getType() != CampaignBonusType::CREATURE_GROWTH)
			continue;
		const auto & val = bonus.getValue<CampaignBonusCreatureGrowth>();
		if(val.tier >= 1 && val.tier <= 7)
			growthByTier[val.tier] += val.amount;
	}

	int bestTier = 0;
	int bestAmount = -1;
	for(int t = 1; t <= 7; ++t)
	{
		if(growthByTier[t] > bestAmount)
		{
			bestAmount = growthByTier[t];
			bestTier = t;
		}
	}

	if(bestTier == 0 || bestAmount <= 0)
	{
		auto seedIt = stageSeeds.find(scenario);
		int32_t seed = (seedIt != stageSeeds.end()) ? seedIt->second : 42;
		CRandomGenerator rng(seed ^ 0xB3F1);
		return rng.nextInt(1, 7);
	}
	return bestTier;
}

EGameResID CampaignState::getZeroedResourceType(CampaignScenarioID scenario) const
{
	auto seedIt = stageSeeds.find(scenario);
	int32_t seed = (seedIt != stageSeeds.end()) ? seedIt->second : 42;
	CRandomGenerator rng(seed ^ 0xD4E2);
	static const std::array<EGameResID, 6> pool = {
		EGameResID::WOOD, EGameResID::ORE,
		EGameResID::MERCURY, EGameResID::SULFUR,
		EGameResID::CRYSTAL, EGameResID::GEMS
	};
	return pool[rng.nextInt(0, 5)];
}

std::string getBossDisplayName(RoguelikeBossType boss)
{
	switch(boss)
	{
		case RoguelikeBossType::SHADOW_LORD:       return "Shadow Lord";
		case RoguelikeBossType::COUNCIL_OF_LORDS:  return "Council of Lords";
		case RoguelikeBossType::DARK_MIRROR:       return "Dark Mirror";
		case RoguelikeBossType::CRUCIBLE:           return "The Crucible";
		case RoguelikeBossType::DRAGON_SIEGE:      return "Dragon Siege";
		default: return "Unknown Boss";
	}
}

std::string getBossDescription(RoguelikeBossType boss)
{
	switch(boss)
	{
		case RoguelikeBossType::SHADOW_LORD:
			return "A powerful lord with a massive army awaits. Survive the early onslaught — the Shadow Lord's forces do not replenish.";
		case RoguelikeBossType::COUNCIL_OF_LORDS:
			return "Five allied lords with full map vision hunt you together. Survive the coordinated assault on all fronts.";
		case RoguelikeBossType::DARK_MIRROR:
			return "Your own build is mirrored — same faction, same army, same spells — but with 1.5x stats. The mirror grows slightly faster.";
		case RoguelikeBossType::CRUCIBLE:
			return "Six stage rules activate simultaneously. Adapt your strategy or be crushed.";
		case RoguelikeBossType::DRAGON_SIEGE:
			return "Storm a growing fortress within 5 weeks. The dragon lord cannot leave, but grows stronger every day.";
		default: return "";
	}
}

std::string getBossMechanicsText(RoguelikeBossType boss)
{
	switch(boss)
	{
		case RoguelikeBossType::SHADOW_LORD:
			return "Opponents: 1 powerful AI lord\n"
			       "Mechanic: Massive starting army, no weekly growth\n"
			       "Strategy: Outlast the initial wave, then counter-attack";
		case RoguelikeBossType::COUNCIL_OF_LORDS:
			return "Opponents: 5 allied AI lords\n"
			       "Mechanic: Full map vision, coordinated attacks\n"
			       "Strategy: Divide and conquer before they surround you";
		case RoguelikeBossType::DARK_MIRROR:
			return "Opponents: 1 mirror AI\n"
			       "Mechanic: Copies your faction, army & spells at 1.5x\n"
			       "Strategy: Exploit timing — strike before the mirror outscales";
		case RoguelikeBossType::CRUCIBLE:
			return "Opponents: 3-5 AI lords (random)\n"
			       "Mechanic: 6 stage rules activate simultaneously\n"
			       "Strategy: Adapt to compound difficulty modifiers";
		case RoguelikeBossType::DRAGON_SIEGE:
			return "Opponents: 1 dragon lord (fortified)\n"
			       "Mechanic: 5-week time limit, enemy grows daily\n"
			       "Strategy: Rush the fortress before it becomes impregnable";
		default: return "";
	}
}

std::string getStageRuleNegativeText(RoguelikeStageRuleType rule)
{
	std::string full = getStageRuleDisplayText(rule);
	auto pos = full.find(" | ");
	if(pos != std::string::npos)
		return full.substr(0, pos);
	return full;
}

std::string getStageRuleDisplayText(RoguelikeStageRuleType rule)
{
	switch(rule)
	{
		case RoguelikeStageRuleType::BAN_EARTH_AIR_MAGIC:       return "Earth & Air cost x4 | Fire & Water spell dmg +30%";
		case RoguelikeStageRuleType::BAN_FIRE_WATER_MAGIC:      return "Fire & Water cost x4 | Earth & Air spell dmg +30%";
		case RoguelikeStageRuleType::BAN_EARTH_WATER_MAGIC:     return "Earth & Water cost x4 | Fire & Air spell dmg +30%";
		case RoguelikeStageRuleType::BAN_EARTH_FIRE_MAGIC:      return "Earth & Fire cost x4 | Water & Air spell dmg +30%";
		case RoguelikeStageRuleType::BAN_WATER_AIR_MAGIC:       return "Water & Air cost x4 | Fire & Earth spell dmg +30%";
		case RoguelikeStageRuleType::BAN_FIRE_AIR_MAGIC:        return "Fire & Air cost x4 | Earth & Water spell dmg +30%";
		case RoguelikeStageRuleType::SPELL_COST_TRIPLE:         return "Mana pool 1/3 | All heroes Knowledge set to 8";
		case RoguelikeStageRuleType::SPELL_DAMAGE_QUARTERED:    return "Spell damage 1/4 | Heroes learn all Lv4-5 spells";
		case RoguelikeStageRuleType::MAX_SPELL_LEVEL_2:         return "Max spell level: 2 | Spell duration +2";
		case RoguelikeStageRuleType::MANA_REGEN_HALVED:         return "Mana regen halved | Knowledge +3";
		case RoguelikeStageRuleType::MORALE_PENALTY:            return "Morale -2 | Mixed creatures no morale penalty";
		case RoguelikeStageRuleType::LUCK_PENALTY:              return "Luck -2 | Lucky strike damage doubled";
		case RoguelikeStageRuleType::NO_FLEE_NO_SURRENDER:      return "Cannot flee/surrender | Commander exp +50%";
		case RoguelikeStageRuleType::CREATURES_SPEED_MINUS_2:   return "Creature speed -2 | Ranged damage +30%";
		case RoguelikeStageRuleType::GOLD_INCOME_HALVED:        return "All gold income -40% | Starting gold +60%";
		case RoguelikeStageRuleType::BUILDING_COST_DOUBLED:     return "Building cost x2 | AI starts with 3 fewer buildings";
		case RoguelikeStageRuleType::RESOURCE_INCOME_HALVED:    return "Resource income halved | Building cost -10%";
		case RoguelikeStageRuleType::CREATURE_GROWTH_HALVED:    return "Growth halved | Town creature count +40%";
		case RoguelikeStageRuleType::KNOWLEDGE_CAP_2:           return "Knowledge cap 2 | AI hero +3 ATK +3 DEF";
		case RoguelikeStageRuleType::SPELL_POWER_CAP_2:         return "Spell Power cap 2 | AI 30% mana regen/day";
		case RoguelikeStageRuleType::ATTACK_CAP_3:              return "Attack cap 3 | Human creature base DEF = 3";
		case RoguelikeStageRuleType::DEFENSE_CAP_3:             return "Defense cap 3 | Human creature base ATK = 3";
		case RoguelikeStageRuleType::XP_GAIN_HALVED:            return "XP gain halved | Double Hero EXP bonus cap x2";
		case RoguelikeStageRuleType::SIGHT_RADIUS_REDUCED:      return "Sight -3, towers 1/3 | Movement +30%";
		case RoguelikeStageRuleType::MOVEMENT_REDUCED:          return "Movement -500 | Basic Pathfinding (stackable)";
		case RoguelikeStageRuleType::NULLIFY_ARTIFACTS:         return "Artifacts disabled | Neutral damage -30%";
		case RoguelikeStageRuleType::AI_DOUBLE_ARMY:            return "AI army x2 | AI gold income -30%";
		case RoguelikeStageRuleType::AI_DOUBLE_EXPERIENCE:      return "AI exp +30% | AI cannot attack player in week 1";
		case RoguelikeStageRuleType::AI_EXTRA_GROWTH:           return "AI growth +60% | AI hero starting exp halved";
		case RoguelikeStageRuleType::AI_FULL_VISION:            return "AI full vision | Player gains an AI ally";
		case RoguelikeStageRuleType::AI_INCOME_DOUBLED:         return "AI income x2 | AI movement limited in week 1";
		case RoguelikeStageRuleType::AI_DOUBLE_RESOURCE:        return "AI resources x2 | Mine guards halved";
		case RoguelikeStageRuleType::AI_MOVEMENT_INCREASED:     return "AI movement +300 | AI fatigue +20%";
		case RoguelikeStageRuleType::AI_SPELL_POWER_INCREASED:  return "AI SP +6 | AI creature speed -2";
		case RoguelikeStageRuleType::AI_KNOWLEDGE_INCREASED:    return "AI Knowledge +8 | Primary Skill bonus drop rate +15%";
		case RoguelikeStageRuleType::AI_ATTACK_INCREASED:       return "AI Attack +4 | Double ATK bonus cap x2";
		case RoguelikeStageRuleType::AI_DEFENSE_INCREASED:      return "AI Defense +4 | Double DEF bonus cap x2";
		case RoguelikeStageRuleType::AI_EXTRA_ARTIFACT:         return "AI extra artifacts | Artifact bonus drop rate +10%";
		case RoguelikeStageRuleType::HERO_FATIGUE_TRIPLED:      return "Fatigue x3 | Max 1 hero recruitment per turn";
		case RoguelikeStageRuleType::RANDOM_TIER_STATS_HALVED:  return "Random tier stats halved | That tier cost -50%";
		case RoguelikeStageRuleType::STARTING_ARMY_HALVED:      return "Starting army halved | Double Stack bonus cap x3";
		case RoguelikeStageRuleType::TOWN_CREATURE_COUNT_HALVED:return "Town creatures halved | Creature growth +25%";
		case RoguelikeStageRuleType::MOVEMENT_CAP_2500:         return "Movement cap 3000 | Sight radius +3";
		case RoguelikeStageRuleType::AI_CREATURES_SPEED_PLUS_2: return "AI speed +2 | AI can't take player mines 2 weeks";
		case RoguelikeStageRuleType::MOST_BUFFED_TIER_GROWTH_HALVED: return "Best tier growth halved | That tier stats +30%";
		case RoguelikeStageRuleType::NEUTRAL_CREATURE_TIER_UPGRADE:  return "Neutrals +1 tier | Neutral kill exp +50%";
		case RoguelikeStageRuleType::STARTING_RESOURCE_ZEROED:  return "One resource zeroed | Resource income +10%";
		case RoguelikeStageRuleType::ATK_DEF_HALVED:            return "ATK & DEF -30% | SP & KN +30%";
		case RoguelikeStageRuleType::POWER_KNOWLEDGE_HALVED:    return "SP & KN halved | ATK & DEF +30%";
		case RoguelikeStageRuleType::NEUTRAL_CREATURES_EMPOWERED: return "Neutrals x2, +1 tier | Neutral kill exp +70%";
		case RoguelikeStageRuleType::GOLD_ZERO_CITYHALL_NO_CAPITOL: return "0 gold, City Hall | Gold income bonus +10%";
		case RoguelikeStageRuleType::WALL_DAMAGE_ASYMMETRY:     return "Tower dmg halved | Garrison hero DEF +30%";
		case RoguelikeStageRuleType::RANGED_DAMAGE_REDUCED:     return "Ranged dmg -30% | Ranged creature speed +4";
		case RoguelikeStageRuleType::MELEE_SPEED_BONUS:         return "Melee speed +2 | Double Creature Buff cap +1";
		case RoguelikeStageRuleType::AI_FULL_MANA_REGEN:        return "AI full mana daily | Player creature speed +2";
		case RoguelikeStageRuleType::AI_FATIGUE_REDUCED:        return "AI fatigue halved | AI daily movement -100";
		case RoguelikeStageRuleType::LOW_TIER_STATS_REDUCED:    return "T1-T4 creature stats -30%";
		case RoguelikeStageRuleType::SMALL_STACK_PRAYER:        return "Stacks <=5 get Prayer (+4 ATK/DEF/Speed)";
		case RoguelikeStageRuleType::FLYING_LUCK_BONUS:         return "Flying units Luck +3";
		case RoguelikeStageRuleType::AI_FLEE_WILLINGNESS:        return "AI flee willingness +++ | First surrender free";
		case RoguelikeStageRuleType::MARKET_BUILDING_COSTLY:     return "Marketplace cost x2 | Market trade 50% cheaper";
		case RoguelikeStageRuleType::NEUTRAL_POWER_REDUCED:      return "Neutral power -40% | Gain 5 upgraded T6 creatures";
		case RoguelikeStageRuleType::AI_DAILY_EXPERIENCE:        return "AI heroes +500 XP daily | Secondary Skill drop x2";
		case RoguelikeStageRuleType::AI_TIER2_STATS_BUFFED:      return "AI T2 stats +50% | Creature Def Buff drop x2";
		case RoguelikeStageRuleType::AI_TIER3_STATS_BUFFED:      return "AI T3 stats +30% | Creature Atk Buff drop x2";
		case RoguelikeStageRuleType::AI_LUCK_INCREASED:          return "AI Luck +1 | Breath attack range +1";
		case RoguelikeStageRuleType::EXTRA_RETALIATION_ALL:      return "All +1 retaliation | Chosen tier no retaliation";
		case RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT:       return "Hired heroes +3 Enchanters | Chosen creature Aging";
		case RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED:      return "AI T4 speed +2 | Chosen tier speed +2";
		default: return "Unknown rule";
	}
}

void CampaignState::generateBuiltInRuleCandidates()
{
	if(!builtInRuleCandidates.empty())
		return;

	const int totalRules = static_cast<int>(RoguelikeBuiltInRuleType::COUNT);
	const int candidateCount = std::min(3, totalRules);

	int seed = 42;
	if(!stageSeeds.empty())
		seed = stageSeeds.begin()->second;
	CRandomGenerator rng(seed + 777);

	std::vector<int> pool;
	pool.reserve(totalRules);
	for(int i = 0; i < totalRules; ++i)
		pool.push_back(i);

	for(int i = totalRules - 1; i > 0; --i)
	{
		int j = rng.nextInt(0, i);
		std::swap(pool[i], pool[j]);
	}

	builtInRuleCandidates.clear();
	for(int i = 0; i < candidateCount; ++i)
		builtInRuleCandidates.push_back(static_cast<RoguelikeBuiltInRuleType>(pool[i]));
}

std::string getBuiltInRuleShortText(RoguelikeBuiltInRuleType rule)
{
	switch(rule)
	{
		case RoguelikeBuiltInRuleType::QUARTER_GOLD_MINE_BONUS:      return "Gold Prospector";
		case RoguelikeBuiltInRuleType::HALF_MOVEMENT_BATTLE_BONUS:   return "Battle March";
		case RoguelikeBuiltInRuleType::FIXED_INCOME_4000:            return "Steady Economy";
		case RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE:return "Glass Cannon Mage";
		case RoguelikeBuiltInRuleType::BUILDING_COST_RECRUITMENT:    return "Spartan Camp";
		case RoguelikeBuiltInRuleType::BARRACKS_ONLY:                return "Barracks Commander";
		case RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR:return "Dimension Walker";
		case RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS:     return "Gladiator";
		case RoguelikeBuiltInRuleType::SINGLE_SLOT_DOUBLE_GROWTH:    return "One-Stack Army";
		case RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL: return "Portal Tax";
		case RoguelikeBuiltInRuleType::DOUBLE_INCOME_NO_EARLY_GROWTH:return "Investor";
		case RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES:      return "Conqueror";
		case RoguelikeBuiltInRuleType::NEUTRAL_BLESSED_DOUBLE_HP:    return "Monster Hunter";
		case RoguelikeBuiltInRuleType::DOUBLE_SPELL_HALF_CREATURE_DMG:return "Arcane Dominion";
		case RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH:     return "Eagle Eye";
		case RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO:        return "Dynamic Duo";
		case RoguelikeBuiltInRuleType::TOWN_COUNT_GROWTH_SCALING:    return "Empire Builder";
		case RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY:              return "Pyromancer";
		case RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY:             return "Hydromancer";
		case RoguelikeBuiltInRuleType::ATK_DEF_DOUBLED_SP_KN_HALVED: return "Brute Force";
		case RoguelikeBuiltInRuleType::NO_RANGED_SPEED_BONUS:        return "Blitz Rush";
		case RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY:          return "Archer's Creed";
		case RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY:            return "Dragon Lord";
		case RoguelikeBuiltInRuleType::OBELISK_SIGHT_MOVEMENT_CAP:   return "Obelisk Vision";
		case RoguelikeBuiltInRuleType::NO_DWELLING_PREREQUISITES:    return "Free Architect";
		case RoguelikeBuiltInRuleType::STARTING_TIER7_DWELLING:      return "Ancient Citadel";
		case RoguelikeBuiltInRuleType::HERO_EXP_BONUS_30:            return "Veteran";
		default: return "Unknown rule";
	}
}

std::string getBuiltInRuleDisplayText(RoguelikeBuiltInRuleType rule)
{
	switch(rule)
	{
		case RoguelikeBuiltInRuleType::QUARTER_GOLD_MINE_BONUS:
			return "Gold Prospector: Starting gold x1/4. Capturing any mine instantly grants 2000 gold.";
		case RoguelikeBuiltInRuleType::HALF_MOVEMENT_BATTLE_BONUS:
			return "Battle March: Movement halved. Each battle (hero or neutral) grants +1000 movement.";
		case RoguelikeBuiltInRuleType::FIXED_INCOME_4000:
			return "Steady Economy: Daily gold income fixed at 4000. Gold income bonuses ignored. Monday Gold Reserve still applies.";
		case RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE:
			return "Glass Cannon Mage: Start with Adv Air + Earth magic + random Tome (Air/Earth). Own troops take 50% more damage.";
		case RoguelikeBuiltInRuleType::BUILDING_COST_RECRUITMENT:
			return "Spartan Camp: Fewer starting town buildings = cheaper recruitment (0 buildings = 5% cost, +12% per building).";
		case RoguelikeBuiltInRuleType::BARRACKS_ONLY:
			return "Barracks Commander: Only dwelling buildings can be built (no dependencies). Town creatures +50%.";
		case RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR:
			return "Dimension Walker: Movement x1/3. All heroes know Dimension Door (1/3 mana cost) + Basic Mysticism. Secondary skill reward rate doubled.";
		case RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS:
			return "Gladiator: Dominance victory +1 life (cap 5). Non-dominance win -1 life. Friendly wall damage doubled. Creature growth -25%.";
		case RoguelikeBuiltInRuleType::SINGLE_SLOT_DOUBLE_GROWTH:
			return "One-Stack Army: Heroes have only 1 army slot. Creature growth +50%. Carried creature stats +50% (ATK/DEF/DMG/HP).";
		case RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL:
			return "Portal Tax: Portals/gates cost 15% army. Heroes know Town Portal (1/3 cost) + Basic Earth Magic.";
		case RoguelikeBuiltInRuleType::DOUBLE_INCOME_NO_EARLY_GROWTH:
			return "Investor: Daily gold income doubled. Zero creature growth for the first week.";
		case RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES:
			return "Conqueror: Capturing a town claims all mines in its zone. Starting resources (excl. gold) set to 0. Resource income bonus +30%.";
		case RoguelikeBuiltInRuleType::NEUTRAL_BLESSED_DOUBLE_HP:
			return "Monster Hunter: Neutrals have permanent Adv Prayer (+4 ATK/DEF/SPD), tier+1. 50% chance to drop an artifact on kill.";
		case RoguelikeBuiltInRuleType::DOUBLE_SPELL_HALF_CREATURE_DMG:
			return "Arcane Dominion: Spell damage +80%. Creature damage halved. Start with a random spell damage orb.";
		case RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH:
			return "Eagle Eye: Start with Fly spell (1/3 cost) + Basic Air Magic. After week 2, creature growth becomes 0.";
		case RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO:
			return "Dynamic Duo: Hero cap is 2. Start with an extra hero + Basic Learning.";
		case RoguelikeBuiltInRuleType::TOWN_COUNT_GROWTH_SCALING:
			return "Empire Builder: Base creature growth -40%. Each additional town adds +40% growth.";
		case RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY:
			return "Pyromancer: Basic Fire Magic + Fire spellbook + Knowledge +2. Other magic schools disabled.";
		case RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY:
			return "Hydromancer: Basic Water Magic + Water spellbook + Knowledge +2. Other magic schools disabled.";
		case RoguelikeBuiltInRuleType::ATK_DEF_DOUBLED_SP_KN_HALVED:
			return "Brute Force: Campaign ATK/DEF bonuses doubled. SP/KN total halved.";
		case RoguelikeBuiltInRuleType::NO_RANGED_SPEED_BONUS:
			return "Blitz Rush: No ranged creatures allowed. All creature speed +2. Attacks cannot be retaliated.";
		case RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY:
			return "Archer's Creed: Only ranged creatures allowed. Main hero gets Basic Archery + Golden Bow.";
		case RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY:
			return "Dragon Lord: Start with 1 Azure Dragon. Normal recruitment and growth. Dragon stat bonuses available from Epic/Legendary rewards (3%).";
		case RoguelikeBuiltInRuleType::OBELISK_SIGHT_MOVEMENT_CAP:
			return "Obelisk Vision: Area around all obelisks revealed at start. Daily movement capped at 1500.";
		case RoguelikeBuiltInRuleType::NO_DWELLING_PREREQUISITES:
			return "Free Architect: All dwellings (T1-T7) require no prerequisite buildings — only gold and resources.";
		case RoguelikeBuiltInRuleType::STARTING_TIER7_DWELLING:
			return "Ancient Citadel: Starting town begins with T7 dwelling pre-built (prerequisite buildings are NOT included).";
		case RoguelikeBuiltInRuleType::HERO_EXP_BONUS_30:
			return "Veteran: All hero experience gains +30% (including opening bonuses and in-game battles/events). No drawback — ideal for beginners.";
		default:
			return "Unknown built-in rule";
	}
}

std::optional<CampaignScenarioID> CampaignState::lastScenario() const
{
	if (mapsConquered.empty())
		return std::nullopt;
	return mapsConquered.back();
}

std::set<CampaignScenarioID> CampaignState::conqueredScenarios() const
{
	std::set<CampaignScenarioID> result;
	result.insert(mapsConquered.begin(), mapsConquered.end());
	return result;
}

std::set<CampaignScenarioID> Campaign::allScenarios() const
{
	std::set<CampaignScenarioID> result;

	for (auto const & entry : scenarios)
	{
		if (entry.second.isNotVoid())
			result.insert(entry.first);
	}

	return result;
}

void Campaign::overrideCampaign()
{
	const JsonNode & overrides = LIBRARY->mapFormat->campaignOverrides(filename);

	if(!overrides["regions"].isNull())
		campaignRegions = CampaignRegions(overrides["regions"]);
	if (!overrides["scenarioCount"].isNull())
		numberOfScenarios = overrides["scenarioCount"].Integer();
	if(!overrides["loadingBackground"].isNull())
		loadingBackground = ImagePath::builtin(overrides["loadingBackground"].String());
	if(!overrides["videoRim"].isNull())
		videoRim = ImagePath::builtin(overrides["videoRim"].String());
	if(!overrides["introVideo"].isNull())
		introVideo = VideoPath::builtin(overrides["introVideo"].String());
	if(!overrides["outroVideo"].isNull())
		outroVideo = VideoPath::builtin(overrides["outroVideo"].String());
	if(!overrides["heroGemSorceress"].isNull())
		gemSorceressID = HeroTypeID(*LIBRARY->identifiersHandler->getIdentifier("hero", overrides["heroGemSorceress"]));
	if(!overrides["heroYogWizard"].isNull())
		yogWizardID = HeroTypeID(*LIBRARY->identifiersHandler->getIdentifier("hero", overrides["heroYogWizard"]));

	restrictGarrisonsAI	= overrides["restrictedGarrisonsForAI"].Bool();
}

void Campaign::overrideCampaignScenarios()
{
	const JsonNode & overrides = LIBRARY->mapFormat->campaignOverrides(filename);

	if(!overrides["scenarios"].isNull())
	{
		auto sc = overrides["scenarios"].Vector();
		for(int i = 0; i < sc.size(); i++)
		{
			auto it = scenarios.begin();
			std::advance(it, i);
			if(!sc.at(i)["voiceProlog"].isNull())
				it->second.prolog.prologVoice = AudioPath::builtin(sc.at(i)["voiceProlog"].String());
			if(!sc.at(i)["voiceEpilog"].isNull())
				it->second.epilog.prologVoice = AudioPath::builtin(sc.at(i)["voiceEpilog"].String());
		}
	}
}

int Campaign::scenariosCount() const
{
	return allScenarios().size();
}

const CampaignScenario & Campaign::scenario(CampaignScenarioID which) const
{
	assert(scenarios.count(which));
	assert(scenarios.at(which).isNotVoid());

	return scenarios.at(which);
}

bool CampaignState::isCampaignFinished() const
{
	return conqueredScenarios() == allScenarios();
}

HeroTypeID CampaignHeader::getYogWizardID() const
{
	return yogWizardID;
}
HeroTypeID CampaignHeader::getGemSorceressID() const
{
	return gemSorceressID;
}
bool CampaignHeader::restrictedGarrisonsForAI() const
{
	return restrictGarrisonsAI;
}

int CampaignHeader::getMaxHeroesOnMapOverride() const
{
	return maxHeroesOnMapOverride;
}

void CampaignState::setRefreshCosts(int32_t gold, int32_t ore, int32_t wood, int64_t exp)
{
	refreshCostGold = gold;
	refreshCostOre = ore;
	refreshCostWood = wood;
	refreshCostExp = exp;
}

void CampaignState::appendRefreshGroups(CampaignScenarioID scenarioId, int count, int8_t requestedRarity)
{
	// Rare fallback when pre-generated pool is exhausted.
	// Generates simple safe bonuses (gold, resources, exp, primary skills)
	// that never conflict with previous selections.
	auto & travel = const_cast<CampaignScenario &>(scenario(scenarioId)).travelOptions;
	auto & rng = CRandomGenerator::getDefault();

	const int stage = scenarioId.getNum();
	const bool isBossNow = CampaignState::isBossStage(scenarioId);
	ui8 previousDifficulty = 4;
	if(isBossNow)
		previousDifficulty = 3;
	else if(stage > 0)
	{
		CampaignScenarioID prev(stage - 1);
		previousDifficulty = getScenarioDifficulty(prev).value_or(scenario(prev).difficulty);
	}

	static const std::array<int, 6> GOLD_VALS   = {300, 500, 750, 1000, 1500, 2000};
	static const std::array<int, 6> RES_VALS    = {3,   5,   8,   10,   15,   20};
	static const std::array<int, 6> EXP_VALS    = {100, 250, 500, 750, 1000, 1500};
	static const std::array<int, 6> PSKILL_VALS = {1,   1,   2,   2,   3,    4};

	const auto strongestHero = HeroTypeID::CAMP_STRONGEST;

	for(int i = 0; i < count; ++i)
	{
		const auto rarity = (requestedRarity >= 0 && requestedRarity < 6)
			? static_cast<RoguelikeBonusRarity>(requestedRarity)
			: rollRarity(rng, previousDifficulty);
		const int r = static_cast<int>(rarity);
		travel.groupRarities.push_back(static_cast<int8_t>(rarity));

		auto makeRes = [&](EGameResID res, int base) {
			const int jitter = rng.nextInt(-2, 2) * (r >= 3 ? 2 : 1);
			CampaignBonus b(CampaignBonusStartingResources{GameResID(res), std::max(1, base + jitter)});
			b.roguelikeRarity = static_cast<int8_t>(r);
			return b;
		};
		auto makeGold = [&](int base) {
			const int jitter = rng.nextInt(-3, 3) * 50;
			CampaignBonus b(CampaignBonusStartingResources{GameResID(EGameResID::GOLD), std::max(100, base + jitter)});
			b.roguelikeRarity = static_cast<int8_t>(r);
			return b;
		};
		auto makeExp = [&](int base) {
			const int jitter = rng.nextInt(-2, 2) * 50;
			CampaignBonus b(CampaignBonusHeroExperience{strongestHero, static_cast<TExpType>(std::max(50, base + jitter))});
			b.roguelikeRarity = static_cast<int8_t>(r);
			return b;
		};
		auto makePSkill = [&](int stat, int amount) {
			CampaignBonusPrimarySkill ps;
			ps.hero = strongestHero;
			ps.amounts.fill(0);
			ps.amounts[stat] = static_cast<uint8_t>(amount);
			CampaignBonus b(ps);
			b.roguelikeRarity = static_cast<int8_t>(r);
			return b;
		};
		auto makeCommon = [&](int base) {
			const int jitter = rng.nextInt(-1, 2);
			CampaignBonus b(CampaignBonusStartingResources{GameResID(EGameResID::COMMON), std::max(1, base + jitter)});
			b.roguelikeRarity = static_cast<int8_t>(r);
			return b;
		};

		// Shuffle a variety of options so each fallback group looks different
		std::vector<CampaignBonus> options;
		options.push_back(makeGold(GOLD_VALS[r]));
		options.push_back(makeRes(EGameResID::ORE, RES_VALS[r]));
		options.push_back(makeRes(EGameResID::WOOD, RES_VALS[r]));
		options.push_back(makeCommon(RES_VALS[r]));
		options.push_back(makeExp(EXP_VALS[r]));
		options.push_back(makePSkill(0, PSKILL_VALS[r]));
		options.push_back(makePSkill(1, PSKILL_VALS[r]));
		options.push_back(makePSkill(2, PSKILL_VALS[r]));
		options.push_back(makePSkill(3, PSKILL_VALS[r]));

		// Pick 5 distinct options randomly
		for(int j = static_cast<int>(options.size()) - 1; j > 0; --j)
		{
			int k = rng.nextInt(0, j);
			std::swap(options[j], options[k]);
		}
		for(int j = 0; j < 5 && j < static_cast<int>(options.size()); ++j)
			travel.bonusesToChoose.push_back(options[j]);
	}
	logGlobal->info("Roguelike appendRefreshGroups: added %d fallback groups, total bonuses now %d",
		count, static_cast<int>(travel.bonusesToChoose.size()));
}

VCMI_LIB_NAMESPACE_END
