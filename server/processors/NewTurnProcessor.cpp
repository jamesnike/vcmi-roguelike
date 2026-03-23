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
#include "../../lib/bonuses/BonusCustomTypes.h"
#include "../../lib/CRandomGenerator.h"
#include "../queries/QueriesProcessor.h"
#include "../queries/CQuery.h"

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

		int goldPct = 20, woodOrePct = 50; // default: 2% gold, 5% resource income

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

		// Built-in rule: AUTO_CAPTURE_ZONE_MINES — inherent resource_income bonus +30
		if(state.isHuman()
			&& campState->hasBuiltInRule(RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES))
		{
			woodOrePct += 300;
		}

		// Stage rule: GOLD_ZERO_CITYHALL_NO_CAPITOL — gold_income bonus +10% (perm only)
		if(state.isHuman()
			&& campState->hasPromotedStageRule(RoguelikeStageRuleType::GOLD_ZERO_CITYHALL_NO_CAPITOL))
		{
			goldPct += 100;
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

	// Stage rule: halve income using Bresenham-style distribution so fractional
	// amounts accumulate correctly (e.g. 1 wood/day → 1 wood every 2 days).
	if(campState && campState->isRoguelikeCampaign())
	{
		const auto scen2 = campState->currentScenario();
		if(scen2.has_value())
		{
			const auto & rules = campState->getStageRules(*scen2);
			bool reduceGold = std::find(rules.begin(), rules.end(), RoguelikeStageRuleType::GOLD_INCOME_HALVED) != rules.end();
			bool halveResources = std::find(rules.begin(), rules.end(), RoguelikeStageRuleType::RESOURCE_INCOME_HALVED) != rules.end();

			if(reduceGold)
			{
				const int64_t day  = gameHandler->gameState().getDate(Date::DAY);
				const int64_t prev = day - 1;
				const int64_t base = incomeHandicapped[EGameResID::GOLD];
				if(base > 0)
					incomeHandicapped[EGameResID::GOLD] = (day * base * 60) / 100 - (prev * base * 60) / 100;
			}

			if(halveResources)
			{
				const int64_t day  = gameHandler->gameState().getDate(Date::DAY);
				const int64_t prev = day - 1;
				for(auto resType : LIBRARY->resourceTypeHandler->getAllObjects())
				{
					if(resType == EGameResID::GOLD)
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

	// Stage rule positive effects: income bonuses
	if(campState && campState->isRoguelikeCampaign())
	{
		const auto scen2b = campState->currentScenario();
		if(scen2b.has_value())
		{
			// Rule 28: STARTING_RESOURCE_ZEROED → resource income +10% (perm only)
			if(state.isHuman() && campState->hasPromotedStageRule(RoguelikeStageRuleType::STARTING_RESOURCE_ZEROED))
			{
				for(auto resType : LIBRARY->resourceTypeHandler->getAllObjects())
					incomeHandicapped[resType] = incomeHandicapped[resType] * 110 / 100;
			}

			// Rule 29: GOLD_ZERO_CITYHALL_NO_CAPITOL → gold_income bonus +10% (perm only)
			// (handled above via goldPct)

			// Rule 42: AI_DOUBLE_ARMY → AI gold income -30% (perm only)
			if(!state.isHuman() && campState->hasPromotedStageRule(RoguelikeStageRuleType::AI_DOUBLE_ARMY))
			{
				incomeHandicapped[EGameResID::GOLD] = incomeHandicapped[EGameResID::GOLD] * 70 / 100;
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
						int growthPct = 60 + (townCount - 1) * 40; // 1 town = 60% (-40%), each extra town +40%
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

	const bool aiManaRegen30 = campState && campState->isRoguelikeCampaign()
		&& campState->hasPromotedStageRule(RoguelikeStageRuleType::SPELL_POWER_CAP_2);

	for (const auto & elem : gameHandler->gameState().players)
	{
		for (const CGHeroInstance *h : elem.second.getHeroes())
		{
			int32_t newMana = h->getManaNewTurn();

			if(aiFullManaRegen && !elem.second.isHuman())
				newMana = std::max(newMana, h->manaLimit());

			if(aiManaRegen30 && !elem.second.isHuman())
			{
				int32_t manaBonus = h->manaLimit() * 30 / 100;
				newMana = std::min(newMana + manaBonus, h->manaLimit());
			}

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
						newMovementPoints = std::min(newMovementPoints, 3000);
				}
			}

			// Roguelike: AI heroes get +100 movement points per turn.
			if (isRoguelike && !elem.second.isHuman())
				newMovementPoints += 100;

			// Rule 56: AI_FATIGUE_REDUCED → AI daily movement -100 (perm only)
			if(isRoguelike && !elem.second.isHuman()
			   && startInfo->campState->hasPromotedStageRule(RoguelikeStageRuleType::AI_FATIGUE_REDUCED))
			{
				newMovementPoints = std::max(0, newMovementPoints - 100);
			}

			// Rule 46: AI_INCOME_DOUBLED → AI movement capped at 1000 in week 1 (perm only)
			if(isRoguelike && !elem.second.isHuman()
			   && gameHandler->gameState().getDate(Date::DAY) <= 7
			   && startInfo->campState->hasPromotedStageRule(RoguelikeStageRuleType::AI_INCOME_DOUBLED))
			{
				newMovementPoints = std::min(newMovementPoints, 1000);
			}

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

	if (!firstTurn)
	{
		n.dailyEvent = pickDailyEvent(n.day, n.dailyEventParam);
		if (n.dailyEvent != EDailyEventType::NONE)
		{
		bool interactiveFW = isFirstWeekEvent(n.dailyEvent)
			&& n.dailyEvent != EDailyEventType::FW_GOLD_BONUS
			&& n.dailyEvent != EDailyEventType::FW_FREE_BUILDING
			&& n.dailyEvent != EDailyEventType::FW_FREE_TIER5_DWELLING
			&& n.dailyEvent != EDailyEventType::FW_HIGH_TIER_BOUNTY;

			if (!interactiveFW)
				n.dailyEventNotification = createDailyEventInfoWindow(n.dailyEvent, n.dailyEventParam);
		}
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

			logGlobal->info("MONDAY_GOLD_RESERVE check: day=%d totalPct=%d usedCount=%d",
				gameHandler->gameState().day, totalPct, gameHandler->gs->roguelikeMondayGoldUsedCount);

			if (totalPct > 0)
			{
				for (const auto & [color, playerState] : gameHandler->gameState().players)
				{
					if (!playerState.isHuman())
						continue;

					const int townCount = static_cast<int>(playerState.getTowns().size());
					int32_t & usedCount = gameHandler->gs->roguelikeMondayGoldUsedCount;

					logGlobal->info("MONDAY_GOLD_RESERVE: player %d, townCount=%d, usedCount=%d, gold=%d",
						color.getNum(), townCount, usedCount,
						static_cast<int>(playerState.resources[EGameResID::GOLD]));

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

	// Check first-week challenge payouts on the scheduled reward day
	checkFirstWeekChallengeRewards(n.day);

	// Daily event effects (after sendAndApply so they override everything)
	if (n.dailyEvent != EDailyEventType::NONE)
	{
		if (isFirstWeekEvent(n.dailyEvent))
		{
			applyFirstWeekEventNonInteractive(n.dailyEvent);

			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				if (playerState.isHuman())
					applyFirstWeekEventInteractive(n.dailyEvent, color);
			}
		}
		else
		{
			applyDailyEventBonuses(n.dailyEvent, n.dailyEventParam);
			applyDailyEventImmediate(n.dailyEvent, n.dailyEventParam, n);
		}
	}

	// Rule 59: AI_DAILY_EXPERIENCE → AI heroes gain 500 XP daily
	{
		const auto * si = gameHandler->gameState().getStartInfo();
		const auto & campState = si ? si->campState : nullptr;
		if(campState && campState->isRoguelikeCampaign())
		{
			auto scen = campState->currentScenario();
			if(scen)
			{
				const auto & stRules = campState->getStageRules(*scen);
				if(std::find(stRules.begin(), stRules.end(), RoguelikeStageRuleType::AI_DAILY_EXPERIENCE) != stRules.end())
				{
					for(const auto & [color, playerState] : gameHandler->gameState().players)
					{
						if(playerState.isHuman())
							continue;
						for(const auto * hero : playerState.getHeroes())
							gameHandler->giveExperience(hero, 500);
					}
				}
			}
		}
	}

	logGlobal->trace("Info about turn %d has been sent!", n.day);
}

EDailyEventType NewTurnProcessor::pickDailyEvent(int32_t day, int32_t & outParam)
{
	outParam = 0;

	const auto * si = gameHandler->gameState().getStartInfo();
	const auto & campState = si ? si->campState : nullptr;
	if (!campState || !campState->isRoguelikeCampaign())
	{
		logGlobal->info("pickDailyEvent: skipped (not roguelike campaign). campState=%p", campState.get());
		return EDailyEventType::NONE;
	}

	const auto scen = campState->currentScenario();
	if (!scen)
	{
		logGlobal->info("pickDailyEvent: skipped (no current scenario)");
		return EDailyEventType::NONE;
	}

	int32_t stageSeed = campState->getOrCreateStageSeed(*scen);
	CRandomGenerator rng(stageSeed ^ (day * 0x9E3779B9));

	int probability = gameHandler->gameInfo().getSettings().getInteger(EGameSettings::DAILY_EVENTS_PROBABILITY);
	int roll = rng.nextInt(1, 100);
	logGlobal->info("pickDailyEvent: day=%d, stageSeed=%d, probability=%d, roll=%d", day, stageSeed, probability, roll);

	bool isEarlyGame = (day <= 5);
	if (isEarlyGame)
	{
		if (gameHandler->gs->firstWeekEventCount >= 2)
			return EDailyEventType::NONE;

		bool mustFire = (day == 5 && gameHandler->gs->firstWeekEventCount == 0);
		if (roll > probability && !mustFire)
			return EDailyEventType::NONE;

		constexpr int fwFirst = static_cast<int>(EDailyEventType::FW_AI_CEASEFIRE);
		constexpr int fwLast  = static_cast<int>(EDailyEventType::FW_LEAN_TO_VISIT);
		constexpr int fwCount = fwLast - fwFirst + 1;
		int pick = rng.nextInt(0, fwCount - 1);
		auto event = static_cast<EDailyEventType>(fwFirst + pick);

		gameHandler->gs->firstWeekEventCount++;
		logGlobal->info("pickDailyEvent: FIRST-WEEK EVENT PICKED! type=%d (count=%d/2)", static_cast<int>(event), gameHandler->gs->firstWeekEventCount);
		return event;
	}

	if (roll > probability)
		return EDailyEventType::NONE;

	constexpr int normalFirst = 1;
	constexpr int normalLast  = static_cast<int>(EDailyEventType::CREATURE_HP_BOOST);
	int pick = rng.nextInt(normalFirst, normalLast);
	auto event = static_cast<EDailyEventType>(pick);

	if (event == EDailyEventType::FREE_TIER_RECRUITMENT)
		outParam = rng.nextInt(1, 7);

	logGlobal->info("pickDailyEvent: EVENT PICKED! type=%d, param=%d", static_cast<int>(event), outParam);
	return event;
}

void NewTurnProcessor::applyDailyEventBonuses(EDailyEventType event, int32_t param)
{
	switch (event)
	{
		case EDailyEventType::TERRAIN_PENALTY_DOUBLED:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					GiveBonus gb(GiveBonus::ETarget::OBJECT);
					gb.id = h->id;
					gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::ROUGH_TERRAIN_DISCOUNT, BonusSource::OTHER, -25, BonusSourceID());
					gameHandler->sendAndApply(gb);
				}
			}
			break;
		}
		case EDailyEventType::GRAVITY_COLLAPSE:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					GiveBonus gb(GiveBonus::ETarget::OBJECT);
					gb.id = h->id;
					gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::FLYING, BonusSource::OTHER, 0, BonusSourceID());
					gameHandler->sendAndApply(gb);
				}
			}
			break;
		}
		case EDailyEventType::ATK_DEF_RANDOMIZED:
		{
			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;

			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					CRandomGenerator heroRng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ h->id.getNum());
					int newAtk = heroRng.nextInt(1, 10);
					int newDef = heroRng.nextInt(1, 10);
					int atkDelta = newAtk - h->getPrimSkillLevel(PrimarySkill::ATTACK);
					int defDelta = newDef - h->getPrimSkillLevel(PrimarySkill::DEFENSE);

					if (atkDelta != 0)
					{
						GiveBonus gb(GiveBonus::ETarget::OBJECT);
						gb.id = h->id;
						gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::PRIMARY_SKILL, BonusSource::OTHER, atkDelta, BonusSourceID());
						gb.bonus.subtype = BonusSubtypeID(PrimarySkill::ATTACK);
						gameHandler->sendAndApply(gb);
					}
					if (defDelta != 0)
					{
						GiveBonus gb(GiveBonus::ETarget::OBJECT);
						gb.id = h->id;
						gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::PRIMARY_SKILL, BonusSource::OTHER, defDelta, BonusSourceID());
						gb.bonus.subtype = BonusSubtypeID(PrimarySkill::DEFENSE);
						gameHandler->sendAndApply(gb);
					}
				}
			}
			break;
		}
		case EDailyEventType::SPEED_RANDOMIZED:
			// Speed randomization effect -- the gs.currentDailyEvent flag is already set.
			// Battle speed is effectively randomized per the day via flag check.
			break;
		case EDailyEventType::BLOOD_MOON:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
				GiveBonus gb(GiveBonus::ETarget::OBJECT);
				gb.id = h->id;
				gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::CREATURE_DAMAGE, BonusSource::OTHER, 100, BonusSourceID());
				gb.bonus.subtype = BonusSubtypeID(BonusCustomSubtype::creatureDamageBoth);
				gb.bonus.valType = BonusValueType::PERCENT_TO_ALL;
				gameHandler->sendAndApply(gb);
				}
			}
			break;
		}
		case EDailyEventType::SILENCE:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					GiveBonus gb(GiveBonus::ETarget::OBJECT);
					gb.id = h->id;
					gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::BLOCK_ALL_MAGIC, BonusSource::OTHER, 0, BonusSourceID());
					gameHandler->sendAndApply(gb);
				}
			}
			break;
		}
		case EDailyEventType::MIRROR_OF_FATE:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					int atk = h->getPrimSkillLevel(PrimarySkill::ATTACK);
					int def = h->getPrimSkillLevel(PrimarySkill::DEFENSE);
					int sp = h->getPrimSkillLevel(PrimarySkill::SPELL_POWER);
					int kn = h->getPrimSkillLevel(PrimarySkill::KNOWLEDGE);

					int atkDelta = def - atk;
					int defDelta = atk - def;
					int spDelta = kn - sp;
					int knDelta = sp - kn;

					auto sendBonus = [&](PrimarySkill skill, int delta) {
						if (delta == 0) return;
						GiveBonus gb(GiveBonus::ETarget::OBJECT);
						gb.id = h->id;
						gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::PRIMARY_SKILL, BonusSource::OTHER, delta, BonusSourceID());
						gb.bonus.subtype = BonusSubtypeID(skill);
						gameHandler->sendAndApply(gb);
					};
					sendBonus(PrimarySkill::ATTACK, atkDelta);
					sendBonus(PrimarySkill::DEFENSE, defDelta);
					sendBonus(PrimarySkill::SPELL_POWER, spDelta);
					sendBonus(PrimarySkill::KNOWLEDGE, knDelta);
				}
			}
			break;
		}
		case EDailyEventType::SPELL_TARGET_CHAOS:
			// Spell target chaos is handled via gs.currentDailyEvent flag check.
			// The flag is already set by visitNewTurn. Battle spell resolution checks this flag.
			break;
		case EDailyEventType::CREATURE_HP_BOOST:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * h : playerState.getHeroes())
				{
					GiveBonus gb(GiveBonus::ETarget::OBJECT);
					gb.id = h->id;
					gb.bonus = Bonus(BonusDuration::ONE_DAY, BonusType::STACK_HEALTH, BonusSource::OTHER, 50, BonusSourceID());
					gb.bonus.valType = BonusValueType::PERCENT_TO_ALL;
					gameHandler->sendAndApply(gb);
				}
			}
			break;
		}
		default:
			return;
	}
}

