/*
 * NetPacksLobbyClient.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "LobbyClientNetPackVisitors.h"
#include "lobby/CSelectionBase.h"
#include "lobby/CLobbyScreen.h"

#include "lobby/OptionsTab.h"
#include "lobby/RandomMapTab.h"
#include "lobby/TurnOptionsTab.h"
#include "lobby/ExtraOptionsTab.h"
#include "lobby/SelectionTab.h"
#include "lobby/CBonusSelection.h"
#include "lobby/BattleOnlyModeTab.h"
#include "globalLobby/GlobalLobbyWindow.h"
#include "globalLobby/GlobalLobbyServerSetup.h"
#include "globalLobby/GlobalLobbyClient.h"

#include "CServerHandler.h"
#include "GameChatHandler.h"
#include "Client.h"
#include "GameEngine.h"
#include "GameInstance.h"
#include "gui/WindowHandler.h"
#include "widgets/Buttons.h"
#include "widgets/TextControls.h"
#include "media/CMusicHandler.h"
#include "media/IVideoPlayer.h"
#include "windows/GUIClasses.h"
#include "windows/InfoWindows.h"
#include "mainmenu/CMainMenu.h"

#include "../lib/CConfigHandler.h"
#include "../lib/campaign/CampaignState.h"
#include "../lib/serializer/GameConnection.h"
#include "../lib/texts/CGeneralTextHandler.h"

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyQuickLoadGame(LobbyQuickLoadGame & pack)
{
	assert(handler.getState() == EClientState::GAMEPLAY);

	handler.restartGameplay();
	handler.sendStartGame();
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyClientConnected(LobbyClientConnected & pack)
{
	result = false;

	// Check if it's LobbyClientConnected for our client
	if(pack.uuid == handler.logicConnection->uuid)
	{
		handler.logicConnection->setSerializationVersion(pack.version);
		handler.logicConnection->connectionID = pack.clientId;
		if(handler.mapToStart)
		{
			handler.setMapInfo(handler.mapToStart);
		}
		else if(!settings["session"]["headless"].Bool())
		{
			if (ENGINE->windows().topWindow<CSimpleJoinScreen>())
				ENGINE->windows().popWindows(1);

			if (!ENGINE->windows().findWindows<GlobalLobbyServerSetup>().empty())
			{
				assert(handler.serverMode == EServerMode::LOBBY_HOST);
				// announce opened game room
				// TODO: find better approach?
				int roomType = settings["lobby"]["roomType"].Integer();
				int roomPlayerLimit = settings["lobby"]["roomPlayerLimit"].Integer();

				if (roomType != 0)
					handler.getGlobalLobby().sendOpenRoom("private", roomPlayerLimit);
				else
					handler.getGlobalLobby().sendOpenRoom("public", roomPlayerLimit);
			}

			while (!ENGINE->windows().findWindows<GlobalLobbyWindow>().empty())
			{
				// if global lobby is open, pop all dialogs on top of it as well as lobby itself
				ENGINE->windows().popWindows(1);
			}

			bool hideScreen = handler.campaignStateToSend && (!handler.campaignStateToSend->campaignSet.empty() || handler.campaignStateToSend->lastScenario());
			ENGINE->windows().createAndPushWindow<CLobbyScreen>(handler.screenType, hideScreen);
		}
		handler.setState(EClientState::LOBBY);
	}
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyClientDisconnected(LobbyClientDisconnected & pack)
{
	if(pack.clientId != handler.logicConnection->connectionID)
	{
		result = false;
		return;
	}
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyClientDisconnected(LobbyClientDisconnected & pack)
{
	if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
		ENGINE->windows().popWindow(w);
	
	if(ENGINE->windows().count() > 0)
		ENGINE->windows().popWindows(1);
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyChatMessage(LobbyChatMessage & pack)
{
	handler.getGameChat().onNewLobbyMessageReceived(pack.playerName, pack.message.toString());
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyGuiAction(LobbyGuiAction & pack)
{
	if(!lobby || !handler.isGuest())
		return;

	switch(pack.action)
	{
	case LobbyGuiAction::NO_TAB:
		lobby->toggleTab(lobby->curTab);
		break;
	case LobbyGuiAction::OPEN_OPTIONS:
		lobby->toggleTab(lobby->tabOpt);
		break;
	case LobbyGuiAction::OPEN_SCENARIO_LIST:
		lobby->toggleTab(lobby->tabSel);
		break;
	case LobbyGuiAction::OPEN_RANDOM_MAP_OPTIONS:
		lobby->toggleTab(lobby->tabRand);
		break;
	case LobbyGuiAction::OPEN_TURN_OPTIONS:
		lobby->toggleTab(lobby->tabTurnOptions);
		break;
	case LobbyGuiAction::OPEN_EXTRA_OPTIONS:
		lobby->toggleTab(lobby->tabExtraOptions);
		break;
	case LobbyGuiAction::BATTLE_MODE:
		lobby->toggleTab(lobby->tabBattleOnlyMode);
		break;
	}
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyRestartGame(LobbyRestartGame & pack)
{
	assert(handler.getState() == EClientState::GAMEPLAY);

	handler.restartGameplay();
	handler.sendStartGame();
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyCampaignAction(LobbyCampaignAction & pack)
{
	if(pack.action == LobbyCampaignAction::EAction::ABANDON_STAGE)
	{
		assert(handler.getState() == EClientState::GAMEPLAY);
		// Clear the defeat-pending guard before restartGameplay() so that any
		// remaining packets processed inside it are not silently dropped.
		handler.roguelikeDefeatPending = false;
		handler.restartGameplay();
		handler.setState(EClientState::LOBBY_CAMPAIGN);

		if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
			ENGINE->windows().popWindow(w);

		// Check for roguelike defeat (all lives spent) BEFORE creating any lobby/bonus
		// windows. restartGameplay() does not re-enable the main menu (unlike endGameplay()),
		// so we must do that here; otherwise the window stack is in an inconsistent state
		// and the subsequent popWindows() inside CBonusSelection would crash.
		if(handler.si->campState && handler.si->campState->roguelikeDefeated())
		{
			if(GAME->mainmenu())
			{
				GAME->mainmenu()->enable();
				GAME->mainmenu()->playMusic();
				GAME->mainmenu()->makeActiveInterface();
			}
			CInfoWindow::showInfoDialog(
				"Your roguelike campaign is over!\nYou have no lives remaining.",
				{});
			return;
		}

		if(ENGINE->windows().findWindows<CLobbyScreen>().empty())
		{
			bool hideScreen = handler.si->campState && (!handler.si->campState->campaignSet.empty() || handler.si->campState->lastScenario());
			ENGINE->windows().createAndPushWindow<CLobbyScreen>(handler.screenType, hideScreen);
		}

		if(auto lobby = ENGINE->windows().topWindow<CLobbyScreen>())
		{
		if(!lobby->bonusSel)
		{
			auto bonusSel = std::make_shared<CBonusSelection>();
			lobby->bonusSel = bonusSel;
			ENGINE->windows().pushWindow(bonusSel);
			bonusSel->updateAfterStateChange();
		}
		else
		{
			lobby->bonusSel->updateAfterStateChange();
		}
		}
	}

	if(pack.action == LobbyCampaignAction::EAction::AUTO_ADVENTURE_INGAME)
	{
		if(pack.autoAdventureWon)
		{
			if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
				ENGINE->windows().popWindow(w);
		}
		else
		{
			handler.roguelikeDefeatPending = false;
			handler.restartGameplay();
			handler.setState(EClientState::LOBBY_CAMPAIGN);

			if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
				ENGINE->windows().popWindow(w);

			if(handler.si->campState && handler.si->campState->roguelikeDefeated())
			{
				if(GAME->mainmenu())
				{
					GAME->mainmenu()->enable();
					GAME->mainmenu()->playMusic();
					GAME->mainmenu()->makeActiveInterface();
				}
				CInfoWindow::showInfoDialog(
					"Auto Adventure: Defeat!\nYour roguelike campaign is over!\nYou have no lives remaining.",
					{});
				return;
			}

			if(ENGINE->windows().findWindows<CLobbyScreen>().empty())
			{
				bool hideScreen = handler.si->campState && (!handler.si->campState->campaignSet.empty() || handler.si->campState->lastScenario());
				ENGINE->windows().createAndPushWindow<CLobbyScreen>(handler.screenType, hideScreen);
			}

			if(auto lobby = ENGINE->windows().topWindow<CLobbyScreen>())
			{
				if(!lobby->bonusSel)
				{
					auto bonusSel = std::make_shared<CBonusSelection>();
					lobby->bonusSel = bonusSel;
					ENGINE->windows().pushWindow(bonusSel);
					bonusSel->updateAfterStateChange();
				}
				else
				{
					lobby->bonusSel->updateAfterStateChange();
				}
			}

			CInfoWindow::showInfoDialog(
				"Auto Adventure: Defeat!\nLives remaining: " + std::to_string(pack.autoAdventureLivesLeft),
				{});
		}
	}

	if(pack.action == LobbyCampaignAction::EAction::AUTO_ADVENTURE)
	{
		// Fallback to manual: auto-adventure failed, let the player choose
		if(!pack.autoAdventureWon && pack.autoAdventureFallbackToManual)
		{
			const int diff = handler.si ? std::clamp(static_cast<int>(handler.si->difficulty), 0, 4) : 2;
			const int winChance = (handler.si && handler.si->campState)
				? handler.si->campState->getAutoAdventureWinChance(diff) : 0;

			const bool hasTickets = handler.si && handler.si->campState
				&& handler.si->campState->hasRoguelikeTickets();
			const bool isBoss = handler.si && handler.si->campState
				&& handler.si->campState->currentScenario()
				&& CampaignState::isBossStage(*handler.si->campState->currentScenario());
			const bool canUseTicket = hasTickets && !isBoss && winChance >= 20;

			const int ticketsNow = (handler.si && handler.si->campState)
				? handler.si->campState->getRoguelikeTickets() : 0;

			CInfoWindow::TButtonsInfo buttons;

			if(canUseTicket)
			{
				std::string msg =
					"Auto Adventure: failed! (win chance was " + std::to_string(winChance) + "%)\n\n"
					"1) Play this stage manually (no life spent)\n"
					"2) Use Completion Ticket to auto-win (" + std::to_string(ticketsNow) + "/2 remaining)\n"
					"3) Abandon (1 life spent, restart stage)";

				buttons.emplace_back(AnimationPath::builtin("IOKAY.DEF"), CFunctionList<void()>());
				buttons.emplace_back(AnimationPath::builtin("IOKAY.DEF"), CFunctionList<void()>());
				buttons.emplace_back(AnimationPath::builtin("ICANCEL.DEF"), CFunctionList<void()>());
				auto dialog = std::make_shared<CInfoWindow>(msg, PlayerColor(1), CInfoWindow::TCompsInfo(), buttons);
				dialog->buttons[0]->setTextOverlay("MANUAL", EFonts::FONT_SMALL, Colors::WHITE);
				dialog->buttons[0]->addCallback([](){
					GAME->server().sendStartGame(false, false);
				});
				dialog->buttons[1]->setTextOverlay("TICKET", EFonts::FONT_SMALL, Colors::WHITE);
				dialog->buttons[1]->addCallback([](){
					GAME->server().sendUseCompletionTicketLobby();
				});
				dialog->buttons[2]->addCallback([](){
					GAME->server().sendAutoAdventure({}, false, true);
				});
				ENGINE->windows().pushWindow(dialog);
			}
			else
			{
				std::string msg =
					"Auto Adventure: failed! (win chance was " + std::to_string(winChance) + "%)\n\n"
					"OK = Play this stage manually (no life spent)\n"
					"Cancel = Abandon (1 life spent, restart stage)";

				buttons.emplace_back(AnimationPath::builtin("IOKAY.DEF"), CFunctionList<void()>());
				buttons.emplace_back(AnimationPath::builtin("ICANCEL.DEF"), CFunctionList<void()>());
				auto dialog = std::make_shared<CInfoWindow>(msg, PlayerColor(1), CInfoWindow::TCompsInfo(), buttons);
				dialog->buttons[0]->addCallback([](){
					GAME->server().sendStartGame(false, false);
				});
				dialog->buttons[1]->addCallback([](){
					GAME->server().sendAutoAdventure({}, false, true);
				});
				ENGINE->windows().pushWindow(dialog);
			}
			return;
		}

		// Check for roguelike defeat after a lost auto-adventure
		if(!pack.autoAdventureWon && pack.autoAdventureLivesLeft <= 0)
		{
			CInfoWindow::showInfoDialog(
				"Your roguelike campaign is over!\nYou have no lives remaining.",
				{});
			return;
		}

		// Whether won or lost, the server has already updated the campaign state.
		// Just refresh the bonus selection UI for the (possibly new) scenario.
		if(auto lobby = ENGINE->windows().topWindow<CLobbyScreen>())
		{
			if(lobby->bonusSel)
			{
				lobby->bonusSel->updateAfterStateChange();
			}
		}

		// Show result to the player
		if(pack.autoAdventureWon)
		{
			// Check if campaign is finished
			if(handler.si->campState && handler.si->campState->isCampaignFinished())
			{
				CInfoWindow::showInfoDialog("Auto Adventure: Victory!\nThe campaign is complete!", {});
			}
			else
			{
				CInfoWindow::showInfoDialog("Auto Adventure: Victory!\nAdvancing to the next stage.", {});
			}
		}
		else
		{
			CInfoWindow::showInfoDialog(
				"Auto Adventure: Defeat!\nYou lost this attempt. Lives remaining: " + std::to_string(pack.autoAdventureLivesLeft),
				{});
		}
	}

	if(pack.action == LobbyCampaignAction::EAction::USE_COMPLETION_TICKET_LOBBY)
	{
		if(pack.autoAdventureWon)
		{
			if(auto lobby = ENGINE->windows().topWindow<CLobbyScreen>())
			{
				if(lobby->bonusSel)
					lobby->bonusSel->updateAfterStateChange();
			}

			if(handler.si->campState && handler.si->campState->isCampaignFinished())
			{
				CInfoWindow::showInfoDialog("Completion Ticket: Victory!\nThe campaign is complete!", {});
			}
			else
			{
				CInfoWindow::showInfoDialog("Completion Ticket: Victory!\nAdvancing to the next stage.", {});
			}
		}
	}

	if(pack.action == LobbyCampaignAction::EAction::PROMOTE_STAGE_RULE)
	{
		if(handler.si && handler.si->campState && handler.si->campState->isRoguelikeCampaign())
		{
			auto * campState = handler.si->campState.get();
			if(!campState->isStageRulePromotionDone())
			{
				if(pack.promoteRuleIndex < 0)
				{
					campState->skipStageRulePromotion();
				}
				else
				{
					auto lastScen = campState->lastScenario();
					if(lastScen.has_value())
					{
						const auto & prevRules = campState->getRawStageRules(*lastScen);
						if(pack.promoteRuleIndex < static_cast<int>(prevRules.size()))
						{
							auto rule = prevRules[pack.promoteRuleIndex];
							campState->promoteStageRule(rule);
							if(pack.promoteRuleTierChoice >= 0)
								campState->setPromotedRuleTierChoice(rule, pack.promoteRuleTierChoice);
						}
					}
				}
			}

			if(auto lobby = ENGINE->windows().topWindow<CLobbyScreen>())
			{
				if(lobby->bonusSel)
					lobby->bonusSel->updateAfterStateChange();
			}
		}
	}
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyPrepareStartGame(LobbyPrepareStartGame & pack)
{
	handler.logicConnection->enterLobbyConnectionMode();
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyStartGame(LobbyStartGame & pack)
{
	if(pack.initializedStartInfo && pack.initializedStartInfo->campState && pack.initializedStartInfo->campState->isRoguelikeCampaign())
	{
		logGlobal->info("[PromoteTrace] visitLobbyStartGame CLIENT: initializedSI promotedRules=%d builtInRule=%d",
			static_cast<int>(pack.initializedStartInfo->campState->getPromotedStageRules().size()),
			pack.initializedStartInfo->campState->getBuiltInRule().has_value() ? 1 : 0);
	}

	handler.setState(EClientState::STARTING);
	if(handler.si->mode != EStartMode::LOAD_GAME)
	{
		auto modeBackup = handler.si->mode;
		handler.si = pack.initializedStartInfo;
		handler.si->mode = modeBackup;
	}
	handler.client = std::make_unique<CClient>();
	handler.startGameplay(pack.initializedGameState);
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyStartGame(LobbyStartGame & pack)
{
	if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
	{
		w->finish();
		w->tick(0);
		w->redraw();
	}
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyLoadProgress(LobbyLoadProgress & pack)
{
	if(auto w = ENGINE->windows().topWindow<CLoadingScreen>())
	{
		w->set(pack.progress);
		w->tick(0);
		w->redraw();
	}
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbySetCampaign(LobbySetCampaign & pack)
{
	if(!pack.ourCampaign)
		return;

	handler.si->campState = pack.ourCampaign;
	handler.si->mode = EStartMode::CAMPAIGN;
	handler.si->mapname = pack.ourCampaign->getFilename();
	handler.setState(EClientState::LOBBY_CAMPAIGN);

	if(pack.ourCampaign->isRoguelikeCampaign())
	{
		logGlobal->info("[PromoteTrace] visitLobbySetCampaign CLIENT: promotedRules=%d stageRulePromotionDone=%d builtInRule=%d",
			static_cast<int>(pack.ourCampaign->getPromotedStageRules().size()),
			pack.ourCampaign->isStageRulePromotionDone() ? 1 : 0,
			pack.ourCampaign->getBuiltInRule().has_value() ? 1 : 0);
	}
}

void ApplyOnLobbyHandlerNetPackVisitor::visitLobbyUpdateState(LobbyUpdateState & pack)
{
	if(pack.state.si && pack.state.si->campState && pack.state.si->campState->isRoguelikeCampaign())
	{
		logGlobal->info("[PromoteTrace] visitLobbyUpdateState: promotedRules=%d stageRulePromotionDone=%d",
			static_cast<int>(pack.state.si->campState->getPromotedStageRules().size()),
			pack.state.si->campState->isStageRulePromotionDone() ? 1 : 0);
	}

	pack.hostChanged = pack.state.hostClientId != handler.hostClientId;
	static_cast<LobbyState &>(handler) = pack.state;
	if(handler.mapToStart && handler.mi)
	{
		handler.startMapAfterConnection(nullptr);
		handler.sendStartGame();
	}
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyUpdateState(LobbyUpdateState & pack)
{
	if(!lobby) //stub: ignore message for game mode
		return;
		
	if(!lobby->bonusSel && handler.si->campState && handler.getState() == EClientState::LOBBY_CAMPAIGN)
	{
		auto bonusSel = std::make_shared<CBonusSelection>();
		lobby->bonusSel = bonusSel;
		if(!handler.si->campState->conqueredScenarios().size() && !handler.si->campState->getIntroVideo().empty() && ENGINE->video().open(handler.si->campState->getIntroVideo(), 1))
		{
			ENGINE->music().stopMusic();
			auto rim = handler.si->campState->getVideoRim().empty() ? ImagePath::builtin("INTRORIM") : handler.si->campState->getVideoRim();
			if(handler.si->campState->getVideoRim() == ImagePath::builtin("NONE"))
				rim = ImagePath();
			ENGINE->windows().createAndPushWindow<VideoWindow>(handler.si->campState->getIntroVideo(), rim, false, 1, [bonusSel](bool skipped){
				if(!GAME->server().si->campState->getMusic().empty())
					ENGINE->music().playMusic(GAME->server().si->campState->getMusic(), true, false);
				ENGINE->windows().pushWindow(bonusSel);
			});
		}
		else
			ENGINE->windows().pushWindow(bonusSel);
	}

	if(lobby->bonusSel)
		lobby->bonusSel->updateAfterStateChange();
	else
		lobby->updateAfterStateChange();

	if(pack.hostChanged || pack.refreshList)
		lobby->toggleMode(handler.isHost());
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbyShowMessage(LobbyShowMessage & pack)
{
	if(!lobby) //stub: ignore message for game mode
		return;
	
	lobby->buttonStart->block(false);
	handler.showServerError(pack.message.toString());
}

void ApplyOnLobbyScreenNetPackVisitor::visitLobbySetBattleOnlyModeStartInfo(LobbySetBattleOnlyModeStartInfo & pack)
{
	if(lobby->tabBattleOnlyMode)
		lobby->tabBattleOnlyMode->applyStartInfo(pack.startInfo);
}
