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
#include "../widgets/GraphicalPrimitiveCanvas.h"

#include "../../lib/StartInfo.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/callback/CCallback.h"

std::string RoguelikeRulesOverlay::buildRulesText() const
{
	const auto * si = GAME->interface()->cb->getStartInfo();
	if(!si || !si->campState || !si->campState->isRoguelikeCampaign())
		return {};

	const auto & campState = si->campState;
	std::string text;

	auto builtIn = campState->getBuiltInRule();
	if(builtIn.has_value())
	{
		text += "Rule: " + getBuiltInRuleDisplayText(*builtIn);
	}

	if(campState->currentScenario().has_value())
	{
		const auto & stageRules = campState->getStageRules(*campState->currentScenario());
		for(const auto & rule : stageRules)
		{
			if(!text.empty())
				text += "\n";
			text += getStageRuleDisplayText(rule);
		}
	}

	return text;
}

RoguelikeRulesOverlay::RoguelikeRulesOverlay(const Point & position)
{
	OBJECT_CONSTRUCTION;

	pos += position;

	std::string rulesText = buildRulesText();
	logGlobal->info("RoguelikeRulesOverlay: text='%s' (len=%d)", rulesText, static_cast<int>(rulesText.size()));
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

	moveChildForeground(label.get());
}
