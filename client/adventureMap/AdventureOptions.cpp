/*
 * CAdventureOptions.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"
#include "AdventureOptions.h"

#include "../CPlayerInterface.h"
#include "../PlayerLocalState.h"
#include "../../lib/campaign/CampaignState.h"
#include "../lobby/CCampaignInfoScreen.h"
#include "../lobby/CScenarioInfoScreen.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../CServerHandler.h"
#include "../gui/WindowHandler.h"
#include "../gui/Shortcut.h"
#include "../widgets/Buttons.h"
#include "../render/Colors.h"

#include "../../lib/GameLibrary.h"
#include "../../lib/StartInfo.h"
#include "../../lib/callback/CCallback.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/texts/CGeneralTextHandler.h"

AdventureOptions::AdventureOptions()
	: CWindowObject(PLAYER_COLORED, ImagePath::builtin("ADVOPTS"))
{
	OBJECT_CONSTRUCTION;

	viewWorld = std::make_shared<CButton>(Point(24, 23), AnimationPath::builtin("ADVVIEW.DEF"), CButton::tooltip(), [&](){ close(); }, EShortcut::ADVENTURE_VIEW_WORLD);
	viewWorld->addCallback([] { GAME->interface()->viewWorldMap(); });

	puzzle = std::make_shared<CButton>(Point(24, 81), AnimationPath::builtin("ADVPUZ.DEF"), CButton::tooltip(), [&](){ close(); }, EShortcut::ADVENTURE_VIEW_PUZZLE);
	puzzle->addCallback(std::bind(&CPlayerInterface::showPuzzleMap, GAME->interface()));

	dig = std::make_shared<CButton>(Point(24, 139), AnimationPath::builtin("ADVDIG.DEF"), CButton::tooltip(), [&](){ close(); }, EShortcut::ADVENTURE_DIG_GRAIL);
	if(const CGHeroInstance *h = GAME->interface()->localState->getCurrentHero())
		dig->addCallback(std::bind(&CPlayerInterface::tryDigging, GAME->interface(), h));
	else
		dig->block(true);

	scenInfo = std::make_shared<CButton>(Point(24, 198), AnimationPath::builtin("ADVINFO.DEF"), CButton::tooltip(), [&](){ close(); }, EShortcut::ADVENTURE_VIEW_SCENARIO);
	scenInfo->addCallback(AdventureOptions::showScenarioInfo);
	
	replay = std::make_shared<CButton>(Point(24, 257), AnimationPath::builtin("ADVTURN.DEF"), CButton::tooltip(), [&](){ close(); }, EShortcut::ADVENTURE_REPLAY_TURN);
	replay->addCallback([]{ GAME->interface()->showInfoDialog(LIBRARY->generaltexth->translate("vcmi.adventureMap.replayOpponentTurnNotImplemented")); });

	abandonStage = std::make_shared<CButton>(Point(10, 313), AnimationPath::builtin("IOK6432.DEF"), CButton::tooltip(), [&](){ close(); });
	abandonStage->setTextOverlay("ABANDON", EFonts::FONT_SMALL, Colors::WHITE);
	abandonStage->addCallback(std::bind(&AdventureOptions::onAbandonStage, this));

	autoAdventure = std::make_shared<CButton>(Point(78, 313), AnimationPath::builtin("IOK6432.DEF"), CButton::tooltip(), [&](){ close(); });
	autoAdventure->setTextOverlay("AUTO", EFonts::FONT_SMALL, Colors::WHITE);
	autoAdventure->addCallback(std::bind(&AdventureOptions::onAutoAdventure, this));

	completeStageDev = std::make_shared<CButton>(Point(146, 313), AnimationPath::builtin("IOK6432.DEF"), CButton::tooltip(), [&](){ close(); });
	completeStageDev->setTextOverlay("DEV WIN", EFonts::FONT_SMALL, Colors::WHITE);
	completeStageDev->addCallback(std::bind(&AdventureOptions::onCompleteStageDev, this));

	const auto * startInfo = GAME->interface()->cb->getStartInfo();
	const bool isRoguelike = startInfo && startInfo->campState && startInfo->campState->isRoguelikeCampaign();

	if(!isRoguelike)
	{
		abandonStage->block(true);
		autoAdventure->block(true);
		completeStageDev->block(true);
	}
	else if(startInfo->campState->currentScenario()
		&& CampaignState::isBossStage(*startInfo->campState->currentScenario()))
	{
		autoAdventure->block(true);
		autoAdventure->disable();
	}

	exit = std::make_shared<CButton>(Point(214, 313), AnimationPath::builtin("IOK6432.DEF"), CButton::tooltip(), std::bind(&AdventureOptions::close, this), EShortcut::GLOBAL_RETURN);
}

void AdventureOptions::showScenarioInfo()
{
	if(GAME->interface()->cb->getStartInfo()->campState)
	{
		ENGINE->windows().createAndPushWindow<CCampaignInfoScreen>();
	}
	else
	{
		ENGINE->windows().createAndPushWindow<CScenarioInfoScreen>();
	}
}

void AdventureOptions::onAbandonStage()
{
	GAME->interface()->showYesNoDialog(
		"Abandon current stage and return to reward selection?",
		[]()
		{
			GAME->server().sendAbandonCampaignStage();
		},
		0
	);
}

void AdventureOptions::onAutoAdventure()
{
	static const std::array<std::string, 5> diffNames = {"Pawn", "Knight", "Rook", "Queen", "King"};

	const auto * startInfo = GAME->interface()->cb->getStartInfo();
	const int diff = std::clamp(static_cast<int>(startInfo->difficulty), 0, 4);
	const int livesNow = startInfo->campState ? startInfo->campState->getRoguelikeLives() : 0;
	const int winChance = startInfo->campState ? startInfo->campState->getAutoAdventureWinChance(diff) : 0;

	std::string msg =
		"Auto Adventure\n\n"
		"Difficulty: " + diffNames[diff] + "\n"
		"Win probability: " + std::to_string(winChance) + "%\n"
		"Lives remaining: " + std::to_string(livesNow) + "\n\n"
		"Proceed?";

	GAME->interface()->showYesNoDialog(
		msg,
		[]()
		{
			GAME->server().sendAutoAdventureInGame();
		},
		0
	);
}

void AdventureOptions::onCompleteStageDev()
{
	GAME->interface()->showYesNoDialog(
		"DEV TOOL: mark current stage as completed and go to next stage rewards?",
		[]()
		{
			GAME->server().sendCompleteCampaignStageDev();
		},
		0
	);
}

