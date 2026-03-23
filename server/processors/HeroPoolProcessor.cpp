/*
 * HeroPoolProcessor.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "HeroPoolProcessor.h"

#include "TurnOrderProcessor.h"
#include "../CGameHandler.h"

#include "../../lib/CRandomGenerator.h"
#include "../../lib/CPlayerState.h"
#include "../../lib/IGameSettings.h"
#include "../../lib/StartInfo.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/entities/hero/CHeroClass.h"
#include "../../lib/entities/hero/CHero.h"
#include "../../lib/mapObjects/CGTownInstance.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapping/TerrainTile.h"
#include "../../lib/networkPacks/StackLocation.h"
#include "../../lib/networkPacks/PacksForClient.h"
#include "../../lib/gameState/CGameState.h"
#include "../../lib/gameState/TavernHeroesPool.h"
#include "../../lib/gameState/TavernSlot.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/spells/CSpellHandler.h"
#include "../../lib/mapping/CMap.h"
#include "../../lib/IGameSettings.h"

HeroPoolProcessor::HeroPoolProcessor(CGameHandler * gameHandler)
	: gameHandler(gameHandler)
{
}

TavernHeroSlot HeroPoolProcessor::selectSlotForRole(const PlayerColor & player, TavernSlotRole roleID)
{
	const auto & heroesPool = gameHandler->gameState().heroesPool;

	const auto & heroes = heroesPool->getHeroesFor(player);

	// if tavern has empty slot - use it
	if (heroes.empty())
		return TavernHeroSlot::NATIVE;

	if (heroes.size() == 1)
		return TavernHeroSlot::RANDOM;

	// try to find "better" slot to overwrite
	// we want to avoid overwriting retreated heroes when tavern still has slot with random hero
	// as well as avoid overwriting surrendered heroes if we can overwrite retreated hero
	auto roleLeft = heroesPool->getSlotRole(heroes[0]->getHeroTypeID());
	auto roleRight = heroesPool->getSlotRole(heroes[1]->getHeroTypeID());

	if (roleLeft > roleRight)
		return TavernHeroSlot::RANDOM;

	if (roleLeft < roleRight)
		return TavernHeroSlot::NATIVE;

	// both slots are equal in "value", so select randomly
	if (getRandomGenerator(player).nextInt(100) > 50)
		return TavernHeroSlot::RANDOM;
	else
		return TavernHeroSlot::NATIVE;
}

int32_t HeroPoolProcessor::getRetreatRecoveryPercent() const
{
	const auto & campState = gameHandler->gameInfo().getStartInfo()->campState;
	if(!campState)
		return 0;

	for(const auto & pb : campState->getPersistentBonuses())
		if(pb.getType() == CampaignBonusType::RETREAT_RECOVERY)
			return pb.getValue<CampaignBonusRetreatRecovery>().percent;

	return 0;
}

void HeroPoolProcessor::onHeroSurrendered(const PlayerColor & color, const CGHeroInstance * hero)
{
	SetAvailableHero sah;
	sah.roleID = TavernSlotRole::SURRENDERED;

	sah.slotID = selectSlotForRole(color, sah.roleID);
	sah.player = color;
	sah.hid = hero->getHeroTypeID();
	sah.replenishPoints = false;
	sah.partialReplenishPercent = getRetreatRecoveryPercent();
	gameHandler->sendAndApply(sah);
}

void HeroPoolProcessor::onHeroEscaped(const PlayerColor & color, const CGHeroInstance * hero)
{
	SetAvailableHero sah;
	sah.roleID = TavernSlotRole::RETREATED;

	sah.slotID = selectSlotForRole(color, sah.roleID);
	sah.player = color;
	sah.hid = hero->getHeroTypeID();
	sah.army.clearSlots();
	sah.army.setCreature(SlotID(0), hero->getHeroType()->initialArmy.at(0).creature, 1);
	sah.replenishPoints = false;
	sah.partialReplenishPercent = getRetreatRecoveryPercent();

	gameHandler->sendAndApply(sah);
}

void HeroPoolProcessor::clearHeroFromSlot(const PlayerColor & color, TavernHeroSlot slot)
{
	SetAvailableHero sah;
	sah.player = color;
	sah.roleID = TavernSlotRole::NONE;
	sah.slotID = slot;
	sah.hid = HeroTypeID::NONE;
	sah.replenishPoints = false;
	gameHandler->sendAndApply(sah);
}

void HeroPoolProcessor::selectNewHeroForSlot(const PlayerColor & color, TavernHeroSlot slot, bool needNativeHero, bool giveArmy, const HeroTypeID & nextHero)
{
	SetAvailableHero sah;
	sah.player = color;
	sah.slotID = slot;
	sah.replenishPoints = true;

	CGHeroInstance *newHero = nextHero.hasValue()?
		gameHandler->gameState().heroesPool->unusedHeroesFromPool()[nextHero]:
		pickHeroFor(needNativeHero, color);

	if (newHero)
	{
		sah.hid = newHero->getHeroTypeID();

		if (giveArmy)
		{
			sah.roleID = TavernSlotRole::FULL_ARMY;
			newHero->initArmy(getRandomGenerator(color), &sah.army);
		}
		else
		{
			sah.roleID = TavernSlotRole::SINGLE_UNIT;
			sah.army.clearSlots();
			sah.army.setCreature(SlotID(0), newHero->getHeroType()->initialArmy[0].creature, 1);
		}
	}
	else
	{
		sah.hid = HeroTypeID::NONE;
	}

	gameHandler->sendAndApply(sah);
}

void HeroPoolProcessor::onNewWeek(const PlayerColor & color)
{
	clearHeroFromSlot(color, TavernHeroSlot::NATIVE);
	clearHeroFromSlot(color, TavernHeroSlot::RANDOM);
	selectNewHeroForSlot(color, TavernHeroSlot::NATIVE, true, true);
	selectNewHeroForSlot(color, TavernHeroSlot::RANDOM, false, true);
}

bool HeroPoolProcessor::hireHero(const ObjectInstanceID & objectID, const HeroTypeID & heroToRecruit, const PlayerColor & player, const HeroTypeID & nextHero)
{
	const PlayerState * playerState = gameHandler->gameInfo().getPlayerState(player);
	const CGObjectInstance * mapObject = gameHandler->gameInfo().getObj(objectID);
	const CGTownInstance * town = gameHandler->gameInfo().getTown(objectID);
	const auto & heroesPool = gameHandler->gameState().heroesPool;

	if (!mapObject && gameHandler->complain("Invalid map object!"))
		return false;

	if (!playerState && gameHandler->complain("Invalid player!"))
		return false;

	// Rule 15: HERO_FATIGUE_TRIPLED → max 1 hero recruitment per turn (perm only)
	{
		const auto & campState = gameHandler->gameInfo().getStartInfo()->campState;
		if(campState && campState->isRoguelikeCampaign()
		   && campState->hasPromotedStageRule(RoguelikeStageRuleType::HERO_FATIGUE_TRIPLED))
		{
			if(playerState->heroHiresThisDay >= 1 && gameHandler->complain("Stage rule: max 1 hero per turn!"))
				return false;
		}
	}

	const int hireCost = GameConstants::HERO_GOLD_COST * (1 << playerState->heroHiresThisDay);

	if (playerState->resources[EGameResID::GOLD] < hireCost && gameHandler->complain("Not enough gold for buying hero!"))
		return false;

	{
		const auto & campState = gameHandler->gameInfo().getStartInfo()->campState;
		int heroMapCap = (campState && campState->getMaxHeroesOnMapOverride() > 0)
			? campState->getMaxHeroesOnMapOverride()
			: gameHandler->gameInfo().getSettings().getInteger(EGameSettings::HEROES_PER_PLAYER_ON_MAP_CAP);
		if(campState && campState->hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO)
			&& playerState->isHuman())
			heroMapCap = 2;
		if (gameHandler->gameInfo().getHeroCount(player, false) >= heroMapCap && gameHandler->complain("Cannot hire hero, too many wandering heroes already!"))
			return false;
	}

	if (gameHandler->gameInfo().getHeroCount(player, true) >= gameHandler->gameInfo().getSettings().getInteger(EGameSettings::HEROES_PER_PLAYER_TOTAL_CAP) && gameHandler->complain("Cannot hire hero, too many heroes garrisoned and wandering heroes present!"))
		return false;

	if (nextHero != HeroTypeID::NONE) // player attempts to invite next hero
	{
		if(!gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::HEROES_TAVERN_INVITE) && gameHandler->complain("Inviting heroes not allowed!"))
			return false;

		if(!heroesPool->unusedHeroesFromPool().count(nextHero) && gameHandler->complain("Cannot invite specified hero!"))
			return false;
		
		if(!heroesPool->isHeroAvailableFor(nextHero, player) && gameHandler->complain("Cannot invite specified hero!"))
			return false;
	}

	if(town) //tavern in town
	{
		if(gameHandler->gameInfo().getPlayerRelations(mapObject->tempOwner, player) == PlayerRelations::ENEMIES && gameHandler->complain("Can't buy hero in enemy town!"))
			return false;

		if(!town->hasBuilt(BuildingID::TAVERN) && gameHandler->complain("No tavern!"))
			return false;

		if(town->getVisitingHero() && gameHandler->complain("There is visiting hero - no place!"))
			return false;
	}

	if(mapObject->ID == Obj::TAVERN)
	{
		const CGHeroInstance * visitor = gameHandler->getVisitingHero(mapObject);

		if (!visitor || visitor->getOwner() != player)
		{
			gameHandler->complain("Can't buy hero in tavern not being visited!");
			return false;
		}

		if(gameHandler->gameInfo().getTile(mapObject->visitablePos())->visitableObjects.back() != mapObject->id && gameHandler->complain("Tavern entry must be unoccupied!"))
			return false;
	}

	auto recruitableHeroes = heroesPool->getHeroesFor(player);

	const CGHeroInstance * recruitedHero = nullptr;

	for(const auto & hero : recruitableHeroes)
	{
		if(hero->getHeroTypeID() == heroToRecruit)
			recruitedHero = hero;
	}

	if(!recruitedHero)
	{
		gameHandler->complain("Hero is not available for hiring!");
		return false;
	}
	const auto targetPos = mapObject->visitablePos();

	HeroRecruited hr;
	hr.tid = mapObject->id;
	hr.hid = recruitedHero->getHeroTypeID();
	hr.player = player;
	hr.tile = recruitedHero->convertFromVisitablePos(targetPos );
	if(gameHandler->gameInfo().getTile(targetPos)->isWater() && !recruitedHero->inBoat())
	{
		//Create a new boat for hero
		gameHandler->createBoat(targetPos, recruitedHero->getBoatType(), player);
		hr.boatId = gameHandler->gameInfo().getTopObj(targetPos)->id;
	}

	// apply netpack -> this will remove hired hero from pool
	gameHandler->sendAndApply(hr);

	// Rule 64: ENCHANTER_ON_RECRUIT → hired heroes get 3 Enchanters
	{
		const auto * si = gameHandler->gameState().getStartInfo();
		if(si && si->campState && si->campState->isRoguelikeCampaign())
		{
			auto scen = si->campState->currentScenario();
			if(scen)
			{
				const auto & stRules = si->campState->getStageRules(*scen);
				if(std::find(stRules.begin(), stRules.end(), RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT) != stRules.end())
				{
					const auto & heroes = gameHandler->gameState().getPlayerState(player)->getHeroes();
					const CGHeroInstance * hiredHero = nullptr;
					for(const auto * h : heroes)
					{
						if(h->getHeroTypeID() == heroToRecruit)
						{ hiredHero = h; break; }
					}
					if(hiredHero)
					{
						SlotID freeSlot = hiredHero->getFreeSlot();
						if(freeSlot.validSlot())
						{
							gameHandler->insertNewStack(StackLocation(hiredHero->id, freeSlot), CreatureID(136).toCreature(), 3);
							logGlobal->info("ENCHANTER_ON_RECRUIT: added 3 Enchanters to hired hero %s",
								hiredHero->getNameTranslated());
						}
					}
				}
			}
		}
	}

	// Roguelike: the first 3 AI-recruited heroes receive half the stage-scaled
	// starting experience.  After that, no experience bonus.
	// Spells are still granted at higher stages so AI recruits aren't completely
	// outclassed in the spell department.
	{
		const auto * si = gameHandler->gameState().getStartInfo();
		if(si && si->campState && si->campState->isRoguelikeCampaign() && !playerState->isHuman())
		{
			const int stageIndex = static_cast<int>(si->campState->conqueredScenarios().size());

			const CGHeroInstance * hiredHero = nullptr;
			const auto & heroes = gameHandler->gameState().getPlayerState(player)->getHeroes();
			for(const auto * h : heroes)
			{
				if(h->getHeroTypeID() == heroToRecruit)
				{ hiredHero = h; break; }
			}

			// Half experience for the first 3 recruited heroes (hero count includes
			// the starting hero, so total <= 4 means at most 3 recruits so far).
			if(hiredHero && stageIndex > 0 && heroes.size() <= 4)
			{
				const int lateStages = std::max(0, stageIndex - 9);
				const int earlyStages = stageIndex - lateStages;
				const int64_t halfExpBonus = (earlyStages * 600 + lateStages * 1000) / 2;
				if(halfExpBonus > 0)
				{
					gameHandler->giveExperience(hiredHero, halfExpBonus);
					logGlobal->info("ROGUELIKE AI hired hero exp: hero=%s stage=%d +exp=%d (half bonus, hero#%d)",
						hiredHero->getNameTranslated(), stageIndex, static_cast<int>(halfExpBonus), static_cast<int>(heroes.size()));
				}
			}

			// Spells: stage 5+ → level 3, stage 10+ → level 4, stage 15+ → level 5
			if(hiredHero && stageIndex >= 5)
			{
				std::vector<int> spellLevels;
				if(stageIndex >= 5)  spellLevels.push_back(3);
				if(stageIndex >= 10) spellLevels.push_back(4);
				if(stageIndex >= 15) spellLevels.push_back(5);

				if(!hiredHero->hasSpellbook())
					gameHandler->giveHeroNewArtifact(hiredHero, ArtifactID::SPELLBOOK, ArtifactPosition::SPELLBOOK);

				std::map<int, std::vector<SpellID>> spellsByLevel;
				for(const auto & sid : gameHandler->gameState().getMap().allowedSpells)
				{
					const auto * sp = sid.toEntity(LIBRARY->spells());
					if(sp && sp->getLevel() >= 3 && sp->getLevel() <= 5)
						spellsByLevel[sp->getLevel()].push_back(sid);
				}

				std::set<SpellID> toGive;
				CRandomGenerator rng;
				for(const int lvl : spellLevels)
				{
					const auto & pool = spellsByLevel[lvl];
					if(pool.empty()) continue;
					const int idx = rng.nextInt(0, static_cast<int>(pool.size()) - 1);
					toGive.insert(pool[idx]);
				}

				if(!toGive.empty())
				{
					gameHandler->changeSpells(hiredHero, true, toGive);
				logGlobal->info("ROGUELIKE AI hired hero spells: hero=%s stage=%d spells=%d",
					hiredHero->getNameTranslated(), stageIndex, static_cast<int>(toGive.size()));
				}
			}
		}
	}

	if(recruitableHeroes[0] == recruitedHero)
		selectNewHeroForSlot(player, TavernHeroSlot::NATIVE, false, false, nextHero);
	else
		selectNewHeroForSlot(player, TavernHeroSlot::RANDOM, false, false, nextHero);

	gameHandler->giveResource(player, EGameResID::GOLD, -hireCost);

	if(town)
		gameHandler->objectVisited(town, recruitedHero);

	// If new hero has scouting he might reveal more terrain than we saw before
	gameHandler->changeFogOfWar(recruitedHero->getSightCenter(), recruitedHero->getSightRadius(), player, ETileVisibility::REVEALED);
	return true;
}

std::vector<const CHeroClass *> HeroPoolProcessor::findAvailableClassesFor(const PlayerColor & player) const
{
	std::vector<const CHeroClass *> result;

	const auto & heroesPool = gameHandler->gameState().heroesPool;
	FactionID factionID = gameHandler->gameInfo().getPlayerSettings(player)->castle;

	for(const auto & elem : heroesPool->unusedHeroesFromPool())
	{
		if (vstd::contains(result, elem.second->getHeroClass()))
			continue;

		bool heroAvailable = heroesPool->isHeroAvailableFor(elem.first, player);
		bool heroClassBanned = elem.second->getHeroClass()->tavernProbability(factionID) == 0;

		if(heroAvailable && !heroClassBanned)
			result.push_back(elem.second->getHeroClass());
	}

	return result;
}

std::vector<CGHeroInstance *> HeroPoolProcessor::findAvailableHeroesFor(const PlayerColor & player, const CHeroClass * heroClass) const
{
	std::vector<CGHeroInstance *> result;

	const auto & heroesPool = gameHandler->gameState().heroesPool;

	for(const auto & elem : heroesPool->unusedHeroesFromPool())
	{
		assert(!vstd::contains(result, elem.second));

		bool heroAvailable = heroesPool->isHeroAvailableFor(elem.first, player);
		bool heroClassMatches = elem.second->getHeroClass() == heroClass;

		if(heroAvailable && heroClassMatches)
			result.push_back(elem.second);
	}

	return result;
}

const CHeroClass * HeroPoolProcessor::pickClassFor(bool isNative, const PlayerColor & player)
{
	if(!player.isValidPlayer())
	{
		logGlobal->error("Cannot pick hero for player %d. Wrong owner!", player.toString());
		return nullptr;
	}

	FactionID factionID = gameHandler->gameInfo().getPlayerSettings(player)->castle;
	const auto & heroesPool = gameHandler->gameState().heroesPool;
	const auto & currentTavern = heroesPool->getHeroesFor(player);

	std::vector<const CHeroClass *> potentialClasses = findAvailableClassesFor(player);
	std::vector<const CHeroClass *> possibleClasses;

	if(potentialClasses.empty())
	{
		logGlobal->error("There are no heroes available for player %s!", player.toString());
		return nullptr;
	}

	for(const auto & heroClass : potentialClasses)
	{
		if (isNative && heroClass->faction != factionID)
			continue;

		bool hasSameClass = vstd::contains_if(currentTavern, [&heroClass](const CGHeroInstance * hero){
			return hero->getHeroClass() == heroClass;
		});

		if (hasSameClass)
			continue;

		possibleClasses.push_back(heroClass);
	}

	if (possibleClasses.empty())
	{
		logGlobal->error("Cannot pick native hero for %s. Picking any...", player.toString());
		possibleClasses = potentialClasses;
	}

	int totalWeight = 0;
	for(const auto & heroClass : possibleClasses)
		totalWeight += heroClass->tavernProbability(factionID);

	int roll = getRandomGenerator(player).nextInt(totalWeight - 1);

	for(const auto & heroClass : possibleClasses)
	{
		roll -= heroClass->tavernProbability(factionID);
		if(roll < 0)
			return heroClass;
	}

	return *possibleClasses.rbegin();
}

CGHeroInstance * HeroPoolProcessor::pickHeroFor(bool isNative, const PlayerColor & player)
{
	const CHeroClass * heroClass = pickClassFor(isNative, player);

	if(!heroClass)
		return nullptr;

	std::vector<CGHeroInstance *> possibleHeroes = findAvailableHeroesFor(player, heroClass);

	assert(!possibleHeroes.empty());
	if(possibleHeroes.empty())
		return nullptr;

	return *RandomGeneratorUtil::nextItem(possibleHeroes, getRandomGenerator(player));
}

vstd::RNG & HeroPoolProcessor::getRandomGenerator(const PlayerColor & player)
{
	if (playerSeed.count(player) == 0)
	{
		int seed = gameHandler->getRandomGenerator().nextInt();
		playerSeed.emplace(player, std::make_unique<CRandomGenerator>(seed));
	}

	return *playerSeed.at(player);
}