void NewTurnProcessor::applyDailyEventImmediate(EDailyEventType event, int32_t param, const NewTurn & n)
{
	switch (event)
	{
		case EDailyEventType::HEROES_LOSE_MOVEMENT:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
				for (const auto * h : playerState.getHeroes())
					gameHandler->setMovePoints(h->id, 0);
			break;
		}
		case EDailyEventType::MARATHON_DAY:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
				for (const auto * h : playerState.getHeroes())
					gameHandler->setMovePoints(h->id, 4000);
			break;
		}
		case EDailyEventType::MOVEMENT_LOTTERY:
		{
			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
			CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0x4C4F5454);

			std::vector<const CGHeroInstance *> allHeroes;
			for (const auto & [color, playerState] : gameHandler->gameState().players)
				for (const auto * h : playerState.getHeroes())
					allHeroes.push_back(h);

			for (size_t i = allHeroes.size(); i > 1; --i)
				std::swap(allHeroes[i - 1], allHeroes[rng.nextInt(0, static_cast<int>(i) - 1)]);

			size_t half = allHeroes.size() / 2;
			for (size_t i = 0; i < allHeroes.size(); ++i)
			{
				if (i < half)
					gameHandler->setMovePoints(allHeroes[i]->id, 0);
				else
					gameHandler->setMovePoints(allHeroes[i]->id, allHeroes[i]->movementPointsRemaining() * 2);
			}
			break;
		}
		case EDailyEventType::MANA_STORM:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
				for (const auto * h : playerState.getHeroes())
					gameHandler->setManaPoints(h->id, 0);
			break;
		}
		case EDailyEventType::GOLD_SET_10000:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				SetResources sr;
				sr.player = color;
				sr.mode = ChangeValueMode::ABSOLUTE;
				sr.res = playerState.resources;
				sr.res[EGameResID::GOLD] = 10000;
				gameHandler->sendAndApply(sr);
			}
			break;
		}
		case EDailyEventType::TAX_DAY:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				SetResources sr;
				sr.player = color;
				sr.mode = ChangeValueMode::ABSOLUTE;
				sr.res = playerState.resources;
				sr.res[EGameResID::GOLD] = playerState.resources[EGameResID::GOLD] / 2;
				gameHandler->sendAndApply(sr);
			}
			break;
		}
		case EDailyEventType::ALL_RESOURCES_PLUS_4:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				ResourceSet bonus;
				for (GameResID resID : LIBRARY->resourceTypeHandler->getAllObjects())
					bonus[resID] = 4;
				gameHandler->giveResources(color, bonus);
			}
			break;
		}
		case EDailyEventType::WEALTH_REDISTRIBUTION:
		{
			int64_t totalGold = 0;
			int playerCount = 0;
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				totalGold += playerState.resources[EGameResID::GOLD];
				++playerCount;
			}
			if (playerCount > 0)
			{
				int64_t share = totalGold / playerCount;
				for (const auto & [color, playerState] : gameHandler->gameState().players)
				{
					SetResources sr;
					sr.player = color;
					sr.mode = ChangeValueMode::ABSOLUTE;
					sr.res = playerState.resources;
					sr.res[EGameResID::GOLD] = static_cast<int>(share);
					gameHandler->sendAndApply(sr);
				}
			}
			break;
		}
		case EDailyEventType::TREASURE_RAIN:
		{
			for (const auto & [color, income] : n.playerIncome)
				gameHandler->giveResources(color, income);
			break;
		}
		case EDailyEventType::GOLD_PLUS_50_PERCENT:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				int bonus = static_cast<int>(playerState.resources[EGameResID::GOLD]) / 2;
				if (bonus > 0)
					gameHandler->giveResource(color, EGameResID::GOLD, bonus);
			}
			break;
		}
		case EDailyEventType::PLAGUE_DAY:
		{
			for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
			{
				const auto * t = gameHandler->gameState().getTown(townID);
				SetAvailableCreatures sac;
				sac.tid = t->id;
				sac.creatures = t->creatures;
				for (auto & slot : sac.creatures)
				{
					if (!slot.second.empty())
						slot.first = slot.first / 2;
				}
				gameHandler->sendAndApply(sac);
			}
			break;
		}
		case EDailyEventType::CREATURE_POOL_SURGE:
		{
			for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
			{
				const auto * t = gameHandler->gameState().getTown(townID);
				SetAvailableCreatures sac;
				sac.tid = t->id;
				sac.creatures = t->creatures;
				for (auto & slot : sac.creatures)
				{
					if (!slot.second.empty())
						slot.first = slot.first * 3 / 2;
				}
				gameHandler->sendAndApply(sac);
			}
			break;
		}
		case EDailyEventType::ANGELIC_INVASION:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				CreatureID creatureToAdd = playerState.isHuman() ? CreatureID(12) : CreatureID(68);
				for (const auto * h : playerState.getHeroes())
				{
					auto freeSlot = h->getFreeSlot();
					if (freeSlot.validSlot())
						gameHandler->insertNewStack(StackLocation(h->id, freeSlot), creatureToAdd.toCreature(), 2);
				}
			}
			break;
		}
		case EDailyEventType::MINES_RESET:
		{
			for (const auto & obj : gameHandler->gameState().getMap().getObjects())
			{
				if (!obj || !obj->asOwnable())
					continue;
				if (obj->ID == Obj::MINE || obj->ID == Obj::ABANDONED_MINE)
				{
					if (obj->getOwner().isValidPlayer())
						gameHandler->setOwner(obj, PlayerColor::NEUTRAL);
				}
			}
			break;
		}
		case EDailyEventType::HERO_TELEPORT:
		{
			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
			CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0x54454C45);

			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				auto heroes = playerState.getHeroes();
				if (heroes.empty()) continue;
				int idx = rng.nextInt(0, static_cast<int>(heroes.size()) - 1);
				const auto * hero = heroes[idx];

				int mapW = gameHandler->gameState().getMap().width;
				int mapH = gameHandler->gameState().getMap().height;
				for (int attempt = 0; attempt < 100; ++attempt)
				{
					int3 pos(rng.nextInt(0, mapW - 1), rng.nextInt(0, mapH - 1), 0);
					if (gameHandler->gameState().isInTheMap(pos))
					{
						const auto * tile = gameHandler->gameState().getTile(pos);
						if (tile && !tile->blocked() && !tile->isWater())
						{
							gameHandler->moveHero(hero->id, hero->convertFromVisitablePos(pos), EMovementMode::DIMENSION_DOOR);
							break;
						}
					}
				}
			}
			break;
		}
		case EDailyEventType::CHESTS_TO_ARTIFACTS:
		{
			auto allObjects = gameHandler->gameState().getMap().getObjects();
			std::vector<int3> chestPositions;
			for (const auto * obj : allObjects)
			{
				if (!obj) continue;
				if (obj->ID == Obj::TREASURE_CHEST)
					chestPositions.push_back(obj->visitablePos());
			}

			for (const auto * obj : allObjects)
			{
				if (!obj) continue;
				if (obj->ID == Obj::TREASURE_CHEST)
					gameHandler->removeObject(obj, PlayerColor::NEUTRAL);
			}

			int converted = 0;
			for (const auto & pos : chestPositions)
			{
				ArtifactID artID = gameHandler->randomizer->rollArtifact();
				auto artObj = gameHandler->createNewObject(pos, Obj::ARTIFACT, artID);
				gameHandler->newObject(artObj, PlayerColor::NEUTRAL);
				++converted;
				logGlobal->info("CHESTS_TO_ARTIFACTS: placed artifact %d at %s", artID.getNum(), pos.toString());
			}
			logGlobal->info("CHESTS_TO_ARTIFACTS: converted %d treasure chests into random artifacts", converted);
			break;
		}
		case EDailyEventType::TIER4_MONSTER_SURGE:
		{
			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
			CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0x4D4F4E53);

			std::vector<CreatureID> t4Creatures;
			for (const auto & creature : LIBRARY->creh->objects)
			{
				if (!creature || creature->special)
					continue;
				if (creature->getLevel() == 4)
					t4Creatures.push_back(creature->getId());
			}

			if (t4Creatures.empty())
				break;

			int mapW = gameHandler->gameState().getMap().width;
			int mapH = gameHandler->gameState().getMap().height;
			int spawned = 0;
			constexpr int spawnAttempts = 30;

			for (int attempt = 0; attempt < spawnAttempts; ++attempt)
			{
				int3 pos(rng.nextInt(1, mapW - 2), rng.nextInt(1, mapH - 2), 0);
				if (!gameHandler->gameState().isInTheMap(pos))
					continue;
				const auto * tile = gameHandler->gameState().getTile(pos);
				if (!tile || tile->blocked() || tile->isWater() || tile->visitable())
					continue;

				auto cre = t4Creatures[rng.nextInt(0, static_cast<int>(t4Creatures.size()) - 1)];
				int count = rng.nextInt(5, 15);

				gameHandler->createWanderingMonster(pos, cre, count);
				++spawned;
			}
			logGlobal->info("TIER4_MONSTER_SURGE: spawned %d T4 monster groups on the map", spawned);
			break;
		}
		case EDailyEventType::EARTHQUAKE:
		{
			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
			CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0x45515541);

			int mapW = gameHandler->gameState().getMap().width;
			int mapH = gameHandler->gameState().getMap().height;
			int centerX = rng.nextInt(mapW / 4, mapW * 3 / 4);
			int centerY = rng.nextInt(mapH / 4, mapH * 3 / 4);
			int radius = rng.nextInt(8, 15);
			logGlobal->info("EARTHQUAKE: center=(%d,%d), radius=%d", centerX, centerY, radius);

			int monstersRemoved = 0;
			int minesReset = 0;
			auto allObjects = gameHandler->gameState().getMap().getObjects();
			for (const auto * obj : allObjects)
			{
				if (!obj) continue;
				int dx = obj->visitablePos().x - centerX;
				int dy = obj->visitablePos().y - centerY;
				if (dx * dx + dy * dy > radius * radius)
					continue;

				if (obj->ID == Obj::MONSTER && obj->getOwner() == PlayerColor::NEUTRAL)
				{
					gameHandler->removeObject(obj, PlayerColor::NEUTRAL);
					++monstersRemoved;
				}
				else if ((obj->ID == Obj::MINE || obj->ID == Obj::ABANDONED_MINE) && obj->getOwner().isValidPlayer())
				{
					gameHandler->setOwner(obj, PlayerColor::NEUTRAL);
					++minesReset;
				}
			}

			for (const auto & townID : gameHandler->gameState().getMap().getAllTowns())
			{
				const auto * t = gameHandler->gameState().getTown(townID);
				if (!t) continue;
				int dx = t->visitablePos().x - centerX;
				int dy = t->visitablePos().y - centerY;
				if (dx * dx + dy * dy > radius * radius)
					continue;

				auto buildings = t->getBuildings();
				int destroyed = 0;
				for (const auto & bldg : buildings)
				{
					if (destroyed >= 2)
						break;
					if (bldg == BuildingID::VILLAGE_HALL || bldg == BuildingID::FORT)
						continue;
					if (rng.nextInt(1, 100) <= 40)
					{
						gameHandler->razeStructure(t->id, bldg);
						logGlobal->info("EARTHQUAKE: destroyed building %d in town %s", bldg.getNum(), t->getNameTranslated());
						++destroyed;
					}
				}
			}
			logGlobal->info("EARTHQUAKE: removed %d monsters, reset %d mines", monstersRemoved, minesReset);
			break;
		}
		default:
			return;
	}
}

