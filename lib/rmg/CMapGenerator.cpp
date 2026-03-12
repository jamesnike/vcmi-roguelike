/*
 * CMapGenerator.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CMapGenerator.h"

#include "../mapping/CMap.h"
#include "../mapping/MapFormat.h"
#include "../GameLibrary.h"
#include "../texts/CGeneralTextHandler.h"
#include "../CRandomGenerator.h"
#include "../entities/artifact/CArtHandler.h"
#include "../entities/faction/CTownHandler.h"
#include "../entities/faction/CFaction.h"
#include "../entities/hero/CHero.h"
#include "../mapObjectConstructors/AObjectTypeHandler.h"
#include "../mapObjectConstructors/CObjectClassesHandler.h"
#include "../mapping/CMapEditManager.h"
#include "../constants/StringConstants.h"
#include "../filesystem/Filesystem.h"
#include "CZonePlacer.h"
#include "CRoadRandomizer.h"
#include "TileInfo.h"
#include "Zone.h"
#include "Functions.h"
#include "RmgMap.h"
#include "modificators/ObjectManager.h"
#include "modificators/TreasurePlacer.h"
#include "modificators/RoadPlacer.h"

#include <vstd/RNG.h>
#include <vcmi/HeroTypeService.h>

#include <tbb/task_group.h>

VCMI_LIB_NAMESPACE_BEGIN

CMapGenerator::CMapGenerator(CMapGenOptions& mapGenOptions, IGameInfoCallback * cb, int RandomSeed) :
	mapGenOptions(mapGenOptions), randomSeed(RandomSeed),
	monolithIndex(0),
	rand(std::make_unique<CRandomGenerator>(RandomSeed))
{
	loadConfig();
	mapGenOptions.finalize(*rand);
	map = std::make_unique<RmgMap>(mapGenOptions, cb);
	placer = std::make_shared<CZonePlacer>(*map);
}

int CMapGenerator::getRandomSeed() const
{
	return randomSeed;
}

void CMapGenerator::loadConfig()
{
	JsonNode randomMapJson(JsonPath::builtin("config/randomMap.json"));

	config.shipyardGuard = randomMapJson["waterZone"]["shipyard"]["value"].Integer();
	for(auto & treasure : randomMapJson["waterZone"]["treasure"].Vector())
	{
		config.waterTreasure.emplace_back(treasure["min"].Integer(), treasure["max"].Integer(), treasure["density"].Integer());
	}
	config.mineExtraResources = randomMapJson["mines"]["extraResourcesLimit"].Integer();
	config.minGuardStrength = randomMapJson["minGuardStrength"].Integer();
	config.defaultRoadType = randomMapJson["defaultRoadType"].String();
	config.secondaryRoadType = randomMapJson["secondaryRoadType"].String();
	config.treasureValueLimit = randomMapJson["treasureValueLimit"].Integer();
	for(auto & i : randomMapJson["prisons"]["experience"].Vector())
		config.prisonExperience.push_back(i.Integer());
	for(auto & i : randomMapJson["prisons"]["value"].Vector())
		config.prisonValues.push_back(i.Integer());
	for(auto & i : randomMapJson["scrolls"]["value"].Vector())
		config.scrollValues.push_back(i.Integer());
	for(auto & i : randomMapJson["pandoras"]["creaturesValue"].Vector())
		config.pandoraCreatureValues.push_back(i.Integer());
	for(auto & i : randomMapJson["quests"]["value"].Vector())
		config.questValues.push_back(i.Integer());
	for(auto & i : randomMapJson["quests"]["rewardValue"].Vector())
		config.questRewardValues.push_back(i.Integer());
	config.seerHutValue = randomMapJson["quests"]["seerHutValue"].Integer();
	logGlobal->info("Seer Hut value: %d", config.seerHutValue);
	config.pandoraMultiplierGold = randomMapJson["pandoras"]["valueMultiplierGold"].Integer();
	config.pandoraMultiplierExperience = randomMapJson["pandoras"]["valueMultiplierExperience"].Integer();
	config.pandoraMultiplierSpells = randomMapJson["pandoras"]["valueMultiplierSpells"].Integer();
	config.pandoraSpellSchool = randomMapJson["pandoras"]["valueSpellSchool"].Integer();
	config.pandoraSpell60 = randomMapJson["pandoras"]["valueSpell60"].Integer();
	config.singleThread = randomMapJson["singleThread"].Bool();
}

const CMapGenerator::Config & CMapGenerator::getConfig() const
{
	return config;
}

//must be instantiated in .cpp file for access to complete types of all member fields
CMapGenerator::~CMapGenerator() = default;

const CMapGenOptions& CMapGenerator::getMapGenOptions() const
{
	return mapGenOptions;
}

void CMapGenerator::initQuestArtsRemaining()
{
	//TODO: Move to QuestArtifactPlacer?
	for (auto artID : LIBRARY->arth->getDefaultAllowed())
	{
		auto art = artID.toArtifact();
		//Don't use parts of combined artifacts
		if (art->aClass == EArtifactClass::ART_TREASURE && LIBRARY->arth->legalArtifact(art->getId()) && art->getPartOf().empty())
			questArtifacts.push_back(art->getId());
	}
}

std::unique_ptr<CMap> CMapGenerator::generate()
{
	Load::Progress::reset();
	Load::Progress::setupStepsTill(5, 30);
	try
	{
		addHeaderInfo();
		map->initTiles(*this, *rand);
		Load::Progress::step();
		initQuestArtsRemaining();
		genZones();
		Load::Progress::step();
		map->getMap(this).calculateGuardingGreaturePositions(); //clear map so that all tiles are unguarded
		map->addModificators();
		Load::Progress::step(3);
		fillZones();
		verifyConnectivity();
		//updated guarded tiles will be calculated in CGameState::initMapObjects()
		map->getZones().clear();

		// undo manager keeps pointers to object that might be removed during gameplay. Remove them to prevent any hanging pointer after gameplay
		map->getEditManager()->getUndoManager().clearAll();
	}
	catch (rmgException &e)
	{
		logGlobal->error("Random map generation received exception: %s", e.what());
		throw;
	}
	Load::Progress::finish();

	map->mapInstance->creationDateTime = std::time(nullptr);
	map->mapInstance->author = MetaString::createFromTextID("core.genrltxt.740");
	const auto * mapTemplate = mapGenOptions.getMapTemplate();
	if(mapTemplate)
		map->mapInstance->mapVersion = MetaString::createFromRawString(mapTemplate->getName());

	return std::move(map->mapInstance);
}

MetaString CMapGenerator::getMapDescription() const
{
	const TextIdentifier mainPattern("vcmi", "randomMap", "description");
	const TextIdentifier isHuman("vcmi", "randomMap", "description", "isHuman");
	const TextIdentifier townChoiceIs("vcmi", "randomMap", "description", "townChoice");
	const std::array waterContent = {
		TextIdentifier("vcmi", "randomMap", "description", "water", "none"),
		TextIdentifier("vcmi", "randomMap", "description", "water", "normal"),
		TextIdentifier("vcmi", "randomMap", "description", "water", "islands")
	};
	const std::array monsterStrength = {
		TextIdentifier("vcmi", "randomMap", "description", "monster", "weak"),
		TextIdentifier("vcmi", "randomMap", "description", "monster", "normal"),
		TextIdentifier("vcmi", "randomMap", "description", "monster", "strong")
	};

	const auto * mapTemplate = mapGenOptions.getMapTemplate();
	int monsterStrengthIndex = mapGenOptions.getMonsterStrength() - EMonsterStrength::GLOBAL_WEAK; //does not start from 0

	MetaString result = MetaString::createFromTextID(mainPattern.get());

	result.replaceRawString(mapTemplate->getName());
	result.replaceNumber(map->width());
	result.replaceNumber(map->height());
	result.replaceNumber(map->levels());
	result.replaceNumber(mapGenOptions.getHumanOrCpuPlayerCount());
	result.replaceNumber(mapGenOptions.getCompOnlyPlayerCount());
	result.replaceTextID(waterContent.at(mapGenOptions.getWaterContent()).get());
	result.replaceTextID(monsterStrength.at(monsterStrengthIndex).get());

	for(const auto & pair : mapGenOptions.getPlayersSettings())
	{
		const auto & pSettings = pair.second;

		if(pSettings.getPlayerType() == EPlayerType::HUMAN)
		{
			result.appendTextID(isHuman.get());
			result.replaceName(pSettings.getColor());
		}

		if(pSettings.getStartingTown() != FactionID::RANDOM)
		{
			result.appendTextID(townChoiceIs.get());
			result.replaceName(pSettings.getColor());
			result.replaceName(pSettings.getStartingTown());
		}
	}

	return result;
}

void CMapGenerator::addPlayerInfo()
{
	// Teams are already configured in CMapGenOptions. However, it's not the case when it comes to map editor

	std::set<TeamID> teamsTotal;

	if (mapGenOptions.arePlayersCustomized())
	{
		// Simply copy existing settings set in GUI

		for (const auto & player : mapGenOptions.getPlayersSettings())
		{
			PlayerInfo playerInfo;
			playerInfo.team = player.second.getTeam();
			if (player.second.getPlayerType() == EPlayerType::COMP_ONLY)
			{
				playerInfo.canHumanPlay = false;
			}
			else
			{
				playerInfo.canHumanPlay = true;
			}
			map->getMap(this).players[player.first.getNum()] = playerInfo;
			teamsTotal.insert(player.second.getTeam());
		}
	}
	else
	{
		// Assign standard teams (in map editor)

		// Calculate which team numbers exist

		enum ETeams {CPHUMAN = 0, CPUONLY = 1, AFTER_LAST = 2}; // Used as a kind of a local named array index, so left as enum, not enum class
		std::array<std::list<int>, 2> teamNumbers;
		
		int teamOffset = 0;
		int playerCount = 0;
		int teamCount = 0;

		// FIXME: Player can be any color, not just 0
		for (int i = CPHUMAN; i < AFTER_LAST; ++i)
		{
			if (i == CPHUMAN)
			{
				playerCount = mapGenOptions.getHumanOrCpuPlayerCount();
				teamCount = mapGenOptions.getTeamCount();
			}
			else
			{
				playerCount = mapGenOptions.getCompOnlyPlayerCount();
				teamCount = mapGenOptions.getCompOnlyTeamCount();
			}

			if(playerCount == 0)
			{
				continue;
			}
			int playersPerTeam = playerCount / (teamCount == 0 ? playerCount : teamCount);
			int teamCountNorm = teamCount;
			if(teamCountNorm == 0)
			{
				teamCountNorm = playerCount;
			}
			for(int j = 0; j < teamCountNorm; ++j)
			{
				for(int k = 0; k < playersPerTeam; ++k)
				{
					teamNumbers[i].push_back(j + teamOffset);
				}
			}
			for(int j = 0; j < playerCount - teamCountNorm * playersPerTeam; ++j)
			{
				teamNumbers[i].push_back(j + teamOffset);
			}
			teamOffset += teamCountNorm;
		}
		logGlobal->info("Current player settings size: %d",  mapGenOptions.getPlayersSettings().size());

		// Team numbers are assigned randomly to every player
		//TODO: allow to customize teams in rmg template
		for(const auto & pair : mapGenOptions.getPlayersSettings())
		{
			const auto & pSettings = pair.second;
			PlayerInfo player;
			player.canComputerPlay = true;
			int j = (pSettings.getPlayerType() == EPlayerType::COMP_ONLY) ? CPUONLY : CPHUMAN;
			if (j == CPHUMAN)
			{
				player.canHumanPlay = true;
			}

			if(pSettings.getTeam() != TeamID::NO_TEAM)
			{
				player.team = pSettings.getTeam();
			}
			else
			{
				if (teamNumbers[j].empty())
				{
					logGlobal->error("Not enough places in team for %s player", ((j == CPUONLY) ? "CPU" : "CPU or human"));
					assert (teamNumbers[j].size());
				}
				auto itTeam = RandomGeneratorUtil::nextItem(teamNumbers[j], *rand);
				player.team = TeamID(*itTeam);
				teamNumbers[j].erase(itTeam);
			}
			teamsTotal.insert(player.team);
			map->getMap(this).players[pSettings.getColor().getNum()] = player;
		}

		logGlobal->info("Current team count: %d", teamsTotal.size());

	}
	// FIXME: 0
	// Can't find info for player 0 (starting zone)
	// Can't find info for player 1 (starting zone)

	map->getMap(this).howManyTeams = teamsTotal.size();
}

void CMapGenerator::genZones()
{
	placer->placeZones(rand.get());
	placer->assignZones(rand.get());
	placer->RemoveRoadsForWideConnections();
	
	CRoadRandomizer roadRandomizer(*map);
	roadRandomizer.dropRandomRoads(rand.get());

	logGlobal->info("Zones generated successfully");
}

void CMapGenerator::verifyConnectivity() const
{
	const CMap & cmap = map->getMap(this);
	const int W = cmap.width;
	const int H = cmap.height;

	// Resource types that must be reachable from every town.
	// Underground zones (z>0) are skipped: they are connected via portals/gates
	// that a tile-level BFS cannot cross, so checking them yields only false positives.
	static const std::set<MapObjectID> resourceTypes = {
		Obj::MINE,
		Obj::ABANDONED_MINE,
		Obj::LEARNING_STONE,
		Obj::TREE_OF_KNOWLEDGE,
		Obj::SCHOOL_OF_WAR,
		Obj::SCHOOL_OF_MAGIC,
		Obj::PANDORAS_BOX,
		Obj::WITCH_HUT,
		Obj::SEER_HUT,
		Obj::SHRINE_OF_MAGIC_INCANTATION,
		Obj::SHRINE_OF_MAGIC_GESTURE,
		Obj::SHRINE_OF_MAGIC_THOUGHT,
	};

	// --- Collect surface (z=0) towns and resource targets ---
	std::vector<int3> towns;
	std::vector<std::pair<int3, std::string>> resources; // pos + type name

	for (const auto & obj : cmap.objects)
	{
		if (!obj) continue;
		const int3 pos = obj->visitablePos();
		if (pos.z != 0) continue;
		if (obj->ID == Obj::TOWN)
			towns.push_back(pos);
		else if (resourceTypes.count(obj->ID))
			resources.emplace_back(pos, obj->getTypeName());
	}

	const int nTowns     = static_cast<int>(towns.size());
	const int nResources = static_cast<int>(resources.size());

	logGlobal->info("RMG verifyConnectivity: %d town(s), %d resource(s) on surface z=0",
		nTowns, nResources);

	if (nTowns == 0 || (nTowns == 1 && nResources == 0))
	{
		logGlobal->info("RMG verifyConnectivity: nothing to check — skipping");
		return;
	}

	// --- Build set of all strategic entrance tiles ---
	// Heroes visit objects by standing on their visitablePos. Even if an object's
	// footprint marks that tile as "blocking", the tile IS physically accessible —
	// the BFS must treat it as traversable.
	std::unordered_set<int3> entranceTiles;
	for (const auto & pos : towns)
		entranceTiles.insert(pos);
	for (const auto & [pos, _] : resources)
		entranceTiles.insert(pos);

	// --- Traversability predicate (inlined for speed) ---
	// A tile is traversable when terrain is passable AND
	// it is either a strategic entrance or has no non-monster blocking objects.
	auto isTraversable = [&](int x, int y) -> bool
	{
		const int3 pos(x, y, 0);
		const TerrainTile & tile = cmap.getTile(pos);
		if (!tile.entrableTerrain()) return false;
		if (entranceTiles.count(pos)) return true;
		for (const auto & objId : tile.blockingObjects)
		{
			const auto * b = cmap.getObject(objId);
			if (!b) continue;
			if (b->ID != Obj::MONSTER && b->ID != Obj::RANDOM_MONSTER)
				return false;
		}
		return true;
	};

	// 8-directional movement on z=0 only
	static constexpr std::array<std::pair<int,int>, 8> dirs8 = {{
		{-1,-1},{0,-1},{1,-1},
		{-1, 0},       {1, 0},
		{-1, 1},{0, 1},{1, 1}
	}};

	// --- Single BFS from the first town ---
	// Seed: towns[0].  Targets: all other towns + all resources.
	// If any target is unreachable the map is rejected and regenerated.
	// This also catches a "dead-end" town: if towns[0] itself is surrounded by
	// impassable tiles the BFS cannot expand and every other target stays unvisited.
	std::vector<bool> visited(W * H, false);

	// Build target set: all towns except the seed + all resources.
	std::unordered_set<int3> targetSet;
	for (int i = 1; i < nTowns; ++i)
		targetSet.insert(towns[i]);
	for (const auto & [pos, _] : resources)
		targetSet.insert(pos);

	int remaining = static_cast<int>(targetSet.size());

	const int3 & seed = towns[0];
	visited[seed.y * W + seed.x] = true;
	std::queue<int3> bfsQueue;
	bfsQueue.push(seed);

	while (!bfsQueue.empty() && remaining > 0)
	{
		const int3 cur = bfsQueue.front();
		bfsQueue.pop();

		for (const auto & [dx, dy] : dirs8)
		{
			const int nx = cur.x + dx;
			const int ny = cur.y + dy;
			if (nx < 0 || nx >= W || ny < 0 || ny >= H) continue;
			if (visited[ny * W + nx]) continue;
			if (!isTraversable(nx, ny)) continue;

			visited[ny * W + nx] = true;
			bfsQueue.push(int3(nx, ny, 0));

			if (targetSet.count(int3(nx, ny, 0)) && --remaining == 0)
				break; // all targets found — early exit
		}
	}

	logGlobal->info("RMG verifyConnectivity: BFS done — %d target(s) unreachable", remaining);

	if (remaining == 0)
	{
		logGlobal->info("RMG verifyConnectivity: ALL PASSED (%d towns + %d resources reachable)",
			nTowns, nResources);
		return;
	}

	// Report the first unreachable target and throw to trigger regeneration.
	for (int i = 1; i < nTowns; ++i)
	{
		const int3 & pos = towns[i];
		if (!visited[pos.y * W + pos.x])
		{
			logGlobal->error("RMG verifyConnectivity: FAIL — town at (%d,%d,0) unreachable from seed town (%d,%d,0)",
				pos.x, pos.y, seed.x, seed.y);
			throw rmgException(boost::str(boost::format(
				"Connectivity check failed: town at (%d,%d,0) is not reachable from the starting town")
				% pos.x % pos.y));
		}
	}
	for (const auto & [pos, typeName] : resources)
	{
		if (!visited[pos.y * W + pos.x])
		{
			logGlobal->error("RMG verifyConnectivity: FAIL — %s at (%d,%d,0) unreachable from seed town (%d,%d,0)",
				typeName, pos.x, pos.y, seed.x, seed.y);
			throw rmgException(boost::str(boost::format(
				"Connectivity check failed: %s at (%d,%d,0) is not reachable from the starting town")
				% typeName % pos.x % pos.y));
		}
	}
	// Fallback: seed town itself is isolated (no traversable neighbours).
	logGlobal->error("RMG verifyConnectivity: FAIL — seed town at (%d,%d,0) is a dead end", seed.x, seed.y);
	throw rmgException(boost::str(boost::format(
		"Connectivity check failed: seed town at (%d,%d,0) has no traversable exit")
		% seed.x % seed.y));
}

void CMapGenerator::addWaterTreasuresInfo()
{
	if (!getZoneWater())
		return;

	//add treasures on water
	for (const auto& treasureInfo : getConfig().waterTreasure)
	{
		getZoneWater()->addTreasureInfo(treasureInfo);
	}
}

void CMapGenerator::fillZones()
{
	addWaterTreasuresInfo();

	logGlobal->info("Started filling zones");

	size_t numZones = map->getZones().size();

	//we need info about all town types to evaluate dwellings and pandoras with creatures properly
	//place main town in the middle

	Load::Progress::setupStepsTill(numZones, 50);
	for (const auto& it : map->getZones())
	{
		it.second->initFreeTiles();
		it.second->initModificators();
		Progress::Progress::step();
	}

	std::vector<std::shared_ptr<Zone>> treasureZones;

	TModificators allJobs;
	for (auto& it : map->getZones())
	{
		allJobs.splice(allJobs.end(), it.second->getModificators());
	}

	Load::Progress::setupStepsTill(allJobs.size(), 240);

	if (config.singleThread) //No thread pool, just queue with deterministic order
	{
		while (!allJobs.empty())
		{
			for (auto it = allJobs.begin(); it != allJobs.end();)
			{
				if ((*it)->isReady())
				{
					auto jobCopy = *it;
					jobCopy->run();
					Progress::Progress::step(); //Update progress bar
					allJobs.erase(it);
					break; //Restart from the first job
				}
				else
				{
					++it;
				}
			}
		}
	}
	else
	{
		tbb::task_group pool;

		while (!allJobs.empty())
		{
			for (auto it = allJobs.begin(); it != allJobs.end();)
			{
				if ((*it)->isFinished())
				{
					it = allJobs.erase(it);
					Progress::Progress::step();
				}
				else if ((*it)->isReady())
				{
					auto jobCopy = *it;
					pool.run([this, jobCopy]() -> void
						{
							jobCopy->run();
							Progress::Progress::step(); //Update progress bar
						}
					);
					it = allJobs.erase(it);
				}
				else
				{
					++it;
				}
			}
		}

		//Wait for all the tasks
		pool.wait();
	}

	for (const auto& it : map->getZones())
	{
		if (it.second->getType() == ETemplateZoneType::TREASURE)
			treasureZones.push_back(it.second);
	}

	//find place for Grail
	if (treasureZones.empty())
	{
		for (const auto& it : map->getZones())
			if (it.second->getType() != ETemplateZoneType::WATER)
				treasureZones.push_back(it.second);
	}
	auto grailZone = *RandomGeneratorUtil::nextItem(treasureZones, *rand);

	map->getMap(this).grailPos = *RandomGeneratorUtil::nextItem(grailZone->freePaths()->getTiles(), *rand);
	map->getMap(this).reindexObjects();

	logGlobal->info("Zones filled successfully");

	Load::Progress::set(250);
}

void CMapGenerator::addHeaderInfo()
{
	auto& m = map->getMap(this);
	m.version = EMapFormat::VCMI;
	m.width = mapGenOptions.getWidth();
	m.height = mapGenOptions.getHeight();
	m.mapLayers.clear();
	for(int i = 0; i < mapGenOptions.getLevels(); i++)
	{
		if(i == 0)
			m.mapLayers.push_back(MapLayerId::SURFACE);
		else if(i == 1)
			m.mapLayers.push_back(MapLayerId::UNDERGROUND);
		else
			m.mapLayers.push_back(MapLayerId::UNKNOWN); //TODO: multilevel support
	}
	m.name.appendLocalString(EMetaText::GENERAL_TXT, 740);
	m.description = getMapDescription();
	m.difficulty = EMapDifficulty::NORMAL;
	addPlayerInfo();
	m.waterMap = (mapGenOptions.getWaterContent() != EWaterContent::EWaterContent::NONE);
	m.banWaterContent();
	m.overrideGameSettings(mapGenOptions.getMapTemplate()->getMapSettings());

	for (const auto & spell : mapGenOptions.getMapTemplate()->getBannedSpells())
		m.allowedSpells.erase(spell);

	for (const auto & artifact : mapGenOptions.getMapTemplate()->getBannedArtifacts())
		m.allowedArtifact.erase(artifact);

	for (const auto & skill : mapGenOptions.getMapTemplate()->getBannedSkills())
		m.allowedAbilities.erase(skill);

	for (const auto & hero : mapGenOptions.getMapTemplate()->getBannedHeroes())
		m.allowedHeroes.erase(hero);

	for (const auto & spell : mapGenOptions.getMapTemplate()->getEnabledSpells())
		m.allowedSpells.insert(spell);

	for (const auto & artifact : mapGenOptions.getMapTemplate()->getEnabledArtifacts())
		m.allowedArtifact.insert(artifact);

	for (const auto & skill : mapGenOptions.getMapTemplate()->getEnabledSkills())
		m.allowedAbilities.insert(skill);

	for (const auto & hero : mapGenOptions.getMapTemplate()->getEnabledHeroes())
		m.allowedHeroes.insert(hero);
}

int CMapGenerator::getNextMonlithIndex()
{
	while (true)
	{
		if (monolithIndex >= LIBRARY->objtypeh->knownSubObjects(Obj::MONOLITH_TWO_WAY).size())
			throw rmgException(boost::str(boost::format("There is no Monolith Two Way with index %d available!") % monolithIndex));
		else
		{
			//Skip modded Monoliths which can't beplaced on every terrain
			auto templates = LIBRARY->objtypeh->getHandlerFor(Obj::MONOLITH_TWO_WAY, monolithIndex)->getTemplates();
			if (templates.empty() || !templates[0]->canBePlacedAtAnyTerrain())
			{
				monolithIndex++;
			}
			else
			{
				return monolithIndex++;
			}
		}
	}
}

std::shared_ptr<CZonePlacer> CMapGenerator::getZonePlacer() const
{
	return placer;
}

const std::vector<ArtifactID> & CMapGenerator::getAllPossibleQuestArtifacts() const
{
	return questArtifacts;
}

const std::vector<HeroTypeID> CMapGenerator::getAllPossibleHeroes() const
{
	auto isWaterMap = map->getMap(this).isWaterMap();
	//Skip heroes that were banned, including the ones placed in prisons
	std::vector<HeroTypeID> ret;

	for (HeroTypeID hero : map->getMap(this).allowedHeroes)
	{
		auto * h = dynamic_cast<const CHero*>(LIBRARY->heroTypes()->getById(hero));
		if(h->onlyOnWaterMap && !isWaterMap)
			continue;

		if(h->onlyOnMapWithoutWater && isWaterMap)
			continue;

		bool heroUsedAsStarting = false;
		for (auto const & player : map->getMapGenOptions().getPlayersSettings())
		{
			if (player.second.getStartingHero() == hero)
			{
				heroUsedAsStarting = true;
				break;
			}
		}

		if (heroUsedAsStarting)
			continue;

		ret.push_back(hero);
	}
	return ret;
}

void CMapGenerator::banQuestArt(const ArtifactID & id)
{
	map->getMap(this).allowedArtifact.erase(id);
}

void CMapGenerator::unbanQuestArt(const ArtifactID & id)
{
	map->getMap(this).allowedArtifact.insert(id);
}

Zone * CMapGenerator::getZoneWater() const
{
	for(auto & z : map->getZones())
		if(z.second->getType() == ETemplateZoneType::WATER)
			return z.second.get();
	return nullptr;
}

VCMI_LIB_NAMESPACE_END
