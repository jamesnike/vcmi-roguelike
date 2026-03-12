/*
 * NewTurnProcessor.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "NewTurnProcessor.h"

#include "HeroPoolProcessor.h"

#include "../CGameHandler.h"

#include "../../lib/CPlayerState.h"
#include "../../lib/IGameSettings.h"
#include "../../lib/StartInfo.h"
#include "../../lib/campaign/CampaignBonus.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/callback/GameRandomizer.h"
#include "../../lib/constants/StringConstants.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CTownHandler.h"
#include "../../lib/entities/ResourceTypeHandler.h"
#include "../../lib/gameState/CGameState.h"
#include "../../lib/gameState/SThievesGuildInfo.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapObjects/CGTownInstance.h"
#include "../../lib/mapObjects/IOwnableObject.h"
#include "../../lib/mapObjects/MiscObjects.h"
#include "../../lib/mapping/CMap.h"
#include "../../lib/mapping/CCastleEvent.h"
#include "../../lib/networkPacks/PacksForClient.h"
#include "../../lib/networkPacks/StackLocation.h"
#include "../../lib/pathfinder/TurnInfo.h"
#include "../../lib/texts/CGeneralTextHandler.h"

#include <vstd/RNG.h>

NewTurnProcessor::NewTurnProcessor(CGameHandler * gameHandler)
	:gameHandler(gameHandler)
{
}

void NewTurnProcessor::handleTimeEvents(PlayerColor color)
{
	for (auto const & event : gameHandler->gameState().getMap().events)
	{
		if (!event.occursToday(gameHandler->gameState().day))
			continue;

		if (!event.affectsDifficulty(gameHandler->gameInfo().getStartInfo()->getDifficulty()))
			continue;

		if (!event.affectsPlayer(color, gameHandler->gameInfo().getPlayerState(color)->isHuman()))
			continue;

		InfoWindow iw;
		iw.player = color;
		iw.text = event.message;

		//give resources
		if (!event.resources.empty())
		{
			gameHandler->giveResources(color, event.resources);
			for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
				if (event.resources[i])
					iw.components.emplace_back(ComponentType::RESOURCE, i, event.resources[i]);
		}

		//remove objects specified by event
		for(const ObjectInstanceID objectIdToRemove : event.deletedObjectsInstances)
		{
			const auto * objectInstance = gameHandler->gameInfo().getObj(objectIdToRemove, false);
			if(objectInstance != nullptr)
				gameHandler->removeObject(objectInstance, PlayerColor::NEUTRAL);
		}
		gameHandler->sendAndApply(iw); //show dialog
	}
}

void NewTurnProcessor::handleTownEvents(const CGTownInstance * town)
{
	for (auto const & event : town->events)
	{
		if (!event.occursToday(gameHandler->gameState().day))
			continue;

		if (!event.affectsDifficulty(gameHandler->gameInfo().getStartInfo()->getDifficulty()))
			continue;

		PlayerColor player = town->getOwner();
		if (!event.affectsPlayer(player, gameHandler->gameInfo().getPlayerState(player)->isHuman()))
			continue;

		// dialog
		InfoWindow iw;
		iw.player = player;
		iw.text = event.message;

		if (event.resources.nonZero())
		{
			gameHandler->giveResources(player, event.resources);

			for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
				if (event.resources[i])
					iw.components.emplace_back(ComponentType::RESOURCE, i, event.resources[i]);
		}

		for (auto & i : event.buildings)
		{
			// Only perform action if:
			// 1. Building exists in town (don't attempt to build Lvl 5 guild in Fortress
			// 2. Building was not built yet
			// othervice, silently ignore / skip it
			if (town->getTown()->buildings.count(i) && !town->hasBuilt(i))
			{
				gameHandler->buildStructure(town->id, i, true);
				iw.components.emplace_back(ComponentType::BUILDING, BuildingTypeUniqueID(town->getFactionID(), i));
			}
		}

		if (!event.creatures.empty())
		{
			SetAvailableCreatures sac;
			sac.tid = town->id;
			sac.creatures = town->creatures;

			for (si32 i=0;i<event.creatures.size();i++) //creature growths
			{
				if (i < town->creatures.size() && !town->creatures.at(i).second.empty() && event.creatures.at(i) > 0)//there is dwelling
				{
					sac.creatures[i].first += event.creatures.at(i);
					iw.components.emplace_back(ComponentType::CREATURE, town->creatures.at(i).second.back(), event.creatures.at(i));
				}
			}

			gameHandler->sendAndApply(sac); //show dialog
		}
		gameHandler->sendAndApply(iw); //show dialog
	}
}

void NewTurnProcessor::onPlayerTurnStarted(PlayerColor which)
{
	const auto * playerState = gameHandler->gameState().getPlayerState(which);

	handleTimeEvents(which);
	for (const auto * t : playerState->getTowns())
		handleTownEvents(t);

	for (const auto * t : playerState->getTowns())
	{
		//garrison hero first - consistent with original H3 Mana Vortex and Battle Scholar Academy levelup windows order
		if (t->getGarrisonHero() != nullptr)
			gameHandler->objectVisited(t, t->getGarrisonHero());

		if (t->getVisitingHero() != nullptr)
			gameHandler->objectVisited(t, t->getVisitingHero());
	}
}

void NewTurnProcessor::onPlayerTurnEnded(PlayerColor which)
{
	const auto * playerState = gameHandler->gameState().getPlayerState(which);
	assert(playerState->status == EPlayerStatus::INGAME);

	if (playerState->getTowns().empty())
	{
		DaysWithoutTown pack;
		pack.player = which;
		pack.daysWithoutCastle = playerState->daysWithoutCastle.value_or(0) + 1;
		gameHandler->sendAndApply(pack);
	}
	else
	{
		if (playerState->daysWithoutCastle.has_value())
		{
			DaysWithoutTown pack;
			pack.player = which;
			pack.daysWithoutCastle = std::nullopt;
			gameHandler->sendAndApply(pack);
		}
	}

	// check for 7 days without castle
	gameHandler->checkVictoryLossConditionsForPlayer(which);

	bool newWeek = gameHandler->gameInfo().getDate(Date::DAY_OF_WEEK) == 7; // end of 7th day

	if (newWeek) //new heroes in tavern
		gameHandler->heroPool->onNewWeek(which);
}

ResourceSet NewTurnProcessor::generatePlayerIncome(PlayerColor playerID, bool newWeek)
{
	const auto & playerSettings = gameHandler->gameInfo().getPlayerSettings(playerID);
	const PlayerState & state = gameHandler->gameState().players.at(playerID);
	ResourceSet income;

	for (const auto & town : state.getTowns())
	{
		if (newWeek && town->hasBuilt(BuildingSubID::TREASURY))
		{
			//give 10% of starting gold
			income[EGameResID::GOLD] += state.resources[EGameResID::GOLD] / 10;
		}

		//give resources if there's a Mystic Pond
		if (newWeek && town->hasBuilt(BuildingSubID::MYSTIC_POND))
		{
			static constexpr std::array rareResources = {
				GameResID::MERCURY,
				GameResID::SULFUR,
				GameResID::CRYSTAL,
				GameResID::GEMS
			};

			auto resID = *RandomGeneratorUtil::nextItem(rareResources, gameHandler->getRandomGenerator());
			int resVal = gameHandler->getRandomGenerator().nextInt(1, 4);

			income[resID] += resVal;

			gameHandler->setObjPropertyValue(town->id, ObjProperty::BONUS_VALUE_FIRST, resID);
			gameHandler->setObjPropertyValue(town->id, ObjProperty::BONUS_VALUE_SECOND, resVal);
		}
	}

	for(auto & k : LIBRARY->resourceTypeHandler->getAllObjects())
	{
		income += state.valOfBonuses(BonusType::RESOURCES_CONSTANT_BOOST, BonusSubtypeID(k));
		income += state.valOfBonuses(BonusType::RESOURCES_TOWN_MULTIPLYING_BOOST, BonusSubtypeID(k)) * state.getTowns().size();
	}

	if(newWeek) //weekly crystal generation if 1 or more crystal dragons in any hero army or town garrison
	{
		bool hasCrystalGenCreature = false;
		for (const auto & hero : state.getHeroes())
			for(const auto & stack : hero->stacks)
				if(stack.second->hasBonusOfType(BonusType::SPECIAL_CRYSTAL_GENERATION))
					hasCrystalGenCreature = true;

		for(const auto & town : state.getTowns())
			for(const auto & stack : town->stacks)
				if(stack.second->hasBonusOfType(BonusType::SPECIAL_CRYSTAL_GENERATION))
					hasCrystalGenCreature = true;

		if(hasCrystalGenCreature)
			income[EGameResID::CRYSTAL] += 3;
	}

	TResources incomeHandicapped = income;
	incomeHandicapped.applyHandicap(playerSettings->handicap.percentIncome);

	for (const auto * obj :	state.getOwnedObjects())
		incomeHandicapped += obj->asOwnable()->dailyIncome();

	if (!state.isHuman())
	{
		// Initialize bonuses for different resources
		int difficultyIndex = gameHandler->gameState().getStartInfo()->difficulty;
		const std::string & difficultyName = GameConstants::DIFFICULTY_NAMES[difficultyIndex];
		const JsonNode & weeklyBonusesConfig = gameHandler->gameState().getSettings().getValue(EGameSettings::RESOURCES_WEEKLY_BONUSES_AI);
		const JsonNode & difficultyConfig = weeklyBonusesConfig[difficultyName];

		// Distribute weekly bonuses over 7 days, depending on the current day of the week
		for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
		{
			const std::string & name = i.toResource()->getJsonKey();
			int64_t weeklyBonus = difficultyConfig[name].Integer();
			int64_t dayOfWeek = gameHandler->gameState().getDate(Date::DAY_OF_WEEK);
			int64_t dailyIncome = incomeHandicapped[i];
			int64_t amountTillToday = dailyIncome * weeklyBonus * (dayOfWeek-1) / 7 / 100;
			int64_t amountAfterToday = dailyIncome * weeklyBonus * dayOfWeek / 7 / 100;
			int64_t dailyBonusToday = amountAfterToday - amountTillToday;
			int64_t totalIncomeToday = std::min(GameConstants::PLAYER_RESOURCES_CAP, incomeHandicapped[i] + dailyBonusToday);
			incomeHandicapped[i] = totalIncomeToday;
		}
	}

	// Apply roguelike income percentage bonuses (human player only).
	// Uses Bresenham-style integer distribution: extra = floor(day*base*pct/100) - floor((day-1)*base*pct/100)
	// This gives a stateless, per-day allocation that is mathematically exact over time.
	// E.g. +10% on 1 wood/day: gives +1 wood on day 10, 20, 30, ... → exactly 10% over any period.
	const auto * startInfo = gameHandler->gameState().getStartInfo();
	const auto & campState = startInfo ? startInfo->campState : nullptr;
	if(state.isHuman() && campState && campState->isRoguelikeCampaign())
	{
		// Cap building gold income in captured (non-starting) towns to Town Hall level (1000/day).
		// Compute each captured town's actual gold building produce dynamically and subtract
		// any amount above 1000.  This mirrors the visual "FORBIDDEN" display for City Hall /
		// Capitol in canBuildStructure().
		int32_t startTownObjectID = campState->getRoguelikeStartingTownObjectID();

		// Fallback for saves predating ROGUELIKE_CITY_HALL_LIMIT: pick the first
		// human-owned town as the presumed starting town so the income cap doesn't
		// accidentally apply to ALL towns (which would cap the starting town too).
		if(startTownObjectID < 0)
		{
			for(const auto * obj : state.getOwnedObjects())
			{
				if(dynamic_cast<const CGTownInstance *>(obj))
				{
					startTownObjectID = obj->id.getNum();
					logGlobal->warn("ROGUELIKE income cap: startTownObjectID was -1, falling back to town id=%d", startTownObjectID);
					break;
				}
			}
		}

		for(const auto * obj : state.getOwnedObjects())
		{
			const auto * town = dynamic_cast<const CGTownInstance *>(obj);
			if(!town) continue;
			if(startTownObjectID >= 0 && town->id.getNum() == startTownObjectID)
				continue; // starting town: full income allowed

			// Compute this town's actual gold building produce using the same upgrade-chain
			// logic as CGTownInstance::dailyIncome().
			int32_t townBuildingGold = 0;
			for(const auto & p : town->getTown()->buildings)
			{
				BuildingID buildingUpgrade;
				for(const auto & p2 : town->getTown()->buildings)
				{
					if(p2.second->upgrade == p.first)
						buildingUpgrade = p2.first;
				}
				if(!town->hasBuilt(buildingUpgrade) && town->hasBuilt(p.first))
					townBuildingGold += p.second->produce[EGameResID::GOLD];
			}

			static constexpr int32_t CAPTURED_TOWN_GOLD_CAP = 1000;
			const int32_t excess = std::max(0, townBuildingGold - CAPTURED_TOWN_GOLD_CAP);

			if(excess > 0)
			{
				logGlobal->info("ROGUELIKE income cap: town id=%d buildingGold=%d excess=%d",
					town->id.getNum(), townBuildingGold, excess);
				incomeHandicapped[EGameResID::GOLD] = std::max(int32_t(0),
					int32_t(incomeHandicapped[EGameResID::GOLD]) - excess);
			}
		}

		int goldPct = 0, woodOrePct = 0;

		auto collectBonus = [&](const CampaignBonus & b)
		{
			if(b.getType() == CampaignBonusType::INCOME_GOLD)
				goldPct += b.getValue<CampaignBonusIncomeGold>().percent;
			else if(b.getType() == CampaignBonusType::INCOME_WOODORE)
				woodOrePct += b.getValue<CampaignBonusIncomeWoodOre>().percent;
			else if(b.getType() == CampaignBonusType::INCOME_RARE)
				woodOrePct += b.getValue<CampaignBonusIncomeRare>().percent; // old saves: fold into woodOre
		};

		for(const auto & b : campState->getPersistentBonuses())
			collectBonus(b);
		const auto scen = campState->currentScenario();
		if(scen)
			for(const auto & b : campState->getBonuses(*scen))
				collectBonus(b);

		// DOUBLE_INCOME: apply from current-stage bonuses only.
		if(scen)
		{
			for(const auto & b : campState->getBonuses(*scen))
			{
				if(b.getType() != CampaignBonusType::DOUBLE_INCOME) continue;
				const auto & dbl = b.getValue<CampaignBonusDoubleIncome>();
				if(dbl.isGold)
					goldPct *= 2;
				else
					woodOrePct *= 2;
			}
		}

		if(goldPct > 0 || woodOrePct > 0)
		{
			// Piecewise multiplier: linear up to threshold, then sqrt slowdown.
			//   x = max(raw - 8, 0)    where raw = 0.5*buildings + mines
			//   x <= 15: multiplier = x
			//   x >  15: multiplier = 15 + floor(3 * sqrt(x - 15))
			//   final multiplier = max(floor(kDampening * rawMultiplier), 1)
			constexpr double kIncomeDampening = 0.6;
			double raw = 0.0;
			if(startTownObjectID >= 0)
			{
				const CGTownInstance * startTown = gameHandler->gameState().getTown(ObjectInstanceID(startTownObjectID));
				if(startTown && startTown->getOwner() == state.color)
					raw += 0.5 * startTown->getBuildings().size();
			}
			for(const auto * obj : state.getOwnedObjects())
			{
				if(dynamic_cast<const CGMine *>(obj))
					raw += 1.0;
			}
			const int x = std::max(static_cast<int>(raw) - 8, 0);
			const int rawMultiplier = (x <= 15) ? x : 15 + static_cast<int>(3.0 * std::sqrt(static_cast<double>(x - 15)));
			const int buildingMultiplier = std::max(static_cast<int>(kIncomeDampening * rawMultiplier), 1);

			const int scaledGoldPct    = goldPct    * buildingMultiplier;
			const int scaledWoodOrePct = woodOrePct * buildingMultiplier;

			// Snapshot base income before adding the roguelike bonus so the percentage
			// is always applied to the unmodified value (no compounding within the same call).
			const TResources baseIncome = incomeHandicapped;
			const int64_t day  = gameHandler->gameState().getDate(Date::DAY);
			const int64_t prev = day - 1;

			// Bresenham daily allocator: how much of the percentage bonus falls on today.
			// pct is in deci-percent (15 = 1.5%), so divide by 1000 instead of 100.
			auto bresenhamExtra = [&](int64_t base, int64_t pct) -> int64_t
			{
				return (day * base * pct / 1000) - (prev * base * pct / 1000);
			};

			if(scaledGoldPct > 0)
				incomeHandicapped[EGameResID::GOLD] += bresenhamExtra(baseIncome[EGameResID::GOLD], scaledGoldPct);

			if(scaledWoodOrePct > 0)
			{
				incomeHandicapped[EGameResID::WOOD] += bresenhamExtra(baseIncome[EGameResID::WOOD], scaledWoodOrePct);
				incomeHandicapped[EGameResID::ORE]  += bresenhamExtra(baseIncome[EGameResID::ORE],  scaledWoodOrePct);
				static constexpr std::array<EGameResID, 4> RARE_TYPES = {
					EGameResID::MERCURY, EGameResID::SULFUR,
					EGameResID::CRYSTAL, EGameResID::GEMS
				};
				for(const EGameResID rare : RARE_TYPES)
					incomeHandicapped[rare] += bresenhamExtra(baseIncome[rare], scaledWoodOrePct);
			}
		}
	}

	// Built-in rule: AUTO_CAPTURE_ZONE_MINES — +60% all resource income
	if(state.isHuman() && campState && campState->isRoguelikeCampaign()
		&& campState->hasBuiltInRule(RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES))
	{
		for(auto resType : LIBRARY->resourceTypeHandler->getAllObjects())
			incomeHandicapped[resType] = incomeHandicapped[resType] * 160 / 100;
	}

	// Stage rule: halve income using Bresenham-style distribution so fractional
	// amounts accumulate correctly (e.g. 1 wood/day → 1 wood every 2 days).
	if(campState && campState->isRoguelikeCampaign())
	{
		const auto scen2 = campState->currentScenario();
		if(scen2.has_value())
		{
			const auto & rules = campState->getStageRules(*scen2);
			bool halveGold = std::find(rules.begin(), rules.end(), RoguelikeStageRuleType::GOLD_INCOME_HALVED) != rules.end();
			bool halveResources = std::find(rules.begin(), rules.end(), RoguelikeStageRuleType::RESOURCE_INCOME_HALVED) != rules.end();
			if(halveGold || halveResources)
			{
				const int64_t day  = gameHandler->gameState().getDate(Date::DAY);
				const int64_t prev = day - 1;
				for(auto resType : LIBRARY->resourceTypeHandler->getAllObjects())
				{
					if(resType == EGameResID::GOLD && !halveGold)
						continue;
					if(resType != EGameResID::GOLD && !halveResources)
						continue;
					const int64_t base = incomeHandicapped[resType];
					if(base <= 0)
						continue;
					int64_t halved = (day * base) / 2 - (prev * base) / 2;
					incomeHandicapped[resType] = halved;
				}
			}
		}
	}

	// Stage rule: double non-gold resource income for AI players
	if(!state.isHuman() && campState && campState->isRoguelikeCampaign())
	{
		const auto scen3 = campState->currentScenario();
		if(scen3.has_value())
		{
			const auto & rules = campState->getStageRules(*scen3);
			bool doubleRes = std::find(rules.begin(), rules.end(), RoguelikeStageRuleType::AI_DOUBLE_RESOURCE) != rules.end();
			if(doubleRes)
			{
				for(auto resType : LIBRARY->resourceTypeHandler->getAllObjects())
				{
					if(resType == EGameResID::GOLD)
						continue;
					incomeHandicapped[resType] *= 2;
				}
			}
		}
	}

	// Built-in rule: FIXED_INCOME_4000 — human player gold income forced to 4000
	if(state.isHuman() && campState && campState->isRoguelikeCampaign()
		&& campState->hasBuiltInRule(RoguelikeBuiltInRuleType::FIXED_INCOME_4000))
	{
		incomeHandicapped[EGameResID::GOLD] = 4000;
	}

	// Built-in rule: DOUBLE_INCOME_NO_EARLY_GROWTH — human player gold income doubled
	if(state.isHuman() && campState && campState->isRoguelikeCampaign()
		&& campState->hasBuiltInRule(RoguelikeBuiltInRuleType::DOUBLE_INCOME_NO_EARLY_GROWTH))
	{
		incomeHandicapped[EGameResID::GOLD] *= 2;
	}

	return incomeHandicapped;
}

SetAvailableCreatures NewTurnProcessor::generateTownGrowth(const CGTownInstance * t, EWeekType weekType, CreatureID creatureWeek, bool firstDay, int additionalGrowth)
{
	SetAvailableCreatures sac;
	PlayerColor player = t->tempOwner;

	sac.tid = t->id;
	sac.creatures = t->creatures;

	int growthNerfedTier = -1;
	if (player.isValidPlayer())
	{
		const auto * startInfo = gameHandler->gameState().getStartInfo();
		const auto & campState = startInfo ? startInfo->campState : nullptr;
		if(campState && campState->isRoguelikeCampaign())
		{
			auto scen = campState->currentScenario();
			if(scen)
			{
				const auto & stRules = campState->getStageRules(*scen);
				bool hasGrowthRule = std::find(stRules.begin(), stRules.end(),
					RoguelikeStageRuleType::MOST_BUFFED_TIER_GROWTH_HALVED) != stRules.end();
				if(hasGrowthRule)
					growthNerfedTier = campState->getMostBuffedGrowthTier(*scen);
			}
		}
	}

	for (int k=0; k < t->getTown()->creatures.size(); k++)
	{
		if (t->creatures.at(k).second.empty())
			continue;

		// For slots populated by the TOWN_CREATURES campaign bonus the dwelling is not
		// built yet.  Skip weekly growth for these slots so the bonus acts as a
		// one-time recruitment pool rather than ongoing production.  Once the player
		// actually constructs the dwelling the normal growth path takes over.
		const BuildingID baseDwelling = BuildingID(BuildingID::getDwellingFromLevel(k, 0));
		if(!t->hasBuilt(baseDwelling))
		{
			logGlobal->info("generateTownGrowth: tier=%d dwelling NOT built, preserving count=%d creatures=%d (TOWN_CREATURES slot)",
				k + 1, t->creatures.at(k).first, static_cast<int>(t->creatures.at(k).second.size()));
			continue;
		}

		uint32_t creaturesBefore = t->creatures.at(k).first;
		uint32_t creatureGrowth = 0;
		const CCreature *cre = t->creatures.at(k).second.back().toCreature();

		if (firstDay)
		{
			creatureGrowth = cre->getGrowth();
		}
		else
		{
			creatureGrowth = t->creatureGrowth(k);

			//Deity of fire week - upgrade both imps and upgrades
			if (weekType == EWeekType::DEITYOFFIRE && vstd::contains(t->creatures.at(k).second, creatureWeek))
				creatureGrowth += additionalGrowth;

			//bonus week, effect applies only to identical creatures
			if (weekType == EWeekType::BONUS_GROWTH && cre->getId() == creatureWeek)
				creatureGrowth += additionalGrowth;
		}

		// Neutral towns have halved creature growth
		if (!player.isValidPlayer())
			creatureGrowth /= 2;

		if(growthNerfedTier > 0 && cre->getLevel() == growthNerfedTier)
			creatureGrowth /= 2;

		// Built-in rule growth modifiers (human towns only)
		if(player.isValidPlayer())
		{
			const auto * startInfo2 = gameHandler->gameState().getStartInfo();
			const auto & campState2 = startInfo2 ? startInfo2->campState : nullptr;
			if(campState2 && campState2->isRoguelikeCampaign())
			{
				const auto * ps2 = gameHandler->gameInfo().getPlayerState(player);
				if(ps2 && ps2->isHuman())
				{
					const int64_t day = gameHandler->gameState().getDate(Date::DAY);

					if(campState2->hasBuiltInRule(RoguelikeBuiltInRuleType::DOUBLE_INCOME_NO_EARLY_GROWTH) && day <= 7)
						creatureGrowth = 0;

					if(campState2->hasBuiltInRule(RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH) && day > 14)
						creatureGrowth = 0;

					if(campState2->hasBuiltInRule(RoguelikeBuiltInRuleType::TOWN_COUNT_GROWTH_SCALING))
					{
						int townCount = static_cast<int>(ps2->getTowns().size());
						int growthPct = 60 + townCount * 40; // -40% base + 40% per town
						creatureGrowth = creatureGrowth * growthPct / 100;
					}

					if(campState2->hasBuiltInRule(RoguelikeBuiltInRuleType::SINGLE_SLOT_DOUBLE_GROWTH))
						creatureGrowth = creatureGrowth * 150 / 100;

					if(campState2->hasBuiltInRule(RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS))
						creatureGrowth = creatureGrowth * 75 / 100;
				}
			}
		}

		uint32_t resultingCreatures = 0;

		if (weekType == EWeekType::PLAGUE)
			resultingCreatures = creaturesBefore / 2;
		else if (weekType == EWeekType::DOUBLE_GROWTH && vstd::contains(t->creatures.at(k).second, creatureWeek))
			resultingCreatures = (creaturesBefore + creatureGrowth) * 2;
		else
			resultingCreatures = creaturesBefore + creatureGrowth;

		sac.creatures.at(k).first = resultingCreatures;
	}

	return sac;
}

void NewTurnProcessor::updateNeutralTownGarrison(const CGTownInstance * t, int currentWeek) const
{
	assert(t);
	assert(!t->getOwner().isValidPlayer());

	constexpr int randomRollsCounts = 3; // H3 makes around 3 random rolls to make simple bell curve distribution
	constexpr int upgradeChance = 5; // Chance for a unit to get an upgrade
	constexpr int growthChanceFort = 80; // Chance for growth to occur in towns with fort built
	constexpr int growthChanceVillage = 40; // Chance for growth to occur in towns without fort

	const auto & takeFromAvailable = [this, t](CreatureID creatureID)
	{
		int tierToSubstract = -1;
		for (int i = 0; i < t->getTown()->creatures.size(); ++i)
			if (vstd::contains(t->getTown()->creatures[i], creatureID))
				tierToSubstract = i;

		if (tierToSubstract == -1)
			return; // impossible?

		int creaturesAvailable = t->creatures[tierToSubstract].first;
		int creaturesRecruited = creatureID.toCreature()->getGrowth();
		int creaturesLeft = std::max(0, creaturesAvailable - creaturesRecruited);

		if (creaturesLeft != creaturesAvailable)
		{
			SetAvailableCreatures sac;
			sac.tid = t->id;
			sac.creatures = t->creatures;
			sac.creatures[tierToSubstract].first = creaturesLeft;
			gameHandler->sendAndApply(sac);
		}
	};

	int growthChance = t->hasFort()	? growthChanceFort : growthChanceVillage;
	int growthRoll = gameHandler->getRandomGenerator().nextInt(0, 99);

	if (growthRoll >= growthChance)
		return;

	int tierRoll = 0;
	for(int i = 0; i < randomRollsCounts; ++i)
		tierRoll += gameHandler->getRandomGenerator().nextInt(0, currentWeek);

	// NOTE: determined by observing H3 games, might not match H3 100%
	int tierToGrow = std::clamp(tierRoll / randomRollsCounts, 0, 6) + 1;

	bool upgradeUnit = gameHandler->getRandomGenerator().nextInt(0, 99) < upgradeChance;

	// Check if town garrison already has unit of specified tier
	for(const auto & slot : t->Slots())
	{
		const auto * creature = slot.second->getCreature();

		if (creature->getFactionID() != t->getFactionID())
			continue;

		if (creature->getLevel() != tierToGrow)
			continue;

		StackLocation stackLocation(t->id, slot.first);
		gameHandler->changeStackCount(stackLocation, creature->getGrowth(), ChangeValueMode::RELATIVE);
		takeFromAvailable(creature->getGrowth());

		if (upgradeUnit && !creature->upgrades.empty())
		{
			CreatureID upgraded = *RandomGeneratorUtil::nextItem(creature->upgrades, gameHandler->getRandomGenerator());
			gameHandler->changeStackType(stackLocation, upgraded.toCreature());
		}
		else
			gameHandler->changeStackType(stackLocation, creature);
		return;
	}

	// No existing creatures in garrison, but we have a free slot we can use
	SlotID freeSlotID = t->getFreeSlot();
	if (freeSlotID.validSlot())
	{
		for (auto const & tierVector : t->getTown()->creatures)
		{
			CreatureID baseCreature	= tierVector.at(0);

			if (baseCreature.toEntity(LIBRARY)->getLevel() != tierToGrow)
				continue;

			StackLocation stackLocation(t->id, freeSlotID);

			if (upgradeUnit && !baseCreature.toCreature()->upgrades.empty())
			{
				CreatureID upgraded = *RandomGeneratorUtil::nextItem(baseCreature.toCreature()->upgrades, gameHandler->getRandomGenerator());
				gameHandler->insertNewStack(stackLocation, upgraded.toCreature(), upgraded.toCreature()->getGrowth());
				takeFromAvailable(upgraded.toCreature()->getGrowth());
			}
			else
			{
				gameHandler->insertNewStack(stackLocation, baseCreature.toCreature(), baseCreature.toCreature()->getGrowth());
				takeFromAvailable(baseCreature.toCreature()->getGrowth());
			}

			return;
		}
	}
}

RumorState NewTurnProcessor::pickNewRumor()
{
	RumorState newRumor;

	static const std::vector<RumorState::ERumorType> rumorTypes = {RumorState::TYPE_MAP, RumorState::TYPE_SPECIAL, RumorState::TYPE_RAND, RumorState::TYPE_RAND};
	std::vector<RumorState::ERumorTypeSpecial> sRumorTypes = {
															  RumorState::RUMOR_OBELISKS, RumorState::RUMOR_ARTIFACTS, RumorState::RUMOR_ARMY, RumorState::RUMOR_INCOME};
	if(gameHandler->gameState().getMap().grailPos.isValid()) // Grail should always be on map, but I had related crash I didn't manage to reproduce
		sRumorTypes.push_back(RumorState::RUMOR_GRAIL);

	int rumorId = -1;
	int rumorExtra = -1;
	auto & rand = gameHandler->getRandomGenerator();
	newRumor.type = *RandomGeneratorUtil::nextItem(rumorTypes, rand);

	do
	{
		switch(newRumor.type)
		{
			case RumorState::TYPE_SPECIAL:
			{
				SThievesGuildInfo tgi;
				gameHandler->gameState().obtainPlayersStats(tgi, 20);
				rumorId = *RandomGeneratorUtil::nextItem(sRumorTypes, rand);
				if(rumorId == RumorState::RUMOR_GRAIL)
				{
					rumorExtra = gameHandler->gameState().getTile(gameHandler->gameState().getMap().grailPos)->getTerrainID().getNum();
					break;
				}

				std::vector<PlayerColor> players = {};
				switch(rumorId)
				{
					case RumorState::RUMOR_OBELISKS:
						players = tgi.obelisks[0];
						break;

					case RumorState::RUMOR_ARTIFACTS:
						players = tgi.artifacts[0];
						break;

					case RumorState::RUMOR_ARMY:
						players = tgi.army[0];
						break;

					case RumorState::RUMOR_INCOME:
						players = tgi.income[0];
						break;
				}
				rumorExtra = RandomGeneratorUtil::nextItem(players, rand)->getNum();

				break;
			}
			case RumorState::TYPE_MAP:
				// Makes sure that map rumors only used if there enough rumors too choose from
				if(!gameHandler->gameState().getMap().rumors.empty() && (gameHandler->gameState().getMap().rumors.size() > 1 || !gameHandler->gameState().currentRumor.last.count(RumorState::TYPE_MAP)))
				{
					rumorId = rand.nextInt(gameHandler->gameState().getMap().rumors.size() - 1);
					break;
				}
				else
					newRumor.type = RumorState::TYPE_RAND;
				[[fallthrough]];

			case RumorState::TYPE_RAND:
				auto vector = LIBRARY->generaltexth->findStringsWithPrefix("core.randtvrn");
				rumorId = rand.nextInt(static_cast<int>(vector.size()) - 1);

				break;
		}
	}
	while(!newRumor.update(rumorId, rumorExtra));

	return newRumor;
}

std::tuple<EWeekType, CreatureID, int> NewTurnProcessor::pickWeekType(bool newMonth)
{
	std::vector<std::tuple<CreatureID, int>> creaturesWithDeityOfFireBonus;
	for(const auto & bonus : *gameHandler->gameState().globalEffects.getBonusesOfType(BonusType::DEITYOFFIRE))
		creaturesWithDeityOfFireBonus.push_back({bonus->subtype.as<CreatureID>(), bonus->val});
	if(!creaturesWithDeityOfFireBonus.empty())
	{
		auto item = *RandomGeneratorUtil::nextItem(creaturesWithDeityOfFireBonus, gameHandler->getRandomGenerator());
		return { EWeekType::DEITYOFFIRE, std::get<0>(item), std::get<1>(item)};
	}

	if(!gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::CREATURES_ALLOW_RANDOM_SPECIAL_WEEKS))
		return { EWeekType::NORMAL, CreatureID::NONE, 0};

	int monthType = gameHandler->getRandomGenerator().nextInt(99);
	if (newMonth) //new month
	{
		if (monthType < gameHandler->gameInfo().getSettings().getInteger(EGameSettings::CREATURES_MONTH_DOUBLE_GROWTH_PROBABILITY)) //double growth
		{
			if (gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::CREATURES_ALLOW_ALL_FOR_DOUBLE_MONTH))
			{
				CreatureID creatureID = gameHandler->randomizer->rollCreature();
				return { EWeekType::DOUBLE_GROWTH, creatureID, 0};
			}
			else if (!LIBRARY->creh->doubledCreatures.empty())
			{
				CreatureID creatureID = *RandomGeneratorUtil::nextItem(LIBRARY->creh->doubledCreatures, gameHandler->getRandomGenerator());
				return { EWeekType::DOUBLE_GROWTH, creatureID, 0};
			}
			else
			{
				gameHandler->complain("Cannot find creature that can be spawned!");
				return { EWeekType::NORMAL, CreatureID::NONE, 0};
			}
		}

		if (monthType < gameHandler->gameInfo().getSettings().getInteger(EGameSettings::CREATURES_MONTH_DOUBLE_GROWTH_PROBABILITY) +
						 gameHandler->gameInfo().getSettings().getInteger(EGameSettings::CREATURES_MONTH_PLAGUE_PROBABILITY)) //plague
			return { EWeekType::PLAGUE, CreatureID::NONE, 0};

		return { EWeekType::NORMAL, CreatureID::NONE, 0};
	}
	else //it's a week, but not full month
	{
		if (monthType < gameHandler->gameInfo().getSettings().getInteger(EGameSettings::CREATURES_WEEK_SPECIAL_PROBABILITY))
		{
			std::pair<int, CreatureID> newMonster(54, CreatureID());
			do
			{
				newMonster.second = gameHandler->randomizer->rollCreature();
			} while (newMonster.second.toEntity(LIBRARY)->getFactionID().toFaction()->town == nullptr); // find first non neutral creature

			return { EWeekType::BONUS_GROWTH, newMonster.second, gameHandler->gameInfo().getSettings().getInteger(EGameSettings::CREATURES_ADDITIONAL_WEEKLY_GROWTH_SPECIAL_WEEK)};
		}
		return { EWeekType::NORMAL, CreatureID::NONE, 0};
	}
}

std::vector<SetMana> NewTurnProcessor::updateHeroesManaPoints()
{
	std::vector<SetMana> result;

	bool manaRegenHalved = false;
	bool aiFullManaRegen = false;
	const auto * startInfo = gameHandler->gameState().getStartInfo();
	const auto & campState = startInfo ? startInfo->campState : nullptr;
	if(campState && campState->isRoguelikeCampaign())
	{
		auto scen = campState->currentScenario();
		if(scen)
		{
			const auto & stRules = campState->getStageRules(*scen);
			manaRegenHalved = std::find(stRules.begin(), stRules.end(),
				RoguelikeStageRuleType::MANA_REGEN_HALVED) != stRules.end();
			aiFullManaRegen = std::find(stRules.begin(), stRules.end(),
				RoguelikeStageRuleType::AI_FULL_MANA_REGEN) != stRules.end();
		}
	}

	for (const auto & elem : gameHandler->gameState().players)
	{
		for (const CGHeroInstance *h : elem.second.getHeroes())
		{
			int32_t newMana = h->getManaNewTurn();

			if(aiFullManaRegen && !elem.second.isHuman())
				newMana = std::max(newMana, h->manaLimit());

			if(manaRegenHalved && newMana > h->mana)
			{
				int32_t gain = newMana - h->mana;
				newMana = h->mana + gain / 2;
			}

			if (newMana != h->mana)
				result.emplace_back(h->id, newMana, ChangeValueMode::ABSOLUTE);
		}
	}
	return result;
}

std::vector<SetMovePoints> NewTurnProcessor::updateHeroesMovementPoints()
{
	std::vector<SetMovePoints> result;

	const auto * startInfo = gameHandler->gameState().getStartInfo();
	const bool isRoguelike = startInfo && startInfo->campState
		&& startInfo->campState->isRoguelikeCampaign();

	for (const auto & elem : gameHandler->gameState().players)
	{
		for (const CGHeroInstance *h : elem.second.getHeroes())
		{
			auto ti = h->getTurnInfo(1);
			// NOTE: this code executed when bonuses of previous day not yet updated (this happen in NewTurn::applyGs). See issue 2356
			int32_t newMovementPoints = h->movementPointsLimitCached(gameHandler->gameState().getMap().getTile(h->visitablePos()).isLand(), ti.get());

			if (isRoguelike && gameHandler->gameInfo().getDate(Date::DAY) > 0)
			{
				const int32_t unused = h->movementPointsRemaining();
				int32_t cap = 4000;
				if(startInfo->campState)
				{
					auto hasMovementCap = [](const std::vector<CampaignBonus> & bonuses)
					{
						for(const auto & b : bonuses)
							if(b.getType() == CampaignBonusType::MOVEMENT_CAP)
								return true;
						return false;
					};
					if(hasMovementCap(startInfo->campState->getPersistentBonuses())
						|| hasMovementCap(startInfo->campState->getBonuses(*startInfo->campState->currentScenario())))
						cap = 5000;
				}
				newMovementPoints = std::min(newMovementPoints + unused, cap);
			}

			if (isRoguelike && startInfo->campState)
			{
				auto scen = startInfo->campState->currentScenario();
				if(scen)
				{
					const auto & stRules = startInfo->campState->getStageRules(*scen);
					if(std::find(stRules.begin(), stRules.end(), RoguelikeStageRuleType::MOVEMENT_CAP_2500) != stRules.end())
						newMovementPoints = std::min(newMovementPoints, 2500);
				}
			}

			// Roguelike: AI heroes get +100 movement points per turn.
			if (isRoguelike && !elem.second.isHuman())
				newMovementPoints += 100;

			if (newMovementPoints != h->movementPointsRemaining())
				result.emplace_back(h->id, newMovementPoints);
		}
	}
	return result;
}

InfoWindow NewTurnProcessor::createInfoWindow(EWeekType weekType, CreatureID creatureWeek, bool newMonth, int additionalGrowth)
{
	InfoWindow iw;
	switch (weekType)
	{
		case EWeekType::DOUBLE_GROWTH:
			iw.text.appendLocalString(EMetaText::ARRAY_TXT, 131);
			iw.text.replaceNameSingular(creatureWeek);
			iw.text.replaceNameSingular(creatureWeek);
			break;
		case EWeekType::PLAGUE:
			iw.text.appendLocalString(EMetaText::ARRAY_TXT, 132);
			break;
		case EWeekType::BONUS_GROWTH:
			iw.text.appendLocalString(EMetaText::ARRAY_TXT, 134);
			iw.text.replaceNameSingular(creatureWeek);
			iw.text.replaceNameSingular(creatureWeek);
			break;
		case EWeekType::DEITYOFFIRE:
		{
			const CCreature *base = creatureWeek.toCreature();
			CreatureID upgradedCreature = creatureWeek;
			if(base && !base->upgrades.empty())
				upgradedCreature = *base->upgrades.rbegin();
			iw.text.appendLocalString(EMetaText::ARRAY_TXT, 135);
			iw.text.replaceNameSingular(creatureWeek);
			iw.text.replaceNameSingular(creatureWeek);
			iw.text.replacePositiveNumber(additionalGrowth);
			iw.text.replaceNameSingular(upgradedCreature);
			iw.text.replacePositiveNumber(additionalGrowth);
			break;
		}
		default:
			if (newMonth)
			{
				iw.text.appendLocalString(EMetaText::ARRAY_TXT, 130);
				iw.text.replaceLocalString(EMetaText::ARRAY_TXT, gameHandler->getRandomGenerator().nextInt(32, 41));
			}
			else
			{
				iw.text.appendLocalString(EMetaText::ARRAY_TXT, 133);
				iw.text.replaceLocalString(EMetaText::ARRAY_TXT, gameHandler->getRandomGenerator().nextInt(43, 57));
			}
	}
	return iw;
}

NewTurn NewTurnProcessor::generateNewTurnPack()
{
	NewTurn n;
	n.specialWeek = EWeekType::FIRST_WEEK;
	n.creatureid = CreatureID::NONE;
	n.day = gameHandler->gameState().day + 1;

	bool firstTurn = !gameHandler->gameInfo().getDate(Date::DAY);
	bool newWeek = gameHandler->gameInfo().getDate(Date::DAY_OF_WEEK) == 7; //day numbers are confusing, as day was not yet switched
	bool newMonth = gameHandler->gameInfo().getDate(Date::DAY_OF_MONTH) == 28;

	int additionalGrowth = 0;

	if (!firstTurn)
	{
		for (const auto & player : gameHandler->gameState().players)
			n.playerIncome[player.first] = generatePlayerIncome(player.first, newWeek);
	}

	if (newWeek && !firstTurn)
	{
		auto [specialWeek, creatureID, addGrowth] = pickWeekType(newMonth);
		n.specialWeek = specialWeek;
		n.creatureid = creatureID;
		additionalGrowth = addGrowth;
	}

	n.heroesMana = updateHeroesManaPoints();
	n.heroesMovement = updateHeroesMovementPoints();

	if (newWeek)
	{
		for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
		{
			const auto * t = gameHandler->gameState().getTown(townID);
			n.availableCreatures.push_back(generateTownGrowth(t, n.specialWeek, n.creatureid, firstTurn, additionalGrowth));
		}

		n.newRumor = pickNewRumor();

		//new week info popup
		if (n.specialWeek != EWeekType::FIRST_WEEK)
			n.newWeekNotification = createInfoWindow(n.specialWeek, n.creatureid, newMonth, additionalGrowth);
	}

	return n;
}

void NewTurnProcessor::onNewTurn()
{
	NewTurn n = generateNewTurnPack();

	bool firstTurn = !gameHandler->gameInfo().getDate(Date::DAY);
	bool newWeek = gameHandler->gameInfo().getDate(Date::DAY_OF_WEEK) == 7; //day numbers are confusing, as day was not yet switched
	bool newMonth = gameHandler->gameInfo().getDate(Date::DAY_OF_MONTH) == 28;

	gameHandler->sendAndApply(n);

	// Monday Gold Reserve: after income is applied, grant +X% of current gold.
	// Trigger count is capped by the player's current town count.
	if (firstTurn || newWeek)
	{
		const auto * si = gameHandler->gameState().getStartInfo();
		const auto & campState = si ? si->campState : nullptr;
		if (campState && campState->isRoguelikeCampaign())
		{
			int32_t totalPct = 0;
			for (const auto & b : campState->getPersistentBonuses())
				if (b.getType() == CampaignBonusType::MONDAY_GOLD_RESERVE)
					totalPct += b.getValue<CampaignBonusMondayGoldReserve>().percent;

			const auto scen = campState->currentScenario();
			if (scen)
				for (const auto & b : campState->getBonuses(*scen))
					if (b.getType() == CampaignBonusType::MONDAY_GOLD_RESERVE)
						totalPct += b.getValue<CampaignBonusMondayGoldReserve>().percent;

			if (totalPct > 0)
			{
				for (const auto & [color, playerState] : gameHandler->gameState().players)
				{
					if (!playerState.isHuman())
						continue;

					const int townCount = static_cast<int>(playerState.getTowns().size());
					int32_t & usedCount = gameHandler->gs->roguelikeMondayGoldUsedCount;

					if (usedCount < townCount)
					{
						const int64_t currentGold = playerState.resources[EGameResID::GOLD];
						const int64_t goldBonus = currentGold * totalPct / 100;
						if (goldBonus > 0)
						{
							gameHandler->giveResource(color, EGameResID::GOLD, static_cast<int>(goldBonus));
							logGlobal->info("MONDAY_GOLD_RESERVE: player %d, +%d gold (%d%% of %d), used %d/%d",
								color.getNum(), static_cast<int>(goldBonus), totalPct,
								static_cast<int>(currentGold), usedCount + 1, townCount);

							InfoWindow iw;
							iw.type = EInfoWindowMode::AUTO;
							iw.player = color;
							iw.text.appendRawString(
								"Monday Gold Reserve triggered!\n+"
								+ std::to_string(static_cast<int>(goldBonus)) + " gold ("
								+ std::to_string(totalPct) + "% of "
								+ std::to_string(static_cast<int>(currentGold)) + ")\n"
								"Uses: " + std::to_string(usedCount + 1) + "/" + std::to_string(townCount));
							iw.components.emplace_back(ComponentType::RESOURCE, GameResID(GameResID::GOLD), static_cast<int>(goldBonus));
							gameHandler->sendAndApply(iw);
						}
						++usedCount;
					}
				}
			}
		}
	}

	if (newWeek)
	{
		for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
		{
			const auto * t = gameHandler->gameState().getTown(townID);
			if (t->hasBuilt(BuildingSubID::PORTAL_OF_SUMMONING))
				gameHandler->setPortalDwelling(t, true, n.specialWeek == EWeekType::PLAGUE); //set creatures for Portal of Summoning
		}
	}

	if (newWeek && !firstTurn)
	{
		for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
		{
			const auto * t = gameHandler->gameState().getTown(townID);
			if (!t->getOwner().isValidPlayer())
				updateNeutralTownGarrison(t, 1 + gameHandler->gameInfo().getDate(Date::DAY) / 7);
		}
	}

	//spawn wandering monsters
	if (newMonth && (n.specialWeek == EWeekType::DOUBLE_GROWTH || n.specialWeek == EWeekType::DEITYOFFIRE))
	{
		gameHandler->spawnWanderingMonsters(n.creatureid);
	}

	logGlobal->trace("Info about turn %d has been sent!", n.day);
}
