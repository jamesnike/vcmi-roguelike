/*
 * CBonusSelection.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <memory>
#include <set>
#include <vector>

#include "../windows/CWindowObject.h"

#include "../lib/campaign/CampaignBonus.h"
#include "../lib/campaign/CampaignConstants.h"
#include "../lib/filesystem/ResourcePath.h"

VCMI_LIB_NAMESPACE_BEGIN

class CampaignState;
class CampaignRegions;

VCMI_LIB_NAMESPACE_END

class CButton;
class CToggleButton;
class CTextBox;
class CToggleGroup;
class CAnimImage;
class CLabel;
class CFlagBox;
class ISelectionScreenInfo;
class ExtraOptionsTab;
class VideoWidgetOnce;
class CBonusSelection;
class LRClickableArea;
class CHeroCarryoverPanel;

/// Per-session staging area for army overflow resolution.
/// Defined in CBonusSelection.cpp. Only shared_ptr is used in this header.
struct ArmyResolutionPending;

/// Campaign screen where you can choose one out of three starting bonuses
class CBonusSelection : public CWindowObject
{
public:
	std::shared_ptr<CampaignState> getCampaign() const;
	CBonusSelection();

	class CRegion
		: public CIntObject
	{
		std::shared_ptr<CPicture> graphicsNotSelected;
		std::shared_ptr<CPicture> graphicsSelected;
		std::shared_ptr<CPicture> graphicsStriped;
		CampaignScenarioID idOfMapAndRegion;
		bool accessible; // false if region should be striped
		bool selectable; // true if region should be selectable
		bool labelOnly;
		std::shared_ptr<CLabel> label;
		struct BlinkAnim
		{
			uint32_t msPassed;
			uint32_t count;
			bool state;
		} blinkAnim;
	public:
		CRegion(CampaignScenarioID id, bool accessible, bool selectable, bool labelOnly, const CampaignRegions & campDsc);
		void updateState(bool disableAll = false);
		void tick(uint32_t msPassed) override;
		void clickReleased(const Point & cursorPosition) override;
		void showPopupWindow(const Point & cursorPosition) override;
	};

	void createBonusesIcons();
	void updateAfterStateChange();
	std::string getCreatureNameForTier(int tier) const;
	std::string getBonusShortText(const CampaignBonus & bonus) const;
	std::string getBonusDisplayText(const CampaignBonus & bonus) const;
	bool promptMissingBonusSelection();
	/// Returns true if an overflow popup was shown (caller should return early and wait).
	bool promptArmyOverflowResolution();

	/// Recursive helper: show one deletion-popup step with the given set of locally-pending
	/// actions already simulated. Pushes another popup if army still overflows after the
	/// user's choice; otherwise commits all pending changes to the server in one batch.
	bool doArmyOverflowStep(std::shared_ptr<ArmyResolutionPending> pending);
	void refreshBonusSummary();
	/// Combined bonuses for the left hero panel: persistent + current stage (same logic as refreshBonusSummary).
	std::vector<CampaignBonus> getBonusesForHeroPanel() const;

	// Event handlers
	void goBack();
	void startMap();
	void restartMap();
	void increaseDifficulty();
	void decreaseDifficulty();

	std::shared_ptr<CPicture> panelBackground;
	std::shared_ptr<CButton> buttonStart;
	std::shared_ptr<CButton> buttonRestart;
	std::shared_ptr<CButton> buttonBack;
	std::shared_ptr<CButton> buttonVideo;
	std::shared_ptr<CLabel> campaignName;
	std::shared_ptr<CLabel> labelCampaignDescription;
	std::shared_ptr<CTextBox> campaignDescription;
	std::shared_ptr<CLabel> mapName;
	std::shared_ptr<CLabel> labelMapDescription;
	std::shared_ptr<CTextBox> mapDescription;
	std::shared_ptr<CTextBox> stageRulesBox;
	std::shared_ptr<LRClickableArea> stageRulesClickArea;
	std::string stageRulesPopupText;
	std::shared_ptr<CLabel> bossLabel;
	std::shared_ptr<CTextBox> bossDescBox;
	std::shared_ptr<CTextBox> bossMechanicsBox;
	std::vector<std::shared_ptr<CRegion>> regions;
	std::shared_ptr<CFlagBox> flagbox;

	std::shared_ptr<CLabel> labelChooseBonus;
	std::vector<std::shared_ptr<CToggleGroup>> groupBonuses;
	std::vector<int> selectedBonuses;
	CampaignScenarioID lastBonusScenario = CampaignScenarioID::NONE; // tracks which scenario selectedBonuses belongs to
	size_t lastBonusListHash = 0; // hash of bonusesToChoose content; reset selectedBonuses when it changes (e.g. ABANDON_STAGE re-rolls)

	// Refresh reroll tracking
	int32_t refreshSpentGold = 0;
	int32_t refreshSpentOre = 0;
	int32_t refreshSpentWood = 0;
	int64_t refreshSpentExp = 0;
	int32_t prevRefreshCostGold = 0; // cached cumulative costs from all previous stages
	int32_t prevRefreshCostOre = 0;
	int32_t prevRefreshCostWood = 0;
	int64_t prevRefreshCostExp = 0;
	std::set<size_t> usedPoolGroups; // indices of pool groups already consumed by refresh
	std::vector<size_t> groupDisplayStart; // per-group: start index in bonusesToChoose for currently displayed options

	std::vector<std::shared_ptr<CIntObject>> activeRefreshWidgets; // kept alive while popup is open

	int32_t getAccumulatedGold() const;
	int32_t getAccumulatedOre() const;
	int32_t getAccumulatedWood() const;
	int64_t getAccumulatedExp() const;
	void resetRefreshState();
	int selectedDraftFaction = -1;
	int selectedDraftHero = -1;
	int selectedDraftRuleIndex = -1;
	bool pendingBonusRefresh = false; // true after draft; waits for server to re-roll bonuses with faction known
	bool pendingAutoAdventure = false; // true when auto adventure is waiting for bonus selection to complete
	bool pendingAutoAdventureFallback = false; // true when auto adventure should fall back to manual play on failure
	bool pendingArmyOverflowResolution = false; // true while we wait for server to acknowledge all army-overflow removals
	int  pendingArmyRemovalCount = 0;           // number of REMOVE_PERSISTENT_BONUS packets still in flight
	std::shared_ptr<CLabel> labelDifficulty;
	std::array<std::shared_ptr<CAnimImage>, 5> difficultyIcons;
	std::array<std::shared_ptr<LRClickableArea>, 5> difficultyIconAreas;
	std::shared_ptr<CButton> buttonDifficultyLeft;
	std::shared_ptr<CButton> buttonDifficultyRight;

	// Quick Dominance Victory — roguelike campaigns only
	std::shared_ptr<CToggleButton> checkboxQuickDominance;
	std::shared_ptr<CLabel> labelQuickDominance;

	// Auto Adventure checkbox — roguelike campaigns only
	std::shared_ptr<CToggleButton> checkboxAutoAdventure;
	std::shared_ptr<CLabel> labelAutoAdventure;
	std::shared_ptr<CLabel> labelAutoAdventureProb;

	std::shared_ptr<CAnimImage> iconsMapSizes;

	std::shared_ptr<ExtraOptionsTab> tabExtraOptions;
	std::shared_ptr<CButton> buttonExtraOptions;

	std::shared_ptr<CIntObject> heroCarryoverPanel;
};