InfoWindow NewTurnProcessor::createDailyEventInfoWindow(EDailyEventType event, int32_t param)
{
	InfoWindow iw;
	iw.type = EInfoWindowMode::MODAL;

	switch (event)
	{
		case EDailyEventType::HEROES_LOSE_MOVEMENT:
			iw.text.appendRawString("Daily Event: Paralysis Fog\n\nA mysterious fog has paralyzed all heroes. Every hero's movement points have been set to 0. No hero can move today.");
			break;
		case EDailyEventType::MARATHON_DAY:
			iw.text.appendRawString("Daily Event: Asha's Tailwind\n\nThe winds of Asha blow at everyone's back. All heroes now have 4,000 movement points, regardless of their normal limit.");
			break;
		case EDailyEventType::TERRAIN_PENALTY_DOUBLED:
			iw.text.appendRawString("Daily Event: Crumbling Roads\n\nRoads have deteriorated across the land. All terrain movement penalties are doubled today -- rough terrain costs twice as many movement points.");
			break;
		case EDailyEventType::MANA_STORM:
			iw.text.appendRawString("Daily Event: Mana Storm\n\nA violent mana storm has swept the world, draining all magical energy! Every hero's mana has been set to 0.");
			break;
		case EDailyEventType::ATK_DEF_RANDOMIZED:
			iw.text.appendRawString("Daily Event: Chaos Scramble\n\nChaos magic has scrambled every warrior's strength! Each hero's Attack and Defense have been set to random values between 1 and 10. These values last until end of day.");
			break;
		case EDailyEventType::MIRROR_OF_FATE:
			iw.text.appendRawString("Daily Event: Mirror of Fate\n\nThe Mirror of Fate has shattered! For every hero:\n- Attack and Defense are swapped\n- Spell Power and Knowledge are swapped\n\nThese changes last until end of day.");
			break;
		case EDailyEventType::MOVEMENT_LOTTERY:
			iw.text.appendRawString("Daily Event: Wheel of Fortune\n\nThe Wheel of Fortune has spun! Half of the heroes have been immobilized, while the other half surge with double energy! Effects last until end of day.");
			break;
		case EDailyEventType::SPEED_RANDOMIZED:
			iw.text.appendRawString("Daily Event: Temporal Distortion\n\nA temporal anomaly has scrambled all creatures' combat speeds! Every creature stack now moves at a random speed between 2 and 15. Lasts until end of day.");
			break;
		case EDailyEventType::BLOOD_MOON:
			iw.text.appendRawString("Daily Event: Blood Moon\n\nA blood moon has risen. ALL physical damage dealt in combat is doubled today -- this affects both sides in every battle.");
			break;
		case EDailyEventType::GRAVITY_COLLAPSE:
			iw.text.appendRawString("Daily Event: Gravity Collapse\n\nGravity has weakened across the world. All creatures gain the ability to fly in combat today -- no unit is blocked by obstacles or walls.");
			break;
		case EDailyEventType::SILENCE:
			iw.text.appendRawString("Daily Event: Arcane Silence\n\nAn arcane silence blankets the world. No hero may cast any spell in combat today. Creature abilities are unaffected.");
			break;
		case EDailyEventType::SPELL_TARGET_CHAOS:
			iw.text.appendRawString("Daily Event: Wild Magic Surge\n\nWild magic is distorting spellcasting! Every spell cast in combat has a 50% chance to hit the wrong side. This lasts until end of day.");
			break;
		case EDailyEventType::GOLD_SET_10000:
			iw.text.appendRawString("Daily Event: Royal Decree\n\nThe Council has decreed a treasury reset. Every player's gold has been set to exactly 10,000 -- no more, no less.");
			break;
		case EDailyEventType::TAX_DAY:
			iw.text.appendRawString("Daily Event: Tax Collection\n\nThe Tax Collector has arrived. Every player has lost 50% of their gold.");
			break;
		case EDailyEventType::ALL_RESOURCES_PLUS_4:
			iw.text.appendRawString("Daily Event: Trade Caravan\n\nA generous trade caravan has arrived! Every player receives +4 of every resource type.");
			break;
		case EDailyEventType::WEALTH_REDISTRIBUTION:
			iw.text.appendRawString("Daily Event: Wealth Redistribution\n\nThe Council of Kings has pooled all gold and divided it equally among all players!");
			break;
		case EDailyEventType::TREASURE_RAIN:
			iw.text.appendRawString("Daily Event: Bountiful Earth\n\nThe earth reveals hidden riches! All resource income has been doubled today.");
			break;
		case EDailyEventType::GOLD_PLUS_50_PERCENT:
			iw.text.appendRawString("Daily Event: Golden Harvest\n\nA prosperous wind blows across the land! Every player's gold reserves have grown by 50%.");
			break;
		case EDailyEventType::PLAGUE_DAY:
			iw.text.appendRawString("Daily Event: Plague\n\nPlague sweeps the land! The available creature pool in every town has been halved.");
			break;
		case EDailyEventType::FREE_TIER_RECRUITMENT:
			iw.text.appendRawString("Daily Event: Guild Discount\n\nThe guilds offer a special deal! All Tier " + std::to_string(param) + " creatures can be recruited for FREE today. Other tiers are unaffected.");
			break;
		case EDailyEventType::RECRUITMENT_BAN:
			iw.text.appendRawString("Daily Event: Sacred Truce\n\nA sacred truce has been declared. No creatures may be recruited from any town today. Recruitment will resume tomorrow.");
			break;
		case EDailyEventType::FREE_BUILDING:
			iw.text.appendRawString("Daily Event: Master Builders\n\nMaster builders volunteer their services! The FIRST building you construct today is free. Additional buildings cost normal price.");
			break;
		case EDailyEventType::WALLS_NO_DAMAGE:
			iw.text.appendRawString("Daily Event: Siege Strike\n\nAll siege engineers have gone on strike! Arrow towers and keeps deal 0 damage in all siege battles today.");
			break;
		case EDailyEventType::CREATURE_POOL_SURGE:
			iw.text.appendRawString("Daily Event: Creature Surge\n\nA wave of new recruits arrives! All unrecruited creature pools in every town have grown by 50%.");
			break;
		case EDailyEventType::ANGELIC_INVASION:
			iw.text.appendRawString("Daily Event: Celestial & Necrotic Summons\n\nThe heavens and the abyss answer the call!\n- Every human player's hero gains 2 Angels (if a free army slot is available)\n- Every AI hero gains 2 Bone Dragons (if a free army slot is available)");
			break;
		case EDailyEventType::DIPLOMACY_DAY:
			iw.text.appendRawString("Daily Event: Day of Peace\n\nA spirit of absolute peace descends upon the land. ALL neutral creature groups will join any hero who approaches them -- for free, no combat required.");
			break;
		case EDailyEventType::HERO_TELEPORT:
			iw.text.appendRawString("Daily Event: Dimensional Rift\n\nA dimensional rift has torn through reality! One random hero from each player has been teleported to a random location on the map.");
			break;
		case EDailyEventType::CHESTS_TO_ARTIFACTS:
			iw.text.appendRawString("Daily Event: Treasure Transmutation\n\nAncient magic has transformed all treasure chests on the map into random artifacts!");
			break;
		case EDailyEventType::TIER4_MONSTER_SURGE:
			iw.text.appendRawString("Daily Event: Monster Surge\n\nThe earth splits open and hordes of Tier 4 monsters emerge at random locations across the map! Beware when exploring!");
			break;
		case EDailyEventType::EARTHQUAKE:
			iw.text.appendRawString("Daily Event: Earthquake!\n\nA massive earthquake has struck a region of the map! Neutral monster groups have been destroyed, resource mines have lost their owners, and town buildings have been damaged.");
			break;
		case EDailyEventType::PORTALS_CLOSED:
			iw.text.appendRawString("Daily Event: Portal Shutdown\n\nAll magical transportation has failed! Monolith teleporters, Subterranean Gates, and Whirlpools are non-functional today. They will resume working tomorrow.");
			break;
		case EDailyEventType::MINES_RESET:
			iw.text.appendRawString("Daily Event: Mine Rebellion\n\nWorkers across the land have abandoned their posts! All resource mines have lost their owners and are now neutral. Every player must reclaim their mines.");
			break;
		case EDailyEventType::ROADBLOCKS:
			iw.text.appendRawString("Daily Event: Roadblocks\n\nMagical barriers have appeared across the land! Many paths are blocked by impassable obstacles today. Heroes will have to find alternative routes. The barriers will vanish tomorrow.");
			break;
		case EDailyEventType::CREATURE_HP_BOOST:
			iw.text.appendRawString("Daily Event: Vitality Surge\n\nA wave of life energy sweeps across the world! ALL creatures gain +50% hit points in combat today -- this affects both sides in every battle.");
			break;
		case EDailyEventType::FW_AI_CEASEFIRE:
			iw.text.appendRawString("First Week Event: Peace Offering\n\nA mysterious envoy offers to negotiate a ceasefire with the AI warlords. Pay 3,000 gold and all AI players will be forbidden from attacking your heroes and towns for 8 days.");
			break;
		case EDailyEventType::FW_WANDERING_MERCHANT:
			iw.text.appendRawString("First Week Event: Wandering Merchant\n\nA traveling merchant has arrived at your camp! Pay 2,000 gold and he will supply you with 2 units of every resource.");
			break;
		case EDailyEventType::FW_NO_COMBAT_CHALLENGE:
			iw.text.appendRawString("First Week Event: Pacifist's Wager\n\nAn ancient spirit proposes a challenge: if you initiate NO combat (including against neutral monsters) for the next 4 days, you will receive 5,000 gold. But if you fail, you lose 2,000 gold!");
			break;
		case EDailyEventType::FW_NO_MINES_CHALLENGE:
			iw.text.appendRawString("First Week Event: Prospector's Gamble\n\nA dwarven prospector offers a deal: if you capture NO mines for the next 4 days, he will deliver 5 of every resource. Do you accept?");
			break;
		case EDailyEventType::FW_GOLD_BONUS:
			iw.text.appendRawString("First Week Event: Royal Subsidy\n\nThe royal treasury has issued emergency funds to all factions! Every player receives 2,000 gold.");
			break;
		case EDailyEventType::FW_FREE_BUILDING:
			iw.text.appendRawString("First Week Event: Master Builders\n\nA guild of master builders offers their services! Each player's first town receives one random unbuilt building for free.");
			break;
		case EDailyEventType::FW_PORTAL_PEACE:
			iw.text.appendRawString("First Week Event: Portal Warding\n\nAn archmage offers to seal the portals against AI intrusion. Pay 5,000 gold and no AI player will be able to use monoliths or subterranean gates for 1 week.");
			break;
		case EDailyEventType::FW_MINE_PROTECTION:
			iw.text.appendRawString("First Week Event: Mine Protection Pact\n\nThe miners' union offers protection. Surrender all your Wood and Ore, and no AI player will be able to capture your mines for 1 week.");
			break;
		case EDailyEventType::FW_CHARITY_GIFT:
			iw.text.appendRawString("First Week Event: Benefactor's Gift\n\nA mysterious benefactor appears and offers aid to those in need. Pay 1,000 gold and receive +2 of every resource you have none of, and +2 to every primary skill your hero lacks.");
			break;
		case EDailyEventType::FW_FREE_TIER5_DWELLING:
			iw.text.appendRawString("First Week Event: Master Architects\n\nA guild of master architects has arrived! Every town now has a Tier 5 creature dwelling built for free.");
			break;
		case EDailyEventType::FW_HIGH_TIER_BOUNTY:
			iw.text.appendRawString("First Week Event: Elite Tribute\n\nThe realm pays tribute to elite warriors! For each Tier 5-7 creature in your hero's army, you receive 1 unit of a random resource (Wood, Ore, or Rare).");
			break;
		case EDailyEventType::FW_LEAN_TO_VISIT:
			iw.text.appendRawString("First Week Event: Roadside Shelter\n\nYour heroes stumble upon a lean-to shelter. While resting inside, they lose all movement for today, but discover a cache of resources left by a previous traveler.");
			break;
		default:
			iw.text.appendRawString("A Daily Event has occurred!");
			break;
	}

	return iw;
}

