/*
 * CGameStateCampaign.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CGameStateCampaign.h"

#include "CGameState.h"
#include "QuestInfo.h"

#include "../campaign/CampaignState.h"
#include "../entities/artifact/ArtifactUtils.h"
#include "../entities/artifact/CArtifact.h"
#include "../entities/building/CBuilding.h"
#include "../entities/hero/CHeroClass.h"
#include "../entities/hero/CHero.h"
#include "../CSkillHandler.h"
#include "../bonuses/BonusCustomTypes.h"
#include "../bonuses/BonusParameters.h"
#include "../bonuses/Limiters.h"
#include "../mapping/CMapEditManager.h"
#include "../mapObjects/CGCreature.h"
#include "../mapObjects/CGHeroInstance.h"
#include "../mapObjects/CGTownInstance.h"
#include "../mapObjects/MiscObjects.h"
#include "../networkPacks/ArtifactLocation.h"
#include "../mapObjectConstructors/AObjectTypeHandler.h"
#include "../mapObjectConstructors/CObjectClassesHandler.h"
#include "../StartInfo.h"
#include "../mapping/CMap.h"
#include "../CPlayerState.h"
#include "mapping/MapFormatSettings.h"

#include <vstd/RNG.h>
#include "../CRandomGenerator.h"
#include <vcmi/HeroTypeService.h>

#include "../GameLibrary.h"
#include "../entities/artifact/CArtHandler.h"
#include "../entities/artifact/EArtifactClass.h"
#include "../entities/faction/CFaction.h"
#include "../entities/faction/CTown.h"
#include "../entities/faction/CTownHandler.h"
#include "../mapObjects/CGCreature.h"
#include "../mapObjects/CRewardableObject.h"
#include "../CCreatureHandler.h"
#include "../spells/CSpellHandler.h"

#include "../callback/IGameRandomizer.h"
#include "../entities/hero/CHeroHandler.h"
#include "../mapObjects/army/CCommanderInstance.h"

VCMI_LIB_NAMESPACE_BEGIN

CampaignHeroReplacement::CampaignHeroReplacement(std::shared_ptr<CGHeroInstance> hero, const ObjectInstanceID & heroPlaceholderId):
	hero(hero),
	heroPlaceholderId(heroPlaceholderId)
{
}

CGameStateCampaign::CGameStateCampaign() = default;

CGameStateCampaign::CGameStateCampaign(CGameState * owner):
	gameState(owner)
{
	assert(gameState->scenarioOps->mode == EStartMode::CAMPAIGN);
	assert(gameState->scenarioOps->campState != nullptr);
}

void CGameStateCampaign::setGamestate(CGameState * owner)
{
	gameState = owner;
}

std::optional<CampaignBonus> CGameStateCampaign::currentBonus() const
{
	auto campaignState = gameState->scenarioOps->campState;
	return campaignState->getBonus(*campaignState->currentScenario());
}

std::vector<CampaignBonus> CGameStateCampaign::currentBonuses() const
{
	auto campaignState = gameState->scenarioOps->campState;
	std::vector<CampaignBonus> result = campaignState->getPersistentBonuses();
	auto scenarioBonuses = campaignState->getBonuses(*campaignState->currentScenario());
	result.insert(result.end(), scenarioBonuses.begin(), scenarioBonuses.end());
	return result;
}

std::optional<CampaignScenarioID> CGameStateCampaign::getHeroesSourceScenario() const
{
	auto campaignState = gameState->scenarioOps->campState;
	for(const auto & bonus : currentBonuses())
	{
		if(bonus.getType() == CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO)
			return bonus.getValue<CampaignBonusHeroesFromScenario>().scenario;
	}

	return campaignState->lastScenario();
}

void CGameStateCampaign::trimCrossoverHeroesParameters(vstd::RNG & randomGenerator, const CampaignTravel & travelOptions)
{
	// TODO this logic (what should be kept) should be part of CScenarioTravel and be exposed via some clean set of methods
	if(!travelOptions.whatHeroKeeps.experience)
	{
		//trimming experience
		for(auto & hero : campaignHeroReplacements)
		{
			hero.hero->initExp(randomGenerator);
		}
	}

	if(!travelOptions.whatHeroKeeps.primarySkills)
	{
		//trimming prim skills
		for(auto & hero : campaignHeroReplacements)
		{
			for(auto skill : PrimarySkill::ALL_SKILLS())
			{
				auto sel = Selector::type()(BonusType::PRIMARY_SKILL)
					.And(Selector::subtype()(BonusSubtypeID(skill)))
					.And(Selector::sourceType()(BonusSource::HERO_BASE_SKILL));

				hero.hero->getLocalBonus(sel)->val = hero.hero->getHeroClass()->primarySkillInitial[skill.getNum()];
			}
		}
	}

	if(!travelOptions.whatHeroKeeps.secondarySkills)
	{
		//trimming sec skills
		for(auto & hero : campaignHeroReplacements)
		{
			hero.hero->secSkills = hero.hero->getHeroType()->secSkillsInit;
			hero.hero->recreateSecondarySkillsBonuses();
		}
	}

	if(!travelOptions.whatHeroKeeps.spells)
	{
		for(auto & hero : campaignHeroReplacements)
		{
			hero.hero->removeSpellbook();
		}
	}

	if(!travelOptions.whatHeroKeeps.artifacts)
	{
		//trimming artifacts
		for(auto & hero : campaignHeroReplacements)
		{
			const auto & checkAndRemoveArtifact = [&](const ArtifactPosition & artifactPosition) -> bool
			{
				if(artifactPosition == ArtifactPosition::SPELLBOOK)
					return false; // do not handle spellbook this way

				const ArtSlotInfo *info = hero.hero->getSlot(artifactPosition);
				if(!info)
					return false;

				// FIXME: double-check how H3 handles case of transferring components of a combined artifact if entire combined artifact is not transferrable
				// For example, what happens if hero has assembled Angelic Alliance, AA is not marked is transferrable, but Sandals can be transferred? Should artifact be disassembled?
				if (info->locked)
					return false;

				// TODO: why would there be nullptr artifacts?
				const CArtifactInstance *art = info->getArt();
				if(!art)
					return false;

				ArtifactLocation al(hero.hero->id, artifactPosition);

				bool takeable = travelOptions.artifactsKeptByHero.count(art->getTypeId());
				bool locked = hero.hero->getSlot(al.slot)->locked;

				if (!locked && takeable)
				{
					logGlobal->debug("Artifact %s from slot %d of hero %s will be transferred to next scenario", art->getType()->getJsonKey(), al.slot.getNum(), hero.hero->getHeroTypeName());
					hero.transferrableArtifacts.push_back(artifactPosition);
				}

				if (!locked && !takeable)
				{
					logGlobal->debug("Removing artifact %s from slot %d of hero %s", art->getType()->getJsonKey(), al.slot.getNum(), hero.hero->getHeroTypeName());
					gameState->map->removeArtifactInstance(*hero.hero, al.slot);
					return true;
				}
				return false;
			};

			// process on copy - removal of artifact will invalidate container
			auto artifactsWorn = hero.hero->artifactsWorn;
			for(const auto & art : artifactsWorn)
				checkAndRemoveArtifact(art.first);

			for (int slotNumber = 0; slotNumber < hero.hero->artifactsInBackpack.size();)
			{
				if (checkAndRemoveArtifact(ArtifactPosition::BACKPACK_START + slotNumber))
					continue; // artifact was removed and backpack slots were shifted -> test this slot again
				else
					slotNumber++; // artifact was kept for transfer -> test next slot
			};
		}
	}

	//trimming creatures
	for(auto & hero : campaignHeroReplacements)
	{
		auto shouldSlotBeErased = [&](CStackInstance & j) -> bool
		{
			CreatureID crid = j.getCreatureID();
			return !travelOptions.monstersKeptByHero.count(crid);
		};

		//generate list of slots without removing anything first to avoid iterator invalidation
		std::vector<SlotID> slotsToErase;

		for(auto &slotPair : hero.hero->Slots())
			if(shouldSlotBeErased(*slotPair.second))
				slotsToErase.push_back(slotPair.first);

		for (const auto slotID : slotsToErase)
			hero.hero->eraseStack(slotID);
	}

	// Add spell flag to ensure that hero without spellbook won't receive one as part of initHero call
	for(auto & hero : campaignHeroReplacements)
		hero.hero->addSpellToSpellbook(SpellID::SPELLBOOK_PRESET);

	// Removing short-term bonuses
	for(auto & hero : campaignHeroReplacements)
	{
		hero.hero->removeBonusesRecursive(CSelector(Bonus::OneDay)
			.Or(CSelector(Bonus::OneWeek))
			.Or(CSelector(Bonus::NTurns))
			.Or(CSelector(Bonus::NDays))
			.Or(CSelector(Bonus::OneBattle)));
	}
}

void CGameStateCampaign::placeCampaignHeroes(vstd::RNG & randomGenerator)
{
	// place bonus heroes
	const auto & campaignState = gameState->scenarioOps->campState;
	for(const auto & campaignBonus : currentBonuses())
	{
		if(campaignBonus.getType() != CampaignBonusType::HERO)
			continue;

		const auto & campaignBonusValue = campaignBonus.getValue<CampaignBonusStartingHero>();
		const auto & playerColor = campaignBonusValue.startingPlayer;
		const auto & it = gameState->scenarioOps->playerInfos.find(playerColor);
		if(it != gameState->scenarioOps->playerInfos.end())
		{
			HeroTypeID heroTypeId = campaignBonusValue.hero;
			if(heroTypeId == HeroTypeID::CAMP_RANDOM) // random bonus hero
			{
				heroTypeId = gameState->pickUnusedHeroTypeRandomly(randomGenerator, playerColor);
			}

			gameState->placeStartingHero(playerColor, HeroTypeID(heroTypeId), gameState->map->players[playerColor.getNum()].posOfMainTown);
		}
	}

	logGlobal->debug("\tGenerate list of hero placeholders");
	generateCampaignHeroesToReplace();

	logGlobal->debug("\tPrepare crossover heroes");
	trimCrossoverHeroesParameters(randomGenerator, campaignState->scenario(*campaignState->currentScenario()).travelOptions);

	// Roguelike: the trim above strips all spells (whatHeroKeeps.spells is false).
	// Re-add the hero's native starting spells from their type definition so that
	// spell-specialist heroes (e.g. Loynis/Prayer) keep their signature spell.
	if(campaignState->isRoguelikeCampaign())
	{
		for(auto & hero : campaignHeroReplacements)
		{
			const auto * heroType = hero.hero->getHeroType();
			if(heroType)
			{
				for(const auto & spellId : heroType->spells)
					hero.hero->addSpellToSpellbook(spellId);
			}
		}
	}

	// remove same heroes on the map which will be added through crossover heroes
	// INFO: we will remove heroes because later it may be possible that the API doesn't allow having heroes
	// with the same hero type id
	std::vector<std::shared_ptr<CGObjectInstance>> removedHeroes;

	std::set<HeroTypeID> reservedHeroes = campaignState->getReservedHeroes();
	std::set<HeroTypeID> heroesToRemove;

	for (auto const & heroID : reservedHeroes )
	{
		// Do not replace reserved heroes initially, e.g. in 1st campaign scenario in which they appear
		if (!campaignState->getHeroByType(heroID).isNull())
			heroesToRemove.insert(heroID);
	}

	for(auto & replacement : campaignHeroReplacements)
		if (replacement.heroPlaceholderId.hasValue())
			heroesToRemove.insert(replacement.hero->getHeroTypeID());

	for(auto & heroID : heroesToRemove)
	{
		auto * hero = gameState->getUsedHero(heroID);
		if(hero)
		{
			removedHeroes.push_back(gameState->map->eraseObject(hero->id));
		}
	}

	logGlobal->debug("\tReplace placeholders with heroes");
	replaceHeroesPlaceholders();

	// now add removed heroes again with unused type ID
	for(auto object : removedHeroes)
	{
		auto hero = dynamic_cast<CGHeroInstance*>(object.get());
		HeroTypeID heroTypeId;
		if(hero->ID == Obj::HERO)
		{
			heroTypeId = gameState->pickUnusedHeroTypeRandomly(randomGenerator, hero->tempOwner);
		}
		else if(hero->ID == Obj::PRISON)
		{
			auto unusedHeroTypeIds = gameState->getUnusedAllowedHeroes();
			if(!unusedHeroTypeIds.empty())
			{
				heroTypeId = (*RandomGeneratorUtil::nextItem(unusedHeroTypeIds, randomGenerator));
			}
			else
			{
				logGlobal->error("No free hero type ID found to replace prison.");
				assert(0);
			}
		}
		else
		{
			assert(0); // should not happen
		}

		hero->setHeroType(heroTypeId);
		gameState->map->getEditManager()->insertObject(object);
	}
}

void CGameStateCampaign::giveCampaignBonusToHero(CGHeroInstance * hero)
{
	auto curBonus = currentBonus();
	if(curBonus)
		giveCampaignBonusToHero(*curBonus, hero);
}

void CGameStateCampaign::giveCampaignBonusToHero(const CampaignBonus & bonus, CGHeroInstance * hero)
{
	assert(bonus.isBonusForHero());

	//apply bonus
	switch(bonus.getType())
	{
		case CampaignBonusType::SPELL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusSpell>();
			hero->addSpellToSpellbook(bonusValue.spell);
			if(bonusValue.spell2 != SpellID::NONE)
				hero->addSpellToSpellbook(bonusValue.spell2);
			break;
		}
		case CampaignBonusType::MONSTER:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusCreatures>();
			// getSlotFor returns the existing slot for this creature (merge) or the first free slot.
			const SlotID slot = hero->getSlotFor(bonusValue.creature);
			if(slot.validSlot())
				hero->addToSlot(slot, bonusValue.creature, bonusValue.amount);
			else
			logGlobal->warn("Cannot add creature bonus (%s) - all %d army slots occupied with different creature types",
				bonusValue.creature.toCreature()->getNamePluralTranslated(), GameConstants::ARMY_SIZE);
			break;
		}
		case CampaignBonusType::CREATURE_UPGRADE:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusCreatureUpgrade>();

			// Collect ALL slots that hold the base creature — the hero may have more
			// than one stack (e.g. two stacks of Water Elementals) and every one of
			// them must be upgraded, not just the first.
			std::vector<SlotID> slotsToUpgrade;
			for(const auto & [slot, stack] : hero->Slots())
				if(stack && stack->getType()->getId() == bonusValue.fromCreature)
					slotsToUpgrade.push_back(slot);

			if(slotsToUpgrade.empty())
			{
			logGlobal->warn("Cannot apply creature upgrade (%s -> %s) - source creature not found in hero army",
				bonusValue.fromCreature.toCreature()->getNamePluralTranslated(),
				bonusValue.toCreature.toCreature()->getNamePluralTranslated());
				break;
			}

			// Upgrade every matching slot in-place.
			for(const SlotID fromSlot : slotsToUpgrade)
				hero->setStackType(fromSlot, bonusValue.toCreature);

			// Merge all upgraded stacks into the first one so the army stays tidy.
			// (If there was only one matching slot this loop does nothing.)
			const SlotID baseSlot = slotsToUpgrade.front();
			for(size_t i = 1; i < slotsToUpgrade.size(); ++i)
			{
				const SlotID dupSlot = slotsToUpgrade[i];
				if(!hero->slotEmpty(dupSlot))
				{
					const int cnt = hero->getStackCount(dupSlot);
					hero->eraseStack(dupSlot);
					hero->addToSlot(baseSlot, bonusValue.toCreature, cnt);
				}
			}

			// Merge with any OTHER pre-existing slot of the target creature type.
			// Without this, the upgrade can temporarily create duplicate-type slots
			// that block subsequent MONSTER bonuses from finding free army slots
			// (the post-pass merge runs too late to help).
			std::pair<SlotID, SlotID> mergeable;
			while(hero->mergeableStacks(mergeable))
			{
				const int cnt = hero->getStackCount(mergeable.second);
				const CreatureID cid = hero->getCreature(mergeable.first)->getId();
				hero->eraseStack(mergeable.second);
				hero->addToSlot(mergeable.first, cid, cnt);
			}
			break;
		}
		case CampaignBonusType::ARTIFACT:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusArtifact>();
			if(!bonusValue.artifact.hasValue())
			{
				logGlobal->warn("Campaign bonus: artifact ID is invalid (mod may be missing) — skipping");
				break;
			}
			if(!gameState->giveHeroArtifact(hero, bonusValue.artifact))
				logGlobal->error("Cannot give starting artifact - no free slots!");
			break;
		}
		case CampaignBonusType::SPELL_SCROLL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusSpellScroll>();
			const auto scroll = gameState->createScroll(bonusValue.spell);
			const auto slot = ArtifactUtils::getArtAnyPosition(hero, scroll->getTypeId());
			if(ArtifactUtils::isSlotEquipment(slot) || ArtifactUtils::isSlotBackpack(slot))
				gameState->map->putArtifactInstance(*hero, scroll->getId(), slot);
			else
				logGlobal->error("Cannot give starting scroll - no free slots!");
			break;
		}
		case CampaignBonusType::PRIMARY_SKILL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusPrimarySkill>();
			for(auto skill : PrimarySkill::ALL_SKILLS())
			{
				int val = bonusValue.amounts[skill.getNum()];
				if(val == 0)
					continue;

				auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
				auto bb = std::make_shared<Bonus>( BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL, BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(currentScenario), BonusSubtypeID(skill) );
				hero->addNewBonus(bb);
			}
			break;
		}
		case CampaignBonusType::SECONDARY_SKILL:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusSecondarySkill>();
			hero->setSecSkillLevel(bonusValue.skill, bonusValue.mastery, ChangeValueMode::ABSOLUTE);
			break;
		}
		case CampaignBonusType::HERO_EXPERIENCE:
		{
			// Set the hero's experience directly; the server will trigger the interactive
			// level-up popup (onAdvInterfaceReady) so the player chooses skills normally.
			const auto & bonusValue = bonus.getValue<CampaignBonusHeroExperience>();
			hero->exp += bonusValue.experience;
		logGlobal->info("HERO_EXPERIENCE bonus applied: hero=%s exp+=%d totalExp=%d",
			hero->getNameTranslated(), static_cast<int>(bonusValue.experience), static_cast<int>(hero->exp));

			// Give the same experience to the commander so it levels up alongside the hero.
			// Commander level-up is triggered via expGiven() after all hero levels are resolved.
			CCommanderInstance * cmd = hero->getCommander();
			if(cmd && cmd->alive)
				cmd->giveTotalStackExperience(bonusValue.experience);
			break;
		}
		case CampaignBonusType::EXCLUDE_CREATURE:
		{
			// Roguelike: suppress a native creature type that the hero normally starts with.
			// Must be applied before MONSTER bonuses so only the native stack is removed.
			const auto & bonusValue = bonus.getValue<CampaignBonusExcludeCreature>();
			const SlotID slot = hero->getSlotFor(bonusValue.creature);
			if(slot.validSlot() && !hero->slotEmpty(slot))
				hero->eraseStack(slot);
			break;
		}
		case CampaignBonusType::MOVEMENT_POINTS:
		{
			// Roguelike: permanent bonus to the hero's land movement points.
			const auto & bonusValue = bonus.getValue<CampaignBonusMovementPoints>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
			auto bb = std::make_shared<Bonus>(
				BonusDuration::PERMANENT, BonusType::MOVEMENT,
				BonusSource::CAMPAIGN_BONUS, bonusValue.points,
				BonusSourceID(currentScenario), BonusSubtypeID(BonusCustomSubtype::heroMovementLand));
			hero->addNewBonus(bb);
			break;
		}
		case CampaignBonusType::MORALE:
		{
			// Apply to PlayerState so ALL heroes of this player benefit — including
			// secondary heroes and heroes hired from taverns mid-game.
			const auto & bonusValue = bonus.getValue<CampaignBonusMorale>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
			auto bb = std::make_shared<Bonus>(
				BonusDuration::PERMANENT, BonusType::MORALE,
				BonusSource::CAMPAIGN_BONUS, bonusValue.amount,
				BonusSourceID(currentScenario));
			if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
				ps->addNewBonus(bb);
			break;
		}
		case CampaignBonusType::LUCK:
		{
			// Apply to PlayerState so ALL heroes of this player benefit — including
			// secondary heroes and heroes hired from taverns mid-game.
			const auto & bonusValue = bonus.getValue<CampaignBonusLuck>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
			auto bb = std::make_shared<Bonus>(
				BonusDuration::PERMANENT, BonusType::LUCK,
				BonusSource::CAMPAIGN_BONUS, bonusValue.amount,
				BonusSourceID(currentScenario));
			if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
				ps->addNewBonus(bb);
			break;
		}
		case CampaignBonusType::CREATURE_DEF_BUFF:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusCreatureDefBuff>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();

			auto limiter = std::make_shared<CreatureLevelLimiter>(bonusValue.tier, bonusValue.tier + 1);

			if(bonusValue.defense > 0)
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, bonusValue.defense,
					BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::DEFENSE),
					BonusValueType::BASE_NUMBER);
				bb->addLimiter(limiter);
				if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
					ps->addNewBonus(bb);
			}
			if(bonusValue.hp > 0)
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::STACK_HEALTH,
					BonusSource::CAMPAIGN_BONUS, bonusValue.hp,
					BonusSourceID(currentScenario));
				bb->valType = BonusValueType::BASE_NUMBER;
				bb->addLimiter(limiter);
				if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
					ps->addNewBonus(bb);
			}
			break;
		}
		case CampaignBonusType::CREATURE_ATK_BUFF:
		{
			const auto & bonusValue = bonus.getValue<CampaignBonusCreatureAtkBuff>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();

			auto limiter = std::make_shared<CreatureLevelLimiter>(bonusValue.tier, bonusValue.tier + 1);

			if(bonusValue.attack > 0)
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, bonusValue.attack,
					BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::ATTACK),
					BonusValueType::BASE_NUMBER);
				bb->addLimiter(limiter);
				if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
					ps->addNewBonus(bb);
			}
			if(bonusValue.damage > 0)
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::CREATURE_DAMAGE,
					BonusSource::CAMPAIGN_BONUS, bonusValue.damage,
					BonusSourceID(currentScenario), BonusSubtypeID(BonusCustomSubtype::creatureDamageBoth),
					BonusValueType::BASE_NUMBER);
				bb->addLimiter(limiter);
				if(PlayerState * ps = gameState->getPlayerState(hero->tempOwner))
					ps->addNewBonus(bb);
			}
			break;
		}
		case CampaignBonusType::DOUBLE_PRIMARY_SKILL:
		case CampaignBonusType::DOUBLE_HERO_EXP:
		case CampaignBonusType::DOUBLE_CREATURE_STACK:
			// Snapshot-based: the equivalent base bonus was already added at
			// persistence time (setCurrentMapAsConquered). Nothing to do here.
			break;
		case CampaignBonusType::SPELL_SPECIALTY_ENHANCE:
		{
			const auto & v = bonus.getValue<CampaignBonusSpellSpecialty>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
			if(v.specialtyKind == 0)
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::SPECIFIC_SPELL_DAMAGE,
					BonusSource::CAMPAIGN_BONUS, 15,
					BonusSourceID(currentScenario), BonusSubtypeID(v.spell));
				hero->addNewBonus(bb);
			}
			else
			{
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, BonusType::SPECIAL_ADD_VALUE_ENCHANT,
					BonusSource::CAMPAIGN_BONUS, 0,
					BonusSourceID(currentScenario), BonusSubtypeID(v.spell));
				bb->parameters = std::make_shared<BonusParameters>(v.addInfo);
				hero->addNewBonus(bb);
			}
		logGlobal->info("SPELL_SPECIALTY_ENHANCE: hero=%s spell=%d kind=%d addInfo=%d",
			hero->getNameTranslated(), v.spell.getNum(), v.specialtyKind, v.addInfo);
			break;
		}
		case CampaignBonusType::SKILL_SPECIALTY_ENHANCE:
		{
			const auto & v = bonus.getValue<CampaignBonusSkillSpecialty>();
			const auto & skillPtr = LIBRARY->skillh->objects[v.skill.getNum()];
			if(!skillPtr->specialtyTargetBonuses.empty())
			{
				const auto & target = skillPtr->specialtyTargetBonuses[0];
				auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT, target->type,
					BonusSource::CAMPAIGN_BONUS, v.enhanceValue,
					BonusSourceID(currentScenario), target->subtype);
				hero->addNewBonus(bb);
			}
			logGlobal->info("SKILL_SPECIALTY_ENHANCE: hero=%s skill=%d enhance=%d",
				hero->getNameTranslated(), v.skill.getNum(), v.enhanceValue);
			break;
		}
		case CampaignBonusType::BALLISTA_SPECIALTY_ENHANCE:
		{
			const auto & v = bonus.getValue<CampaignBonusBallistaSpecialty>();
			auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
			auto limiter = std::make_shared<CCreatureTypeLimiter>(
				*CreatureID(CreatureID::BALLISTA).toCreature(), false);

			auto atkBonus = std::make_shared<Bonus>(
				BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
				BonusSource::CAMPAIGN_BONUS, v.atkBonus,
				BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::ATTACK));
			atkBonus->limiter = limiter;
			hero->addNewBonus(atkBonus);

			auto defBonus = std::make_shared<Bonus>(
				BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
				BonusSource::CAMPAIGN_BONUS, v.defBonus,
				BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::DEFENSE));
			defBonus->limiter = limiter;
			hero->addNewBonus(defBonus);

			logGlobal->info("BALLISTA_SPECIALTY_ENHANCE: hero=%s atk+%d def+%d",
				hero->getNameTranslated(), v.atkBonus, v.defBonus);
			break;
		}
		default:
			break;
	}
}

void CGameStateCampaign::replaceHeroesPlaceholders()
{
	for(const auto & campaignHeroReplacement : campaignHeroReplacements)
	{
		if (!campaignHeroReplacement.heroPlaceholderId.hasValue())
			continue;

		auto heroPlaceholder = gameState->map->getObject(campaignHeroReplacement.heroPlaceholderId);
		auto heroToPlace = campaignHeroReplacement.hero;

		if(heroPlaceholder->tempOwner.isValidPlayer())
			heroToPlace->tempOwner = heroPlaceholder->tempOwner;

		heroToPlace->setAnchorPos(heroPlaceholder->anchorPos());
		heroToPlace->setHeroType(heroToPlace->getHeroTypeID());
		heroToPlace->appearance = heroToPlace->getObjectHandler()->getTemplates().front();
		heroToPlace->instanceName = heroPlaceholder->instanceName;

		gameState->map->replaceObject(campaignHeroReplacement.heroPlaceholderId, heroToPlace);
	}
}

void CGameStateCampaign::transferMissingArtifacts(const CampaignTravel & travelOptions)
{
	CGHeroInstance * receiver = nullptr;

	for(auto hero : gameState->map->getObjects<CGHeroInstance>())
	{
		if (!hero->getOwner().isValidPlayer())
			continue; // prisons

		if (gameState->getPlayerState(hero->getOwner())->isHuman())
		{
			receiver = hero;
			break;
		}
	}
	assert(receiver);

	for(const auto & campaignHeroReplacement : campaignHeroReplacements)
	{
		if (campaignHeroReplacement.heroPlaceholderId.hasValue())
			continue;

		auto donorHero = campaignHeroReplacement.hero;

		if (!donorHero)
			throw std::runtime_error("Failed to find hero to take artifacts from! Scenario: " + gameState->map->name.toString());

		// process in reverse - 2nd artifact from a backpack must be processed before 1st one to avoid invalidation of artifact positions
		for (auto const & artLocation : boost::adaptors::reverse(campaignHeroReplacement.transferrableArtifacts))
		{
			auto * artifact = donorHero->getArt(artLocation);

			logGlobal->debug("Removing artifact %s from slot %d of hero %s for transfer", artifact->getType()->getJsonKey(), artLocation.getNum(), donorHero->getHeroTypeName());
			gameState->map->removeArtifactInstance(*donorHero, artLocation);

			if (receiver)
			{
				logGlobal->debug("Granting artifact %s to hero %s for transfer", artifact->getType()->getJsonKey(), receiver->getHeroTypeName());

				const auto slot = ArtifactUtils::getArtAnyPosition(receiver, artifact->getTypeId());
				if(ArtifactUtils::isSlotEquipment(slot) || ArtifactUtils::isSlotBackpack(slot))
					gameState->map->putArtifactInstance(*receiver, artifact->getId(), slot);
				else
					logGlobal->error("Cannot transfer artifact - no free slots!");
			}
			else
				logGlobal->error("Cannot transfer artifact - no receiver hero!");
		}
	}
}

void CGameStateCampaign::generateCampaignHeroesToReplace()
{
	auto campaignState = gameState->scenarioOps->campState;

	std::vector<CGHeroPlaceholder *> placeholdersByPower;
	std::vector<CGHeroPlaceholder *> placeholdersByType;

	campaignHeroReplacements.clear();

	// find all placeholders on map
	for(auto heroPlaceholder : gameState->map->getObjects<CGHeroPlaceholder>())
	{
		// only 1 field must be set
		assert(heroPlaceholder->powerRank.has_value() != heroPlaceholder->heroType.has_value());

		if(heroPlaceholder->powerRank)
			placeholdersByPower.push_back(heroPlaceholder);

		if(heroPlaceholder->heroType)
			placeholdersByType.push_back(heroPlaceholder);
	}

	//selecting heroes by type
	for(const auto * placeholder : placeholdersByType)
	{
		const auto & node = campaignState->getHeroByType(*placeholder->heroType);
		if (node.isNull())
		{
			logGlobal->info("Hero crossover: Unable to replace placeholder for %d (%s)!", placeholder->heroType->getNum(), LIBRARY->heroTypes()->getById(*placeholder->heroType)->getNameTranslated());
			continue;
		}

		auto hero = campaignState->crossoverDeserialize(node, gameState->map.get());

		logGlobal->info("Hero crossover: Loading placeholder for %d (%s)", hero->getHeroType(), hero->getNameTranslated());

		campaignHeroReplacements.emplace_back(hero, placeholder->id);
	}

	auto lastScenario = getHeroesSourceScenario();

	if (lastScenario)
	{
		// sort hero placeholders descending power
		boost::range::sort(placeholdersByPower, [](const CGHeroPlaceholder * a, const CGHeroPlaceholder * b)
		{
			return *a->powerRank > *b->powerRank;
		});

		const auto & nodeList = campaignState->getHeroesByPower(lastScenario.value());
		auto nodeListIter = nodeList.begin();

		for(const auto * placeholder : placeholdersByPower)
		{
			if (nodeListIter == nodeList.end())
				break;

			if (!gameState->players.count(placeholder->getOwner()))
				continue; // illegal?

			// It looks like heroes placeholder by power can only be replaced for human player
			// Example where this is important: Spoils of War -> Greed
			// Meanwhile, placeholders by hero ID can be replaced for AI as well
			// Example: Armageddon's Blade -> To Kill A Hero
			if (!gameState->players.at(placeholder->getOwner()).isHuman())
				continue;

			auto hero = campaignState->crossoverDeserialize(*nodeListIter, gameState->map.get());
			nodeListIter++;

			logGlobal->info("Hero crossover: Loading placeholder as %d (%s)", hero->getHeroType(), hero->getNameTranslated());

			campaignHeroReplacements.emplace_back(hero, placeholder->id);
		}

		// Add remaining heroes without placeholders - to transfer their artifacts to placed heroes
		for (;nodeListIter != nodeList.end(); ++nodeListIter)
		{
			auto hero = campaignState->crossoverDeserialize(*nodeListIter, gameState->map.get());
			campaignHeroReplacements.emplace_back(hero, ObjectInstanceID::NONE);
		}
	}
}

void CGameStateCampaign::initHeroes(IGameRandomizer & gameRandomizer)
{
	auto allBonuses = currentBonuses();

	//find human player once
	PlayerColor humanPlayer=PlayerColor::NEUTRAL;
	for(auto & elem : gameState->players)
	{
		if(elem.second.human)
		{
			humanPlayer = elem.first;
			break;
		}
	}
	assert(humanPlayer != PlayerColor::NEUTRAL);

	const auto & heroes = gameState->players.at(humanPlayer).getHeroes();

	// Roguelike: restore the hero's fixed native army before campaign bonuses are applied.
	// Recording happens in recordRoguelikeFixedHeroArmy() which is called AFTER initMapObjects
	// so that initArmy has already run and produced the actual native stack counts.
	// On the very first stage (no recorded army yet) we skip restoration and let the hero
	// carry whatever army it currently has into the bonus-application pass below.
	{
		const auto & campaignState = gameState->scenarioOps->campState;
		if(campaignState->isRoguelikeCampaign())
		{
			for(const auto & hero : heroes)
			{
				const HeroTypeID heroId = hero->getHeroTypeID();
				if(campaignState->hasFixedHeroArmy(heroId))
				{
					// Subsequent stages: restore the recorded army so the base army
					// is identical before MONSTER/EXCLUDE_CREATURE/etc. are applied.
					hero->clearSlots();
					const auto & fixedSlots = campaignState->getFixedHeroArmy(heroId);
					for(int s = 0; s < static_cast<int>(fixedSlots.size()); ++s)
						hero->addToSlot(SlotID(s), fixedSlots[s].first, fixedSlots[s].second);
				}
				// First stage: no recorded army yet — initArmy will run in initMapObjects
				// and recordRoguelikeFixedHeroArmy() will capture the result afterwards.
			}
		}
	}

	// Helper: apply a bonus to the correct hero
	auto applyBonusToHero = [&](const CampaignBonus & chosenBonus)
	{
		if(!chosenBonus.isBonusForHero())
			return;
		if(chosenBonus.getTargetedHero() == HeroTypeID::CAMP_GENERATED.getNum())
			return;

		if(chosenBonus.getTargetedHero() == HeroTypeID::CAMP_STRONGEST.getNum())
		{
			// In roguelike campaigns an extra faction hero may have been placed alongside the
			// main carry-over hero.  Exclude it from the "strongest" search so that all
			// carry-over bonuses (spells, artifacts, experience, movement, …) always land on
			// the real carry-over hero and not on the freshly-spawned extra hero.
			const HeroTypeID extraHeroType = gameState->roguelikeExtraHeroType;

			int maxB = -1;
			for(int b = 0; b < (int)heroes.size(); ++b)
			{
				if(extraHeroType != HeroTypeID::NONE && heroes[b]->getHeroTypeID() == extraHeroType)
					continue; // never pick the roguelike extra hero as "strongest"
				if(maxB == -1 || CGHeroInstance::compareCampaignValue(heroes[b], heroes[maxB]))
					maxB = b;
			}
			if(maxB < 0)
				logGlobal->warn("Cannot give bonus to hero cause there are no heroes!");
			else
				giveCampaignBonusToHero(chosenBonus, heroes[maxB]);
		}
		else
		{
			for(auto & hero : heroes)
			{
				if(hero->getHeroTypeID().getNum() == chosenBonus.getTargetedHero())
				{
					giveCampaignBonusToHero(chosenBonus, hero);
					break;
				}
			}
		}
	};

	// Pass 1: apply EXCLUDE_CREATURE first so native stacks are removed before
	// MONSTER bonuses can add creatures of the same type back.
	for(const auto & chosenBonus : allBonuses)
		if(chosenBonus.getType() == CampaignBonusType::EXCLUDE_CREATURE)
			applyBonusToHero(chosenBonus);

	// Pass 2: apply all remaining hero bonuses except DOUBLE_* (deferred to Pass 3/4).
	for(const auto & chosenBonus : allBonuses)
	{
		if(chosenBonus.getType() == CampaignBonusType::EXCLUDE_CREATURE)
			continue;
		const auto bt = chosenBonus.getType();
		if(bt == CampaignBonusType::DOUBLE_PRIMARY_SKILL
		   || bt == CampaignBonusType::DOUBLE_HERO_EXP
		   || bt == CampaignBonusType::DOUBLE_CREATURE_STACK)
			continue;
		applyBonusToHero(chosenBonus);
	}

	auto campaignState = gameState->scenarioOps->campState;

	// After all bonuses are applied, merge any duplicate creature stacks that may have
	// arisen from a MONSTER bonus matching the hero's default army creature, or from a
	// CREATURE_UPGRADE that produced the same type as an already-existing slot.
	if(campaignState->isRoguelikeCampaign())
	{
		PlayerColor humanPlayer = PlayerColor::NEUTRAL;
		for(auto & elem : gameState->players)
			if(elem.second.human) { humanPlayer = elem.first; break; }

		if(humanPlayer != PlayerColor::NEUTRAL)
		{
			for(auto & hero : gameState->players.at(humanPlayer).getHeroes())
			{
				std::pair<SlotID, SlotID> mergeable;
				while(hero->mergeableStacks(mergeable))
				{
					const int count = hero->getStackCount(mergeable.second);
					const CreatureID cid = hero->getCreature(mergeable.first)->getId();
					hero->eraseStack(mergeable.second);
					hero->addToSlot(mergeable.first, cid, count);
				}
			}
		}
	}

	// Pass 3/4: apply DOUBLE_* from CURRENT-STAGE bonuses only.
	// Persistent DOUBLE_* already have their effects baked into snapshot base bonuses.
	if(campaignState->isRoguelikeCampaign() && campaignState->currentScenario().has_value())
	{
		// Find the strongest hero (same logic as applyBonusToHero for CAMP_STRONGEST).
		const HeroTypeID extraHeroType = gameState->roguelikeExtraHeroType;
		CGHeroInstance * strongestHero = nullptr;
		for(auto & h : heroes)
		{
			if(extraHeroType != HeroTypeID::NONE && h->getHeroTypeID() == extraHeroType)
				continue;
			if(!strongestHero || CGHeroInstance::compareCampaignValue(h, strongestHero))
				strongestHero = h;
		}

		if(strongestHero)
		{
			const auto currentStageBonuses = campaignState->getBonuses(*campaignState->currentScenario());

			// Pass 3: DOUBLE_CREATURE_STACK (after merge).
			for(const auto & b : currentStageBonuses)
			{
				if(b.getType() != CampaignBonusType::DOUBLE_CREATURE_STACK) continue;
				const auto & bonusValue = b.getValue<CampaignBonusDoubleCreatureStack>();
				if(bonusValue.creature == CreatureID::NONE) continue;
				for(const auto & [slot, stack] : strongestHero->Slots())
				{
					if(stack && stack->getType()->getId() == bonusValue.creature)
					{
						int newCount = stack->getCount() * 2;
						strongestHero->setStackCount(slot, newCount);
						logGlobal->info("DOUBLE_CREATURE_STACK: hero=%s creature=%s count doubled to %d",
							strongestHero->getNameTranslated(),
							bonusValue.creature.toCreature()->getNamePluralTranslated(), newCount);
						break;
					}
				}
			}

			// Pass 4: DOUBLE_PRIMARY_SKILL, DOUBLE_HERO_EXP.
			for(const auto & b : currentStageBonuses)
			{
				if(b.getType() == CampaignBonusType::DOUBLE_PRIMARY_SKILL)
				{
					const auto & bonusValue = b.getValue<CampaignBonusDoublePrimarySkill>();
					const int skillIdx = bonusValue.skill;
					int totalAccumulated = 0;
					for(const auto & pb : campaignState->getPersistentBonuses())
						if(pb.getType() == CampaignBonusType::PRIMARY_SKILL)
							totalAccumulated += pb.getValue<CampaignBonusPrimarySkill>().amounts[skillIdx];
					if(totalAccumulated > 0)
					{
						auto currentScenario = *campaignState->currentScenario();
						auto bb = std::make_shared<Bonus>(
							BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
							BonusSource::CAMPAIGN_BONUS, totalAccumulated,
							BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill(skillIdx)));
						strongestHero->addNewBonus(bb);
						logGlobal->info("DOUBLE_PRIMARY_SKILL: hero=%s skill=%d doubled by +%d",
							strongestHero->getNameTranslated(), skillIdx, totalAccumulated);
					}
				}
				else if(b.getType() == CampaignBonusType::DOUBLE_HERO_EXP)
				{
					TExpType totalExp = 0;
					for(const auto & pb : campaignState->getPersistentBonuses())
						if(pb.getType() == CampaignBonusType::HERO_EXPERIENCE)
							totalExp += pb.getValue<CampaignBonusHeroExperience>().experience;
					if(totalExp > 0)
					{
						strongestHero->exp += totalExp;
						logGlobal->info("DOUBLE_HERO_EXP: hero=%s exp doubled by +%lld",
							strongestHero->getNameTranslated(), static_cast<long long>(totalExp));
						CCommanderInstance * cmd = strongestHero->getCommander();
						if(cmd && cmd->alive)
							cmd->giveTotalStackExperience(totalExp);
					}
				}
			}
		}
	}

	// Roguelike: if EXTRA_HERO_EXP bonus is active, copy the main hero's experience
	// to the extra hero so they start at the same level.
	if(campaignState->isRoguelikeCampaign() && gameState->roguelikeExtraHeroType != HeroTypeID::NONE)
	{
		bool hasExtraHeroExp = false;
		for(const auto & pb : campaignState->getPersistentBonuses())
			if(pb.getType() == CampaignBonusType::EXTRA_HERO_EXP)
			{ hasExtraHeroExp = true; break; }
		if(!hasExtraHeroExp && campaignState->currentScenario().has_value())
			for(const auto & sb : campaignState->getBonuses(*campaignState->currentScenario()))
				if(sb.getType() == CampaignBonusType::EXTRA_HERO_EXP)
				{ hasExtraHeroExp = true; break; }

		if(hasExtraHeroExp)
		{
			PlayerColor humanPlayer = PlayerColor::NEUTRAL;
			for(auto & elem : gameState->players)
				if(elem.second.human) { humanPlayer = elem.first; break; }

			if(humanPlayer != PlayerColor::NEUTRAL)
			{
				const HeroTypeID mainHeroType = campaignState->getLockedHero();
				CGHeroInstance * mainHero = nullptr;
				CGHeroInstance * extraHero = nullptr;

				for(auto * h : gameState->players.at(humanPlayer).getHeroes())
				{
					if(mainHeroType.hasValue() && h->getHeroTypeID() == mainHeroType)
						mainHero = h;
					if(h->getHeroTypeID() == gameState->roguelikeExtraHeroType)
						extraHero = h;
				}

				if(mainHero && extraHero && extraHero->exp < mainHero->exp)
				{
				TExpType expDiff = mainHero->exp - extraHero->exp;
				logGlobal->info("ROGUELIKE EXTRA_HERO_EXP: extra hero %s exp %d -> %d",
					extraHero->getNameTranslated(), static_cast<int>(extraHero->exp), static_cast<int>(mainHero->exp));
					extraHero->exp = mainHero->exp;

					CCommanderInstance * cmd = extraHero->getCommander();
					if(cmd && cmd->alive)
						cmd->giveTotalStackExperience(expDiff);
				}
			}
		}

		// Roguelike: if EXTRA_HERO_PRIMARY_SKILL bonus is active, copy all primary skill
		// bonuses from the main hero to the extra hero.
		bool hasExtraHeroPrimarySkill = false;
		for(const auto & pb : campaignState->getPersistentBonuses())
			if(pb.getType() == CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL)
			{ hasExtraHeroPrimarySkill = true; break; }
		if(!hasExtraHeroPrimarySkill && campaignState->currentScenario().has_value())
			for(const auto & sb : campaignState->getBonuses(*campaignState->currentScenario()))
				if(sb.getType() == CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL)
				{ hasExtraHeroPrimarySkill = true; break; }

		if(hasExtraHeroPrimarySkill)
		{
			PlayerColor humanPlayer = PlayerColor::NEUTRAL;
			for(auto & elem : gameState->players)
				if(elem.second.human) { humanPlayer = elem.first; break; }
			if(humanPlayer != PlayerColor::NEUTRAL)
			{
				const HeroTypeID mainHeroType = campaignState->getLockedHero();
				CGHeroInstance * mainHero = nullptr;
				CGHeroInstance * extraHero = nullptr;
				for(auto * h : gameState->players.at(humanPlayer).getHeroes())
				{
					if(mainHeroType.hasValue() && h->getHeroTypeID() == mainHeroType)
						mainHero = h;
					if(h->getHeroTypeID() == gameState->roguelikeExtraHeroType)
						extraHero = h;
				}
				if(mainHero && extraHero)
				{
					for(auto skill : PrimarySkill::ALL_SKILLS())
					{
						const auto noArtifactSelector = Selector::type()(BonusType::PRIMARY_SKILL)
							.And(Selector::subtype()(BonusSubtypeID(skill)))
							.And(Selector::sourceType()(BonusSource::ARTIFACT).Not())
							.And(Selector::sourceType()(BonusSource::ARTIFACT_INSTANCE).Not());
						const int mainVal = mainHero->valOfBonuses(noArtifactSelector);
						const int extraVal = extraHero->valOfBonuses(noArtifactSelector);
						const int delta = mainVal - extraVal;
						if(delta > 0)
						{
							const auto baseSelector = Selector::typeSubtype(BonusType::PRIMARY_SKILL, BonusSubtypeID(skill))
								.And(Selector::sourceType()(BonusSource::HERO_BASE_SKILL));
							const int currentBase = extraHero->valOfBonuses(baseSelector);
							extraHero->pushPrimSkill(skill, currentBase + delta);
							logGlobal->info("ROGUELIKE EXTRA_HERO_PRIMARY_SKILL: extra hero %s prim[%d] +%d (base %d -> %d)",
								extraHero->getNameTranslated(), skill.getNum(), delta, currentBase, currentBase + delta);
						}
					}
				}
			}
		}

		// Roguelike: if EXTRA_HERO_SECONDARY_SKILL bonus is active, copy all secondary
		// skill bonuses from the main hero to the extra hero (take highest mastery per skill).
		bool hasExtraHeroSecondarySkill = false;
		for(const auto & pb : campaignState->getPersistentBonuses())
			if(pb.getType() == CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL)
			{ hasExtraHeroSecondarySkill = true; break; }
		if(!hasExtraHeroSecondarySkill && campaignState->currentScenario().has_value())
			for(const auto & sb : campaignState->getBonuses(*campaignState->currentScenario()))
				if(sb.getType() == CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL)
				{ hasExtraHeroSecondarySkill = true; break; }

		if(hasExtraHeroSecondarySkill)
		{
			PlayerColor humanPlayer = PlayerColor::NEUTRAL;
			for(auto & elem : gameState->players)
				if(elem.second.human) { humanPlayer = elem.first; break; }
			if(humanPlayer != PlayerColor::NEUTRAL)
			{
				const HeroTypeID mainHeroType = campaignState->getLockedHero();
				CGHeroInstance * mainHero = nullptr;
				CGHeroInstance * extraHero = nullptr;
				for(auto * h : gameState->players.at(humanPlayer).getHeroes())
				{
					if(mainHeroType.hasValue() && h->getHeroTypeID() == mainHeroType)
						mainHero = h;
					if(h->getHeroTypeID() == gameState->roguelikeExtraHeroType)
						extraHero = h;
				}
				if(mainHero && extraHero)
				{
					for(const auto & [skill, mastery] : mainHero->secSkills)
					{
						if(skill == SecondarySkill::NONE || mastery == 0)
							continue;
						const ui8 extraMastery = extraHero->getSecSkillLevel(skill);
						if(mastery > extraMastery)
						{
							extraHero->setSecSkillLevel(skill, mastery, ChangeValueMode::ABSOLUTE);
						logGlobal->info("ROGUELIKE EXTRA_HERO_SECONDARY_SKILL: extra hero %s sec[%d] -> %d",
							extraHero->getNameTranslated(), skill.getNum(), static_cast<int>(mastery));
						}
					}
				}
			}
		}

		// Roguelike: if EXTRA_HERO_SPELL bonus is active, copy all campaign-granted
		// spells from the main hero to the extra hero.
		bool hasExtraHeroSpell = false;
		for(const auto & pb : campaignState->getPersistentBonuses())
			if(pb.getType() == CampaignBonusType::EXTRA_HERO_SPELL)
			{ hasExtraHeroSpell = true; break; }
		if(!hasExtraHeroSpell && campaignState->currentScenario().has_value())
			for(const auto & sb : campaignState->getBonuses(*campaignState->currentScenario()))
				if(sb.getType() == CampaignBonusType::EXTRA_HERO_SPELL)
				{ hasExtraHeroSpell = true; break; }

		if(hasExtraHeroSpell)
		{
			PlayerColor humanPlayer = PlayerColor::NEUTRAL;
			for(auto & elem : gameState->players)
				if(elem.second.human) { humanPlayer = elem.first; break; }
			if(humanPlayer != PlayerColor::NEUTRAL)
			{
				const HeroTypeID mainHeroType = campaignState->getLockedHero();
				CGHeroInstance * mainHero = nullptr;
				CGHeroInstance * extraHero = nullptr;
				for(auto * h : gameState->players.at(humanPlayer).getHeroes())
				{
					if(mainHeroType.hasValue() && h->getHeroTypeID() == mainHeroType)
						mainHero = h;
					if(h->getHeroTypeID() == gameState->roguelikeExtraHeroType)
						extraHero = h;
				}
				if(mainHero && extraHero)
				{
					// Give the extra hero a spellbook if they don't have one yet.
					if(!extraHero->hasSpellbook())
					{
						auto artifact = gameState->createArtifact(ArtifactID::SPELLBOOK);
						extraHero->putArtifact(ArtifactPosition::SPELLBOOK, artifact);
					}
					// Collect spells granted through campaign bonuses (persistent + current stage).
					std::set<SpellID> campaignSpells;
					for(const auto & b : campaignState->getPersistentBonuses())
						if(b.getType() == CampaignBonusType::SPELL)
						{
							const auto & sv = b.getValue<CampaignBonusSpell>();
							campaignSpells.insert(sv.spell);
							if(sv.spell2 != SpellID::NONE)
								campaignSpells.insert(sv.spell2);
						}
					if(campaignState->currentScenario().has_value())
						for(const auto & b : campaignState->getBonuses(*campaignState->currentScenario()))
							if(b.getType() == CampaignBonusType::SPELL)
							{
								const auto & sv = b.getValue<CampaignBonusSpell>();
								campaignSpells.insert(sv.spell);
								if(sv.spell2 != SpellID::NONE)
									campaignSpells.insert(sv.spell2);
							}

					for(const SpellID & sid : campaignSpells)
					{
						if(!extraHero->getSpellsInSpellbook().count(sid))
						{
							extraHero->addSpellToSpellbook(sid);
							logGlobal->info("ROGUELIKE EXTRA_HERO_SPELL: extra hero %s learned spell %s",
								extraHero->getNameTranslated(), sid.toEntity(LIBRARY)->getNameTranslated());
						}
					}
				}
			}
		}
	}

	// Roguelike: if EXTRA_HERO_MOVEMENT bonus is active, copy all movement-point
	// bonuses from the main hero to the extra hero.
	if(campaignState->isRoguelikeCampaign() && gameState->roguelikeExtraHeroType.hasValue())
	{
		bool hasExtraHeroMovement = false;
		for(const auto & pb : campaignState->getPersistentBonuses())
			if(pb.getType() == CampaignBonusType::EXTRA_HERO_MOVEMENT)
			{ hasExtraHeroMovement = true; break; }
		if(!hasExtraHeroMovement && campaignState->currentScenario().has_value())
			for(const auto & sb : campaignState->getBonuses(*campaignState->currentScenario()))
				if(sb.getType() == CampaignBonusType::EXTRA_HERO_MOVEMENT)
				{ hasExtraHeroMovement = true; break; }

		if(hasExtraHeroMovement)
		{
			PlayerColor humanPlayer = PlayerColor::NEUTRAL;
			for(auto & elem : gameState->players)
				if(elem.second.human) { humanPlayer = elem.first; break; }
			if(humanPlayer != PlayerColor::NEUTRAL)
			{
				const HeroTypeID mainHeroType = campaignState->getLockedHero();
				CGHeroInstance * mainHero = nullptr;
				CGHeroInstance * extraHero = nullptr;
				for(auto * h : gameState->players.at(humanPlayer).getHeroes())
				{
					if(mainHeroType.hasValue() && h->getHeroTypeID() == mainHeroType)
						mainHero = h;
					if(h->getHeroTypeID() == gameState->roguelikeExtraHeroType)
						extraHero = h;
				}
				if(mainHero && extraHero)
				{
					const auto movementSelector = Selector::type()(BonusType::MOVEMENT)
						.And(Selector::subtype()(BonusSubtypeID(BonusCustomSubtype::heroMovementLand)))
						.And(Selector::sourceType()(BonusSource::CAMPAIGN_BONUS));
					const int mainMoveBonus = mainHero->valOfBonuses(movementSelector);
					if(mainMoveBonus > 0)
					{
						auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
						auto bb = std::make_shared<Bonus>(
							BonusDuration::PERMANENT, BonusType::MOVEMENT,
							BonusSource::CAMPAIGN_BONUS, mainMoveBonus,
							BonusSourceID(currentScenario), BonusSubtypeID(BonusCustomSubtype::heroMovementLand));
						extraHero->addNewBonus(bb);
						logGlobal->info("ROGUELIKE EXTRA_HERO_MOVEMENT: extra hero %s gained +%d land movement from main hero",
							extraHero->getNameTranslated(), mainMoveBonus);
					}
				}
			}
		}
	}

	// Roguelike: scale AI **starting** hero experience and army with stage.
	// Primary skill growth comes entirely from leveling up (no flat bonuses).
	// Differentiation by hero index within each AI player:
	//   1st hero  : full experience
	//   2nd-4th   : half experience
	//   5th+      : no experience bonus
	// All heroes get army scaling regardless of index.
	// Exp uses a quadratic curve: stage * 1500 + stage^2 * 300
	//   Stage  1 →   1,800 exp (~lv 2)
	//   Stage  5 →  15,000 exp (~lv 7)
	//   Stage 10 →  45,000 exp (~lv 10)
	//   Stage 14 →  79,800 exp (~lv 12-13)
	//   Stage 20 → 150,000 exp (~lv 16-17)
	if(campaignState->isRoguelikeCampaign())
	{
		const int stageIndex = static_cast<int>(campaignState->conqueredScenarios().size());
		if(stageIndex > 0)
		{
			const int64_t aiExpBonus = static_cast<int64_t>(stageIndex) * 1500
			                         + static_cast<int64_t>(stageIndex) * stageIndex * 300;

			const int lateStages  = std::max(0, stageIndex - 9);
			const int earlyStages = stageIndex - lateStages;
			const double armyMult = 1.0 + earlyStages * 0.15 + lateStages * 0.25;

			for(auto & [color, playerState] : gameState->players)
			{
				if(playerState.isHuman()) continue;
				if(!color.isValidPlayer()) continue;

				int heroCount = 0;
				for(auto * hero : playerState.getHeroes())
				{
				auto * mutableHero = const_cast<CGHeroInstance *>(hero);

				// Experience: 1st hero = full, 2nd-4th = half, 5th+ = none
				if(heroCount < 4)
				{
					const int64_t heroExp = (heroCount == 0) ? aiExpBonus : aiExpBonus / 2;
					mutableHero->exp += heroExp;
					logGlobal->info("ROGUELIKE AI exp scaling: hero=%s stage=%d heroIdx=%d +exp=%lld totalExp=%lld",
						hero->getNameTranslated(), stageIndex, heroCount,
						static_cast<long long>(heroExp), static_cast<long long>(mutableHero->exp));
					mutableHero->levelUpAutomatically(gameRandomizer);
				}

				++heroCount;

				// Army — scale every occupied slot (all heroes regardless of index)
				for(int slot = 0; slot < GameConstants::ARMY_SIZE; ++slot)
				{
					const SlotID sid(slot);
					const int cur = hero->getStackCount(sid);
					if(cur <= 0) continue;
					const int scaled = std::max(1, static_cast<int>(std::round(cur * armyMult)));
					if(scaled != cur)
					{
						mutableHero->setStackCount(sid, scaled);
						logGlobal->info("ROGUELIKE AI army scaling: hero=%s slot=%d %d->%d (x%.2f)",
							hero->getNameTranslated(), slot, cur, scaled, armyMult);
					}
				}
				}
			}
		}
	}

	// Roguelike stage 10+: give AI players extra creature growth and resource income
	// to keep pace with the player's accumulated persistent bonuses.
	// +5% creature growth and +50% weekly resource income per stage beyond 9.
	if(campaignState->isRoguelikeCampaign())
	{
		const int stageIndex = static_cast<int>(campaignState->conqueredScenarios().size());
		const int lateStages = std::max(0, stageIndex - 9);
		if(lateStages > 0)
		{
			const int extraGrowthPct = lateStages * 5;
			const int extraIncomePct = lateStages * 50; // applied as weeklyBonusesAI-style gold %

			for(auto & [color, playerState] : gameState->players)
			{
				if(playerState.isHuman()) continue;
				if(!color.isValidPlayer()) continue;

				auto bonus = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::CREATURE_GROWTH_PERCENT,
					BonusSource::CAMPAIGN_BONUS, extraGrowthPct, BonusSourceID());
				playerState.addNewBonus(bonus);

				auto incomeBonus = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::GENERATE_RESOURCE,
					BonusSource::CAMPAIGN_BONUS, extraIncomePct, BonusSourceID(),
					BonusSubtypeID(GameResID(GameResIDBase::GOLD)));
				playerState.addNewBonus(incomeBonus);

				logGlobal->info("ROGUELIKE AI late-game scaling: player=%d stage=%d +%d%% creature growth, +%d gold/day",
					color.getNum(), stageIndex, extraGrowthPct, extraIncomePct);
			}
		}
	}

	// Roguelike: give AI starting heroes artifacts that scale with stage depth.
	// Stage 5+: start with low-value Treasure artifacts.
	// Every 5 stages: +1 artifact, and existing slots upgrade in rarity class.
	//   Stage  5-9 : 1 art  (Treasure)
	//   Stage 10-14: 2 arts (Minor + Treasure)
	//   Stage 15-19: 3 arts (Major + Minor + Treasure)
	if(campaignState->isRoguelikeCampaign())
	{
		const int stageIndex = static_cast<int>(campaignState->conqueredScenarios().size());
		const int numArtifacts = stageIndex >= 5 ? 1 + (stageIndex - 5) / 5 : 0;
		if(numArtifacts > 0)
		{
			std::vector<ArtifactID> treasures, minors, majors, relics;
			for(const auto & aid : gameState->map->allowedArtifact)
			{
				const auto * art = aid.toArtifact();
				if(!art) continue;
				switch(art->aClass)
				{
					case EArtifactClass::ART_TREASURE: treasures.push_back(aid); break;
					case EArtifactClass::ART_MINOR:    minors.push_back(aid);    break;
					case EArtifactClass::ART_MAJOR:    majors.push_back(aid);    break;
					case EArtifactClass::ART_RELIC:    relics.push_back(aid);    break;
					default: break;
				}
			}

			// Each artifact slot has a "tier" based on how deep the stage is.
			// tier = stageIndex - 5 - artIdx*5
			//   tier < 5  → Treasure
			//   tier 5-9  → Minor
			//   tier 10-14→ Major
			//   tier >= 15→ Relic
			auto pickClass = [&](int artIdx) -> std::vector<ArtifactID> *
			{
				const int tier = stageIndex - 5 - artIdx * 5;
				if(tier >= 15 && !relics.empty())   return &relics;
				if(tier >= 10 && !majors.empty())   return &majors;
				if(tier >= 5  && !minors.empty())   return &minors;
				if(!treasures.empty()) return &treasures;
				if(!minors.empty())    return &minors;
				if(!majors.empty())    return &majors;
				return relics.empty() ? nullptr : &relics;
			};

			for(auto & [color, playerState] : gameState->players)
			{
				if(playerState.isHuman()) continue;
				if(!color.isValidPlayer()) continue;

				for(auto * hero : playerState.getHeroes())
				{
					for(int a = 0; a < numArtifacts; ++a)
					{
						auto * pool = pickClass(a);
						if(!pool || pool->empty()) continue;

						const int idx = gameRandomizer.getDefault().nextInt(0, static_cast<int>(pool->size()) - 1);
						const ArtifactID chosen = (*pool)[idx];
						if(gameState->giveHeroArtifact(hero, chosen))
						{
							logGlobal->info("ROGUELIKE AI artifact: hero=%s stage=%d slot=%d artifact=%s",
								hero->getNameTranslated(), stageIndex, a, chosen.toArtifact()->getNameTranslated());
						}
					}
				}
			}
		}
	}

	// Roguelike: AI heroes learn random spells that scale with stage depth.
	// Stage 5+: one random level-3 spell; Stage 10+: also a level-4 spell; Stage 15+: also level-5.
	if(campaignState->isRoguelikeCampaign())
	{
		const int stageIndex = static_cast<int>(campaignState->conqueredScenarios().size());

		// Determine which spell levels to grant.
		std::vector<int> spellLevels;
		if(stageIndex >= 5)  spellLevels.push_back(3);
		if(stageIndex >= 10) spellLevels.push_back(4);
		if(stageIndex >= 15) spellLevels.push_back(5);

		if(!spellLevels.empty())
		{
			// Build pools of allowed spells by level.
			std::map<int, std::vector<SpellID>> spellsByLevel;
			for(const auto & sid : gameState->map->allowedSpells)
			{
				const auto * sp = sid.toEntity(LIBRARY->spells());
				if(sp && sp->getLevel() >= 3 && sp->getLevel() <= 5)
					spellsByLevel[sp->getLevel()].push_back(sid);
			}

			for(auto & [color, playerState] : gameState->players)
			{
				if(playerState.isHuman()) continue;
				if(!color.isValidPlayer()) continue;

				for(auto * hero : playerState.getHeroes())
				{
					// Give spellbook if the hero doesn't have one.
					if(!hero->hasSpellbook())
						gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);

					for(const int lvl : spellLevels)
					{
						const auto & pool = spellsByLevel[lvl];
						if(pool.empty()) continue;
						const int idx = gameRandomizer.getDefault().nextInt(0, static_cast<int>(pool.size()) - 1);
					hero->addSpellToSpellbook(pool[idx]);
					logGlobal->info("ROGUELIKE AI spell: hero=%s stage=%d spell=%s (level %d)",
						hero->getNameTranslated(), stageIndex,
						pool[idx].toEntity(LIBRARY->spells())->getNameTranslated(), lvl);
					}
				}
			}
		}
	}

	// Roguelike: diagnostic dump of all AI hero stats after initialization.
	if(campaignState->isRoguelikeCampaign())
	{
		const int stageIndex = static_cast<int>(campaignState->conqueredScenarios().size());
		for(auto & [color, playerState] : gameState->players)
		{
			if(playerState.isHuman()) continue;
			if(!color.isValidPlayer()) continue;

			for(const auto * hero : playerState.getHeroes())
			{
				logGlobal->error("ROGUELIKE HERO DUMP: [%s] player=%d stage=%d Lv%d exp=%d  ATK=%d DEF=%d POW=%d KNO=%d",
					hero->getNameTranslated(), color.getNum(), stageIndex,
					static_cast<int>(hero->level), static_cast<int>(hero->exp),
					hero->getPrimSkillLevel(PrimarySkill::ATTACK),
					hero->getPrimSkillLevel(PrimarySkill::DEFENSE),
					hero->getPrimSkillLevel(PrimarySkill::SPELL_POWER),
					hero->getPrimSkillLevel(PrimarySkill::KNOWLEDGE));

				std::string artList;
				for(const auto & [pos, slotInfo] : hero->artifactsWorn)
				{
					if(slotInfo.locked) continue;
					const auto * inst = slotInfo.getArt();
					if(!inst) continue;
					const auto * artType = inst->getType();
					if(!artType) continue;
					if(!artList.empty()) artList += ", ";
					artList += artType->getNameTranslated();
				}
				if(artList.empty()) artList = "(none)";
				logGlobal->error("ROGUELIKE HERO ARTIFACTS: [%s] %s", hero->getNameTranslated(), artList);
			}
		}
	}

	if (campaignState->getYogWizardID().hasValue() && boost::starts_with(campaignState->getFilename(), "DATA/YOG") && campaignState->currentScenario()->getNum() == 2)
	{
		auto * yog = gameState->getUsedHero(campaignState->getYogWizardID());
		assert(yog);
		assert(yog->isCampaignYog());
		gameState->giveHeroArtifact(yog, ArtifactID::ANGELIC_ALLIANCE);
	}

	// Subtract refresh reroll exp cost from the strongest hero
	if(campaignState->isRoguelikeCampaign() && campaignState->getRefreshCostExp() > 0)
	{
		const int64_t costExp = campaignState->getRefreshCostExp();
		const HeroTypeID extraHeroType = gameState->roguelikeExtraHeroType;
		CGHeroInstance * strongestHero = nullptr;
		for(auto & h : heroes)
		{
			if(extraHeroType != HeroTypeID::NONE && h->getHeroTypeID() == extraHeroType)
				continue;
			if(!strongestHero || CGHeroInstance::compareCampaignValue(h, strongestHero))
				strongestHero = h;
		}
		if(strongestHero)
		{
			strongestHero->exp = std::max(static_cast<TExpType>(0),
				strongestHero->exp - static_cast<TExpType>(costExp));
			logGlobal->info("Refresh cost: -%lld exp for hero %s, new exp=%lld",
				static_cast<long long>(costExp), strongestHero->getNameTranslated(),
				static_cast<long long>(strongestHero->exp));
		}
	}

	transferMissingArtifacts(campaignState->scenario(*campaignState->currentScenario()).travelOptions);

}

void CGameStateCampaign::initStartingResources()
{
	auto getHumanPlayerInfo = [&]() -> std::vector<const PlayerSettings *>
	{
		std::vector<const PlayerSettings *> ret;
		for(const auto & playerInfo : gameState->scenarioOps->playerInfos)
		{
			if(playerInfo.second.isControlledByHuman())
				ret.push_back(&playerInfo.second);
		}

		return ret;
	};

	auto campaignState = gameState->scenarioOps->campState;
	if(campaignState->isRoguelikeCampaign())
	{
		// In roguelike mode, starting resources come exclusively from persistent bonuses
		// plus a fixed baseline of 3000 gold every stage.
		// Zero out the map difficulty preset first, then apply the baseline.
		for(const auto * ps : getHumanPlayerInfo())
		{
			gameState->players.at(ps->color).resources = {};
			gameState->players.at(ps->color).resources[EGameResID::GOLD] = 3000;
		}
	}

	for(const auto & chosenBonus : currentBonuses())
	{
		if(chosenBonus.getType() != CampaignBonusType::RESOURCE)
			continue;

		const auto & bonusValue = chosenBonus.getValue<CampaignBonusStartingResources>();

		std::vector<const PlayerSettings *> people = getHumanPlayerInfo(); //players we will give resource bonus
		for(const PlayerSettings *ps : people)
		{
			std::vector<GameResID> res; //resources we will give
			switch (bonusValue.resource.toEnum())
			{
				case EGameResID::COMMON: //wood+ore
					res.push_back(GameResID(EGameResID::WOOD));
					res.push_back(GameResID(EGameResID::ORE));
					break;
				case EGameResID::RARE:  //rare
					res.push_back(GameResID(EGameResID::MERCURY));
					res.push_back(GameResID(EGameResID::SULFUR));
					res.push_back(GameResID(EGameResID::CRYSTAL));
					res.push_back(GameResID(EGameResID::GEMS));
					break;
				default:
					res.push_back(bonusValue.resource);
					break;
			}

			for (auto & re : res)
				gameState->players.at(ps->color).resources[re] += bonusValue.amount;
		}
	}

	// DOUBLE_STARTING_RESOURCE: apply from current-stage only.
	if(campaignState->isRoguelikeCampaign() && campaignState->currentScenario().has_value())
	{
		const auto currentStageBonuses = campaignState->getBonuses(*campaignState->currentScenario());
		for(const auto & chosenBonus : currentStageBonuses)
		{
			if(chosenBonus.getType() == CampaignBonusType::DOUBLE_STARTING_RESOURCE)
			{
				const auto & val = chosenBonus.getValue<CampaignBonusDoubleStartingResource>();
				if(val.resource == GameResID(EGameResID::NONE)) continue;
				int32_t totalRes = 0;
				for(const auto & pb : campaignState->getPersistentBonuses())
				{
					if(pb.getType() != CampaignBonusType::RESOURCE) continue;
					const auto & rv = pb.getValue<CampaignBonusStartingResources>();
					switch(rv.resource.toEnum())
					{
						case EGameResID::COMMON:
							if(val.resource == GameResID(EGameResID::WOOD) || val.resource == GameResID(EGameResID::ORE))
								totalRes += rv.amount;
							break;
						case EGameResID::RARE:
							if(val.resource == GameResID(EGameResID::MERCURY) || val.resource == GameResID(EGameResID::SULFUR)
							   || val.resource == GameResID(EGameResID::CRYSTAL) || val.resource == GameResID(EGameResID::GEMS))
								totalRes += rv.amount;
							break;
						default:
							if(rv.resource == val.resource)
								totalRes += rv.amount;
							break;
					}
				}
				if(totalRes > 0)
				{
					for(const auto * ps : getHumanPlayerInfo())
					{
						gameState->players.at(ps->color).resources[val.resource] += totalRes;
						logGlobal->info("DOUBLE_STARTING_RESOURCE: +%d res %d for player %s",
							totalRes, val.resource.getNum(), ps->color.toString());
					}
				}
			}
		}
	}

	// Subtract refresh reroll costs from starting resources
	if(campaignState->isRoguelikeCampaign())
	{
		const int32_t costGold = campaignState->getRefreshCostGold();
		const int32_t costOre  = campaignState->getRefreshCostOre();
		const int32_t costWood = campaignState->getRefreshCostWood();

		if(costGold > 0 || costOre > 0 || costWood > 0)
		{
			for(const auto * ps : getHumanPlayerInfo())
			{
				auto & res = gameState->players.at(ps->color).resources;
				if(costGold > 0)
				{
					res[EGameResID::GOLD] = std::max(0, res[EGameResID::GOLD] - costGold);
					logGlobal->info("Refresh cost: -%d gold for player %s", costGold, ps->color.toString());
				}
				if(costOre > 0)
				{
					res[EGameResID::ORE] = std::max(0, res[EGameResID::ORE] - costOre);
					logGlobal->info("Refresh cost: -%d ore for player %s", costOre, ps->color.toString());
				}
				if(costWood > 0)
				{
					res[EGameResID::WOOD] = std::max(0, res[EGameResID::WOOD] - costWood);
					logGlobal->info("Refresh cost: -%d wood for player %s", costWood, ps->color.toString());
				}
			}
		}
	}
}

void CGameStateCampaign::recordRoguelikeFixedHeroArmy()
{
	const auto & campaignState = gameState->scenarioOps->campState;
	if(!campaignState->isRoguelikeCampaign())
		return;

	PlayerColor humanPlayer = PlayerColor::NEUTRAL;
	for(auto & elem : gameState->players)
		if(elem.second.human) { humanPlayer = elem.first; break; }
	if(!humanPlayer.isValidPlayer())
		return;

	// Build a deterministic army from the hero type definition using
	// the average of min/max (same formula the display panel uses) so that
	// the troops shown in the bonus-selection screen always match the
	// troops the hero actually starts with.  All stacks are included
	// (no random stack-presence roll).
	for(const auto & hero : gameState->players.at(humanPlayer).getHeroes())
	{
		const HeroTypeID heroId = hero->getHeroTypeID();
		if(campaignState->hasFixedHeroArmy(heroId))
			continue; // already recorded — don't overwrite

		const CHero * heroType = hero->getHeroType();
		if(!heroType)
			continue;

		std::vector<std::pair<CreatureID, int32_t>> record;
		for(const auto & stack : heroType->initialArmy)
		{
			if(stack.creature == CreatureID::NONE)
				continue;
			const CCreature * cr = stack.creature.toCreature();
			if(!cr || cr->warMachine != ArtifactID::NONE)
				continue;
			int count = static_cast<int>((stack.minAmount + stack.maxAmount + 1) / 2);
			record.emplace_back(stack.creature, count);
		}

		// Replace the randomized army with the deterministic one
		hero->clearSlots();
		for(int s = 0; s < static_cast<int>(record.size()); ++s)
			hero->addToSlot(SlotID(s), record[s].first, record[s].second);

		const int recordedCount = static_cast<int>(record.size());
		campaignState->setFixedHeroArmy(heroId, std::move(record));
		logGlobal->info("recordRoguelikeFixedHeroArmy: hero=%d recorded %d deterministic stacks",
			heroId.getNum(), recordedCount);
	}
}

void CGameStateCampaign::initTowns()
{
	const auto allBonuses = currentBonuses();
	logGlobal->info("ROGUELIKE initTowns: total bonuses=%d", static_cast<int>(allBonuses.size()));
	for(const auto & b : allBonuses)
		logGlobal->info("  bonus type=%d", static_cast<int>(b.getType()));

	// -----------------------------------------------------------------------
	// Record the human player's starting town for this scenario.
	// Must run FIRST so that all subsequent code (TOWN_CREATURES, income cap,
	// canBuildStructure visual) can look up the correct ObjectInstanceID.
	// In roguelike campaigns there is exactly one human town at scenario start.
	// -----------------------------------------------------------------------
	if(gameState->scenarioOps->campState && gameState->scenarioOps->campState->isRoguelikeCampaign())
	{
		gameState->scenarioOps->campState->setRoguelikeStartingTownObjectID(-1); // reset for this stage
		for(const auto & townID : gameState->map->getAllTowns())
		{
			auto town = gameState->getTown(townID);
			PlayerState * owner = gameState->getPlayerState(town->getOwner());
			if(!owner || !owner->human)
				continue;
			gameState->scenarioOps->campState->setRoguelikeStartingTownObjectID(townID.getNum());
			logGlobal->info("ROGUELIKE initTowns: starting town id=%d recorded for City Hall/Capitol income cap",
				townID.getNum());
			break; // only one human starting town per roguelike stage
		}
	}

	for(const auto & chosenBonus : allBonuses)
	{
		if(chosenBonus.getType() != CampaignBonusType::BUILDING)
			continue;

		const auto & bonusValue = chosenBonus.getValue<CampaignBonusBuilding>();
		logGlobal->info("ROGUELIKE initTowns: found BUILDING bonus, decoded=%d h3m_hasValue=%d",
			bonusValue.buildingDecoded.getNum(), bonusValue.buildingH3M.hasValue() ? 1 : 0);

		bool appliedToAnyTown = false;
		for (const auto & townID : gameState->map->getAllTowns())
		{
			auto town = gameState->getTown(townID);

			PlayerState * owner = gameState->getPlayerState(town->getOwner());
			if (!owner)
			{
				logGlobal->info("  town %d: no owner, skip", townID.getNum());
				continue;
			}

			if (!owner->human)
			{
				logGlobal->info("  town %d: owner not human (player=%d), skip", townID.getNum(), owner->color.getNum());
				continue;
			}

			PlayerInfo & pi = gameState->map->players[owner->color.getNum()];

			// For roguelike campaigns (RMG maps) there is exactly one human town per scenario,
			// so we skip the position check that would mismatch due to the RMG's placement offset.
			// For regular campaigns we still match by position to target the designated main town.
			const bool isRoguelike = gameState->scenarioOps->campState &&
			                          gameState->scenarioOps->campState->isRoguelikeCampaign();
			logGlobal->info("  town %d: human owner=%d, posOfMainTown=(%d,%d,%d), anchorPos=(%d,%d,%d), roguelike=%d",
				townID.getNum(), owner->color.getNum(),
				pi.posOfMainTown.x, pi.posOfMainTown.y, pi.posOfMainTown.z,
				town->anchorPos().x, town->anchorPos().y, town->anchorPos().z,
				isRoguelike ? 1 : 0);

			if (!isRoguelike && pi.posOfMainTown.isValid() && town->anchorPos() != pi.posOfMainTown)
			{
				logGlobal->info("  -> position mismatch, skip");
				continue;
			}

			BuildingID newBuilding = bonusValue.buildingDecoded;

			if (bonusValue.buildingH3M.hasValue())
			{
				auto mapping = LIBRARY->mapFormat->getMapping(gameState->scenarioOps->campState->getFormat());
				newBuilding = mapping.remapBuilding(town->getFactionID(), bonusValue.buildingH3M);
			}

			logGlobal->info("  -> applying building id=%d to town %d (faction=%d)",
				newBuilding.getNum(), townID.getNum(), town->getFactionID().getNum());

			// Build the granted building plus any missing prerequisites recursively.
			// This covers both the upgrade chain (e.g. Mages Guild 3 → 2 → 1) and
			// general requirements (e.g. Fort requires Village Hall).
			// Exception: Free Architect rule — dwellings skip prerequisite buildings.
			const bool freeArchitect = gameState->scenarioOps->campState
				&& gameState->scenarioOps->campState->hasBuiltInRule(RoguelikeBuiltInRuleType::NO_DWELLING_PREREQUISITES)
				&& newBuilding.isDwelling();

			std::function<void(BuildingID, bool)> buildWithPrereqs = [&](BuildingID bid, bool isRoot)
			{
				if(bid == BuildingID::NONE)
					return;
				if(!town->getTown()->buildings.count(bid) || !town->getTown()->buildings.at(bid))
					return;
				if(town->hasBuilt(bid))
					return;
				if(freeArchitect && !isRoot)
				{
					logGlobal->info("    buildWithPrereqs: bid=%d skipped (Free Architect)", bid.getNum());
					return;
				}
				const auto & bld = town->getTown()->buildings.at(bid);
				if(bld->upgrade != BuildingID::NONE)
					buildWithPrereqs(bld->upgrade, false);
				bld->requirements.test([&](BuildingID req) -> bool {
					buildWithPrereqs(req, false);
					return true;
				});
				logGlobal->info("    buildWithPrereqs: BUILDING bid=%d", bid.getNum());
				town->addBuilding(bid);
			};
			buildWithPrereqs(newBuilding, true);
			appliedToAnyTown = true;
			break;
		}

		if(!appliedToAnyTown)
			logGlobal->warn("ROGUELIKE initTowns: BUILDING bonus (id=%d) was NOT applied to any town!",
				bonusValue.buildingDecoded.getNum());
	}

	// -----------------------------------------------------------------------
	// Apply CREATURE_GROWTH persistent bonuses to every human PlayerState.
	// Adding the bonus to PlayerState (not individual town instances) means it
	// propagates automatically via VCMI's bonus tree to ALL towns the player
	// ever owns — including towns captured mid-game, not just starting towns.
	// -----------------------------------------------------------------------
	{
		const auto currentScenario = *gameState->scenarioOps->campState->currentScenario();
		for(const auto & chosenBonus : allBonuses)
		{
			if(chosenBonus.getType() != CampaignBonusType::CREATURE_GROWTH)
				continue;

			const auto & bonusValue = chosenBonus.getValue<CampaignBonusCreatureGrowth>();
			for(auto & playerPair : gameState->players)
			{
				PlayerState & ps = playerPair.second;
				if(!ps.human)
					continue;

				auto bb = std::make_shared<Bonus>(
					BonusDuration::PERMANENT,
					BonusType::CREATURE_GROWTH,
					BonusSource::CAMPAIGN_BONUS,
					bonusValue.amount,
					BonusSourceID(currentScenario),
					BonusSubtypeID(BonusCustomSubtype::creatureLevel(bonusValue.tier)));
				ps.addNewBonus(bb);
				logGlobal->info("ROGUELIKE initTowns: CREATURE_GROWTH tier=%d +%d/wk added to player %s",
					bonusValue.tier, bonusValue.amount, playerPair.first.toString());
			}
		}
	}

	// DOUBLE_CREATURE_GROWTH / DOUBLE_CREATURE_BUFF: apply from current-stage only.
	{
		auto campaignState = gameState->scenarioOps->campState;
		if(campaignState->isRoguelikeCampaign() && campaignState->currentScenario().has_value())
		{
			const auto currentStageBonuses = campaignState->getBonuses(*campaignState->currentScenario());
			const auto currentScenario = *campaignState->currentScenario();

			for(const auto & chosenBonus : currentStageBonuses)
			{
				if(chosenBonus.getType() != CampaignBonusType::DOUBLE_CREATURE_GROWTH)
					continue;
				const auto & bonusValue = chosenBonus.getValue<CampaignBonusDoubleCreatureGrowth>();
				if(bonusValue.tier == 0) continue;
				int totalGrowth = 0;
				for(const auto & pb : campaignState->getPersistentBonuses())
					if(pb.getType() == CampaignBonusType::CREATURE_GROWTH
					   && pb.getValue<CampaignBonusCreatureGrowth>().tier == bonusValue.tier)
						totalGrowth += pb.getValue<CampaignBonusCreatureGrowth>().amount;
				if(totalGrowth > 0)
				{
					for(auto & playerPair : gameState->players)
					{
						PlayerState & ps = playerPair.second;
						if(!ps.human) continue;
						auto bb = std::make_shared<Bonus>(
							BonusDuration::PERMANENT, BonusType::CREATURE_GROWTH,
							BonusSource::CAMPAIGN_BONUS, totalGrowth,
							BonusSourceID(currentScenario),
							BonusSubtypeID(BonusCustomSubtype::creatureLevel(bonusValue.tier)));
						ps.addNewBonus(bb);
						logGlobal->info("DOUBLE_CREATURE_GROWTH: tier=%d doubled by +%d/wk for player %s",
							bonusValue.tier, totalGrowth, playerPair.first.toString());
					}
				}
			}

			for(const auto & chosenBonus : currentStageBonuses)
			{
				if(chosenBonus.getType() != CampaignBonusType::DOUBLE_CREATURE_BUFF)
					continue;
				const auto & bonusValue = chosenBonus.getValue<CampaignBonusDoubleCreatureBuff>();
				if(bonusValue.tier == 0) continue;

				auto limiter = std::make_shared<CreatureLevelLimiter>(bonusValue.tier, bonusValue.tier + 1);

				for(const auto & pb : campaignState->getPersistentBonuses())
				{
					if(pb.getType() == CampaignBonusType::CREATURE_DEF_BUFF)
					{
						const auto & v = pb.getValue<CampaignBonusCreatureDefBuff>();
						if(v.tier != bonusValue.tier) continue;
						for(auto & playerPair : gameState->players)
						{
							PlayerState & ps = playerPair.second;
							if(!ps.human) continue;
							if(v.defense > 0)
							{
								auto bb = std::make_shared<Bonus>(
									BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
									BonusSource::CAMPAIGN_BONUS, v.defense,
									BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::DEFENSE),
									BonusValueType::BASE_NUMBER);
								bb->addLimiter(limiter);
								ps.addNewBonus(bb);
							}
							if(v.hp > 0)
							{
								auto bb = std::make_shared<Bonus>(
									BonusDuration::PERMANENT, BonusType::STACK_HEALTH,
									BonusSource::CAMPAIGN_BONUS, v.hp,
									BonusSourceID(currentScenario));
								bb->valType = BonusValueType::BASE_NUMBER;
								bb->addLimiter(limiter);
								ps.addNewBonus(bb);
							}
						}
					}
					if(pb.getType() == CampaignBonusType::CREATURE_ATK_BUFF)
					{
						const auto & v = pb.getValue<CampaignBonusCreatureAtkBuff>();
						if(v.tier != bonusValue.tier) continue;
						for(auto & playerPair : gameState->players)
						{
							PlayerState & ps = playerPair.second;
							if(!ps.human) continue;
							if(v.attack > 0)
							{
								auto bb = std::make_shared<Bonus>(
									BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
									BonusSource::CAMPAIGN_BONUS, v.attack,
									BonusSourceID(currentScenario), BonusSubtypeID(PrimarySkill::ATTACK),
									BonusValueType::BASE_NUMBER);
								bb->addLimiter(limiter);
								ps.addNewBonus(bb);
							}
							if(v.damage > 0)
							{
								auto bb = std::make_shared<Bonus>(
									BonusDuration::PERMANENT, BonusType::CREATURE_DAMAGE,
									BonusSource::CAMPAIGN_BONUS, v.damage,
									BonusSourceID(currentScenario), BonusSubtypeID(BonusCustomSubtype::creatureDamageBoth),
									BonusValueType::BASE_NUMBER);
								bb->addLimiter(limiter);
								ps.addNewBonus(bb);
							}
						}
					}
				}
				logGlobal->info("DOUBLE_CREATURE_BUFF: tier=%d stat buffs doubled (current-stage)", bonusValue.tier);
			}
		}
	}

	// -----------------------------------------------------------------------
	// Pre-build tier-1 and tier-2 dwellings in every human-owned town for
	// roguelike campaigns.  These are treated as part of the baseline starting
	// town (like the Fort) and are therefore never offered as a building bonus.
	// We use buildWithPrereqs-style recursion so faction-specific prerequisite
	// chains (e.g. a faction whose tier-2 dwelling requires a special building)
	// are satisfied automatically.
	// -----------------------------------------------------------------------
	{
		const bool isRoguelikeHuman = gameState->scenarioOps->campState &&
		                              gameState->scenarioOps->campState->isRoguelikeCampaign();
		if(isRoguelikeHuman)
		{
			static const std::array<BuildingID, 2> PLAYER_PREBUILT = {{
				BuildingID::DWELL_LVL_1, BuildingID::DWELL_LVL_2
			}};

			for(const auto & townID : gameState->map->getAllTowns())
			{
				auto town = gameState->getTown(townID);
				PlayerState * owner = gameState->getPlayerState(town->getOwner());
				if(!owner || !owner->human)
					continue; // only human towns

				std::function<void(BuildingID)> buildWithPrereqs = [&](BuildingID bid)
				{
					if(bid == BuildingID::NONE)
						return;
					if(!town->getTown()->buildings.count(bid) || !town->getTown()->buildings.at(bid))
						return;
					if(town->hasBuilt(bid))
						return;
					const auto & bld = town->getTown()->buildings.at(bid);
					if(bld->upgrade != BuildingID::NONE)
						buildWithPrereqs(bld->upgrade);
					bld->requirements.test([&](BuildingID req) -> bool {
						buildWithPrereqs(req);
						return true;
					});
					logGlobal->info("ROGUELIKE initTowns: pre-building bid=%d for human town %d",
						bid.getNum(), townID.getNum());
					town->addBuilding(bid);
				};

				for(const BuildingID bid : PLAYER_PREBUILT)
					buildWithPrereqs(bid);
			}
		}
	}

	// -----------------------------------------------------------------------
	// Pre-build buildings in every AI-owned town based on difficulty + stage.
	// Difficulty determines the baseline; stage adds further buildings on top.
	//
	// Difficulty baseline (cumulative):
	//   Pawn  (0): Fort
	//   Knight(1): + Citadel, Mages Guild 1
	//   Rook  (2): + Town Hall, Tier-1/2 dwellings
	//   Queen (3): + Castle, Mages Guild 2, City Hall, Tier-3/4 dwellings
	//   King  (4): + Mages Guild 3, Capitol, Tier-5/6 dwellings
	//
	// Stage bonus (cumulative, added on top regardless of difficulty):
	//   Stage  5+: Tier-1/2 dwellings, Mages Guild 1
	//   Stage 10+: Tier-3 dwelling, Town Hall, Mages Guild 2
	//   Stage 15+: Tier-4/5 dwellings, Citadel, City Hall, Mages Guild 3
	//   Stage 20+: Tier-6 dwelling, Castle
	//   Stage 25+: Tier-7 dwelling, Capitol
	// -----------------------------------------------------------------------
	const bool isRoguelike = gameState->scenarioOps->campState &&
	                         gameState->scenarioOps->campState->isRoguelikeCampaign();
	if(isRoguelike)
	{
		const int diff = gameState->scenarioOps->difficulty; // 0=pawn … 4=king
		const auto currentMap = gameState->scenarioOps->campState->currentScenario();
		const int stage = currentMap ? currentMap->getNum() : 0; // 0-indexed

		// Cumulative building lists per difficulty level.
		static const std::array<std::vector<BuildingID>, 5> AI_PREBUILT = {{
			// Pawn (0)
			{ BuildingID::FORT },
			// Knight (1)
			{ BuildingID::FORT, BuildingID::CITADEL,
			  BuildingID::MAGES_GUILD_1 },
			// Rook (2) — removed tier-1/2 dwellings; those come via stage bonus
			{ BuildingID::FORT, BuildingID::CITADEL,
			  BuildingID::MAGES_GUILD_1, BuildingID::TOWN_HALL },
			// Queen (3) — removed tier-3/4 dwellings
			{ BuildingID::FORT, BuildingID::CITADEL, BuildingID::CASTLE,
			  BuildingID::MAGES_GUILD_1, BuildingID::MAGES_GUILD_2,
			  BuildingID::TOWN_HALL, BuildingID::CITY_HALL,
			  BuildingID::DWELL_LVL_1, BuildingID::DWELL_LVL_2 },
			// King (4) — removed tier-4/5/6 dwellings
			{ BuildingID::FORT, BuildingID::CITADEL, BuildingID::CASTLE,
			  BuildingID::MAGES_GUILD_1, BuildingID::MAGES_GUILD_2, BuildingID::MAGES_GUILD_3,
			  BuildingID::TOWN_HALL, BuildingID::CITY_HALL, BuildingID::CAPITOL,
			  BuildingID::DWELL_LVL_1, BuildingID::DWELL_LVL_2, BuildingID::DWELL_LVL_3 },
		}};

		// Stage-based additional buildings (cumulative thresholds, 0-indexed stages).
		// Thresholds at every ~4 stages; max 2 buildings per tier to keep growth gradual.
		// stage 0-indexed: stage4=3, stage8=7, stage12=11, stage16=15, stage20=19
		struct StageThreshold { int minStage; std::vector<BuildingID> buildings; };
		static const std::vector<StageThreshold> STAGE_EXTRA = {
			{  3, { BuildingID::DWELL_LVL_1, BuildingID::DWELL_LVL_2 } },
			{  7, { BuildingID::MAGES_GUILD_1, BuildingID::TOWN_HALL } },
			{ 11, { BuildingID::DWELL_LVL_3, BuildingID::CITADEL } },
			{ 15, { BuildingID::DWELL_LVL_4, BuildingID::CITY_HALL, BuildingID::CASTLE, BuildingID::MAGES_GUILD_2 } },
			{ 19, { BuildingID::DWELL_LVL_5, BuildingID::CAPITOL } },
		};

		// Merge difficulty baseline + all applicable stage thresholds.
		std::set<BuildingID> toBuildSet(AI_PREBUILT[std::clamp(diff, 0, 4)].begin(),
		                                AI_PREBUILT[std::clamp(diff, 0, 4)].end());
		for(const auto & threshold : STAGE_EXTRA)
			if(stage >= threshold.minStage)
				for(const BuildingID bid : threshold.buildings)
					toBuildSet.insert(bid);

		const std::vector<BuildingID> toBuild(toBuildSet.begin(), toBuildSet.end());

		for(const auto & townID : gameState->map->getAllTowns())
		{
			auto town = gameState->getTown(townID);
			PlayerState * owner = gameState->getPlayerState(town->getOwner());
			if(!owner || owner->human)
				continue; // only AI towns

			// Reuse the same recursive prerequisite-aware builder as the human bonus path.
			std::function<void(BuildingID)> buildWithPrereqs = [&](BuildingID bid)
			{
				if(bid == BuildingID::NONE)
					return;
				if(!town->getTown()->buildings.count(bid) || !town->getTown()->buildings.at(bid))
					return;
				if(town->hasBuilt(bid))
					return;
				const auto & bld = town->getTown()->buildings.at(bid);
				if(bld->upgrade != BuildingID::NONE)
					buildWithPrereqs(bld->upgrade);
				bld->requirements.test([&](BuildingID req) -> bool {
					buildWithPrereqs(req);
					return true;
				});
				logGlobal->info("ROGUELIKE initTowns: AI pre-build bid=%d town=%d diff=%d",
					bid.getNum(), townID.getNum(), diff);
				town->addBuilding(bid);
			};

			for(const BuildingID bid : toBuild)
				buildWithPrereqs(bid);
		}
	}
}

void CGameStateCampaign::applyTownCreatures()
{
	const auto allBonuses = currentBonuses();

	const int32_t startTownID = gameState->scenarioOps->campState->getRoguelikeStartingTownObjectID();
	CGTownInstance * startTown = (startTownID >= 0)
		? gameState->getTown(ObjectInstanceID(startTownID))
		: nullptr;

	if(startTown)
	{
		for(const auto & chosenBonus : allBonuses)
		{
			if(chosenBonus.getType() != CampaignBonusType::TOWN_CREATURES)
				continue;

			const auto & bonusValue = chosenBonus.getValue<CampaignBonusTownCreatures>();
			const int tierIdx = bonusValue.tier - 1;

			if(tierIdx < 0 || tierIdx >= static_cast<int>(startTown->creatures.size()))
			{
				logGlobal->warn("ROGUELIKE applyTownCreatures: tier=%d out of range", bonusValue.tier);
				continue;
			}

			if(startTown->creatures[tierIdx].second.empty())
			{
				const auto & factionTier = startTown->getTown()->creatures;
				if(tierIdx < static_cast<int>(factionTier.size()) && !factionTier[tierIdx].empty())
				{
					startTown->creatures[tierIdx].second.push_back(factionTier[tierIdx][0]);
					logGlobal->info("ROGUELIKE applyTownCreatures: tier=%d – populated slot from faction template (creature=%d)",
						bonusValue.tier, factionTier[tierIdx][0].getNum());
				}
				else
				{
					logGlobal->warn("ROGUELIKE applyTownCreatures: tier=%d – no faction creature, skipping", bonusValue.tier);
					continue;
				}
			}

			startTown->creatures[tierIdx].first += bonusValue.amount;
			logGlobal->info("ROGUELIKE applyTownCreatures: tier=%d +%d -> total=%d",
				bonusValue.tier, bonusValue.amount, startTown->creatures[tierIdx].first);
		}

		// DOUBLE_TOWN_CREATURES: apply from current-stage bonuses only.
		auto campaignState = gameState->scenarioOps->campState;
		if(campaignState->isRoguelikeCampaign() && campaignState->currentScenario().has_value())
		{
			const auto currentStageBonuses = campaignState->getBonuses(*campaignState->currentScenario());
			for(const auto & chosenBonus : currentStageBonuses)
			{
				if(chosenBonus.getType() != CampaignBonusType::DOUBLE_TOWN_CREATURES)
					continue;
				const auto & dblValue = chosenBonus.getValue<CampaignBonusDoubleTownCreatures>();
				if(dblValue.tier == 0)
					continue;
				int totalAmount = 0;
				for(const auto & pb : campaignState->getPersistentBonuses())
				{
					if(pb.getType() == CampaignBonusType::TOWN_CREATURES
					   && pb.getValue<CampaignBonusTownCreatures>().tier == dblValue.tier)
						totalAmount += pb.getValue<CampaignBonusTownCreatures>().amount;
				}
				if(totalAmount > 0)
				{
					const int tierIdx = dblValue.tier - 1;
					if(tierIdx >= 0 && tierIdx < static_cast<int>(startTown->creatures.size()))
					{
						startTown->creatures[tierIdx].first += totalAmount;
						logGlobal->info("DOUBLE_TOWN_CREATURES: tier=%d doubled by +%d -> total=%d",
							dblValue.tier, totalAmount, startTown->creatures[tierIdx].first);
					}
				}
			}
		}
	}
	else
	{
		for(const auto & chosenBonus : allBonuses)
			if(chosenBonus.getType() == CampaignBonusType::TOWN_CREATURES)
				logGlobal->warn("ROGUELIKE applyTownCreatures: bonus skipped – starting town not found");
	}
}

bool CGameStateCampaign::playerHasStartingHero(PlayerColor playerColor) const
{
	for(const auto & campaignBonus : currentBonuses())
	{
		if(campaignBonus.getType() == CampaignBonusType::HERO && playerColor == PlayerColor(campaignBonus.getValue<CampaignBonusStartingHero>().startingPlayer))
			return true;
	}
	return false;
}

std::unique_ptr<CMap> CGameStateCampaign::getCurrentMap()
{
	return gameState->scenarioOps->campState->getMap(CampaignScenarioID::NONE, gameState);
}

void CGameStateCampaign::applyRoguelikeStageRules()
{
	const auto * campState = gameState->scenarioOps->campState.get();
	if(!campState || !campState->isRoguelikeCampaign())
		return;

	const auto currentScenario = campState->currentScenario();
	if(!currentScenario)
		return;

	const auto & rules = campState->getStageRules(*currentScenario);
	if(rules.empty())
		return;

	auto hasRule = [&](RoguelikeStageRuleType rule) {
		return std::find(rules.begin(), rules.end(), rule) != rules.end();
	};
	auto hasPermRule = [&](RoguelikeStageRuleType rule) {
		return campState->hasPromotedStageRule(rule);
	};

	logGlobal->info("Applying %d roguelike stage rules for stage %d", static_cast<int>(rules.size()), currentScenario->getNum());
	for(const auto & rule : rules)
		logGlobal->info("  -> %s", getStageRuleDisplayText(rule));

	// --- Spell school bans ---
	std::set<SpellSchool> bannedSchools;
	if(hasRule(RoguelikeStageRuleType::BAN_EARTH_AIR_MAGIC))   { bannedSchools.insert(SpellSchool::EARTH); bannedSchools.insert(SpellSchool::AIR); }
	if(hasRule(RoguelikeStageRuleType::BAN_FIRE_WATER_MAGIC))  { bannedSchools.insert(SpellSchool::FIRE);  bannedSchools.insert(SpellSchool::WATER); }
	if(hasRule(RoguelikeStageRuleType::BAN_EARTH_WATER_MAGIC)) { bannedSchools.insert(SpellSchool::EARTH); bannedSchools.insert(SpellSchool::WATER); }
	if(hasRule(RoguelikeStageRuleType::BAN_EARTH_FIRE_MAGIC))  { bannedSchools.insert(SpellSchool::EARTH); bannedSchools.insert(SpellSchool::FIRE); }
	if(hasRule(RoguelikeStageRuleType::BAN_WATER_AIR_MAGIC))   { bannedSchools.insert(SpellSchool::WATER); bannedSchools.insert(SpellSchool::AIR); }
	if(hasRule(RoguelikeStageRuleType::BAN_FIRE_AIR_MAGIC))    { bannedSchools.insert(SpellSchool::FIRE);  bannedSchools.insert(SpellSchool::AIR); }

	if(!bannedSchools.empty())
	{
		logGlobal->info("  Spell school cost x4 applied for %d banned schools", static_cast<int>(bannedSchools.size()));
	}

	// --- Apply per-player debuffs (ALL players) and AI-only buffs ---
	for(auto & [color, playerState] : gameState->players)
	{
		// Debuff bonuses apply to ALL players (human and AI)
		auto addBonus = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
			auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
				BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
			playerState.addNewBonus(b);
		};

		if(hasRule(RoguelikeStageRuleType::MORALE_PENALTY))
			addBonus(BonusType::MORALE, -2);
		if(hasRule(RoguelikeStageRuleType::LUCK_PENALTY))
			addBonus(BonusType::LUCK, -2);
		// CREATURES_SPEED_MINUS_2: applied in BattleInfo::setupBattle (affects all stacks)
		if(hasRule(RoguelikeStageRuleType::SPELL_COST_TRIPLE))
			addBonus(BonusType::MANA_PER_KNOWLEDGE_PERCENTAGE, -667);
		if(hasRule(RoguelikeStageRuleType::SPELL_DAMAGE_QUARTERED))
			addBonus(BonusType::SPELL_DAMAGE, -75, BonusSubtypeID(SpellSchool::ANY));
		// MANA_REGEN_HALVED: enforced in NewTurnProcessor::updateHeroesManaPoints()
		if(hasRule(RoguelikeStageRuleType::NO_FLEE_NO_SURRENDER))
			addBonus(BonusType::BATTLE_NO_FLEEING, 0);
		if(hasRule(RoguelikeStageRuleType::XP_GAIN_HALVED))
			addBonus(BonusType::HERO_EXPERIENCE_GAIN_PERCENT, -50);
		if(hasRule(RoguelikeStageRuleType::SIGHT_RADIUS_REDUCED))
			addBonus(BonusType::SIGHT_RADIUS, -3);
		if(hasRule(RoguelikeStageRuleType::MOVEMENT_REDUCED))
			addBonus(BonusType::MOVEMENT, -500, BonusSubtypeID(BonusCustomSubtype::heroMovementLand));
		if(hasRule(RoguelikeStageRuleType::RANGED_DAMAGE_REDUCED))
			addBonus(BonusType::PERCENTAGE_DAMAGE_BOOST, -30, BonusSubtypeID(BonusCustomSubtype::damageTypeRanged));
		if(hasRule(RoguelikeStageRuleType::MELEE_SPEED_BONUS))
		{
			auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
				BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario));
			b->addLimiter(std::make_shared<NoneOfLimiter>(std::vector<TLimiterPtr>{
				std::make_shared<HasAnotherBonusLimiter>(BonusType::SHOOTER)}));
			playerState.addNewBonus(b);
		}

		// LOW_TIER_STATS_REDUCED: T1-T4 creature stats -30% (all players)
		if(hasRule(RoguelikeStageRuleType::LOW_TIER_STATS_REDUCED))
		{
			auto tierLimiter = std::make_shared<CreatureLevelLimiter>(1, 5);

			auto addTierNerf = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				b->valType = BonusValueType::PERCENT_TO_ALL;
				b->addLimiter(tierLimiter);
				playerState.addNewBonus(b);
			};

			addTierNerf(BonusType::PRIMARY_SKILL, -30, BonusSubtypeID(PrimarySkill::ATTACK));
			addTierNerf(BonusType::PRIMARY_SKILL, -30, BonusSubtypeID(PrimarySkill::DEFENSE));
			addTierNerf(BonusType::STACK_HEALTH, -30);
			addTierNerf(BonusType::STACKS_SPEED, -30);
			addTierNerf(BonusType::CREATURE_DAMAGE, -30, BonusCustomSubtype::creatureDamageMin);
			addTierNerf(BonusType::CREATURE_DAMAGE, -30, BonusCustomSubtype::creatureDamageMax);
		}

		if(hasRule(RoguelikeStageRuleType::ATK_DEF_HALVED))
		{
			auto addNerf = [&](PrimarySkill skill) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, -30, BonusSourceID(*currentScenario), BonusSubtypeID(skill));
				b->valType = BonusValueType::PERCENT_TO_ALL;
				playerState.addNewBonus(b);
			};
			addNerf(PrimarySkill::ATTACK);
			addNerf(PrimarySkill::DEFENSE);
		}
		if(hasRule(RoguelikeStageRuleType::POWER_KNOWLEDGE_HALVED))
		{
			auto addHalf = [&](PrimarySkill skill) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, -50, BonusSourceID(*currentScenario), BonusSubtypeID(skill));
				b->valType = BonusValueType::PERCENT_TO_ALL;
				playerState.addNewBonus(b);
			};
			addHalf(PrimarySkill::SPELL_POWER);
			addHalf(PrimarySkill::KNOWLEDGE);
		}

		// Primary stat caps (KN/SP/ATK/DEF) are NOT applied via the bonus system
		// because INDEPENDENT_MIN propagates to creature stacks.  Instead, caps
		// are enforced in CGHeroInstance::getPrimSkillLevel (UI) and
		// DamageCalculator (battle, ATK/DEF only).
		if(hasRule(RoguelikeStageRuleType::MAX_SPELL_LEVEL_2))
		{
			auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::MAX_LEARNABLE_SPELL_LEVEL,
				BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario));
			b->valType = BonusValueType::INDEPENDENT_MIN;
			playerState.addNewBonus(b);
		}

		// Per-hero operations (artifact removal — all players)
		for(auto * hero : playerState.getHeroes())
		{
			if(hasRule(RoguelikeStageRuleType::NULLIFY_ARTIFACTS))
			{
				auto * mutableHero = const_cast<CGHeroInstance *>(hero);
				std::vector<ArtifactPosition> slotsToRemove;
				for(const auto & [slot, artSlot] : mutableHero->artifactsWorn)
				{
					if(artSlot.locked)
						continue;
					if(slot == ArtifactPosition::MACH1 || slot == ArtifactPosition::MACH2 || slot == ArtifactPosition::MACH3)
						continue;
					const auto * art = artSlot.getArt();
					if(art && art->getTypeId() != ArtifactID::SPELLBOOK)
						slotsToRemove.push_back(slot);
				}
				for(const auto & slot : slotsToRemove)
					mutableHero->removeArtifact(slot);
				logGlobal->info("  Nullified %d artifacts on hero %s", static_cast<int>(slotsToRemove.size()), hero->getNameTranslated());
			}
		}

		// --- Human-only positive effects (stage rule upsides) ---
		if(playerState.isHuman())
		{
			auto addHumanBonus = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				playerState.addNewBonus(b);
			};
			auto addHumanPercentBonus = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				b->valType = BonusValueType::PERCENT_TO_ALL;
				playerState.addNewBonus(b);
			};

			// Rules 1-6: +30% spell damage per promoted BAN rule for its boosted schools (stacks)
			{
				std::map<SpellSchool, int> schoolBoost;
				auto addBoost = [&](RoguelikeStageRuleType rule, SpellSchool s1, SpellSchool s2)
				{
					if(hasPermRule(rule)) { schoolBoost[s1] += 30; schoolBoost[s2] += 30; }
				};
				addBoost(RoguelikeStageRuleType::BAN_EARTH_AIR_MAGIC,   SpellSchool::FIRE,  SpellSchool::WATER);
				addBoost(RoguelikeStageRuleType::BAN_FIRE_WATER_MAGIC,  SpellSchool::EARTH, SpellSchool::AIR);
				addBoost(RoguelikeStageRuleType::BAN_EARTH_WATER_MAGIC, SpellSchool::FIRE,  SpellSchool::AIR);
				addBoost(RoguelikeStageRuleType::BAN_EARTH_FIRE_MAGIC,  SpellSchool::WATER, SpellSchool::AIR);
				addBoost(RoguelikeStageRuleType::BAN_WATER_AIR_MAGIC,   SpellSchool::FIRE,  SpellSchool::EARTH);
				addBoost(RoguelikeStageRuleType::BAN_FIRE_AIR_MAGIC,    SpellSchool::EARTH, SpellSchool::WATER);
				for(auto & [school, bonus] : schoolBoost)
				{
					if(bonus > 0)
						addHumanBonus(BonusType::SPELL_DAMAGE, bonus, BonusSubtypeID(school));
				}
			}

			// Rule 9: MAX_SPELL_LEVEL_2 → spell duration +2 (perm only)
			if(hasPermRule(RoguelikeStageRuleType::MAX_SPELL_LEVEL_2))
				addHumanBonus(BonusType::SPELL_DURATION, 2);

			// Rule 10: MANA_REGEN_HALVED → Knowledge +3 (perm only)
			if(hasPermRule(RoguelikeStageRuleType::MANA_REGEN_HALVED))
				addHumanBonus(BonusType::PRIMARY_SKILL, 3, BonusSubtypeID(PrimarySkill::KNOWLEDGE));

			// Rule 14: CREATURES_SPEED_MINUS_2 → ranged damage +30% (perm only)
			if(hasPermRule(RoguelikeStageRuleType::CREATURES_SPEED_MINUS_2))
				addHumanBonus(BonusType::PERCENTAGE_DAMAGE_BOOST, 30, BonusSubtypeID(BonusCustomSubtype::damageTypeRanged));

			// Rule 19: WALL_DAMAGE_ASYMMETRY → garrison hero defense +30% (perm only)
			if(hasPermRule(RoguelikeStageRuleType::WALL_DAMAGE_ASYMMETRY))
			{
				for(auto * town : playerState.getTowns())
				{
					const auto * garHero = town->getGarrisonHero();
					if(garHero)
					{
						auto * mutableHero = const_cast<CGHeroInstance *>(garHero);
						auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
							BonusSource::CAMPAIGN_BONUS, 30, BonusSourceID(*currentScenario), BonusSubtypeID(PrimarySkill::DEFENSE));
						b->valType = BonusValueType::PERCENT_TO_ALL;
						mutableHero->addNewBonus(b);
					}
				}
			}

			// Rule 20: RANGED_DAMAGE_REDUCED → ranged creature speed +4 (perm only)
			if(hasPermRule(RoguelikeStageRuleType::RANGED_DAMAGE_REDUCED))
			{
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
					BonusSource::CAMPAIGN_BONUS, 4, BonusSourceID(*currentScenario));
				b->addLimiter(std::make_shared<HasAnotherBonusLimiter>(BonusType::SHOOTER));
				playerState.addNewBonus(b);
			}

			// Rule 21: MELEE_SPEED_BONUS → DOUBLE_CREATURE_BUFF cap +1 (handled in buildRoguelikeBonuses)

			// Rule 22: GOLD_INCOME_HALVED → starting gold +60% (perm only)
			if(hasPermRule(RoguelikeStageRuleType::GOLD_INCOME_HALVED))
			{
				int64_t curGold = playerState.resources[EGameResID::GOLD];
				playerState.resources[EGameResID::GOLD] = curGold * 160 / 100;
			}

			// Rule 30: KNOWLEDGE_CAP_2 → AI hero +3 ATK +3 DEF (perm only, applied in AI section below)
			// Rule 31: SPELL_POWER_CAP_2 → AI 30% mana regen daily (handled in NewTurnProcessor)
			// Rule 32: ATTACK_CAP_3 → human creature base DEF set to 3 (applied in battle setup)
			// Rule 33: DEFENSE_CAP_3 → human creature base ATK set to 3 (applied in battle setup)

			// Rule 35: SIGHT_RADIUS_REDUCED → movement +30% (perm only)
			if(hasPermRule(RoguelikeStageRuleType::SIGHT_RADIUS_REDUCED))
				addHumanPercentBonus(BonusType::MOVEMENT, 30, BonusSubtypeID(BonusCustomSubtype::heroMovementLand));

			// Rule 36: MOVEMENT_REDUCED → 25% terrain penalty discount (same as Basic Pathfinding; stacks additively with learned Pathfinding skill) (perm only)
			if(hasPermRule(RoguelikeStageRuleType::MOVEMENT_REDUCED))
				addHumanBonus(BonusType::ROUGH_TERRAIN_DISCOUNT, 25);

			// Rule 38: MOVEMENT_CAP_2500 → sight +3 (perm only)
			if(hasPermRule(RoguelikeStageRuleType::MOVEMENT_CAP_2500))
				addHumanBonus(BonusType::SIGHT_RADIUS, 3);

			// Rule 39: ATK_DEF_HALVED → SP & KN +30% (one-time on promote, applied per-hero below)
			// Rule 40: POWER_KNOWLEDGE_HALVED → ATK & DEF +30% (one-time on promote, applied per-hero below)

			// Rule 55: AI_FULL_MANA_REGEN → player creature speed +2 (perm only)
			if(hasPermRule(RoguelikeStageRuleType::AI_FULL_MANA_REGEN))
				addHumanBonus(BonusType::STACKS_SPEED, 2);

			// Rule 58: NEUTRAL_POWER_REDUCED → gain 5 upgraded tier-6 creatures (perm only)
			if(hasPermRule(RoguelikeStageRuleType::NEUTRAL_POWER_REDUCED))
			{
				const FactionID faction = campState->getLockedFaction();
				if(faction.isValid())
				{
				CreatureID tier6Creature;
				LIBRARY->creatures()->forEach([&](const Creature * cre, bool &)
				{
					auto * ccre = dynamic_cast<const CCreature *>(cre);
					if(ccre && ccre->getFactionID() == faction && ccre->getLevel() == 6 && ccre->hasUpgrades())
						tier6Creature = ccre->getId();
				});
				if(tier6Creature != CreatureID::NONE)
				{
					const auto * baseCre = dynamic_cast<const CCreature *>(tier6Creature.toCreature());
					CreatureID upgradedId = tier6Creature;
					if(baseCre && !baseCre->upgrades.empty())
					{
						upgradedId = *baseCre->upgrades.begin();
					}
						for(auto * hero : playerState.getHeroes())
						{
							auto * mutableHero = const_cast<CGHeroInstance *>(hero);
							SlotID freeSlot = mutableHero->getFreeSlot();
							if(freeSlot.validSlot())
							{
								mutableHero->addToSlot(freeSlot, upgradedId, 5, true);
								logGlobal->info("  NEUTRAL_POWER_REDUCED: gave 5x creature %d to hero %s",
									upgradedId.getNum(), mutableHero->getNameTranslated());
							}
							else
							{
								for(auto & [slot, stack] : mutableHero->stacks)
								{
									if(stack->getCreatureID() == upgradedId)
									{
										mutableHero->setStackCount(slot, stack->getCount() + 5);
										logGlobal->info("  NEUTRAL_POWER_REDUCED: added 5 to existing stack of creature %d", upgradedId.getNum());
										break;
									}
								}
							}
							break;
						}
					}
				}
			}

			// Rule 63: EXTRA_RETALIATION_ALL → chosen tier gets BLOCKS_RETALIATION (perm only)
			if(hasPermRule(RoguelikeStageRuleType::EXTRA_RETALIATION_ALL)
			   && campState->hasPromotedRuleTierChoice(RoguelikeStageRuleType::EXTRA_RETALIATION_ALL))
			{
				int tier = campState->getPromotedRuleTierChoice(RoguelikeStageRuleType::EXTRA_RETALIATION_ALL);
				if(tier >= 1 && tier <= 7)
				{
					auto limiter = std::make_shared<CreatureLevelLimiter>(tier, tier + 1);
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::BLOCKS_RETALIATION,
						BonusSource::CAMPAIGN_BONUS, 0, BonusSourceID(*currentScenario));
					b->addLimiter(limiter);
					playerState.addNewBonus(b);
					logGlobal->info("  EXTRA_RETALIATION_ALL: tier %d gets BLOCKS_RETALIATION for human", tier);
				}
			}

			// Rule 64: ENCHANTER_ON_RECRUIT → chosen creature gets Aging on attack (perm only)
			if(hasPermRule(RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT)
			   && campState->hasPromotedRuleTierChoice(RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT))
			{
				int creatureIdx = campState->getPromotedRuleTierChoice(RoguelikeStageRuleType::ENCHANTER_ON_RECRUIT);
				CreatureID chosenCreature(creatureIdx);
				if(chosenCreature != CreatureID::NONE)
				{
					auto limiter = std::make_shared<CCreatureTypeLimiter>(*chosenCreature.toCreature(), true);
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::SPELL_AFTER_ATTACK,
						BonusSource::CAMPAIGN_BONUS, 100, BonusSourceID(*currentScenario),
						BonusSubtypeID(SpellID(75)));
					b->addLimiter(limiter);
					playerState.addNewBonus(b);
					logGlobal->info("  ENCHANTER_ON_RECRUIT: creature %d gets Aging on attack for human", creatureIdx);
				}
			}

			// Rule 65: AI_TIER4_SPEED_BUFFED → chosen tier gets +2 speed (perm only)
			if(hasPermRule(RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED)
			   && campState->hasPromotedRuleTierChoice(RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED))
			{
				int tier = campState->getPromotedRuleTierChoice(RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED);
				if(tier >= 1 && tier <= 7)
				{
					auto limiter = std::make_shared<CreatureLevelLimiter>(tier, tier + 1);
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
						BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario));
					b->addLimiter(limiter);
					playerState.addNewBonus(b);
					logGlobal->info("  AI_TIER4_SPEED_BUFFED: tier %d gets +2 speed for human", tier);
				}
			}

			// Per-hero operations for human players
			for(auto * hero : playerState.getHeroes())
			{
				auto * mutableHero = const_cast<CGHeroInstance *>(hero);

				// Rule 7: SPELL_COST_TRIPLE → Knowledge set to 8 (perm, one-time base stat bump)
				if(hasPermRule(RoguelikeStageRuleType::SPELL_COST_TRIPLE))
				{
					if(mutableHero->getPrimSkillLevel(PrimarySkill::KNOWLEDGE) < 8)
						mutableHero->setPrimarySkill(PrimarySkill::KNOWLEDGE, 8, ChangeValueMode::ABSOLUTE);
				}

				// Rule 39: ATK_DEF_HALVED → SP & KN +30% (one-time on promote)
				static const BonusSourceID atkDefHalvedSrc(CampaignScenarioID(253));
				if(hasPermRule(RoguelikeStageRuleType::ATK_DEF_HALVED)
					&& !mutableHero->hasBonusFrom(BonusSource::CAMPAIGN_BONUS, atkDefHalvedSrc))
				{
					for(auto skill : {PrimarySkill::SPELL_POWER, PrimarySkill::KNOWLEDGE})
					{
						auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
							BonusSource::CAMPAIGN_BONUS, 30, atkDefHalvedSrc, BonusSubtypeID(skill));
						b->valType = BonusValueType::PERCENT_TO_ALL;
						mutableHero->addNewBonus(b);
					}
				}

				// Rule 40: POWER_KNOWLEDGE_HALVED → ATK & DEF +30% (one-time on promote)
				static const BonusSourceID pwrKnHalvedSrc(CampaignScenarioID(254));
				if(hasPermRule(RoguelikeStageRuleType::POWER_KNOWLEDGE_HALVED)
					&& !mutableHero->hasBonusFrom(BonusSource::CAMPAIGN_BONUS, pwrKnHalvedSrc))
				{
					for(auto skill : {PrimarySkill::ATTACK, PrimarySkill::DEFENSE})
					{
						auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
							BonusSource::CAMPAIGN_BONUS, 30, pwrKnHalvedSrc, BonusSubtypeID(skill));
						b->valType = BonusValueType::PERCENT_TO_ALL;
						mutableHero->addNewBonus(b);
					}
				}

				// Rule 8: SPELL_DAMAGE_QUARTERED → learn level 4-5 spells (perm only)
				if(hasPermRule(RoguelikeStageRuleType::SPELL_DAMAGE_QUARTERED))
				{
					if(!mutableHero->hasSpellbook())
						gameState->giveHeroArtifact(mutableHero, ArtifactID::SPELLBOOK);
					for(const auto & spell : LIBRARY->spellh->objects)
					{
						if(spell && spell->getLevel() >= 4 && spell->getLevel() <= 5
							&& !spell->isSpecial() && !spell->isCreatureAbility())
							mutableHero->addSpellToSpellbook(spell->getId());
					}
				}
			}
		}

		if(hasPermRule(RoguelikeStageRuleType::NULLIFY_ARTIFACTS) && color == PlayerColor::NEUTRAL)
		{
			auto bMelee = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PERCENTAGE_DAMAGE_BOOST,
				BonusSource::CAMPAIGN_BONUS, -30, BonusSourceID(*currentScenario), BonusSubtypeID(BonusCustomSubtype::damageTypeMelee));
			playerState.addNewBonus(bMelee);
			auto bRanged = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PERCENTAGE_DAMAGE_BOOST,
				BonusSource::CAMPAIGN_BONUS, -30, BonusSourceID(*currentScenario), BonusSubtypeID(BonusCustomSubtype::damageTypeRanged));
			playerState.addNewBonus(bRanged);
		}

		// AI-only buffs
		if(!playerState.isHuman())
		{
			auto addAIBonus = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				playerState.addNewBonus(b);
			};

			// Rule 30: KNOWLEDGE_CAP_2 → AI heroes +3 ATK +3 DEF (perm only)
			if(hasPermRule(RoguelikeStageRuleType::KNOWLEDGE_CAP_2))
			{
				addAIBonus(BonusType::PRIMARY_SKILL, 3, BonusSubtypeID(PrimarySkill::ATTACK));
				addAIBonus(BonusType::PRIMARY_SKILL, 3, BonusSubtypeID(PrimarySkill::DEFENSE));
			}

			if(hasRule(RoguelikeStageRuleType::AI_MOVEMENT_INCREASED))
				addAIBonus(BonusType::MOVEMENT, 300, BonusSubtypeID(BonusCustomSubtype::heroMovementLand));
			if(hasRule(RoguelikeStageRuleType::AI_SPELL_POWER_INCREASED))
				addAIBonus(BonusType::PRIMARY_SKILL, 10, BonusSubtypeID(PrimarySkill::SPELL_POWER));
			if(hasRule(RoguelikeStageRuleType::AI_KNOWLEDGE_INCREASED))
				addAIBonus(BonusType::PRIMARY_SKILL, 12, BonusSubtypeID(PrimarySkill::KNOWLEDGE));
			if(hasRule(RoguelikeStageRuleType::AI_ATTACK_INCREASED))
				addAIBonus(BonusType::PRIMARY_SKILL, 8, BonusSubtypeID(PrimarySkill::ATTACK));
			if(hasRule(RoguelikeStageRuleType::AI_DEFENSE_INCREASED))
				addAIBonus(BonusType::PRIMARY_SKILL, 8, BonusSubtypeID(PrimarySkill::DEFENSE));

			if(hasPermRule(RoguelikeStageRuleType::AI_SPELL_POWER_INCREASED))
			{
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
					BonusSource::CAMPAIGN_BONUS, -2, BonusSourceID(*currentScenario));
				playerState.addNewBonus(b);
			}

			// Rule 60: AI_TIER2_STATS_BUFFED → AI tier-2 creatures +50% ATK/DEF/HP/DMG
			if(hasRule(RoguelikeStageRuleType::AI_TIER2_STATS_BUFFED))
			{
				auto limiter = std::make_shared<CreatureLevelLimiter>(2, 3);
				auto addTierBuff = [&](BonusType type, int val, BonusSubtypeID sub = {}) {
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
						BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), sub);
					b->valType = BonusValueType::PERCENT_TO_ALL;
					b->addLimiter(limiter);
					playerState.addNewBonus(b);
				};
				addTierBuff(BonusType::PRIMARY_SKILL, 50, BonusSubtypeID(PrimarySkill::ATTACK));
				addTierBuff(BonusType::PRIMARY_SKILL, 50, BonusSubtypeID(PrimarySkill::DEFENSE));
				addTierBuff(BonusType::STACK_HEALTH, 50);
				addTierBuff(BonusType::CREATURE_DAMAGE, 50, BonusSubtypeID(BonusCustomSubtype::creatureDamageBoth));
				logGlobal->info("  AI_TIER2_STATS_BUFFED: AI tier-2 creatures +50%% stats");
			}

			// Rule 61: AI_TIER3_STATS_BUFFED → AI tier-3 creatures +30% ATK/DEF/HP/DMG
			if(hasRule(RoguelikeStageRuleType::AI_TIER3_STATS_BUFFED))
			{
				auto limiter = std::make_shared<CreatureLevelLimiter>(3, 4);
				auto addTierBuff = [&](BonusType type, int val, BonusSubtypeID sub = {}) {
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
						BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), sub);
					b->valType = BonusValueType::PERCENT_TO_ALL;
					b->addLimiter(limiter);
					playerState.addNewBonus(b);
				};
				addTierBuff(BonusType::PRIMARY_SKILL, 30, BonusSubtypeID(PrimarySkill::ATTACK));
				addTierBuff(BonusType::PRIMARY_SKILL, 30, BonusSubtypeID(PrimarySkill::DEFENSE));
				addTierBuff(BonusType::STACK_HEALTH, 30);
				addTierBuff(BonusType::CREATURE_DAMAGE, 30, BonusSubtypeID(BonusCustomSubtype::creatureDamageBoth));
				logGlobal->info("  AI_TIER3_STATS_BUFFED: AI tier-3 creatures +30%% stats");
			}

			// Rule 62: AI_LUCK_INCREASED → AI heroes +1 Luck
			if(hasRule(RoguelikeStageRuleType::AI_LUCK_INCREASED))
				addAIBonus(BonusType::LUCK, 1);

			// Rule 65: AI_TIER4_SPEED_BUFFED → AI tier-4 creatures +2 speed
			if(hasRule(RoguelikeStageRuleType::AI_TIER4_SPEED_BUFFED))
			{
				auto limiter = std::make_shared<CreatureLevelLimiter>(4, 5);
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
					BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario));
				b->addLimiter(limiter);
				playerState.addNewBonus(b);
				logGlobal->info("  AI_TIER4_SPEED_BUFFED: AI tier-4 creatures +2 speed");
			}

			for(auto * hero : playerState.getHeroes())
			{
				auto * mutableHero = const_cast<CGHeroInstance *>(hero);
				if(hasRule(RoguelikeStageRuleType::AI_DOUBLE_ARMY))
				{
					for(const auto & [slot, stack] : mutableHero->stacks)
					{
						int cur = stack->getCount();
						logGlobal->info("  AI_DOUBLE_ARMY: hero %s slot %d creature %d: %d -> %d",
							mutableHero->getNameTranslated(), slot.getNum(),
							stack->getCreatureID().getNum(), cur, cur * 2);
						mutableHero->setStackCount(slot, cur * 2);
					}
				}
				if(hasRule(RoguelikeStageRuleType::AI_DOUBLE_EXPERIENCE))
				{
					mutableHero->exp = mutableHero->exp * 130 / 100;
				}
				// Rule 44: AI_EXTRA_GROWTH → AI starting hero exp halved (perm only)
				if(hasPermRule(RoguelikeStageRuleType::AI_EXTRA_GROWTH))
				{
					mutableHero->exp = std::max(static_cast<TExpType>(0), mutableHero->exp / 2);
				}
				if(hasRule(RoguelikeStageRuleType::AI_EXTRA_ARTIFACT))
				{
					int artCount = 0;
					for(const auto & [slot, artSlot] : mutableHero->artifactsWorn)
					{
						if(artSlot.locked) continue;
						const auto * art = artSlot.getArt();
						if(art && art->getTypeId() != ArtifactID::SPELLBOOK && art->getTypeId() != ArtifactID::CATAPULT)
							artCount++;
					}
					std::vector<ArtifactID> pool;
					for(const auto & aid : gameState->map->allowedArtifact)
					{
						const auto * art = aid.toArtifact();
						if(art && art->aClass != EArtifactClass::ART_SPECIAL)
							pool.push_back(aid);
					}
					for(int i = 0; i < artCount && !pool.empty(); ++i)
					{
						CRandomGenerator rng(currentScenario->getNum() * 1000 + color.getNum() * 100 + i);
						auto pick = pool[rng.nextInt(0, static_cast<int>(pool.size()) - 1)];
						gameState->giveHeroArtifact(mutableHero, pick);
					}
					logGlobal->info("  AI_EXTRA_ARTIFACT: gave %d extra artifacts to hero %s", artCount, mutableHero->getNameTranslated());
				}
			}
		}
	}

	// Economy rules applied via handicap in initDifficulty — handled there, not here.
	// AI_EXTRA_GROWTH, AI_INCOME_DOUBLED, AI_DOUBLE_RESOURCE are also handled in initDifficulty.
	// AI_FULL_VISION is handled in initFogOfWar.

	// --- Rule 23: BUILDING_COST_DOUBLED → remove up to 3 AI buildings (perm only) ---
	if(hasPermRule(RoguelikeStageRuleType::BUILDING_COST_DOUBLED))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			if(playerState.isHuman())
				continue;
			for(auto * town : playerState.getTowns())
			{
				std::vector<BuildingID> removable;
				for(const auto & bid : town->getBuildings())
				{
					if(bid == BuildingID::VILLAGE_HALL || bid == BuildingID::TOWN_HALL
					   || bid == BuildingID::FORT || bid == BuildingID::CITADEL || bid == BuildingID::CASTLE
					   || bid == BuildingID::DEFAULT)
						continue;
					removable.push_back(bid);
				}
				int toRemove = std::min(3, static_cast<int>(removable.size()));
				for(int i = 0; i < toRemove; ++i)
				{
					town->removeBuilding(removable[removable.size() - 1 - i]);
				}
				town->recreateBuildingsBonuses();
				logGlobal->info("  BUILDING_COST_DOUBLED positive: removed %d buildings from AI town %s", toRemove, town->getNameTranslated());
			}
		}
	}

	// --- Rule 25: CREATURE_GROWTH_HALVED → in-town creature count +40% (perm only) ---
	if(hasPermRule(RoguelikeStageRuleType::CREATURE_GROWTH_HALVED))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			if(!playerState.isHuman())
				continue;
			for(auto * town : playerState.getTowns())
			{
				for(auto & [count, creatureTypes] : town->creatures)
				{
					count = static_cast<ui32>(count * 140 / 100);
				}
			}
		}
	}

	// --- Rule 47: AI_DOUBLE_RESOURCE → mine guard creature counts halved (perm only) ---
	if(hasPermRule(RoguelikeStageRuleType::AI_DOUBLE_RESOURCE))
	{
		int halved = 0;
		for(auto & obj : gameState->map->objects)
		{
			if(!obj)
				continue;
			if(obj->ID != Obj::MINE)
				continue;
			auto * creature = dynamic_cast<CArmedInstance *>(obj.get());
			if(!creature)
				continue;
			for(auto & [slot, stack] : creature->stacks)
			{
				int cur = stack->getCount();
				creature->setStackCount(slot, std::max(1, cur / 2));
			}
			halved++;
		}
		logGlobal->info("  AI_DOUBLE_RESOURCE positive: halved guards at %d mines", halved);
	}

	// --- Rule 45: AI_FULL_VISION → give human player an AI ally (perm only) ---
	if(hasPermRule(RoguelikeStageRuleType::AI_FULL_VISION))
	{
		int totalPlayers = 0;
		PlayerColor humanColor = PlayerColor::NEUTRAL;
		TeamID humanTeam = TeamID::NO_TEAM;
		for(auto & [color, playerState] : gameState->players)
		{
			totalPlayers++;
			if(playerState.isHuman())
			{
				humanColor = color;
				humanTeam = playerState.team;
			}
		}
		if(totalPlayers > 2 && humanTeam != TeamID::NO_TEAM)
		{
			for(auto & [color, playerState] : gameState->players)
			{
				if(!playerState.isHuman() && playerState.team != humanTeam)
				{
					TeamID oldTeam = playerState.team;
					playerState.team = humanTeam;
					if(gameState->teams.count(oldTeam))
						gameState->teams[oldTeam].players.erase(color);
					gameState->teams[humanTeam].players.insert(color);
					logGlobal->info("  AI_FULL_VISION positive: AI player %d moved from team %d to team %d (allied with human)",
						color.getNum(), oldTeam.getNum(), humanTeam.getNum());
					break;
				}
			}
		}
	}

	// --- RANDOM_TIER_STATS_HALVED: halve all stats of a random creature tier (all players) ---
	if(hasRule(RoguelikeStageRuleType::RANDOM_TIER_STATS_HALVED))
	{
		const int nerfedTier = campState->getNerfedCreatureTier(*currentScenario);
		logGlobal->info("  RANDOM_TIER_STATS_HALVED: nerfing tier %d creatures for ALL players", nerfedTier);

		auto tierLimiter = std::make_shared<CreatureLevelLimiter>(
			static_cast<uint32_t>(nerfedTier), static_cast<uint32_t>(nerfedTier + 1));

		for(auto & [color, playerState] : gameState->players)
		{
			auto addTierNerf = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				b->valType = BonusValueType::PERCENT_TO_ALL;
				b->addLimiter(tierLimiter);
				playerState.addNewBonus(b);
			};

			addTierNerf(BonusType::PRIMARY_SKILL, -50, BonusSubtypeID(PrimarySkill::ATTACK));
			addTierNerf(BonusType::PRIMARY_SKILL, -50, BonusSubtypeID(PrimarySkill::DEFENSE));
			addTierNerf(BonusType::STACK_HEALTH, -50);
			addTierNerf(BonusType::STACKS_SPEED, -50);
			addTierNerf(BonusType::CREATURE_DAMAGE, -50, BonusCustomSubtype::creatureDamageMin);
			addTierNerf(BonusType::CREATURE_DAMAGE, -50, BonusCustomSubtype::creatureDamageMax);
		}
	}

	// --- Rule 27: MOST_BUFFED_TIER_GROWTH_HALVED → most buffed tier stats +30% (perm only) ---
	if(hasPermRule(RoguelikeStageRuleType::MOST_BUFFED_TIER_GROWTH_HALVED))
	{
		const int buffedTier = campState->getMostBuffedGrowthTier(*currentScenario);
		logGlobal->info("  MOST_BUFFED_TIER_GROWTH_HALVED positive: +30%% stats for tier %d (human only)", buffedTier);

		auto tierLimiter = std::make_shared<CreatureLevelLimiter>(
			static_cast<uint32_t>(buffedTier), static_cast<uint32_t>(buffedTier + 1));

		for(auto & [color, playerState] : gameState->players)
		{
			if(!playerState.isHuman())
				continue;
			auto addTierBuff = [&](BonusType type, int val, BonusSubtypeID subtype = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
				b->valType = BonusValueType::PERCENT_TO_ALL;
				b->addLimiter(tierLimiter);
				playerState.addNewBonus(b);
			};
			addTierBuff(BonusType::PRIMARY_SKILL, 30, BonusSubtypeID(PrimarySkill::ATTACK));
			addTierBuff(BonusType::PRIMARY_SKILL, 30, BonusSubtypeID(PrimarySkill::DEFENSE));
			addTierBuff(BonusType::STACK_HEALTH, 30);
			addTierBuff(BonusType::CREATURE_DAMAGE, 30, BonusCustomSubtype::creatureDamageMin);
			addTierBuff(BonusType::CREATURE_DAMAGE, 30, BonusCustomSubtype::creatureDamageMax);
		}
	}

	// --- STARTING_ARMY_HALVED: halve creature counts in all heroes' armies ---
	if(hasRule(RoguelikeStageRuleType::STARTING_ARMY_HALVED))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			for(auto * hero : playerState.getHeroes())
			{
				auto * mutableHero = const_cast<CGHeroInstance *>(hero);
				for(const auto & [slot, stack] : mutableHero->stacks)
				{
					int cur = stack->getCount();
					mutableHero->setStackCount(slot, std::max(1, cur / 2));
				}
				logGlobal->info("  STARTING_ARMY_HALVED: halved army of hero %s", hero->getNameTranslated());
			}
		}
	}

	// --- TOWN_CREATURE_COUNT_HALVED: halve available creature counts in all towns ---
	if(hasRule(RoguelikeStageRuleType::TOWN_CREATURE_COUNT_HALVED))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			for(auto * town : playerState.getTowns())
			{
				for(auto & [count, creatureTypes] : town->creatures)
				{
					count = static_cast<ui32>(std::max(0, static_cast<int>(count) / 2));
				}
				logGlobal->info("  TOWN_CREATURE_COUNT_HALVED: halved creature counts in town %s", town->getNameTranslated());
			}
		}
	}

	// --- MOVEMENT_CAP_2500: enforced in NewTurnProcessor::updateHeroesMovementPoints() ---
	if(hasRule(RoguelikeStageRuleType::MOVEMENT_CAP_2500))
		logGlobal->info("  MOVEMENT_CAP_2500: active — all hero movement will be capped at 3000/day");

	// --- AI_CREATURES_SPEED_PLUS_2: all AI creatures get +2 speed ---
	if(hasRule(RoguelikeStageRuleType::AI_CREATURES_SPEED_PLUS_2))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			if(playerState.isHuman())
				continue;
			auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::STACKS_SPEED,
				BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario));
			playerState.addNewBonus(b);
		}
		logGlobal->info("  AI_CREATURES_SPEED_PLUS_2: AI creatures get +2 speed");
	}

	// --- NEUTRAL_CREATURE_TIER_UPGRADE: upgrade neutral creatures by one tier ---
	if(hasRule(RoguelikeStageRuleType::NEUTRAL_CREATURE_TIER_UPGRADE))
	{
		int upgraded = 0;
		for(auto & obj : gameState->map->objects)
		{
			if(!obj)
				continue;
			auto * creature = dynamic_cast<CGCreature *>(obj.get());
			if(!creature)
				continue;

			for(auto & [slot, stack] : creature->stacks)
			{
				const CCreature * cre = stack->getCreatureID().toCreature();
				if(!cre) continue;
				FactionID faction = cre->getFactionID();
				const auto * factionObj = (*LIBRARY->townh)[faction];
				if(!factionObj || !factionObj->town) continue;
				const auto & townCreatures = factionObj->town->creatures;
				for(int lvl = 0; lvl < static_cast<int>(townCreatures.size()); ++lvl)
				{
					if(vstd::contains(townCreatures[lvl], cre->getId()))
					{
						int nextLvl = lvl + 1;
						if(nextLvl < static_cast<int>(townCreatures.size()) && !townCreatures[nextLvl].empty())
						{
							stack->setType(townCreatures[nextLvl][0]);
							upgraded++;
						}
						break;
					}
				}
			}
			if(!creature->stacks.empty())
				creature->subID = MapObjectSubID(creature->stacks.begin()->second->getCreatureID().getNum());
		}
		logGlobal->info("  NEUTRAL_CREATURE_TIER_UPGRADE: upgraded %d neutral creature stacks by one tier", upgraded);
	}

	// --- STARTING_RESOURCE_ZEROED: zero one resource for all players ---
	if(hasRule(RoguelikeStageRuleType::STARTING_RESOURCE_ZEROED))
	{
		EGameResID zeroedRes = campState->getZeroedResourceType(*currentScenario);
		for(auto & [color, playerState] : gameState->players)
		{
			playerState.resources[zeroedRes] = 0;
			logGlobal->info("  STARTING_RESOURCE_ZEROED: zeroed resource %d for player %d",
				static_cast<int>(zeroedRes), color.getNum());
		}
	}

	// --- NEUTRAL_CREATURES_EMPOWERED: double neutral creature counts and upgrade tier ---
	if(hasRule(RoguelikeStageRuleType::NEUTRAL_CREATURES_EMPOWERED))
	{
		int modified = 0;
		for(auto & obj : gameState->map->objects)
		{
			if(!obj)
				continue;
			auto * creature = dynamic_cast<CGCreature *>(obj.get());
			if(!creature)
				continue;

			for(auto & [slot, stack] : creature->stacks)
			{
				int cur = stack->getCount();
				creature->setStackCount(slot, cur * 2);

				const CCreature * cre = stack->getCreatureID().toCreature();
				if(!cre) continue;
				FactionID faction = cre->getFactionID();
				const auto * factionObj = (*LIBRARY->townh)[faction];
				if(!factionObj || !factionObj->town) continue;
				const auto & townCreatures = factionObj->town->creatures;
				for(int lvl = 0; lvl < static_cast<int>(townCreatures.size()); ++lvl)
				{
					if(vstd::contains(townCreatures[lvl], cre->getId()))
					{
						int nextLvl = lvl + 1;
						if(nextLvl < static_cast<int>(townCreatures.size()) && !townCreatures[nextLvl].empty())
						{
							stack->setType(townCreatures[nextLvl][0]);
							modified++;
						}
						break;
					}
				}
			}
			if(!creature->stacks.empty())
				creature->subID = MapObjectSubID(creature->stacks.begin()->second->getCreatureID().getNum());
		}
		logGlobal->info("  NEUTRAL_CREATURES_EMPOWERED: doubled counts and upgraded %d stacks by one tier", modified);
	}

	// --- GOLD_ZERO_CITYHALL_NO_CAPITOL: 0 gold, City Hall pre-built, Capitol banned (all players) ---
	if(hasRule(RoguelikeStageRuleType::GOLD_ZERO_CITYHALL_NO_CAPITOL))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			playerState.resources[EGameResID::GOLD] = 0;

			for(auto * town : playerState.getTowns())
			{
				town->addBuilding(BuildingID::VILLAGE_HALL);
				town->addBuilding(BuildingID::TOWN_HALL);
				town->addBuilding(BuildingID::CITY_HALL);
				town->recreateBuildingsBonuses();
				logGlobal->info("  GOLD_ZERO_CITYHALL_NO_CAPITOL: City Hall built in %s", town->getNameTranslated());
			}
			logGlobal->info("  GOLD_ZERO_CITYHALL_NO_CAPITOL: gold set to 0 for player %d", color.getNum());
		}
	}

	// --- SIGHT_RADIUS_REDUCED additional: lookout towers & observatories sight → 1/3 ---
	if(hasRule(RoguelikeStageRuleType::SIGHT_RADIUS_REDUCED))
	{
		for(auto & [color, playerState] : gameState->players)
		{
			for(auto * town : playerState.getTowns())
			{
				if(town->getFactionID() == FactionID::TOWER && town->hasBuilt(BuildingID::SPECIAL_2))
				{
					auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::SIGHT_RADIUS,
						BonusSource::CAMPAIGN_BONUS, -10, BonusSourceID(*currentScenario));
					town->addNewBonus(b);
					logGlobal->info("  SIGHT_RADIUS_REDUCED: Tower lookout sight 15 -> 5 in %s", town->getNameTranslated());
				}
			}
		}

		for(auto & obj : gameState->map->objects)
		{
			if(!obj)
				continue;
			if(obj->ID != Obj::REDWOOD_OBSERVATORY && obj->ID != Obj::PILLAR_OF_FIRE)
				continue;
			auto * rewardable = dynamic_cast<CRewardableObject *>(obj.get());
			if(!rewardable)
				continue;
			for(auto & vi : rewardable->configuration.info)
			{
				if(vi.reward.revealTiles && vi.reward.revealTiles->radius > 0)
					vi.reward.revealTiles->radius = std::max(1, vi.reward.revealTiles->radius / 3);
			}
		}
		logGlobal->info("  SIGHT_RADIUS_REDUCED: observatories reveal radius reduced to 1/3");
	}

	applyRoguelikeBossBuffs();
}

void CGameStateCampaign::applyRoguelikeBuiltInRule()
{
	auto * campState = gameState->scenarioOps->campState.get();
	if(!campState || !campState->isRoguelikeCampaign())
		return;

	const auto activeRule = campState->getBuiltInRule();
	if(!activeRule)
		return;

	const auto rule = *activeRule;
	logGlobal->info("Applying roguelike built-in rule: %s", getBuiltInRuleDisplayText(rule));

	auto currentScenario = campState->currentScenario();
	if(!currentScenario)
		return;

	// Helper: add a permanent bonus to the human player
	auto addHumanBonus = [&](PlayerState & ps, BonusType type, int val, BonusSubtypeID subtype = {}, BonusValueType valType = BonusValueType::ADDITIVE_VALUE) {
		auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
			BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
		b->valType = valType;
		ps.addNewBonus(b);
	};

	// Helper: iterate human players
	auto forEachHuman = [&](std::function<void(PlayerColor, PlayerState &)> fn) {
		for(auto & [color, ps] : gameState->players)
			if(ps.isHuman())
				fn(color, ps);
	};

	// Helper: iterate human heroes (mutable)
	auto forEachHumanHero = [&](std::function<void(CGHeroInstance *)> fn) {
		for(auto & [color, ps] : gameState->players)
		{
			if(!ps.isHuman()) continue;
			for(auto * hero : ps.getHeroes())
				fn(const_cast<CGHeroInstance *>(hero));
		}
	};

	// Helper: ban spell schools (keep only the allowed one)
	auto banSpellSchoolsExcept = [&](SpellSchool allowed) {
		std::set<SpellSchool> bannedSchools;
		if(allowed != SpellSchool::FIRE)  bannedSchools.insert(SpellSchool::FIRE);
		if(allowed != SpellSchool::AIR)   bannedSchools.insert(SpellSchool::AIR);
		if(allowed != SpellSchool::WATER) bannedSchools.insert(SpellSchool::WATER);
		if(allowed != SpellSchool::EARTH) bannedSchools.insert(SpellSchool::EARTH);

		auto isBanned = [&](SpellID spell) -> bool {
			const auto * s = spell.toSpell();
			if(!s) return false;
			for(const auto & school : bannedSchools)
				if(s->hasSchool(school)) return true;
			return false;
		};

		vstd::erase_if(gameState->map->allowedSpells, isBanned);
		forEachHumanHero([&](CGHeroInstance * hero) {
			std::vector<SpellID> toRemove;
			for(const auto & sid : hero->getSpellsInSpellbook())
				if(isBanned(sid)) toRemove.push_back(sid);
			for(const auto & sid : toRemove)
				hero->removeSpellFromSpellbook(sid);
		});

		for(auto & town : gameState->map->getObjects<CGTownInstance>())
		{
			for(auto & levelSpells : town->spells)
				vstd::erase_if(levelSpells, isBanned);
		}
	};

	switch(rule)
	{
		case RoguelikeBuiltInRuleType::FIXED_INCOME_4000:
		{
			// Handled at runtime in NewTurnProcessor::generatePlayerIncome
			logGlobal->info("  FIXED_INCOME_4000: will be enforced at runtime in NewTurnProcessor");
			break;
		}

		case RoguelikeBuiltInRuleType::THIRD_MOVEMENT_DIMENSION_DOOR:
		{
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::MOVEMENT, -67,
					BonusSubtypeID(BonusCustomSubtype::heroMovementLand), BonusValueType::PERCENT_TO_ALL);
			});
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				hero->addSpellToSpellbook(SpellID(8)); // Dimension Door
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::MYSTICISM)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::MYSTICISM), 1, ChangeValueMode::ABSOLUTE);
			});
			logGlobal->info("  THIRD_MOVEMENT_DIMENSION_DOOR: movement -67%%, all heroes get Dimension Door + Basic Mysticism");
			break;
		}

		case RoguelikeBuiltInRuleType::DOUBLE_INCOME_NO_EARLY_GROWTH:
		{
			// Income doubling handled at runtime. Growth zero for first 2 weeks handled at runtime.
			logGlobal->info("  DOUBLE_INCOME_NO_EARLY_GROWTH: will be enforced at runtime");
			break;
		}

		case RoguelikeBuiltInRuleType::FLY_SPELL_LATE_NO_GROWTH:
		{
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				hero->addSpellToSpellbook(SpellID(6)); // Fly
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::AIR_MAGIC)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::AIR_MAGIC), 1, ChangeValueMode::ABSOLUTE);
			});
			logGlobal->info("  FLY_SPELL_LATE_NO_GROWTH: all heroes get Fly + Basic Air Magic; growth 0 after day 14");
			break;
		}

		case RoguelikeBuiltInRuleType::HERO_CAP_2_EXTRA_HERO:
		{
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::LEARNING)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::LEARNING), 1, ChangeValueMode::ABSOLUTE);
			});
			logGlobal->info("  HERO_CAP_2_EXTRA_HERO: hero cap 2, Basic Learning, extra hero placed earlier in init");
			break;
		}

		case RoguelikeBuiltInRuleType::ATK_DEF_DOUBLED_SP_KN_HALVED:
		{
			// ATK/DEF: double all accumulated campaign primary skill bonuses
			// (persistent from previous stages + current stage selections)
			int accATK = 0, accDEF = 0;
			auto allBonuses = campState->getPersistentBonuses();
			if(currentScenario.has_value())
			{
				auto scenarioBonuses = campState->getBonuses(*currentScenario);
				allBonuses.insert(allBonuses.end(), scenarioBonuses.begin(), scenarioBonuses.end());
			}
			for(const auto & pb : allBonuses)
			{
				if(pb.getType() == CampaignBonusType::PRIMARY_SKILL)
				{
					const auto & vals = pb.getValue<CampaignBonusPrimarySkill>().amounts;
					accATK += vals[0];
					accDEF += vals[1];
				}
			}
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(accATK > 0)
					hero->addNewBonus(std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
						BonusSource::CAMPAIGN_BONUS, accATK, BonusSourceID(*currentScenario), BonusSubtypeID(PrimarySkill::ATTACK)));
				if(accDEF > 0)
					hero->addNewBonus(std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
						BonusSource::CAMPAIGN_BONUS, accDEF, BonusSourceID(*currentScenario), BonusSubtypeID(PrimarySkill::DEFENSE)));
			});
			// SP/KN: halve entire stat as before
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::PRIMARY_SKILL, -50,
					BonusSubtypeID(PrimarySkill::SPELL_POWER), BonusValueType::PERCENT_TO_ALL);
				addHumanBonus(ps, BonusType::PRIMARY_SKILL, -50,
					BonusSubtypeID(PrimarySkill::KNOWLEDGE), BonusValueType::PERCENT_TO_ALL);
			});
			logGlobal->info("  ATK_DEF_DOUBLED_SP_KN_HALVED: ATK +%d / DEF +%d (campaign bonuses doubled), SP/KN -50%%", accATK, accDEF);
			break;
		}

		case RoguelikeBuiltInRuleType::OBELISK_SIGHT_MOVEMENT_CAP:
		{
			forEachHuman([&](PlayerColor color, PlayerState & ps) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::MOVEMENT,
					BonusSource::CAMPAIGN_BONUS, 1500, BonusSourceID(*currentScenario),
					BonusSubtypeID(BonusCustomSubtype::heroMovementLand));
				b->valType = BonusValueType::INDEPENDENT_MIN;
				ps.addNewBonus(b);
			});
			// Fog reveal is deferred to initRoguelikeStageVision (fogOfWarMap not yet allocated here)
			logGlobal->info("  OBELISK_SIGHT_MOVEMENT_CAP: movement capped at 1500, obelisk reveal deferred");
			break;
		}

		case RoguelikeBuiltInRuleType::FIRE_MAGIC_ONLY:
		{
			banSpellSchoolsExcept(SpellSchool::FIRE);
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				gameState->giveHeroArtifact(hero, ArtifactID(86)); // Tome of Fire Magic
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::FIRE_MAGIC)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::FIRE_MAGIC), 1, ChangeValueMode::ABSOLUTE);
				hero->addNewBonus(std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario), BonusSubtypeID(PrimarySkill::KNOWLEDGE)));
			});
			logGlobal->info("  FIRE_MAGIC_ONLY: other magic schools banned, heroes get Basic Fire Magic + Tome of Fire + Knowledge +2");
			break;
		}

		case RoguelikeBuiltInRuleType::WATER_MAGIC_ONLY:
		{
			banSpellSchoolsExcept(SpellSchool::WATER);
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				gameState->giveHeroArtifact(hero, ArtifactID(88)); // Tome of Water Magic
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::WATER_MAGIC)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::WATER_MAGIC), 1, ChangeValueMode::ABSOLUTE);
				hero->addNewBonus(std::make_shared<Bonus>(BonusDuration::PERMANENT, BonusType::PRIMARY_SKILL,
					BonusSource::CAMPAIGN_BONUS, 2, BonusSourceID(*currentScenario), BonusSubtypeID(PrimarySkill::KNOWLEDGE)));
			});
			logGlobal->info("  WATER_MAGIC_ONLY: other magic schools banned, heroes get Basic Water Magic + Tome of Water + Knowledge +2");
			break;
		}

		case RoguelikeBuiltInRuleType::QUARTER_GOLD_MINE_BONUS:
		{
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				ps.resources[EGameResID::GOLD] = std::max(0, ps.resources[EGameResID::GOLD] / 4);
			});
			logGlobal->info("  QUARTER_GOLD_MINE_BONUS: gold quartered, mine capture bonus at runtime");
			break;
		}

		case RoguelikeBuiltInRuleType::HALF_MOVEMENT_BATTLE_BONUS:
		{
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::MOVEMENT, -50,
					BonusSubtypeID(BonusCustomSubtype::heroMovementLand), BonusValueType::PERCENT_TO_ALL);
			});
			logGlobal->info("  HALF_MOVEMENT_BATTLE_BONUS: movement -50%%, battle bonus at runtime");
			break;
		}

		case RoguelikeBuiltInRuleType::AIR_EARTH_MAGIC_DOUBLE_DAMAGE:
		{
			CRandomGenerator tomeRng(currentScenario->getNum() * 7777);
			const ArtifactID tomeId = tomeRng.nextInt(0, 1) == 0 ? ArtifactID(87) : ArtifactID(89); // Tome of Air / Tome of Earth
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::AIR_MAGIC)) < 2)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::AIR_MAGIC), 2, ChangeValueMode::ABSOLUTE);
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::EARTH_MAGIC)) < 2)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::EARTH_MAGIC), 2, ChangeValueMode::ABSOLUTE);
				gameState->giveHeroArtifact(hero, tomeId);
			});
			logGlobal->info("  AIR_EARTH_MAGIC_DOUBLE_DAMAGE: Adv Air+Earth, Tome %d, own troops take 50%% more damage (runtime)",
				tomeId.getNum());
			break;
		}

		case RoguelikeBuiltInRuleType::BUILDING_COST_RECRUITMENT:
		{
			logGlobal->info("  BUILDING_COST_RECRUITMENT: cheaper recruitment with fewer buildings (runtime)");
			break;
		}

		case RoguelikeBuiltInRuleType::BARRACKS_ONLY:
		{
			for(auto & [color, ps] : gameState->players)
			{
				if(!ps.isHuman()) continue;
				for(auto * town : ps.getTowns())
				{
					auto * mutableTown = const_cast<CGTownInstance *>(town);
					const auto & allBuildings = town->getTown()->buildings;

					std::set<BuildingID> allowed;
					allowed.insert(BuildingID::VILLAGE_HALL);
					allowed.insert(BuildingID::FORT);

					for(const auto & [bid, building] : allBuildings)
					{
						if(bid.isDwelling())
							allowed.insert(bid);
						if(building->upgrade != BuildingID::NONE && building->upgrade.isDwelling())
							allowed.insert(bid);
					}

					std::function<void(BuildingID)> addPrereqs = [&](BuildingID bid)
					{
						auto it = allBuildings.find(bid);
						if(it == allBuildings.end())
							return;
						const auto * bld = it->second.get();
						if(!bld)
							return;
						if(bld->upgrade != BuildingID::NONE && !allowed.count(bld->upgrade))
						{
							allowed.insert(bld->upgrade);
							addPrereqs(bld->upgrade);
						}
						bld->requirements.test([&](const BuildingID & req) {
							if(!allowed.count(req))
							{
								allowed.insert(req);
								addPrereqs(req);
							}
							return true;
						});
					};

					auto snapshot = allowed;
					for(const auto & bid : snapshot)
						addPrereqs(bid);

					for(const auto & [bid, building] : allBuildings)
					{
						if(!allowed.count(bid))
							mutableTown->forbiddenBuildings.insert(bid);
					}
				}
				addHumanBonus(ps, BonusType::CREATURE_GROWTH, 50, {}, BonusValueType::PERCENT_TO_ALL);
			}
			logGlobal->info("  BARRACKS_ONLY: non-dwelling buildings forbidden, creature growth +50%%");
			break;
		}

		case RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS:
		{
			logGlobal->info("  DOMINANCE_LIVES_NO_WALLS: dominance +1 life, walls disabled (runtime)");
			break;
		}

		case RoguelikeBuiltInRuleType::SINGLE_SLOT_DOUBLE_GROWTH:
		{
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(hero->stacksCount() <= 1)
					return;
				SlotID bestSlot;
				int64_t bestValue = -1;
				for(const auto & [slot, stack] : hero->stacks)
				{
					int64_t val = static_cast<int64_t>(stack->getCount()) * stack->getCreatureID().toCreature()->getAIValue();
					if(val > bestValue) { bestValue = val; bestSlot = slot; }
				}
				CreatureID bestCre = hero->stacks.at(bestSlot)->getCreatureID();
				int bestCount = hero->stacks.at(bestSlot)->getCount();
				for(const auto & [slot, stack] : hero->stacks)
				{
					if(slot != bestSlot && stack->getCreatureID() == bestCre)
						bestCount += stack->getCount();
				}
				hero->clearSlots();
				hero->addToSlot(SlotID(0), bestCre, bestCount);
			});
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::PRIMARY_SKILL, 50,
					BonusSubtypeID(PrimarySkill::ATTACK), BonusValueType::PERCENT_TO_ALL);
				addHumanBonus(ps, BonusType::PRIMARY_SKILL, 50,
					BonusSubtypeID(PrimarySkill::DEFENSE), BonusValueType::PERCENT_TO_ALL);
				addHumanBonus(ps, BonusType::PERCENTAGE_DAMAGE_BOOST, 50,
					BonusSubtypeID(BonusCustomSubtype::damageTypeMelee));
				addHumanBonus(ps, BonusType::PERCENTAGE_DAMAGE_BOOST, 50,
					BonusSubtypeID(BonusCustomSubtype::damageTypeRanged));
				addHumanBonus(ps, BonusType::STACK_HEALTH, 50, {}, BonusValueType::PERCENT_TO_ALL);
			});
			logGlobal->info("  SINGLE_SLOT_DOUBLE_GROWTH: army consolidated to 1 slot, +50%% growth/stats in NewTurnProcessor");
			break;
		}

		case RoguelikeBuiltInRuleType::PORTAL_ARMY_LOSS_TOWN_PORTAL:
		{
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(!hero->hasSpellbook())
					gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
				hero->addSpellToSpellbook(SpellID(9)); // Town Portal
				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::EARTH_MAGIC)) == 0)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::EARTH_MAGIC), 1, ChangeValueMode::ABSOLUTE);
			});
			logGlobal->info("  PORTAL_ARMY_LOSS_TOWN_PORTAL: heroes get Town Portal + Basic Earth Magic, portal loss at runtime");
			break;
		}

		case RoguelikeBuiltInRuleType::AUTO_CAPTURE_ZONE_MINES:
		{
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				static constexpr std::array<EGameResID, 6> nonGoldRes = {
					EGameResID::WOOD, EGameResID::ORE, EGameResID::MERCURY,
					EGameResID::SULFUR, EGameResID::CRYSTAL, EGameResID::GEMS
				};
				for(auto resType : nonGoldRes)
					ps.resources[resType] = 0;
			});
			for(auto & [color, ps] : gameState->players)
			{
				if(!ps.isHuman()) continue;
				const CGTownInstance * startTown = nullptr;
				for(auto * town : ps.getTowns())
				{
					if(!startTown) startTown = town;
				}
				if(!startTown) continue;
				int3 townPos = startTown->visitablePos();
				for(auto & obj : gameState->map->objects)
				{
					if(!obj) continue;
					auto * mine = dynamic_cast<CGMine *>(obj.get());
				if(!mine || mine->tempOwner == color) continue;
				if(mine->visitablePos().z != townPos.z) continue;
				int dist = townPos.dist2d(mine->visitablePos());
				if(dist <= 15)
					{
						PlayerColor oldOwner = mine->tempOwner;
						if(oldOwner.isValidPlayer() && gameState->players.count(oldOwner))
							gameState->players.at(oldOwner).removeOwnedObject(mine);
						mine->tempOwner = color;
						ps.addOwnedObject(mine);
						logGlobal->info("  AUTO_CAPTURE_ZONE_MINES: captured mine at %s (res=%d)",
							mine->visitablePos().toString(), mine->producedResource.getNum());
					}
				}
			}
			logGlobal->info("  AUTO_CAPTURE_ZONE_MINES: resources zeroed, starting mines captured");
			break;
		}

		case RoguelikeBuiltInRuleType::NEUTRAL_BLESSED_DOUBLE_HP:
		{
			for(auto & obj : gameState->map->objects)
			{
				if(!obj) continue;
				auto * creature = dynamic_cast<CGCreature *>(obj.get());
				if(!creature) continue;

			for(auto & [slot, stack] : creature->stacks)
			{
				const CCreature * cre = stack->getCreatureID().toCreature();
				if(!cre) continue;
				FactionID faction = cre->getFactionID();
				const auto * factionObj = (*LIBRARY->townh)[faction];
				if(factionObj && factionObj->town)
				{
					const auto & townCreatures = factionObj->town->creatures;
					for(int lvl = 0; lvl < static_cast<int>(townCreatures.size()); ++lvl)
					{
						if(vstd::contains(townCreatures[lvl], cre->getId()))
						{
							int nextLvl = lvl + 1;
							if(nextLvl < static_cast<int>(townCreatures.size()) && !townCreatures[nextLvl].empty())
								stack->setType(townCreatures[nextLvl][0]);
							break;
						}
					}
				}
			}

			if(!creature->stacks.empty())
				creature->subID = MapObjectSubID(creature->stacks.begin()->second->getCreatureID().getNum());

			auto addPrayer = [&](BonusType type, int val, BonusSubtypeID sub = {}) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::SPELL_EFFECT, val, BonusSourceID(SpellID(SpellID::PRAYER)), sub);
				b->turnsRemain = 999;
				creature->addNewBonus(b);
			};
			addPrayer(BonusType::PRIMARY_SKILL, 4, BonusSubtypeID(PrimarySkill::ATTACK));
			addPrayer(BonusType::PRIMARY_SKILL, 4, BonusSubtypeID(PrimarySkill::DEFENSE));
			addPrayer(BonusType::STACKS_SPEED, 4);

			auto addCB = [&](BonusType type, int val, BonusSubtypeID sub = {}, BonusValueType vt = BonusValueType::ADDITIVE_VALUE) {
				auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
					BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), sub);
				b->valType = vt;
				creature->addNewBonus(b);
			};
			addCB(BonusType::MORALE, 1);
			addCB(BonusType::LUCK, 1);
			}
			logGlobal->info("  NEUTRAL_BLESSED_DOUBLE_HP: neutrals buffed with prayer+tier+1");
			break;
		}

		case RoguelikeBuiltInRuleType::DOUBLE_SPELL_HALF_CREATURE_DMG:
		{
			static constexpr std::array<int, 4> SPELL_ORBS = {79, 80, 81, 82}; // Air, Earth, Fire, Water
			CRandomGenerator orbRng(currentScenario->getNum() * 8888);
			const ArtifactID orbId(SPELL_ORBS[orbRng.nextInt(0, 3)]);
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::SPELL_DAMAGE, 80,
					BonusSubtypeID(SpellSchool::ANY));
				addHumanBonus(ps, BonusType::PERCENTAGE_DAMAGE_BOOST, -50,
					BonusSubtypeID(BonusCustomSubtype::damageTypeMelee));
				addHumanBonus(ps, BonusType::PERCENTAGE_DAMAGE_BOOST, -50,
					BonusSubtypeID(BonusCustomSubtype::damageTypeRanged));
			});
			forEachHumanHero([&](CGHeroInstance * hero) {
				gameState->giveHeroArtifact(hero, orbId);
			});
			logGlobal->info("  DOUBLE_SPELL_HALF_CREATURE_DMG: spell +80%%, creature -50%%, orb %d", orbId.getNum());
			break;
		}

		case RoguelikeBuiltInRuleType::TOWN_COUNT_GROWTH_SCALING:
		{
			// -50% base + 30% per town is computed entirely in NewTurnProcessor
			// to avoid double-dipping with the bonus system
			logGlobal->info("  TOWN_COUNT_GROWTH_SCALING: growth scaling handled entirely at runtime in NewTurnProcessor");
			break;
		}

		case RoguelikeBuiltInRuleType::NO_RANGED_SPEED_BONUS:
		{
			const FactionID faction = campState->getLockedFaction();
			forEachHumanHero([&](CGHeroInstance * hero) {
				std::vector<SlotID> toRemove;
				for(const auto & [slot, stack] : hero->stacks)
				{
					if(stack->hasBonusOfType(BonusType::SHOOTER))
						toRemove.push_back(slot);
				}
				for(auto slot : toRemove)
					hero->eraseStack(slot);

				if(hero->stacks.empty() && faction.isValid())
				{
					const auto * fac = faction.toFaction();
					if(fac && fac->town)
					{
						CreatureID fallback = CreatureID::NONE;
						int fallbackLevel = 999;
						for(const auto & tierList : fac->town->creatures)
						{
							for(const auto & cid : tierList)
							{
								const auto * cr = cid.toCreature();
								if(cr && !cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER)
									&& cr->getLevel() < fallbackLevel)
								{
									fallback = cid;
									fallbackLevel = cr->getLevel();
								}
							}
						}
						if(fallback != CreatureID::NONE)
						{
							hero->addToSlot(SlotID(0), fallback, 1);
							logGlobal->info("  NO_RANGED_SPEED_BONUS: hero had no melee units, added 1x %s as fallback",
								fallback.toCreature()->getNameSingularTranslated());
						}
					}
				}
			});
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::STACKS_SPEED, 2);
				addHumanBonus(ps, BonusType::BLOCKS_RETALIATION, 0);
			});
			logGlobal->info("  NO_RANGED_SPEED_BONUS: ranged creatures removed, speed +2, blocks retaliation");
			break;
		}

		case RoguelikeBuiltInRuleType::RANGED_ONLY_ARCHERY:
		{
			const FactionID faction = campState->getLockedFaction();
			forEachHumanHero([&](CGHeroInstance * hero) {
				std::vector<SlotID> toRemove;
				for(const auto & [slot, stack] : hero->stacks)
				{
					if(!stack->hasBonusOfType(BonusType::SHOOTER))
						toRemove.push_back(slot);
				}
				for(auto slot : toRemove)
					hero->eraseStack(slot);

				if(hero->stacks.empty() && faction.isValid())
				{
					const auto * fac = faction.toFaction();
					if(fac && fac->town)
					{
						CreatureID fallback = CreatureID::NONE;
						int fallbackLevel = 999;
						for(const auto & tierList : fac->town->creatures)
						{
							for(const auto & cid : tierList)
							{
								const auto * cr = cid.toCreature();
								if(cr && cr->getBonusBearer()->hasBonusOfType(BonusType::SHOOTER)
									&& cr->getLevel() < fallbackLevel)
								{
									fallback = cid;
									fallbackLevel = cr->getLevel();
								}
							}
						}
						if(fallback != CreatureID::NONE)
						{
							hero->addToSlot(SlotID(0), fallback, 1);
							logGlobal->info("  RANGED_ONLY_ARCHERY: hero had no ranged units, added 1x %s as fallback",
								fallback.toCreature()->getNameSingularTranslated());
						}
					}
				}

				if(hero->getSecSkillLevel(SecondarySkill(SecondarySkill::ARCHERY)) < 1)
					hero->setSecSkillLevel(SecondarySkill(SecondarySkill::ARCHERY), 1, ChangeValueMode::ABSOLUTE);
				gameState->giveHeroArtifact(hero, ArtifactID(91)); // Golden Bow
			});
			logGlobal->info("  RANGED_ONLY_ARCHERY: non-ranged removed, heroes get Basic Archery + Golden Bow");
			break;
		}

		case RoguelikeBuiltInRuleType::AZURE_DRAGON_ONLY:
		{
			int dragonCount = 1;
			// Persistent MONSTER bonuses already include baked-in DOUBLE_CREATURE_STACK effects.
			for(const auto & pb : campState->getPersistentBonuses())
			{
				if(pb.getType() == CampaignBonusType::MONSTER)
				{
					const auto & m = pb.getValue<CampaignBonusCreatures>();
					if(m.creature == CreatureID::AZURE_DRAGON)
						dragonCount += m.amount;
				}
			}
			// Current-stage DOUBLE_CREATURE_STACK hasn't been baked yet — apply it now.
			if(currentScenario.has_value())
			{
				for(const auto & sb : campState->getBonuses(*currentScenario))
				{
					if(sb.getType() == CampaignBonusType::MONSTER)
					{
						const auto & m = sb.getValue<CampaignBonusCreatures>();
						if(m.creature == CreatureID::AZURE_DRAGON)
							dragonCount += m.amount;
					}
					if(sb.getType() == CampaignBonusType::DOUBLE_CREATURE_STACK)
					{
						const auto & dbl = sb.getValue<CampaignBonusDoubleCreatureStack>();
						if(dbl.creature == CreatureID::AZURE_DRAGON)
							dragonCount *= 2;
					}
				}
			}
			const HeroTypeID extraHeroType = gameState->roguelikeExtraHeroType;
			forEachHumanHero([&](CGHeroInstance * hero) {
				if(extraHeroType != HeroTypeID::NONE && hero->getHeroTypeID() == extraHeroType)
				{
					logGlobal->info("  AZURE_DRAGON_ONLY: skipping extra hero %s", hero->getNameTranslated());
					return;
				}
				hero->clearSlots();
				hero->addToSlot(SlotID(0), CreatureID::AZURE_DRAGON, dragonCount);
				logGlobal->info("  AZURE_DRAGON_ONLY: main hero %s gets %d Azure Dragon(s)",
					hero->getNameTranslated(), dragonCount);
			});
			break;
		}

		case RoguelikeBuiltInRuleType::NO_DWELLING_PREREQUISITES:
		{
			// Prerequisite bypass is handled in canBuildStructure() and buildBonus().
			logGlobal->info("  NO_DWELLING_PREREQUISITES: dwelling prereqs bypassed");
			break;
		}

		case RoguelikeBuiltInRuleType::STARTING_TIER7_DWELLING:
		{
			constexpr int T7_LEVEL = 6;
			for(auto & [color, ps] : gameState->players)
			{
				if(!ps.isHuman()) continue;
				for(auto * town : ps.getTowns())
				{
					BuildingID t7Dwell(BuildingIDBase::DWELL_LVL_7);
					if(town->getTown()->buildings.count(t7Dwell) && !town->hasBuilt(t7Dwell))
					{
						town->addBuilding(t7Dwell);

						if(T7_LEVEL < static_cast<int>(town->creatures.size())
						   && T7_LEVEL < static_cast<int>(town->getTown()->creatures.size())
						   && town->creatures[T7_LEVEL].second.empty())
						{
							BuildingID bid = BuildingID(BuildingID::getDwellingFromLevel(T7_LEVEL, 0));
							int upgradeNum = 0;
							for(; town->getTown()->buildings.count(bid); upgradeNum++, BuildingID::advanceDwelling(bid))
							{
								if(town->hasBuilt(bid) && static_cast<int>(town->getTown()->creatures.at(T7_LEVEL).size()) > upgradeNum)
									town->creatures[T7_LEVEL].second.push_back(town->getTown()->creatures[T7_LEVEL][upgradeNum]);
							}
						}

						town->recreateBuildingsBonuses();
						logGlobal->info("  STARTING_TIER7_DWELLING: pre-built T7 dwelling in %s, creatures available: %d",
							town->getNameTranslated(), static_cast<int>(town->creatures[T7_LEVEL].second.size()));
					}
				}
			}
			break;
		}

		case RoguelikeBuiltInRuleType::HERO_EXP_BONUS_30:
		{
			forEachHuman([&](PlayerColor, PlayerState & ps) {
				addHumanBonus(ps, BonusType::HERO_EXPERIENCE_GAIN_PERCENT, 30);
			});
			logGlobal->info("  HERO_EXP_BONUS_30: all human heroes gain +30%% experience");
			break;
		}

		default:
			break;
	}
}

// --- Boss stat tables (tune these to adjust balance) ---
// SHADOW_LORD: front-loaded — massive start, barely grows
static constexpr std::array<int, 4> SHADOW_PRIMARIES = {30, 30, 20, 20};
static constexpr int SHADOW_ARMY_MULT = 8;
static constexpr int SHADOW_ARTIFACT_COUNT = 10;
static constexpr int SHADOW_MOVE_BONUS = 800;

// COUNCIL_OF_LORDS: moderate per-AI (5 of them, allied, full vision)
static constexpr std::array<int, 4> COUNCIL_PRIMARIES = {8, 8, 6, 6};
static constexpr int COUNCIL_ARMY_MULT_NUM = 5;
static constexpr int COUNCIL_ARMY_MULT_DEN = 2;
static constexpr int COUNCIL_ARTIFACT_COUNT = 3;

// DARK_MIRROR: mirrors the player's build at amplified strength
static constexpr int MIRROR_STAT_MULT_NUM  = 5;
static constexpr int MIRROR_STAT_MULT_DEN  = 2;
static constexpr int MIRROR_ARMY_MULT_NUM  = 5;
static constexpr int MIRROR_ARMY_MULT_DEN  = 2;
static constexpr int MIRROR_ARTIFACT_COUNT = 5;

// DRAGON_SIEGE: AI stays in fortress, grows massively over time
static constexpr std::array<int, 4> SIEGE_PRIMARIES = {12, 12, 8, 8};
static constexpr int SIEGE_ARTIFACT_COUNT = 4;
static constexpr std::array<std::pair<int, int>, 3> SIEGE_GARRISON_TIERS = {{{4, 30}, {5, 18}, {6, 8}}};
static constexpr int SIEGE_DAILY_GOLD = 5000;
static constexpr int SIEGE_DAILY_WOOD = 5;
static constexpr int SIEGE_DAILY_ORE = 5;
static constexpr int SIEGE_DAILY_RARE = 3;

void CGameStateCampaign::applyRoguelikeBossBuffs()
{
	const auto * campState = gameState->scenarioOps->campState.get();
	if(!campState || !campState->isRoguelikeCampaign())
		return;

	const auto currentScenario = campState->currentScenario();
	if(!currentScenario || !CampaignState::isBossStage(*currentScenario))
		return;

	logGlobal->info("Applying roguelike boss buffs: %s", getBossDisplayName(campState->getRoguelikeBossType()));

	auto addAIBonusForPlayer = [&](PlayerState & playerState, BonusType type, int val, BonusSubtypeID subtype = {})
	{
		auto b = std::make_shared<Bonus>(BonusDuration::PERMANENT, type,
			BonusSource::CAMPAIGN_BONUS, val, BonusSourceID(*currentScenario), subtype);
		playerState.addNewBonus(b);
	};

	auto applyPrimariesToAI = [&](PlayerState & playerState, const std::array<int, 4> & stats)
	{
		static const PrimarySkill skills[] = {PrimarySkill::ATTACK, PrimarySkill::DEFENSE, PrimarySkill::SPELL_POWER, PrimarySkill::KNOWLEDGE};
		for(int i = 0; i < 4; ++i)
		{
			if(stats[i] > 0)
				addAIBonusForPlayer(playerState, BonusType::PRIMARY_SKILL, stats[i], BonusSubtypeID(skills[i]));
		}
	};

	auto multiplyArmyStacks = [](CGHeroInstance * hero, int num, int den)
	{
		for(const auto & [slot, stack] : hero->stacks)
		{
			int newCount = stack->getCount() * num / den;
			hero->setStackCount(slot, std::max(1, newCount));
		}
	};

	auto giveRandomArtifacts = [&](CGHeroInstance * hero, int count, PlayerColor ownerColor)
	{
		std::vector<ArtifactID> pool;
		for(const auto & aid : gameState->map->allowedArtifact)
		{
			const auto * art = aid.toArtifact();
			if(art && art->aClass != EArtifactClass::ART_SPECIAL)
				pool.push_back(aid);
		}
		for(int i = 0; i < count && !pool.empty(); ++i)
		{
			CRandomGenerator rng(currentScenario->getNum() * 1000 + ownerColor.getNum() * 100 + i);
			auto pick = pool[rng.nextInt(0, static_cast<int>(pool.size()) - 1)];
			gameState->giveHeroArtifact(hero, pick);
		}
	};

	auto giveFullSpellbook = [&](CGHeroInstance * hero)
	{
		if(!hero->hasSpellbook())
			gameState->giveHeroArtifact(hero, ArtifactID::SPELLBOOK);
		for(const auto & sid : gameState->map->allowedSpells)
			hero->addSpellToSpellbook(sid);
	};

	const auto bossType = campState->getRoguelikeBossType();

	for(auto & [color, playerState] : gameState->players)
	{
		if(playerState.isHuman())
			continue;

		switch(bossType)
		{
			case RoguelikeBossType::SHADOW_LORD:
			{
				applyPrimariesToAI(playerState, SHADOW_PRIMARIES);
				addAIBonusForPlayer(playerState, BonusType::MOVEMENT, SHADOW_MOVE_BONUS,
					BonusSubtypeID(BonusCustomSubtype::heroMovementLand));

				for(auto * hero : playerState.getHeroes())
				{
					auto * h = const_cast<CGHeroInstance *>(hero);
					multiplyArmyStacks(h, SHADOW_ARMY_MULT, 1);
					giveRandomArtifacts(h, SHADOW_ARTIFACT_COUNT, color);
					giveFullSpellbook(h);
				}
				break;
			}
			case RoguelikeBossType::COUNCIL_OF_LORDS:
			{
				applyPrimariesToAI(playerState, COUNCIL_PRIMARIES);

				for(auto * hero : playerState.getHeroes())
				{
					auto * h = const_cast<CGHeroInstance *>(hero);
					multiplyArmyStacks(h, COUNCIL_ARMY_MULT_NUM, COUNCIL_ARMY_MULT_DEN);
					giveRandomArtifacts(h, COUNCIL_ARTIFACT_COUNT, color);
				}
				break;
			}
			case RoguelikeBossType::DARK_MIRROR:
			{
				const auto & bonuses = campState->getPersistentBonuses();

				std::array<int, 4> playerPrimSkills = {0, 0, 0, 0};
				for(const auto & b : bonuses)
				{
					if(b.getType() != CampaignBonusType::PRIMARY_SKILL)
						continue;
					const auto & psk = b.getValue<CampaignBonusPrimarySkill>();
					for(int i = 0; i < 4; ++i)
						playerPrimSkills[i] += psk.amounts[i];
				}

				std::array<int, 4> mirrorStats;
				for(int i = 0; i < 4; ++i)
					mirrorStats[i] = playerPrimSkills[i] * MIRROR_STAT_MULT_NUM / MIRROR_STAT_MULT_DEN;
				applyPrimariesToAI(playerState, mirrorStats);

				std::vector<SpellID> playerSpells;
				for(const auto & b : bonuses)
				{
					if(b.getType() != CampaignBonusType::SPELL)
						continue;
					const auto & sp = b.getValue<CampaignBonusSpell>();
					playerSpells.push_back(sp.spell);
					if(sp.spell2 != SpellID::NONE)
						playerSpells.push_back(sp.spell2);
				}

				const auto lockedHero = campState->getLockedHero();
				for(auto * hero : playerState.getHeroes())
				{
					auto * h = const_cast<CGHeroInstance *>(hero);

					if(campState->hasFixedHeroArmy(lockedHero))
					{
						const auto & fixedArmy = campState->getFixedHeroArmy(lockedHero);
						h->clearSlots();
						int slot = 0;
						for(const auto & [creId, count] : fixedArmy)
						{
					int mirrorCount = std::max(1, count * MIRROR_ARMY_MULT_NUM / MIRROR_ARMY_MULT_DEN);
						h->putStack(SlotID(slot++),
							std::make_unique<CStackInstance>(gameState, creId, mirrorCount));
						}
					}
				else
				{
					multiplyArmyStacks(h, MIRROR_ARMY_MULT_NUM, MIRROR_ARMY_MULT_DEN);
				}

				if(!h->hasSpellbook())
					gameState->giveHeroArtifact(h, ArtifactID::SPELLBOOK);
				for(const auto & sid : playerSpells)
					h->addSpellToSpellbook(sid);

				giveRandomArtifacts(h, MIRROR_ARTIFACT_COUNT, color);
			}
			break;
			}
			case RoguelikeBossType::CRUCIBLE:
				break;
			case RoguelikeBossType::DRAGON_SIEGE:
			{
				applyPrimariesToAI(playerState, SIEGE_PRIMARIES);

				addAIBonusForPlayer(playerState, BonusType::MOVEMENT, -5000,
					BonusSubtypeID(BonusCustomSubtype::heroMovementLand));

				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_GOLD,
					BonusSubtypeID(GameResID(GameResIDBase::GOLD)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_WOOD,
					BonusSubtypeID(GameResID(GameResIDBase::WOOD)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_ORE,
					BonusSubtypeID(GameResID(GameResIDBase::ORE)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_RARE,
					BonusSubtypeID(GameResID(GameResIDBase::MERCURY)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_RARE,
					BonusSubtypeID(GameResID(GameResIDBase::SULFUR)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_RARE,
					BonusSubtypeID(GameResID(GameResIDBase::CRYSTAL)));
				addAIBonusForPlayer(playerState, BonusType::RESOURCES_CONSTANT_BOOST, SIEGE_DAILY_RARE,
					BonusSubtypeID(GameResID(GameResIDBase::GEMS)));

				for(auto * hero : playerState.getHeroes())
				{
					auto * h = const_cast<CGHeroInstance *>(hero);
					giveRandomArtifacts(h, SIEGE_ARTIFACT_COUNT, color);
				}

				auto towns = playerState.getTowns();
				for(const auto * town : towns)
				{
					auto * mutableTown = const_cast<CGTownInstance *>(town);
					const auto * faction = town->getTown();

					for(const auto & [buildingID, building] : faction->buildings)
					{
						if(building->mode == CBuilding::BUILD_NORMAL ||
						   building->mode == CBuilding::BUILD_AUTO)
							mutableTown->addBuilding(buildingID);
					}

					int slotIdx = 0;
					for(const auto & [tier, count] : SIEGE_GARRISON_TIERS)
					{
						if(tier >= static_cast<int>(faction->creatures.size()))
							continue;
						if(faction->creatures[tier].empty())
							continue;
						CreatureID cre = faction->creatures[tier].front();
						if(faction->creatures[tier].size() > 1)
							cre = faction->creatures[tier].back();
						mutableTown->putStack(SlotID(slotIdx++),
							std::make_unique<CStackInstance>(gameState, cre, count));
					}

					logGlobal->info("  DRAGON_SIEGE: fortified AI town %s with full buildings + garrison",
						town->getNameTranslated());
				}
				break;
			}
			default:
				break;
		}
	}
}

VCMI_LIB_NAMESPACE_END
