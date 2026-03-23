/*
 * ESerializationVersion.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

/// This enumeration controls save compatibility support.
/// - 'MINIMAL' represents the oldest supported version counter. A saved game can be loaded if its version is at least 'MINIMAL'.
/// - 'CURRENT' represents the current save version. Saved games are created using the 'CURRENT' version.
///
/// To make a save-breaking change:
/// - change 'MINIMAL' to a value higher than 'CURRENT'
/// - remove all keys in enumeration between 'MINIMAL' and 'CURRENT' as well as all their usage (will be detected by compiler)
/// - change 'CURRENT' to 'CURRENT = MINIMAL'
///
/// To make a non-breaking change:
/// - add new enumeration value before 'CURRENT'
/// - change 'CURRENT' to 'CURRENT = NEW_TEST_KEY'.
///
/// To check for version in serialize() call use form
/// if (h.hasFeature(Handler::Version::NEW_TEST_KEY))
///     h & newKey; // loading/saving save of a new version
/// else
///     newKey = saneDefaultValue; // loading of old save
enum class ESerializationVersion : int32_t
{
	NONE = 0,

	RELEASE_160 = 873,
	MINIMAL = RELEASE_160,

	MAP_HEADER_DISPOSED_HEROES, // map header contains disposed heroes list
	NO_RAW_POINTERS_IN_SERIALIZER, // large rework that removed all non-owning pointers from serializer
	STACK_INSTANCE_EXPERIENCE_FIX, // stack experience is stored as total, not as average
	STACK_INSTANCE_ARMY_FIX, // remove serialization of army that owns stack instance
	STORE_UID_COUNTER_IN_CMAP,  // fix crash caused by conflicting instanceName after loading game
	REWARDABLE_EXTENSIONS, // new functionality for rewardable objects
	FLAGGABLE_BONUS_SYSTEM_NODE, // flaggable objects now contain bonus system node
	RANDOMIZATION_REWORK, // random rolls logic has been moved to server
	CUSTOM_BONUS_ICONS, // support for custom icons in bonuses
	SERVER_STATISTICS, // statistics now only saved on server
	OPPOSITE_SIDE_LIMITER_OWNER, // opposite side limiter no longer stores owner in itself
	UNIVERSITY_CONFIG, // town university is configurable
	CAMPAIGN_BONUSES, // new format for scenario bonuses in campaigns
	BONUS_HIDDEN, // hidden bonus
	MORE_MAP_LAYERS, // more map layers
	CONFIGURABLE_RESOURCES, // configurable resources
	CUSTOM_NAMES, // custom names
	BATTLE_ONLY, // battle only mode
	CAMPAIGN_VIDEO, // second video for prolog/epilog in campaigns
	HOTA_MAP_STACK_COUNT, // support Hota 1.7 stack count feature
	HOTA_MAP_FORMAT_EXTENSIONS, // support multiple Hota 1.7 map format features
	SPELL_RESEARCH_IMPROVEMENTS, // support counting past spell rerolls
	NAME_MAP_LAYERS, // name map layers
	HOTA_MAP_FORMAT_EXTENSIONS_2, // more Hota 1.7 map format features
	TIMER_MOVEMENT_POINTS, // movement points for timer
	DISABLE_TACTICS, // disable tactics
	REWARDABLE_EXTENSIONS_2, // movement points limiter for rewardables
	BONUS_TRIGGER, // bonus that allows triggered effects in combat
	CAMPAIGN_HERO_CAP, // per-campaign hero cap override for roguelike campaigns
	ROGUELIKE_START_SCREEN, // roguelike start screen: difficulty/faction/hero chosen before lobby
	ROGUELIKE_CONTENT_SEEDS, // per-stage content seed separate from template seed, enables retry with same layout but fresh map
	ROGUELIKE_SKILL_LEVELUP_FLAG, // CampaignBonusSecondarySkill::isLevelUp distinguishes upgrade vs. new-skill bonus
	ROGUELIKE_FIXED_HERO_ARMY, // CampaignState::roguelikeFixedArmy locks hero native army counts across stages
	ROGUELIKE_LIVES_SYSTEM, // CampaignState::roguelikeLives tracks remaining lives in roguelike campaigns
	ROGUELIKE_MORALE_LUCK,  // CampaignBonusMorale / CampaignBonusLuck added to variant (indices 15/16)
	ROGUELIKE_DUAL_SPELL,   // CampaignBonusSpell::spell2 optional second spell in a single bonus card
	ROGUELIKE_DOMINANCE_VICTORY, // CampaignState::quickDominanceVictory flag for the quick-dominance win condition
	ROGUELIKE_CREATURE_GROWTH,   // CampaignBonusCreatureGrowth added to variant (index 17)
	ROGUELIKE_INCOME_PERCENT,    // CampaignBonusIncomePercent added to variant (index 18); INCOME_GOLD/WOODORE/RARE bonus types
	ROGUELIKE_CITY_HALL_LIMIT,   // CampaignState::roguelikeStartingTownObjectID; City Hall/Capitol forbidden in non-starting towns
	ROGUELIKE_TOWN_CREATURES,    // CampaignBonusTownCreatures added to variant (index 21); TOWN_CREATURES bonus type
	ROGUELIKE_INCOME_DECIPCT,    // Income percent fields now stored as deci-percent (15 = 1.5%); divide by 1000 instead of 100
	ROGUELIKE_EXTRA_HERO_BONUSES, // EXTRA_HERO_FIXED_CHOICE, EXTRA_HERO_PRIMARY_SKILL, EXTRA_HERO_SECONDARY_SKILL
	ROGUELIKE_AI_INTEL_BONUSES,  // REVEAL_AI_RANGE, REVEAL_AI_STATS added to variant (indices 27/28)
	ROGUELIKE_MOVEMENT_CAP,     // CampaignBonusMovementCap added to variant (index 29); MOVEMENT_CAP bonus type
	ROGUELIKE_AUTO_ADVENTURE_ADJUST, // CampaignState::autoAdventureWinAdjust per-difficulty dynamic win-rate offsets
	ROGUELIKE_EXTRA_HERO_SPELL, // CampaignBonusExtraHeroSpell added to variant (index 27); EXTRA_HERO_SPELL bonus type
	ROGUELIKE_STAGE_RULES, // per-stage random rules (player debuffs / AI buffs) from stage 10 onward
	ROGUELIKE_BOSS_STAGE, // CampaignState::roguelikeBossType field for final boss stage
	ROGUELIKE_EXTRA_HERO_MOVEMENT, // CampaignBonusExtraHeroMovement added to variant (index 31); extra hero inherits main hero movement bonuses
	ROGUELIKE_CREATURE_STAT_BUFFS, // CampaignBonusCreatureDefBuff (index 32) + CampaignBonusCreatureAtkBuff (index 33)
	ROGUELIKE_AUTO_ADVENTURE_CHECKBOX, // CampaignState::autoAdventureCheckbox — auto-adventure as a toggle instead of a button
	ROGUELIKE_EXTRA_HERO_BUILD_BONUSES, // EXTRA_HERO_EXTRA_BUILD (index 34) + EXTRA_HERO_RECRUIT_DISCOUNT (index 35)
	ROGUELIKE_AFFINITY_WEIGHTS, // per-category affinity weights for self-reinforcing bonus sub-option probabilities
	ROGUELIKE_DOUBLING_BONUSES, // 7 new doubling bonus types (indices 36–42): DOUBLE_PRIMARY_SKILL through DOUBLE_INCOME
	ROGUELIKE_RETREAT_RECOVERY, // CampaignBonusRetreatRecovery (index 43); hero recovers 50% move/mana on same-day re-hire after surrender/escape
	HERO_FATIGUE_AND_HIRE_COST, // PlayerState::heroHiresThisDay for escalating recruitment costs; hero battle fatigue via ONE_DAY bonuses
	ROGUELIKE_EXTRA_REWARD_GROUPS, // CampaignBonusExtraRewardGroups (index 44); stage after next gets extra opening reward groups
	ROGUELIKE_BUILTIN_RULES, // CampaignState::builtInRule + builtInRuleCandidates; campaign-wide global rules
	ROGUELIKE_CAMPAIGN_LOBBY_SAVE, // StartInfo::campaignLobbyState flag for saving/loading campaign lobby (bonus selection) state
	ROGUELIKE_EXTRA_REWARD_DELAY, // CampaignBonusExtraRewardGroups::delayStages — bonus applies N+2 stages later instead of N+1
	ROGUELIKE_EXTRA_HERO_TYPE, // CGameState::roguelikeExtraHeroType serialized for save/load creature-rule enforcement
	ROGUELIKE_MONDAY_GOLD_RESERVE, // CampaignBonusMondayGoldReserve (index 47); +X% current gold on Monday, capped by town count
	DAILY_EVENTS, // EDailyEventType in NewTurn + CGameState for roguelike daily events
	ROGUELIKE_COMPLETION_TICKET, // CampaignState::roguelikeTickets — 2 instant-win tickets per campaign
	ROGUELIKE_PROMOTED_STAGE_RULES, // CampaignState::promotedStageRules — temp stage rules promoted to permanent
	FIRST_WEEK_EVENTS, // First-week daily events + AI behavior restriction tracking fields
	ROGUELIKE_SPELL_SPECIALTY_ENHANCE, // CampaignBonusSpellSpecialty (index 49); enhance hero spell specialty bonus
	ROGUELIKE_SKILL_SPECIALTY_ENHANCE, // CampaignBonusSkillSpecialty (index 50); enhance hero secondary skill specialty bonus
	ROGUELIKE_BALLISTA_SPECIALTY_ENHANCE, // CampaignBonusBallistaSpecialty (index 51); enhance ballista stats for ballista specialists
	ROGUELIKE_PROMOTED_RULE_TIER_CHOICES, // CampaignState::promotedRuleTierChoices — player tier/creature choices made when promoting stage rules
	ROGUELIKE_REFRESH_BONUSES, // refresh pool for opening reward rerolls; originalGroupCount + groupRarities in CampaignTravel; refreshCost fields in LobbySetCampaignBonus

	RELEASE_170 = HOTA_MAP_STACK_COUNT,
	CURRENT = ROGUELIKE_REFRESH_BONUSES,
};

static_assert(ESerializationVersion::MINIMAL <= ESerializationVersion::CURRENT, "Invalid serialization version definition!");