bool NewTurnProcessor::isFirstWeekEvent(EDailyEventType event) const
{
	int e = static_cast<int>(event);
	return e >= static_cast<int>(EDailyEventType::FW_AI_CEASEFIRE)
		&& e <= static_cast<int>(EDailyEventType::FW_LEAN_TO_VISIT);
}

void NewTurnProcessor::applyFirstWeekEventNonInteractive(EDailyEventType event)
{
	switch (event)
	{
		case EDailyEventType::FW_GOLD_BONUS:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				gameHandler->giveResource(color, EGameResID::GOLD, 2000);
			}
			logGlobal->info("FW_GOLD_BONUS: all players received 2000 gold");
			break;
		}
		case EDailyEventType::FW_FREE_BUILDING:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				auto towns = playerState.getTowns();
				if (towns.empty()) continue;
				const auto * town = towns.front();

				std::vector<BuildingID> buildable;
				for (const auto & [bid, building] : town->getTown()->buildings)
				{
					if (town->hasBuilt(bid)) continue;
					auto state = gameHandler->gameState().canBuildStructure(town, bid);
					if (state == EBuildingState::ALLOWED || state == EBuildingState::NO_RESOURCES || state == EBuildingState::CANT_BUILD_TODAY)
						buildable.push_back(bid);
				}
				if (buildable.empty()) continue;

				const auto * si = gameHandler->gameState().getStartInfo();
				const auto & campState = si ? si->campState : nullptr;
				const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
				int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
				CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ color.getNum());

				int idx = rng.nextInt(0, static_cast<int>(buildable.size()) - 1);
				BuildingID chosen = buildable[idx];
				gameHandler->buildStructure(town->id, chosen, true);
				logGlobal->info("FW_FREE_BUILDING: player %d got free building %d in town %s",
					color.getNum(), chosen.getNum(), town->getNameTranslated());
			}
			break;
		}
		case EDailyEventType::FW_FREE_TIER5_DWELLING:
		{
			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				for (const auto * town : playerState.getTowns())
				{
					if (town->hasBuilt(BuildingID::DWELL_LVL_5))
						continue;
					gameHandler->buildStructure(town->id, BuildingID::DWELL_LVL_5, true);
					logGlobal->info("FW_FREE_TIER5_DWELLING: player %d got free Tier 5 dwelling in town %s",
						color.getNum(), town->getNameTranslated());
				}
			}
			break;
		}
		case EDailyEventType::FW_HIGH_TIER_BOUNTY:
		{
			static const std::array<EGameResID, 6> RESOURCE_POOL = {
				EGameResID::WOOD, EGameResID::ORE,
				EGameResID::MERCURY, EGameResID::SULFUR,
				EGameResID::CRYSTAL, EGameResID::GEMS
			};

			const auto * si = gameHandler->gameState().getStartInfo();
			const auto & campState = si ? si->campState : nullptr;
			const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
			int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
			CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0xB0017700);

			for (const auto & [color, playerState] : gameHandler->gameState().players)
			{
				ResourceSet bonus;
				for (const auto * hero : playerState.getHeroes())
				{
					for (const auto & [slot, stack] : hero->Slots())
					{
						int tier = stack->getLevel();
						if (tier < 5 || tier > 7)
							continue;
						int count = stack->getCount();
						for (int i = 0; i < count; ++i)
						{
							auto res = RESOURCE_POOL[rng.nextInt(0, 5)];
							bonus[GameResID(res)] += 1;
						}
					}
				}
				if (bonus.nonZero())
				{
					gameHandler->giveResources(color, bonus);
					logGlobal->info("FW_HIGH_TIER_BOUNTY: player %d received resources from high-tier creatures",
						color.getNum());
				}
			}
			break;
		}
		default:
			break;
	}
}

