/*
* Settings.cpp, part of VCMI engine
*
* Authors: listed in file AUTHORS in main folder
*
* License: GNU General Public License v2.0 or later
* Full text of license available in license.txt file, in main folder
*
*/
#include "StdInc.h"
#include <limits>

#include "Settings.h"

#include "../../../lib/constants/StringConstants.h"
#include "../../../lib/mapObjectConstructors/AObjectTypeHandler.h"
#include "../../../lib/mapObjectConstructors/CObjectClassesHandler.h"
#include "../../../lib/mapObjects/MapObjects.h"
#include "../../../lib/modding/CModHandler.h"
#include "../../../lib/GameLibrary.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/json/JsonUtils.h"

namespace NK2AI
{
	Settings::Settings(int difficultyLevel, bool isRoguelike):
		maxRoamingHeroes(8),
		heroKillTurnLimit(0),
		maxRoamingHeroesPerTown(0),
		mainHeroTurnDistanceLimit(10),
		scoutHeroTurnDistanceLimit(5),
		threatTurnDistanceLimit(5),
		maxGoldPressure(0.3f),
		retreatThresholdRelative(0.3),
		retreatThresholdAbsolute(10000),
		safeAttackRatio(1.1),
		safeAttackRatioVsAI(1.3),
		maxArmyLossTargetVsAI(0.5),
		maxPass(10),
		maxPriorityPass(10),
		pathfinderBucketsCount(1),
		pathfinderBucketSize(32),
		allowObjectGraph(true),
		useOneWayMonoliths(false),
		useTroopsFromGarrisons(false),
		updateHitmapOnTileReveal(false),
		openMap(true),
		useFuzzy(false)
	{
		const std::string & difficultyName = GameConstants::DIFFICULTY_NAMES[difficultyLevel];
		const std::string configFile = isRoguelike
			? "config/ai/nk2ai/nk2ai-roguelike-settings"
			: "config/ai/nk2ai/nk2ai-settings";
		const JsonNode & rootNode = JsonUtils::assembleFromFiles(configFile);
		const JsonNode & node = rootNode[difficultyName];

		maxRoamingHeroes = node["maxRoamingHeroes"].Integer();
		maxRoamingHeroesPerTown = node["maxRoamingHeroesPerTown"].Integer();
		mainHeroTurnDistanceLimit = node["mainHeroTurnDistanceLimit"].Integer();
		scoutHeroTurnDistanceLimit = node["scoutHeroTurnDistanceLimit"].Integer();
		maxPass = node["maxPass"].Integer();
		maxPriorityPass = node["maxPriorityPass"].Integer();
		pathfinderBucketsCount = node["pathfinderBucketsCount"].Integer();
		pathfinderBucketSize = node["pathfinderBucketSize"].Integer();
		maxGoldPressure = node["maxGoldPressure"].Float();
		retreatThresholdRelative = node["retreatThresholdRelative"].Float();
		retreatThresholdAbsolute = node["retreatThresholdAbsolute"].Float();
		maxArmyLossTarget = node["maxArmyLossTarget"].Float();
		safeAttackRatio = node["safeAttackRatio"].Float();
		safeAttackRatioVsAI = node["safeAttackRatioVsAI"].isNull() ? safeAttackRatio + 0.2f : node["safeAttackRatioVsAI"].Float();
		maxArmyLossTargetVsAI = node["maxArmyLossTargetVsAI"].isNull() ? maxArmyLossTarget * 0.8f : node["maxArmyLossTargetVsAI"].Float();
		heroKillTurnLimit = static_cast<int>(node["heroKillTurnLimit"].Integer());
		allowObjectGraph = node["allowObjectGraph"].Bool();
		updateHitmapOnTileReveal = node["updateHitmapOnTileReveal"].Bool();
		openMap = node["openMap"].Bool();
		useFuzzy = node["useFuzzy"].Bool();
		useTroopsFromGarrisons = node["useTroopsFromGarrisons"].Bool();
		useOneWayMonoliths = node["useOneWayMonoliths"].Bool();
	}
}
