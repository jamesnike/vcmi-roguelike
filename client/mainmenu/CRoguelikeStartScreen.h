/*
 * CRoguelikeStartScreen.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../windows/CWindowObject.h"
#include "../../lib/filesystem/ResourcePath.h"
#include "../../lib/constants/EntityIdentifiers.h"

VCMI_LIB_NAMESPACE_BEGIN
class CampaignState;
VCMI_LIB_NAMESPACE_END

class CButton;
class CToggleButton;
class CComponent;
class CTextBox;
class CLabel;
class CAnimImage;
class LRClickableArea;
class TransparentFilledRectangle;

/// Pre-lobby start screen for the roguelike campaign.
/// Lets the player choose difficulty, starting faction, and starting hero
/// before entering the campaign bonus-selection lobby.
class CRoguelikeStartScreen : public CWindowObject
{
	/// A clickable card used for faction or hero selection.
	class SelectionCard : public CIntObject
	{
		bool selected = false;
		std::shared_ptr<CAnimImage> cardImage;
		std::shared_ptr<CLabel>     cardLabel;
		std::function<void()>        onSelect;

	public:
		SelectionCard(Point topLeft, int cardW, int cardH,
		              const AnimationPath & anim, int frame,
		              const std::string & label,
		              std::function<void()> selectCallback);

		void setSelected(bool s);
		bool isSelected() const { return selected; }
		void showAll(Canvas & to) override;
		void clickReleased(const Point & cursorPosition) override;
		void showPopupWindow(const Point & cursorPosition) override;

		std::string                  popupText;
		std::shared_ptr<CComponent>  popupComp;
	};

	std::shared_ptr<CampaignState> campaign;

	int selectedDifficulty = 2; // default: Rook (Normal)
	int selectedFactionIdx = -1;
	int selectedHeroIdx    = -1;

	std::vector<FactionID>  factionChoices;
	std::vector<HeroTypeID> heroChoices;

	// Misc static widgets (ownership only, no direct access needed)
	std::vector<std::shared_ptr<CIntObject>> ownedWidgets;

	// Right-side panel
	std::shared_ptr<CPicture> panelBg;

	// Difficulty row
	std::array<std::shared_ptr<CAnimImage>,      5> diffIcons;
	std::array<std::shared_ptr<LRClickableArea>, 5> diffAreas;
	std::shared_ptr<CTextBox> diffDescription;

	// Faction / hero selection
	std::vector<std::shared_ptr<SelectionCard>> factionCards;
	std::vector<std::shared_ptr<SelectionCard>> heroCards;

	// Hero details panel (rebuilt whenever hero, faction, or difficulty changes)
	std::vector<std::shared_ptr<CIntObject>> heroDetailWidgets;

	// Quick Dominance Victory option
	std::shared_ptr<CToggleButton> checkboxQuickDominance;
	bool quickDominanceEnabled = true;

	// Auto Adventure option
	std::shared_ptr<CToggleButton> checkboxAutoAdventure;
	std::shared_ptr<CLabel> labelAutoAdventureProb;
	bool autoAdventureEnabled = true;

	// Bottom buttons
	std::shared_ptr<CButton> buttonStart;
	std::shared_ptr<CButton> buttonBack;

	void buildDifficultySection();
	void buildFactionSection();
	void buildHeroSection();

	void onDifficultySelected(int d);
	void onFactionSelected(int idx);
	void onHeroSelected(int idx);

	void rebuildHeroCards();
	void rebuildHeroDetails();
	void updateStartButton();

	std::string getDifficultyDescription(int d) const;
	std::string getStartingResourcesText() const;

	void showAll(Canvas & to) override;
	void onStart();
	void onBack();

public:
	explicit CRoguelikeStartScreen(std::shared_ptr<CampaignState> campaign);
};