void NewTurnProcessor::applyFirstWeekEventInteractive(EDailyEventType event, PlayerColor player)
{
	const auto & playerState = gameHandler->gameState().players.at(player);

	auto sendDeal = [&](const std::string & text, std::function<void(std::optional<int32_t>)> callback)
	{
		BlockingDialog bd(true, false);
		bd.player = player;
		bd.text.appendRawString(text);

		auto query = std::make_shared<CGenericQuery>(gameHandler, player, std::move(callback));
		bd.queryID = query->queryID;
		gameHandler->queries->addQuery(query);
		gameHandler->sendAndApply(bd);
	};

	switch (event)
	{
		case EDailyEventType::FW_AI_CEASEFIRE:
		{
			sendDeal("A mysterious envoy offers a ceasefire.\n\nPay up to 3,000 gold to forbid all AI players from attacking your heroes and towns for 8 days.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					const auto & ps = gameHandler->gameState().players.at(player);
					int paid = std::min(static_cast<int>(ps.resources[EGameResID::GOLD]), 3000);
					if (paid > 0)
						gameHandler->giveResource(player, EGameResID::GOLD, -paid);
					for (const auto & [aiColor, aiState] : gameHandler->gameState().players)
					{
						if (!aiState.isHuman())
							gameHandler->giveResource(aiColor, EGameResID::GOLD, paid);
					}
					gameHandler->gs->aiCeaseFireUntilDay = gameHandler->gameState().day + 8;
					logGlobal->info("FW_AI_CEASEFIRE: player %d paid %dg, ceasefire until day %d", player.getNum(), paid, gameHandler->gs->aiCeaseFireUntilDay);
				});
			break;
		}
		case EDailyEventType::FW_WANDERING_MERCHANT:
		{
			sendDeal("A wandering merchant offers his wares.\n\nPay up to 2,000 gold to receive 2 of every resource.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					const auto & ps = gameHandler->gameState().players.at(player);
					int paid = std::min(static_cast<int>(ps.resources[EGameResID::GOLD]), 2000);
					if (paid > 0)
						gameHandler->giveResource(player, EGameResID::GOLD, -paid);
					for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
					{
						if (i != EGameResID::GOLD)
							gameHandler->giveResource(player, i, 2);
					}
					logGlobal->info("FW_WANDERING_MERCHANT: player %d paid %dg, got +2 all resources", player.getNum(), paid);
				});
			break;
		}
		case EDailyEventType::FW_NO_COMBAT_CHALLENGE:
		{
			sendDeal("An ancient spirit proposes a challenge:\n\nIf you initiate NO combat (including against neutral monsters) for the next 4 days, you will receive 5,000 gold.\n\nWarning: if you accept but fail, you will lose 2,000 gold!\n\nDo you accept the challenge?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					int32_t rewardDay = gameHandler->gameState().day + 5;
					gameHandler->gs->noCombatChallengeRewardDay = rewardDay;
					gameHandler->gs->noCombatChallengeViolated = false;
					logGlobal->info("FW_NO_COMBAT_CHALLENGE: player %d accepted on day %d, reward on day %d",
						player.getNum(), gameHandler->gameState().day, rewardDay);
				});
			break;
		}
		case EDailyEventType::FW_NO_MINES_CHALLENGE:
		{
			sendDeal("A dwarven prospector offers a deal:\n\nIf you capture NO mines for the next 4 days, he will deliver 5 of every resource.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					int32_t rewardDay = gameHandler->gameState().day + 5;
					gameHandler->gs->noMinesChallengeRewardDay = rewardDay;
					gameHandler->gs->noMinesChallengeViolated = false;
					logGlobal->info("FW_NO_MINES_CHALLENGE: player %d accepted on day %d, reward on day %d",
						player.getNum(), gameHandler->gameState().day, rewardDay);
				});
			break;
		}
		case EDailyEventType::FW_PORTAL_PEACE:
		{
			sendDeal("An archmage offers to seal the portals.\n\nPay up to 5,000 gold and no AI player will be able to use monoliths or subterranean gates for 1 week.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					const auto & ps = gameHandler->gameState().players.at(player);
					int paid = std::min(static_cast<int>(ps.resources[EGameResID::GOLD]), 5000);
					if (paid > 0)
						gameHandler->giveResource(player, EGameResID::GOLD, -paid);
					gameHandler->gs->aiPortalBanUntilDay = gameHandler->gameState().day + 7;
					logGlobal->info("FW_PORTAL_PEACE: player %d paid %dg, portal ban until day %d", player.getNum(), paid, gameHandler->gs->aiPortalBanUntilDay);
				});
			break;
		}
		case EDailyEventType::FW_CHARITY_GIFT:
		{
			sendDeal("A mysterious benefactor appears.\n\nPay up to 1,000 gold and you will receive +2 of every resource you currently have none of, and +2 to every primary skill your strongest hero currently has at 0.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					const auto & ps = gameHandler->gameState().players.at(player);
					int paid = std::min(static_cast<int>(ps.resources[EGameResID::GOLD]), 1000);
					if (paid > 0)
						gameHandler->giveResource(player, EGameResID::GOLD, -paid);

					for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
					{
						if (i == EGameResID::GOLD) continue;
						if (ps.resources[i] == 0)
							gameHandler->giveResource(player, i, 2);
					}

					auto heroes = ps.getHeroes();
					if (!heroes.empty())
					{
						const auto * hero = heroes.front();
						for (int s = 0; s < 4; ++s)
						{
							auto skill = static_cast<PrimarySkill>(s);
							if (hero->getPrimSkillLevel(skill) == 0)
								gameHandler->changePrimSkill(hero, skill, 2, ChangeValueMode::RELATIVE);
						}
					}

					logGlobal->info("FW_CHARITY_GIFT: player %d paid 1000g, got +2 to zero resources and zero primary skills", player.getNum());
				});
			break;
		}
		case EDailyEventType::FW_MINE_PROTECTION:
		{
			const auto & ps = playerState;
			int wood = static_cast<int>(ps.resources[EGameResID::WOOD]);
			int ore  = static_cast<int>(ps.resources[EGameResID::ORE]);

			std::string dealText = "The miners' union offers protection.\n\nSurrender all your Wood ("
				+ std::to_string(wood) + ") and Ore (" + std::to_string(ore)
				+ "), and no AI player will be able to capture your mines for 1 week.\n\nDo you accept?";

			sendDeal(dealText,
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;
					const auto & ps = gameHandler->gameState().players.at(player);
					int wood = static_cast<int>(ps.resources[EGameResID::WOOD]);
					int ore  = static_cast<int>(ps.resources[EGameResID::ORE]);
					gameHandler->giveResource(player, EGameResID::WOOD, -wood);
					gameHandler->giveResource(player, EGameResID::ORE, -ore);
					gameHandler->gs->aiMineBanUntilDay = gameHandler->gameState().day + 7;
					logGlobal->info("FW_MINE_PROTECTION: player %d gave %d wood + %d ore, mine ban until day %d",
						player.getNum(), wood, ore, gameHandler->gs->aiMineBanUntilDay);
				});
			break;
		}
		case EDailyEventType::FW_LEAN_TO_VISIT:
		{
			auto heroes = playerState.getHeroes();
			if (heroes.empty())
				break;

			sendDeal("Your heroes discover a roadside shelter.\n\nRest inside to lose all movement for today, but discover a cache of resources left by a previous traveler.\n\nDo you accept?",
				[this, player](std::optional<int32_t> reply)
				{
					if (!reply || *reply == 0) return;

					static const std::array<EGameResID, 6> LEAN_TO_RESOURCES = {
						EGameResID::WOOD, EGameResID::ORE,
						EGameResID::MERCURY, EGameResID::SULFUR,
						EGameResID::CRYSTAL, EGameResID::GEMS
					};

					const auto * si = gameHandler->gameState().getStartInfo();
					const auto & campState = si ? si->campState : nullptr;
					const auto scen = campState ? campState->currentScenario() : std::optional<CampaignScenarioID>{};
					int32_t stageSeed = (campState && scen) ? campState->getOrCreateStageSeed(*scen) : 0;
					CRandomGenerator rng(stageSeed ^ (gameHandler->gameState().day * 0x9E3779B9) ^ 0x1EA70000);

					const auto & ps = gameHandler->gameState().players.at(player);
					for (const auto * h : ps.getHeroes())
					{
						int32_t current = h->movementPointsRemaining();
						auto ti = h->getTurnInfo(0);
						bool onLand = gameHandler->gameState().getMap().getTile(h->visitablePos()).isLand();
						int32_t dailyBase = h->movementPointsLimitCached(onLand, ti.get());
						int32_t afterDeduct = std::max(0, current - dailyBase);
						logGlobal->info("FW_LEAN_TO_VISIT: hero %s movement %d - dailyBase %d = %d (accumulated only)",
							h->getNameTranslated(), current, dailyBase, afterDeduct);
						gameHandler->setMovePoints(h->id, afterDeduct);
					}

					auto res = LEAN_TO_RESOURCES[rng.nextInt(0, static_cast<int>(LEAN_TO_RESOURCES.size()) - 1)];
					int amount = rng.nextInt(1, 5);
					gameHandler->giveResource(player, res, amount);

					// Pick the main hero (strongest by level), or random if none
					const CGHeroInstance * targetHero = nullptr;
					{
						auto allHeroes = ps.getHeroes();
						if (!allHeroes.empty())
						{
							targetHero = allHeroes[0];
							for (const auto * h : allHeroes)
							{
								if (h->level > targetHero->level)
									targetHero = h;
							}
						}
					}

					int expAmount = rng.nextInt(800, 1500);
					static const std::array<PrimarySkill, 4> PRIMARY_SKILLS = {
						PrimarySkill::ATTACK, PrimarySkill::DEFENSE,
						PrimarySkill::SPELL_POWER, PrimarySkill::KNOWLEDGE
					};
					auto chosenSkill = PRIMARY_SKILLS[rng.nextInt(0, 3)];

					if (targetHero)
					{
						gameHandler->giveExperience(targetHero, expAmount);
						gameHandler->changePrimSkill(targetHero, chosenSkill, 1, ChangeValueMode::RELATIVE);
					}

					InfoWindow iw;
					iw.type = EInfoWindowMode::MODAL;
					iw.player = player;
					iw.text.appendLocalString(EMetaText::ADVOB_TXT, 64);
					iw.components.emplace_back(ComponentType::RESOURCE, GameResID(res), amount);
					iw.components.emplace_back(ComponentType::EXPERIENCE, expAmount);
					iw.components.emplace_back(ComponentType::PRIM_SKILL, chosenSkill, 1);
					gameHandler->sendAndApply(iw);

					logGlobal->info("FW_LEAN_TO_VISIT: player %d lost ALL movement, gained %d of resource %d, +%d exp, +1 %s to hero %s",
						player.getNum(), amount, static_cast<int>(res), expAmount,
						chosenSkill == PrimarySkill::ATTACK ? "ATK" :
						chosenSkill == PrimarySkill::DEFENSE ? "DEF" :
						chosenSkill == PrimarySkill::SPELL_POWER ? "SPL" : "KNW",
						targetHero ? targetHero->getNameTranslated() : "none");
				});
			break;
		}
		default:
			break;
	}
}

