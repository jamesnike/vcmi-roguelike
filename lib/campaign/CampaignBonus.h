/*
 * CampaignBonus.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "CampaignConstants.h"
#include "../constants/EntityIdentifiers.h"
#include "../GameConstants.h"
#include "../serializer/ESerializationVersion.h"

VCMI_LIB_NAMESPACE_BEGIN

class CBinaryReader;
class MapIdentifiersH3M;
class JsonNode;

struct CampaignBonusSpell
{
	HeroTypeID hero;
	SpellID spell;
	SpellID spell2 = SpellID::NONE; // optional second spell bundled in the same bonus card

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & spell;
		if(h.version >= ESerializationVersion::ROGUELIKE_DUAL_SPELL)
			h & spell2;
	}
};

struct CampaignBonusCreatures
{
	HeroTypeID hero;
	CreatureID creature;
	int32_t amount = 0;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & creature;
		h & amount;
	}
};

struct CampaignBonusBuilding
{
	BuildingID buildingH3M;
	BuildingID buildingDecoded;

	template <typename Handler> void serialize(Handler &h)
	{
		h & buildingH3M;
		h & buildingDecoded;
	}
};

struct CampaignBonusArtifact
{
	HeroTypeID hero;
	ArtifactID artifact;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		if(h.version >= ESerializationVersion::CAMPAIGN_HERO_CAP)
		{
			std::string artKey;
			if(h.saving)
				artKey = ArtifactID::encode(artifact.getNum());
			h & artKey;
			if(!h.saving)
			{
				try
				{
					artifact = ArtifactID(ArtifactID::decode(artKey));
				}
				catch(const IdentifierResolutionException &)
				{
					artifact = ArtifactID::NONE;
				}
			}
		}
		else
		{
			h & artifact;
		}
	}
};

struct CampaignBonusSpellScroll
{
	HeroTypeID hero;
	SpellID spell;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & spell;
	}
};

struct CampaignBonusPrimarySkill
{
	HeroTypeID hero;
	std::array<uint8_t, 4> amounts = {};

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & amounts;
	}
};

struct CampaignBonusSecondarySkill
{
	HeroTypeID hero;
	SecondarySkill skill;
	int32_t mastery = 0;
	bool isLevelUp = false; // true → upgrade existing skill; false → grant new skill

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & skill;
		h & mastery;
		if(h.version >= ESerializationVersion::ROGUELIKE_SKILL_LEVELUP_FLAG)
			h & isLevelUp;
		else
			isLevelUp = false;
	}
};

struct CampaignBonusStartingResources
{
	GameResID resource;
	int32_t amount = 0;

	template <typename Handler> void serialize(Handler &h)
	{
		h & resource;
		h & amount;
	}
};

struct CampaignBonusHeroesFromScenario
{
	PlayerColor startingPlayer;
	CampaignScenarioID scenario;

	template <typename Handler> void serialize(Handler &h)
	{
		h & startingPlayer;
		h & scenario;
	}
};

struct CampaignBonusStartingHero
{
	PlayerColor startingPlayer;
	HeroTypeID hero;

	template <typename Handler> void serialize(Handler &h)
	{
		h & startingPlayer;
		h & hero;
	}
};

struct CampaignBonusCreatureUpgrade
{
	HeroTypeID hero;
	CreatureID fromCreature;
	CreatureID toCreature;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & fromCreature;
		h & toCreature;
	}
};

struct CampaignBonusHeroExperience
{
	HeroTypeID hero;
	TExpType experience = 0;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & experience;
	}
};

struct CampaignBonusExcludeCreature
{
	HeroTypeID hero = HeroTypeID::NONE;
	CreatureID creature;

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & creature;
	}
};

struct CampaignBonusExtraHero
{
	PlayerColor startingPlayer; // player who receives the extra hero

	template <typename Handler> void serialize(Handler &h)
	{
		h & startingPlayer;
	}
};

struct CampaignBonusMovementPoints
{
	HeroTypeID hero;
	int32_t points = 0; // bonus land movement points (permanent)

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & points;
	}
};

struct CampaignBonusMorale
{
	HeroTypeID hero;
	int32_t amount = 1; // permanent morale bonus (always +1 in practice)

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & amount;
	}
};

struct CampaignBonusLuck
{
	HeroTypeID hero;
	int32_t amount = 1; // permanent luck bonus (always +1 in practice)

	template <typename Handler> void serialize(Handler &h)
	{
		h & hero;
		h & amount;
	}
};

struct CampaignBonusCreatureGrowth
{
	int32_t tier   = 1; // 1-indexed creature tier (1 = cheapest, 7 = most expensive)
	int32_t amount = 0; // extra creatures produced per week in tier-T dwellings

	template <typename Handler> void serialize(Handler &h)
	{
		h & tier;
		h & amount;
	}
};

// Roguelike daily income percentage bonuses (one struct per type so that
// getType() == data.index() maps correctly to the three enum values).
// Each stores an integer percentage (e.g. 5 = +5%).
// Applied daily via Bresenham-style integer distribution.

struct CampaignBonusIncomeGold      // variant index 18 == INCOME_GOLD
{
	int32_t percent = 0; // deci-percent: 15 means 1.5%, 20 means 2%
	template <typename Handler> void serialize(Handler &h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_INCOME_PERCENT)
		{
			h & percent;
			if(!h.saving && h.version < ESerializationVersion::ROGUELIKE_INCOME_DECIPCT)
				percent *= 10;
		}
		else
			percent = 0;
	}
};

struct CampaignBonusIncomeWoodOre   // variant index 19 == INCOME_WOODORE
{
	int32_t percent = 0; // deci-percent: 30 means 3%, 50 means 5%
	template <typename Handler> void serialize(Handler &h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_INCOME_PERCENT)
		{
			h & percent;
			if(!h.saving && h.version < ESerializationVersion::ROGUELIKE_INCOME_DECIPCT)
				percent *= 10;
		}
		else
			percent = 0;
	}
};

struct CampaignBonusIncomeRare      // variant index 20 == INCOME_RARE
{
	int32_t percent = 0; // deci-percent
	template <typename Handler> void serialize(Handler &h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_INCOME_PERCENT)
		{
			h & percent;
			if(!h.saving && h.version < ESerializationVersion::ROGUELIKE_INCOME_DECIPCT)
				percent *= 10;
		}
		else
			percent = 0;
	}
};

struct CampaignBonusTownCreatures   // variant index 21 == TOWN_CREATURES
{
	int32_t tier   = 1; // 1-based creature tier (1 = Tier 1 … 7 = Tier 7)
	int32_t amount = 0; // number of creatures added to the starting town's recruitment pool
	template <typename Handler> void serialize(Handler &h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_TOWN_CREATURES)
		{
			h & tier;
			h & amount;
		}
		else
		{
			tier   = 1;
			amount = 0;
		}
	}
};

struct CampaignBonusExtraHeroExp    // variant index 22 == EXTRA_HERO_EXP
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusExtraHeroBuild  // variant index 23 == EXTRA_HERO_BUILD
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusExtraHeroFixedChoice  // variant index 24 == EXTRA_HERO_FIXED_CHOICE
{
	std::array<HeroTypeID, 5> candidates = {}; // 5 heroes to choose from; filled by server
	HeroTypeID hero = HeroTypeID::NONE;       // chosen hero; filled by client selection

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_EXTRA_HERO_BONUSES)
		{
			for(auto & c : candidates)
				h & c;
			h & hero;
		}
	}
};

struct CampaignBonusExtraHeroPrimarySkill  // variant index 25 == EXTRA_HERO_PRIMARY_SKILL
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusExtraHeroSecondarySkill  // variant index 26 == EXTRA_HERO_SECONDARY_SKILL
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusExtraHeroSpell  // variant index 27 == EXTRA_HERO_SPELL
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusRevealAIRange  // variant index 28 == REVEAL_AI_RANGE
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusRevealAIStats  // variant index 29 == REVEAL_AI_STATS
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusMovementCap    // variant index 30 == MOVEMENT_CAP
{
	int32_t cap = 5000; // raised daily movement carry-over cap
	template <typename Handler> void serialize(Handler & h)
	{
		h & cap;
	}
};

struct CampaignBonusExtraHeroMovement  // variant index 31 == EXTRA_HERO_MOVEMENT
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusCreatureDefBuff  // variant index 32 == CREATURE_DEF_BUFF
{
	HeroTypeID hero;
	int32_t tier    = 1; // 1-indexed creature tier (1–7)
	int32_t defense = 0; // +defense (0 if HP was chosen instead)
	int32_t hp      = 0; // +HP     (0 if defense was chosen instead)

	template <typename Handler> void serialize(Handler & h)
	{
		h & hero;
		h & tier;
		h & defense;
		h & hp;
	}
};

struct CampaignBonusCreatureAtkBuff  // variant index 33 == CREATURE_ATK_BUFF
{
	HeroTypeID hero;
	int32_t tier   = 1; // 1-indexed creature tier (1–7)
	int32_t attack = 0; // +attack (0 if damage was chosen instead)
	int32_t damage = 0; // +damage (0 if attack was chosen instead)

	template <typename Handler> void serialize(Handler & h)
	{
		h & hero;
		h & tier;
		h & attack;
		h & damage;
	}
};

struct CampaignBonusExtraHeroExtraBuild  // variant index 34 == EXTRA_HERO_EXTRA_BUILD
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusExtraHeroRecruitDiscount  // variant index 35 == EXTRA_HERO_RECRUIT_DISCOUNT
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusDoublePrimarySkill  // variant index 36 == DOUBLE_PRIMARY_SKILL
{
	int32_t skill = 0; // PrimarySkill index: 0=ATK, 1=DEF, 2=POWER, 3=KNOWLEDGE

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & skill;
		else
			skill = 0;
	}
};

struct CampaignBonusDoubleHeroExp  // variant index 37 == DOUBLE_HERO_EXP
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusDoubleCreatureStack  // variant index 38 == DOUBLE_CREATURE_STACK
{
	CreatureID creature = CreatureID::NONE; // chosen by player after selection

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & creature;
		else
			creature = CreatureID::NONE;
	}
};

struct CampaignBonusDoubleCreatureGrowth  // variant index 39 == DOUBLE_CREATURE_GROWTH
{
	int32_t tier = 1; // 1-indexed creature tier (1–7)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & tier;
		else
			tier = 1;
	}
};

struct CampaignBonusDoubleTownCreatures  // variant index 40 == DOUBLE_TOWN_CREATURES
{
	int32_t tier = 1; // 1-indexed creature tier (1–7)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & tier;
		else
			tier = 1;
	}
};

struct CampaignBonusDoubleCreatureBuff  // variant index 41 == DOUBLE_CREATURE_BUFF
{
	int32_t tier = 1; // 1-indexed creature tier (1–7)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & tier;
		else
			tier = 1;
	}
};

struct CampaignBonusDoubleIncome  // variant index 42 == DOUBLE_INCOME
{
	bool isGold = true; // true = double gold income %, false = double resource income %

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & isGold;
		else
			isGold = true;
	}
};

struct CampaignBonusDoubleStartingGold  // variant index 43 — DEPRECATED placeholder for save compatibility
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusDoubleStartingResource  // variant index 44 == DOUBLE_STARTING_RESOURCE
{
	GameResID resource = GameResID(EGameResID::NONE); // chosen by player after selection (wood/ore/mercury/sulfur/crystal/gems)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_DOUBLING_BONUSES)
			h & resource;
		else
			resource = GameResID(EGameResID::NONE);
	}
};

struct CampaignBonusRetreatRecovery  // variant index 45 == RETREAT_RECOVERY
{
	int32_t percent = 50; // recovery percentage for movement and mana on same-day re-hire

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_RETREAT_RECOVERY)
			h & percent;
		else
			percent = 50;
	}
};

struct CampaignBonusExtraRewardGroups  // variant index 46 == EXTRA_REWARD_GROUPS
{
	int32_t groups = 2;
	int32_t delayStages = 1; // stages to skip before applying (0 = apply now, 1 = skip one stage)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_EXTRA_REWARD_GROUPS)
			h & groups;
		else
			groups = 2;
		if(h.version >= ESerializationVersion::ROGUELIKE_EXTRA_REWARD_DELAY)
			h & delayStages;
		else
			delayStages = 0;
	}
};

struct CampaignBonusMondayGoldReserve  // variant index 47 == MONDAY_GOLD_RESERVE
{
	int32_t percent = 0; // percentage of current gold to add on Monday (e.g. 8 = +8%)

	template <typename Handler> void serialize(Handler & h)
	{
		if(h.version >= ESerializationVersion::ROGUELIKE_MONDAY_GOLD_RESERVE)
			h & percent;
		else
			percent = 0;
	}
};

struct CampaignBonusCompletionTicket  // variant index 48 == COMPLETION_TICKET
{
	template <typename Handler> void serialize(Handler &) {}
};

struct CampaignBonusSpellSpecialty  // variant index 49 == SPELL_SPECIALTY_ENHANCE
{
	HeroTypeID hero;
	SpellID spell;
	int32_t specialtyKind = 0; // 0=damage (SPECIAL_SPELL_LEV/SPECIFIC_SPELL_DAMAGE), 1=peculiar, 2=add_value
	int32_t addInfo = 0;       // pre-computed: 15 for damage, +/-1 for peculiar, 50% of original for add_value

	template <typename Handler> void serialize(Handler & h)
	{
		h & hero;
		h & spell;
		h & specialtyKind;
		h & addInfo;
	}
};

struct CampaignBonusSkillSpecialty  // variant index 50 == SKILL_SPECIALTY_ENHANCE
{
	HeroTypeID hero;
	SecondarySkill skill;
	int32_t enhanceValue = 0; // flat bonus added to the skill's primary effect

	template <typename Handler> void serialize(Handler & h)
	{
		h & hero;
		h & skill;
		h & enhanceValue;
	}
};

struct CampaignBonusBallistaSpecialty  // variant index 51 == BALLISTA_SPECIALTY_ENHANCE
{
	HeroTypeID hero;
	int32_t atkBonus = 3;
	int32_t defBonus = 3;

	template <typename Handler> void serialize(Handler & h)
	{
		h & hero;
		h & atkBonus;
		h & defBonus;
	}
};

class CampaignBonus
{
	using Variant = std::variant<
		CampaignBonusSpell, // UNTESTED
		CampaignBonusCreatures,
		CampaignBonusBuilding, // UNTESTED - broken, Long Live the King, Liberation last
		CampaignBonusArtifact,
		CampaignBonusSpellScroll,
		CampaignBonusPrimarySkill,
		CampaignBonusSecondarySkill,
		CampaignBonusStartingResources,
		CampaignBonusHeroesFromScenario,
		CampaignBonusStartingHero,
		CampaignBonusCreatureUpgrade,   // index 10 == CREATURE_UPGRADE
		CampaignBonusHeroExperience,    // index 11 == HERO_EXPERIENCE
		CampaignBonusExcludeCreature,   // index 12 == EXCLUDE_CREATURE
		CampaignBonusExtraHero,         // index 13 == EXTRA_HERO  (roguelike only)
		CampaignBonusMovementPoints,    // index 14 == MOVEMENT_POINTS (roguelike only)
		CampaignBonusMorale,            // index 15 == MORALE (roguelike only)
		CampaignBonusLuck,              // index 16 == LUCK   (roguelike only)
		CampaignBonusCreatureGrowth,    // index 17 == CREATURE_GROWTH (roguelike only)
		CampaignBonusIncomeGold,        // index 18 == INCOME_GOLD       (roguelike only)
		CampaignBonusIncomeWoodOre,     // index 19 == INCOME_WOODORE    (roguelike only)
		CampaignBonusIncomeRare,        // index 20 == INCOME_RARE       (roguelike only)
		CampaignBonusTownCreatures,     // index 21 == TOWN_CREATURES    (roguelike only)
		CampaignBonusExtraHeroExp,         // index 22 == EXTRA_HERO_EXP   (roguelike only)
		CampaignBonusExtraHeroBuild,       // index 23 == EXTRA_HERO_BUILD (roguelike only)
		CampaignBonusExtraHeroFixedChoice, // index 24 == EXTRA_HERO_FIXED_CHOICE (roguelike only)
		CampaignBonusExtraHeroPrimarySkill, // index 25 == EXTRA_HERO_PRIMARY_SKILL (roguelike only)
		CampaignBonusExtraHeroSecondarySkill, // index 26 == EXTRA_HERO_SECONDARY_SKILL (roguelike only)
		CampaignBonusExtraHeroSpell,         // index 27 == EXTRA_HERO_SPELL (roguelike only)
		CampaignBonusRevealAIRange,          // index 28 == REVEAL_AI_RANGE (roguelike only)
		CampaignBonusRevealAIStats,          // index 29 == REVEAL_AI_STATS (roguelike only)
		CampaignBonusMovementCap,            // index 30 == MOVEMENT_CAP   (roguelike only)
		CampaignBonusExtraHeroMovement,      // index 31 == EXTRA_HERO_MOVEMENT (roguelike only)
		CampaignBonusCreatureDefBuff,        // index 32 == CREATURE_DEF_BUFF (roguelike only)
		CampaignBonusCreatureAtkBuff,        // index 33 == CREATURE_ATK_BUFF (roguelike only)
		CampaignBonusExtraHeroExtraBuild,    // index 34 == EXTRA_HERO_EXTRA_BUILD (roguelike only)
		CampaignBonusExtraHeroRecruitDiscount, // index 35 == EXTRA_HERO_RECRUIT_DISCOUNT (roguelike only)
		CampaignBonusDoublePrimarySkill,     // index 36 == DOUBLE_PRIMARY_SKILL (roguelike only)
		CampaignBonusDoubleHeroExp,          // index 37 == DOUBLE_HERO_EXP (roguelike only)
		CampaignBonusDoubleCreatureStack,    // index 38 == DOUBLE_CREATURE_STACK (roguelike only)
		CampaignBonusDoubleCreatureGrowth,   // index 39 == DOUBLE_CREATURE_GROWTH (roguelike only)
		CampaignBonusDoubleTownCreatures,    // index 40 == DOUBLE_TOWN_CREATURES (roguelike only)
		CampaignBonusDoubleCreatureBuff,     // index 41 == DOUBLE_CREATURE_BUFF (roguelike only)
		CampaignBonusDoubleIncome,           // index 42 == DOUBLE_INCOME (roguelike only)
		CampaignBonusDoubleStartingGold,     // index 43 == DOUBLE_STARTING_GOLD (DEPRECATED placeholder)
		CampaignBonusDoubleStartingResource, // index 44 == DOUBLE_STARTING_RESOURCE (roguelike only)
		CampaignBonusRetreatRecovery,        // index 45 == RETREAT_RECOVERY (roguelike only)
		CampaignBonusExtraRewardGroups,      // index 46 == EXTRA_REWARD_GROUPS (roguelike only)
		CampaignBonusMondayGoldReserve,      // index 47 == MONDAY_GOLD_RESERVE (roguelike only)
		CampaignBonusCompletionTicket,       // index 48 == COMPLETION_TICKET (roguelike only)
		CampaignBonusSpellSpecialty,         // index 49 == SPELL_SPECIALTY_ENHANCE (roguelike only)
		CampaignBonusSkillSpecialty,         // index 50 == SKILL_SPECIALTY_ENHANCE (roguelike only)
		CampaignBonusBallistaSpecialty>;     // index 51 == BALLISTA_SPECIALTY_ENHANCE (roguelike only)

	Variant data;

	template<typename T, typename = void>
	struct HasHero : std::false_type { };

	template<typename T>
	struct HasHero<T, decltype(std::declval<T>().hero, void())> : std::true_type { };

public:
	CampaignBonus() = default;

	template<typename BonusType>
	CampaignBonus(const BonusType & value)
		:data(value)
	{}

	DLL_LINKAGE CampaignBonus(CBinaryReader & reader, const MapIdentifiersH3M & remapper, CampaignStartOptions mode);
	DLL_LINKAGE CampaignBonus(const JsonNode & json, CampaignStartOptions mode);

	template<typename T>
	const T & getValue() const
	{
		return std::get<T>(data);
	}

	HeroTypeID getTargetedHero() const
	{
		HeroTypeID result = HeroTypeID::CAMP_STRONGEST;

		std::visit([&result](const auto & bonusValue){
			if constexpr (HasHero<decltype(bonusValue)>::value)
			{
				result = bonusValue.hero;
			}
		}, data);

		return result;
	}

	bool isBonusForHero() const
	{
		auto type = getType();
		return type == CampaignBonusType::SPELL ||
			   type == CampaignBonusType::MONSTER ||
			   type == CampaignBonusType::ARTIFACT ||
			   type == CampaignBonusType::SPELL_SCROLL ||
			   type == CampaignBonusType::PRIMARY_SKILL ||
			   type == CampaignBonusType::SECONDARY_SKILL ||
			   type == CampaignBonusType::CREATURE_UPGRADE ||
			   type == CampaignBonusType::HERO_EXPERIENCE ||
		   type == CampaignBonusType::EXCLUDE_CREATURE ||
		   type == CampaignBonusType::MOVEMENT_POINTS ||
		   type == CampaignBonusType::MORALE ||
		   type == CampaignBonusType::LUCK ||
		   type == CampaignBonusType::CREATURE_DEF_BUFF ||
		   type == CampaignBonusType::CREATURE_ATK_BUFF ||
		   type == CampaignBonusType::DOUBLE_PRIMARY_SKILL ||
		   type == CampaignBonusType::DOUBLE_HERO_EXP ||
		   type == CampaignBonusType::DOUBLE_CREATURE_STACK ||
		   type == CampaignBonusType::SPELL_SPECIALTY_ENHANCE ||
		   type == CampaignBonusType::SKILL_SPECIALTY_ENHANCE ||
		   type == CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE;
	}

	CampaignBonusType getType() const
	{
		return static_cast<CampaignBonusType>(data.index());
	}

	DLL_LINKAGE JsonNode toJson() const;

	// Roguelike-only rarity tier (0=Common, 1=Uncommon, 2=Rare, 3=Epic; -1=not set).
	// Used only for display purposes in the bonus-selection popup.
	int8_t roguelikeRarity = -1;

	template <typename Handler> void serialize(Handler &h)
	{
		h & data;
		if(h.version >= ESerializationVersion::CAMPAIGN_HERO_CAP)
			h & roguelikeRarity;
		else
			roguelikeRarity = -1;
	}
};

VCMI_LIB_NAMESPACE_END
