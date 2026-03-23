/*
 * RoguelikeRulesOverlay.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "RoguelikeRulesOverlay.h"

#include "../GameInstance.h"
#include "../CPlayerInterface.h"
#include "../render/Colors.h"
#include "../widgets/TextControls.h"
#include "../widgets/MiscWidgets.h"
#include "../widgets/GraphicalPrimitiveCanvas.h"
#include "../windows/InfoWindows.h"

#include "../../lib/StartInfo.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/callback/CCallback.h"

std::string RoguelikeRulesOverlay::getDailyEventShortText() const
{
	auto event = GAME->interface()->cb->getCurrentDailyEvent();
	switch (event)
	{
		case EDailyEventType::NONE: return {};
		case EDailyEventType::HEROES_LOSE_MOVEMENT: return "Event: Paralysis Fog (all heroes lose movement)";
		case EDailyEventType::MARATHON_DAY: return "Event: Asha's Tailwind (all heroes 4000 MP)";
		case EDailyEventType::TERRAIN_PENALTY_DOUBLED: return "Event: Crumbling Roads (terrain penalty x2)";
		case EDailyEventType::MANA_STORM: return "Event: Mana Storm (all mana set to 0)";
		case EDailyEventType::ATK_DEF_RANDOMIZED: return "Event: Chaos Scramble (ATK/DEF randomized 1-10)";
		case EDailyEventType::MIRROR_OF_FATE: return "Event: Mirror of Fate (ATK<>DEF, SP<>KN swapped)";
		case EDailyEventType::MOVEMENT_LOTTERY: return "Event: Wheel of Fortune (half heroes x0, half x2 MP)";
		case EDailyEventType::SPEED_RANDOMIZED: return "Event: Temporal Distortion (creature speed randomized)";
		case EDailyEventType::BLOOD_MOON: return "Event: Blood Moon (all damage x2)";
		case EDailyEventType::GRAVITY_COLLAPSE: return "Event: Gravity Collapse (all creatures fly)";
		case EDailyEventType::SILENCE: return "Event: Arcane Silence (no spells in combat)";
		case EDailyEventType::SPELL_TARGET_CHAOS: return "Event: Wild Magic (50% spell misfire)";
		case EDailyEventType::GOLD_SET_10000: return "Event: Royal Decree (all gold set to 10000)";
		case EDailyEventType::TAX_DAY: return "Event: Tax Day (gold halved)";
		case EDailyEventType::ALL_RESOURCES_PLUS_4: return "Event: Trade Caravan (+4 all resources)";
		case EDailyEventType::WEALTH_REDISTRIBUTION: return "Event: Wealth Redistribution (gold equalized)";
		case EDailyEventType::TREASURE_RAIN: return "Event: Bountiful Earth (income doubled)";
		case EDailyEventType::GOLD_PLUS_50_PERCENT: return "Event: Golden Harvest (gold +50%)";
		case EDailyEventType::PLAGUE_DAY: return "Event: Plague (creature pools halved)";
		case EDailyEventType::FREE_TIER_RECRUITMENT: return "Event: Guild Discount (Tier " + std::to_string(GAME->interface()->cb->getDailyEventParam()) + " free)";
		case EDailyEventType::RECRUITMENT_BAN: return "Event: Sacred Truce (no recruitment today)";
		case EDailyEventType::FREE_BUILDING: return "Event: Master Builders (free building)";
		case EDailyEventType::WALLS_NO_DAMAGE: return "Event: Siege Strike (towers deal 0 dmg)";
		case EDailyEventType::CREATURE_POOL_SURGE: return "Event: Creature Surge (pools +50%)";
		case EDailyEventType::ANGELIC_INVASION: return "Event: Celestial Summons (+2 Angels/Bone Dragons)";
		case EDailyEventType::DIPLOMACY_DAY: return "Event: Day of Peace (all neutrals join free)";
		case EDailyEventType::HERO_TELEPORT: return "Event: Dimensional Rift (1 hero teleported)";
		case EDailyEventType::CHESTS_TO_ARTIFACTS: return "Event: Treasure Transmutation (chests->artifacts)";
		case EDailyEventType::TIER4_MONSTER_SURGE: return "Event: Monster Surge (T4 monsters spawn)";
		case EDailyEventType::EARTHQUAKE: return "Event: Earthquake (map damage)";
		case EDailyEventType::PORTALS_CLOSED: return "Event: Portal Shutdown (no teleportation)";
		case EDailyEventType::MINES_RESET: return "Event: Mine Rebellion (all mines neutralized)";
		case EDailyEventType::ROADBLOCKS: return "Event: Roadblocks (random paths blocked)";
		case EDailyEventType::FW_AI_CEASEFIRE: return "FW Event: Peace Offering (AI ceasefire 8 days)";
		case EDailyEventType::FW_WANDERING_MERCHANT: return "FW Event: Wandering Merchant (2000g for resources)";
		case EDailyEventType::FW_NO_COMBAT_CHALLENGE: return "FW Event: Pacifist's Wager (no combat = +5000g, fail = -2000g)";
		case EDailyEventType::FW_NO_MINES_CHALLENGE: return "FW Event: Prospector's Gamble (no mines = +5 all res)";
		case EDailyEventType::FW_GOLD_BONUS: return "FW Event: Royal Subsidy (+2000g all players)";
		case EDailyEventType::FW_FREE_BUILDING: return "FW Event: Master Builders (1 free building)";
		case EDailyEventType::FW_PORTAL_PEACE: return "FW Event: Portal Warding (AI portal ban 1 week)";
		case EDailyEventType::FW_MINE_PROTECTION: return "FW Event: Mine Protection (AI mine ban 1 week)";
		case EDailyEventType::FW_LEAN_TO_VISIT: return "FW Event: Roadside Shelter (no movement, +resources)";
		default: return {};
	}
}

std::string RoguelikeRulesOverlay::buildRulesText() const
{
	const auto * si = GAME->interface()->cb->getStartInfo();
	if(!si || !si->campState || !si->campState->isRoguelikeCampaign())
		return {};

	const auto & campState = si->campState;
	std::string text;

	auto builtIn = campState->getBuiltInRule();
	if(builtIn.has_value())
		text += "Rule: " + getBuiltInRuleDisplayText(*builtIn);

	const auto & promoted = campState->getPromotedStageRules();
	for(const auto & rule : promoted)
	{
		if(!text.empty()) text += "\n";
		text += "[Perm] " + getStageRuleDisplayText(rule);
	}

	if(campState->currentScenario().has_value())
	{
		const auto & rawRules = campState->getRawStageRules(*campState->currentScenario());
		for(const auto & rule : rawRules)
		{
			if(!text.empty()) text += "\n";
			text += getStageRuleNegativeText(rule);
		}
	}

	std::string dailyText = getDailyEventShortText();
	if(!dailyText.empty())
	{
		if(!text.empty()) text += "\n";
		text += dailyText;
	}

	int tickets = campState->getRoguelikeTickets();
	if(!text.empty()) text += "\n";
	text += "Tickets: " + std::to_string(tickets) + " / 2";

	const int diff = std::clamp(static_cast<int>(si->difficulty), 0, 4);
	const int winChance = campState->getAutoAdventureWinChance(diff);
	if(winChance < 20)
		text += "  (Win <20%, locked)";
	else
		text += "  (Win <20% = locked)";

	return text;
}

std::string RoguelikeRulesOverlay::buildPopupText() const
{
	const auto * si = GAME->interface()->cb->getStartInfo();
	if(!si || !si->campState || !si->campState->isRoguelikeCampaign())
		return {};

	const auto & campState = si->campState;
	std::string text;

	auto builtIn = campState->getBuiltInRule();
	if(builtIn.has_value())
		text += "Campaign Rule:\n" + getBuiltInRuleDisplayText(*builtIn);

	const auto & promoted = campState->getPromotedStageRules();
	for(const auto & rule : promoted)
	{
		if(!text.empty()) text += "\n\n";
		text += "[Perm] " + getStageRuleDisplayText(rule);
	}

	if(campState->currentScenario().has_value())
	{
		const auto & rawRules = campState->getRawStageRules(*campState->currentScenario());
		if(!rawRules.empty())
		{
			if(!text.empty()) text += "\n\n";
			text += "Stage Rules:";
			for(const auto & rule : rawRules)
				text += "\n- " + getStageRuleNegativeText(rule);
		}
	}

	std::string dailyText = getDailyEventShortText();
	if(!dailyText.empty())
	{
		if(!text.empty()) text += "\n\n";
		text += dailyText;
	}

	int tickets = campState->getRoguelikeTickets();
	if(!text.empty()) text += "\n\n";
	text += "Tickets: " + std::to_string(tickets) + " / 2";

	const int diff = std::clamp(static_cast<int>(si->difficulty), 0, 4);
	const int winChance = campState->getAutoAdventureWinChance(diff);
	if(winChance < 20)
		text += "\n(Win chance <20%: tickets cannot be used)";

	return text;
}

RoguelikeRulesOverlay::RoguelikeRulesOverlay(const Point & position)
	: savedPosition(position)
{
	OBJECT_CONSTRUCTION;

	pos += position;

	std::string rulesText = buildRulesText();
	if(rulesText.empty())
		return;

	const int boxWidth = 260;
	const int padding = 6;

	label = std::make_shared<CMultiLineLabel>(
		Rect(padding, padding, boxWidth - 2 * padding, 600),
		FONT_TINY, ETextAlignment::TOPLEFT, Colors::WHITE, rulesText);

	int boxHeight = label->textSize.y + 2 * padding;
	pos.w = boxWidth;
	pos.h = boxHeight;

	background = std::make_shared<TransparentFilledRectangle>(
		Rect(0, 0, boxWidth, boxHeight),
		ColorRGBA(0, 0, 0, 140),
		ColorRGBA(128, 128, 128, 180),
		1);

	clickArea = std::make_shared<LRClickableArea>(
		Rect(0, 0, boxWidth, boxHeight),
		nullptr,
		[this]() {
			std::string popup = buildPopupText();
			if(!popup.empty())
				CRClickPopup::createAndPush(popup);
		});

	moveChildForeground(label.get());
}

void RoguelikeRulesOverlay::show(Canvas & to)
{
	showAll(to);
}

void RoguelikeRulesOverlay::rebuild()
{
	OBJECT_CONSTRUCTION;

	background.reset();
	label.reset();
	clickArea.reset();

	pos.x = parent ? parent->pos.x + savedPosition.x : savedPosition.x;
	pos.y = parent ? parent->pos.y + savedPosition.y : savedPosition.y;

	std::string rulesText = buildRulesText();
	if(rulesText.empty())
	{
		pos.w = 0;
		pos.h = 0;
		return;
	}

	const int boxWidth = 260;
	const int padding = 6;

	label = std::make_shared<CMultiLineLabel>(
		Rect(padding, padding, boxWidth - 2 * padding, 600),
		FONT_TINY, ETextAlignment::TOPLEFT, Colors::WHITE, rulesText);

	int boxHeight = label->textSize.y + 2 * padding;
	pos.w = boxWidth;
	pos.h = boxHeight;

	background = std::make_shared<TransparentFilledRectangle>(
		Rect(0, 0, boxWidth, boxHeight),
		ColorRGBA(0, 0, 0, 140),
		ColorRGBA(128, 128, 128, 180),
		1);

	clickArea = std::make_shared<LRClickableArea>(
		Rect(0, 0, boxWidth, boxHeight),
		nullptr,
		[this]() {
			std::string popup = buildPopupText();
			if(!popup.empty())
				CRClickPopup::createAndPush(popup);
		});

	moveChildForeground(label.get());
}