void NewTurnProcessor::checkFirstWeekChallengeRewards(int currentDay)
{
	auto & gs = *gameHandler->gs;

	if (gs.noCombatChallengeRewardDay > 0 && currentDay >= gs.noCombatChallengeRewardDay)
	{
		for (const auto & [color, playerState] : gs.players)
		{
			if (!playerState.isHuman())
				continue;

			if (!gs.noCombatChallengeViolated)
			{
				gameHandler->giveResource(color, EGameResID::GOLD, 5000);
				InfoWindow iw;
				iw.type = EInfoWindowMode::AUTO;
				iw.player = color;
				iw.text.appendRawString("Pacifist's Wager: Challenge Complete!\n\nYou avoided all combat for 4 days. The ancient spirit rewards you with 5,000 gold!");
				iw.components.emplace_back(ComponentType::RESOURCE, GameResID(GameResID::GOLD), 5000);
				gameHandler->sendAndApply(iw);
				logGlobal->info("FW_NO_COMBAT_CHALLENGE: player %d rewarded 5000 gold (day %d)", color.getNum(), currentDay);
			}
			else
			{
				gameHandler->giveResource(color, EGameResID::GOLD, -2000);
				InfoWindow iw;
				iw.type = EInfoWindowMode::AUTO;
				iw.player = color;
				iw.text.appendRawString("Pacifist's Wager: Challenge Failed!\n\nYou initiated combat during the challenge. The ancient spirit punishes you -- 2,000 gold has been taken!");
				iw.components.emplace_back(ComponentType::RESOURCE, GameResID(GameResID::GOLD), -2000);
				gameHandler->sendAndApply(iw);
				logGlobal->info("FW_NO_COMBAT_CHALLENGE: player %d penalized 2000 gold (day %d)", color.getNum(), currentDay);
			}
		}
		gs.noCombatChallengeRewardDay = 0;
		gs.noCombatChallengeViolated = false;
	}

	if (gs.noMinesChallengeRewardDay > 0 && currentDay >= gs.noMinesChallengeRewardDay)
	{
		if (!gs.noMinesChallengeViolated)
		{
			for (const auto & [color, playerState] : gs.players)
			{
				if (playerState.isHuman())
				{
					for (GameResID i : LIBRARY->resourceTypeHandler->getAllObjects())
						gameHandler->giveResource(color, i, 5);

					InfoWindow iw;
					iw.type = EInfoWindowMode::AUTO;
					iw.player = color;
					iw.text.appendRawString("Prospector's Gamble: Challenge Complete!\n\nYou captured no mines for 4 days. The dwarven prospector delivers 5 of every resource!");
					gameHandler->sendAndApply(iw);
					logGlobal->info("FW_NO_MINES_CHALLENGE: player %d rewarded +5 all resources (day %d)", color.getNum(), currentDay);
				}
			}
		}
		gs.noMinesChallengeRewardDay = 0;
		gs.noMinesChallengeViolated = false;
	}
}
