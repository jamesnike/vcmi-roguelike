/*
 * CampaignBonus.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CampaignBonus.h"

#include "../filesystem/CBinaryReader.h"
#include "../mapping/MapIdentifiersH3M.h"
#include "../json/JsonNode.h"
#include "../constants/StringConstants.h"

VCMI_LIB_NAMESPACE_BEGIN

static const std::map<std::string, CampaignBonusType> bonusTypeMap = {
	{"spell", CampaignBonusType::SPELL},
	{"creature", CampaignBonusType::MONSTER},
	{"building", CampaignBonusType::BUILDING},
	{"artifact", CampaignBonusType::ARTIFACT},
	{"scroll", CampaignBonusType::SPELL_SCROLL},
	{"primarySkill", CampaignBonusType::PRIMARY_SKILL},
	{"secondarySkill", CampaignBonusType::SECONDARY_SKILL},
	{"resource", CampaignBonusType::RESOURCE},
	{"prevHero", CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO},
	{"hero", CampaignBonusType::HERO},
	{"creatureUpgrade", CampaignBonusType::CREATURE_UPGRADE},
	{"heroExperience",  CampaignBonusType::HERO_EXPERIENCE},
	{"excludeCreature", CampaignBonusType::EXCLUDE_CREATURE},
	{"extraHero",       CampaignBonusType::EXTRA_HERO},
	{"movementPoints",  CampaignBonusType::MOVEMENT_POINTS},
	{"morale",          CampaignBonusType::MORALE},
	{"luck",            CampaignBonusType::LUCK},
	{"creatureGrowth",  CampaignBonusType::CREATURE_GROWTH},
	{"incomeGold",      CampaignBonusType::INCOME_GOLD},
	{"incomeWoodOre",   CampaignBonusType::INCOME_WOODORE},
	{"incomeRare",      CampaignBonusType::INCOME_RARE},
	{"townCreatures",   CampaignBonusType::TOWN_CREATURES},
	{"extraHeroExp",    CampaignBonusType::EXTRA_HERO_EXP},
	{"extraHeroBuild",  CampaignBonusType::EXTRA_HERO_BUILD},
	{"extraHeroFixedChoice", CampaignBonusType::EXTRA_HERO_FIXED_CHOICE},
	{"extraHeroPrimarySkill", CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL},
	{"extraHeroSecondarySkill", CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL},
	{"extraHeroSpell",  CampaignBonusType::EXTRA_HERO_SPELL},
	{"revealAIRange",   CampaignBonusType::REVEAL_AI_RANGE},
	{"revealAIStats",   CampaignBonusType::REVEAL_AI_STATS},
	{"movementCap",     CampaignBonusType::MOVEMENT_CAP},
	{"extraHeroMovement", CampaignBonusType::EXTRA_HERO_MOVEMENT},
	{"creatureDefBuff", CampaignBonusType::CREATURE_DEF_BUFF},
	{"creatureAtkBuff", CampaignBonusType::CREATURE_ATK_BUFF},
	{"extraHeroExtraBuild", CampaignBonusType::EXTRA_HERO_EXTRA_BUILD},
	{"extraHeroRecruitDiscount", CampaignBonusType::EXTRA_HERO_RECRUIT_DISCOUNT},
	{"doublePrimarySkill",   CampaignBonusType::DOUBLE_PRIMARY_SKILL},
	{"doubleHeroExp",        CampaignBonusType::DOUBLE_HERO_EXP},
	{"doubleCreatureStack",  CampaignBonusType::DOUBLE_CREATURE_STACK},
	{"doubleCreatureGrowth", CampaignBonusType::DOUBLE_CREATURE_GROWTH},
	{"doubleTownCreatures",  CampaignBonusType::DOUBLE_TOWN_CREATURES},
	{"doubleCreatureBuff",   CampaignBonusType::DOUBLE_CREATURE_BUFF},
	{"doubleIncome",         CampaignBonusType::DOUBLE_INCOME},
	{"doubleStartingGold",   CampaignBonusType::DOUBLE_STARTING_GOLD},
	{"doubleStartingResource", CampaignBonusType::DOUBLE_STARTING_RESOURCE},
	{"retreatRecovery",      CampaignBonusType::RETREAT_RECOVERY},
	{"mondayGoldReserve",    CampaignBonusType::MONDAY_GOLD_RESERVE},
	{"completionTicket",     CampaignBonusType::COMPLETION_TICKET},
	{"spellSpecialtyEnhance", CampaignBonusType::SPELL_SPECIALTY_ENHANCE},
	{"skillSpecialtyEnhance", CampaignBonusType::SKILL_SPECIALTY_ENHANCE},
	{"ballistaSpecialtyEnhance", CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE},
};

static const std::map<std::string, HeroTypeID> heroSpecialMap = {
	{"strongest", HeroTypeID::CAMP_STRONGEST},
	{"generated", HeroTypeID::CAMP_GENERATED},
	{"random", HeroTypeID::CAMP_RANDOM}
};

static const std::map<std::string, EGameResID> resourceTypeMap = {
	{"wood", EGameResID::WOOD},
	{"mercury", EGameResID::MERCURY},
	{"ore", EGameResID::ORE},
	{"sulfur", EGameResID::SULFUR},
	{"crystal", EGameResID::CRYSTAL},
	{"gems", EGameResID::GEMS},
	{"gold", EGameResID::GOLD},
	{"common", EGameResID::COMMON},
	{"rare", EGameResID::RARE}
};

CampaignBonus::CampaignBonus(CBinaryReader & reader, const MapIdentifiersH3M & remapper, CampaignStartOptions mode)
{
	switch(mode)
	{
		case CampaignStartOptions::NONE:
			// in this mode game should not attempt to create instances of bonuses
			throw std::runtime_error("Attempt to create empty campaign bonus");

		case CampaignStartOptions::START_BONUS:
		{
			auto bonusType = static_cast<CampaignBonusType>(reader.readUInt8());

			switch(bonusType)
			{
				case CampaignBonusType::SPELL:
				{
					HeroTypeID hero(reader.readInt16());
					SpellID spell(reader.readUInt8());
					data = CampaignBonusSpell{remapper.remap(hero), spell};
					break;
				}
				case CampaignBonusType::MONSTER:
				{
					HeroTypeID hero(reader.readInt16());
					CreatureID creature(reader.readUInt16());
					int32_t amount = reader.readUInt16();
					data = CampaignBonusCreatures{remapper.remap(hero), remapper.remap(creature), amount};
					break;
				}
				case CampaignBonusType::BUILDING:
				{
					BuildingID building(reader.readUInt8());
					data = CampaignBonusBuilding{building, remapper.remapBuilding(std::nullopt, building)};
					break;
				}
				case CampaignBonusType::ARTIFACT:
				{
					HeroTypeID hero(reader.readInt16());
					ArtifactID artifact(reader.readUInt16());
					data = CampaignBonusArtifact{remapper.remap(hero), remapper.remap(artifact)};
					break;
				}
				case CampaignBonusType::SPELL_SCROLL:
				{
					HeroTypeID hero(reader.readInt16());
					SpellID spell(reader.readUInt8());
					data = CampaignBonusSpellScroll{remapper.remap(hero), spell};
					break;
				}
				case CampaignBonusType::PRIMARY_SKILL:
				{
					HeroTypeID hero(reader.readInt16());
					std::array<uint8_t, 4> amounts = {};
					for(auto & value : amounts)
						value = reader.readUInt8();

					data = CampaignBonusPrimarySkill{remapper.remap(hero), amounts};
					break;
				}
				case CampaignBonusType::SECONDARY_SKILL:
				{
					HeroTypeID hero(reader.readInt16());
					SecondarySkill skill(reader.readUInt8());
					int32_t skillMastery(reader.readUInt8());
					data = CampaignBonusSecondarySkill{remapper.remap(hero), remapper.remap(skill), skillMastery};
					break;
				}
				case CampaignBonusType::RESOURCE:
				{
					GameResID resource(reader.readInt8());
					int32_t amount(reader.readInt32());
					data = CampaignBonusStartingResources{resource, amount};
					break;
				}
				default:
					throw std::runtime_error("Corrupted or unsupported h3c file");
			}
			break;
		}
		case CampaignStartOptions::HERO_CROSSOVER: //reading of players (colors / scenarios ?) player can choose
		{
			PlayerColor player(reader.readUInt8());
			CampaignScenarioID scenario(reader.readUInt8());
			data = CampaignBonusHeroesFromScenario{player, scenario};
			break;
		}
		case CampaignStartOptions::HERO_OPTIONS: //heroes player can choose between
		{
			PlayerColor player(reader.readUInt8());
			HeroTypeID hero(reader.readInt16());
			data = CampaignBonusStartingHero{player, remapper.remap(hero)};
			break;
		}
		default:
		{
			throw std::runtime_error("Corrupted or unsupported h3c file");
		}
	}
}

CampaignBonus::CampaignBonus(const JsonNode & bjson, CampaignStartOptions mode)
{
	CampaignBonusType bonusType;

	if (!bjson["what"].isNull())
	{
		bonusType = bonusTypeMap.at(bjson["what"].String());
	}
	else if (mode == CampaignStartOptions::HERO_CROSSOVER)
	{
		bonusType = CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO;
	}
	else if (mode == CampaignStartOptions::HERO_OPTIONS)
	{
		bonusType = CampaignBonusType::HERO;
	}
	else
	{
		throw std::runtime_error("Corrupted or unsupported vcmp file");
	}

	const auto & decodeHeroTypeID = [](JsonNode heroType) -> HeroTypeID
	{
		if(vstd::contains(heroSpecialMap, heroType.String()))
			return heroSpecialMap.at(heroType.String());
		else
			return HeroTypeID(HeroTypeID::decode(heroType.String()));
	};

	switch(bonusType)
	{
		case CampaignBonusType::SPELL:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			SpellID spell(SpellID::decode(bjson["spellType"].String()));
			data = CampaignBonusSpell{hero, spell};
			break;
		}
		case CampaignBonusType::MONSTER:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			CreatureID creature(CreatureID::decode(bjson["creatureType"].String()));
			int32_t amount = bjson["creatureAmount"].Integer();
			data = CampaignBonusCreatures{hero, creature, amount};
			break;
		}
		case CampaignBonusType::BUILDING:
		{
			BuildingID building(vstd::find_pos(EBuildingType::names, bjson["buildingType"].String()));
			data = CampaignBonusBuilding{building, building};
			break;
		}
		case CampaignBonusType::ARTIFACT:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			ArtifactID artifact(ArtifactID::decode(bjson["artifactType"].String()));
			data = CampaignBonusArtifact{hero, artifact};
			break;
		}
		case CampaignBonusType::SPELL_SCROLL:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			SpellID spell(SpellID::decode(bjson["spellType"].String()));
			data = CampaignBonusSpellScroll{hero, spell};
			break;
		}
		case CampaignBonusType::PRIMARY_SKILL:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			std::array<uint8_t, 4> amounts = {};
			for(size_t i = 0; i < amounts.size(); ++i)
				amounts[i] = bjson[NPrimarySkill::names[i]].Integer();

			data = CampaignBonusPrimarySkill{hero, amounts};
			break;
		}
		case CampaignBonusType::SECONDARY_SKILL:
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			SecondarySkill skill(SecondarySkill::decode(bjson["skillType"].String()));
			int32_t skillMastery = bjson["skillMastery"].Integer();
			data = CampaignBonusSecondarySkill{hero, skill, skillMastery};
			break;
		}
		case CampaignBonusType::RESOURCE:
		{
			GameResID resource(resourceTypeMap.at(bjson["resourceType"].String()));
			int32_t resourceAmount(bjson["resourceAmount"].Integer());
			data = CampaignBonusStartingResources{resource, resourceAmount};
			break;
		}
		case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO: //reading of players (colors / scenarios ?) player can choose
		{
			PlayerColor player(SecondarySkill::decode(bjson["playerColor"].String()));
			CampaignScenarioID scenario(bjson["scenario"].Integer());
			data = CampaignBonusHeroesFromScenario{player, scenario};
			break;
		}
		case CampaignBonusType::HERO: //heroes player can choose between
		{
			PlayerColor player(SecondarySkill::decode(bjson["playerColor"].String()));
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			data = CampaignBonusStartingHero{player, hero};
			break;
		}
		case CampaignBonusType::CREATURE_UPGRADE: //roguelike: upgrade an existing creature stack
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			CreatureID fromCreature(CreatureID::decode(bjson["fromCreature"].String()));
			CreatureID toCreature(CreatureID::decode(bjson["toCreature"].String()));
			data = CampaignBonusCreatureUpgrade{hero, fromCreature, toCreature};
			break;
		}
		case CampaignBonusType::HERO_EXPERIENCE: //roguelike: grant raw experience to hero
		{
			HeroTypeID hero(decodeHeroTypeID(bjson["hero"]));
			TExpType experience = bjson["experience"].Integer();
			data = CampaignBonusHeroExperience{hero, experience};
			break;
		}
		default:
			throw std::runtime_error("Corrupted or unsupported h3c file");
	}
}

JsonNode CampaignBonus::toJson() const
{
	JsonNode bnode;

	const auto & encodeHeroTypeID = [](HeroTypeID heroType) -> JsonNode
	{
		if(vstd::contains(vstd::reverseMap(heroSpecialMap), heroType))
			return JsonNode(vstd::reverseMap(heroSpecialMap)[heroType]);
		else
			return JsonNode(HeroTypeID::encode(heroType));
	};

	bnode["what"].String() = vstd::reverseMap(bonusTypeMap).at(getType());

	switch (getType())
	{
		case CampaignBonusType::SPELL:
		{
			const auto & bonusValue = getValue<CampaignBonusSpell>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["spellType"].String() = SpellID::encode(bonusValue.spell.getNum());
			break;
		}
		case CampaignBonusType::MONSTER:
		{
			const auto & bonusValue = getValue<CampaignBonusCreatures>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["creatureType"].String() = CreatureID::encode(bonusValue.creature.getNum());
			bnode["creatureAmount"].Integer() = bonusValue.amount;
			break;
		}
		case CampaignBonusType::BUILDING:
		{
			const auto & bonusValue = getValue<CampaignBonusBuilding>();
			bnode["buildingType"].String() = EBuildingType::names[bonusValue.buildingDecoded.getNum()];
			break;
		}
		case CampaignBonusType::ARTIFACT:
		{
			const auto & bonusValue = getValue<CampaignBonusArtifact>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["artifactType"].String() = ArtifactID::encode(bonusValue.artifact.getNum());
			break;
		}
		case CampaignBonusType::SPELL_SCROLL:
		{
			const auto & bonusValue = getValue<CampaignBonusSpellScroll>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["spellType"].String() = SpellID::encode(bonusValue.spell.getNum());
			break;
		}
		case CampaignBonusType::PRIMARY_SKILL:
		{
			const auto & bonusValue = getValue<CampaignBonusPrimarySkill>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			for(size_t i = 0; i < bonusValue.amounts.size(); ++i)
				bnode[NPrimarySkill::names[i]].Integer() = bonusValue.amounts[i];
			break;
		}
		case CampaignBonusType::SECONDARY_SKILL:
		{
			const auto & bonusValue = getValue<CampaignBonusSecondarySkill>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["skillType"].String() = SecondarySkill::encode(bonusValue.skill.getNum());
			bnode["skillMastery"].Integer() = bonusValue.mastery;
			break;
		}
		case CampaignBonusType::RESOURCE:
		{
			const auto & bonusValue = getValue<CampaignBonusStartingResources>();
			bnode["resourceType"].String() = vstd::reverseMap(resourceTypeMap)[bonusValue.resource.getNum()];
			bnode["resourceAmount"].Integer() = bonusValue.amount;
			break;
		}
		case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO:
		{
			const auto & bonusValue = getValue<CampaignBonusHeroesFromScenario>();
			bnode["playerColor"].String() = PlayerColor::encode(bonusValue.startingPlayer);
			bnode["scenario"].Integer() = bonusValue.scenario.getNum();
			break;
		}
		case CampaignBonusType::HERO:
		{
			const auto & bonusValue = getValue<CampaignBonusStartingHero>();
			bnode["playerColor"].String() = PlayerColor::encode(bonusValue.startingPlayer);
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			break;
		}
		case CampaignBonusType::CREATURE_UPGRADE:
		{
			const auto & bonusValue = getValue<CampaignBonusCreatureUpgrade>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["fromCreature"].String() = CreatureID::encode(bonusValue.fromCreature.getNum());
			bnode["toCreature"].String() = CreatureID::encode(bonusValue.toCreature.getNum());
			break;
		}
		case CampaignBonusType::HERO_EXPERIENCE:
		{
			const auto & bonusValue = getValue<CampaignBonusHeroExperience>();
			bnode["hero"] = encodeHeroTypeID(bonusValue.hero);
			bnode["experience"].Integer() = bonusValue.experience;
			break;
		}
		case CampaignBonusType::CREATURE_DEF_BUFF:
		{
			const auto & v = getValue<CampaignBonusCreatureDefBuff>();
			bnode["hero"] = encodeHeroTypeID(v.hero);
			bnode["tier"].Integer() = v.tier;
			bnode["defense"].Integer() = v.defense;
			bnode["hp"].Integer() = v.hp;
			break;
		}
		case CampaignBonusType::CREATURE_ATK_BUFF:
		{
			const auto & v = getValue<CampaignBonusCreatureAtkBuff>();
			bnode["hero"] = encodeHeroTypeID(v.hero);
			bnode["tier"].Integer() = v.tier;
			bnode["attack"].Integer() = v.attack;
			bnode["damage"].Integer() = v.damage;
			break;
		}
		case CampaignBonusType::DOUBLE_PRIMARY_SKILL:
		{
			const auto & v = getValue<CampaignBonusDoublePrimarySkill>();
			bnode["skill"].Integer() = v.skill;
			break;
		}
		case CampaignBonusType::DOUBLE_CREATURE_STACK:
		{
			const auto & v = getValue<CampaignBonusDoubleCreatureStack>();
			if(v.creature != CreatureID::NONE)
				bnode["creature"].String() = CreatureID::encode(v.creature.getNum());
			break;
		}
		case CampaignBonusType::DOUBLE_CREATURE_GROWTH:
		{
			bnode["tier"].Integer() = getValue<CampaignBonusDoubleCreatureGrowth>().tier;
			break;
		}
		case CampaignBonusType::DOUBLE_TOWN_CREATURES:
		{
			bnode["tier"].Integer() = getValue<CampaignBonusDoubleTownCreatures>().tier;
			break;
		}
		case CampaignBonusType::DOUBLE_CREATURE_BUFF:
		{
			bnode["tier"].Integer() = getValue<CampaignBonusDoubleCreatureBuff>().tier;
			break;
		}
		case CampaignBonusType::DOUBLE_INCOME:
		{
			bnode["isGold"].Bool() = getValue<CampaignBonusDoubleIncome>().isGold;
			break;
		}
		case CampaignBonusType::DOUBLE_STARTING_RESOURCE:
		{
			bnode["resource"].Integer() = getValue<CampaignBonusDoubleStartingResource>().resource.getNum();
			break;
		}
		default:
			break;
	}
	return bnode;
}

VCMI_LIB_NAMESPACE_END
