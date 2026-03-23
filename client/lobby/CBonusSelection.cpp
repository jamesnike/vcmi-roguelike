/*
 * CBonusSelection.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "CBonusSelection.h"

#include <vcmi/spells/Spell.h>
#include <vcmi/spells/Service.h>

#include "CSelectionBase.h"
#include "ExtraOptionsTab.h"

#include "../CPlayerInterface.h"
#include "../CServerHandler.h"
#include "../../lib/callback/CCallback.h"
#include "../mainmenu/CMainMenu.h"
#include "../mainmenu/CPrologEpilogVideo.h"
#include "../media/IMusicPlayer.h"
#include "../widgets/CComponent.h"
#include "../widgets/Buttons.h"
#include "../widgets/CComponentHolder.h"
#include "../widgets/GraphicalPrimitiveCanvas.h"
#include "../widgets/Images.h"
#include "../widgets/MiscWidgets.h"
#include "../widgets/ObjectLists.h"
#include "../widgets/TextControls.h"
#include "../widgets/VideoWidget.h"
#include "../windows/GUIClasses.h"
#include "../windows/InfoWindows.h"
#include "../windows/CHeroOverview.h"
#include "../windows/CCreatureWindow.h"
#include "../render/IImage.h"
#include "../render/IRenderHandler.h"
#include "../render/CAnimation.h"
#include "../render/Canvas.h"
#include "../render/CanvasImage.h"
#include "../render/Colors.h"
#include "../render/Graphics.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../gui/Shortcut.h"
#include "../gui/WindowHandler.h"
#include "../adventureMap/AdventureMapInterface.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/constants/NumericConstants.h"
#include "../../lib/CCreatureHandler.h"
#include "../../lib/CSkillHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/StartInfo.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/networkPacks/PacksForLobby.h"
#include "../../lib/entities/artifact/CArtifact.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CFaction.h"
#include "../../lib/entities/faction/CTown.h"
#include "../../lib/entities/faction/CTownHandler.h"
#include "../../lib/entities/hero/CHero.h"
#include "../../lib/entities/hero/CHeroClass.h"
#include "../../lib/entities/hero/CHeroHandler.h"
#include "../../lib/mapObjects/army/CCreatureSet.h"
#include "../../lib/mapObjects/army/CStackInstance.h"
#include "../../lib/entities/ResourceTypeHandler.h"
#include "../widgets/Slider.h"
#include "../../lib/spells/CSpellHandler.h"
#include "../../lib/CRandomGenerator.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapping/CMapHeader.h"
#include "../../lib/mapping/CMapInfo.h"
#include "../../lib/mapping/CMapService.h"
#include "../../lib/texts/CGeneralTextHandler.h"
#include "mapping/MapFormatSettings.h"

// ─────────────────────────────────────────────────────────────────────────────
// Refresh reroll: conflict detection for pre-generated bonus groups
// ─────────────────────────────────────────────────────────────────────────────

static const std::set<CampaignBonusType> ONCE_PER_CAMPAIGN_TYPES = {
	CampaignBonusType::MORALE,
	CampaignBonusType::LUCK,
	CampaignBonusType::EXTRA_HERO,
	CampaignBonusType::MOVEMENT_CAP,
	CampaignBonusType::RETREAT_RECOVERY,
	CampaignBonusType::REVEAL_AI_RANGE,
	CampaignBonusType::REVEAL_AI_STATS,
	CampaignBonusType::DOUBLE_HERO_EXP,
	CampaignBonusType::EXTRA_HERO_EXP,
	CampaignBonusType::EXTRA_HERO_BUILD,
	CampaignBonusType::EXTRA_HERO_FIXED_CHOICE,
	CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL,
	CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL,
	CampaignBonusType::EXTRA_HERO_SPELL,
	CampaignBonusType::EXTRA_HERO_MOVEMENT,
};

static bool hasConflictWithSelections(
	const CampaignBonus & bonus,
	const std::vector<CampaignBonus> & selectedList,
	const std::vector<CampaignBonus> & persistentBonuses)
{
	const auto type = bonus.getType();

	if(ONCE_PER_CAMPAIGN_TYPES.count(type))
	{
		for(const auto & sel : selectedList)
			if(sel.getType() == type)
				return true;
		for(const auto & pb : persistentBonuses)
			if(pb.getType() == type)
				return true;
	}

	if(type == CampaignBonusType::ARTIFACT)
	{
		const auto & v = bonus.getValue<CampaignBonusArtifact>();
		for(const auto & sel : selectedList)
			if(sel.getType() == CampaignBonusType::ARTIFACT && sel.getValue<CampaignBonusArtifact>().artifact == v.artifact)
				return true;
		for(const auto & pb : persistentBonuses)
			if(pb.getType() == CampaignBonusType::ARTIFACT && pb.getValue<CampaignBonusArtifact>().artifact == v.artifact)
				return true;
	}

	if(type == CampaignBonusType::CREATURE_UPGRADE)
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureUpgrade>();
		for(const auto & sel : selectedList)
			if(sel.getType() == CampaignBonusType::CREATURE_UPGRADE && sel.getValue<CampaignBonusCreatureUpgrade>().fromCreature == v.fromCreature)
				return true;
		for(const auto & pb : persistentBonuses)
			if(pb.getType() == CampaignBonusType::CREATURE_UPGRADE && pb.getValue<CampaignBonusCreatureUpgrade>().fromCreature == v.fromCreature)
				return true;
	}

	return false;
}

static bool groupHasConflict(
	const std::vector<CampaignBonus> & allBonuses,
	size_t groupStartIdx,
	size_t optionsPerGroup,
	const std::vector<CampaignBonus> & selectedList,
	const std::vector<CampaignBonus> & persistentBonuses)
{
	const size_t end = std::min(groupStartIdx + optionsPerGroup, allBonuses.size());
	for(size_t i = groupStartIdx; i < end; ++i)
		if(hasConflictWithSelections(allBonuses[i], selectedList, persistentBonuses))
			return true;
	return false;
}

// ─────────────────────────────────────────────────────────────────────────────
// Refresh reroll: resource bank computation
// ─────────────────────────────────────────────────────────────────────────────

static constexpr int32_t REFRESH_COST_GOLD = 200;
static constexpr int32_t REFRESH_COST_ORE  = 2;
static constexpr int32_t REFRESH_COST_WOOD = 2;
static constexpr int64_t REFRESH_COST_EXP  = 100;

int32_t CBonusSelection::getAccumulatedGold() const
{
	int32_t total = 0;
	// Include persistent bonuses from all previous stages
	for(const auto & b : getCampaign()->getPersistentBonuses())
	{
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::GOLD)
				total += v.amount;
		}
	}
	// Include current stage selections
	const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
	for(size_t g = 0; g < selectedBonuses.size(); ++g)
	{
		if(selectedBonuses[g] < 0)
			continue;
		const auto idx = static_cast<size_t>(selectedBonuses[g]);
		if(idx >= bonuses.size())
			continue;
		const auto & b = bonuses[idx];
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::GOLD)
				total += v.amount;
		}
	}
	return total - refreshSpentGold - prevRefreshCostGold;
}

int32_t CBonusSelection::getAccumulatedOre() const
{
	int32_t total = 0;
	for(const auto & b : getCampaign()->getPersistentBonuses())
	{
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::ORE || v.resource.toEnum() == EGameResID::COMMON)
				total += v.amount;
		}
	}
	const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
	for(size_t g = 0; g < selectedBonuses.size(); ++g)
	{
		if(selectedBonuses[g] < 0)
			continue;
		const auto idx = static_cast<size_t>(selectedBonuses[g]);
		if(idx >= bonuses.size())
			continue;
		const auto & b = bonuses[idx];
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::ORE || v.resource.toEnum() == EGameResID::COMMON)
				total += v.amount;
		}
	}
	return total - refreshSpentOre - prevRefreshCostOre;
}

int32_t CBonusSelection::getAccumulatedWood() const
{
	int32_t total = 0;
	for(const auto & b : getCampaign()->getPersistentBonuses())
	{
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::WOOD || v.resource.toEnum() == EGameResID::COMMON)
				total += v.amount;
		}
	}
	const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
	for(size_t g = 0; g < selectedBonuses.size(); ++g)
	{
		if(selectedBonuses[g] < 0)
			continue;
		const auto idx = static_cast<size_t>(selectedBonuses[g]);
		if(idx >= bonuses.size())
			continue;
		const auto & b = bonuses[idx];
		if(b.getType() == CampaignBonusType::RESOURCE)
		{
			const auto & v = b.getValue<CampaignBonusStartingResources>();
			if(v.resource.toEnum() == EGameResID::WOOD || v.resource.toEnum() == EGameResID::COMMON)
				total += v.amount;
		}
	}
	return total - refreshSpentWood - prevRefreshCostWood;
}

int64_t CBonusSelection::getAccumulatedExp() const
{
	int64_t total = 0;
	for(const auto & b : getCampaign()->getPersistentBonuses())
	{
		if(b.getType() == CampaignBonusType::HERO_EXPERIENCE)
		{
			const auto & v = b.getValue<CampaignBonusHeroExperience>();
			total += static_cast<int64_t>(v.experience);
		}
	}
	const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
	for(size_t g = 0; g < selectedBonuses.size(); ++g)
	{
		if(selectedBonuses[g] < 0)
			continue;
		const auto idx = static_cast<size_t>(selectedBonuses[g]);
		if(idx >= bonuses.size())
			continue;
		const auto & b = bonuses[idx];
		if(b.getType() == CampaignBonusType::HERO_EXPERIENCE)
		{
			const auto & v = b.getValue<CampaignBonusHeroExperience>();
			total += static_cast<int64_t>(v.experience);
		}
	}
	return total - refreshSpentExp - prevRefreshCostExp;
}

void CBonusSelection::resetRefreshState()
{
	refreshSpentGold = 0;
	refreshSpentOre = 0;
	refreshSpentWood = 0;
	refreshSpentExp = 0;
	prevRefreshCostGold = getCampaign()->getRefreshCostGold();
	prevRefreshCostOre  = getCampaign()->getRefreshCostOre();
	prevRefreshCostWood = getCampaign()->getRefreshCostWood();
	prevRefreshCostExp  = getCampaign()->getRefreshCostExp();
	usedPoolGroups.clear();
	groupDisplayStart.clear();
}

// ─────────────────────────────────────────────────────────────────────────────
// Projection helper (file-scope) used by both CHeroCarryoverPanel and the
// DOUBLE_CREATURE_STACK creature picker in CBonusSelection::startMap().
// ─────────────────────────────────────────────────────────────────────────────

/// Combined army: hero type innate stacks + MONSTER bonuses,
/// with CREATURE_UPGRADE applied. Returns { creatureID, count } pairs.
/// If fixedArmy is provided (stage 2+), uses recorded counts; otherwise uses average of min/max.
static std::vector<std::pair<CreatureID, int>> projectArmy(
	const CHero * heroType, const std::vector<CampaignBonus> & bonuses,
	const std::vector<std::pair<CreatureID, int32_t>> * fixedArmy = nullptr)
{
	std::vector<CreatureID> order;
	std::map<CreatureID, int> armyMap;

	auto addCreature = [&](CreatureID cid, int amount)
	{
		if(!cid.hasValue()) return;
		const CCreature * cr = cid.toCreature();
		if(!cr || cr->warMachine != ArtifactID::NONE) return;
		if(!armyMap.count(cid)) order.push_back(cid);
		armyMap[cid] += amount;
	};

	if(fixedArmy)
	{
		for(const auto & [cid, count] : *fixedArmy)
			addCreature(cid, count);
	}
	else if(heroType)
	{
		for(const auto & stack : heroType->initialArmy)
			addCreature(stack.creature,
				static_cast<int>((stack.minAmount + stack.maxAmount + 1) / 2));
	}

	for(const auto & b : bonuses)
	{
		if(b.getType() != CampaignBonusType::MONSTER) continue;
		const auto & val = b.getValue<CampaignBonusCreatures>();
		addCreature(val.creature, val.amount);
	}

	for(const auto & b : bonuses)
	{
		if(b.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
		const auto & val = b.getValue<CampaignBonusCreatureUpgrade>();
		auto it = armyMap.find(val.fromCreature);
		if(it == armyMap.end()) continue;
		const int amount = it->second;
		armyMap.erase(it);
		order.erase(std::find(order.begin(), order.end(), val.fromCreature));
		addCreature(val.toCreature, amount);
	}

	for(const auto & b : bonuses)
	{
		if(b.getType() != CampaignBonusType::EXCLUDE_CREATURE) continue;
		const auto & val = b.getValue<CampaignBonusExcludeCreature>();
		auto it = armyMap.find(val.creature);
		if(it == armyMap.end()) continue;
		armyMap.erase(it);
		order.erase(std::find(order.begin(), order.end(), val.creature));
	}

	std::vector<std::pair<CreatureID, int>> result;
	result.reserve(order.size());
	for(const auto & cid : order)
		result.emplace_back(cid, armyMap.at(cid));
	return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// CHeroCarryoverPanel — shows the hero state projected from:
//   • The hero type's innate starting stats (army, secondary skills, spells)
//   • Accumulated persistent bonuses from all previously completed stages
// In-game gains are excluded because roguelike stages reset hero stats at start.
// ─────────────────────────────────────────────────────────────────────────────
class CHeroCarryoverPanel : public CIntObject
{
	std::vector<std::shared_ptr<CIntObject>> widgets; // keep children alive

public:
	static constexpr int W = 446;

public:
	/// livesCount >= 0: shows "Lives: X / 5" in the hero header (roguelike only).
	/// ticketCount >= 0: shows "Tickets: X / 2" below lives (roguelike only).
	/// winChance: current auto-adventure win chance (0-100); shown as hint when < 20.
	CHeroCarryoverPanel(const HeroTypeID & heroTypeID,
	                    const std::vector<CampaignBonus> & bonuses,
	                    const Point & topLeft,
	                    int livesCount = -1,
	                    int ticketCount = -1,
	                    int winChance = 100)
		: CIntObject(0, topLeft)
	{
		OBJECT_CONSTRUCTION;
		buildUI(heroTypeID, bonuses, livesCount, ticketCount, winChance);
	}

private:
	template<typename T>
	std::shared_ptr<T> keep(std::shared_ptr<T> w) { widgets.push_back(w); return w; }

	// ── Projection helpers ────────────────────────────────────────────────────

	/// Class initial primary skills + all PRIMARY_SKILL bonus accumulations.
	/// DOUBLE_PRIMARY_SKILL doubles the accumulated bonus portion for one skill.
	static std::array<int, 4> projectPrimarySkills(const CHero * heroType,
	                                                 const std::vector<CampaignBonus> & bonuses)
	{
		std::array<int, 4> vals = {0, 0, 0, 0};
		if(heroType && heroType->heroClass)
		{
			const auto & init = heroType->heroClass->primarySkillInitial;
			for(int i = 0; i < 4 && i < static_cast<int>(init.size()); ++i)
				vals[i] = init[i];
		}
		std::array<int, 4> bonusAccum = {0, 0, 0, 0};
		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::PRIMARY_SKILL) continue;
			const auto & val = b.getValue<CampaignBonusPrimarySkill>();
			for(int i = 0; i < 4; ++i)
				bonusAccum[i] += val.amounts[i];
		}
		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::DOUBLE_PRIMARY_SKILL) continue;
			const int skill = b.getValue<CampaignBonusDoublePrimarySkill>().skill;
			if(skill >= 0 && skill < 4)
				bonusAccum[skill] *= 2;
		}
		for(int i = 0; i < 4; ++i)
			vals[i] += bonusAccum[i];

		const auto & campSt = GAME->server().si->campState;
		if(campSt)
		{
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY))
				vals[3] += 2; // Knowledge +2
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY))
				vals[3] += 2; // Knowledge +2

			// Promoted stage rule primary skill bonuses
			if(campSt->hasPromotedStageRule(RoguelikeStageRuleType::MANA_REGEN_HALVED))
				vals[3] += 3; // Knowledge +3
			if(campSt->hasPromotedStageRule(RoguelikeStageRuleType::KNOWLEDGE_CAP_2))
				vals[0] += 2; // Attack +2
			if(campSt->hasPromotedStageRule(RoguelikeStageRuleType::SPELL_POWER_CAP_2))
				vals[3] += 2; // Knowledge +2
			if(campSt->hasPromotedStageRule(RoguelikeStageRuleType::SPELL_COST_TRIPLE))
				vals[3] = std::max(vals[3], 8); // Knowledge forced to 8
		}
		return vals;
	}

	/// Hero type initial secondary skills merged with SECONDARY_SKILL bonuses
	/// and built-in-rule granted skills.
	/// Higher mastery always wins for a given skill ID.
	static std::vector<std::pair<SecondarySkill, ui8>> projectSecondarySkills(
		const CHero * heroType, const std::vector<CampaignBonus> & bonuses)
	{
		std::map<SecondarySkill, ui8> skillMap;
		// Seed with hero type defaults.
		if(heroType)
			for(const auto & [skill, mastery] : heroType->secSkillsInit)
				if(skill != SecondarySkill::NONE && mastery > 0)
					skillMap[skill] = mastery;
		// Apply bonus skills (take highest mastery).
		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::SECONDARY_SKILL) continue;
			const auto & val = b.getValue<CampaignBonusSecondarySkill>();
			if(val.skill == SecondarySkill::NONE) continue;
			const ui8 mastery = static_cast<ui8>(std::clamp(val.mastery, 1, 3));
			skillMap[val.skill] = std::max(skillMap[val.skill], mastery);
		}
		// Inject skills granted by built-in campaign rules.
		const auto & campSt = GAME->server().si->campState;
		if(campSt)
		{
			auto injectSkill = [&](RoguelikeBuiltInRuleType rule, SecondarySkill skill, ui8 mastery) {
				if(campSt->hasBuiltInRule(rule))
					skillMap[skill] = std::max(skillMap[skill], mastery);
			};
			injectSkill(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO,         SecondarySkill::LEARNING,    1);
			injectSkill(RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL,  SecondarySkill::EARTH_MAGIC, 1);
			injectSkill(RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH,      SecondarySkill::AIR_MAGIC,   1);
			injectSkill(RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY,               SecondarySkill::FIRE_MAGIC,  1);
			injectSkill(RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY,              SecondarySkill::WATER_MAGIC, 1);
			injectSkill(RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE, SecondarySkill::AIR_MAGIC,   2);
			injectSkill(RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE, SecondarySkill::EARTH_MAGIC, 2);
			injectSkill(RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY,           SecondarySkill::ARCHERY,     1);
		}
		return std::vector<std::pair<SecondarySkill, ui8>>(skillMap.begin(), skillMap.end());
	}

	/// Combined spell list: hero type starting spells ∪ SPELL/SPELL_SCROLL bonuses.
	/// Returns { spellID } (deduplicated). Also returns whether a spellbook is present.
	static std::vector<SpellID> projectSpells(
		const CHero * heroType, const std::vector<CampaignBonus> & bonuses,
		bool & outHasSpellbook)
	{
		outHasSpellbook = heroType && heroType->haveSpellBook;
		std::set<SpellID> spellSet;

		// Hero type starting spells.
		if(heroType)
			for(const auto & sp : heroType->spells)
				spellSet.insert(sp);

		for(const auto & b : bonuses)
		{
			if(b.getType() == CampaignBonusType::ARTIFACT)
			{
				const auto & val = b.getValue<CampaignBonusArtifact>();
				if(val.artifact == ArtifactID::SPELLBOOK) outHasSpellbook = true;
			}
			if(b.getType() == CampaignBonusType::SPELL)
			{
				const auto & val = b.getValue<CampaignBonusSpell>();
				if(val.spell.hasValue()) spellSet.insert(val.spell);
				if(val.spell2 != SpellID::NONE && val.spell2.hasValue()) spellSet.insert(val.spell2);
			}
			if(b.getType() == CampaignBonusType::SPELL_SCROLL)
			{
				const auto & val = b.getValue<CampaignBonusSpellScroll>();
				if(val.spell.hasValue()) spellSet.insert(val.spell);
			}
		}

		// Inject spells granted by built-in campaign rules.
		const auto & campSt = GAME->server().si->campState;
		if(campSt)
		{
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR))
			{
				spellSet.insert(SpellID(8)); // Dimension Door
				outHasSpellbook = true;
			}
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH))
			{
				spellSet.insert(SpellID(6)); // Fly
				outHasSpellbook = true;
			}
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL))
			{
				spellSet.insert(SpellID(9)); // Town Portal
				outHasSpellbook = true;
			}

			// Promoted stage rule: SPELL_DAMAGE_QUARTERED → learn all Lv4-5 spells
			if(campSt->hasPromotedStageRule(RoguelikeStageRuleType::SPELL_DAMAGE_QUARTERED))
			{
				outHasSpellbook = true;
				for(const auto & spell : LIBRARY->spellh->objects)
					if(spell && spell->getLevel() >= 4 && spell->getLevel() <= 5
						&& !spell->isSpecial() && !spell->isCreatureAbility())
						spellSet.insert(spell->getId());
			}
		}

		return std::vector<SpellID>(spellSet.begin(), spellSet.end());
	}

	/// Total accumulated experience from HERO_EXPERIENCE bonuses → hero level.
	/// DOUBLE_HERO_EXP doubles the total accumulated experience.
	static uint32_t projectHeroLevel(const std::vector<CampaignBonus> & bonuses)
	{
		TExpType totalExp = 0;
		for(const auto & b : bonuses)
			if(b.getType() == CampaignBonusType::HERO_EXPERIENCE)
				totalExp += b.getValue<CampaignBonusHeroExperience>().experience;
		for(const auto & b : bonuses)
			if(b.getType() == CampaignBonusType::DOUBLE_HERO_EXP)
				totalExp *= 2;
		return (totalExp > 0) ? LIBRARY->heroh->level(totalExp) : 1;
	}

	/// Expand RESOURCE bonuses into individual resource amounts (COMMON→Wood+Ore, RARE→4 rare types).
	/// Returns ordered list of { resource frame index, display amount }.
	static std::vector<std::pair<int, int32_t>> projectResources(const std::vector<CampaignBonus> & bonuses)
	{
		// Accumulate per real resource type (indices 0-6 = Wood,Mercury,Ore,Sulfur,Crystal,Gems,Gold)
		std::array<int32_t, 7> amounts = {};
		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::RESOURCE) continue;
			const auto & val = b.getValue<CampaignBonusStartingResources>();
			switch(val.resource.toEnum())
			{
				case EGameResID::COMMON: // Wood & Ore
					amounts[GameResID(EGameResID::WOOD).getNum()] += val.amount;
					amounts[GameResID(EGameResID::ORE).getNum()]  += val.amount;
					break;
				case EGameResID::RARE:  // Mercury, Sulfur, Crystal, Gems
					amounts[GameResID(EGameResID::MERCURY).getNum()] += val.amount;
					amounts[GameResID(EGameResID::SULFUR).getNum()]  += val.amount;
					amounts[GameResID(EGameResID::CRYSTAL).getNum()] += val.amount;
					amounts[GameResID(EGameResID::GEMS).getNum()]    += val.amount;
					break;
				default:
				{
					const int idx = val.resource.getNum();
					if(idx >= 0 && idx < 7)
						amounts[idx] += val.amount;
					break;
				}
			}
		}
		// Emit non-zero entries in display order: Wood, Ore, Mercury, Sulfur, Crystal, Gems, Gold
		static constexpr std::array<int, 7> order = {0, 2, 1, 3, 4, 5, 6};
		std::vector<std::pair<int, int32_t>> result;
		for(const int idx : order)
			if(amounts[idx] > 0)
				result.emplace_back(idx, amounts[idx]);
		return result;
	}

	/// Non-spellbook artifacts from ARTIFACT bonuses and built-in rules.
	static std::vector<ArtifactID> projectArtifacts(const std::vector<CampaignBonus> & bonuses)
	{
		std::vector<ArtifactID> result;
		std::set<ArtifactID> seen;
		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::ARTIFACT) continue;
			const auto & val = b.getValue<CampaignBonusArtifact>();
			if(!val.artifact.hasValue()) continue; // mod artifact unavailable
			if(val.artifact == ArtifactID::SPELLBOOK) continue; // shown via spells section
			if(seen.count(val.artifact)) continue;
			seen.insert(val.artifact);
			result.push_back(val.artifact);
		}

		// Inject artifacts granted by built-in campaign rules.
		const auto & campSt = GAME->server().si->campState;
		if(campSt)
		{
			auto inject = [&](ArtifactID id) {
				if(!seen.count(id)) { seen.insert(id); result.push_back(id); }
			};

			const int scenarioNum = campSt->currentScenario().has_value()
				? campSt->currentScenario()->getNum() : 0;

			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY))
				inject(ArtifactID(86)); // Tome of Fire Magic
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY))
				inject(ArtifactID(88)); // Tome of Water Magic
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE))
			{
				CRandomGenerator tomeRng(scenarioNum * 7777);
				inject(tomeRng.nextInt(0, 1) == 0 ? ArtifactID(87) : ArtifactID(89));
			}
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::DOUBLE_SPELL_HALF_CREATURE_DMG))
			{
				static constexpr std::array<int, 4> SPELL_ORBS = {79, 80, 81, 82};
				CRandomGenerator orbRng(scenarioNum * 8888);
				inject(ArtifactID(SPELL_ORBS[orbRng.nextInt(0, 3)]));
			}
			if(campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY))
				inject(ArtifactID(91)); // Golden Bow
		}

		return result;
	}

	/// Buildings from BUILDING bonuses – returns { iconPath, buildingName } pairs.
	static std::vector<std::pair<std::string, std::string>> projectBuildings(
		const std::vector<CampaignBonus> & bonuses)
	{
		// Determine player faction to resolve building IDs and look up icons.
		FactionID faction;
		const auto & campState = GAME->server().si->campState;
		if(campState)
			faction = campState->getLockedFaction();
		// Fallback: derive from human playerInfo if locked faction unavailable.
		if(!faction.isValid())
		{
			for(const auto & elem : GAME->server().si->playerInfos)
				if(elem.second.isControlledByHuman())
				{ faction = elem.second.castle; break; }
		}
		if(!faction.isValid())
			return {};
		const auto * factionData = faction.toFaction();
		if(!factionData || !factionData->town)
			return {};

		std::vector<std::pair<std::string, std::string>> result;
		std::set<BuildingID> seen;

		for(const auto & b : bonuses)
		{
			if(b.getType() != CampaignBonusType::BUILDING) continue;
			const auto & val = b.getValue<CampaignBonusBuilding>();

			BuildingID buildID = val.buildingDecoded;
			if(val.buildingH3M.hasValue() && campState)
			{
				auto mapping = LIBRARY->mapFormat->getMapping(campState->getFormat());
				buildID = mapping.remapBuilding(faction, val.buildingH3M);
			}
			if(!buildID.hasValue() || seen.count(buildID)) continue;
			seen.insert(buildID);

			// Building icon from town structures (BO*.BMP campaign bonus image).
			std::string iconPath;
			for(const auto & ts : factionData->town->clientInfo.structures)
				if(ts->building && ts->building->bid == buildID)
				{ iconPath = ts->campaignBonus.getOriginalName(); break; }

			// Building name.
			std::string name;
			auto it = factionData->town->buildings.find(buildID);
			if(it != factionData->town->buildings.end() && it->second)
				name = it->second->getNameTranslated();

			result.emplace_back(iconPath, name);
		}
		return result;
	}

	static std::string creatureNameForTier(int tier)
	{
		FactionID fac;
		const auto & campState = GAME->server().si->campState;
		if(campState)
			fac = campState->getLockedFaction();
		if(fac.isValid())
		{
			const auto * f = fac.toFaction();
			int idx = tier - 1;
			if(f && f->town.get() && idx >= 0 && idx < static_cast<int>(f->town->creatures.size()) && !f->town->creatures[idx].empty())
				return f->town->creatures[idx][0].toCreature()->getNamePluralTranslated();
		}
		return "Tier " + std::to_string(tier);
	}

	// ── Section builders ──────────────────────────────────────────────────────

	void addSectionBg(int y, int H, const ColorRGBA & bg, const ColorRGBA & border)
	{
		keep(std::make_shared<TransparentFilledRectangle>(Rect(0, y, W, H), bg, border));
	}

	void addSectionTitle(int y, const std::string & title, const ColorRGBA & col = Colors::YELLOW)
	{
		keep(std::make_shared<CLabel>(5, y + 3, FONT_SMALL, ETextAlignment::TOPLEFT, col, title));
	}

	// ── Main UI builder ───────────────────────────────────────────────────────

	void buildUI(const HeroTypeID & heroTypeID, const std::vector<CampaignBonus> & bonuses,
	             int livesCount = -1, int ticketCount = -1, int winChance = 100)
	{
		const ColorRGBA BG     {  0,   0,   0, 180};
		const ColorRGBA BORDER {128, 100,  75, 255};

		const CHero * heroType = heroTypeID.isValid() ? heroTypeID.toHeroType() : nullptr;
		int y = 0;

		// ── 1. Hero header ────────────────────────────────────────────────────
		{
			const int H = (ticketCount >= 0) ? 76 : 72;
			addSectionBg(y, H, BG, BORDER);

			keep(std::make_shared<CAnimImage>(AnimationPath::builtin("PortraitsLarge"),
				heroType ? heroType->getIconIndex() : 0, 0, 5, y + 4));

			keep(std::make_shared<CLabel>(75, y + 8, FONT_MEDIUM, ETextAlignment::TOPLEFT,
				Colors::YELLOW,
				heroType ? heroType->getNameTranslated() : "Hero",
				W - 82));

			keep(std::make_shared<CLabel>(75, y + 30, FONT_SMALL, ETextAlignment::TOPLEFT,
				Colors::WHITE,
				(heroType && heroType->heroClass) ? heroType->heroClass->getNameTranslated() : "",
				W - 82));

			if(livesCount >= 0)
			{
				const std::string livesStr = "Lives: " + std::to_string(livesCount) + " / 5";
				const ColorRGBA livesColor = (livesCount <= 3)
					? ColorRGBA(255, 80, 80)
					: Colors::YELLOW;
				keep(std::make_shared<CLabel>(75, y + 48, FONT_SMALL, ETextAlignment::TOPLEFT,
					livesColor, livesStr, W - 82));

				if(ticketCount >= 0)
				{
					std::string ticketStr = "Tickets: " + std::to_string(ticketCount) + " / 2";
					const ColorRGBA ticketColor = (ticketCount <= 0)
						? ColorRGBA(255, 80, 80)
						: Colors::YELLOW;
					keep(std::make_shared<CLabel>(210, y + 48, FONT_SMALL, ETextAlignment::TOPLEFT,
						ticketColor, ticketStr, W - 220));
					keep(std::make_shared<CLabel>(75, y + 60, FONT_TINY, ETextAlignment::TOPLEFT,
						ColorRGBA(200, 200, 200), "Tickets unavailable when win chance < 20%", W - 82));
				}
			}
			else
			{
				keep(std::make_shared<CLabel>(75, y + 48, FONT_SMALL, ETextAlignment::TOPLEFT,
					Colors::YELLOW, "Carry-over state", W - 82));
			}

			y += H + 2;
		}

		// ── 2. Primary skills ─────────────────────────────────────────────────
		{
			const int H = 75;
			addSectionBg(y, H, BG, BORDER);
			addSectionTitle(y, "Primary Skills");

			const auto primVals = projectPrimarySkills(heroType, bonuses);
			const std::array<int, 4> frames = {0, 1, 2, 5}; // ATK DEF PWR KNW in PSKIL42
			const int slotW = W / 4;

			for(int i = 0; i < 4; ++i)
			{
				const int ix = i * slotW + (slotW - 42) / 2;
				const int iy = y + 18;
				keep(std::make_shared<CAnimImage>(AnimationPath::builtin("PSKIL42"), frames[i], 0, ix, iy));
				keep(std::make_shared<CLabel>(ix + 21, iy + 46, FONT_SMALL,
					ETextAlignment::CENTER, Colors::WHITE, std::to_string(primVals[i])));
			}
			y += H + 2;
		}

		// ── 3. Army (innate + bonus, merged) ──────────────────────────────────
		{
			const std::vector<std::pair<CreatureID, int32_t>> * fixedArmy = nullptr;
			const auto & campState = GAME->server().si->campState;
			if(campState && heroTypeID.isValid() && campState->hasFixedHeroArmy(heroTypeID))
				fixedArmy = &campState->getFixedHeroArmy(heroTypeID);
			auto army = projectArmy(heroType, bonuses, fixedArmy);
			if(campState && campState->hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
			{
				army.clear();
				int dragonCount = 1;
				for(const auto & b : bonuses)
				{
					if(b.getType() == CampaignBonusType::MONSTER)
					{
						const auto & m = b.getValue<CampaignBonusCreatures>();
						if(m.creature == CreatureID::AZURE_DRAGON)
							dragonCount += m.amount;
					}
				}
				army.emplace_back(CreatureID::AZURE_DRAGON, dragonCount);
			}
			if(campState && campState->hasBuiltInRule(RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY))
			{
				vstd::erase_if(army, [](const std::pair<CreatureID, int> & entry) {
					const auto * cr = entry.first.toCreature();
					return cr && !cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER);
				});
			}
			if(campState && campState->hasBuiltInRule(RoguelikeBuiltInRuleType::NO_RANGED_SPEED_BONUS))
			{
				vstd::erase_if(army, [](const std::pair<CreatureID, int> & entry) {
					const auto * cr = entry.first.toCreature();
					return cr && cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER);
				});
			}
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::DOUBLE_CREATURE_STACK)
					continue;
				const auto & dbl = b.getValue<CampaignBonusDoubleCreatureStack>();
				if(dbl.creature == CreatureID::NONE)
					continue;
				for(auto & [cid, count] : army)
					if(cid == dbl.creature)
						count *= 2;
			}
			if(!army.empty())
			{
				const int displayCount = static_cast<int>(army.size());
				// Show 7 per row; add extra rows when army overflows the hero's slot limit.
				const int slotsPerRow = GameConstants::ARMY_SIZE;
				const int rows = (displayCount + slotsPerRow - 1) / slotsPerRow;
				const int rowH = 64; // icon (32) + gap + label
				const int H = 18 + rows * rowH + 4;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Troops");

				const int slotW = (W - 10) / slotsPerRow;
				for(int i = 0; i < displayCount; ++i)
				{
					const CCreature * cr = army[i].first.toCreature();
					if(!cr) continue;
					const int col = i % slotsPerRow;
					const int row = i / slotsPerRow;
					const int ix = 5 + col * slotW + (slotW - 32) / 2;
					const int iy = y + 18 + row * rowH;
					keep(std::make_shared<CAnimImage>(AnimationPath::builtin("CPRSMALL"),
						cr->getIconIndex(), 0, ix, iy));
					keep(std::make_shared<CLabel>(ix + 16, iy + 38, FONT_SMALL,
						ETextAlignment::CENTER, Colors::WHITE, std::to_string(army[i].second)));
				}
				y += H + 2;
			}
		}

		// ── 4. Secondary skills (innate + bonus, merged) ──────────────────────
		{
			const auto skills = projectSecondarySkills(heroType, bonuses);
			if(!skills.empty())
			{
				const int rows = (static_cast<int>(skills.size()) + 1) / 2;
				const int H = rows * 36 + 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, LIBRARY->generaltexth->translate("vcmi.heroOverview.secondarySkills"));

				const int colW = W / 2;
				for(int i = 0; i < static_cast<int>(skills.size()); ++i)
				{
					const auto & [skillId, mastery] = skills[i];
					const int col    = i % 2;
					const int row    = i / 2;
					const int sx     = col * colW + 5;
					const int sy     = y + 20 + row * 36;

					keep(std::make_shared<CSecSkillPlace>(
						Point(sx, sy), CSecSkillPlace::ImageSize::SMALL, skillId, mastery));

					keep(std::make_shared<CLabel>(sx + 38, sy + 3, FONT_SMALL,
						ETextAlignment::TOPLEFT, Colors::YELLOW,
						LIBRARY->generaltexth->levels[mastery - 1], colW - 44));
					keep(std::make_shared<CLabel>(sx + 38, sy + 18, FONT_SMALL,
						ETextAlignment::TOPLEFT, Colors::WHITE,
						(*LIBRARY->skillh)[skillId]->getNameTranslated(), colW - 44));
				}
				y += H + 2;
			}
		}

		// ── 5. Spells ─────────────────────────────────────────────────────────
		{
			bool hasSpellbook = false;
			const auto spells = projectSpells(heroType, bonuses, hasSpellbook);

			if(hasSpellbook && !spells.empty())
			{
				// Two-column layout: spell icon (32x32) + name, row height 36px.
				const int rows = (static_cast<int>(spells.size()) + 1) / 2;
				const int H = rows * 36 + 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, LIBRARY->generaltexth->translate("vcmi.heroOverview.spells"));

				const int colW = W / 2;
				for(int i = 0; i < static_cast<int>(spells.size()); ++i)
				{
					const auto * spell = spells[i].toSpell();
					if(!spell) continue;
					const int col = i % 2;
					const int row = i / 2;
					const int sx  = col * colW + 5;
					const int sy  = y + 20 + row * 36;

					// Prefer the scenario-bonus icon; fall back to the spellbook icon for
					// mod spells that do not define a separate iconScenarioBonus.
					if(!spell->getIconScenarioBonus().empty())
						keep(std::make_shared<CAnimImage>(AnimationPath::builtin("SPELLBON"),
							spell->getIconIndex(), Rect(sx, sy, 32, 32), 0));
					else
						keep(std::make_shared<CAnimImage>(AnimationPath::builtin("SPELLS"),
							spell->getIconIndex(), Rect(sx, sy, 32, 32), 0));
					keep(std::make_shared<CLabel>(sx + 36, sy + 10, FONT_SMALL,
						ETextAlignment::TOPLEFT, Colors::WHITE,
						spell->getNameTranslated(), colW - 42));
				}
				y += H + 2;
			}
		}

		// ── 6. Artifacts ──────────────────────────────────────────────────────
		{
			const auto artifacts = projectArtifacts(bonuses);
			if(!artifacts.empty())
			{
				// Two-column layout: artifact icon (32x32) + name, row height 36px.
				const int rows = (static_cast<int>(artifacts.size()) + 1) / 2;
				const int H    = rows * 36 + 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Artifacts");

				const int colW = W / 2;
				for(int i = 0; i < static_cast<int>(artifacts.size()); ++i)
				{
					const auto * art = artifacts[i].toArtifact();
					if(!art) continue;
					const int col = i % 2;
					const int row = i / 2;
					const int ax  = col * colW + 5;
					const int ay  = y + 20 + row * 36;
					keep(std::make_shared<CAnimImage>(AnimationPath::builtin("ARTIFACT"),
						art->getIconIndex(), Rect(ax, ay, 32, 32), 0));
					keep(std::make_shared<CLabel>(ax + 36, ay + 10, FONT_SMALL,
						ETextAlignment::TOPLEFT, Colors::WHITE,
						art->getNameTranslated(), colW - 42));
				}
				y += H + 2;
			}
		}

		// ── 7. Buildings (from BUILDING bonuses) ──────────────────────────────
		{
			const auto buildings = projectBuildings(bonuses);
			if(!buildings.empty())
			{
				// Two-column layout: building icon (32x32) + name, row height 36px.
				const int rows = (static_cast<int>(buildings.size()) + 1) / 2;
				const int H    = rows * 36 + 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Buildings");

				const int colW = W / 2;
				for(int i = 0; i < static_cast<int>(buildings.size()); ++i)
				{
					const auto & [iconPath, name] = buildings[i];
					const int col = i % 2;
					const int row = i / 2;
					const int bx  = col * colW + 5;
					const int by  = y + 20 + row * 36;
				if(!iconPath.empty())
				{
					auto pic = std::make_shared<CPicture>(ImagePath::builtin(iconPath), bx, by);
					pic->scaleTo(Point(32, 32));
					keep(pic);
				}
				keep(std::make_shared<CLabel>(bx + 36, by + 10, FONT_SMALL,
					ETextAlignment::TOPLEFT, Colors::WHITE, name, colW - 42));
				}
				y += H + 2;
			}
		}

		// ── 8. Hero Level (from accumulated HERO_EXPERIENCE bonuses) ─────────
		{
			const uint32_t heroLvl = projectHeroLevel(bonuses);
			const int H = 44;
			addSectionBg(y, H, BG, BORDER);
			addSectionTitle(y, "Starting Level");
			keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_BIG, ETextAlignment::CENTER,
				Colors::WHITE, std::to_string(heroLvl)));
			y += H + 2;
		}

		// ── 8. Starting Resources (from RESOURCE bonuses) ─────────────────────
		{
			auto resources = projectResources(bonuses);
			for(const auto & b : bonuses)
			{
			if(b.getType() == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
				{
					const auto & val = b.getValue<CampaignBonusDoubleStartingResource>();
					int chosenIdx = val.resource.getNum();
					if(chosenIdx >= 0 && chosenIdx < 7)
						for(auto & [resIdx, amount] : resources)
							if(resIdx == chosenIdx)
								amount *= 2;
				}
			}
			if(!resources.empty())
			{
				// Two-column grid: [SMALRES icon 16px] [amount+name], row height 22px.
				const int rows = (static_cast<int>(resources.size()) + 1) / 2;
				const int H    = rows * 22 + 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Starting Resources");

				static const std::array<const char *, 7> resNames =
					{"Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold"};
				const int colW = W / 2;
				for(int i = 0; i < static_cast<int>(resources.size()); ++i)
				{
					const auto [resIdx, amount] = resources[i];
					const int col = i % 2;
					const int row = i / 2;
					const int rx  = col * colW + 5;
					const int ry  = y + 20 + row * 22;
					keep(std::make_shared<CAnimImage>(AnimationPath::builtin("SMALRES"),
						resIdx, 0, rx, ry));
					const std::string label = std::to_string(amount) + " " +
						(resIdx < 7 ? resNames[resIdx] : "");
					keep(std::make_shared<CLabel>(rx + 20, ry + 3, FONT_SMALL,
						ETextAlignment::TOPLEFT, Colors::WHITE, label, colW - 26));
				}
				y += H + 2;
			}
		}

		// ── 9. Extra Hero bonus ───────────────────────────────────────────────
		{
			bool hasExtraHero = false;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::EXTRA_HERO) { hasExtraHero = true; break; }
			const auto & campSt = GAME->server().si->campState;
			bool dynamicDuo = campSt && campSt->hasBuiltInRule(RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO);
			if(hasExtraHero || dynamicDuo)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Extra Hero");
				std::string desc = dynamicDuo
					? "Dynamic Duo: 2nd hero each stage"
					: "Random faction hero each stage";
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_SMALL, ETextAlignment::CENTER,
					Colors::YELLOW, desc));
				y += H + 2;
			}
		}

		// ── 9b. Intel bonuses (AI range / AI stats) ─────────────────────────
		{
			std::vector<std::string> intelPerks;
			for(const auto & b : bonuses)
			{
				if(b.getType() == CampaignBonusType::REVEAL_AI_RANGE)
					intelPerks.push_back("AI movement range visible");
				if(b.getType() == CampaignBonusType::REVEAL_AI_STATS)
					intelPerks.push_back("AI hero stats visible");
			}
			if(!intelPerks.empty())
			{
				const int lineH = 18;
				const int H = 28 + static_cast<int>(intelPerks.size()) * lineH;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Intelligence");
				int ly = y + 26;
				for(const auto & txt : intelPerks)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::YELLOW, txt));
					ly += lineH;
				}
				y += H + 2;
			}
		}

		// ── 10. Movement Points bonuses ───────────────────────────────────────
		{
			int32_t totalMove = 0;
			bool hasMoveCap = false;
			for(const auto & b : bonuses)
			{
				if(b.getType() == CampaignBonusType::MOVEMENT_POINTS)
					totalMove += b.getValue<CampaignBonusMovementPoints>().points;
				if(b.getType() == CampaignBonusType::MOVEMENT_CAP)
					hasMoveCap = true;
			}
			if(totalMove > 0 || hasMoveCap)
			{
				const int lines = (totalMove > 0 ? 1 : 0) + (hasMoveCap ? 1 : 0);
				const int H = 26 + lines * 22;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Movement Bonus");
				int ly = y + 26;
				if(totalMove > 0)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_MEDIUM, ETextAlignment::CENTER,
						Colors::WHITE, "+" + std::to_string(totalMove) + " land movement"));
					ly += 22;
				}
				if(hasMoveCap)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::YELLOW, "Carry-over cap: 5000"));
				}
				y += H + 2;
			}
		}

		// ── 10b. Retreat Recovery bonus ───────────────────────────────────────
		{
			bool hasRetreatRecovery = false;
			int32_t recoveryPct = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::RETREAT_RECOVERY)
				{
					hasRetreatRecovery = true;
					recoveryPct = b.getValue<CampaignBonusRetreatRecovery>().percent;
				}
			if(hasRetreatRecovery)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Retreat Recovery");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, std::to_string(recoveryPct) + "% move & mana on re-hire"));
				y += H + 2;
			}
		}

		// ── 10c. Extra Reward Groups bonus ───────────────────────────────────
		{
			int32_t totalExtraGroups = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::EXTRA_REWARD_GROUPS)
					totalExtraGroups += b.getValue<CampaignBonusExtraRewardGroups>().groups;
			if(totalExtraGroups > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Extra Reward Groups");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + std::to_string(totalExtraGroups) + " groups (stage after next)"));
				y += H + 2;
			}
		}

		// ── 11. Morale bonus ──────────────────────────────────────────────────
		{
			int32_t totalMorale = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::MORALE)
					totalMorale += b.getValue<CampaignBonusMorale>().amount;
			if(totalMorale > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Morale");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + std::to_string(totalMorale) + " morale (permanent)"));
				y += H + 2;
			}
		}

		// ── 12. Luck bonus ────────────────────────────────────────────────────
		{
			int32_t totalLuck = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::LUCK)
					totalLuck += b.getValue<CampaignBonusLuck>().amount;
			if(totalLuck > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Luck");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + std::to_string(totalLuck) + " luck (permanent)"));
				y += H + 2;
			}
		}

		// ── 13. Creature Growth bonuses ───────────────────────────────────────
		{
			std::map<int, int> growthByTier;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::CREATURE_GROWTH)
				{
					const auto & val = b.getValue<CampaignBonusCreatureGrowth>();
					growthByTier[val.tier] += val.amount;
				}
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::DOUBLE_CREATURE_GROWTH)
				{
					const int tier = b.getValue<CampaignBonusDoubleCreatureGrowth>().tier;
					if(tier > 0 && growthByTier.count(tier))
						growthByTier[tier] *= 2;
				}
			if(!growthByTier.empty())
			{
				const int H = 16 + static_cast<int>(growthByTier.size()) * 18 + 8;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Creature Growth");
				int ly = y + 18;
				for(const auto & [tier, amount] : growthByTier)
				{
					const std::string line = "+" + std::to_string(amount) + "/week " + creatureNameForTier(tier);
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::WHITE, line));
					ly += 18;
				}
				y += H + 2;
			}
		}

		// ── 14. Gold Income bonus ─────────────────────────────────────────────
		{
			int32_t totalPct = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::INCOME_GOLD)
					totalPct += b.getValue<CampaignBonusIncomeGold>().percent;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::DOUBLE_INCOME
				   && b.getValue<CampaignBonusDoubleIncome>().isGold)
					totalPct *= 2;
			if(totalPct > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Gold Income");
				auto fmtDeciPct = [](int32_t dp) -> std::string {
					if(dp % 10 == 0) return std::to_string(dp / 10);
					return std::to_string(dp / 10) + "." + std::to_string(dp % 10);
				};
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + fmtDeciPct(totalPct) + "% x(bldg+mines) gold/day"));
				y += H + 2;
			}
		}

		// ── 15. Wood & Ore Income bonus ───────────────────────────────────────
		{
			int32_t totalPct = 0;
			for(const auto & b : bonuses)
			{
				if(b.getType() == CampaignBonusType::INCOME_WOODORE)
					totalPct += b.getValue<CampaignBonusIncomeWoodOre>().percent;
				else if(b.getType() == CampaignBonusType::INCOME_RARE)
					totalPct += b.getValue<CampaignBonusIncomeRare>().percent;
			}
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::DOUBLE_INCOME
				   && !b.getValue<CampaignBonusDoubleIncome>().isGold)
					totalPct *= 2;
			if(totalPct > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Resource Income");
				auto fmtDeciPct = [](int32_t dp) -> std::string {
					if(dp % 10 == 0) return std::to_string(dp / 10);
					return std::to_string(dp / 10) + "." + std::to_string(dp % 10);
				};
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + fmtDeciPct(totalPct) + "% x(bldg+mines) res/day"));
				y += H + 2;
			}
		}

		// ── 16. Monday Gold Reserve bonus ────────────────────────────────────
		{
			int32_t totalPct = 0;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::MONDAY_GOLD_RESERVE)
					totalPct += b.getValue<CampaignBonusMondayGoldReserve>().percent;
			if(totalPct > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Monday Gold Reserve");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "+" + std::to_string(totalPct) + "% gold on Monday (town-capped)"));
				y += H + 2;
			}
		}

		// ── 16b. Rule-granted passive perks ──────────────────────────────────
		{
			const auto & campSt2 = GAME->server().si->campState;
			std::vector<std::string> rulePerks;
			if(campSt2)
			{
				if(campSt2->hasBuiltInRule(RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES))
					rulePerks.push_back("+30% resource income bonus");

				for(const auto & rule : campSt2->getPromotedStageRules())
					rulePerks.push_back("[Perm] " + getStageRuleDisplayText(rule));
			}
			if(!rulePerks.empty())
			{
				const int H = 22 + static_cast<int>(rulePerks.size()) * 18;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Rule Perks");
				for(int i = 0; i < static_cast<int>(rulePerks.size()); ++i)
					keep(std::make_shared<CLabel>(W / 2, y + 22 + i * 18, FONT_SMALL,
						ETextAlignment::CENTER, Colors::WHITE, rulePerks[i]));
				y += H + 2;
			}
		}

		// ── 17. Town Creatures bonus ──────────────────────────────────────────
		{
			std::map<int, int> amountByTier;
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::TOWN_CREATURES)
				{
					const auto & val = b.getValue<CampaignBonusTownCreatures>();
					amountByTier[val.tier] += val.amount;
				}
			for(const auto & b : bonuses)
				if(b.getType() == CampaignBonusType::DOUBLE_TOWN_CREATURES)
				{
					const int tier = b.getValue<CampaignBonusDoubleTownCreatures>().tier;
					if(tier > 0 && amountByTier.count(tier))
						amountByTier[tier] *= 2;
				}
			if(!amountByTier.empty())
			{
				const int H = 16 + static_cast<int>(amountByTier.size()) * 18 + 8;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Town Recruitment");
				int ly = y + 18;
				for(const auto & [tier, amount] : amountByTier)
				{
					const std::string line = "+" + std::to_string(amount) + " " + creatureNameForTier(tier);
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::WHITE, line));
					ly += 18;
				}
				y += H + 2;
			}
		}

		// ── 18. Creature Stat Buffs (ATK/DEF/DMG/HP per tier) ────────────────
		{
			struct TierBuff { int32_t attack = 0; int32_t damage = 0; int32_t defense = 0; int32_t hp = 0; };
			std::map<int, TierBuff> buffsByTier;
			for(const auto & b : bonuses)
			{
				if(b.getType() == CampaignBonusType::CREATURE_ATK_BUFF)
				{
					const auto & val = b.getValue<CampaignBonusCreatureAtkBuff>();
					buffsByTier[val.tier].attack += val.attack;
					buffsByTier[val.tier].damage += val.damage;
				}
				if(b.getType() == CampaignBonusType::CREATURE_DEF_BUFF)
				{
					const auto & val = b.getValue<CampaignBonusCreatureDefBuff>();
					buffsByTier[val.tier].defense += val.defense;
					buffsByTier[val.tier].hp += val.hp;
				}
			}
			for(const auto & b : bonuses)
			{
				if(b.getType() == CampaignBonusType::DOUBLE_CREATURE_BUFF)
				{
					const int tier = b.getValue<CampaignBonusDoubleCreatureBuff>().tier;
					if(buffsByTier.count(tier))
					{
						buffsByTier[tier].attack  *= 2;
						buffsByTier[tier].damage  *= 2;
						buffsByTier[tier].defense *= 2;
						buffsByTier[tier].hp      *= 2;
					}
				}
			}
			if(!buffsByTier.empty())
			{
				std::vector<std::string> lines;
				for(const auto & [tier, buf] : buffsByTier)
				{
					std::string prefix = creatureNameForTier(tier) + ": ";
					std::vector<std::string> parts;
					if(buf.attack > 0)  parts.push_back("+" + std::to_string(buf.attack) + " Attack");
					if(buf.damage > 0)  parts.push_back("+" + std::to_string(buf.damage) + " Damage");
					if(buf.defense > 0) parts.push_back("+" + std::to_string(buf.defense) + " Defense");
					if(buf.hp > 0)      parts.push_back("+" + std::to_string(buf.hp) + " HP");
					if(!parts.empty())
					{
						std::string combined;
						for(size_t i = 0; i < parts.size(); ++i)
						{
							if(i > 0) combined += ", ";
							combined += parts[i];
						}
						lines.push_back(prefix + combined);
					}
				}
				if(!lines.empty())
				{
					const int H = 16 + static_cast<int>(lines.size()) * 18 + 8;
					addSectionBg(y, H, BG, BORDER);
					addSectionTitle(y, "Creature Stat Buffs");
					int ly = y + 18;
					for(const auto & line : lines)
					{
						keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
							Colors::WHITE, line));
						ly += 18;
					}
					y += H + 2;
				}
			}
		}

		// ── 19. Double Creature Stack ────────────────────────────────────────
		{
			std::vector<std::string> lines;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::DOUBLE_CREATURE_STACK) continue;
				const auto & val = b.getValue<CampaignBonusDoubleCreatureStack>();
				if(val.creature.hasValue())
				{
					const auto * cr = val.creature.toCreature();
					lines.push_back("2x " + (cr ? cr->getNamePluralTranslated() : "?"));
				}
				else
					lines.push_back("2x Creature Stack (pending)");
			}
			if(!lines.empty())
			{
				const int H = 16 + static_cast<int>(lines.size()) * 18 + 8;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Double Stack");
				int ly = y + 18;
				for(const auto & line : lines)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::WHITE, line));
					ly += 18;
				}
				y += H + 2;
			}
		}

		// ── 20. Creature Upgrades ────────────────────────────────────────────
		{
			std::vector<std::string> lines;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
				const auto & val = b.getValue<CampaignBonusCreatureUpgrade>();
				const auto * from = val.fromCreature.toCreature();
				const auto * to   = val.toCreature.toCreature();
				lines.push_back((from ? from->getNameSingularTranslated() : "?")
				                + " → " + (to ? to->getNameSingularTranslated() : "?"));
			}
			if(!lines.empty())
			{
				const int H = 16 + static_cast<int>(lines.size()) * 18 + 8;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Creature Upgrades");
				int ly = y + 18;
				for(const auto & line : lines)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::WHITE, line));
					ly += 18;
				}
				y += H + 2;
			}
		}

		// ── 21. Excluded Creatures ───────────────────────────────────────────
		{
			std::vector<std::string> lines;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::EXCLUDE_CREATURE) continue;
				const auto & val = b.getValue<CampaignBonusExcludeCreature>();
				const auto * cr  = val.creature.toCreature();
				lines.push_back(cr ? cr->getNameSingularTranslated() : "?");
			}
			if(!lines.empty())
			{
				const int H = 16 + static_cast<int>(lines.size()) * 18 + 8;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Excluded Creatures");
				int ly = y + 18;
				for(const auto & line : lines)
				{
					keep(std::make_shared<CLabel>(W / 2, ly, FONT_SMALL, ETextAlignment::CENTER,
						Colors::WHITE, line));
					ly += 18;
				}
				y += H + 2;
			}
		}

		// ── 22. Spell Specialty Enhancement ──────────────────────────────────
		{
			int count = 0;
			std::string spellName;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::SPELL_SPECIALTY_ENHANCE) continue;
				++count;
				if(spellName.empty())
				{
					const auto & val = b.getValue<CampaignBonusSpellSpecialty>();
					const auto * sp = val.spell.toSpell();
					spellName = sp ? sp->getNameTranslated() : "?";
				}
			}
			if(count > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Spell Specialty");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, spellName + " enhanced x" + std::to_string(count)));
				y += H + 2;
			}
		}

		{
			int count = 0;
			std::string skillName;
			int totalEnhance = 0;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::SKILL_SPECIALTY_ENHANCE) continue;
				++count;
				const auto & val = b.getValue<CampaignBonusSkillSpecialty>();
				totalEnhance += val.enhanceValue;
				if(skillName.empty())
				{
					const auto * sk = LIBRARY->skillh->objects[val.skill.getNum()].get();
					skillName = sk ? sk->getNameTranslated() : "?";
				}
			}
			if(count > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Skill Specialty");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, skillName + " +" + std::to_string(totalEnhance) + " (x" + std::to_string(count) + ")"));
				y += H + 2;
			}
		}

		{
			int count = 0;
			int totalAtk = 0;
			int totalDef = 0;
			for(const auto & b : bonuses)
			{
				if(b.getType() != CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE) continue;
				++count;
				const auto & val = b.getValue<CampaignBonusBallistaSpecialty>();
				totalAtk += val.atkBonus;
				totalDef += val.defBonus;
			}
			if(count > 0)
			{
				const int H = 44;
				addSectionBg(y, H, BG, BORDER);
				addSectionTitle(y, "Ballista Specialty");
				keep(std::make_shared<CLabel>(W / 2, y + 26, FONT_MEDIUM, ETextAlignment::CENTER,
					Colors::WHITE, "Ballista +" + std::to_string(totalAtk) + " ATK/+" + std::to_string(totalDef) + " DEF (x" + std::to_string(count) + ")"));
				y += H + 2;
			}
		}

		pos.w = W;
		pos.h = y;
	}
};

// ─────────────────────────────────────────────────────────────────────────────
// CScrollableCarryoverWrapper — viewport+slider wrapper around CHeroCarryoverPanel.
// Fixed-height viewport; CSlider on the right clips the panel vertically.
// ─────────────────────────────────────────────────────────────────────────────
class CScrollableCarryoverWrapper : public CIntObject
{
	std::shared_ptr<CHeroCarryoverPanel> panel;
	std::shared_ptr<CSlider>             slider;
	int scrollOffset = 0;
	int viewportH    = 0;

	void scrollTo(int newOffset)
	{
		const int maxScroll = std::max(0, panel->pos.h - viewportH);
		newOffset = std::clamp(newOffset, 0, maxScroll);
		const int delta = scrollOffset - newOffset;
		if(delta == 0) return;
		scrollOffset = newOffset;
		// Shift the inner panel and all its descendants by `delta` pixels vertically.
		panel->moveBy(Point(0, delta), true);
		redraw();
	}

public:
	CScrollableCarryoverWrapper(const HeroTypeID & hero,
	                             const std::vector<CampaignBonus> & bonuses,
	                             const Point & topLeft, int viewH,
	                             int livesCount = -1,
	                             int ticketCount = -1,
	                             int winChance = 100)
		: CIntObject(0, topLeft)
		, viewportH(viewH)
	{
		OBJECT_CONSTRUCTION;
		panel = std::make_shared<CHeroCarryoverPanel>(hero, bonuses, Point(0, 0), livesCount, ticketCount, winChance);

		pos.w = CHeroCarryoverPanel::W;
		pos.h = viewportH;

		if(panel->pos.h > viewportH)
		{
			// Slider sits inside the panel's right edge (W-16) so the total
			// wrapper width stays at W=446 and never encroaches on the right panel.
			static constexpr int SLIDER_W = 16;
			slider = std::make_shared<CSlider>(
				Point(CHeroCarryoverPanel::W - SLIDER_W, 0), viewportH,
				[this](int v){ scrollTo(v); },
				viewportH, panel->pos.h, 0,
				Orientation::VERTICAL, CSlider::BROWN);
			slider->setScrollStep(20);
			slider->setPanningStep(1);
			// Mouse-wheel anywhere within the panel viewport also scrolls.
			slider->setScrollBounds(Rect(-(CHeroCarryoverPanel::W - SLIDER_W), 0,
				CHeroCarryoverPanel::W, viewportH));
		}
	}

	void showAll(Canvas & to) override
	{
		// Use SDL-level clip rect so that the panel's absolute-coordinate children
		// are drawn correctly (Canvas(other, rect) would add the rect's topLeft to
		// every draw call, shifting all content by the viewport's own position).
		CanvasClipRectGuard guard(to, pos);
		CIntObject::showAll(to);
	}

	void show(Canvas & to) override
	{
		// Always do a full repaint to avoid scroll ghosting artifacts.
		showAll(to);
	}
};

// Returns a small 20×20 colored gem icon for the given roguelike rarity tier.
// 0=Junk(dark-gray) 1=Common(silver) 2=Uncommon(green) 3=Rare(cyan) 4=Epic(purple) 5=Legendary(orange)
static std::shared_ptr<IImage> makeRarityIcon(int8_t rarity)
{
	static const std::array<ColorRGBA, 6> fillColors = {{
		ColorRGBA( 90,  90,  90), // Junk      – dark gray
		ColorRGBA(180, 180, 180), // Common    – silver
		Colors::GREEN,            // Uncommon  – green
		Colors::CYAN,             // Rare      – cyan / blue
		Colors::PURPLE,           // Epic      – purple
		ColorRGBA(255, 165,   0), // Legendary – orange / gold
	}};
	static const ColorRGBA border = Colors::BLACK;
	static const Point iconSize{20, 20};

	const int8_t idx = std::clamp<int8_t>(rarity, 0, 5);
	auto image = ENGINE->renderHandler().createImage(iconSize, CanvasScalingPolicy::AUTO);
	Canvas canvas = image->getCanvas();
	canvas.drawColor(Rect(0, 0, iconSize.x, iconSize.y), fillColors[idx]);
	canvas.drawBorder(Rect(0, 0, iconSize.x, iconSize.y), border, 1);
	return image;
}

std::shared_ptr<CampaignState> CBonusSelection::getCampaign() const
{
	return GAME->server().si->campState;
}

std::string CBonusSelection::getCreatureNameForTier(int tier) const
{
	FactionID fac;
	if(getCampaign())
		fac = getCampaign()->getLockedFaction();
	if(fac.isValid())
	{
		const auto * f = fac.toFaction();
		int idx = tier - 1;
		if(f && f->town.get() && idx >= 0 && idx < static_cast<int>(f->town->creatures.size()) && !f->town->creatures[idx].empty())
			return f->town->creatures[idx][0].toCreature()->getNamePluralTranslated();
	}
	return "Tier " + std::to_string(tier);
}

std::string CBonusSelection::getBonusShortText(const CampaignBonus & bonus) const
{
	switch(bonus.getType())
	{
	case CampaignBonusType::SPELL:
	{
		const auto & v = bonus.getValue<CampaignBonusSpell>();
		const auto * sp = v.spell.toSpell();
		std::string t = "Spell: " + (sp ? sp->getNameTranslated() : "?");
		if(v.spell2 != SpellID::NONE)
		{
			const auto * sp2 = v.spell2.toSpell();
			t += " + " + (sp2 ? sp2->getNameTranslated() : "?");
		}
		return t;
	}
	case CampaignBonusType::MONSTER:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatures>();
		return std::to_string(v.amount) + " " + v.creature.toCreature()->getNamePluralTranslated();
	}
	case CampaignBonusType::BUILDING:
	{
		const auto & v = bonus.getValue<CampaignBonusBuilding>();
		FactionID fac;
		if(getCampaign()) fac = getCampaign()->getLockedFaction();
		if(fac.isValid())
		{
			const auto * f = fac.toFaction();
			if(f && f->town.get())
			{
				BuildingID bid = v.buildingDecoded;
				if(v.buildingH3M.hasValue())
				{
					auto mapping = LIBRARY->mapFormat->getMapping(getCampaign()->getFormat());
					bid = mapping.remapBuilding(fac, v.buildingH3M);
				}
				if(f->town->buildings.count(bid) && f->town->buildings.at(bid))
					return f->town->buildings.at(bid)->getNameTranslated();
			}
		}
		return "Building #" + std::to_string(v.buildingDecoded.getNum());
	}
	case CampaignBonusType::ARTIFACT:
	{
		const auto & v = bonus.getValue<CampaignBonusArtifact>();
		return "Artifact: " + v.artifact.toArtifact()->getNameTranslated();
	}
	case CampaignBonusType::SPELL_SCROLL:
	{
		const auto & v = bonus.getValue<CampaignBonusSpellScroll>();
		return "Scroll: " + v.spell.toSpell()->getNameTranslated();
	}
	case CampaignBonusType::PRIMARY_SKILL:
	{
		const auto & v = bonus.getValue<CampaignBonusPrimarySkill>();
		static const std::array<std::string, 4> names = {"Attack", "Defense", "Spell Power", "Knowledge"};
		std::string t;
		for(size_t i = 0; i < v.amounts.size(); ++i)
		{
			if(v.amounts[i] == 0) continue;
			if(!t.empty()) t += ", ";
			t += "+" + std::to_string(v.amounts[i]) + " " + names[i];
		}
		return t.empty() ? "Primary Skills" : t;
	}
	case CampaignBonusType::SECONDARY_SKILL:
	{
		const auto & v = bonus.getValue<CampaignBonusSecondarySkill>();
		if(v.isLevelUp && v.mastery >= 2)
		{
			const std::string toLevel = LIBRARY->generaltexth->translate(
				TextIdentifier("core", "skilllev", v.mastery - 1).get());
			return v.skill.toSkill()->getNameTranslated() + " \u2192 " + toLevel;
		}
		return LIBRARY->generaltexth->translate(TextIdentifier("core", "skilllev", v.mastery - 1).get())
			+ " " + v.skill.toSkill()->getNameTranslated();
	}
	case CampaignBonusType::RESOURCE:
	{
		const auto & v = bonus.getValue<CampaignBonusStartingResources>();
		const auto r = v.resource.toEnum();
		std::string n;
		if(r == EGameResID::COMMON)      n = "Wood & Ore";
		else if(r == EGameResID::RARE)   n = "Rare Res";
		else if(r >= EGameResID::WOOD && r <= EGameResID::GOLD)
			n = v.resource.toResource()->getNameTranslated();
		else n = "Res";
		return std::to_string(v.amount) + " " + n;
	}
	case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO:
		return "Hero carry-over";
	case CampaignBonusType::HERO:
	{
		const auto & v = bonus.getValue<CampaignBonusStartingHero>();
		if(v.hero == HeroTypeID::CAMP_RANDOM.getNum()) return "Random Hero";
		return v.hero.toHeroType()->getNameTranslated();
	}
	case CampaignBonusType::CREATURE_UPGRADE:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureUpgrade>();
		const auto * from = v.fromCreature.toCreature();
		const auto * to   = v.toCreature.toCreature();
		if(from && to)
			return from->getNamePluralTranslated() + " \u2192 " + to->getNamePluralTranslated();
		return "Creature Upgrade";
	}
	case CampaignBonusType::HERO_EXPERIENCE:
	{
		const auto & v = bonus.getValue<CampaignBonusHeroExperience>();
		return "+" + std::to_string(v.experience) + " Exp";
	}
	case CampaignBonusType::EXTRA_HERO:
		return "Summon 2nd Hero";
	case CampaignBonusType::MOVEMENT_POINTS:
	{
		const auto & v = bonus.getValue<CampaignBonusMovementPoints>();
		return "+" + std::to_string(v.points) + " Move";
	}
	case CampaignBonusType::MORALE:
		return "+1 Morale";
	case CampaignBonusType::LUCK:
		return "+1 Luck";
	case CampaignBonusType::CREATURE_GROWTH:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureGrowth>();
		return "+" + std::to_string(v.amount) + " " + getCreatureNameForTier(v.tier) + " Growth";
	}
	case CampaignBonusType::INCOME_GOLD:
	{
		const auto & v = bonus.getValue<CampaignBonusIncomeGold>();
		auto dp = v.percent;
		std::string p = (dp % 10 == 0) ? std::to_string(dp / 10) : std::to_string(dp / 10) + "." + std::to_string(dp % 10);
		return "+" + p + "% Gold/day";
	}
	case CampaignBonusType::INCOME_WOODORE:
	{
		const auto & v = bonus.getValue<CampaignBonusIncomeWoodOre>();
		auto dp = v.percent;
		std::string p = (dp % 10 == 0) ? std::to_string(dp / 10) : std::to_string(dp / 10) + "." + std::to_string(dp % 10);
		return "+" + p + "% Res/day";
	}
	case CampaignBonusType::INCOME_RARE:
	{
		const auto & v = bonus.getValue<CampaignBonusIncomeRare>();
		return "+" + std::to_string(v.percent) + "% Res/day";
	}
	case CampaignBonusType::TOWN_CREATURES:
	{
		const auto & v = bonus.getValue<CampaignBonusTownCreatures>();
		return "+" + std::to_string(v.amount) + " " + getCreatureNameForTier(v.tier) + " in Town";
	}
	case CampaignBonusType::EXTRA_HERO_EXP:
		return "2nd Hero: Share EXP";
	case CampaignBonusType::EXTRA_HERO_BUILD:
		return "2nd Hero: -20% Build";
	case CampaignBonusType::EXTRA_HERO_FIXED_CHOICE:
		return "2nd Hero: Pick 1 of 5";
	case CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL:
		return "2nd Hero: Primary Stats";
	case CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL:
		return "2nd Hero: Sec Skills";
	case CampaignBonusType::EXTRA_HERO_SPELL:
		return "2nd Hero: Inherit Spells";
	case CampaignBonusType::REVEAL_AI_RANGE:
		return "Reveal AI Move Range";
	case CampaignBonusType::REVEAL_AI_STATS:
		return "Reveal AI Hero Stats";
	case CampaignBonusType::MOVEMENT_CAP:
		return "Move Limit \xe2\x86\x92 5000";
	case CampaignBonusType::EXTRA_HERO_MOVEMENT:
		return "2nd Hero: Move Bonus";
	case CampaignBonusType::CREATURE_DEF_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureDefBuff>();
		const std::string name = getCreatureNameForTier(v.tier);
		if(v.defense > 0 && v.hp > 0)
			return name + " +" + std::to_string(v.defense) + " DEF/+" + std::to_string(v.hp) + " HP";
		if(v.defense > 0) return name + " +" + std::to_string(v.defense) + " Defense";
		return name + " +" + std::to_string(v.hp) + " HP";
	}
	case CampaignBonusType::CREATURE_ATK_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureAtkBuff>();
		const std::string name = getCreatureNameForTier(v.tier);
		if(v.attack > 0 && v.damage > 0)
			return name + " +" + std::to_string(v.attack) + " ATK/+" + std::to_string(v.damage) + " DMG";
		if(v.attack > 0) return name + " +" + std::to_string(v.attack) + " Attack";
		return name + " +" + std::to_string(v.damage) + " Damage";
	}
	case CampaignBonusType::EXTRA_HERO_EXTRA_BUILD:
		return "2nd Hero: +1 Build/Day";
	case CampaignBonusType::EXTRA_HERO_RECRUIT_DISCOUNT:
		return "2nd Hero: -10% Recruit";
	case CampaignBonusType::DOUBLE_PRIMARY_SKILL:
	{
		const auto & v = bonus.getValue<CampaignBonusDoublePrimarySkill>();
		static const std::array<std::string, 4> s = {"Attack", "Defense", "Spell Power", "Knowledge"};
		return "2x " + ((v.skill >= 0 && v.skill < 4) ? s[v.skill] : s[0]);
	}
	case CampaignBonusType::DOUBLE_HERO_EXP:
		return "2x Hero Exp";
	case CampaignBonusType::DOUBLE_CREATURE_STACK:
		return "2x Stack Count";
	case CampaignBonusType::DOUBLE_CREATURE_GROWTH:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleCreatureGrowth>();
		if(v.tier == 0) return std::string("2x Growth (pick)");
		return "2x " + getCreatureNameForTier(v.tier) + " Growth";
	}
	case CampaignBonusType::DOUBLE_TOWN_CREATURES:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleTownCreatures>();
		if(v.tier == 0) return std::string("2x Town Troops (pick)");
		return "2x " + getCreatureNameForTier(v.tier) + " Town";
	}
	case CampaignBonusType::DOUBLE_CREATURE_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleCreatureBuff>();
		if(v.tier == 0) return std::string("2x Stat Buffs (pick)");
		return "2x " + getCreatureNameForTier(v.tier) + " Buffs";
	}
	case CampaignBonusType::DOUBLE_INCOME:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleIncome>();
		return v.isGold ? "2x Gold Income" : "2x Res Income";
	}
	case CampaignBonusType::DOUBLE_STARTING_RESOURCE:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleStartingResource>();
		if(v.resource == GameResID(EGameResID::NONE))
			return std::string("2x Starting Res (pick)");
		static const std::array<const char *, 7> names = {"Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold"};
		int idx = v.resource.getNum();
		if(idx >= 0 && idx < 7)
			return std::string("2x Starting ") + names[idx];
		return "2x Starting Resource";
	}
	case CampaignBonusType::RETREAT_RECOVERY:
	{
		const auto & v = bonus.getValue<CampaignBonusRetreatRecovery>();
		return "Retreat: " + std::to_string(v.percent) + "% Recovery";
	}
	case CampaignBonusType::EXTRA_REWARD_GROUPS:
	{
		const auto & v = bonus.getValue<CampaignBonusExtraRewardGroups>();
		return "+" + std::to_string(v.groups) + " Bonus Picks (N+2)";
	}
	case CampaignBonusType::MONDAY_GOLD_RESERVE:
	{
		const auto & v = bonus.getValue<CampaignBonusMondayGoldReserve>();
		return "+" + std::to_string(v.percent) + "% Monday Gold";
	}
	case CampaignBonusType::COMPLETION_TICKET:
		return "Ticket +1";
	case CampaignBonusType::SPELL_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusSpellSpecialty>();
		const auto * sp = v.spell.toSpell();
		std::string spName = sp ? sp->getNameTranslated() : "?";
		if(v.specialtyKind == 0)
			return "Enhance " + spName + " +15%";
		else
			return "Enhance " + spName;
	}
	case CampaignBonusType::SKILL_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusSkillSpecialty>();
		const auto * sk = LIBRARY->skillh->objects[v.skill.getNum()].get();
		return "Enhance " + (sk ? sk->getNameTranslated() : "?") + " +" + std::to_string(v.enhanceValue);
	}
	case CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusBallistaSpecialty>();
		return "Enhance Ballista +" + std::to_string(v.atkBonus) + " ATK/DEF";
	}
	}
	return "Bonus";
}

std::string CBonusSelection::getBonusDisplayText(const CampaignBonus & bonus) const
{
	switch(bonus.getType())
	{
		case CampaignBonusType::SPELL:
		{
			const auto & value = bonus.getValue<CampaignBonusSpell>();
			const auto * sp = value.spell.toSpell();
			std::string text = "Spell: " + (sp ? sp->getNameTranslated() : "?");
			if(value.spell2 != SpellID::NONE)
			{
				const auto * sp2 = value.spell2.toSpell();
				text += " + " + (sp2 ? sp2->getNameTranslated() : "?");
			}
			return text;
		}
		case CampaignBonusType::MONSTER:
		{
			const auto & value = bonus.getValue<CampaignBonusCreatures>();
			return std::to_string(value.amount) + " " + value.creature.toCreature()->getNamePluralTranslated();
		}
		case CampaignBonusType::BUILDING:
		{
			const auto & value = bonus.getValue<CampaignBonusBuilding>();
			// Try to look up the building name from the locked campaign faction.
			FactionID lockedFaction;
			if(getCampaign())
				lockedFaction = getCampaign()->getLockedFaction();
			if(lockedFaction.isValid())
			{
				const auto * faction = lockedFaction.toFaction();
				if(faction && faction->town.get())
				{
					BuildingID bid = value.buildingDecoded;
					if(value.buildingH3M.hasValue())
					{
						auto mapping = LIBRARY->mapFormat->getMapping(getCampaign()->getFormat());
						bid = mapping.remapBuilding(lockedFaction, value.buildingH3M);
					}
					if(faction->town->buildings.count(bid) && faction->town->buildings.at(bid))
						return faction->town->buildings.at(bid)->getNameTranslated();
				}
			}
			return "Town building " + std::to_string(value.buildingDecoded.getNum());
		}
		case CampaignBonusType::ARTIFACT:
		{
			const auto & value = bonus.getValue<CampaignBonusArtifact>();
			return "Artifact: " + value.artifact.toArtifact()->getNameTranslated();
		}
		case CampaignBonusType::SPELL_SCROLL:
		{
			const auto & value = bonus.getValue<CampaignBonusSpellScroll>();
			return "Spell scroll: " + value.spell.toSpell()->getNameTranslated();
		}
		case CampaignBonusType::PRIMARY_SKILL:
		{
			const auto & value = bonus.getValue<CampaignBonusPrimarySkill>();
			std::string text;
			for(size_t i = 0; i < value.amounts.size(); ++i)
			{
				if(value.amounts[i] == 0)
					continue;
				if(!text.empty())
					text += ", ";
				text += "+" + std::to_string(value.amounts[i]) + " " + LIBRARY->generaltexth->primarySkillNames[i];
			}
			return text.empty() ? "Primary skills" : text;
		}
		case CampaignBonusType::SECONDARY_SKILL:
		{
			const auto & value = bonus.getValue<CampaignBonusSecondarySkill>();
			if(value.isLevelUp && value.mastery >= 2)
			{
				const std::string fromLevel = LIBRARY->generaltexth->translate(
					TextIdentifier("core", "skilllev", value.mastery - 2).get()); // one level below
				const std::string toLevel   = LIBRARY->generaltexth->translate(
					TextIdentifier("core", "skilllev", value.mastery - 1).get());
				return "Upgrade: " + value.skill.toSkill()->getNameTranslated() +
					" (" + fromLevel + " \u2192 " + toLevel + ")";
			}
			return LIBRARY->generaltexth->translate(TextIdentifier("core", "skilllev", value.mastery - 1).get())
				+ " " + value.skill.toSkill()->getNameTranslated();
		}
		case CampaignBonusType::RESOURCE:
		{
			const auto & value = bonus.getValue<CampaignBonusStartingResources>();
			std::string resName;
			const auto resEnum = value.resource.toEnum();
			if(resEnum == EGameResID::COMMON)
				resName = "Wood & Ore";
			else if(resEnum == EGameResID::RARE)
				resName = "Rare resources";
			else if(resEnum >= EGameResID::WOOD && resEnum <= EGameResID::GOLD)
				resName = value.resource.toResource()->getNameTranslated();
			else
				resName = "Resource #" + std::to_string(resEnum);
			return std::to_string(value.amount) + " " + resName;
		}
		case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO:
		{
			const auto & value = bonus.getValue<CampaignBonusHeroesFromScenario>();
			return "Hero from " + getCampaign()->scenario(value.scenario).scenarioName.toString();
		}
		case CampaignBonusType::HERO:
		{
			const auto & value = bonus.getValue<CampaignBonusStartingHero>();
			if(value.hero == HeroTypeID::CAMP_RANDOM.getNum())
				return "Hero: random";
			return "Hero: " + value.hero.toHeroType()->getNameTranslated();
		}
		case CampaignBonusType::CREATURE_UPGRADE:
		{
			const auto & value = bonus.getValue<CampaignBonusCreatureUpgrade>();
			const auto * from = value.fromCreature.toCreature();
			const auto * to   = value.toCreature.toCreature();
			if(from && to)
				return "Upgrade: " + from->getNamePluralTranslated() + " \u2192 " + to->getNamePluralTranslated();
			return "Creature upgrade";
		}
		case CampaignBonusType::HERO_EXPERIENCE:
		{
			const auto & value = bonus.getValue<CampaignBonusHeroExperience>();
			return "+" + std::to_string(value.experience) + " Experience";
		}
	case CampaignBonusType::EXTRA_HERO:
		return "Summon 2nd Hero: a random faction hero joins you each stage";
		case CampaignBonusType::MOVEMENT_POINTS:
		{
			const auto & value = bonus.getValue<CampaignBonusMovementPoints>();
			return "+" + std::to_string(value.points) + " Land Movement";
		}
		case CampaignBonusType::MORALE:
			return "+1 Morale (permanent)";
		case CampaignBonusType::LUCK:
			return "+1 Luck (permanent)";
		case CampaignBonusType::CREATURE_GROWTH:
		{
			const auto & value = bonus.getValue<CampaignBonusCreatureGrowth>();
			return "+" + std::to_string(value.amount) + "/week " + getCreatureNameForTier(value.tier) + " growth (all your towns)";
		}
		case CampaignBonusType::INCOME_GOLD:
		{
			const auto & value = bonus.getValue<CampaignBonusIncomeGold>();
			auto dp = value.percent;
			std::string pctStr = (dp % 10 == 0) ? std::to_string(dp / 10) : std::to_string(dp / 10) + "." + std::to_string(dp % 10);
			return "+" + pctStr + "% x(bldg+mines) Gold/day";
		}
		case CampaignBonusType::INCOME_WOODORE:
		{
			const auto & value = bonus.getValue<CampaignBonusIncomeWoodOre>();
			auto dp = value.percent;
			std::string pctStr = (dp % 10 == 0) ? std::to_string(dp / 10) : std::to_string(dp / 10) + "." + std::to_string(dp % 10);
			return "+" + pctStr + "% x(bldg+mines) Resource/day";
		}
	case CampaignBonusType::INCOME_RARE:
	{
		const auto & value = bonus.getValue<CampaignBonusIncomeRare>();
		return "+" + std::to_string(value.percent) + "% x(bldg+mines) Resource/day";
	}
	case CampaignBonusType::TOWN_CREATURES:
	{
		const auto & value = bonus.getValue<CampaignBonusTownCreatures>();
		return "+" + std::to_string(value.amount) + " " + getCreatureNameForTier(value.tier) + " in town";
	}
	case CampaignBonusType::EXTRA_HERO_EXP:
		return "2nd Hero shares main hero's accumulated experience";
	case CampaignBonusType::EXTRA_HERO_BUILD:
		return "2nd Hero grants 20% building cost reduction in starting town";
	case CampaignBonusType::EXTRA_HERO_FIXED_CHOICE:
		return "2nd Hero: pick 1 of 5 fixed heroes for the whole campaign";
	case CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL:
		return "2nd Hero inherits main hero's primary skill bonuses";
	case CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL:
		return "2nd Hero inherits main hero's secondary skill bonuses";
	case CampaignBonusType::EXTRA_HERO_SPELL:
		return "2nd Hero inherits main hero's campaign-granted spells";
	case CampaignBonusType::REVEAL_AI_RANGE:
		return "Reveal AI hero movement range on the adventure map";
	case CampaignBonusType::REVEAL_AI_STATS:
		return "Reveal AI hero primary skills (Atk/Def/Power/Knowledge)";
	case CampaignBonusType::MOVEMENT_CAP:
		return "Daily movement limit raised from 2000 to 5000";
	case CampaignBonusType::EXTRA_HERO_MOVEMENT:
		return "2nd Hero inherits main hero's movement point bonuses";
	case CampaignBonusType::CREATURE_DEF_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureDefBuff>();
		const std::string name = getCreatureNameForTier(v.tier);
		if(v.defense > 0 && v.hp > 0)
			return name + ": +" + std::to_string(v.defense) + " Defense & +" + std::to_string(v.hp) + " HP (Azure Dragon)";
		if(v.defense > 0)
			return name + ": +" + std::to_string(v.defense) + " Defense (all your Tier " + std::to_string(v.tier) + " creatures)";
		return name + ": +" + std::to_string(v.hp) + " HP (all your Tier " + std::to_string(v.tier) + " creatures)";
	}
	case CampaignBonusType::CREATURE_ATK_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusCreatureAtkBuff>();
		const std::string name = getCreatureNameForTier(v.tier);
		if(v.attack > 0 && v.damage > 0)
			return name + ": +" + std::to_string(v.attack) + " Attack & +" + std::to_string(v.damage) + " Damage (Azure Dragon)";
		if(v.attack > 0)
			return name + ": +" + std::to_string(v.attack) + " Attack (all your Tier " + std::to_string(v.tier) + " creatures)";
		return name + ": +" + std::to_string(v.damage) + " Damage (all your Tier " + std::to_string(v.tier) + " creatures)";
	}
	case CampaignBonusType::EXTRA_HERO_EXTRA_BUILD:
		return "2nd Hero grants +1 extra building per day in starting town";
	case CampaignBonusType::EXTRA_HERO_RECRUIT_DISCOUNT:
		return "2nd Hero grants 10% creature recruitment cost reduction";
	case CampaignBonusType::DOUBLE_PRIMARY_SKILL:
	{
		const auto & v = bonus.getValue<CampaignBonusDoublePrimarySkill>();
		static const std::array<std::string, 4> skillNames = {"Attack", "Defense", "Spell Power", "Knowledge"};
		const std::string & sn = (v.skill >= 0 && v.skill < 4) ? skillNames[v.skill] : skillNames[0];
		return "Double " + sn + " (base only, one-time)";
	}
	case CampaignBonusType::DOUBLE_HERO_EXP:
		return "Double Hero Experience (one-time)";
	case CampaignBonusType::DOUBLE_CREATURE_STACK:
		return "Double one creature stack count (choose after, one-time)";
	case CampaignBonusType::DOUBLE_CREATURE_GROWTH:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleCreatureGrowth>();
		if(v.tier == 0)
			return std::string("Double creature growth (choose after, one-time)");
		return "Double " + getCreatureNameForTier(v.tier) + " growth (one-time)";
	}
	case CampaignBonusType::DOUBLE_TOWN_CREATURES:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleTownCreatures>();
		if(v.tier == 0)
			return std::string("Double town creatures (choose after, one-time)");
		return "Double " + getCreatureNameForTier(v.tier) + " in-town count (one-time)";
	}
	case CampaignBonusType::DOUBLE_CREATURE_BUFF:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleCreatureBuff>();
		if(v.tier == 0)
			return std::string("Double creature stat buffs (choose after, one-time)");
		return "Double " + getCreatureNameForTier(v.tier) + " stat buffs (one-time)";
	}
	case CampaignBonusType::DOUBLE_INCOME:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleIncome>();
		return v.isGold ? "Double Gold Income % (one-time)" : "Double Resource Income % (one-time)";
	}
	case CampaignBonusType::DOUBLE_STARTING_RESOURCE:
	{
		const auto & v = bonus.getValue<CampaignBonusDoubleStartingResource>();
		if(v.resource == GameResID(EGameResID::NONE))
			return std::string("Double one starting resource bonus (choose after, one-time)");
		static const std::array<const char *, 7> names = {"Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold"};
		int idx = v.resource.getNum();
		if(idx >= 0 && idx < 7)
			return std::string("Double starting ") + names[idx] + " bonus (one-time)";
		return "Double starting resource bonus (one-time)";
	}
	case CampaignBonusType::RETREAT_RECOVERY:
	{
		const auto & v = bonus.getValue<CampaignBonusRetreatRecovery>();
		return "Retreat Recovery: hero recovers " + std::to_string(v.percent) + "% move & mana when re-hired after surrender/escape";
	}
	case CampaignBonusType::EXTRA_REWARD_GROUPS:
	{
		const auto & v = bonus.getValue<CampaignBonusExtraRewardGroups>();
		return "+" + std::to_string(v.groups) + " extra opening bonus picks, takes effect the stage after next (consumed after use)";
	}
	case CampaignBonusType::MONDAY_GOLD_RESERVE:
	{
		const auto & v = bonus.getValue<CampaignBonusMondayGoldReserve>();
		return "+" + std::to_string(v.percent) + "% of current gold on Monday (after income); triggers capped by town count";
	}
	case CampaignBonusType::COMPLETION_TICKET:
		return "+1 Completion Ticket (max 2). Use a ticket in Adventure Options to instantly win a non-boss stage.";
	case CampaignBonusType::SPELL_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusSpellSpecialty>();
		const auto * sp = v.spell.toSpell();
		std::string spName = sp ? sp->getNameTranslated() : "?";
		if(v.specialtyKind == 0)
			return "Enhance " + spName + " Specialty: +15% damage for this spell (permanent, stacks up to 2x).";
		else
			return "Enhance " + spName + " Specialty: strengthen the spell's buff/debuff effect (permanent, stacks up to 2x).";
	}
	case CampaignBonusType::SKILL_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusSkillSpecialty>();
		const auto * sk = LIBRARY->skillh->objects[v.skill.getNum()].get();
		std::string name = sk ? sk->getNameTranslated() : "?";
		return "Enhance " + name + " Specialty: +" + std::to_string(v.enhanceValue)
			 + " to " + name + " effect (permanent, stacks up to 2x).";
	}
	case CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE:
	{
		const auto & v = bonus.getValue<CampaignBonusBallistaSpecialty>();
		return "Enhance Ballista Specialty: +" + std::to_string(v.atkBonus) + " Attack, +"
			 + std::to_string(v.defBonus) + " Defense for Ballista (permanent, stacks up to 2x).";
	}
	}
	return "Bonus";
}

void CBonusSelection::refreshBonusSummary()
{
	std::string baseDescription = GAME->server().mi ? GAME->server().mi->getDescriptionTranslated() : "";

	if(stageRulesBox)
	{
		auto rulesPos = baseDescription.find("\n\nStage Rules:");
		if(rulesPos != std::string::npos)
			baseDescription.erase(rulesPos);
	}
	static const std::array<std::string, 6> rarityTags = {"[Junk] ", "[Common] ", "[Uncommon] ", "[Rare] ", "[Epic] ", "[Legendary] "};

	const bool inGameplay = GAME->server().getState() == EClientState::GAMEPLAY;

	// During gameplay the authoritative campaign state lives in CGameState::scenarioOps
	// (accessible via the game callback). GAME->server().si->campState is a lobby snapshot
	// that is never updated after prepareToStartGame() calls setCurrentMapBonuses(), so it
	// lacks chosenCampaignBonusesGroups for the current scenario.
	// During the pre-game lobby the callback is unavailable, so we fall back to the server si.
	const CampaignState * activeCamp = getCampaign().get();
	if(inGameplay && GAME->interface())
	{
		const StartInfo * si = GAME->interface()->cb->getStartInfo();
		if(si && si->campState)
			activeCamp = si->campState.get();
	}

	// Bonuses from all previously completed stages (roguelike only; always empty for classic campaigns)
	std::vector<std::string> persistentTexts;
	for(const auto & b : activeCamp->getPersistentBonuses())
		persistentTexts.push_back(getBonusDisplayText(b));

	// Baseline income (2% gold, 5% resource) is always present for roguelike campaigns.
	// Inject synthetic text entries so the summary always reflects the baseline.
	if(getCampaign()->isRoguelikeCampaign())
	{
		persistentTexts.push_back(getBonusDisplayText(CampaignBonus(CampaignBonusIncomeGold{20})));
		persistentTexts.push_back(getBonusDisplayText(CampaignBonus(CampaignBonusIncomeWoodOre{50})));
	}

	// Current stage's chosen bonuses.
	// During gameplay these are in chosenCampaignBonuses/Groups (not yet in persistentBonuses,
	// which only gets populated when the stage is conquered via setCurrentMapAsConquered).
	// During the lobby the player may still be choosing, so we read local selectedBonuses indices.
	std::vector<std::string> currentTexts;
	if(inGameplay)
	{
		for(const auto & b : activeCamp->getBonuses(GAME->server().campaignMap))
		{
			std::string prefix;
			if(b.roguelikeRarity >= 0 && b.roguelikeRarity < static_cast<int8_t>(rarityTags.size()))
				prefix = rarityTags[b.roguelikeRarity];
			currentTexts.push_back(prefix + getBonusDisplayText(b));
		}
	}
	else
	{
		const auto & allBonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
		for(const auto bonusId : selectedBonuses)
		{
			if(bonusId >= 0 && static_cast<size_t>(bonusId) < allBonuses.size())
			{
				const auto & b = allBonuses[bonusId];
				std::string prefix;
				if(b.roguelikeRarity >= 0 && b.roguelikeRarity < static_cast<int8_t>(rarityTags.size()))
					prefix = rarityTags[b.roguelikeRarity];
				currentTexts.push_back(prefix + getBonusDisplayText(b));
			}
		}
	}

	std::string summary = baseDescription;
	if(!summary.empty())
		summary += "\n\n";
	summary += "Selected opening bonuses:\n";

	const bool hasAny = !persistentTexts.empty() || !currentTexts.empty();
	if(!hasAny)
	{
		summary += "- None yet";
	}
	else
	{
		// When both sections are non-empty add sub-headers so it is clear which bonuses
		// come from earlier stages and which are from the stage currently being played.
		const bool showHeaders = inGameplay && !persistentTexts.empty() && !currentTexts.empty();
		if(showHeaders)
			summary += "Previous stages:\n";
		for(const auto & text : persistentTexts)
			summary += "- " + text + "\n";
		if(showHeaders)
			summary += "Current stage:\n";
		for(const auto & text : currentTexts)
			summary += "- " + text + "\n";
	}

	mapDescription->setText(summary);

	if(stageRulesBox && activeCamp->isRoguelikeCampaign() && GAME->server().campaignMap != CampaignScenarioID::NONE)
	{
		const bool isBoss = CampaignState::isBossStage(GAME->server().campaignMap);
		const auto & rawRules = activeCamp->getRawStageRules(GAME->server().campaignMap);
		const auto & promoted = activeCamp->getPromotedStageRules();

		logGlobal->info("[RulesDisplay] campaignMap=%d promotedRules=%d rawRules=%d promotionDone=%d",
			GAME->server().campaignMap.getNum(),
			static_cast<int>(promoted.size()),
			static_cast<int>(rawRules.size()),
			activeCamp->isStageRulePromotionDone() ? 1 : 0);

		std::string rulesText;
		std::string popupText;

		auto builtInRule = activeCamp->getBuiltInRule();
		if(builtInRule.has_value())
		{
			rulesText += "Rule: " + getBuiltInRuleDisplayText(*builtInRule);
			popupText += "Campaign Rule:\n" + getBuiltInRuleDisplayText(*builtInRule);
		}

		for(const auto & rule : promoted)
		{
			if(!rulesText.empty()) rulesText += "\n";
			rulesText += "[Perm] " + getStageRuleDisplayText(rule);

			if(!popupText.empty()) popupText += "\n\n";
			popupText += "[Perm] " + getStageRuleDisplayText(rule);
		}

		if(isBoss)
		{
			if(!rulesText.empty()) rulesText += "\n";
			rulesText += "BOSS STAGE: " + getBossDisplayName(activeCamp->getRoguelikeBossType());
			rulesText += "\n- Auto-adventure disabled";

			if(!popupText.empty()) popupText += "\n\n";
			popupText += "BOSS STAGE: " + getBossDisplayName(activeCamp->getRoguelikeBossType());
			popupText += "\n- Auto-adventure disabled";
		}
		if(!rawRules.empty())
		{
			if(!rulesText.empty())
				rulesText += "\n";
			rulesText += isBoss ? "Rules:" : "Stage Rules:";
			if(!popupText.empty())
				popupText += "\n\n";
			popupText += isBoss ? "Rules:" : "Stage Rules:";
			for(const auto & rule : rawRules)
			{
				rulesText += "\n- " + getStageRuleNegativeText(rule);
				popupText += "\n- " + getStageRuleNegativeText(rule);
			}
		}
		stageRulesBox->setText(rulesText);
		stageRulesPopupText = popupText;
	}

	logGlobal->trace("Bonus summary refreshed: persistent=%d current=%d",
		static_cast<int>(persistentTexts.size()), static_cast<int>(currentTexts.size()));
}

static bool isDoubleBonusType(CampaignBonusType t)
{
	return t == CampaignBonusType::DOUBLE_PRIMARY_SKILL
		|| t == CampaignBonusType::DOUBLE_HERO_EXP
		|| t == CampaignBonusType::DOUBLE_CREATURE_STACK
		|| t == CampaignBonusType::DOUBLE_CREATURE_GROWTH
		|| t == CampaignBonusType::DOUBLE_TOWN_CREATURES
		|| t == CampaignBonusType::DOUBLE_CREATURE_BUFF
		|| t == CampaignBonusType::DOUBLE_INCOME
		|| t == CampaignBonusType::DOUBLE_STARTING_RESOURCE;
}

std::vector<CampaignBonus> CBonusSelection::getBonusesForHeroPanel() const
{
	const bool inGameplay = GAME->server().getState() == EClientState::GAMEPLAY;

	const CampaignState * activeCamp = getCampaign().get();
	if(inGameplay && GAME->interface())
	{
		const StartInfo * si = GAME->interface()->cb->getStartInfo();
		if(si && si->campState)
			activeCamp = si->campState.get();
	}

	// Exclude persistent DOUBLE_* bonuses: their effects are already baked into
	// snapshot base bonuses added at persistence time (setCurrentMapAsConquered).
	// Keeping them would cause the projection helpers to re-double.
	std::vector<CampaignBonus> result;
	for(const auto & b : activeCamp->getPersistentBonuses())
		if(!isDoubleBonusType(b.getType()))
			result.push_back(b);

	if(inGameplay)
	{
		for(const auto & b : activeCamp->getBonuses(GAME->server().campaignMap))
			result.push_back(b);
	}
	else
	{
		const auto & allBonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
		for(const auto bonusId : selectedBonuses)
		{
			if(bonusId >= 0 && static_cast<size_t>(bonusId) < allBonuses.size())
				result.push_back(allBonuses[bonusId]);
		}
	}

	// Baseline income (2% gold, 5% resource) is applied in generatePlayerIncome
	// via a non-zero initial goldPct/woodOrePct. Always inject synthetic entries
	// so the hero panel reflects the full total (baseline + player bonuses).
	if(getCampaign()->isRoguelikeCampaign())
	{
		result.push_back(CampaignBonus(CampaignBonusIncomeGold{20}));
		result.push_back(CampaignBonus(CampaignBonusIncomeWoodOre{50}));
	}

	// Inject synthetic negative entries for refresh costs so the Hero Details
	// panel reflects the actual starting resources after reroll deductions.
	// This includes both the current stage's spending (refreshSpent*) and
	// cumulative costs from all previous stages (getRefreshCost*).
	if(!inGameplay && getCampaign()->isRoguelikeCampaign())
	{
		const int32_t totalGold = refreshSpentGold + prevRefreshCostGold;
		const int32_t totalOre  = refreshSpentOre  + prevRefreshCostOre;
		const int32_t totalWood = refreshSpentWood + prevRefreshCostWood;
		const int64_t totalExp  = refreshSpentExp  + prevRefreshCostExp;

		if(totalGold > 0)
			result.push_back(CampaignBonus(CampaignBonusStartingResources{GameResID(EGameResID::GOLD), -totalGold}));
		if(totalOre > 0)
			result.push_back(CampaignBonus(CampaignBonusStartingResources{GameResID(EGameResID::ORE), -totalOre}));
		if(totalWood > 0)
			result.push_back(CampaignBonus(CampaignBonusStartingResources{GameResID(EGameResID::WOOD), -totalWood}));
		if(totalExp > 0)
		{
			const auto strongestHero = HeroTypeID::CAMP_STRONGEST;
			result.push_back(CampaignBonus(CampaignBonusHeroExperience{strongestHero, static_cast<TExpType>(-totalExp)}));
		}
	}

	return result;
}

bool CBonusSelection::promptMissingBonusSelection()
{
	const auto & travel = getCampaign()->scenario(GAME->server().campaignMap).travelOptions;
	const auto & bonuses = travel.bonusesToChoose;
	const size_t kOptionsPerGroup = getCampaign()->isRoguelikeCampaign() ? 5u : 3u;
	const bool isRoguelike = getCampaign()->isRoguelikeCampaign();

	// For roguelike, use originalGroupCount; for classic, compute from bonuses
	const size_t groupCount = isRoguelike && travel.originalGroupCount > 0
		? static_cast<size_t>(travel.originalGroupCount)
		: (bonuses.empty() ? 0 : (bonuses.size() + kOptionsPerGroup - 1) / kOptionsPerGroup);

	logGlobal->info("Bonus prompt check: scenario=%d totalBonuses=%d groups=%d", GAME->server().campaignMap.getNum(), static_cast<int>(bonuses.size()), static_cast<int>(groupCount));

	if(selectedBonuses.size() != groupCount)
	{
		lastBonusScenario = GAME->server().campaignMap;
		selectedBonuses.assign(groupCount, -1);
	}

	// Initialize groupDisplayStart on first call
	if(isRoguelike && groupDisplayStart.size() != groupCount)
	{
		groupDisplayStart.resize(groupCount);
		for(size_t g = 0; g < groupCount; ++g)
			groupDisplayStart[g] = g * kOptionsPerGroup;
	}

	static const std::array<std::string, 6> rarityNames = {"Junk", "Common", "Uncommon", "Rare", "Epic", "Legendary"};
	static const std::array<std::string, 5> difficultyNames = {"Pawn", "Knight", "Rook (Hard)", "Queen (Expert)", "King (Impossible)"};

	int prevDiffValue = -1;
	std::string prevDiffTag;
	const int stageNum = GAME->server().campaignMap.getNum();
	if(stageNum > 0)
	{
		const CampaignScenarioID prevId(stageNum - 1);
		const auto prevDiff = getCampaign()->getScenarioDifficulty(prevId);
		if(prevDiff.has_value())
		{
			prevDiffValue = std::clamp(static_cast<int>(*prevDiff), 0, 4);
			prevDiffTag = " | Prev: " + difficultyNames[prevDiffValue];
		}
	}

	for(size_t group = 0; group < groupCount; ++group)
	{
		if(selectedBonuses[group] >= 0)
			continue;

		// Use groupDisplayStart for roguelike, original offset for classic
		const size_t begin = isRoguelike ? groupDisplayStart[group] : group * kOptionsPerGroup;
		const size_t end = std::min(begin + kOptionsPerGroup, bonuses.size());

		std::vector<std::string> labels;
		std::vector<int> bonusIds;

		const int8_t groupRarity = (group < travel.groupRarities.size())
			? travel.groupRarities[group]
			: (begin < bonuses.size() ? bonuses[begin].roguelikeRarity : -1);

		std::string rarityTag;
		if(groupRarity >= 0 && groupRarity < static_cast<int8_t>(rarityNames.size()))
			rarityTag = " — " + rarityNames[groupRarity];

		std::vector<std::shared_ptr<IImage>> itemIcons;
		for(size_t idx = begin; idx < end; ++idx)
		{
			labels.push_back(getBonusShortText(bonuses[idx]));
			bonusIds.push_back(static_cast<int>(idx));
			itemIcons.push_back(makeRarityIcon(groupRarity));
		}

		std::shared_ptr<CAnimImage> diffIcon;
		if(prevDiffValue >= 0)
			diffIcon = std::make_shared<CAnimImage>(
				AnimationPath::builtinTODO("GSPBUT" + std::to_string(prevDiffValue + 3) + ".DEF"),
				0, 0, 0, 0);

		// Build description with refresh bank info for roguelike
		std::string descrText = "Opening reward " + std::to_string(group + 1) + "/" + std::to_string(groupCount) + rarityTag + prevDiffTag;
		if(isRoguelike && group > 0)
		{
			descrText += " | Bank: " + std::to_string(getAccumulatedGold()) + "g "
				+ std::to_string(getAccumulatedOre()) + "o "
				+ std::to_string(getAccumulatedWood()) + "w "
				+ std::to_string(getAccumulatedExp()) + "xp";
		}

		auto window = std::make_shared<CObjectListWindow>(
			labels,
			diffIcon,
			"Choose one bonus",
			descrText,
			[this, group, bonusIds](int index)
			{
				if(index >= 0 && index < (int)bonusIds.size())
				{
					selectedBonuses[group] = bonusIds[index];
					logGlobal->info("Bonus group selected: group=%d selectedBonusId=%d", static_cast<int>(group), selectedBonuses[group]);
					updateAfterStateChange();
					startMap();
				}
			},
			0,
			itemIcons
		);

		// Right-click: show a picture-and-text popup for the hovered bonus.
		window->onPopup = [this, begin](int idx)
		{
			const auto & allBonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
			const size_t absIdx = begin + static_cast<size_t>(idx);
			if(absIdx >= allBonuses.size())
				return;
			const CampaignBonus & bonus = allBonuses[absIdx];
			std::shared_ptr<CComponent> comp;
			switch(bonus.getType())
			{
				case CampaignBonusType::SPELL:
				{
					const auto & v = bonus.getValue<CampaignBonusSpell>();
					comp = std::make_shared<CComponent>(ComponentType::SPELL, v.spell);
					break;
				}
				case CampaignBonusType::SPELL_SCROLL:
				{
					const auto & v = bonus.getValue<CampaignBonusSpellScroll>();
					comp = std::make_shared<CComponent>(ComponentType::SPELL_SCROLL, v.spell);
					break;
				}
				case CampaignBonusType::MONSTER:
				{
					const auto & v = bonus.getValue<CampaignBonusCreatures>();
					comp = std::make_shared<CComponent>(ComponentType::CREATURE, v.creature, static_cast<int>(v.amount));
					break;
				}
				case CampaignBonusType::ARTIFACT:
				{
					const auto & v = bonus.getValue<CampaignBonusArtifact>();
					comp = std::make_shared<CComponent>(ComponentType::ARTIFACT, v.artifact);
					break;
				}
				case CampaignBonusType::PRIMARY_SKILL:
				{
					const auto & v = bonus.getValue<CampaignBonusPrimarySkill>();
					for(int i = 0; i < (int)v.amounts.size(); ++i)
					{
						if(v.amounts[i] != 0)
						{
							comp = std::make_shared<CComponent>(ComponentType::PRIM_SKILL, PrimarySkill(i), v.amounts[i]);
							break;
						}
					}
					break;
				}
				case CampaignBonusType::SECONDARY_SKILL:
				{
					const auto & v = bonus.getValue<CampaignBonusSecondarySkill>();
					comp = std::make_shared<CComponent>(ComponentType::SEC_SKILL, v.skill, v.mastery);
					break;
				}
				case CampaignBonusType::RESOURCE:
				{
					const auto & v = bonus.getValue<CampaignBonusStartingResources>();
					GameResID displayRes = v.resource;
					if(v.resource.toEnum() == EGameResID::COMMON)
						displayRes = GameResID(EGameResID::WOOD);
					else if(v.resource.toEnum() == EGameResID::RARE)
						displayRes = GameResID(EGameResID::CRYSTAL);
					comp = std::make_shared<CComponent>(ComponentType::RESOURCE, displayRes, v.amount);
					break;
				}
				case CampaignBonusType::CREATURE_UPGRADE:
				{
					const auto & v = bonus.getValue<CampaignBonusCreatureUpgrade>();
					comp = std::make_shared<CComponent>(ComponentType::CREATURE, v.toCreature, 0);
					break;
				}
				case CampaignBonusType::TOWN_CREATURES:
					break;
				default:
					break;
			}
			const std::string text = getBonusDisplayText(bonus);
			if(comp)
				CRClickPopup::createAndPush(text, comp);
			else
				CRClickPopup::createAndPush(text);
		};

		// --- Add 4 refresh buttons for roguelike mode ---
		if(isRoguelike)
		{
			activeRefreshWidgets.clear();

			// Build list of currently selected bonuses for conflict checking
			std::vector<CampaignBonus> currentSelections;
			for(size_t g = 0; g < selectedBonuses.size(); ++g)
			{
				if(selectedBonuses[g] >= 0 && static_cast<size_t>(selectedBonuses[g]) < bonuses.size())
					currentSelections.push_back(bonuses[static_cast<size_t>(selectedBonuses[g])]);
			}
			const auto & persistentBonusList = getCampaign()->getPersistentBonuses();

			const int32_t bankGold = getAccumulatedGold();
			const int32_t bankOre  = getAccumulatedOre();
			const int32_t bankWood = getAccumulatedWood();
			const int64_t bankExp  = getAccumulatedExp();

			struct RefreshBtnInfo { std::string label; int64_t cost; int64_t bank; int type; };
			std::array<RefreshBtnInfo, 4> btnInfos = {{
				{"-" + std::to_string(REFRESH_COST_GOLD) + "g",  REFRESH_COST_GOLD, bankGold, 0},
				{"-" + std::to_string(REFRESH_COST_ORE)  + " ore",  REFRESH_COST_ORE,  bankOre,  1},
				{"-" + std::to_string(REFRESH_COST_WOOD) + " wood", REFRESH_COST_WOOD, bankWood, 2},
				{"-" + std::to_string(REFRESH_COST_EXP)  + " xp",  REFRESH_COST_EXP,  bankExp,  3},
			}};

			for(int bi = 0; bi < 4; ++bi)
			{
				const auto & info = btnInfos[bi];
				const int btnX = 6 + bi * 73;
				const int btnY = 382;
				const bool canAfford = info.bank >= info.cost;

				auto bg = std::make_shared<TransparentFilledRectangle>(
					Rect(btnX, btnY, 70, 16),
					ColorRGBA(0, 0, 0, canAfford ? 255 : 180),
					canAfford ? ColorRGBA(180, 160, 100) : ColorRGBA(80, 80, 80));
				window->addChild(bg.get(), true);
				activeRefreshWidgets.push_back(bg);

				auto lbl = std::make_shared<CLabel>(btnX + 35, btnY + 8, FONT_TINY, ETextAlignment::CENTER,
					canAfford ? Colors::WHITE : Colors::ORANGE,
					info.label);
				window->addChild(lbl.get(), true);
				activeRefreshWidgets.push_back(lbl);

				if(canAfford)
				{
					const int refreshType = info.type;
					auto clickArea = std::make_shared<LRClickableArea>(Rect(btnX, btnY, 70, 16),
						[this, group, refreshType, currentSelections, persistentBonusList]()
					{
						switch(refreshType)
						{
							case 0: refreshSpentGold += REFRESH_COST_GOLD; break;
							case 1: refreshSpentOre  += REFRESH_COST_ORE;  break;
							case 2: refreshSpentWood += REFRESH_COST_WOOD; break;
							case 3: refreshSpentExp  += REFRESH_COST_EXP;  break;
						}

						const auto & travel = getCampaign()->scenario(GAME->server().campaignMap).travelOptions;
						const auto & latestBonuses = travel.bonusesToChoose;
						const size_t kOpts = 5u;
						const size_t totalGroupsInPool = latestBonuses.size() / kOpts;

						const int8_t wantedRarity = (group < travel.groupRarities.size())
							? travel.groupRarities[group] : -1;

						logGlobal->info("Refresh: group=%d wantedRarity=%d usedPool=%d totalPool=%d refreshSpent(g=%d o=%d w=%d e=%lld)",
							static_cast<int>(group), static_cast<int>(wantedRarity),
							static_cast<int>(usedPoolGroups.size()), static_cast<int>(totalGroupsInPool),
							refreshSpentGold, refreshSpentOre, refreshSpentWood, static_cast<long long>(refreshSpentExp));

						bool found = false;
						const size_t originalGroupCount = static_cast<size_t>(travel.originalGroupCount > 0 ? travel.originalGroupCount : 0);

						// Scan all pool groups (skip original groups and already-used ones)
						for(int attempt = 0; attempt < 2 && !found; ++attempt)
						{
							const auto & curTravel = getCampaign()->scenario(GAME->server().campaignMap).travelOptions;
							const size_t curTotalGroups = curTravel.bonusesToChoose.size() / kOpts;

							for(size_t gi = originalGroupCount; gi < curTotalGroups; ++gi)
							{
								if(usedPoolGroups.count(gi))
									continue;

								const auto & latestTravel = getCampaign()->scenario(GAME->server().campaignMap).travelOptions;

								if(wantedRarity >= 0 && gi < latestTravel.groupRarities.size()
									&& latestTravel.groupRarities[gi] != wantedRarity)
									continue;

								const size_t candidateStart = gi * kOpts;
								const auto & latest = latestTravel.bonusesToChoose;
								if(candidateStart + kOpts > latest.size())
									continue;

								if(!groupHasConflict(latest, candidateStart, kOpts, currentSelections, persistentBonusList))
								{
									const int8_t candidateRarity = (gi < latestTravel.groupRarities.size())
										? latestTravel.groupRarities[gi] : -1;
									logGlobal->info("Refresh: FOUND group=%d candidateGroup=%d begin=%d candidateRarity=%d bonusRarity=%d",
										static_cast<int>(group), static_cast<int>(gi),
										static_cast<int>(candidateStart), static_cast<int>(candidateRarity),
										(candidateStart < latest.size()) ? static_cast<int>(latest[candidateStart].roguelikeRarity) : -1);
									usedPoolGroups.insert(gi);
									groupDisplayStart[group] = candidateStart;
									found = true;
									break;
								}
							}

							if(!found && attempt == 0)
							{
								auto * mutableCamp = const_cast<CampaignState *>(getCampaign().get());
								mutableCamp->appendRefreshGroups(GAME->server().campaignMap, 10, wantedRarity);
							}
						}

						if(!found)
							logGlobal->warn("Refresh: could not find conflict-free group");

						// Update the bonus list hash BEFORE calling updateAfterStateChange,
						// so createBonusesIcons() won't mistake the size growth from
						// appendRefreshGroups as an ABANDON_STAGE reroll and wipe refresh state.
						{
							const auto & updatedBonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
							size_t freshHash = updatedBonuses.size();
							for(size_t hi = 0; hi < updatedBonuses.size(); ++hi)
								freshHash ^= std::hash<int>{}(static_cast<int>(updatedBonuses[hi].getType())) * (hi + 1) * 2654435761u;
							lastBonusListHash = freshHash;
						}

						activeRefreshWidgets.clear();
						ENGINE->windows().popWindows(1);
						updateAfterStateChange();
						promptMissingBonusSelection();
					});
					window->addChild(clickArea.get(), true);
					activeRefreshWidgets.push_back(clickArea);
				}
			}
		}

		ENGINE->windows().pushWindow(window);
		logGlobal->info("Bonus prompt opened: group=%d choices=%d begin=%d", static_cast<int>(group), static_cast<int>(labels.size()), static_cast<int>(begin));
		return true;
	}

	return false;
}

// ---------------------------------------------------------------------------
// Projected army slot: creature type + merged count (native + bonuses).
// ---------------------------------------------------------------------------
using ProjectedArmy = std::vector<std::pair<CreatureID, int>>;

/// Staged army overflow resolution: indices to remove + native creatures to exclude.
struct ArmyResolutionPending
{
	std::vector<int>        removals;    // persistent bonus indices to remove
	std::vector<CreatureID> exclusions;  // native creature types to exclude permanently
};

// Build the full projected army, treating removedPersistentIndices as already gone and
// stagedExclusions as if EXCLUDE_CREATURE bonuses were already added for them.
// Each entry is (creature_type, total_count_across_all_sources).  No duplicate types.
static ProjectedArmy buildProjectedArmy(
	const CampaignState & campaign,
	const std::vector<int> & currentSelections,
	CampaignScenarioID mapId,
	const std::set<int> & removedPersistentIndices,
	const std::set<CreatureID> & stagedExclusions = std::set<CreatureID>{})
{
	ProjectedArmy army;

	auto findIdx = [&](CreatureID cid) -> int
	{
		for(int i = 0; i < static_cast<int>(army.size()); ++i)
			if(army[i].first == cid) return i;
		return -1;
	};

	auto addCreature = [&](CreatureID cid, int amount)
	{
		const int idx = findIdx(cid);
		if(idx >= 0) army[idx].second += amount;
		else army.emplace_back(cid, amount);
	};

	auto removeCreatureType = [&](CreatureID cid)
	{
		const int idx = findIdx(cid);
		if(idx >= 0) army.erase(army.begin() + idx);
	};

	// Change fromCreature slot to toCreature, merging if toCreature already has a slot.
	auto applyUpgrade = [&](CreatureID from, CreatureID to)
	{
		const int fromIdx = findIdx(from);
		if(fromIdx < 0) return; // fromCreature not in army – upgrade is a no-op
		const int toIdx = findIdx(to);
		if(toIdx >= 0)
		{
			army[toIdx].second += army[fromIdx].second;
			army.erase(army.begin() + fromIdx);
		}
		else
		{
			army[fromIdx].first = to;
		}
	};

	// 1. Hero native starting stacks.
	const HeroTypeID lockedHero = campaign.getLockedHero();
	if(lockedHero.hasValue())
	{
		if(campaign.hasFixedHeroArmy(lockedHero))
		{
			for(const auto & [cid, count] : campaign.getFixedHeroArmy(lockedHero))
				addCreature(cid, count);
		}
		else
		{
			const auto * heroType = lockedHero.toHeroType();
			if(heroType)
				for(const auto & stack : heroType->initialArmy)
					if(stack.minAmount > 0 && stack.creature.getNum() >= 0)
						addCreature(stack.creature, static_cast<int>((stack.minAmount + stack.maxAmount + 1) / 2));
		}
	}

	// 2. Apply staged exclusions (locally pending, not yet on server) + committed
	//    EXCLUDE_CREATURE persistent bonuses. Must happen before MONSTER bonuses so
	//    that the MONSTER bonus can still add creatures of the excluded type back.
	for(const CreatureID & excCid : stagedExclusions)
		removeCreatureType(excCid);

	const auto & persistent = campaign.getPersistentBonuses();
	for(int i = 0; i < static_cast<int>(persistent.size()); ++i)
	{
		if(removedPersistentIndices.count(i)) continue;
		if(persistent[i].getType() == CampaignBonusType::EXCLUDE_CREATURE)
			removeCreatureType(persistent[i].getValue<CampaignBonusExcludeCreature>().creature);
	}

	// 3. Persistent MONSTER and CREATURE_UPGRADE bonuses (skip removed ones).
	for(int i = 0; i < static_cast<int>(persistent.size()); ++i)
	{
		if(removedPersistentIndices.count(i)) continue;
		const auto & pb = persistent[i];
		if(pb.getType() == CampaignBonusType::MONSTER)
		{
			const auto & v = pb.getValue<CampaignBonusCreatures>();
			addCreature(v.creature, v.amount);
		}
		else if(pb.getType() == CampaignBonusType::CREATURE_UPGRADE)
		{
			const auto & v = pb.getValue<CampaignBonusCreatureUpgrade>();
			applyUpgrade(v.fromCreature, v.toCreature);
		}
	}

	// 4. Current stage's selected bonuses (not yet committed to persistent).
	const auto & allBonuses = campaign.scenario(mapId).travelOptions.bonusesToChoose;
	for(int selId : currentSelections)
	{
		if(selId < 0 || static_cast<size_t>(selId) >= allBonuses.size()) continue;
		const auto & b = allBonuses[selId];
		if(b.getType() == CampaignBonusType::MONSTER)
		{
			const auto & v = b.getValue<CampaignBonusCreatures>();
			addCreature(v.creature, v.amount);
		}
		else if(b.getType() == CampaignBonusType::CREATURE_UPGRADE)
		{
			const auto & v = b.getValue<CampaignBonusCreatureUpgrade>();
			applyUpgrade(v.fromCreature, v.toCreature);
		}
	}

	return army;
}

/// Walk the persistent + optional stage CREATURE_UPGRADE chain to find the original
/// native (hero initial-army) creature that leads to `target` after upgrades.
/// Returns an invalid CreatureID if no native origin is found.
/// `stageUpgrades` is a flat list of stage CampaignBonusType::CREATURE_UPGRADE entries
/// that should also be considered (pass an empty span to restrict to persistent only).
static CreatureID findNativeBase(const CampaignState & campaign, CreatureID target,
	const std::vector<CampaignBonus> & stageUpgrades = {})
{
	const HeroTypeID lockedHero = campaign.getLockedHero();
	if(!lockedHero.hasValue()) return CreatureID();
	const auto * heroType = lockedHero.toHeroType();
	if(!heroType) return CreatureID();

	// Direct: is target itself a native creature?
	for(const auto & stack : heroType->initialArmy)
		if(stack.creature == target && stack.minAmount > 0)
			return target;

	// Indirect via persistent CREATURE_UPGRADE chain.
	for(const auto & pb : campaign.getPersistentBonuses())
	{
		if(pb.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
		const auto & v = pb.getValue<CampaignBonusCreatureUpgrade>();
		if(v.toCreature == target)
		{
			const CreatureID base = findNativeBase(campaign, v.fromCreature, stageUpgrades);
			if(base.getNum() >= 0) return base;
		}
	}

	// Indirect via stage CREATURE_UPGRADE bonuses selected this turn.
	for(const auto & sb : stageUpgrades)
	{
		if(sb.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
		const auto & v = sb.getValue<CampaignBonusCreatureUpgrade>();
		if(v.toCreature == target)
		{
			const CreatureID base = findNativeBase(campaign, v.fromCreature, stageUpgrades);
			if(base.getNum() >= 0) return base;
		}
	}
	return CreatureID(); // no native origin
}

bool CBonusSelection::promptArmyOverflowResolution()
{
	if(!getCampaign() || !getCampaign()->isRoguelikeCampaign())
		return false;
	if(getCampaign()->hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
		return false;

	auto pending = std::make_shared<ArmyResolutionPending>();
	return doArmyOverflowStep(pending);
}

bool CBonusSelection::doArmyOverflowStep(std::shared_ptr<ArmyResolutionPending> pending)
{
	if(!getCampaign())
		return false;

	const std::set<int>        removedSet (pending->removals.begin(),   pending->removals.end());
	const std::set<CreatureID> excludedSet(pending->exclusions.begin(), pending->exclusions.end());

	const ProjectedArmy armyNow = buildProjectedArmy(
		*getCampaign(), selectedBonuses, GAME->server().campaignMap,
		removedSet, excludedSet);
	const int slots = static_cast<int>(armyNow.size());
	const int maxSlots = getCampaign()->hasBuiltInRule(RoguelikeBuiltInRuleType::SINGLE_SLOT_DOUBLE_GROWTH)
		? 1 : GameConstants::ARMY_SIZE;

	if(slots <= maxSlots)
	{
		// Army fits. Commit all pending changes in one server batch.
		if(!pending->removals.empty() || !pending->exclusions.empty())
		{
			pendingArmyRemovalCount      = 1;
			pendingArmyOverflowResolution = true;
			logGlobal->info("Army overflow resolved: sending batch (%d removals, %d exclusions) to server",
				static_cast<int>(pending->removals.size()),
				static_cast<int>(pending->exclusions.size()));
			GAME->server().sendArmyOverflowResolution(pending->removals, pending->exclusions);
		}
		return !pending->removals.empty() || !pending->exclusions.empty();
	}

	// ── Build one "elimination plan" per creature in the army ─────────────────
	//
	// A creature may exist from multiple sources simultaneously:
	//   • Hero native starting army        → needs EXCLUDE_CREATURE
	//   • Persistent MONSTER bonus(es)     → need persistent bonus removal(s)
	//   • Current-stage MONSTER bonus      → needs stage-group deselection
	//
	// The old A/B/C approach tried only ONE source per creature, so creatures
	// reachable from multiple sources were silently dropped from the dialog.
	// The new plan-based approach collects ALL sources and applies them together,
	// so every creature always gets a dialog entry as long as eliminating all
	// its sources actually frees a slot.

	const auto & persistent      = getCampaign()->getPersistentBonuses();
	const auto & allStageBonuses =
		getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;

	// Stage CREATURE_UPGRADE bonuses currently selected (needed by findNativeBase).
	std::vector<CampaignBonus> stageUpgrades;
	for(int absIdx : selectedBonuses)
	{
		if(absIdx < 0 || absIdx >= static_cast<int>(allStageBonuses.size())) continue;
		if(allStageBonuses[absIdx].getType() == CampaignBonusType::CREATURE_UPGRADE)
			stageUpgrades.push_back(allStageBonuses[absIdx]);
	}

	// Each bonus group always has exactly 5 options in the roguelike scheme.
	static constexpr int OPTIONS_PER_GROUP = 5;

	// Given a MONSTER bonus that starts with creature `start`, compute the final
	// creature type after all current upgrade chains (persistent + selected stage) are applied.
	// This mirrors the logic in buildProjectedArmy: upgrades are applied iteratively.
	auto getUpgradedCreature = [&](CreatureID start) -> CreatureID
	{
		CreatureID cur = start;
		bool changed = true;
		while(changed)
		{
			changed = false;
			for(const auto & pb : persistent)
			{
				if(pb.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
				const auto & v = pb.getValue<CampaignBonusCreatureUpgrade>();
				if(v.fromCreature == cur) { cur = v.toCreature; changed = true; break; }
			}
			if(changed) continue;
			for(int absIdx : selectedBonuses)
			{
				if(absIdx < 0 || absIdx >= static_cast<int>(allStageBonuses.size())) continue;
				if(allStageBonuses[absIdx].getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
				const auto & v = allStageBonuses[absIdx].getValue<CampaignBonusCreatureUpgrade>();
				if(v.fromCreature == cur) { cur = v.toCreature; changed = true; break; }
			}
		}
		return cur;
	};

	struct EliminationPlan
	{
		CreatureID              cid;
		int                     count           = 0;
		std::vector<int>        removeIndices;  // persistent bonus indices to remove
		std::vector<CreatureID> excludes;       // native creatures to permanently exclude
		std::vector<int>        deselectGroups; // stage-bonus group indices to deselect
	};
	std::vector<EliminationPlan> plans;

	for(const auto & [cid, cnt] : armyNow)
	{
		EliminationPlan plan;
		plan.cid   = cid;
		plan.count = cnt;

		// ── Collect persistent MONSTER sources ──────────────────────────────
		// A persistent MONSTER bonus for creature X is a source of `cid` if,
		// after applying all upgrade chains, X becomes `cid`.
		for(int i = 0; i < static_cast<int>(persistent.size()); ++i)
		{
			if(removedSet.count(i)) continue;
			if(persistent[i].getType() != CampaignBonusType::MONSTER) continue;

			const auto & v = persistent[i].getValue<CampaignBonusCreatures>();
			if(getUpgradedCreature(v.creature) == cid)
				plan.removeIndices.push_back(i);
		}

		// ── Collect stage MONSTER sources ────────────────────────────────────
		// Same logic: a stage MONSTER bonus for X is a source of `cid` if X upgrades to cid.
		for(int absIdx : selectedBonuses)
		{
			if(absIdx < 0 || absIdx >= static_cast<int>(allStageBonuses.size())) continue;
			if(allStageBonuses[absIdx].getType() != CampaignBonusType::MONSTER) continue;

			const auto & v = allStageBonuses[absIdx].getValue<CampaignBonusCreatures>();
			if(getUpgradedCreature(v.creature) == cid)
				plan.deselectGroups.push_back(absIdx / OPTIONS_PER_GROUP);
		}

		// ── Collect native source ─────────────────────────────────────────────
		// cid is "native" if the hero's initial army has a creature that upgrades to cid.
		{
			const CreatureID nativeBase = findNativeBase(*getCampaign(), cid, stageUpgrades);
			if(nativeBase.getNum() >= 0 && !excludedSet.count(nativeBase))
			{
				bool alreadyExcluded = false;
				for(const auto & pb : persistent)
				{
					if(pb.getType() != CampaignBonusType::EXCLUDE_CREATURE) continue;
					if(pb.getValue<CampaignBonusExcludeCreature>().creature == nativeBase)
					{ alreadyExcluded = true; break; }
				}
				if(!alreadyExcluded)
					plan.excludes.push_back(nativeBase);
			}
		}

		// ── Verify the combined plan actually frees a slot ───────────────────
		{
			std::set<int>        testRemove  = removedSet;
			for(int r : plan.removeIndices) testRemove.insert(r);
			std::set<CreatureID> testExclude = excludedSet;
			for(const auto & ec : plan.excludes) testExclude.insert(ec);
			std::vector<int>     testSel     = selectedBonuses;
			for(int g : plan.deselectGroups)
				if(g >= 0 && g < static_cast<int>(testSel.size())) testSel[g] = -1;

			const ProjectedArmy armyAfter = buildProjectedArmy(
				*getCampaign(), testSel, GAME->server().campaignMap,
				testRemove, testExclude);

			if(static_cast<int>(armyAfter.size()) < slots)
				plans.push_back(std::move(plan));
			else
				logGlobal->warn(
					"doArmyOverflowStep: combined plan does not free a slot for creature %d",
					cid.getNum());
		}
	}

	if(plans.empty())
	{
		logGlobal->warn("doArmyOverflowStep: %d/%d slots overflow but no elimination plan works",
			slots, maxSlots);
		return false;
	}

	logGlobal->info("doArmyOverflowStep: %d/%d slots, %d plan(s)",
		slots, maxSlots, static_cast<int>(plans.size()));

	std::vector<std::string> labels;
	for(const auto & plan : plans)
	{
		std::string label = std::to_string(plan.count) + " "
			+ plan.cid.toCreature()->getNamePluralTranslated();
		labels.push_back(std::move(label));
	}

	const std::string title = (maxSlots == 1) ? "One-Stack Army" : "Army Overflow";
	const std::string desc  = (maxSlots == 1)
		? "One-Stack Army: you may only keep 1 creature type (" + std::to_string(slots) + " present). Remove one:"
		: "Too many creature types (" + std::to_string(slots) + "/" + std::to_string(maxSlots) + "). Remove one:";

	auto window = std::make_shared<CObjectListWindow>(
		labels, nullptr, title, desc,
		[this, plans, pending](int index)
		{
			if(index < 0 || index >= static_cast<int>(plans.size())) return;
			const auto & plan = plans[index];

			// Apply all actions from the chosen elimination plan.
			for(int r : plan.removeIndices)
			{
				logGlobal->info("doArmyOverflowStep: remove persistent bonus idx %d", r);
				pending->removals.push_back(r);
			}
			for(const auto & ec : plan.excludes)
			{
				logGlobal->info("doArmyOverflowStep: exclude native creature %d", ec.getNum());
				pending->exclusions.push_back(ec);
			}
			for(int g : plan.deselectGroups)
			{
				if(g >= 0 && g < static_cast<int>(selectedBonuses.size()))
				{
					logGlobal->info("doArmyOverflowStep: deselect stage group %d", g);
					selectedBonuses[g] = -1;
				}
			}

			const bool stillOverflow = doArmyOverflowStep(pending);
			if(!stillOverflow && !plan.deselectGroups.empty())
				updateAfterStateChange();
		});
	window->disableCancel();
	ENGINE->windows().pushWindow(window);
	return true;
}



CBonusSelection::CBonusSelection()
	: CWindowObject(BORDERED)
{
	OBJECT_CONSTRUCTION;

	setBackground(getCampaign()->getRegions().getBackgroundName());

	panelBackground = std::make_shared<CPicture>(ImagePath::builtin("CAMPBRF.BMP"), 456, 6);

	const auto & playVideo = [this]()
	{
		ENGINE->windows().createAndPushWindow<CPrologEpilogVideo>(
			getCampaign()->scenario(GAME->server().campaignMap).prolog,
			[this]() { redraw(); } );
	};

	buttonStart = std::make_shared<CButton>(
		Point(475, 536), AnimationPath::builtin("CBBEGIB.DEF"), CButton::tooltip(), std::bind(&CBonusSelection::startMap, this), EShortcut::GLOBAL_ACCEPT
		);
	buttonRestart = std::make_shared<CButton>(Point(475, 536), AnimationPath::builtin("CBRESTB.DEF"), CButton::tooltip(), std::bind(&CBonusSelection::restartMap, this), EShortcut::GLOBAL_ACCEPT);

	buttonVideo = std::make_shared<CButton>(Point(705, 214), AnimationPath::builtin("CBVIDEB.DEF"), CButton::tooltip(), playVideo, EShortcut::LOBBY_REPLAY_VIDEO);
	buttonBack = std::make_shared<CButton>(Point(624, 536), AnimationPath::builtin("CBCANCB.DEF"), CButton::tooltip(), std::bind(&CBonusSelection::goBack, this), EShortcut::GLOBAL_CANCEL);

	campaignName = std::make_shared<CLabel>(481, 28, FONT_BIG, ETextAlignment::TOPLEFT, Colors::YELLOW, GAME->server().si->getCampaignName(), 250);

	iconsMapSizes = std::make_shared<CAnimImage>(AnimationPath::builtin("SCNRMPSZ"), 4, 0, 735, 26);

	if(getCampaign()->isRoguelikeCampaign())
	{
		const auto bossType = getCampaign()->getRoguelikeBossType();
		auto bossName = getBossDisplayName(bossType);

		bossLabel = std::make_shared<CLabel>(
			628, 65, FONT_SMALL, ETextAlignment::TOPCENTER, Colors::ORANGE,
			"Final Boss: " + bossName);

		bossMechanicsBox = std::make_shared<CTextBox>(
			getBossMechanicsText(bossType), Rect(480, 80, 286, 44), 0,
			FONT_TINY, ETextAlignment::TOPLEFT, Colors::YELLOW);

		stageRulesBox = std::make_shared<CTextBox>("", Rect(480, 126, 286, 80), 0, FONT_TINY, ETextAlignment::TOPLEFT, Colors::WHITE);

		stageRulesClickArea = std::make_shared<LRClickableArea>(
			Rect(480, 126, 286, 80),
			nullptr,
			[this]() {
				if(!stageRulesPopupText.empty())
					CRClickPopup::createAndPush(stageRulesPopupText);
			});
	}
	else
	{
		labelCampaignDescription = std::make_shared<CLabel>(481, 63, FONT_SMALL, ETextAlignment::TOPLEFT, Colors::YELLOW, LIBRARY->generaltexth->allTexts[38]);
		campaignDescription = std::make_shared<CTextBox>(getCampaign()->getDescriptionTranslated(), Rect(480, 86, 286, 117), 1);
	}

	bool videoButtonActive = GAME->server().getState() == EClientState::GAMEPLAY;
	int availableSpace = videoButtonActive ? 225 : 285;
	mapName = std::make_shared<CLabel>(481, 219, FONT_BIG, ETextAlignment::TOPLEFT, Colors::YELLOW, GAME->server().mi->getNameTranslated(), availableSpace);
	labelMapDescription = std::make_shared<CLabel>(481, 253, FONT_SMALL, ETextAlignment::TOPLEFT, Colors::YELLOW, LIBRARY->generaltexth->allTexts[496]);
	mapDescription = std::make_shared<CTextBox>("", Rect(480, 276, 286, 112), 1);

	labelChooseBonus = std::make_shared<CLabel>(475, 432, FONT_SMALL, ETextAlignment::TOPLEFT, Colors::WHITE, LIBRARY->generaltexth->allTexts[71]);
	groupBonuses.clear();

	flagbox = std::make_shared<CFlagBox>(Rect(486, 407, 335, 23));

	std::vector<std::string> difficulty;
	std::string difficultyString = LIBRARY->generaltexth->allTexts[492];
	boost::split(difficulty, difficultyString, boost::is_any_of(" "));
	labelDifficulty = std::make_shared<CLabel>(724, settings["general"]["enableUiEnhancements"].Bool() ? 457 : 432, FONT_MEDIUM, ETextAlignment::TOPCENTER, Colors::WHITE, difficulty.back());

	for(size_t b = 0; b < difficultyIcons.size(); ++b)
	{
		difficultyIcons[b] = std::make_shared<CAnimImage>(AnimationPath::builtinTODO("GSPBUT" + std::to_string(b + 3) + ".DEF"), 0, 0, 709, settings["general"]["enableUiEnhancements"].Bool() ? 480 : 455);
		difficultyIconAreas[b] = std::make_shared<LRClickableArea>(difficultyIcons[b]->pos - pos.topLeft(), nullptr, [b]() { CRClickPopup::createAndPush(LIBRARY->generaltexth->zelp[24 + b].second); });
	}

	if(getCampaign()->playerSelectedDifficulty())
	{
		Point posLeft = settings["general"]["enableUiEnhancements"].Bool() ? Point(693, 495) : Point(694, 508);
		Point posRight = settings["general"]["enableUiEnhancements"].Bool() ? Point(739, 495) : Point(738, 508);

		buttonDifficultyLeft = std::make_shared<CButton>(posLeft, AnimationPath::builtin("SCNRBLF.DEF"), CButton::tooltip(), std::bind(&CBonusSelection::decreaseDifficulty, this), EShortcut::MOVE_LEFT);
		buttonDifficultyRight = std::make_shared<CButton>(posRight, AnimationPath::builtin("SCNRBRT.DEF"), CButton::tooltip(), std::bind(&CBonusSelection::increaseDifficulty, this), EShortcut::MOVE_RIGHT);
	}

	// ── Quick Dominance Victory checkbox (roguelike only) ──────────────────
	// Placed to the LEFT of the difficulty icon/arrows area (which is at x≈693).
	// Matches the vertical position of the difficulty label for visual alignment.
	if(getCampaign()->isRoguelikeCampaign())
	{
		const int qdvY = settings["general"]["enableUiEnhancements"].Bool() ? 457 : 432;
		checkboxQuickDominance = std::make_shared<CToggleButton>(
			Point(490, qdvY),
			AnimationPath::builtin("lobby/checkboxSmall"),
			CButton::tooltip(
				LIBRARY->generaltexth->translate("vcmi.roguelike.quickDominanceWin.hover"),
				LIBRARY->generaltexth->translate("vcmi.roguelike.quickDominanceWin.help")),
			[this](bool on){
				getCampaign()->setQuickDominanceVictory(on);
				GAME->server().setRoguelikeQuickDominance(on);
				redraw();
			});
		// Default to ON; sync state to server
		const bool currentVal = getCampaign()->getQuickDominanceVictory();
		const bool initialVal = currentVal ? currentVal : true;
		checkboxQuickDominance->setSelected(initialVal);
		if(!currentVal)
		{
			getCampaign()->setQuickDominanceVictory(true);
			GAME->server().setRoguelikeQuickDominance(true);
		}

		labelQuickDominance = std::make_shared<CLabel>(
			511, qdvY + 2, FONT_SMALL, ETextAlignment::TOPLEFT,
			Colors::YELLOW,
			LIBRARY->generaltexth->translate("vcmi.roguelike.quickDominanceWin.label"));

		// ── Auto Adventure checkbox (roguelike only) ────────────────────────
		const int aaY = qdvY + 20;
		checkboxAutoAdventure = std::make_shared<CToggleButton>(
			Point(490, aaY),
			AnimationPath::builtin("lobby/checkboxSmall"),
			CButton::tooltip("Auto Adventure",
			    "When enabled, clicking Start will first attempt to auto-complete\n"
			    "the stage based on a probability roll. If it fails, you play manually."),
			[this](bool on){
				getCampaign()->setAutoAdventureCheckbox(on);
				GAME->server().setRoguelikeAutoAdventure(on);
				redraw();
			});
		checkboxAutoAdventure->setSelected(getCampaign()->getAutoAdventureCheckbox());

		labelAutoAdventure = std::make_shared<CLabel>(
			511, aaY + 2, FONT_SMALL, ETextAlignment::TOPLEFT,
			Colors::YELLOW, "Auto Adventure");

		const int diff = std::clamp(static_cast<int>(GAME->server().si->difficulty), 0, 4);
		const int winChance = getCampaign()->getAutoAdventureWinChance(diff);
		labelAutoAdventureProb = std::make_shared<CLabel>(
			620, aaY + 2, FONT_SMALL, ETextAlignment::TOPLEFT,
			Colors::WHITE, "Win: " + std::to_string(winChance) + "%");

	}

	if(!getCampaign()->isRoguelikeCampaign())
	{
		for(auto scenarioID : getCampaign()->allScenarios())
		{
			if(getCampaign()->isAvailable(scenarioID))
				regions.push_back(std::make_shared<CRegion>(scenarioID, true, true, false, getCampaign()->getRegions()));
			else if(getCampaign()->isConquered(scenarioID)) //display as striped
				regions.push_back(std::make_shared<CRegion>(scenarioID, false, false, false, getCampaign()->getRegions()));
			else
				regions.push_back(std::make_shared<CRegion>(scenarioID, false, false, true, getCampaign()->getRegions()));
		}
	}

	if (!getCampaign()->getMusic().empty())
		ENGINE->music().playMusic( getCampaign()->getMusic(), true, false);

	if(GAME->server().getState() != EClientState::GAMEPLAY && settings["general"]["enableUiEnhancements"].Bool()
		&& !getCampaign()->isRoguelikeCampaign())
	{
		tabExtraOptions = std::make_shared<ExtraOptionsTab>();
		tabExtraOptions->recActions = UPDATE | SHOWALL | LCLICK | RCLICK_POPUP;
		tabExtraOptions->recreate(true);
		tabExtraOptions->setEnabled(false);
		buttonExtraOptions = std::make_shared<CButton>(Point(643, 431), AnimationPath::builtin("GSPBUT2.DEF"), LIBRARY->generaltexth->zelp[46], [this]{ tabExtraOptions->setEnabled(!tabExtraOptions->isActive()); ENGINE->windows().totalRedraw(); }, EShortcut::LOBBY_EXTRA_OPTIONS);
		buttonExtraOptions->setTextOverlay(LIBRARY->generaltexth->translate("vcmi.optionsTab.extraOptions.hover"), FONT_SMALL, Colors::WHITE);
	}

	// Show carry-over bonus state (and lives counter) on the left side for roguelike
	// campaigns where the region map is not displayed and the left side would otherwise
	// be empty.  We always create this panel for roguelike campaigns so that the lives
	// counter is visible from stage 1 onward.
	// Uses persistent + current stage bonuses (same logic as right-side refreshBonusSummary).
	if(getCampaign()->isRoguelikeCampaign())
	{
		const HeroTypeID lockedHero = getCampaign()->getLockedHero();
		std::vector<CampaignBonus> bonusesForPanel = getBonusesForHeroPanel();

		// Viewport height: from y=5 down to the bottom of the right-side
		// stage panel (CAMPBRF.BMP placed at y=6, extends to ~y=590).
		constexpr int PANEL_TOP    = 5;
		constexpr int PANEL_BOTTOM = 590;
		constexpr int VIEWPORT_H   = PANEL_BOTTOM - PANEL_TOP;
		const int diff = std::clamp(static_cast<int>(GAME->server().si->difficulty), 0, 4);
		const int winChance = getCampaign()->getAutoAdventureWinChance(diff);
		heroCarryoverPanel = std::make_shared<CScrollableCarryoverWrapper>(
			lockedHero, bonusesForPanel, Point(PANEL_TOP, PANEL_TOP), VIEWPORT_H,
			getCampaign()->getRoguelikeLives(),
			getCampaign()->getRoguelikeTickets(),
			winChance);
	}
}

void CBonusSelection::createBonusesIcons()
{
	OBJECT_CONSTRUCTION;
	const CampaignScenario & scenario = getCampaign()->scenario(GAME->server().campaignMap);
	const std::vector<CampaignBonus> & bonDescs = scenario.travelOptions.bonusesToChoose;
	groupBonuses.clear();
	const bool isRoguelike = getCampaign()->isRoguelikeCampaign();
	const size_t kOptionsPerGroup = isRoguelike ? 5u : 3u;
	const size_t groupCount = isRoguelike && scenario.travelOptions.originalGroupCount > 0
		? static_cast<size_t>(scenario.travelOptions.originalGroupCount)
		: (bonDescs.empty() ? 0 : (bonDescs.size() + kOptionsPerGroup - 1) / kOptionsPerGroup);
	// Build a lightweight hash of the current bonus list so we can detect when the
	// server regenerates it (e.g. after ABANDON_STAGE) and invalidate stale picks.
	size_t newBonusListHash = bonDescs.size();
	for(size_t i = 0; i < bonDescs.size(); ++i)
		newBonusListHash ^= std::hash<int>{}(static_cast<int>(bonDescs[i].getType())) * (i + 1) * 2654435761u;

	// Reset local selections when:
	// (a) we entered a new scenario (stage transition), or
	// (b) the bonus list content changed for the same scenario (ABANDON_STAGE re-rolls bonuses).
	// Exception: while army-overflow removals are in flight we must NOT reset selectedBonuses,
	// because each REMOVE_PERSISTENT_BONUS response triggers updateAfterStateChange() before
	// all packets are acknowledged, and resetting would re-show the bonus-selection popup.
	const bool scenarioChanged = GAME->server().campaignMap != lastBonusScenario;
	const bool bonusListRerolled = (newBonusListHash != lastBonusListHash) && !scenarioChanged;
	const bool inArmyOverflow = pendingArmyOverflowResolution || (pendingArmyRemovalCount > 0);
	if(selectedBonuses.size() != groupCount || scenarioChanged || (bonusListRerolled && !inArmyOverflow))
	{
		lastBonusScenario = GAME->server().campaignMap;
		selectedBonuses.assign(groupCount, -1);
		resetRefreshState();
	}
	lastBonusListHash = newBonusListHash;

	auto presetSelections = getCampaign()->getBonusIDs(GAME->server().campaignMap);
	for(size_t i = 0; i < std::min(selectedBonuses.size(), presetSelections.size()); ++i)
	{
		// Keep local in-progress picks; only backfill empty groups from campaign state.
		if(selectedBonuses[i] < 0)
			selectedBonuses[i] = presetSelections[i];
	}

	// Roguelike flow: choose bonuses via sequential popups on Start.
	// Do not render multi-row clickable bonus buttons to avoid overlap / misclick issues.
	if(getCampaign()->isRoguelikeCampaign() && bonDescs.size() > 0)
	{
		labelChooseBonus->setText("Opening rewards will be selected step-by-step after clicking Start.");
		int chosenCount = 0;
		for(const auto id : selectedBonuses)
			if(id >= 0)
				++chosenCount;
		logGlobal->info("Bonus UI mode: popup sequence only (groups=%d chosen=%d)", static_cast<int>(selectedBonuses.size()), chosenCount);
		return;
	}

	auto getBuildingID = [this](const CampaignBonusBuilding & bonusValue) -> std::pair<FactionID, BuildingID> {
		FactionID faction;
		for(auto & elem : GAME->server().si->playerInfos)
		{
			if(elem.second.isControlledByHuman())
			{
				faction = elem.second.castle;
				break;
			}
		}
		
		BuildingID buildID = bonusValue.buildingDecoded;
		if (bonusValue.buildingH3M.hasValue() && faction.hasValue())
		{
			auto mapping = LIBRARY->mapFormat->getMapping(getCampaign()->getFormat());
			buildID = mapping.remapBuilding(faction, bonusValue.buildingH3M);
		}
		
		return {faction, buildID};
	};

	constexpr std::array bonusPics =
	{
		"SPELLBON.DEF",	// Spell
		"TWCRPORT.DEF", // Monster
		"", // Building - BO*.BMP
		"ARTIFBON.DEF", // Artifact
		"SPELLBON.DEF", // Spell scroll
		"PSKILBON.DEF", // Primary skill
		"SSKILBON.DEF", // Secondary skill
		"BORES.DEF", // Resource
		"PORTRAITSLARGE", // Hero HPL*.BMP
		"PORTRAITSLARGE"
		// Player - CREST58.DEF
	};

	for(int i = 0; i < bonDescs.size(); i++)
	{
		const CampaignBonus & bonus	= bonDescs[i];
		CampaignBonusType bonusType = bonus.getType();
		std::string picName = bonusPics[static_cast<int>(bonusType)];
		size_t picNumber = -1;

		MetaString desc;
		switch(bonusType)
		{
		case CampaignBonusType::SPELL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusSpell>();
			const auto * spell = bonusValue.spell.toSpell();
			if(spell && !spell->getIconScenarioBonus().empty())
				picName = spell->getIconScenarioBonus();
			else if(spell && !spell->getIconBook().empty())
			{
				// Mod spell with no dedicated scenario-bonus icon: use the spellbook icon.
				picName = "SPELLS";
				picNumber = spell->getIconIndex();
			}
			else
				picNumber = bonusValue.spell.getNum();

			desc.appendLocalString(EMetaText::GENERAL_TXT, 715);
			desc.replaceName(bonusValue.spell);
			break;
		}
		case CampaignBonusType::MONSTER:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusCreatures>();
				picNumber = bonusValue.creature.getNum() + 2;
				desc.appendLocalString(EMetaText::GENERAL_TXT, 717);
				desc.replaceNumber(bonusValue.amount);
				desc.replaceNamePlural(bonusValue.creature);
				break;
			}
			case CampaignBonusType::BUILDING:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusBuilding>();
				auto [faction, buildID] = getBuildingID(bonusValue);
				assert(faction.hasValue());

				for (const auto & townStructure : faction.toFaction()->town->clientInfo.structures)
					if (townStructure->building && townStructure->building->bid == buildID)
						picName = townStructure->campaignBonus.getOriginalName();

				picNumber = -1;

				if(vstd::contains(faction.toFaction()->town->buildings, buildID))
					desc.appendTextID(faction.toFaction()->town->buildings.find(buildID)->second->getNameTextID());
				break;
			}
			case CampaignBonusType::ARTIFACT:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusArtifact>();
				const auto * artifact = bonusValue.artifact.toArtifact();
				if (!artifact->scenarioBonus.empty())
					picName = artifact->scenarioBonus;
				else
					picNumber = bonusValue.artifact.getNum();
				desc.appendLocalString(EMetaText::GENERAL_TXT, 715);
				desc.replaceName(bonusValue.artifact);
				break;
			}
		case CampaignBonusType::SPELL_SCROLL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusSpellScroll>();
			const auto * spell = bonusValue.spell.toSpell();
			if(spell && !spell->getIconScenarioBonus().empty())
				picName = spell->getIconScenarioBonus();
			else if(spell && !spell->getIconBook().empty())
			{
				picName = "SPELLS";
				picNumber = spell->getIconIndex();
			}
			else
				picNumber = bonusValue.spell.getNum();

			desc.appendLocalString(EMetaText::GENERAL_TXT, 716);
			desc.replaceName(bonusValue.spell);
				break;
			}
			case CampaignBonusType::PRIMARY_SKILL:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusPrimarySkill>();
				int leadingSkill = -1;
				std::vector<std::pair<int, int>> toPrint; //primary skills to be listed <num, val>
				for(int g = 0; g < bonusValue.amounts.size(); ++g)
				{
					if(leadingSkill == -1 || bonusValue.amounts[g] > bonusValue.amounts[leadingSkill])
					{
						leadingSkill = g;
					}
					if(bonusValue.amounts[g] != 0)
					{
						toPrint.push_back(std::make_pair(g, bonusValue.amounts[g]));
					}
				}
				picNumber = leadingSkill;
				desc.appendLocalString(EMetaText::GENERAL_TXT, 715);

				std::string substitute; //text to be printed instead of %s
				for(int v = 0; v < toPrint.size(); ++v)
				{
					substitute += std::to_string(toPrint[v].second);
					substitute += " " + LIBRARY->generaltexth->primarySkillNames[toPrint[v].first];
					if(v != toPrint.size() - 1)
					{
						substitute += ", ";
					}
				}

				desc.replaceRawString(substitute);
				break;
			}
			case CampaignBonusType::SECONDARY_SKILL:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusSecondarySkill>();
				const auto * skill = bonusValue.skill.toSkill();
				desc.appendLocalString(EMetaText::GENERAL_TXT, 718);
				desc.replaceTextID(TextIdentifier("core", "skilllev", bonusValue.mastery - 1).get());
				desc.replaceName(bonusValue.skill);
		if (!skill->at(bonusValue.mastery).scenarioBonus.empty())
			picName = skill->at(bonusValue.mastery).scenarioBonus;
		else
			picNumber = bonusValue.skill.getNum() * 3 + bonusValue.mastery - 1;
		break;
			}
			case CampaignBonusType::RESOURCE:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusStartingResources>();
				desc.appendLocalString(EMetaText::GENERAL_TXT, 717);

				switch(bonusValue.resource)
				{
					case EGameResID::COMMON: //wood + ore
					{
						desc.replaceLocalString(EMetaText::GENERAL_TXT, 721);
						picNumber = 7;
						break;
					}
					case EGameResID::RARE: //mercury + sulfur + crystal + gems
					{
						desc.replaceLocalString(EMetaText::GENERAL_TXT, 722);
						picNumber = 8;
						break;
					}
					default:
					{
						desc.replaceName(bonusValue.resource);
						picNumber = bonusValue.resource.getNum();
					}
				}

				desc.replaceNumber(bonusValue.amount);
				break;
			}
			case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusHeroesFromScenario>();
				auto superhero = getCampaign()->strongestHero(bonusValue.scenario, bonusValue.startingPlayer);
				if(!superhero)
					logGlobal->warn("No superhero! How could it be transferred?");
				picNumber = superhero ? superhero->getIconIndex() : 0;
				desc.appendLocalString(EMetaText::GENERAL_TXT, 719);
				desc.replaceRawString(getCampaign()->scenario(bonusValue.scenario).scenarioName.toString());
				break;
			}

		case CampaignBonusType::HERO:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusStartingHero>();
			if(bonusValue.hero == HeroTypeID::CAMP_RANDOM.getNum())
			{
				desc.appendLocalString(EMetaText::GENERAL_TXT, 720); // Start with random hero
				picNumber = -1;
				picName = "CBONN1A3.BMP";
			}
			else
			{
				desc.appendLocalString(EMetaText::GENERAL_TXT, 715); // Start with %s
				desc.replaceTextID(bonusValue.hero.toHeroType()->getNameTextID());
				picNumber = bonusValue.hero.getNum();
			}
			break;
		}
		case CampaignBonusType::CREATURE_UPGRADE:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusCreatureUpgrade>();
			// Use the upgraded creature's portrait icon.
			picNumber = bonusValue.toCreature.getNum() + 2;
			desc.appendRawString(getBonusDisplayText(bonus));
			break;
		}
	}

		// Check if this bonus type should show component popup instead of tooltip
	bool useComponentPopup = settings["general"]["enableUiEnhancements"].Bool() && 
		(bonusType == CampaignBonusType::ARTIFACT || 
		 bonusType == CampaignBonusType::SPELL ||
		 bonusType == CampaignBonusType::SPELL_SCROLL ||
		 bonusType == CampaignBonusType::BUILDING ||
		 bonusType == CampaignBonusType::SECONDARY_SKILL ||
		 bonusType == CampaignBonusType::MONSTER ||
		 bonusType == CampaignBonusType::CREATURE_UPGRADE ||
		 (bonusType == CampaignBonusType::HERO && bonus.getValue<CampaignBonusStartingHero>().hero != HeroTypeID::CAMP_RANDOM.getNum()));
		
		auto tooltip = useComponentPopup ? CButton::tooltip() : CButton::tooltip(desc.toString(), desc.toString());

		size_t groupIndex = static_cast<size_t>(i / 3);
		int rowPosition = static_cast<int>(groupIndex);
		int columnPosition = i % 3;
		if(groupBonuses.size() <= groupIndex)
		{
			groupBonuses.push_back(std::make_shared<CToggleGroup>([this, groupIndex](int selectedBonusId){
				selectedBonuses[groupIndex] = selectedBonusId;
				refreshBonusSummary();
			}));
		}

		auto bonusButton = std::make_shared<CToggleButton>(Point(475 + columnPosition * 68, 455 + rowPosition * 52), AnimationPath::builtin("campaignBonusSelection"), tooltip, nullptr, EShortcut::NONE, false, [this](){
			if(buttonStart->isActive() && !buttonStart->isBlocked())	
				CBonusSelection::startMap();
		});

		if(picNumber != -1)
			bonusButton->setOverlay(std::make_shared<CAnimImage>(AnimationPath::builtin(picName), picNumber));
		else
			bonusButton->setOverlay(std::make_shared<CPicture>(ImagePath::builtin(picName)));

		// Add right-click popup with component for supported bonus types when UI enhancements are enabled
		if(useComponentPopup)
		{
			switch(bonusType)
			{
				case CampaignBonusType::ARTIFACT:
				{
					const auto & bonusValue = bonus.getValue<CampaignBonusArtifact>();
					bonusButton->addPopupCallback([bonusValue](){
						CRClickPopup::createAndPush(bonusValue.artifact.toArtifact()->getDescriptionTranslated(), 
							std::make_shared<CComponent>(ComponentType::ARTIFACT, bonusValue.artifact));
					});
					break;
				}
				case CampaignBonusType::MONSTER:
				{
					const auto & bonusValue = bonus.getValue<CampaignBonusCreatures>();
					bonusButton->addPopupCallback([bonusValue](){
						auto fakeStack = std::make_shared<CStackInstance>(nullptr, bonusValue.creature, bonusValue.amount, true);
						auto window = std::make_shared<CStackWindow>(fakeStack.get(), true);
						window->center(ENGINE->getCursorPosition());
						window->fitToScreen(10);
						ENGINE->windows().pushWindow(window);
					});
					break;
				}
			case CampaignBonusType::SPELL:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusSpell>();
				bonusButton->addPopupCallback([bonusValue](){
					const auto * sp1 = bonusValue.spell.toSpell();
					if(!sp1) return;
					std::string desc = sp1->getDescriptionTranslated(0);
					if(bonusValue.spell2 != SpellID::NONE)
					{
						const auto * sp2 = bonusValue.spell2.toSpell();
						if(sp2) desc += "\n\n" + sp2->getDescriptionTranslated(0);
					}
					CRClickPopup::createAndPush(desc,
						std::make_shared<CComponent>(ComponentType::SPELL, bonusValue.spell));
				});
				break;
			}
			case CampaignBonusType::SPELL_SCROLL:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusSpellScroll>();
				bonusButton->addPopupCallback([bonusValue](){
					const auto * sp = bonusValue.spell.toSpell();
					if(!sp) return;
					CRClickPopup::createAndPush(sp->getDescriptionTranslated(0), 
						std::make_shared<CComponent>(ComponentType::SPELL_SCROLL, bonusValue.spell));
				});
				break;
			}
				case CampaignBonusType::BUILDING:
				{
					const auto & bonusValue = bonus.getValue<CampaignBonusBuilding>();
					bonusButton->addPopupCallback([bonusValue, getBuildingID](){
						auto [faction, buildID] = getBuildingID(bonusValue);
						if(!faction.hasValue())
							return;
						
						auto building = faction.toFaction()->town->buildings.find(buildID);
						if(building != faction.toFaction()->town->buildings.end())
						{
							CRClickPopup::createAndPush(building->second->getDescriptionTranslated(), 
								std::make_shared<CComponent>(ComponentType::BUILDING, BuildingTypeUniqueID(faction, buildID)));
						}
					});
					break;
				}
				case CampaignBonusType::SECONDARY_SKILL:
				{
					const auto & bonusValue = bonus.getValue<CampaignBonusSecondarySkill>();
					bonusButton->addPopupCallback([bonusValue](){
						CRClickPopup::createAndPush(bonusValue.skill.toSkill()->getDescriptionTranslated(bonusValue.mastery), 
							std::make_shared<CComponent>(ComponentType::SEC_SKILL, bonusValue.skill, bonusValue.mastery));
					});
					break;
				}
			case CampaignBonusType::HERO:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusStartingHero>();
				if(bonusValue.hero != HeroTypeID::CAMP_RANDOM.getNum())
				{
					bonusButton->addPopupCallback([bonusValue](){
						auto window = std::make_shared<CHeroOverview>(bonusValue.hero);
						window->center(ENGINE->getCursorPosition());
						window->fitToScreen(10);
						ENGINE->windows().pushWindow(window);
					});
				}
				break;
			}
			case CampaignBonusType::CREATURE_UPGRADE:
			{
				const auto & bonusValue = bonus.getValue<CampaignBonusCreatureUpgrade>();
				bonusButton->addPopupCallback([bonusValue](){
					const auto * from = bonusValue.fromCreature.toCreature();
					const auto * to   = bonusValue.toCreature.toCreature();
					const std::string text = (from && to)
						? "Upgrade " + from->getNamePluralTranslated() + " \u2192 " + to->getNamePluralTranslated()
						: "Creature upgrade";
					CRClickPopup::createAndPush(text,
						std::make_shared<CComponent>(ComponentType::CREATURE, bonusValue.toCreature, 0));
				});
				break;
			}
			default:
				break;
		}
	}

		if(groupIndex < selectedBonuses.size() && selectedBonuses[groupIndex] == i)
			bonusButton->setBorderColor(Colors::BRIGHT_YELLOW);
		groupBonuses[groupIndex]->addToggle(i, bonusButton);
	}

	for(size_t i = 0; i < selectedBonuses.size(); ++i)
	{
		if(selectedBonuses[i] >= 0 && i < groupBonuses.size())
			groupBonuses[i]->setSelected(selectedBonuses[i]);
	}
}

void CBonusSelection::updateAfterStateChange()
{
	const bool disableRestartForRoguelike = getCampaign()->isRoguelikeCampaign();

	// Extra Options panel is not relevant for roguelike campaigns — hide it.
	if(getCampaign()->isRoguelikeCampaign())
	{
		if(buttonExtraOptions)
		{
			removeChild(buttonExtraOptions.get());
			buttonExtraOptions.reset();
		}
		if(tabExtraOptions)
		{
			tabExtraOptions->setEnabled(false);
			removeChild(tabExtraOptions.get());
			tabExtraOptions.reset();
		}

	}

	if(GAME->server().getState() != EClientState::GAMEPLAY)
	{
		buttonRestart->disable();
		buttonVideo->disable();
		buttonStart->enable();
		bool blockBack = !getCampaign()->conqueredScenarios().empty();
		logGlobal->info("[LobbyBack] updateAfterStateChange: conqueredScenarios=%d, blockBack=%d",
			static_cast<int>(getCampaign()->conqueredScenarios().size()), static_cast<int>(blockBack));
		buttonBack->block(blockBack);
	}
	else
	{
		buttonStart->disable();
		if(disableRestartForRoguelike)
			buttonRestart->disable();
		else
			buttonRestart->enable();
		buttonVideo->enable();
		buttonBack->block(false);
		if(buttonDifficultyLeft)
			buttonDifficultyLeft->disable();
		if(buttonDifficultyRight)
			buttonDifficultyRight->disable();
	}
	buttonStart->block(false);

	if(labelAutoAdventureProb && GAME->server().si)
	{
		const int diff = std::clamp(static_cast<int>(GAME->server().si->difficulty), 0, 4);
		const int winChance = getCampaign()->getAutoAdventureWinChance(diff);
		labelAutoAdventureProb->setText("Win: " + std::to_string(winChance) + "%");
	}

	for(auto region : regions)
		region->updateState();

	if(!GAME->server().mi)
		return;
	iconsMapSizes->setFrame(GAME->server().mi->getMapSizeIconId());
	mapName->setText(GAME->server().mi->getNameTranslated());
		mapDescription->setText(GAME->server().mi->getDescriptionTranslated());
	const bool isBossStageNow = getCampaign() && getCampaign()->isRoguelikeCampaign()
		&& GAME->server().campaignMap != CampaignScenarioID::NONE
		&& CampaignState::isBossStage(GAME->server().campaignMap);

	for(size_t i = 0; i < difficultyIcons.size(); i++)
	{
		if(isBossStageNow)
		{
			difficultyIcons[i]->disable();
			difficultyIconAreas[i]->disable();
		}
		else if(i == GAME->server().si->difficulty)
		{
			difficultyIcons[i]->enable();
			difficultyIconAreas[i]->enable();

		}
		else
		{
			difficultyIcons[i]->disable();
			difficultyIconAreas[i]->disable();
		}
	}
	if(isBossStageNow && labelDifficulty)
		labelDifficulty->setText("Boss (Fixed)");

	if(isBossStageNow && buttonDifficultyLeft)
		buttonDifficultyLeft->disable();
	if(isBossStageNow && buttonDifficultyRight)
		buttonDifficultyRight->disable();

	flagbox->recreate();
	createBonusesIcons();
	refreshBonusSummary();

	// Rebuild the hero carry-over panel so it reflects up-to-date bonuses (persistent +
	// current stage: same logic as right-side refreshBonusSummary). E.g. after army-overflow
	// resolution removes MONSTER bonuses, the Troops section must no longer show the removed
	// creature types. During gameplay the left panel also shows the current stage's chosen bonuses.
	if(getCampaign()->isRoguelikeCampaign())
	{
		OBJECT_CONSTRUCTION;
		heroCarryoverPanel.reset(); // destroy old widget first

		const HeroTypeID lockedHero = getCampaign()->getLockedHero();
		std::vector<CampaignBonus> bonusesForPanel = getBonusesForHeroPanel();

		constexpr int PANEL_TOP    = 5;
		constexpr int PANEL_BOTTOM = 590;
		constexpr int VIEWPORT_H   = PANEL_BOTTOM - PANEL_TOP;
		const int diff = std::clamp(static_cast<int>(GAME->server().si->difficulty), 0, 4);
		const int winChance = getCampaign()->getAutoAdventureWinChance(diff);
		heroCarryoverPanel = std::make_shared<CScrollableCarryoverWrapper>(
			lockedHero, bonusesForPanel, Point(PANEL_TOP, PANEL_TOP), VIEWPORT_H,
			getCampaign()->getRoguelikeLives(),
			getCampaign()->getRoguelikeTickets(),
			winChance);
	}

	if(GAME->server().campaignBonus == -1)
	{
		buttonStart->block(false);
	}

	// If the player chose difficulty in the roguelike start screen, sync it to
	// the server and lock the difficulty arrows so it cannot be changed here.
	if(getCampaign() && getCampaign()->isRoguelikeCampaign()
		&& GAME->server().getState() != EClientState::GAMEPLAY)
	{
		const int8_t startDiff = getCampaign()->getRoguelikeStartDifficulty();
		if(startDiff >= 0)
		{
			// Push the chosen difficulty to the server if it doesn't match yet.
			if(static_cast<int>(GAME->server().si->difficulty) != static_cast<int>(startDiff))
				GAME->server().setDifficulty(static_cast<ui8>(startDiff));

			// Lock difficulty controls — the choice was made in the start screen.
			if(buttonDifficultyLeft)
				buttonDifficultyLeft->disable();
			if(buttonDifficultyRight)
				buttonDifficultyRight->disable();
			for(auto & area : difficultyIconAreas)
				if(area)
					area->disable();
		}
	}

	// After draft, we wait for the server to re-roll bonuses (REFRESH_BONUSES flow).
	// When the LobbyUpdateState arrives with draft now locked, automatically proceed to
	// the bonus selection popups without requiring the player to click Start again.
	if(pendingBonusRefresh && getCampaign() && getCampaign()->isDraftLocked())
	{
		pendingBonusRefresh = false;
		startMap();
	}

	// After army-overflow removals, wait until ALL in-flight REMOVE_PERSISTENT_BONUS
	// responses have arrived (one LobbyUpdateState per removal) before re-running startMap().
	// This prevents the bonus-selection popup from re-appearing mid-flight due to a stale
	// selectedBonuses reset in createBonusesIcons().
	if(pendingArmyRemovalCount > 0)
		--pendingArmyRemovalCount;

	if(pendingArmyOverflowResolution && pendingArmyRemovalCount == 0)
	{
		pendingArmyOverflowResolution = false;
		startMap();
	}
}

void CBonusSelection::goBack()
{
	logGlobal->info("[LobbyBack] goBack called, clientState=%d (GAMEPLAY=%d)",
		static_cast<int>(GAME->server().getState()), static_cast<int>(EClientState::GAMEPLAY));
	if(GAME->server().getState() != EClientState::GAMEPLAY)
	{
		logGlobal->info("[LobbyBack] In lobby mode, disconnecting from server...");
		GAME->server().sendClientDisconnecting();
		logGlobal->info("[LobbyBack] Popping 2 windows (CBonusSelection + CLobbyScreen)...");
		ENGINE->windows().popWindows(2);
		logGlobal->info("[LobbyBack] Playing main menu music...");
		GAME->mainmenu()->playMusic();
		logGlobal->info("[LobbyBack] goBack completed successfully");
	}
	else
	{
		logGlobal->info("[LobbyBack] In gameplay mode, closing bonus selection...");
		close();
		if(adventureInt)
			adventureInt->onAudioResumed();
		logGlobal->info("[LobbyBack] goBack (gameplay) completed");
	}
	// TODO: we can actually only pop bonus selection interface for custom campaigns
	// Though this would require clearing CLobbyScreen::bonusSel pointer when poping this interface
/*
	else
	{
		close();
		GAME->server().state = EClientState::LOBBY;
	}
*/
}

