/*
 * NetPacksLobbyServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "LobbyNetPackVisitors.h"

#include "CVCMIServer.h"
#include "CGameHandler.h"

#include "../lib/StartInfo.h"
#include "../lib/GameLibrary.h"

#include "../lib/CRandomGenerator.h"
#include "../lib/campaign/CampaignState.h"
#include "../lib/entities/faction/CTownHandler.h"
#include "../lib/filesystem/Filesystem.h"
#include "../lib/gameState/CGameState.h"
#include "../lib/mapping/CMapInfo.h"
#include "../lib/networkPacks/PacksForClient.h"
#include "../lib/serializer/GameConnection.h"

void ClientPermissionsCheckerNetPackVisitor::visitForLobby(CPackForLobby & pack)
{
	if(pack.isForServer())
	{
		result = srv.isClientHost(connection->connectionID);
	}
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitForLobby(CPackForLobby & pack)
{
	// Propagate options after every CLobbyPackToServer
	if(pack.isForServer())
	{
		srv.updateAndPropagateLobbyState();
	}
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyQuickLoadGame(LobbyQuickLoadGame & pack)
{
	// only host can load quicksave
	result = srv.isClientHost(connection->connectionID);
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyClientConnected(LobbyClientConnected & pack)
{
	result = srv.getState() == EServerState::LOBBY;
}

void ApplyOnServerNetPackVisitor::visitLobbyClientConnected(LobbyClientConnected & pack)
{
	auto compatibleVersion = std::min(pack.version, ESerializationVersion::CURRENT);
	connection->setSerializationVersion(compatibleVersion);

	srv.clientConnected(connection, pack.names, pack.uuid, pack.mode);

	// Server need to pass some data to newly connected client
	pack.clientId = connection->connectionID;
	pack.mode = srv.si->mode;
	pack.hostClientId = srv.hostClientId;
	pack.version = compatibleVersion;

	result = true;
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyClientConnected(LobbyClientConnected & pack)
{
	srv.updateAndPropagateLobbyState();
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyClientDisconnected(LobbyClientDisconnected & pack)
{
	if(pack.clientId != connection->connectionID)
	{
		result = false;
		return;
	}

	if(pack.shutdownServer)
	{
		if(!srv.wasStartedByClient())
		{
			result = false;
			return;
		}

		if(connection->connectionID != srv.hostClientId)
		{
			result = false;
			return;
		}
	}

	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyClientDisconnected(LobbyClientDisconnected & pack)
{
	connection->getConnection()->close();
	srv.clientDisconnected(connection);
	result = true;
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyClientDisconnected(LobbyClientDisconnected & pack)
{
	srv.updateAndPropagateLobbyState();
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyChatMessage(LobbyChatMessage & pack)
{
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyQuickLoadGame(LobbyQuickLoadGame & pack)
{
	*srv.si = *srv.gh->gs->getStartInfo();
	srv.prepareToRestart();
	// modify StartInfo to load the quicksave
	srv.si->mode = EStartMode::LOAD_GAME;
	srv.si->mapname = pack.saveFilePath;
	result = true;
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyQuickLoadGame(LobbyQuickLoadGame & pack)
{
	for(const auto & connection : srv.activeConnections)
		connection->enterLobbyConnectionMode();
}

void ApplyOnServerNetPackVisitor::visitLobbySetMap(LobbySetMap & pack)
{
	if(srv.getState() != EServerState::LOBBY)
	{
		result = false;
		return;
	}

	srv.updateStartInfoOnMapChange(pack.mapInfo, pack.mapGenOpts);

	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetCampaign(LobbySetCampaign & pack)
{
	logGlobal->info("[PromoteTrace] visitLobbySetCampaign: promotedRules=%d stageRulePromotionDone=%d",
		static_cast<int>(pack.ourCampaign->getPromotedStageRules().size()),
		pack.ourCampaign->isStageRulePromotionDone() ? 1 : 0);

	srv.si->mapname = pack.ourCampaign->getFilename();
	srv.si->mode = EStartMode::CAMPAIGN;
	srv.si->campState = pack.ourCampaign;
	srv.si->turnTimerInfo = TurnTimerInfo{};

	bool isCurrentMapConquerable = pack.ourCampaign->currentScenario() && pack.ourCampaign->isAvailable(*pack.ourCampaign->currentScenario());

	auto scenarios = pack.ourCampaign->allScenarios();
	for(auto scenarioID : boost::adaptors::reverse(scenarios)) // reverse -> on multiple scenario selection set lowest id at the end
	{
		if(pack.ourCampaign->isAvailable(scenarioID))
		{
			if(!isCurrentMapConquerable || (isCurrentMapConquerable && scenarioID == *pack.ourCampaign->currentScenario()))
			{
				srv.setCampaignMap(scenarioID);
			}
		}
	}
	
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetCampaignMap(LobbySetCampaignMap & pack)
{
	srv.setCampaignMap(pack.mapId);

	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetCampaignBonus(LobbySetCampaignBonus & pack)
{
	if(srv.si && srv.si->campState && srv.si->campState->isRoguelikeCampaign() && !pack.extraHeroFixedChoiceByIndex.empty())
		srv.si->campState->applyExtraHeroFixedChoices(srv.campaignMap, pack.extraHeroFixedChoiceByIndex);

	if(srv.si && srv.si->campState && srv.si->campState->isRoguelikeCampaign() && !pack.extraCreatureChoiceByIndex.empty())
		srv.si->campState->applyExtraCreatureChoices(srv.campaignMap, pack.extraCreatureChoiceByIndex);

	if(srv.si && srv.si->campState && srv.si->campState->isRoguelikeCampaign() && !pack.extraTierChoiceByIndex.empty())
		srv.si->campState->applyExtraTierChoices(srv.campaignMap, pack.extraTierChoiceByIndex);

	if(srv.si && srv.si->campState && srv.si->campState->isRoguelikeCampaign())
	{
		if(pack.refreshCostGold != 0 || pack.refreshCostOre != 0 || pack.refreshCostWood != 0 || pack.refreshCostExp != 0)
		{
			srv.si->campState->setRefreshCosts(pack.refreshCostGold, pack.refreshCostOre, pack.refreshCostWood, pack.refreshCostExp);
			logGlobal->info("Roguelike refresh costs stored: gold=%d ore=%d wood=%d exp=%lld",
				pack.refreshCostGold, pack.refreshCostOre, pack.refreshCostWood, static_cast<long long>(pack.refreshCostExp));
		}
	}

	if(pack.bonusIds.empty())
		srv.setCampaignBonus(pack.bonusId);
	else
		srv.setCampaignBonuses(pack.bonusIds);

	result = true;
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyGuiAction(LobbyGuiAction & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyRestartGame(LobbyRestartGame & pack)
{
	if(!srv.isClientHost(connection->connectionID))
	{
		result = false;
		return;
	}
	if(srv.si && srv.si->campState && srv.si->campState->isRoguelikeCampaign())
	{
		result = false;
		return;
	}
	result = true;
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyCampaignAction(LobbyCampaignAction & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ApplyOnServerNetPackVisitor::visitLobbyRestartGame(LobbyRestartGame & pack)
{
	*srv.si = *srv.gh->gs->getInitialStartInfo();
	srv.prepareToRestart();

	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyCampaignAction(LobbyCampaignAction & pack)
{
	// REMOVE_PERSISTENT_BONUS: discard one persistent bonus (army overflow, lobby only).
	if(pack.action == LobbyCampaignAction::EAction::REMOVE_PERSISTENT_BONUS)
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{
			result = false;
			return;
		}
		const int idx = pack.bonusIndex;
		logGlobal->info("REMOVE_PERSISTENT_BONUS: removing persistent bonus index=%d", idx);
		srv.si->campState->removePersistentBonus(idx);
		result = true;
		return;
	}

	// APPLY_ARMY_OVERFLOW_RESOLUTION: batch removal of bonus indices + exclusion of native creatures.
	if(pack.action == LobbyCampaignAction::EAction::APPLY_ARMY_OVERFLOW_RESOLUTION)
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{
			result = false;
			return;
		}
		auto & campState = *srv.si->campState;
		// Remove bonus indices in descending order so earlier indices stay valid.
		std::vector<int> toRemove = pack.removeBonusIndices;
		std::sort(toRemove.rbegin(), toRemove.rend());
		for(int idx : toRemove)
		{
			logGlobal->info("APPLY_ARMY_OVERFLOW_RESOLUTION: removing bonus index=%d", idx);
			campState.removePersistentBonus(idx);
		}
		// Add EXCLUDE_CREATURE entries for native creatures the player wants to discard.
		for(const CreatureID & cid : pack.excludeCreatures)
		{
			logGlobal->info("APPLY_ARMY_OVERFLOW_RESOLUTION: excluding native creature=%d", cid.getNum());
			CampaignBonusExcludeCreature excl;
			excl.hero = HeroTypeID::CAMP_STRONGEST;
			excl.creature = cid;
			campState.addPersistentBonus(CampaignBonus(excl));
		}
		result = true;
		return;
	}

	// REFRESH_BONUSES runs during LOBBY (before game starts), not during gameplay.
	if(pack.action == LobbyCampaignAction::EAction::REFRESH_BONUSES)
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{
			result = false;
			return;
		}
		auto & campState = srv.si->campState;
		if(!campState->isDraftLocked())
		{
			// Lock the draft using the human player's current faction/hero selection.
			for(const auto & playerInfo : srv.si->playerInfos)
			{
				if(!playerInfo.second.isControlledByHuman())
					continue;
				const FactionID castle = playerInfo.second.castle;
				const HeroTypeID hero  = playerInfo.second.hero;
				logGlobal->info("REFRESH_BONUSES: locking draft faction=%d hero=%d", castle.getNum(), hero.getNum());
				campState->setDraftChoice(castle, hero);
				break;
			}
		}
		// Re-generate bonuses for the current scenario now that the faction is known.
		if(campState->currentScenario())
			campState->setCurrentMapBonuses({});
		result = true;
		return;
	}

	// AUTO_ADVENTURE runs from the LOBBY — skip the stage via probability roll.
	if(pack.action == LobbyCampaignAction::EAction::AUTO_ADVENTURE)
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{
			result = false;
			return;
		}

		auto & campState = srv.si->campState;
		if(!campState->currentScenario())
		{
			result = false;
			return;
		}

		if(CampaignState::isBossStage(*campState->currentScenario()))
		{
			logGlobal->info("AUTO_ADVENTURE blocked: boss stage must be played manually");
			result = false;
			return;
		}

		// Commit the player's selected bonuses to the campaign state so that
		// setCurrentMapAsConquered() can persist them on win.
		if(!pack.autoAdventureBonusIds.empty())
		{
			std::vector<ui8> selected;
			selected.reserve(pack.autoAdventureBonusIds.size());
			for(const auto v : pack.autoAdventureBonusIds)
				selected.push_back(static_cast<ui8>(v));
			campState->setCurrentMapBonuses(selected);
		}

		// Force-defeat: player abandoned the fallback manual-play option.
		// Spend a life and reset the stage without touching win-rate.
		if(pack.autoAdventureForceDefeat)
		{
			campState->spendRoguelikeLife();
			if(campState->hasBuiltInRule(RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS))
				campState->spendRoguelikeLife();
			logGlobal->info("AUTO_ADVENTURE FORCE DEFEAT: lives remaining = %d", campState->getRoguelikeLives());

			campState->setCurrentMap(*campState->currentScenario());
			campState->setCurrentMapBonuses({});
			campState->refreshStageContentSeed(*campState->currentScenario());
			campState->clearFixedHeroArmies();

			pack.autoAdventureWon = false;
			pack.autoAdventureFallbackToManual = false;
			pack.autoAdventureLivesLeft = campState->getRoguelikeLives();
			result = true;
			return;
		}

		const int diff = std::clamp(static_cast<int>(srv.si->difficulty), 0, 4);
		const int effectiveWinChance = campState->getAutoAdventureWinChance(diff);
		CRandomGenerator rng;
		const int roll = rng.nextInt(0, 99);
		const bool won = (roll < effectiveWinChance);

		logGlobal->info("AUTO_ADVENTURE: difficulty=%d winChance=%d%% roll=%d -> %s",
			diff, effectiveWinChance, roll, won ? "WIN" : "LOSE");

		if(won)
		{
			campState->onAutoAdventureVictory(diff);

			campState->recordScenarioDifficulty(*campState->currentScenario(), srv.si->difficulty);
			campState->setCurrentMapAsConquered({});

			bool advanced = false;
			for(auto scenarioID : campState->allScenarios())
			{
				if(campState->isAvailable(scenarioID))
				{
					srv.setCampaignMap(scenarioID);
					advanced = true;
					break;
				}
			}

			if(!advanced)
			{
				logGlobal->info("AUTO_ADVENTURE WIN: campaign finished (no more scenarios).");
				campState->skipStageRulePromotion();
			}

			logGlobal->info("AUTO_ADVENTURE WIN: promotedRules=%d stageRulePromotionDone=%d lastScenario=%s",
				static_cast<int>(campState->getPromotedStageRules().size()),
				campState->isStageRulePromotionDone() ? 1 : 0,
				campState->lastScenario().has_value() ? std::to_string(campState->lastScenario()->getNum()).c_str() : "none");

			pack.autoAdventureWon = true;
		}
		else
		{
			if(pack.autoAdventureFallbackToManual)
			{
				logGlobal->info("AUTO_ADVENTURE LOSE (fallback): no life spent, game will start normally");
				// Populate CVCMIServer::campaignBonuses so that the game-start
				// code path (startGameImmediately) correctly commits bonuses
				// when the client calls sendStartGame() after the fallback.
				srv.setCampaignBonuses(pack.autoAdventureBonusIds);
			}
			else
			{
				campState->spendRoguelikeLife();
				if(campState->hasBuiltInRule(RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS))
					campState->spendRoguelikeLife();
				logGlobal->info("AUTO_ADVENTURE LOSE: lives remaining = %d", campState->getRoguelikeLives());

				campState->setCurrentMap(*campState->currentScenario());
				campState->setCurrentMapBonuses({});
				campState->refreshStageContentSeed(*campState->currentScenario());
				campState->clearFixedHeroArmies();

				pack.autoAdventureLivesLeft = campState->getRoguelikeLives();
			}

			pack.autoAdventureWon = false;
		}

		result = true;
		return;
	}

	if(pack.action == LobbyCampaignAction::EAction::PROMOTE_STAGE_RULE)
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{ result = false; return; }

		auto * campState = srv.si->campState.get();
		if(campState->isStageRulePromotionDone())
		{ result = true; return; }

		if(pack.promoteRuleIndex < 0)
		{
			campState->skipStageRulePromotion();
			logGlobal->info("PROMOTE_STAGE_RULE: player skipped promotion");
		}
		else
		{
			auto lastScen = campState->lastScenario();
			if(!lastScen.has_value())
			{ result = false; return; }

			const auto & prevRules = campState->getRawStageRules(*lastScen);
			if(pack.promoteRuleIndex >= static_cast<int>(prevRules.size()))
			{ result = false; return; }

			auto rule = prevRules[pack.promoteRuleIndex];
			campState->promoteStageRule(rule);
			if(pack.promoteRuleTierChoice >= 0)
				campState->setPromotedRuleTierChoice(rule, pack.promoteRuleTierChoice);
			logGlobal->info("PROMOTE_STAGE_RULE: promoted rule %d (%s), total promoted=%d tierChoice=%d",
				static_cast<int>(rule), getStageRuleDisplayText(rule).c_str(),
				static_cast<int>(campState->getPromotedStageRules().size()),
				pack.promoteRuleTierChoice);
		}
		result = true;
		return;
	}

	if(pack.action == LobbyCampaignAction::EAction::USE_COMPLETION_TICKET_LOBBY)
	{
		auto * campState = srv.si->campState.get();
		if(!campState || !campState->isRoguelikeCampaign())
		{ result = false; return; }

		if(campState->currentScenario()
			&& CampaignState::isBossStage(*campState->currentScenario()))
		{
			logGlobal->info("USE_COMPLETION_TICKET_LOBBY blocked: boss stage");
			result = false;
			return;
		}

		if(!campState->hasRoguelikeTickets())
		{
			logGlobal->info("USE_COMPLETION_TICKET_LOBBY blocked: no tickets remaining");
			result = false;
			return;
		}

		{
			const int diff = std::clamp(static_cast<int>(srv.si->difficulty), 0, 4);
			const int winChance = campState->getAutoAdventureWinChance(diff);
			if(winChance < 20)
			{
				logGlobal->info("USE_COMPLETION_TICKET_LOBBY blocked: win chance %d%% < 20%%", winChance);
				result = false;
				return;
			}
		}

		campState->spendRoguelikeTicket();
		logGlobal->info("USE_COMPLETION_TICKET_LOBBY: tickets remaining = %d", campState->getRoguelikeTickets());

		const int diff = std::clamp(static_cast<int>(srv.si->difficulty), 0, 4);
		campState->onAutoAdventureVictory(diff);

		campState->recordScenarioDifficulty(*campState->currentScenario(), srv.si->difficulty);
		campState->setCurrentMapAsConquered({});

		bool advanced = false;
		for(auto scenarioID : campState->allScenarios())
		{
			if(campState->isAvailable(scenarioID))
			{
				srv.setCampaignMap(scenarioID);
				advanced = true;
				break;
			}
		}

		if(!advanced)
		{
			logGlobal->info("USE_COMPLETION_TICKET_LOBBY: campaign finished (no more scenarios).");
			campState->skipStageRulePromotion();
		}

		pack.autoAdventureWon = true;
		result = true;
		return;
	}

	if(srv.getState() != EServerState::GAMEPLAY || !srv.gh || !srv.si || !srv.si->campState)
	{
		result = false;
		return;
	}

	auto findHumanPlayer = [&]() -> PlayerColor
	{
		for(const auto & playerInfo : srv.si->playerInfos)
		{
			if(playerInfo.second.isControlledByHuman())
				return playerInfo.first;
		}
		return PlayerColor::CANNOT_DETERMINE;
	};

	switch(pack.action)
	{
	case LobbyCampaignAction::EAction::ABANDON_STAGE:
		if(srv.si && srv.si->campState)
		{
			auto scenarioNum = srv.si->campState->currentScenario() ? srv.si->campState->currentScenario()->getNum() : -1;
			logGlobal->info("ABANDON_STAGE request: scenario=%d draftLocked=%d lockedFaction=%d lockedHero=%d",
				scenarioNum,
				srv.si->campState->isDraftLocked() ? 1 : 0,
				srv.si->campState->getLockedFaction().getNum(),
				srv.si->campState->getLockedHero().getNum());
		}

		// Reuse runtime start info instead of initial one:
		// initial info may still contain placeholder draft values (e.g. NONE faction),
		// while runtime info already has concrete, valid player start selections.
		*srv.si = *srv.gh->gs->getStartInfo();

		for(const auto & entry : srv.si->playerInfos)
		{
			const auto & p = entry.second;
			if(!p.isControlledByHuman())
				continue;

			logGlobal->info("ABANDON_STAGE restored human player=%d castle=%d hero=%d",
				entry.first.getNum(),
				p.castle.getNum(),
				p.hero.getNum());
		}

		if(srv.si->campState && srv.si->campState->currentScenario())
		{
		srv.si->campState->setCurrentMap(*srv.si->campState->currentScenario());
		srv.si->campState->setCurrentMapBonuses({});
		srv.si->campState->refreshStageContentSeed(*srv.si->campState->currentScenario());
		// Clear fixed army records so they are re-captured from the hero's actual
		// starting army on the next launch (bonuses may have changed after re-pick).
		srv.si->campState->clearFixedHeroArmies();
		logGlobal->info("ABANDON_STAGE reset map bonuses, content seed, and fixed army for scenario=%d", srv.si->campState->currentScenario()->getNum());
		}

		// Deduct one life for roguelike campaigns (covers both manual Abandon and in-game defeat).
		if(srv.si->campState && srv.si->campState->isRoguelikeCampaign())
		{
			srv.si->campState->spendRoguelikeLife();

			if(srv.si->campState->hasBuiltInRule(RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS))
			{
				srv.si->campState->spendRoguelikeLife();
				logGlobal->info("ABANDON_STAGE: DOMINANCE_LIVES_NO_WALLS extra -1 life for non-dominance");
			}

			srv.si->campState->onAbandonOrLoss(srv.si->difficulty);

			logGlobal->info("ABANDON_STAGE: roguelike lives remaining = %d, auto-adventure win rate penalized (diff=%d)",
				srv.si->campState->getRoguelikeLives(), static_cast<int>(srv.si->difficulty));
		}

		srv.prepareToRestart();
		result = true;
		return;
	case LobbyCampaignAction::EAction::COMPLETE_STAGE_DEV:
	{
		auto humanPlayer = findHumanPlayer();
		if(!humanPlayer.isValidPlayer())
		{
			result = false;
			return;
		}

		PlayerCheated playerCheated;
		playerCheated.player = humanPlayer;
		playerCheated.winningCheatCode = true;
		srv.gh->sendAndApply(playerCheated);
		srv.gh->checkVictoryLossConditionsForPlayer(humanPlayer);
		result = true;
		return;
	}
	case LobbyCampaignAction::EAction::USE_COMPLETION_TICKET:
	{
		auto * campState = srv.gh->gs->getStartInfo()->campState.get();
		if(!campState || !campState->isRoguelikeCampaign())
		{ result = false; return; }

		if(campState->currentScenario()
			&& CampaignState::isBossStage(*campState->currentScenario()))
		{
			logGlobal->info("USE_COMPLETION_TICKET blocked: boss stage must be played manually");
			result = false;
			return;
		}

		if(!campState->hasRoguelikeTickets())
		{
			logGlobal->info("USE_COMPLETION_TICKET blocked: no tickets remaining");
			result = false;
			return;
		}

		{
			const int diff = std::clamp(static_cast<int>(srv.si->difficulty), 0, 4);
			const int winChance = campState->getAutoAdventureWinChance(diff);
			if(winChance < 20)
			{
				logGlobal->info("USE_COMPLETION_TICKET blocked: win chance %d%% < 20%%", winChance);
				result = false;
				return;
			}
		}

		campState->setCompletionTicketInProgress(true);
		if(srv.si->campState)
			srv.si->campState->spendRoguelikeTicket();

		logGlobal->info("USE_COMPLETION_TICKET: si tickets remaining = %d",
			srv.si->campState ? srv.si->campState->getRoguelikeTickets() : -1);

		auto humanPlayer = findHumanPlayer();
		if(!humanPlayer.isValidPlayer())
		{ result = false; return; }

		PlayerCheated playerCheated;
		playerCheated.player = humanPlayer;
		playerCheated.winningCheatCode = true;
		srv.gh->sendAndApply(playerCheated);
		srv.gh->checkVictoryLossConditionsForPlayer(humanPlayer);
		result = true;
		return;
	}
	case LobbyCampaignAction::EAction::AUTO_ADVENTURE_INGAME:
	{
		if(!srv.si || !srv.si->campState || !srv.si->campState->isRoguelikeCampaign())
		{
			result = false;
			return;
		}

		if(srv.si->campState->currentScenario()
			&& CampaignState::isBossStage(*srv.si->campState->currentScenario()))
		{
			logGlobal->info("AUTO_ADVENTURE_INGAME blocked: boss stage must be played manually");
			pack.autoAdventureWon = false;
			result = false;
			return;
		}

		const int diff = std::clamp(static_cast<int>(srv.si->difficulty), 0, 4);
		const int effectiveWinChance = srv.si->campState->getAutoAdventureWinChance(diff);
		CRandomGenerator rng;
		const int roll = rng.nextInt(0, 99);
		const bool won = (roll < effectiveWinChance);

		logGlobal->info("AUTO_ADVENTURE_INGAME: difficulty=%d winChance=%d%% roll=%d -> %s",
			diff, effectiveWinChance, roll, won ? "WIN" : "LOSE");

		pack.autoAdventureWon = won;

		if(won)
		{
			srv.gh->gs->getStartInfo()->campState->setAutoAdventureInProgress(true);

			auto humanPlayer = findHumanPlayer();
			if(!humanPlayer.isValidPlayer())
			{
				result = false;
				return;
			}

			PlayerCheated playerCheated;
			playerCheated.player = humanPlayer;
			playerCheated.winningCheatCode = true;
			srv.gh->sendAndApply(playerCheated);
			srv.gh->checkVictoryLossConditionsForPlayer(humanPlayer);
		}
		else
		{
			*srv.si = *srv.gh->gs->getStartInfo();

			if(srv.si->campState && srv.si->campState->currentScenario())
			{
				srv.si->campState->setCurrentMap(*srv.si->campState->currentScenario());
				srv.si->campState->setCurrentMapBonuses({});
				srv.si->campState->refreshStageContentSeed(*srv.si->campState->currentScenario());
				srv.si->campState->clearFixedHeroArmies();
			}

			if(srv.si->campState)
			{
				srv.si->campState->spendRoguelikeLife();
				if(srv.si->campState->hasBuiltInRule(RoguelikeBuiltInRuleType::DOMINANCE_LIVES_NO_WALLS))
					srv.si->campState->spendRoguelikeLife();
				pack.autoAdventureLivesLeft = srv.si->campState->getRoguelikeLives();
				logGlobal->info("AUTO_ADVENTURE_INGAME LOSE: lives remaining = %d", pack.autoAdventureLivesLeft);
			}

			srv.prepareToRestart();
		}

		result = true;
		return;
	}
	default:
		result = false;
		return;
	}
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyRestartGame(LobbyRestartGame & pack)
{
	for(const auto & connection : srv.activeConnections)
		connection->enterLobbyConnectionMode();
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyCampaignAction(LobbyCampaignAction & pack)
{
	if(pack.action == LobbyCampaignAction::EAction::ABANDON_STAGE
	|| pack.action == LobbyCampaignAction::EAction::REFRESH_BONUSES
	|| pack.action == LobbyCampaignAction::EAction::REMOVE_PERSISTENT_BONUS
	|| pack.action == LobbyCampaignAction::EAction::APPLY_ARMY_OVERFLOW_RESOLUTION
	|| pack.action == LobbyCampaignAction::EAction::PROMOTE_STAGE_RULE
	|| pack.action == LobbyCampaignAction::EAction::AUTO_ADVENTURE
	|| pack.action == LobbyCampaignAction::EAction::USE_COMPLETION_TICKET_LOBBY
	|| (pack.action == LobbyCampaignAction::EAction::AUTO_ADVENTURE_INGAME && !pack.autoAdventureWon))
		srv.updateAndPropagateLobbyState();
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyPrepareStartGame(LobbyPrepareStartGame & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyStartGame(LobbyStartGame & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ApplyOnServerNetPackVisitor::visitLobbyStartGame(LobbyStartGame & pack)
{
	try
	{
		srv.verifyStateBeforeStart(true);
	}
	catch(const std::exception &)
	{
		result = false;
		return;
	}
	
	// Server will prepare gamestate and we announce StartInfo to clients
	if(!srv.prepareToStartGame())
	{
		result = false;
		return;
	}
	
	pack.initializedStartInfo = std::make_shared<StartInfo>(*srv.gh->gameState().getInitialStartInfo());
	pack.initializedGameState = srv.gh->gs;
	result = true;
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyStartGame(LobbyStartGame & pack)
{
	srv.startGameImmediately();
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyChangeHost(LobbyChangeHost & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ApplyOnServerNetPackVisitor::visitLobbyChangeHost(LobbyChangeHost & pack)
{
	result = true;
}

void ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyChangeHost(LobbyChangeHost & pack)
{
	auto result = srv.passHost(pack.newHostConnectionId);
	
	if(!result)
	{
		logGlobal->error("passHost returned false. What does it mean?");
	}
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyChangePlayerOption(LobbyChangePlayerOption & pack)
{
	if(srv.isClientHost(connection->connectionID))
	{
		result = true;
		return;
	}

	if(vstd::contains(srv.getAllClientPlayers(connection->connectionID), pack.color))
	{
		result = true;
		return;
	}

	result = false;
}

void ApplyOnServerNetPackVisitor::visitLobbyChangePlayerOption(LobbyChangePlayerOption & pack)
{
	switch(pack.what)
	{
	case LobbyChangePlayerOption::TOWN_ID:
		srv.optionSetCastle(pack.color, FactionID(pack.value));
		break;
	case LobbyChangePlayerOption::TOWN:
		srv.optionNextCastle(pack.color, pack.value);
		break;
	case LobbyChangePlayerOption::HERO_ID:
		srv.optionSetHero(pack.color, HeroTypeID(pack.value));
		break;
	case LobbyChangePlayerOption::HERO:
		srv.optionNextHero(pack.color, pack.value);
		break;
	case LobbyChangePlayerOption::BONUS_ID:
		srv.optionSetBonus(pack.color, static_cast<PlayerStartingBonus>(pack.value));
		break;
	case LobbyChangePlayerOption::BONUS:
		srv.optionNextBonus(pack.color, pack.value);
		break;
	}
	
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetPlayer(LobbySetPlayer & pack)
{
	srv.setPlayer(pack.clickedColor);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetPlayerName(LobbySetPlayerName & pack)
{
	srv.setPlayerName(pack.color, pack.name);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetPlayerHandicap(LobbySetPlayerHandicap & pack)
{
	srv.setPlayerHandicap(pack.color, pack.handicap);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetSimturns(LobbySetSimturns & pack)
{
	srv.si->simturnsInfo = pack.simturnsInfo;
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetTurnTime(LobbySetTurnTime & pack)
{
	srv.si->turnTimerInfo = pack.turnTimerInfo;
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetExtraOptions(LobbySetExtraOptions & pack)
{
	srv.si->extraOptionsInfo = pack.extraOptionsInfo;
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetDifficulty(LobbySetDifficulty & pack)
{
	srv.si->difficulty = std::clamp<uint8_t>(pack.difficulty, 0, 4);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetRoguelikeQuickDominance(LobbySetRoguelikeQuickDominance & pack)
{
	if(srv.si && srv.si->campState)
		srv.si->campState->setQuickDominanceVictory(pack.enabled);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetRoguelikeAutoAdventure(LobbySetRoguelikeAutoAdventure & pack)
{
	if(srv.si && srv.si->campState)
		srv.si->campState->setAutoAdventureCheckbox(pack.enabled);
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbySetRoguelikeBuiltInRule(LobbySetRoguelikeBuiltInRule & pack)
{
	if(srv.si && srv.si->campState)
	{
		const auto & candidates = srv.si->campState->getBuiltInRuleCandidates();
		if(pack.ruleIndex < candidates.size())
			srv.si->campState->setBuiltInRule(candidates[pack.ruleIndex]);
	}
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyForceSetPlayer(LobbyForceSetPlayer & pack)
{
	srv.si->playerInfos[pack.targetPlayerColor].connectedPlayerIDs.insert(pack.targetConnectedPlayer);
	result = true;
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyPvPAction(LobbyPvPAction & pack)
{
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyPvPAction(LobbyPvPAction & pack)
{
	std::vector<FactionID> allowedTowns;

	for (auto const & factionID : LIBRARY->townh->getDefaultAllowed())
		if(std::find(pack.bannedTowns.begin(), pack.bannedTowns.end(), factionID) == pack.bannedTowns.end())
			allowedTowns.push_back(factionID);

	std::vector<FactionID> randomFaction1;
	std::sample(allowedTowns.begin(), allowedTowns.end(), std::back_inserter(randomFaction1), 1, std::mt19937{std::random_device{}()});
	std::vector<FactionID> randomFaction2;
	std::sample(allowedTowns.begin(), allowedTowns.end(), std::back_inserter(randomFaction2), 1, std::mt19937{std::random_device{}()});

	MetaString txt;

	switch(pack.action) {
		case LobbyPvPAction::COIN:
			txt.appendTextID("vcmi.lobby.pvp.coin.hover");
			txt.appendRawString(" - " + std::to_string(CRandomGenerator::getDefault().nextInt(1)));
			srv.announceTxt(txt);
			break;
		case LobbyPvPAction::RANDOM_TOWN:
			if(!allowedTowns.size())
				break;
			txt.appendTextID("core.overview.3");
			txt.appendRawString(" - ");
			txt.appendTextID(LIBRARY->townh->getById(randomFaction1[0])->getNameTextID());
			srv.announceTxt(txt);
			break;
		case LobbyPvPAction::RANDOM_TOWN_VS:
			if(!allowedTowns.size())
				break;
			txt.appendTextID("core.overview.3");
			txt.appendRawString(" - ");
			txt.appendTextID(LIBRARY->townh->getById(randomFaction1[0])->getNameTextID());
			txt.appendRawString(" ");
			txt.appendTextID("vcmi.lobby.pvp.versus");
			txt.appendRawString(" ");
			txt.appendTextID(LIBRARY->townh->getById(randomFaction2[0])->getNameTextID());
			srv.announceTxt(txt);
			break;
	}
	result = true;
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbyDelete(LobbyDelete & pack)
{
	result = srv.isClientHost(connection->connectionID);
}

void ClientPermissionsCheckerNetPackVisitor::visitLobbySetBattleOnlyModeStartInfo(LobbySetBattleOnlyModeStartInfo & pack)
{
	result = true;
}

void ApplyOnServerNetPackVisitor::visitLobbyDelete(LobbyDelete & pack)
{
	if(pack.type == LobbyDelete::EType::SAVEGAME || pack.type == LobbyDelete::EType::RANDOMMAP)
	{
		auto res = ResourcePath(pack.name, pack.type == LobbyDelete::EType::SAVEGAME ? EResType::SAVEGAME : EResType::MAP);
		auto name = CResourceHandler::get()->getResourceName(res);
		if (!name)
		{
			logGlobal->error("Failed to find resource with name '%s'", res.getOriginalName());
			return;
		}

		boost::system::error_code ec;
		auto file = boost::filesystem::canonical(*name, ec);

		if (ec)
		{
			logGlobal->error("Failed to delete file '%s'. Reason: %s", res.getOriginalName(), ec.message());
		}
		else
		{
			boost::filesystem::remove(file);
			if(boost::filesystem::is_empty(file.parent_path()))
				boost::filesystem::remove(file.parent_path());
		}
	}
	else if(pack.type == LobbyDelete::EType::SAVEGAME_FOLDER)
	{
		auto res = ResourcePath("Saves/" + pack.name, EResType::DIRECTORY);
		auto name = CResourceHandler::get()->getResourceName(res);
		if (!name)
		{
			logGlobal->error("Failed to find folder with name '%s'", res.getOriginalName());
			return;
		}

		boost::system::error_code ec;
		auto folder = boost::filesystem::canonical(*name);
		if (ec)
		{
			logGlobal->error("Failed to delete folder '%s'. Reason: %s", res.getOriginalName(), ec.message());
		}
		else
		{
			boost::filesystem::remove_all(folder);
		}
	}

	LobbyUpdateState lus;
	lus.state = srv;
	lus.refreshList = true;
	srv.announcePack(lus);
}
