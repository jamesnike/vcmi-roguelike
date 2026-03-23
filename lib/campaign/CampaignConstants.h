/*
 * CampaignConstants.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

VCMI_LIB_NAMESPACE_BEGIN

enum class CampaignVersion : uint8_t
{
	NONE = 0,
	RoE = 4,
	AB = 5,
	SoD = 6,
	WoG = 6,
	Chr = 7,

	HotA = 10,

	VCMI = 1,
	VCMI_MIN = 1,
	VCMI_MAX = 1,
};

enum class CampaignStartOptions : int8_t
{
	NONE = 0,
	START_BONUS,
	HERO_CROSSOVER,
	HERO_OPTIONS
};

enum class CampaignBonusType : int8_t
{
	SPELL,
	MONSTER,
	BUILDING,
	ARTIFACT,
	SPELL_SCROLL,
	PRIMARY_SKILL,
	SECONDARY_SKILL,
	RESOURCE,
	HEROES_FROM_PREVIOUS_SCENARIO,
	HERO,
	CREATURE_UPGRADE,  // roguelike only: upgrade an existing creature stack to its upgraded form
	HERO_EXPERIENCE,   // roguelike only: grant the hero raw experience (triggers normal level-up popup at game start)
	EXCLUDE_CREATURE,  // roguelike only: permanently suppress a native creature type from the hero's starting army
	EXTRA_HERO,        // roguelike only: spawn an additional random faction hero at each stage start
	MOVEMENT_POINTS,   // roguelike only: grant the hero permanent bonus land movement points
	MORALE,            // roguelike only: +1 permanent morale (chosen at most once per campaign)
	LUCK,              // roguelike only: +1 permanent luck   (chosen at most once per campaign)
	CREATURE_GROWTH,   // roguelike only: +N weekly growth to all tier-T dwellings the player owns
	INCOME_GOLD,       // roguelike only: +X% daily gold income (Bresenham daily distribution)
	INCOME_WOODORE,    // roguelike only: +X% daily wood, ore AND rare resource income (Bresenham daily distribution)
	INCOME_RARE,       // DEPRECATED — merged into INCOME_WOODORE; kept for save compatibility
	TOWN_CREATURES,    // roguelike only: +N creatures of tier T added to the starting town's recruitment pool
	EXTRA_HERO_EXP,         // roguelike only: extra hero starts with same exp as main hero; once per campaign
	EXTRA_HERO_BUILD,       // roguelike only: extra hero also grants 20% building cost reduction when garrisoned; once per campaign
	EXTRA_HERO_FIXED_CHOICE,   // roguelike only: player picks 1 of 5 heroes as fixed extra hero; Epic/Legendary; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_PRIMARY_SKILL,  // roguelike only: extra hero inherits main hero's primary skill bonuses; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_SECONDARY_SKILL, // roguelike only: extra hero inherits main hero's secondary skill bonuses; once per campaign; requires EXTRA_HERO
	EXTRA_HERO_SPELL,   // roguelike only: extra hero inherits main hero's campaign-granted spells; once per campaign; requires EXTRA_HERO
	REVEAL_AI_RANGE,    // roguelike only: right-click enemy hero shows movement range overlay; once per campaign
	REVEAL_AI_STATS,    // roguelike only: right-click enemy hero reveals primary skills; once per campaign
	MOVEMENT_CAP,       // roguelike only: raises daily movement carry-over cap from 4000 to 5000; once per campaign
	EXTRA_HERO_MOVEMENT, // roguelike only: extra hero inherits main hero's movement bonuses; once per campaign; requires EXTRA_HERO
	CREATURE_DEF_BUFF,   // roguelike only: +defense OR +HP for all your tier-T creatures (50/50)
	CREATURE_ATK_BUFF,   // roguelike only: +attack OR +damage for all your tier-T creatures (50/50)
	EXTRA_HERO_EXTRA_BUILD,     // roguelike only: extra hero grants +1 building per day when garrisoned in starting town; requires EXTRA_HERO_BUILD
	EXTRA_HERO_RECRUIT_DISCOUNT, // roguelike only: extra hero grants 10% recruit cost reduction when garrisoned in starting town; requires EXTRA_HERO_BUILD
	DOUBLE_PRIMARY_SKILL,   // roguelike only: double one primary skill (base only, excl. artifacts); once per skill per campaign
	DOUBLE_HERO_EXP,        // roguelike only: double accumulated hero experience; once per campaign
	DOUBLE_CREATURE_STACK,  // roguelike only: double one hero creature stack count (player chooses which); up to twice per campaign
	DOUBLE_CREATURE_GROWTH, // roguelike only: double creature growth for one tier; once per campaign
	DOUBLE_TOWN_CREATURES,  // roguelike only: double in-town creature count for one tier; once per campaign
	DOUBLE_CREATURE_BUFF,   // roguelike only: double all creature stat buffs for one tier; once per campaign
	DOUBLE_INCOME,          // roguelike only: double gold or resource income percentage; once per campaign
	DOUBLE_STARTING_GOLD,   // roguelike only: DEPRECATED — kept as placeholder for save compatibility (variant index stability)
	DOUBLE_STARTING_RESOURCE, // roguelike only: double one starting resource bonus (player chooses); once per campaign
	RETREAT_RECOVERY,       // roguelike only: hero recovers 50% movement & mana when re-hired after surrender/escape; once per campaign
	EXTRA_REWARD_GROUPS,    // roguelike only: stage after next gets +N extra opening reward groups (consumed after use); Junk/Common
	MONDAY_GOLD_RESERVE,    // roguelike only: +X% of current gold on Monday (after income); capped by town count
	COMPLETION_TICKET,      // roguelike only: +1 completion ticket (cap 2); usable for instant stage victory
	SPELL_SPECIALTY_ENHANCE, // roguelike only: enhance hero's spell specialty (+15% dmg or +1 buff value); up to twice per campaign
	SKILL_SPECIALTY_ENHANCE, // roguelike only: enhance hero's secondary skill specialty; up to twice per campaign
	BALLISTA_SPECIALTY_ENHANCE, // roguelike only: enhance ballista stats for ballista specialists; up to twice per campaign
};

VCMI_LIB_NAMESPACE_END