void CBonusSelection::startMap()
{
	logGlobal->info("Start map clicked: state=%d campaignMap=%d selectedBonuses=%d", static_cast<int>(GAME->server().getState()), GAME->server().campaignMap.getNum(), static_cast<int>(selectedBonuses.size()));

	// Step 1 (roguelike stage 0 only): faction/hero/rule draft (3 steps) BEFORE bonus selection.
	// On subsequent stages the draft is already locked, so this block is skipped.
	if(GAME->server().getState() != EClientState::GAMEPLAY && getCampaign()->isRoguelikeCampaign() && !getCampaign()->isDraftLocked())
	{
		auto getHumanPlayer = []() -> std::optional<PlayerColor>
		{
			for(const auto & playerInfo : GAME->server().si->playerInfos)
			{
				if(playerInfo.second.isControlledByHuman())
					return playerInfo.first;
			}
			return std::nullopt;
		};

		auto humanPlayer = getHumanPlayer();
		if(!humanPlayer)
			return;

		if(selectedDraftFaction < 0)
		{
			auto factions = getCampaign()->getDraftFactionChoices();
			std::vector<std::string> labels;
			labels.reserve(factions.size());
			for(const auto & factionId : factions)
				labels.push_back(factionId.toFaction()->getNameTranslated());

			auto window = std::make_shared<CObjectListWindow>(
				labels,
				nullptr,
				"Choose your faction",
				"Roguelike draft: faction (1/3)",
				[this, factions](int index)
				{
					if(index >= 0 && index < (int)factions.size())
					{
						selectedDraftFaction = factions[index].getNum();
						selectedDraftHero = -1;
						startMap();
					}
				},
				0
			);
			// Right-click: show faction description.
			window->onPopup = [factions](int idx)
			{
				if(idx < 0 || idx >= (int)factions.size())
					return;
				const auto * faction = factions[idx].toFaction();
				CRClickPopup::createAndPush(faction->getNameTranslated() + "\n\n" + faction->getDescriptionTranslated());
			};
			ENGINE->windows().pushWindow(window);
			return;
		}

		if(selectedDraftHero < 0)
		{
			FactionID faction(selectedDraftFaction);
			auto heroes = getCampaign()->getDraftHeroChoices(faction);
			std::vector<std::string> labels;
			labels.reserve(heroes.size());
			for(const auto & heroId : heroes)
				labels.push_back(heroId.toHeroType()->getNameTranslated());

			auto window = std::make_shared<CObjectListWindow>(
				labels,
				nullptr,
				"Choose your hero",
				"Roguelike draft: hero (2/3)",
				[this, heroes](int index)
				{
					if(index >= 0 && index < (int)heroes.size())
					{
						selectedDraftHero = heroes[index].getNum();
						startMap();
					}
				},
				0
			);
			// Right-click: show hero portrait + specialty description.
			window->onPopup = [heroes](int idx)
			{
				if(idx < 0 || idx >= (int)heroes.size())
					return;
				const HeroTypeID heroId = heroes[idx];
				const auto * hero = heroId.toHeroType();
				auto comp = std::make_shared<CComponent>(ComponentType::HERO_PORTRAIT, heroId);
				std::string text = hero->getNameTranslated()
					+ "\n\n" + hero->getSpecialtyNameTranslated()
					+ ": " + hero->getSpecialtyDescriptionTranslated();
				CRClickPopup::createAndPush(text, comp);
			};
			ENGINE->windows().pushWindow(window);
			return;
		}

		if(selectedDraftRuleIndex < 0 && !getCampaign()->getBuiltInRule().has_value())
		{
			auto * mutableCamp = const_cast<CampaignState *>(getCampaign().get());
			mutableCamp->generateBuiltInRuleCandidates();
			const auto & candidates = getCampaign()->getBuiltInRuleCandidates();
			if(!candidates.empty())
			{
				std::vector<std::string> labels;
				labels.reserve(candidates.size());
				for(const auto & rule : candidates)
					labels.push_back(getBuiltInRuleShortText(rule));

				auto window = std::make_shared<CObjectListWindow>(
					labels,
					nullptr,
					"Choose a Campaign Rule",
					"Roguelike draft: campaign rule (3/3)",
					[this, candidates](int index)
					{
						if(index >= 0 && index < static_cast<int>(candidates.size()))
						{
							selectedDraftRuleIndex = index;
							auto * camp = const_cast<CampaignState *>(getCampaign().get());
							camp->setBuiltInRule(candidates[index]);
							GAME->server().setRoguelikeBuiltInRule(static_cast<uint8_t>(index));
							updateAfterStateChange();
							startMap();
						}
					},
					0
				);
				window->onPopup = [candidates](int idx)
				{
					if(idx >= 0 && idx < static_cast<int>(candidates.size()))
						CRClickPopup::createAndPush(getBuiltInRuleDisplayText(candidates[idx]));
				};
				ENGINE->windows().pushWindow(window);
				return;
			}
		}

		GAME->server().setPlayerOption(LobbyChangePlayerOption::TOWN_ID, selectedDraftFaction, *humanPlayer);
		GAME->server().setPlayerOption(LobbyChangePlayerOption::HERO_ID, selectedDraftHero, *humanPlayer);
		pendingBonusRefresh = true;
		GAME->server().sendRefreshRoguelikeBonuses();
		return;
	}

	// Step 1.5: promote a temp stage rule to permanent (after first stage).
	if(getCampaign()->isRoguelikeCampaign())
	{
		logGlobal->info("[PromotePicker] state=%d promotionDone=%d lastScenario=%s promotedRules=%d",
			static_cast<int>(GAME->server().getState()),
			getCampaign()->isStageRulePromotionDone() ? 1 : 0,
			getCampaign()->lastScenario().has_value() ? std::to_string(getCampaign()->lastScenario()->getNum()).c_str() : "none",
			static_cast<int>(getCampaign()->getPromotedStageRules().size()));
	}
	if(GAME->server().getState() != EClientState::GAMEPLAY
		&& getCampaign()->isRoguelikeCampaign()
		&& !getCampaign()->isStageRulePromotionDone()
		&& getCampaign()->lastScenario().has_value())
	{
		const auto & prevRules = getCampaign()->getRawStageRules(*getCampaign()->lastScenario());
		std::vector<RoguelikeStageRuleType> eligibleRules;
		std::vector<int> eligibleIndices;
		for(int i = 0; i < static_cast<int>(prevRules.size()); ++i)
		{
			if(!getCampaign()->hasPromotedStageRule(prevRules[i]))
			{
				eligibleRules.push_back(prevRules[i]);
				eligibleIndices.push_back(i);
			}
		}

		if(!eligibleRules.empty())
		{
			std::vector<std::string> labels;
			labels.reserve(eligibleRules.size() + 1);
			for(const auto & rule : eligibleRules)
				labels.push_back(getStageRuleDisplayText(rule));
			labels.push_back("Skip (promote nothing)");

			auto window = std::make_shared<CObjectListWindow>(
				labels,
				nullptr,
				"Promote a Stage Rule",
				"Choose one temp rule to make permanent",
				[this, eligibleRules, eligibleIndices](int index)
				{
					if(index >= 0 && index < static_cast<int>(eligibleRules.size()))
					{
						const auto promotedRule = eligibleRules[index];
						const int ruleIdx = eligibleIndices[index];

						bool needsTierChoice =
							promotedRule == RoguelikeStageRuleType::EXTRA_RETALIATION_ALL ||
							promotedRule == RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED;

						bool needsCreatureChoice =
							promotedRule == RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT;

						if(needsTierChoice)
						{
							std::vector<std::string> tierLabels;
							for(int t = 1; t <= 7; ++t)
								tierLabels.push_back("Tier " + std::to_string(t));

							auto tierWindow = std::make_shared<CObjectListWindow>(
								tierLabels, nullptr,
								"Choose a Tier",
								promotedRule == RoguelikeStageRuleType::EXTRA_RETALIATION_ALL
									? "Choose which tier gets Attack Without Retaliation."
									: "Choose which tier gets +2 Speed.",
								[this, promotedRule, ruleIdx](int tierIdx)
								{
									int tier = tierIdx + 1;
									GAME->server().sendPromoteStageRule(ruleIdx, tier);
									auto * camp = const_cast<CampaignState *>(getCampaign().get());
									camp->promoteStageRule(promotedRule);
									camp->setPromotedRuleTierChoice(promotedRule, tier);
									updateAfterStateChange();
									startMap();
								},
								0
							);
							ENGINE->windows().pushWindow(tierWindow);
							return;
						}

						if(needsCreatureChoice)
						{
							std::vector<std::string> creatureLabels;
							std::vector<CreatureID> creatureIds;

							auto * camp = const_cast<CampaignState *>(getCampaign().get());
							const auto & persistentBonuses = camp->getPersistentBonuses();
							for(const auto & b : persistentBonuses)
							{
								if(b.getType() == CampaignBonusType::MONSTER)
								{
									CreatureID cid = b.getValue<CampaignBonusCreatures>().creature;
									if(cid != CreatureID::NONE && cid.toCreature())
									{
										creatureLabels.push_back(cid.toCreature()->getNameSingularTranslated());
										creatureIds.push_back(cid);
									}
								}
							}

							if(creatureLabels.empty())
							{
								GAME->server().sendPromoteStageRule(ruleIdx);
								camp->promoteStageRule(promotedRule);
								updateAfterStateChange();
								startMap();
								return;
							}

							auto creatureWindow = std::make_shared<CObjectListWindow>(
								creatureLabels, nullptr,
								"Choose a Creature",
								"Choose which creature type gets the Aging spell on attack.",
								[this, promotedRule, ruleIdx, creatureIds](int creatureIdx)
								{
									int creatureId = creatureIds[creatureIdx].getNum();
									GAME->server().sendPromoteStageRule(ruleIdx, creatureId);
									auto * camp = const_cast<CampaignState *>(getCampaign().get());
									camp->promoteStageRule(promotedRule);
									camp->setPromotedRuleTierChoice(promotedRule, creatureId);
									updateAfterStateChange();
									startMap();
								},
								0
							);
							ENGINE->windows().pushWindow(creatureWindow);
							return;
						}

						GAME->server().sendPromoteStageRule(ruleIdx);
						auto * camp = const_cast<CampaignState *>(getCampaign().get());
						camp->promoteStageRule(promotedRule);
					}
					else
					{
						GAME->server().sendPromoteStageRule(-1);
						auto * camp = const_cast<CampaignState *>(getCampaign().get());
						camp->skipStageRulePromotion();
					}
					updateAfterStateChange();
					startMap();
				},
				0
			);
			window->onPopup = [eligibleRules](int idx)
			{
				if(idx >= 0 && idx < static_cast<int>(eligibleRules.size()))
					CRClickPopup::createAndPush(getStageRuleDisplayText(eligibleRules[idx]));
			};
			ENGINE->windows().pushWindow(window);
			return;
		}
		else
		{
			GAME->server().sendPromoteStageRule(-1);
			auto * camp = const_cast<CampaignState *>(getCampaign().get());
			camp->skipStageRulePromotion();
		}
	}

	// Step 2: bonus selection (all stages).
	if(GAME->server().getState() != EClientState::GAMEPLAY)
	{
		const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
		if(!bonuses.empty() && promptMissingBonusSelection())
		{
			logGlobal->trace("Start map postponed: waiting for missing bonus groups");
			return;
		}
	}

	// Step 2.5: army overflow check (roguelike only).
	// If accumulated persistent creature bonuses + hero default army exceed 7 slots, ask the
	// player to permanently discard one persistent creature bonus before starting the map.
	if(GAME->server().getState() != EClientState::GAMEPLAY && promptArmyOverflowResolution())
	{
		logGlobal->trace("Start map postponed: waiting for army overflow resolution");
		return;
	}

	if(GAME->server().getState() != EClientState::GAMEPLAY)
	{
		std::vector<int> selectedBonusIds;
		selectedBonusIds.reserve(selectedBonuses.size());
		for(const auto bonusId : selectedBonuses)
		{
			if (bonusId < 0)
				return;
			selectedBonusIds.push_back(bonusId);
		}

		// ── Detect sub-selection pickers needed ──────────────────────────
		const auto & bonuses = getCampaign()->scenario(GAME->server().campaignMap).travelOptions.bonusesToChoose;
		int bonusIdNeedingHeroPick = -1;
		CampaignBonusExtraHeroFixedChoice heroPickBonus;
		std::vector<int> creaturePickBonusIds;
		std::vector<std::pair<int, CampaignBonusType>> tierPickBonuses; // {bonusIndex, type}
		for(const int bid : selectedBonusIds)
		{
			if(bid < 0 || bid >= static_cast<int>(bonuses.size())) continue;
			const auto & b = bonuses[bid];
			if(b.getType() == CampaignBonusType::EXTRA_HERO_FIXED_CHOICE)
			{
				bonusIdNeedingHeroPick = bid;
				heroPickBonus = b.getValue<CampaignBonusExtraHeroFixedChoice>();
			}
			if(b.getType() == CampaignBonusType::DOUBLE_CREATURE_STACK)
				creaturePickBonusIds.push_back(bid);
			if(b.getType() == CampaignBonusType::DOUBLE_CREATURE_GROWTH
			   || b.getType() == CampaignBonusType::DOUBLE_TOWN_CREATURES
			   || b.getType() == CampaignBonusType::DOUBLE_CREATURE_BUFF
			   || b.getType() == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
				tierPickBonuses.push_back({bid, b.getType()});
		}

		// If auto-adventure checkbox is enabled and this is not a boss stage,
		// automatically trigger the auto-adventure flow with fallback to manual play.
		if(!pendingAutoAdventure
		   && getCampaign()->getAutoAdventureCheckbox()
		   && GAME->server().campaignMap != CampaignScenarioID::NONE
		   && !CampaignState::isBossStage(GAME->server().campaignMap))
		{
			pendingAutoAdventure = true;
			pendingAutoAdventureFallback = true;
		}

		const bool isAutoAdventure = pendingAutoAdventure;
		const bool isFallback = pendingAutoAdventureFallback;

		auto doContinueAfterBonusSelection = [this, selectedBonusIds, isAutoAdventure, isFallback](
			std::map<int, HeroTypeID> extraHeroChoices,
			std::map<int, CreatureID> extraCreatureChoices,
			std::map<int, int32_t> extraTierChoices)
		{
			const int32_t cumulativeGold = refreshSpentGold + prevRefreshCostGold;
			const int32_t cumulativeOre  = refreshSpentOre  + prevRefreshCostOre;
			const int32_t cumulativeWood = refreshSpentWood + prevRefreshCostWood;
			const int64_t cumulativeExp  = refreshSpentExp  + prevRefreshCostExp;

			if(isAutoAdventure)
			{
				pendingAutoAdventure = false;
				pendingAutoAdventureFallback = false;
				if(!extraHeroChoices.empty() || !extraCreatureChoices.empty() || !extraTierChoices.empty()
					|| cumulativeGold != 0 || cumulativeOre != 0 || cumulativeWood != 0 || cumulativeExp != 0)
				{
					logGlobal->info("setCampaignBonuses (auto-adv): cumulative refresh g=%d o=%d w=%d e=%lld (stage: g=%d o=%d w=%d e=%lld)",
						cumulativeGold, cumulativeOre, cumulativeWood, static_cast<long long>(cumulativeExp),
						refreshSpentGold, refreshSpentOre, refreshSpentWood, static_cast<long long>(refreshSpentExp));
					GAME->server().setCampaignBonuses(selectedBonusIds, extraHeroChoices, extraCreatureChoices, extraTierChoices,
						cumulativeGold, cumulativeOre, cumulativeWood, cumulativeExp);
				}
				buttonStart->block(true);
				buttonBack->block(true);
				GAME->server().sendAutoAdventure(selectedBonusIds, isFallback);
				return;
			}

			if(!selectedBonusIds.empty())
			{
				logGlobal->info("setCampaignBonuses (manual): cumulative refresh g=%d o=%d w=%d e=%lld (stage: g=%d o=%d w=%d e=%lld)",
					cumulativeGold, cumulativeOre, cumulativeWood, static_cast<long long>(cumulativeExp),
					refreshSpentGold, refreshSpentOre, refreshSpentWood, static_cast<long long>(refreshSpentExp));
				GAME->server().setCampaignBonuses(selectedBonusIds, extraHeroChoices, extraCreatureChoices, extraTierChoices,
					cumulativeGold, cumulativeOre, cumulativeWood, cumulativeExp);
			}
			refreshBonusSummary();
			if(!GAME->server().validateGameStart())
				return;
			auto showPrologVideo = [this]()
			{
				auto exitCb = []()
				{
					logGlobal->info("Starting scenario %d", GAME->server().campaignMap.getNum());
					GAME->server().sendStartGame();
				};
				const CampaignScenario & scenario = getCampaign()->scenario(GAME->server().campaignMap);
				if(scenario.prolog.hasPrologEpilog)
					ENGINE->windows().createAndPushWindow<CPrologEpilogVideo>(scenario.prolog, exitCb);
				else
					exitCb();
			};
			buttonStart->block(true);
			buttonRestart->block(true);
			buttonVideo->block(true);
			buttonBack->block(true);
			if(GAME->interface())
			{
				close();
				GAME->interface()->showYesNoDialog(LIBRARY->generaltexth->allTexts[67], [=](){ showPrologVideo(); }, nullptr);
			}
			else
				showPrologVideo();
		};

		// ── Tier picker chain (for DOUBLE_CREATURE_GROWTH / DOUBLE_TOWN_CREATURES / DOUBLE_CREATURE_BUFF) ──
		using TierPickerFn = std::function<void(std::map<int, HeroTypeID>, std::map<int, CreatureID>, std::map<int, int32_t>, size_t)>;
		auto showTierPickerChainPtr = std::make_shared<TierPickerFn>();
		*showTierPickerChainPtr = [this, tierPickBonuses, doContinueAfterBonusSelection, showTierPickerChainPtr](
			std::map<int, HeroTypeID> heroChoices,
			std::map<int, CreatureID> creatureChoices,
			std::map<int, int32_t> tierChoices,
			size_t pickIdx)
		{
			if(pickIdx >= tierPickBonuses.size())
			{
				doContinueAfterBonusSelection(heroChoices, creatureChoices, tierChoices);
				return;
			}
			const auto [bonusIndex, bonusType] = tierPickBonuses[pickIdx];

			// DOUBLE_STARTING_RESOURCE: show resource picker instead of tier picker.
			if(bonusType == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
			{
				static const std::array<const char *, 7> resNames = {"Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold"};
				std::set<int> eligibleResSet;
				for(const auto & pb : getCampaign()->getPersistentBonuses())
				{
					if(pb.getType() != CampaignBonusType::RESOURCE) continue;
					const auto r = pb.getValue<CampaignBonusStartingResources>().resource.toEnum();
					switch(r)
					{
						case EGameResID::COMMON:
							eligibleResSet.insert(GameResID(EGameResID::WOOD).getNum());
							eligibleResSet.insert(GameResID(EGameResID::ORE).getNum());
							break;
						case EGameResID::RARE:
							eligibleResSet.insert(GameResID(EGameResID::MERCURY).getNum());
							eligibleResSet.insert(GameResID(EGameResID::SULFUR).getNum());
							eligibleResSet.insert(GameResID(EGameResID::CRYSTAL).getNum());
							eligibleResSet.insert(GameResID(EGameResID::GEMS).getNum());
							break;
						case EGameResID::GOLD:
							break;
						default:
						{
							int idx = GameResID(r).getNum();
							if(idx >= 0 && idx < 7)
								eligibleResSet.insert(idx);
							break;
						}
					}
				}
				std::vector<int> eligibleRes(eligibleResSet.begin(), eligibleResSet.end());
				if(eligibleRes.empty())
				{
					(*showTierPickerChainPtr)(heroChoices, creatureChoices, tierChoices, pickIdx + 1);
					return;
				}
				std::vector<std::string> names;
				for(int r : eligibleRes)
					names.push_back(resNames[r]);
				auto window = std::make_shared<CObjectListWindow>(
					names, nullptr, "Double Starting Resource",
					"Choose which resource to double.",
					[bonusIndex, eligibleRes, heroChoices, creatureChoices, tierChoices, pickIdx, showTierPickerChainPtr](int index) mutable
					{
						if(index >= 0 && index < static_cast<int>(eligibleRes.size()))
							tierChoices[bonusIndex] = eligibleRes[index];
						(*showTierPickerChainPtr)(heroChoices, creatureChoices, tierChoices, pickIdx + 1);
					});
				window->disableCancel();
				ENGINE->windows().pushWindow(window);
				return;
			}

			std::vector<int> eligibleTiers;
			for(int t = 1; t <= 7; ++t)
			{
				bool hasTier = false;
				for(const auto & pb : getCampaign()->getPersistentBonuses())
				{
					if(bonusType == CampaignBonusType::DOUBLE_CREATURE_GROWTH
					   && pb.getType() == CampaignBonusType::CREATURE_GROWTH
					   && pb.getValue<CampaignBonusCreatureGrowth>().tier == t)
						hasTier = true;
					if(bonusType == CampaignBonusType::DOUBLE_TOWN_CREATURES
					   && pb.getType() == CampaignBonusType::TOWN_CREATURES
					   && pb.getValue<CampaignBonusTownCreatures>().tier == t)
						hasTier = true;
					if(bonusType == CampaignBonusType::DOUBLE_CREATURE_BUFF
					   && (pb.getType() == CampaignBonusType::CREATURE_DEF_BUFF || pb.getType() == CampaignBonusType::CREATURE_ATK_BUFF))
					{
						int pbTier = 0;
						if(pb.getType() == CampaignBonusType::CREATURE_DEF_BUFF)
							pbTier = pb.getValue<CampaignBonusCreatureDefBuff>().tier;
						else
							pbTier = pb.getValue<CampaignBonusCreatureAtkBuff>().tier;
						if(pbTier == t)
							hasTier = true;
					}
				}
				if(hasTier)
					eligibleTiers.push_back(t);
			}

			if(eligibleTiers.empty())
			{
				logGlobal->warn("Tier picker: no eligible tiers for bonus type %d, skipping", static_cast<int>(bonusType));
				(*showTierPickerChainPtr)(heroChoices, creatureChoices, tierChoices, pickIdx + 1);
				return;
			}

			std::string title;
			if(bonusType == CampaignBonusType::DOUBLE_CREATURE_GROWTH)
				title = "Double Creature Growth";
			else if(bonusType == CampaignBonusType::DOUBLE_TOWN_CREATURES)
				title = "Double Town Creatures";
			else
				title = "Double Creature Buff";

			FactionID lockedFaction;
			if(getCampaign())
				lockedFaction = getCampaign()->getLockedFaction();
			const auto * fac = lockedFaction.isValid() ? lockedFaction.toFaction() : nullptr;

			std::vector<std::string> tierNames;
			for(int t : eligibleTiers)
			{
				std::string name = "Tier " + std::to_string(t);
				int idx = t - 1;
				if(fac && fac->town.get() && idx >= 0 && idx < static_cast<int>(fac->town->creatures.size()) && !fac->town->creatures[idx].empty())
					name = fac->town->creatures[idx][0].toCreature()->getNamePluralTranslated();
				tierNames.push_back(name);
			}

			auto window = std::make_shared<CObjectListWindow>(
				tierNames, nullptr, title,
				"Choose which tier to double.",
				[bonusIndex, eligibleTiers, heroChoices, creatureChoices, tierChoices, pickIdx, showTierPickerChainPtr](int index) mutable
				{
					if(index >= 0 && index < static_cast<int>(eligibleTiers.size()))
						tierChoices[bonusIndex] = eligibleTiers[index];
					(*showTierPickerChainPtr)(heroChoices, creatureChoices, tierChoices, pickIdx + 1);
				});
			window->disableCancel();
			ENGINE->windows().pushWindow(window);
		};
		auto showTierPickerChain = [showTierPickerChainPtr](
			std::map<int, HeroTypeID> h, std::map<int, CreatureID> c, std::map<int, int32_t> t, size_t idx)
		{
			(*showTierPickerChainPtr)(std::move(h), std::move(c), std::move(t), idx);
		};

		// ── Creature stack picker chain (handles multiple DOUBLE_CREATURE_STACK) ──
		using CreaturePickerFn = std::function<void(std::map<int, HeroTypeID>, std::map<int, CreatureID>, size_t)>;
		auto showCreaturePickerChainPtr = std::make_shared<CreaturePickerFn>();
		*showCreaturePickerChainPtr = [this, creaturePickBonusIds, showTierPickerChain,
			&bonuses, selectedBonusIds, showCreaturePickerChainPtr](
			std::map<int, HeroTypeID> heroChoices,
			std::map<int, CreatureID> creatureChoices,
			size_t pickIdx)
		{
			if(pickIdx >= creaturePickBonusIds.size())
			{
				showTierPickerChain(heroChoices, creatureChoices, {}, 0);
				return;
			}
			const int currentBonusId = creaturePickBonusIds[pickIdx];

			std::vector<std::string> creatureNames;
			std::vector<CreatureID> creatureIds;
			std::vector<std::shared_ptr<IImage>> creatureImages;
			const HeroTypeID lockedHero = getCampaign()->getLockedHero();
			if(lockedHero.hasValue())
			{
				const std::vector<std::pair<CreatureID, int32_t>> * fixedArmy = nullptr;
				if(getCampaign()->hasFixedHeroArmy(lockedHero))
					fixedArmy = &getCampaign()->getFixedHeroArmy(lockedHero);

				std::vector<CampaignBonus> allBonuses = getCampaign()->getPersistentBonuses();
				for(int bid : selectedBonusIds)
				{
					if(bid >= 0 && bid < static_cast<int>(bonuses.size()))
						allBonuses.push_back(bonuses[bid]);
				}

				const auto * heroType = lockedHero.toHeroType();
				auto army = projectArmy(heroType, allBonuses, fixedArmy);
				if(getCampaign()->hasBuiltInRule(RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY))
				{
					army.clear();
					int dragonCount = 1;
					for(const auto & b : allBonuses)
					{
						if(b.getType() == CampaignBonusType::MONSTER)
						{
							const auto & m = b.getValue<CampaignBonusCreatures>();
							if(m.creature == CreatureID::AZURE_DRAGON)
								dragonCount += m.amount;
						}
					}
					army.emplace_back(CreatureID::AZURE_DRAGON, dragonCount);
				}
				for(const auto & [cid, count] : army)
				{
					const auto * cre = cid.toCreature();
					if(!cre) continue;
					creatureNames.push_back(std::to_string(count) + " " + cre->getNamePluralTranslated());
					creatureIds.push_back(cid);
					auto img = ENGINE->renderHandler().loadImage(AnimationPath::builtin("CPRSMALL"), cre->getIconIndex(), 0, EImageBlitMode::OPAQUE);
					if(img)
						img->scaleTo(Point(35, 23), EScalingAlgorithm::NEAREST);
					creatureImages.push_back(img);
				}
			}
			if(creatureNames.empty())
			{
				showTierPickerChain(heroChoices, creatureChoices, {}, 0);
				return;
			}
			const std::string title = (creaturePickBonusIds.size() > 1)
				? "Double Creature Stack (" + std::to_string(pickIdx + 1) + "/" + std::to_string(creaturePickBonusIds.size()) + ")"
				: "Double Creature Stack";
			auto window = std::make_shared<CObjectListWindow>(
				creatureNames, nullptr, title,
				"Choose which creature stack to double.",
				[currentBonusId, creatureIds, heroChoices, creatureChoices, pickIdx, showCreaturePickerChainPtr](int index) mutable
				{
					if(index >= 0 && index < static_cast<int>(creatureIds.size()))
						creatureChoices[currentBonusId] = creatureIds[index];
					(*showCreaturePickerChainPtr)(heroChoices, creatureChoices, pickIdx + 1);
				},
				0, creatureImages);
			window->disableCancel();
			ENGINE->windows().pushWindow(window);
		};
		auto showCreaturePicker = [showCreaturePickerChainPtr](
			std::map<int, HeroTypeID> heroChoices)
		{
			(*showCreaturePickerChainPtr)(std::move(heroChoices), {}, 0);
		};

		// ── EXTRA_HERO_FIXED_CHOICE: show hero picker if needed ───────────
		if(bonusIdNeedingHeroPick >= 0 && heroPickBonus.candidates[0].hasValue())
		{
			std::vector<std::string> heroNames;
			std::vector<std::shared_ptr<IImage>> heroImages;
			for(int i = 0; i < 5 && heroPickBonus.candidates[i].hasValue(); ++i)
			{
				const auto * ht = heroPickBonus.candidates[i].toHeroType();
				heroNames.push_back(ht ? ht->getNameTranslated() : "?");
				auto img = ENGINE->renderHandler().loadImage(AnimationPath::builtin("PortraitsSmall"), ht ? ht->imageIndex : 0, 0, EImageBlitMode::OPAQUE);
				if(img)
					img->scaleTo(Point(35, 23), EScalingAlgorithm::NEAREST);
				heroImages.push_back(img);
			}
			auto window = std::make_shared<CObjectListWindow>(
				heroNames, nullptr,
				"Extra Hero: Pick 1 of 5",
				"Choose your fixed extra hero for this campaign.",
				[bonusIdNeedingHeroPick, heroPickBonus, showCreaturePicker](int index)
				{
					std::map<int, HeroTypeID> choices;
					if(index >= 0 && index < 5 && heroPickBonus.candidates[index].hasValue())
						choices[bonusIdNeedingHeroPick] = heroPickBonus.candidates[index];
					showCreaturePicker(choices);
				},
				0, heroImages);
			window->onPopup = [heroPickBonus](int idx)
			{
				if(idx < 0 || idx >= 5 || !heroPickBonus.candidates[idx].hasValue())
					return;
				const HeroTypeID heroId = heroPickBonus.candidates[idx];
				const auto * hero = heroId.toHeroType();
				auto comp = std::make_shared<CComponent>(ComponentType::HERO_PORTRAIT, heroId);
				std::string text = hero->getNameTranslated()
					+ "\n\n" + hero->getSpecialtyNameTranslated()
					+ ": " + hero->getSpecialtyDescriptionTranslated();
				CRClickPopup::createAndPush(text, comp);
			};
			window->disableCancel();
			ENGINE->windows().pushWindow(window);
			return;
		}

		// ── Creature stack picker (no hero picker needed) ────────────────
		if(!creaturePickBonusIds.empty())
		{
			showCreaturePicker({});
			return;
		}

		// ── Tier picker (no hero/creature picker needed) ─────────────────
		if(!tierPickBonuses.empty())
		{
			showTierPickerChain({}, {}, {}, 0);
			return;
		}

		// ── Auto Adventure path (no pickers needed) ──────────────────────
		if(isAutoAdventure)
		{
			pendingAutoAdventure = false;
			pendingAutoAdventureFallback = false;
			const int32_t cumG = refreshSpentGold + prevRefreshCostGold;
			const int32_t cumO = refreshSpentOre  + prevRefreshCostOre;
			const int32_t cumW = refreshSpentWood + prevRefreshCostWood;
			const int64_t cumE = refreshSpentExp  + prevRefreshCostExp;
			if(!selectedBonusIds.empty() || cumG != 0 || cumO != 0 || cumW != 0 || cumE != 0)
			{
				logGlobal->info("setCampaignBonuses (auto-adv-direct): cumulative refresh g=%d o=%d w=%d e=%lld",
					cumG, cumO, cumW, static_cast<long long>(cumE));
				GAME->server().setCampaignBonuses(selectedBonusIds, {}, {}, {}, cumG, cumO, cumW, cumE);
			}
			buttonStart->block(true);
			buttonBack->block(true);
			GAME->server().sendAutoAdventure(selectedBonusIds, isFallback);
			return;
		}

		doContinueAfterBonusSelection({}, {}, {});
		return;
	}

	// Refresh the description panel so the player can briefly see their confirmed
	// bonus choices on the selection screen before the loading screen appears.
	// This is purely cosmetic and does not affect bonus logic or ABANDON behaviour.
	refreshBonusSummary();

	if (!GAME->server().validateGameStart())
		return;

	auto showPrologVideo = [this]()
	{
		auto exitCb = []()
		{
			logGlobal->info("Starting scenario %d", GAME->server().campaignMap.getNum());
			GAME->server().sendStartGame();
		};

		const CampaignScenario & scenario = getCampaign()->scenario(GAME->server().campaignMap);
		if(scenario.prolog.hasPrologEpilog)
		{
			ENGINE->windows().createAndPushWindow<CPrologEpilogVideo>(scenario.prolog, exitCb);
		}
		else
		{
			exitCb();
		}
	};
	
	//block buttons immediately
	buttonStart->block(true);
	buttonRestart->block(true);
	buttonVideo->block(true);
	buttonBack->block(true);

	if(GAME->interface()) // we're currently ingame, so ask for starting new map and end game
	{
		close();
		GAME->interface()->showYesNoDialog(LIBRARY->generaltexth->allTexts[67], [=]()
		{
			showPrologVideo();
		}, 0);
	}
	else
	{
		showPrologVideo();
	}
}

void CBonusSelection::restartMap()
{
	close();
	GAME->interface()->showYesNoDialog(
		LIBRARY->generaltexth->allTexts[67],
		[=]()
		{
			ENGINE->dispatchMainThread(
				[]()
				{
					GAME->server().sendRestartGame();
				}
			);
		},
		0
	);
}

void CBonusSelection::increaseDifficulty()
{
	GAME->server().setDifficulty(GAME->server().si->difficulty + 1);
}

void CBonusSelection::decreaseDifficulty()
{
	// avoid negative overflow (0 - 1 = 255)
	if (GAME->server().si->difficulty > 0)
		GAME->server().setDifficulty(GAME->server().si->difficulty - 1);
}

CBonusSelection::CRegion::CRegion(CampaignScenarioID id, bool accessible, bool selectable, bool labelOnly, const CampaignRegions & campDsc)
	: CIntObject(LCLICK | SHOW_POPUP | TIME), idOfMapAndRegion(id), accessible(accessible), selectable(selectable), labelOnly(labelOnly), blinkAnim({})
{
	OBJECT_CONSTRUCTION;

	pos += campDsc.getPosition(id);

	auto color = GAME->server().si->campState->scenario(idOfMapAndRegion).regionColor;

	graphicsNotSelected = std::make_shared<CPicture>(campDsc.getAvailableName(id, color));
	graphicsNotSelected->disable();
	graphicsSelected = std::make_shared<CPicture>(campDsc.getSelectedName(id, color));
	graphicsSelected->disable();
	graphicsStriped = std::make_shared<CPicture>(campDsc.getConqueredName(id, color));
	graphicsStriped->disable();
	pos.w = graphicsNotSelected->pos.w;
	pos.h = graphicsNotSelected->pos.h;

	auto labelPos = campDsc.getLabelPosition(id);
	if(labelPos)
	{
		auto mapHeader = GAME->server().si->campState->getMapHeader(idOfMapAndRegion);
		label = std::make_shared<CLabel>((*labelPos).x, (*labelPos).y, FONT_SMALL, ETextAlignment::CENTER, Colors::WHITE, mapHeader->name.toString());
	}
}

void CBonusSelection::CRegion::updateState(bool disableAll)
{
	if(labelOnly)
		return;

	if(disableAll)
	{
		graphicsNotSelected->disable();
		graphicsSelected->disable();
		graphicsStriped->disable();
	}
	else if(!accessible)
	{
		graphicsNotSelected->disable();
		graphicsSelected->disable();
		graphicsStriped->enable();
	}
	else if(GAME->server().campaignMap == idOfMapAndRegion)
	{
		graphicsNotSelected->disable();
		graphicsSelected->enable();
		graphicsStriped->disable();
	}
	else
	{
		graphicsNotSelected->enable();
		graphicsSelected->disable();
		graphicsStriped->disable();
	}
}

void CBonusSelection::CRegion::tick(uint32_t msPassed)
{
	if(!accessible)
	{
		removeUsedEvents(TIME);
		return;
	}

	blinkAnim.msPassed += msPassed;
	if(blinkAnim.msPassed >= 150)
	{
		blinkAnim.state = !blinkAnim.state;
		blinkAnim.msPassed -= 150;
		if(blinkAnim.state)
			blinkAnim.count++;
		else if(blinkAnim.count >= 3)
			removeUsedEvents(TIME);
	}
	updateState(blinkAnim.state);
	setRedrawParent(true);
	redraw();
}

void CBonusSelection::CRegion::clickReleased(const Point & cursorPosition)
{
	if(!labelOnly && selectable && !graphicsNotSelected->getSurface()->isTransparent(cursorPosition - pos.topLeft()))
	{
		GAME->server().setCampaignMap(idOfMapAndRegion);
	}
}

void CBonusSelection::CRegion::showPopupWindow(const Point & cursorPosition)
{
	// FIXME: For some reason "down" is only ever contain indeterminate_value
	auto & text = GAME->server().si->campState->scenario(idOfMapAndRegion).regionText;
	if(!labelOnly && !graphicsNotSelected->getSurface()->isTransparent(cursorPosition - pos.topLeft()) && !text.empty())
	{
		CRClickPopup::createAndPush(text.toString());
	}
}
