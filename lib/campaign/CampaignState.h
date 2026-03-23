/*
 * CampaignState.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>

#include "CampaignBonus.h"
#include "CampaignRegions.h"
#include "CampaignScenarioPrologEpilog.h"

#include "../filesystem/ResourcePath.h"
#include "../gameState/HighScore.h"
#include "../serializer/Serializeable.h"
#include "../texts/TextLocalizationContainer.h"

VCMI_LIB_NAMESPACE_BEGIN

enum class RoguelikeBossType : uint8_t
{
	SHADOW_LORD,
	COUNCIL_OF_LORDS,
	DARK_MIRROR,
	CRUCIBLE,
	DRAGON_SIEGE,
	COUNT
};

DLL_LINKAGE std::string getBossDisplayName(RoguelikeBossType boss);
DLL_LINKAGE std::string getBossDescription(RoguelikeBossType boss);
DLL_LINKAGE std::string getBossMechanicsText(RoguelikeBossType boss);

enum class RoguelikeStageRuleType : uint8_t
{
	BAN_EARTH_AIR_MAGIC,
	BAN_FIRE_WATER_MAGIC,
	BAN_EARTH_WATER_MAGIC,
	BAN_EARTH_FIRE_MAGIC,
	BAN_WATER_AIR_MAGIC,
	BAN_FIRE_AIR_MAGIC,
	SPELL_COST_TRIPLE,
	SPELL_DAMAGE_QUARTERED,
	MAX_SPELL_LEVEL_2,
	MANA_REGEN_HALVED,

	MORALE_PENALTY,
	LUCK_PENALTY,
	NO_FLEE_NO_SURRENDER,
	CREATURES_SPEED_MINUS_2,

	GOLD_INCOME_HALVED,
	BUILDING_COST_DOUBLED,
	RESOURCE_INCOME_HALVED,
	CREATURE_GROWTH_HALVED,

	KNOWLEDGE_CAP_2,
	SPELL_POWER_CAP_2,
	ATTACK_CAP_3,
	DEFENSE_CAP_3,
	XP_GAIN_HALVED,
	SIGHT_RADIUS_REDUCED,
	MOVEMENT_REDUCED,

	NULLIFY_ARTIFACTS,

	AI_DOUBLE_ARMY,
	AI_DOUBLE_EXPERIENCE,
	AI_EXTRA_GROWTH,
	AI_FULL_VISION,
	AI_INCOME_DOUBLED,
	AI_DOUBLE_RESOURCE,
	AI_MOVEMENT_INCREASED,
	AI_SPELL_POWER_INCREASED,
	AI_KNOWLEDGE_INCREASED,
	AI_ATTACK_INCREASED,
	AI_DEFENSE_INCREASED,
	AI_EXTRA_ARTIFACT,

	HERO_FATIGUE_TRIPLED,
	RANDOM_TIER_STATS_HALVED,
	STARTING_ARMY_HALVED,
	TOWN_CREATURE_COUNT_HALVED,

	MOVEMENT_CAP_2500,
	AI_CREATURES_SPEED_PLUS_2,
	MOST_BUFFED_TIER_GROWTH_HALVED,
	NEUTRAL_CREATURE_TIER_UPGRADE,
	STARTING_RESOURCE_ZEROED,

	ATK_DEF_HALVED,
	POWER_KNOWLEDGE_HALVED,

	NEUTRAL_CREATURES_EMPOWERED,
	GOLD_ZERO_CITYHALL_NO_CAPITOL,
	WALL_DAMAGE_ASYMMETRY,

	RANGED_DAMAGE_REDUCED,
	MELEE_SPEED_BONUS,

	AI_FULL_MANA_REGEN,
	AI_FATIGUE_REDUCED,

	LOW_TIER_STATS_REDUCED,
	SMALL_STACK_PRAYER,
	FLYING_LUCK_BONUS,

	AI_FLEE_WILLINGNESS,
	MARKET_BUILDING_COSTLY,
	NEUTRAL_POWER_REDUCED,
	AI_DAILY_EXPERIENCE,
	AI_TIER2_STATS_BUFFED,
	AI_TIER3_STATS_BUFFED,
	AI_LUCK_INCREASED,
	EXTRA_RETALIATION_ALL,
	ENCHANTER_ON_RECRUIT,
	AI_TIER4_SPEED_BUFFED,

	COUNT
};

DLL_LINKAGE std::string getStageRuleDisplayText(RoguelikeStageRuleType rule);
DLL_LINKAGE std::string getStageRuleNegativeText(RoguelikeStageRuleType rule);

enum class RoguelikeBuiltInRuleType : uint8_t
{
	QUARTER_GOLD_MINE_BONUS,          // 1: Starting gold 1/4, +2000g per any mine capture
	HALF_MOVEMENT_BATTLE_BONUS,       // 2: Movement halved, +1000 per battle
	FIXED_INCOME_4000,                // 3: Fixed 4000g/day, Monday Gold Reserve still applies
	AIR_EARTH_MAGIC_DOUBLE_DAMAGE,    // 4: Adv Air+Earth + random Tome, own troops take 50% more damage
	BUILDING_COST_RECRUITMENT,        // 5: Fewer starting-town buildings = cheaper recruitment
	BARRACKS_ONLY,                    // 6: Only barracks buildings, town creature +50%
	THIRD_MOVEMENT_DIMENSION_DOOR,    // 7: Movement 1/3, Dimension Door (1/3 cost), 2x skill reward rate
	DOMINANCE_LIVES_NO_WALLS,         // 8: Dominance +1 life, wall damage x2, growth -25%
	SINGLE_SLOT_DOUBLE_GROWTH,        // 9: Single army slot, +50% growth, +50% creature stats
	PORTAL_ARMY_LOSS_TOWN_PORTAL,     // 10: Portal -15% army, Town Portal (1/3 cost) + Basic Earth Magic
	DOUBLE_INCOME_NO_EARLY_GROWTH,    // 11: Double gold income, zero growth for first week
	AUTO_CAPTURE_ZONE_MINES,          // 12: Capture town = capture mines, resources 0, income +30%
	NEUTRAL_BLESSED_DOUBLE_HP,        // 13: Neutrals: permanent prayer, tier+1, 50% artifact drop
	DOUBLE_SPELL_HALF_CREATURE_DMG,   // 14: Spell damage +80%, creature damage /2, random spell orb
	FLY_SPELL_LATE_NO_GROWTH,         // 15: Fly (1/3 cost) + Basic Air Magic, zero growth after week 2
	HERO_CAP_2_EXTRA_HERO,            // 16: Hero cap 2, extra hero + Basic Learning
	TOWN_COUNT_GROWTH_SCALING,        // 17: Growth -40% base, +40% per additional town
	FIRE_MAGIC_ONLY,                  // 18: Fire magic + spellbook + Knowledge +2, other schools disabled
	WATER_MAGIC_ONLY,                 // 19: Water magic + spellbook + Knowledge +2, other schools disabled
	ATK_DEF_DOUBLED_SP_KN_HALVED,     // 20: Campaign ATK/DEF bonuses doubled, SP/KN total /2, double ATK/DEF x2 cap
	NO_RANGED_SPEED_BONUS,            // 21: No ranged creatures, speed +2, attacks block retaliation
	RANGED_ONLY_ARCHERY,              // 22: Ranged creatures only, Basic Archery + Golden Bow
	AZURE_DRAGON_ONLY,                // 23: Start with 1 Azure Dragon, normal recruitment/growth
	OBELISK_SIGHT_MOVEMENT_CAP,       // 24: Obelisk vicinity revealed, daily movement cap 1500
	NO_DWELLING_PREREQUISITES,        // 25: Dwellings require no prerequisite buildings, T5-7 growth +50%
	STARTING_TIER7_DWELLING,          // 26: Starting town has T7 dwelling pre-built, T5-7 recruit cost -30%
	HERO_EXP_BONUS_30,                // 27: Hero experience +30% (opening bonuses + in-game), beginner-friendly
	COUNT
};

DLL_LINKAGE std::string getBuiltInRuleShortText(RoguelikeBuiltInRuleType rule);
DLL_LINKAGE std::string getBuiltInRuleDisplayText(RoguelikeBuiltInRuleType rule);

struct StartInfo;
class CGHeroInstance;
class CBinaryReader;
class CInputStream;
class CMap;
class CMapHeader;
class CMapInfo;
class JsonNode;
class IGameInfoCallback;

class DLL_LINKAGE CampaignHeader : public boost::noncopyable
{
	friend class CampaignHandler;
	friend class Campaign;

	// Campaign editor
	friend class CampaignEditor;
	friend class CampaignProperties;
	friend class ScenarioProperties;

	CampaignVersion version = CampaignVersion::NONE;
	CampaignRegions campaignRegions;
	MetaString name;
	MetaString description;
	MetaString author;
	MetaString authorContact;
	MetaString campaignVersion;
	std::time_t creationDateTime;
	AudioPath music;
	std::string filename;
	std::string modName;
	std::string encoding;
	ImagePath loadingBackground;
	ImagePath videoRim;
	VideoPath introVideo;
	VideoPath outroVideo;

	HeroTypeID yogWizardID;
	HeroTypeID gemSorceressID;

	int numberOfScenarios = 0;
	bool difficultyChosenByPlayer = false;
	bool restrictGarrisonsAI = false;
	bool roguelikeMode = false;
	int maxHeroesOnMapOverride = -1; // -1 means use global gameConfig setting

	TextContainerRegistrable textContainer;
public:
	bool playerSelectedDifficulty() const;
	bool isRoguelikeMode() const;
	CampaignVersion getFormat() const;

	std::string getDescriptionTranslated() const;
	std::string getNameTranslated() const;
	std::string getAuthor() const;
	std::string getAuthorContact() const;
	std::string getCampaignVersion() const;
	time_t getCreationDateTime() const;
	std::string getFilename() const;
	std::string getModName() const;
	std::string getEncoding() const;
	AudioPath getMusic() const;
	ImagePath getLoadingBackground() const;
	ImagePath getVideoRim() const;
	VideoPath getIntroVideo() const;
	VideoPath getOutroVideo() const;

	HeroTypeID getYogWizardID() const;
	HeroTypeID getGemSorceressID() const;
	bool restrictedGarrisonsForAI() const;
	int getMaxHeroesOnMapOverride() const;

	const CampaignRegions & getRegions() const;
	TextContainerRegistrable & getTexts();

	template <typename Handler> void serialize(Handler &h)
	{
		h & version;
		h & campaignRegions;
		h & numberOfScenarios;
		h & name;
		h & description;
		h & author;
		h & authorContact;
		h & campaignVersion;
		h & creationDateTime;
		h & difficultyChosenByPlayer;
		if(h.hasFeature(Handler::Version::CAMPAIGN_HERO_CAP))
			h & roguelikeMode;
		else
			roguelikeMode = false;
		if (h.hasFeature(Handler::Version::CAMPAIGN_BONUSES))
			h & restrictGarrisonsAI;
		h & filename;
		h & modName;
		h & music;
		h & encoding;
		h & textContainer;
		h & loadingBackground;
		h & videoRim;
		h & introVideo;
		h & outroVideo;
		if (h.hasFeature(Handler::Version::CAMPAIGN_BONUSES))
		{
			h & yogWizardID;
			h & gemSorceressID;
		}
		if (h.hasFeature(Handler::Version::CAMPAIGN_HERO_CAP))
			h & maxHeroesOnMapOverride;
		else
			maxHeroesOnMapOverride = -1;
	}
};

struct DLL_LINKAGE CampaignTravel
{
	struct DLL_LINKAGE WhatHeroKeeps
	{
		bool experience = false;
		bool primarySkills = false;
		bool secondarySkills = false;
		bool spells = false;
		bool artifacts = false;

		template <typename Handler> void serialize(Handler &h)
		{
			h & experience;
			h & primarySkills;
			h & secondarySkills;
			h & spells;
			h & artifacts;
		}
	};

	std::set<CreatureID> monstersKeptByHero;
	std::set<ArtifactID> artifactsKeptByHero;
	std::vector<CampaignBonus> bonusesToChoose;

	int originalGroupCount = 0; // how many groups are "real" selections (rest are refresh pool)
	std::vector<int8_t> groupRarities; // rarity per group (original + refresh pool)

	WhatHeroKeeps whatHeroKeeps;
	CampaignStartOptions startOptions = CampaignStartOptions::NONE; //1 - start bonus, 2 - traveling hero, 3 - hero options
	PlayerColor playerColor = PlayerColor::NEUTRAL; //only for startOptions == 1

	template <typename Handler> void serialize(Handler &h)
	{
		h & whatHeroKeeps;
		h & monstersKeptByHero;
		h & artifactsKeptByHero;
		h & startOptions;
		h & playerColor;
		if (h.hasFeature(Handler::Version::CAMPAIGN_BONUSES))
		{
			h & bonusesToChoose;
		}
		if (h.hasFeature(Handler::Version::ROGUELIKE_REFRESH_BONUSES))
		{
			h & originalGroupCount;
			h & groupRarities;
		}
		else
		{
			struct OldBonus{
				CampaignBonusType type = {};
				int32_t info1 = 0;
				int32_t info2 = 0;
				int32_t info3 = 0;

				void serialize(Handler &h)
				{
					h & type;
					h & info1;
					h & info2;
					h & info3;
				}
			};

			std::vector<OldBonus> oldBonuses;
			h & oldBonuses;
		}
	}
};

struct DLL_LINKAGE CampaignScenario
{
	std::string mapName; //*.h3m
	MetaString scenarioName; //from header
	std::set<CampaignScenarioID> preconditionRegions; //what we need to conquer to conquer this one (stored as bitfield in h3c)
	ui8 regionColor = 0;
	ui8 difficulty = 0;

	MetaString regionText;
	CampaignScenarioPrologEpilog prolog;
	CampaignScenarioPrologEpilog epilog;

	CampaignTravel travelOptions;

	void loadPreconditionRegions(ui32 regions);
	bool isNotVoid() const;

	template <typename Handler> void serialize(Handler &h)
	{
		h & mapName;
		h & scenarioName;
		h & preconditionRegions;
		h & regionColor;
		h & difficulty;
		h & regionText;
		h & prolog;
		h & epilog;
		h & travelOptions;
	}
};

/// Class that represents loaded campaign information
class DLL_LINKAGE Campaign : public CampaignHeader, public Serializeable
{
	friend class CampaignHandler;

	// Campaign editor
	friend class CampaignEditor;
	friend class CampaignProperties;
	friend class ScenarioProperties;

	std::map<CampaignScenarioID, CampaignScenario> scenarios;

public:
	const CampaignScenario & scenario(CampaignScenarioID which) const;
	std::set<CampaignScenarioID> allScenarios() const;
	int scenariosCount() const;

	void overrideCampaign();
	void overrideCampaignScenarios();

	template <typename Handler> void serialize(Handler &h)
	{
		h & static_cast<CampaignHeader&>(*this);
		h & scenarios;
	}
};

/// Class that represent campaign that is being played at
/// Contains campaign itself as well as current state of the campaign
class DLL_LINKAGE CampaignState : public Campaign
{
	friend class CampaignHandler;

	// Campaign editor
	friend class CampaignEditor;
	friend class CampaignProperties;
	friend class ScenarioProperties;

	using ScenarioPoolType = std::vector<JsonNode>;
	using CampaignPoolType = std::map<CampaignScenarioID, ScenarioPoolType>;
	using GlobalPoolType = std::map<HeroTypeID, JsonNode>;

	/// List of all maps completed by player, in order of their completion
	std::vector<CampaignScenarioID> mapsConquered;

	/// List of previously loaded campaign maps, to prevent translation of transferred hero names getting lost after their original map has been completed
	std::map<CampaignScenarioID, TextContainerRegistrable> mapTranslations;

	std::map<CampaignScenarioID, std::vector<uint8_t> > mapPieces; //binary h3ms, scenario number -> map data
	std::map<CampaignScenarioID, ui8> chosenCampaignBonuses;
	std::map<CampaignScenarioID, std::vector<ui8>> chosenCampaignBonusesGroups;
	std::map<CampaignScenarioID, ui8> selectedScenarioDifficulty;
	std::map<CampaignScenarioID, int32_t> stageSeeds;
	/// Per-stage content seed — determines map object placement. Re-rolled on ABANDON so
	/// retrying gives a fresh map layout while keeping the same template (from stageSeed).
	std::map<CampaignScenarioID, int32_t> stageContentSeeds;
	std::vector<CampaignBonus> persistentBonuses;
	std::vector<FactionID> draftFactionChoices;
	std::map<FactionID, std::vector<HeroTypeID>> draftHeroChoicesByFaction;
	bool draftLocked = false;
	FactionID lockedFaction = FactionID::RANDOM;
	HeroTypeID lockedHero = HeroTypeID::RANDOM;
	std::optional<CampaignScenarioID> currentMap;

	/// Heroes from specific scenario, ordered by descending strength
	CampaignPoolType scenarioHeroPool;

	/// Pool of heroes currently reserved for usage in campaign
	GlobalPoolType globalHeroPool;

	/// Difficulty chosen in the roguelike start screen (0-4). -1 means not set (legacy saves).
	/// Controls stage-0 bonus rarity and is synced to si->difficulty before game start.
	int8_t roguelikeStartDifficulty = -1;

	/// Fixed hero starting army for roguelike campaigns.
	/// Recorded from initArmy on the first stage; restored at the start of each
	/// subsequent stage so the base creature counts are identical every stage
	/// before campaign bonuses (MONSTER, EXCLUDE_CREATURE, etc.) are applied.
	std::map<HeroTypeID, std::vector<std::pair<CreatureID, int32_t>>> roguelikeFixedArmy;

	/// ObjectInstanceID (raw int32) of the human player's starting town in a roguelike scenario.
	/// Set during initTowns(); used to identify which town gets full City Hall/Capitol income
	/// and which captured towns are subject to the income cap (Town Hall level = 1000/day).
	/// -1 means not yet assigned (new game) or loaded from a pre-feature save.
	int32_t roguelikeStartingTownObjectID = -1;

	/// Boss type for the final stage (stage 20) of roguelike campaigns.
	/// Determined at campaign creation from stageSeeds[0] % 5.
	RoguelikeBossType roguelikeBossType = RoguelikeBossType::SHADOW_LORD;

	/// Lives remaining in roguelike campaigns. Starts at 5. Each defeat (ABANDON_STAGE)
	/// decrements it. When it reaches 0 the campaign is over (total defeat).
	int roguelikeLives = 5;

	/// Completion tickets for roguelike campaigns. Starts at 2. Using one instantly
	/// wins the current stage (same as DEV WIN). Cannot be used on boss stages.
	int roguelikeTickets = 2;

	/// Quick Dominance Victory: if true, the player wins when their strongest hero+army
	/// strength exceeds 125% of the strongest AI army strength, checked each turn after day 14.
	bool quickDominanceVictory = false;

	/// Auto Adventure checkbox: when true, clicking Start automatically attempts an
	/// auto-adventure probability roll first. On failure the game starts normally
	/// for manual play (no life spent).
	bool autoAdventureCheckbox = true;

	/// Per-difficulty offset applied to base auto-adventure win chance.
	/// Indices 0..4 correspond to Pawn..King. Positive = easier, negative = harder.
	std::array<int, 5> autoAdventureWinAdjust = {0, 0, 0, 0, 0};

	/// Transient flag (not serialized). True while an AUTO_ADVENTURE_INGAME cheat-win
	/// is in flight, so visitPlayerEndsGame can skip the manual-victory bonus.
	bool autoAdventureInProgress = false;

	/// Transient flag (not serialized). True while a USE_COMPLETION_TICKET cheat-win
	/// is in flight, so visitPlayerEndsGame can spend the ticket on both server and client.
	bool completionTicketInProgress = false;

	/// Per-stage random rules (player debuffs / AI buffs). Generated deterministically
	/// from stageSeed so they persist across retries. Stages 1-5: 1 rule, 6-10: 2 rules, 11+: 3 rules.
	/// Internal indices are 0-based (display = internal + 1).
	mutable std::map<CampaignScenarioID, std::vector<RoguelikeStageRuleType>> stageRules;

	/// Per-category affinity weights for self-reinforcing bonus sub-option probabilities.
	/// Outer key: affinity category (0=PRIMARY_SKILL, 1=CREATURE_GROWTH, 2=TOWN_CREATURES, 3=CREATURE_STAT_BUFF, 4=CREATURE).
	/// Inner key: sub-option ID (stat index 0-3 for primary skills, tier 1-7 for tier-based categories, CreatureID for CREATURE).
	/// Missing entries default to AFFINITY_BASE (100).
	std::map<int, std::map<int, int>> roguelikeAffinityWeights;

	/// Built-in rule for the entire roguelike campaign. Selected by the player
	/// from 3 candidates at Stage 1, persists for the entire campaign.
	/// Applied AFTER all campaign bonuses and stage rules (last settlement).
	std::optional<RoguelikeBuiltInRuleType> builtInRule;

	/// Three candidates generated from stageSeeds[0] at campaign creation.
	std::vector<RoguelikeBuiltInRuleType> builtInRuleCandidates;

	/// Stage rules promoted to permanent by the player after each stage completion.
	/// Applied before per-stage temp rules but after earlier promoted rules (FIFO).
	std::vector<RoguelikeStageRuleType> promotedStageRules;

	/// Tier or creature choices made when promoting stage rules that require a selection.
	/// Key = promoted rule type, Value = tier (1-7) or creature index chosen by player.
	std::map<RoguelikeStageRuleType, int> promotedRuleTierChoices;

	/// Resources spent on refresh rerolls during opening reward selection.
	/// Subtracted from starting resources when campaign bonuses are applied.
	int32_t refreshCostGold = 0;
	int32_t refreshCostOre = 0;
	int32_t refreshCostWood = 0;
	int64_t refreshCostExp = 0;

	/// Whether the player has already made the promote/skip choice for the current stage.
	/// Reset to false when advancing to a new stage.
	bool stageRulePromotionDone = false;

	/// Lazily-built merge of promotedStageRules + per-stage generated rules.
	/// Invalidated when promotedStageRules changes.
	mutable std::map<CampaignScenarioID, std::vector<RoguelikeStageRuleType>> mergedStageRules;

	/// Cache for roguelike stage map headers — rebuilt lazily, not serialized.
	/// Avoids running the full RMG every time the lobby queries map info for a stage.
	/// Uses shared_ptr so that forward-declaring CMapHeader here is safe (deleter is type-erased).
	mutable std::map<CampaignScenarioID, std::shared_ptr<CMapHeader>> cachedRoguelikeMapHeaders;

public:
	CampaignState() = default;

	/// Returns last completed scenario, if any
	std::optional<CampaignScenarioID> lastScenario() const;

	std::optional<CampaignScenarioID> currentScenario() const;
	std::set<CampaignScenarioID> conqueredScenarios() const;

	/// Returns bonus selected for specific scenario
	std::optional<CampaignBonus> getBonus(CampaignScenarioID which) const;
	std::vector<CampaignBonus> getBonuses(CampaignScenarioID which) const;

	/// Returns index of selected bonus for specified scenario
	std::optional<ui8> getBonusID(CampaignScenarioID which) const;
	std::vector<ui8> getBonusIDs(CampaignScenarioID which) const;

	/// Returns true if selected scenario can be selected and started by player
	bool isAvailable(CampaignScenarioID whichScenario) const;

	/// Returns true if selected scenario has been already completed by player
	bool isConquered(CampaignScenarioID whichScenario) const;

	/// Returns true if all available scenarios have been completed and campaign is finished
	bool isCampaignFinished() const;

	std::unique_ptr<CMap> getMap(CampaignScenarioID scenarioId, IGameInfoCallback * cb);
	std::unique_ptr<CMapHeader> getMapHeader(CampaignScenarioID scenarioId) const;
	std::shared_ptr<CMapInfo> getMapInfo(CampaignScenarioID scenarioId) const;

	void setCurrentMap(CampaignScenarioID which);
	void setCurrentMapBonus(ui8 which);
	void setCurrentMapBonuses(const std::vector<ui8> & which);
	/// Applies chosen heroes to EXTRA_HERO_FIXED_CHOICE bonuses in bonusesToChoose (called when client sends selection).
	void applyExtraHeroFixedChoices(CampaignScenarioID mapId, const std::map<int, HeroTypeID> & choices);
	/// Applies chosen creatures to DOUBLE_CREATURE_STACK bonuses in bonusesToChoose (called when client sends selection).
	void applyExtraCreatureChoices(CampaignScenarioID mapId, const std::map<int, CreatureID> & choices);
	/// Applies chosen tiers to tier-based doubling bonuses (DOUBLE_CREATURE_GROWTH / DOUBLE_TOWN_CREATURES / DOUBLE_CREATURE_BUFF).
	void applyExtraTierChoices(CampaignScenarioID mapId, const std::map<int, int32_t> & choices);
	void setCurrentMapAsConquered(std::vector<CGHeroInstance*> heroes);
	void addPersistentBonus(const CampaignBonus & bonus);
	/// Permanently removes the persistent bonus at the given index (used for army overflow discard).
	void removePersistentBonus(int index);
	const std::vector<CampaignBonus> & getPersistentBonuses() const;
	bool isRoguelikeCampaign() const;
	void setDraftChoice(FactionID faction, HeroTypeID hero);
	bool isDraftLocked() const;
	int8_t getRoguelikeStartDifficulty() const;
	void setRoguelikeStartDifficulty(int8_t d);
	FactionID getLockedFaction() const;
	HeroTypeID getLockedHero() const;
	const std::vector<FactionID> & getDraftFactionChoices();
	const std::vector<HeroTypeID> & getDraftHeroChoices(FactionID faction);
	void recordScenarioDifficulty(CampaignScenarioID scenario, ui8 difficulty);
	std::optional<ui8> getScenarioDifficulty(CampaignScenarioID scenario) const;

	bool hasFixedHeroArmy(HeroTypeID heroId) const;
	const std::vector<std::pair<CreatureID, int32_t>> & getFixedHeroArmy(HeroTypeID heroId) const;
	void setFixedHeroArmy(HeroTypeID heroId, std::vector<std::pair<CreatureID, int32_t>> army);
	void clearFixedHeroArmies() { roguelikeFixedArmy.clear(); }

	RoguelikeBossType getRoguelikeBossType() const { return roguelikeBossType; }
	void setRoguelikeBossType(RoguelikeBossType t) { roguelikeBossType = t; }
	static bool isBossStage(CampaignScenarioID id) { return id.getNum() == 20; }

	int getRoguelikeLives() const { return roguelikeLives; }
	void spendRoguelikeLife() { if(roguelikeLives > 0) --roguelikeLives; }
	void gainRoguelikeLife(int cap = 5) { if(roguelikeLives < cap) ++roguelikeLives; }
	bool roguelikeDefeated() const { return isRoguelikeCampaign() && roguelikeLives <= 0; }
	int getRoguelikeTickets() const { return roguelikeTickets; }
	void spendRoguelikeTicket() { if(roguelikeTickets > 0) --roguelikeTickets; }
	void gainRoguelikeTicket() { if(roguelikeTickets < 2) ++roguelikeTickets; }
	bool hasRoguelikeTickets() const { return roguelikeTickets > 0; }
	int32_t getRoguelikeStartingTownObjectID() const { return roguelikeStartingTownObjectID; }
	void setRoguelikeStartingTownObjectID(int32_t id) { roguelikeStartingTownObjectID = id; }
	bool getQuickDominanceVictory() const { return quickDominanceVictory; }
	void setQuickDominanceVictory(bool val) { quickDominanceVictory = val; }
	bool getAutoAdventureCheckbox() const { return autoAdventureCheckbox; }
	void setAutoAdventureCheckbox(bool val) { autoAdventureCheckbox = val; }

	/// Returns the effective auto-adventure win chance for the given difficulty (0..4),
	/// combining the base rate with the persistent per-difficulty adjustment, clamped to [5, 95].
	int getAutoAdventureWinChance(int difficulty) const;
	/// Player won manually at the given difficulty: boost difficulties 0..D by scaled amounts.
	void onManualVictory(int difficulty);
	/// Player won via auto-adventure at the given difficulty: penalize that difficulty only.
	void onAutoAdventureVictory(int difficulty);
	/// Player abandoned or lost in-game at the given difficulty: penalize difficulties 0..D.
	void onAbandonOrLoss(int difficulty);

	bool isAutoAdventureInProgress() const { return autoAdventureInProgress; }
	void setAutoAdventureInProgress(bool v) { autoAdventureInProgress = v; }
	bool isCompletionTicketInProgress() const { return completionTicketInProgress; }
	void setCompletionTicketInProgress(bool v) { completionTicketInProgress = v; }

	std::optional<RoguelikeBuiltInRuleType> getBuiltInRule() const { return builtInRule; }
	void setBuiltInRule(RoguelikeBuiltInRuleType rule) { builtInRule = rule; }
	bool hasBuiltInRule(RoguelikeBuiltInRuleType rule) const { return builtInRule && *builtInRule == rule; }
	const std::vector<RoguelikeBuiltInRuleType> & getBuiltInRuleCandidates() const { return builtInRuleCandidates; }
	void generateBuiltInRuleCandidates();

	void promoteStageRule(RoguelikeStageRuleType rule);
	void skipStageRulePromotion();
	bool isStageRulePromotionDone() const { return stageRulePromotionDone; }
	const std::vector<RoguelikeStageRuleType> & getPromotedStageRules() const { return promotedStageRules; }
	bool hasPromotedStageRule(RoguelikeStageRuleType rule) const;
	void setPromotedRuleTierChoice(RoguelikeStageRuleType rule, int choice);
	int getPromotedRuleTierChoice(RoguelikeStageRuleType rule) const;
	bool hasPromotedRuleTierChoice(RoguelikeStageRuleType rule) const;
	/// Returns raw per-stage generated rules WITHOUT promoted rules merged in.
	const std::vector<RoguelikeStageRuleType> & getRawStageRules(CampaignScenarioID scenario) const;

	void setRefreshCosts(int32_t gold, int32_t ore, int32_t wood, int64_t exp);
	int32_t getRefreshCostGold() const { return refreshCostGold; }
	int32_t getRefreshCostOre() const { return refreshCostOre; }
	int32_t getRefreshCostWood() const { return refreshCostWood; }
	int64_t getRefreshCostExp() const { return refreshCostExp; }

	/// Generates additional refresh pool groups and appends them to bonusesToChoose
	/// for the given scenario. Called as fallback when pre-generated pool is exhausted.
	/// If requestedRarity >= 0, all generated groups will have that rarity.
	void appendRefreshGroups(CampaignScenarioID scenarioId, int count, int8_t requestedRarity = -1);

	/// Returns the affinity weight for a given category + sub-option, or the default base weight.
	int getAffinityWeight(int category, int subOption) const;
	/// Returns the full affinity weights map (for diagnostic logging).
	const std::map<int, std::map<int, int>> & getAffinityWeights() const { return roguelikeAffinityWeights; }
	/// Updates affinity weights based on which bonuses were offered vs chosen on the completed stage.
	void updateAffinityWeights(CampaignScenarioID mapId);
	/// Pre-seeds affinity weights based on hero's creature specialty (called once at campaign start).
	void initAffinityFromHeroSpecialty();

	int32_t getOrCreateStageSeed(CampaignScenarioID scenario);
	int32_t getOrCreateStageContentSeed(CampaignScenarioID scenario);
	const std::vector<RoguelikeStageRuleType> & getStageRules(CampaignScenarioID scenario) const;
	void generateAllStageRules() const;
	/// Returns the creature tier (1-7) that is nerfed for the given stage when
	/// RANDOM_TIER_STATS_HALVED is active. Deterministic from stageSeed.
	int getNerfedCreatureTier(CampaignScenarioID scenario) const;
	/// Returns the creature tier (1-7) with the most accumulated growth bonuses
	/// from persistent campaign bonuses. Falls back to seed-based random on tie.
	int getMostBuffedGrowthTier(CampaignScenarioID scenario) const;
	/// Returns the resource type that is zeroed for the given stage when
	/// STARTING_RESOURCE_ZEROED is active. Deterministic from stageSeed.
	EGameResID getZeroedResourceType(CampaignScenarioID scenario) const;
	/// Re-rolls the content seed for the given stage. Call on ABANDON so the next
	/// attempt generates a fresh map while using the same template and levels.
	void refreshStageSeed(CampaignScenarioID scenario);
	void refreshStageContentSeed(CampaignScenarioID scenario);

	/// Returns list of heroes that must be reserved for campaign and can only be used for hero placeholders
	std::set<HeroTypeID> getReservedHeroes() const;

	/// Returns strongest hero from specified scenario, or null if none found
	std::shared_ptr<CGHeroInstance> strongestHero(CampaignScenarioID scenarioId, const PlayerColor & owner) const;

	/// Returns heroes that can be instantiated as hero placeholders by power
	const std::vector<JsonNode> & getHeroesByPower(CampaignScenarioID scenarioId) const;

	/// Returns hero for instantiation as placeholder by type
	/// May return empty JsonNode if such hero was not found
	const JsonNode & getHeroByType(HeroTypeID heroID) const;

	JsonNode crossoverSerialize(CGHeroInstance * hero) const;
	std::shared_ptr<CGHeroInstance> crossoverDeserialize(const JsonNode & node, CMap * map) const;

	std::string campaignSet;

	std::vector<HighScoreParameter> highscoreParameters;

	template <typename Handler> void serialize(Handler &h)
	{
		h & static_cast<Campaign&>(*this);
		h & scenarioHeroPool;
		h & globalHeroPool;
		h & mapPieces;
		h & mapsConquered;
		h & currentMap;
		h & chosenCampaignBonuses;
		if(h.hasFeature(Handler::Version::CAMPAIGN_HERO_CAP))
		{
			h & chosenCampaignBonusesGroups;
			h & selectedScenarioDifficulty;
			h & stageSeeds;
			if(h.hasFeature(Handler::Version::ROGUELIKE_CONTENT_SEEDS))
				h & stageContentSeeds;
			h & persistentBonuses;
			h & draftFactionChoices;
			h & draftHeroChoicesByFaction;
			h & draftLocked;
			h & lockedFaction;
			h & lockedHero;
		}
		h & campaignSet;
		h & mapTranslations;
		h & highscoreParameters;
		if(h.hasFeature(Handler::Version::ROGUELIKE_START_SCREEN))
			h & roguelikeStartDifficulty;
		else
			roguelikeStartDifficulty = -1;
		if(h.hasFeature(Handler::Version::ROGUELIKE_FIXED_HERO_ARMY))
			h & roguelikeFixedArmy;
		if(h.hasFeature(Handler::Version::ROGUELIKE_LIVES_SYSTEM))
			h & roguelikeLives;
		else
			roguelikeLives = 5;
		if(h.hasFeature(Handler::Version::ROGUELIKE_DOMINANCE_VICTORY))
			h & quickDominanceVictory;
		else
			quickDominanceVictory = false;
		if(h.hasFeature(Handler::Version::ROGUELIKE_CITY_HALL_LIMIT))
			h & roguelikeStartingTownObjectID;
		else
			roguelikeStartingTownObjectID = -1;
		if(h.hasFeature(Handler::Version::ROGUELIKE_AUTO_ADVENTURE_ADJUST))
			h & autoAdventureWinAdjust;
		else
			autoAdventureWinAdjust = {0, 0, 0, 0, 0};
		if(h.hasFeature(Handler::Version::ROGUELIKE_STAGE_RULES))
			h & stageRules;
		if(h.hasFeature(Handler::Version::ROGUELIKE_BOSS_STAGE))
			h & roguelikeBossType;
		else if(!h.saving)
			roguelikeBossType = RoguelikeBossType::SHADOW_LORD;
		if(h.hasFeature(Handler::Version::ROGUELIKE_AUTO_ADVENTURE_CHECKBOX))
			h & autoAdventureCheckbox;
		else
			autoAdventureCheckbox = true;
		if(h.hasFeature(Handler::Version::ROGUELIKE_AFFINITY_WEIGHTS))
			h & roguelikeAffinityWeights;
		if(h.hasFeature(Handler::Version::ROGUELIKE_BUILTIN_RULES))
		{
			h & builtInRule;
			h & builtInRuleCandidates;
		}
		if(h.hasFeature(Handler::Version::ROGUELIKE_COMPLETION_TICKET))
			h & roguelikeTickets;
		else
			roguelikeTickets = 2;
		if(h.hasFeature(Handler::Version::ROGUELIKE_PROMOTED_STAGE_RULES))
		{
			h & promotedStageRules;
			h & stageRulePromotionDone;
		}
		if(h.hasFeature(Handler::Version::ROGUELIKE_PROMOTED_RULE_TIER_CHOICES))
			h & promotedRuleTierChoices;
		if(h.hasFeature(Handler::Version::ROGUELIKE_REFRESH_BONUSES))
		{
			h & refreshCostGold;
			h & refreshCostOre;
			h & refreshCostWood;
			h & refreshCostExp;
		}
	}
};

VCMI_LIB_NAMESPACE_END
