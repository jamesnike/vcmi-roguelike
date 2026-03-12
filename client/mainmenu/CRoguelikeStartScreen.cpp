/*
 * CRoguelikeStartScreen.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CRoguelikeStartScreen.h"

#include "CMainMenu.h"

#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../CServerHandler.h"
#include "../gui/Shortcut.h"
#include "../gui/WindowHandler.h"
#include "../render/Canvas.h"
#include "../render/Colors.h"
#include "../widgets/Buttons.h"
#include "../widgets/GraphicalPrimitiveCanvas.h"
#include "../widgets/Images.h"
#include "../widgets/MiscWidgets.h"
#include "../widgets/TextControls.h"
#include "../widgets/CComponent.h"
#include "../windows/GUIClasses.h"
#include "../windows/InfoWindows.h"

#include "../../lib/campaign/CampaignBonus.h"
#include "../../lib/campaign/CampaignState.h"
#include "../../lib/entities/artifact/CArtifact.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CFaction.h"
#include "../../lib/entities/faction/CTown.h"
#include "../../lib/entities/hero/CHero.h"
#include "../../lib/entities/hero/CHeroClass.h"
#include "../../lib/entities/hero/CHeroHandler.h"
#include "../../lib/CCreatureHandler.h"
#include "../../lib/CSkillHandler.h"
#include "../../lib/spells/CSpellHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/texts/CGeneralTextHandler.h"

// ── Panel geometry (identical to CBonusSelection right-side panel) ────────────
static constexpr int PANEL_X  = 456;
static constexpr int PANEL_Y  = 6;
static constexpr int PANEL_CX = PANEL_X + 172; // horizontal centre of the ~344 px panel

// ═════════════════════════════════════════════════════════════════════════════
// SelectionCard
// ═════════════════════════════════════════════════════════════════════════════

CRoguelikeStartScreen::SelectionCard::SelectionCard(
	Point topLeft, int cardW, int cardH,
	const AnimationPath & anim, int frame,
	const std::string & label,
	std::function<void()> selectCallback)
	: CIntObject(LCLICK | SHOW_POPUP, topLeft)   // sets pos.x/y to topLeft; auto-adds to parent
	, onSelect(std::move(selectCallback))
{
	OBJECT_CONSTRUCTION;   // children now auto-added to SelectionCard
	pos.w = cardW;
	pos.h = cardH;

	// Portrait / icon image — created at (0, 4) relative to this card.
	// addChild(true) adjusts child.pos by this->pos.topLeft() = topLeft,
	// so the image ends up at absolute (topLeft.x, topLeft.y + 4) before
	// the CAnimImage ctor adds its own x/y offsets (both are 0 here).
	cardImage = std::make_shared<CAnimImage>(anim, frame, 0, 0, 4);

	// Now center horizontally now that we know the actual image width.
	const int imgRelX = (cardW - static_cast<int>(cardImage->pos.w)) / 2;
	if(imgRelX > 0)
		cardImage->moveBy(Point(imgRelX, 0));

	// Label below the image.
	const int lblRelY = 4 + static_cast<int>(cardImage->pos.h) + 3;
	cardLabel = std::make_shared<CLabel>(cardW / 2, lblRelY,
	                                      FONT_TINY, ETextAlignment::TOPCENTER,
	                                      Colors::WHITE, label, cardW - 4);
}

void CRoguelikeStartScreen::SelectionCard::setSelected(bool s)
{
	selected = s;
	redraw();
}

void CRoguelikeStartScreen::SelectionCard::showAll(Canvas & to)
{
	CIntObject::showAll(to);
	const ColorRGBA border = selected
		? Colors::BRIGHT_YELLOW
		: ColorRGBA(70, 70, 70, 255);
	to.drawBorder(pos, border, 2);
}

void CRoguelikeStartScreen::SelectionCard::clickReleased(const Point &)
{
	if(onSelect)
		onSelect();
}

void CRoguelikeStartScreen::SelectionCard::showPopupWindow(const Point &)
{
	if(popupText.empty())
		return;
	if(popupComp)
		CRClickPopup::createAndPush(popupText, popupComp);
	else
		CRClickPopup::createAndPush(popupText);
}

// ═════════════════════════════════════════════════════════════════════════════
// CRoguelikeStartScreen — construction
// ═════════════════════════════════════════════════════════════════════════════

CRoguelikeStartScreen::CRoguelikeStartScreen(std::shared_ptr<CampaignState> camp)
	: CWindowObject(BORDERED), campaign(std::move(camp))
{
	fprintf(stderr, "[RLSS] ===== CRoguelikeStartScreen CONSTRUCTOR START =====\n");
	fflush(stderr);
	logGlobal->warn("[DEBUG] CRoguelikeStartScreen constructor START");
	OBJECT_CONSTRUCTION;

	fprintf(stderr, "[RLSS] setBackground...\n"); fflush(stderr);
	setBackground(ImagePath::builtin("CAMPBACK"));
	fprintf(stderr, "[RLSS] panelBg...\n"); fflush(stderr);
	panelBg = std::make_shared<CPicture>(ImagePath::builtin("CAMPBRF.BMP"), PANEL_X, PANEL_Y);

	// Generate the three random faction choices before any UI is built
	fprintf(stderr, "[RLSS] getDraftFactionChoices...\n"); fflush(stderr);
	factionChoices = campaign->getDraftFactionChoices();

	fprintf(stderr, "[RLSS] buildDifficultySection...\n"); fflush(stderr);
	buildDifficultySection();
	fprintf(stderr, "[RLSS] buildFactionSection...\n"); fflush(stderr);
	buildFactionSection();
	fprintf(stderr, "[RLSS] buildHeroSection...\n"); fflush(stderr);
	buildHeroSection();

	fprintf(stderr, "[RLSS] buttons...\n"); fflush(stderr);
	buttonStart = std::make_shared<CButton>(
		Point(475, 536), AnimationPath::builtin("CBBEGIB.DEF"),
		CButton::tooltip(), [this](){ onStart(); }, EShortcut::GLOBAL_ACCEPT);

	buttonBack = std::make_shared<CButton>(
		Point(624, 536), AnimationPath::builtin("CBCANCB.DEF"),
		CButton::tooltip(), [this](){ onBack(); }, EShortcut::GLOBAL_CANCEL);

	updateStartButton();
	fprintf(stderr, "[RLSS] ===== CRoguelikeStartScreen CONSTRUCTOR DONE =====\n"); fflush(stderr);
}

// ─────────────────────────────────────────────────────────────────────────────
// Layout builders  (all called from constructor inside OBJECT_CONSTRUCTION)
// ─────────────────────────────────────────────────────────────────────────────

void CRoguelikeStartScreen::buildDifficultySection()
{
	// ── Title ────────────────────────────────────────────────────────────────
	ownedWidgets.push_back(
		std::make_shared<CLabel>(PANEL_CX, 26, FONT_BIG, ETextAlignment::CENTER,
		                         Colors::YELLOW, "Roguelike Campaign"));

	// ── Layout: QDV checkbox on the LEFT, difficulty icons on the RIGHT ───────
	// The 5 difficulty icons are shifted right so the left ~110 px are free for QDV.
	//   DIFF_X0 = 570  (was 464)
	//   DIFF_STEP = 46 (was 58; more compact so all 5 icons still fit by x=800)
	//   Icon left edges:  570, 616, 662, 708, 754  → last right edge ≈ 798
	//   Center of icon group ≈ 684 → "Choose Difficulty" label placed there.
	static constexpr int DIFF_Y    = 76;
	static constexpr int DIFF_X0   = 570;
	static constexpr int DIFF_STEP = 46;
	static constexpr int DIFF_LABEL_X = 684; // approx centre of shifted icon group

	ownedWidgets.push_back(
		std::make_shared<CLabel>(DIFF_LABEL_X, 58, FONT_SMALL, ETextAlignment::CENTER,
		                         Colors::WHITE, "Choose Difficulty"));

	for(int b = 0; b < 5; ++b)
	{
		diffIcons[b] = std::make_shared<CAnimImage>(
			AnimationPath::builtinTODO("GSPBUT" + std::to_string(b + 3) + ".DEF"),
			0, 0, DIFF_X0 + b * DIFF_STEP, DIFF_Y);

		const Rect iconRect = diffIcons[b]->pos - pos.topLeft();
		const int  capturedB = b;
		diffAreas[b] = std::make_shared<LRClickableArea>(
			iconRect,
			[this, capturedB](){ onDifficultySelected(capturedB); },
			[capturedB](){
				CRClickPopup::createAndPush(LIBRARY->generaltexth->zelp[24 + capturedB].second);
			});
	}

	// ── Quick Dominance Victory checkbox ─────────────────────────────────────
	// Placed at the same height as the difficulty icons, in the space to their LEFT.
	static constexpr int QDV_X = PANEL_X + 4; // x = 460
	fprintf(stderr, "[RLSS] Creating QDV checkbox at (%d,%d)\n", QDV_X, DIFF_Y); fflush(stderr);
	logGlobal->warn("[DEBUG] Creating QDV checkbox at ({},{})", QDV_X, DIFF_Y);
	// DEBUG: large red rectangle to confirm position/rendering
	ownedWidgets.push_back(std::make_shared<TransparentFilledRectangle>(
		Rect(QDV_X, DIFF_Y, 100, 40), ColorRGBA(255, 0, 0, 180)));
	fprintf(stderr, "[RLSS] Red rect created at (%d,%d,100,40)\n", QDV_X, DIFF_Y); fflush(stderr);
	checkboxQuickDominance = std::make_shared<CToggleButton>(
		Point(QDV_X, DIFF_Y),
		AnimationPath::builtin("lobby/checkboxSmall"),
		CButton::tooltip("Quick Dominance Victory",
		    "After 2 weeks, win automatically if your strongest hero+army\n"
		    "exceeds 125% of the AI's strongest army strength."),
		[this](bool on){ quickDominanceEnabled = on; });
	checkboxQuickDominance->setSelected(true); // default: on

	// Two-line label below checkbox so it fits in the narrow left space
	ownedWidgets.push_back(std::make_shared<CLabel>(
		QDV_X, DIFF_Y + 20, FONT_TINY, ETextAlignment::TOPLEFT,
		Colors::YELLOW, "Dominance"));
	ownedWidgets.push_back(std::make_shared<CLabel>(
		QDV_X, DIFF_Y + 30, FONT_TINY, ETextAlignment::TOPLEFT,
		Colors::YELLOW, "Victory"));
	logGlobal->warn("[DEBUG] QDV checkbox created, pos=({},{},100,40)", QDV_X, DIFF_Y);

	// ── Auto Adventure checkbox ─────────────────────────────────────────────
	static constexpr int AA_Y = DIFF_Y + 42;
	checkboxAutoAdventure = std::make_shared<CToggleButton>(
		Point(QDV_X, AA_Y),
		AnimationPath::builtin("lobby/checkboxSmall"),
		CButton::tooltip("Auto Adventure",
		    "When enabled, clicking Start will first attempt to auto-complete\n"
		    "the stage based on a probability roll. If it fails, you play manually."),
		[this](bool on){ autoAdventureEnabled = on; });
	checkboxAutoAdventure->setSelected(true);

	ownedWidgets.push_back(std::make_shared<CLabel>(
		QDV_X, AA_Y + 20, FONT_TINY, ETextAlignment::TOPLEFT,
		Colors::YELLOW, "Auto"));
	ownedWidgets.push_back(std::make_shared<CLabel>(
		QDV_X, AA_Y + 30, FONT_TINY, ETextAlignment::TOPLEFT,
		Colors::YELLOW, "Adventure"));

	const int winChance = campaign->getAutoAdventureWinChance(selectedDifficulty);
	labelAutoAdventureProb = std::make_shared<CLabel>(
		QDV_X + 55, AA_Y + 25, FONT_TINY, ETextAlignment::TOPLEFT,
		Colors::WHITE, "Win: " + std::to_string(winChance) + "%");

	// ── Description text (resources + rarity info for selected difficulty) ──
	diffDescription = std::make_shared<CTextBox>(
		getDifficultyDescription(selectedDifficulty),
		Rect(PANEL_X + 10, 135, 326, 58),
		0, FONT_SMALL, ETextAlignment::CENTER, Colors::WHITE);

	// ── Sub-caption ──────────────────────────────────────────────────────────
	ownedWidgets.push_back(
		std::make_shared<CLabel>(PANEL_CX, 193, FONT_TINY, ETextAlignment::CENTER,
		                         ColorRGBA(150, 150, 150, 255),
		                         "Harder = fewer starting resources  |  higher-rarity bonuses"));

	// ── Boss type display ────────────────────────────────────────────────────
	const auto bossType = campaign->getRoguelikeBossType();
	auto bossName = getBossDisplayName(bossType);
	ownedWidgets.push_back(
		std::make_shared<CLabel>(PANEL_CX, 208, FONT_SMALL, ETextAlignment::CENTER,
		                         Colors::ORANGE, "Final Boss: " + bossName));
	ownedWidgets.push_back(
		std::make_shared<CTextBox>(getBossDescription(bossType),
		                           Rect(PANEL_X + 10, 220, 326, 36),
		                           0, FONT_TINY, ETextAlignment::CENTER, Colors::WHITE));
}

void CRoguelikeStartScreen::buildFactionSection()
{
	ownedWidgets.push_back(
		std::make_shared<CLabel>(PANEL_CX, 258, FONT_SMALL, ETextAlignment::CENTER,
		                         Colors::WHITE, "Choose Starting Faction"));

	// 3 faction cards — each 88 × 72 px, centres at x = 534, 628, 722.
	static constexpr int FC_W    = 88;
	static constexpr int FC_H    = 72;
	static constexpr int FC_Y    = 272;
	static constexpr int FC_STEP = 94;
	static constexpr int FC_CX0  = PANEL_CX - FC_STEP; // centre of first card = 534

	factionCards.clear();
	for(int i = 0; i < static_cast<int>(factionChoices.size()); ++i)
	{
		const FactionID fid     = factionChoices[i];
		const auto *    faction = fid.toFaction();
		if(!faction || !faction->town)
			continue;

		// ITPA adventure-map town icon (no-fort variant; +2 skips two generic frames)
		const int    frame = faction->town->clientInfo.icons[0][0] + 2;
		const std::string name = faction->getNameTranslated();
		const int capturedI    = i;

		const Point topLeft(FC_CX0 + i * FC_STEP - FC_W / 2, FC_Y);
		auto card = std::make_shared<SelectionCard>(
			topLeft, FC_W, FC_H,
			AnimationPath::builtin("ITPA"), frame,
			name,
			[this, capturedI](){ onFactionSelected(capturedI); });

		card->popupText = name + "\n\n" + faction->getDescriptionTranslated();
		factionCards.push_back(card);
	}
}

void CRoguelikeStartScreen::buildHeroSection()
{
	ownedWidgets.push_back(
		std::make_shared<CLabel>(PANEL_CX, 358, FONT_SMALL, ETextAlignment::CENTER,
		                         Colors::WHITE, "Choose Starting Hero"));

	rebuildHeroCards();   // initially empty (no faction chosen yet)
	rebuildHeroDetails(); // show details panel (mostly empty on first load)
}

// ─────────────────────────────────────────────────────────────────────────────
// Event handlers
// ─────────────────────────────────────────────────────────────────────────────

void CRoguelikeStartScreen::onDifficultySelected(int d)
{
	if(d == selectedDifficulty)
		return;
	selectedDifficulty = d;
	diffDescription->setText(getDifficultyDescription(d));
	if(labelAutoAdventureProb)
		labelAutoAdventureProb->setText("Win: " + std::to_string(campaign->getAutoAdventureWinChance(d)) + "%");
	rebuildHeroDetails(); // starting resources depend on difficulty
	redraw(); // triggers showAll() to update the difficulty icon border
}

void CRoguelikeStartScreen::onFactionSelected(int idx)
{
	if(selectedFactionIdx == idx)
		return;

	selectedFactionIdx = idx;
	selectedHeroIdx    = -1;

	for(int i = 0; i < static_cast<int>(factionCards.size()); ++i)
		factionCards[i]->setSelected(i == selectedFactionIdx);

	heroChoices = campaign->getDraftHeroChoices(factionChoices[idx]);
	rebuildHeroCards();
	rebuildHeroDetails();
	updateStartButton();
}

void CRoguelikeStartScreen::onHeroSelected(int idx)
{
	if(selectedHeroIdx == idx)
		return;
	selectedHeroIdx = idx;

	for(int i = 0; i < static_cast<int>(heroCards.size()); ++i)
		heroCards[i]->setSelected(i == selectedHeroIdx);

	rebuildHeroDetails();
	updateStartButton();
}

void CRoguelikeStartScreen::rebuildHeroCards()
{
	// Clearing destroys the shared_ptrs → SelectionCard dtors run
	// → each card's CIntObject dtor calls parent->removeChild(this) automatically.
	heroCards.clear();

	if(heroChoices.empty())
		return;

	// Hero portrait cards — PortraitsLarge frames are 58 × 64 px.
	// Card centres at x = 534, 628, 722  (same spacing as faction cards).
	static constexpr int HC_W    = 72;
	static constexpr int HC_H    = 84;
	static constexpr int HC_Y    = 372;
	static constexpr int HC_STEP = 94;
	static constexpr int HC_CX0  = PANEL_CX - HC_STEP; // 534

	// ObjectConstruction pushes 'this' (CRoguelikeStartScreen) so that new
	// SelectionCards auto-add themselves as children via addChild(true).
	OBJECT_CONSTRUCTION;

	int cardSlot = 0;
	for(int i = 0; i < static_cast<int>(heroChoices.size()); ++i)
	{
		const HeroTypeID hid  = heroChoices[i];
		const auto *     hero = hid.toHeroType();
		if(!hero || !hero->heroClass || hero->getIconIndex() < 0 || hero->getNameTranslated().empty())
		{
			logGlobal->warn("Roguelike UI: skipping hero %d (broken data)", hid.getNum());
			continue;
		}

		const int    frame = hero->getIconIndex();
		const std::string name  = hero->getNameTranslated();
		const int capturedI    = i;

		const Point topLeft(HC_CX0 + cardSlot * HC_STEP - HC_W / 2, HC_Y);
		auto card = std::make_shared<SelectionCard>(
			topLeft, HC_W, HC_H,
			AnimationPath::builtin("PortraitsLarge"), frame,
			name,
			[this, capturedI](){ onHeroSelected(capturedI); });

		card->popupText = name + "\n\n"
		                + hero->getSpecialtyNameTranslated() + ": "
		                + hero->getSpecialtyDescriptionTranslated();
		card->popupComp = std::make_shared<CComponent>(ComponentType::HERO_PORTRAIT, hid);

		heroCards.push_back(std::move(card));
		++cardSlot;
	}

	redraw();
}

// ─────────────────────────────────────────────────────────────────────────────
// Hero details panel
// ─────────────────────────────────────────────────────────────────────────────

void CRoguelikeStartScreen::rebuildHeroDetails()
{
	heroDetailWidgets.clear();

	static constexpr int HD_X  = 5;
	static constexpr int HD_W  = 446;
	static constexpr int HD_Y  = 5;

	const ColorRGBA BG  {  0,   0,   0, 160};
	const ColorRGBA BORD{100,  80,  60, 255};
	const ColorRGBA HCOL = Colors::YELLOW;
	const ColorRGBA TCOL = Colors::WHITE;

	const bool hasHero = (selectedHeroIdx >= 0 && selectedHeroIdx < static_cast<int>(heroChoices.size()));
	const HeroTypeID selHero  = hasHero ? heroChoices[selectedHeroIdx] : HeroTypeID::NONE;
	const CHero *    heroType = (hasHero && selHero.isValid()) ? selHero.toHeroType() : nullptr;
	const auto & persistentBonuses = campaign->getPersistentBonuses();

	{
		OBJECT_CONSTRUCTION;

		if(!hasHero)
		{
			heroDetailWidgets.push_back(std::make_shared<TransparentFilledRectangle>(
				Rect(HD_X, HD_Y, HD_W, 80), BG, BORD));
			heroDetailWidgets.push_back(std::make_shared<CLabel>(
				HD_X + HD_W / 2, HD_Y + 30, FONT_MEDIUM, ETextAlignment::CENTER,
				Colors::YELLOW, "Select hero to view details"));
			redraw();
			return;
		}

		int y = HD_Y;

		auto addSectionBg = [&](int sy, int sh)
		{
			heroDetailWidgets.push_back(std::make_shared<TransparentFilledRectangle>(
				Rect(HD_X, sy, HD_W, sh), BG, BORD));
		};
		auto addTitle = [&](int sy, const std::string & title)
		{
			heroDetailWidgets.push_back(std::make_shared<CLabel>(
				HD_X + HD_W / 2, sy + 4, FONT_TINY, ETextAlignment::CENTER, HCOL, title, HD_W));
		};

		// ── 1. Hero portrait + name/class ────────────────────────────────────
		{
			const int H = 70;
			addSectionBg(y, H);
			if(heroType)
			{
				heroDetailWidgets.push_back(std::make_shared<CAnimImage>(
					AnimationPath::builtin("PortraitsLarge"),
					heroType->getIconIndex(), 0, HD_X + 5, y + 4));

				heroDetailWidgets.push_back(std::make_shared<CLabel>(
					HD_X + 75, y + 8, FONT_MEDIUM, ETextAlignment::TOPLEFT,
					TCOL, heroType->getNameTranslated(), HD_W - 82));

				if(heroType->heroClass)
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						HD_X + 75, y + 26, FONT_SMALL, ETextAlignment::TOPLEFT,
						TCOL, heroType->heroClass->getNameTranslated(), HD_W - 82));

				heroDetailWidgets.push_back(std::make_shared<CLabel>(
					HD_X + 75, y + 44, FONT_TINY, ETextAlignment::TOPLEFT,
					Colors::YELLOW, "Starting hero", HD_W - 82));
			}
			y += H + 2;
		}

		// ── 2. Primary skills ────────────────────────────────────────────────
		{
			std::array<int, 4> primVals = {0, 0, 0, 0};
			if(heroType && heroType->heroClass)
			{
				const auto & init = heroType->heroClass->primarySkillInitial;
				for(int i = 0; i < 4 && i < static_cast<int>(init.size()); ++i)
					primVals[i] = init[i];
			}
			std::array<int, 4> bonusAccum = {0, 0, 0, 0};
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::PRIMARY_SKILL) continue;
				const auto & val = b.getValue<CampaignBonusPrimarySkill>();
				for(int i = 0; i < 4; ++i)
					bonusAccum[i] += val.amounts[i];
			}
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::DOUBLE_PRIMARY_SKILL) continue;
				const int skill = b.getValue<CampaignBonusDoublePrimarySkill>().skill;
				if(skill >= 0 && skill < 4)
					bonusAccum[skill] *= 2;
			}
			for(int i = 0; i < 4; ++i)
				primVals[i] += bonusAccum[i];

			const int H = 75;
			addSectionBg(y, H);
			addTitle(y, "Primary Skills");

			const std::array<int, 4> frames = {0, 1, 2, 5};
			const int slotW = HD_W / 4;
			for(int i = 0; i < 4; ++i)
			{
				const int ix = HD_X + i * slotW + (slotW - 42) / 2;
				const int iy = y + 18;
				heroDetailWidgets.push_back(std::make_shared<CAnimImage>(
					AnimationPath::builtin("PSKIL42"), frames[i], 0, ix, iy));
				heroDetailWidgets.push_back(std::make_shared<CLabel>(
					ix + 21, iy + 46, FONT_SMALL, ETextAlignment::CENTER,
					TCOL, std::to_string(primVals[i])));
			}
			y += H + 2;
		}

		// ── 3. Secondary skills ──────────────────────────────────────────────
		{
			static const std::array<std::string, 4> masteryNames = {"", "Basic", "Advanced", "Expert"};
			struct SkillEntry { SecondarySkill id; int mastery; };
			std::vector<SkillEntry> skills;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::SECONDARY_SKILL) continue;
				const auto & val = b.getValue<CampaignBonusSecondarySkill>();
				bool found = false;
				for(auto & s : skills)
				{
					if(s.id == val.skill) { s.mastery = std::max(s.mastery, val.mastery); found = true; break; }
				}
				if(!found)
					skills.push_back({val.skill, val.mastery});
			}
			if(!skills.empty())
			{
				const int rows = (static_cast<int>(skills.size()) + 1) / 2;
				const int H = rows * 22 + 20;
				addSectionBg(y, H);
				addTitle(y, "Secondary Skills");
				const int colW = HD_W / 2;
				for(int i = 0; i < static_cast<int>(skills.size()); ++i)
				{
					const int col = i % 2;
					const int row = i / 2;
					const int sx  = HD_X + col * colW + 8;
					const int sy  = y + 18 + row * 22;
					const auto * skill = skills[i].id.toSkill();
					std::string name = skill ? skill->getNameTranslated() : "?";
					int m = std::clamp(skills[i].mastery, 1, 3);
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						sx, sy, FONT_SMALL, ETextAlignment::TOPLEFT,
						TCOL, masteryNames[m] + " " + name, colW - 12));
				}
				y += H + 2;
			}
		}

		// ── 4. Starting spells ───────────────────────────────────────────────
		{
			std::set<SpellID> seen;
			std::vector<SpellID> spells;
			auto addSpell = [&](SpellID sid)
			{
				if(!sid.hasValue() || seen.count(sid)) return;
				seen.insert(sid);
				spells.push_back(sid);
			};
			if(heroType)
				for(const auto & sp : heroType->spells)
					addSpell(sp);
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() == CampaignBonusType::SPELL)
				{
					const auto & val = b.getValue<CampaignBonusSpell>();
					addSpell(val.spell);
					if(val.spell2.hasValue())
						addSpell(val.spell2);
				}
				else if(b.getType() == CampaignBonusType::SPELL_SCROLL)
					addSpell(b.getValue<CampaignBonusSpellScroll>().spell);
			}

			if(!spells.empty())
			{
				const int rows = (static_cast<int>(spells.size()) + 1) / 2;
				const int H = rows * 36 + 22;
				addSectionBg(y, H);
				addTitle(y, "Starting Spells");

				const int colW = HD_W / 2;
				for(int i = 0; i < static_cast<int>(spells.size()); ++i)
				{
					const auto * spell = spells[i].toSpell();
					if(!spell) continue;
					const int col = i % 2;
					const int row = i / 2;
					const int sx  = HD_X + col * colW + 5;
					const int sy  = y + 20 + row * 36;
					heroDetailWidgets.push_back(std::make_shared<CAnimImage>(
						AnimationPath::builtin("SPELLBON"),
						spell->getIconIndex(), Rect(sx, sy, 32, 32), 0));
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						sx + 36, sy + 10, FONT_SMALL, ETextAlignment::TOPLEFT,
						TCOL, spell->getNameTranslated(), colW - 42));
				}
				y += H + 2;
			}
		}

		// ── 5. Starting level ────────────────────────────────────────────────
		{
			TExpType totalExp = 0;
			bool doubledExp = false;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() == CampaignBonusType::HERO_EXPERIENCE)
					totalExp += b.getValue<CampaignBonusHeroExperience>().experience;
				if(b.getType() == CampaignBonusType::DOUBLE_HERO_EXP)
					doubledExp = true;
			}
			if(doubledExp)
				totalExp *= 2;
			const uint32_t heroLvl = (totalExp > 0) ? LIBRARY->heroh->level(totalExp) : 1;

			const int H = doubledExp ? 56 : 44;
			addSectionBg(y, H);
			addTitle(y, "Starting Level");
			heroDetailWidgets.push_back(std::make_shared<CLabel>(
				HD_X + HD_W / 2, y + 22, FONT_BIG, ETextAlignment::CENTER,
				TCOL, std::to_string(heroLvl)));
			if(doubledExp)
				heroDetailWidgets.push_back(std::make_shared<CLabel>(
					HD_X + HD_W / 2, y + 40, FONT_TINY, ETextAlignment::CENTER,
					Colors::ORANGE, "(2x Hero Experience applied)"));
			y += H + 2;
		}

		// ── 6. Starting resources ────────────────────────────────────────────
		{
			const std::string resText = getStartingResourcesText();
			const int H = 56;
			addSectionBg(y, H);
			addTitle(y, "Starting Resources");
			heroDetailWidgets.push_back(std::make_shared<CTextBox>(
				resText,
				Rect(HD_X + 4, y + 16, HD_W - 8, H - 20),
				0, FONT_SMALL, ETextAlignment::CENTER, TCOL));
			y += H + 2;
		}

		// ── 7. Army (MONSTER bonuses) ────────────────────────────────────────
		{
			struct ArmyEntry { CreatureID id; int32_t count; };
			std::vector<ArmyEntry> army;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::MONSTER) continue;
				const auto & val = b.getValue<CampaignBonusCreatures>();
				bool merged = false;
				for(auto & a : army)
				{
					if(a.id == val.creature) { a.count += val.amount; merged = true; break; }
				}
				if(!merged)
					army.push_back({val.creature, val.amount});
			}
			if(!army.empty())
			{
				const int rows = (static_cast<int>(army.size()) + 1) / 2;
				const int H = rows * 22 + 20;
				addSectionBg(y, H);
				addTitle(y, "Army");
				const int colW = HD_W / 2;
				for(int i = 0; i < static_cast<int>(army.size()); ++i)
				{
					const int col = i % 2;
					const int row = i / 2;
					const int ax  = HD_X + col * colW + 8;
					const int ay  = y + 18 + row * 22;
					const auto * cr = army[i].id.toCreature();
					std::string name = cr ? cr->getNamePluralTranslated() : "?";
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						ax, ay, FONT_SMALL, ETextAlignment::TOPLEFT,
						TCOL, std::to_string(army[i].count) + " " + name, colW - 12));
				}
				y += H + 2;
			}
		}

		// ── 8. Artifacts ─────────────────────────────────────────────────────
		{
			std::set<ArtifactID> seen;
			std::vector<const CArtifact *> artifacts;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::ARTIFACT) continue;
				const ArtifactID aid = b.getValue<CampaignBonusArtifact>().artifact;
				if(aid == ArtifactID::SPELLBOOK || seen.count(aid)) continue;
				seen.insert(aid);
				const auto * art = aid.toArtifact();
				if(art) artifacts.push_back(art);
			}
			if(!artifacts.empty())
			{
				const int rows = (static_cast<int>(artifacts.size()) + 1) / 2;
				const int H = rows * 36 + 22;
				addSectionBg(y, H);
				addTitle(y, "Artifacts");
				const int colW = HD_W / 2;
				for(int i = 0; i < static_cast<int>(artifacts.size()); ++i)
				{
					const int col = i % 2;
					const int row = i / 2;
					const int ax  = HD_X + col * colW + 5;
					const int ay  = y + 20 + row * 36;
					heroDetailWidgets.push_back(std::make_shared<CAnimImage>(
						AnimationPath::builtin("ARTIFACT"),
						artifacts[i]->getIconIndex(), Rect(ax, ay, 32, 32), 0));
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						ax + 36, ay + 10, FONT_SMALL, ETextAlignment::TOPLEFT,
						TCOL, artifacts[i]->getNameTranslated(), colW - 42));
				}
				y += H + 2;
			}
		}

		// ── 9. Creature Stat Buffs (ATK/DEF/DMG/HP per tier) ────────────────
		{
			struct TierBuff { int32_t attack = 0; int32_t damage = 0; int32_t defense = 0; int32_t hp = 0; };
			std::map<int, TierBuff> buffsByTier;
			for(const auto & b : persistentBonuses)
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
			for(const auto & b : persistentBonuses)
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
				std::vector<std::string> bLines;
				for(const auto & [tier, buf] : buffsByTier)
				{
					std::string prefix = "Tier " + std::to_string(tier) + ": ";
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
						bLines.push_back(prefix + combined);
					}
				}
				if(!bLines.empty())
				{
					const int lineH = 14;
					const int H = static_cast<int>(bLines.size()) * lineH + 18;
					addSectionBg(y, H);
					addTitle(y, "Creature Stat Buffs");
					for(int i = 0; i < static_cast<int>(bLines.size()); ++i)
						heroDetailWidgets.push_back(std::make_shared<CLabel>(
							HD_X + 8, y + 16 + i * lineH, FONT_TINY, ETextAlignment::TOPLEFT,
							TCOL, bLines[i], HD_W - 16));
					y += H + 2;
				}
			}
		}

		// ── 9b. Double Creature Stack ────────────────────────────────────────
		{
			std::vector<std::string> dsLines;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::DOUBLE_CREATURE_STACK) continue;
				const auto & val = b.getValue<CampaignBonusDoubleCreatureStack>();
				if(val.creature.hasValue())
				{
					const auto * cr = val.creature.toCreature();
					dsLines.push_back("2x " + (cr ? cr->getNamePluralTranslated() : "?"));
				}
				else
					dsLines.push_back("2x Creature Stack (pending)");
			}
			if(!dsLines.empty())
			{
				const int lineH = 14;
				const int H = static_cast<int>(dsLines.size()) * lineH + 18;
				addSectionBg(y, H);
				addTitle(y, "Double Stack");
				for(int i = 0; i < static_cast<int>(dsLines.size()); ++i)
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						HD_X + 8, y + 16 + i * lineH, FONT_TINY, ETextAlignment::TOPLEFT,
						TCOL, dsLines[i], HD_W - 16));
				y += H + 2;
			}
		}

		// ── 9c. Creature Upgrades ────────────────────────────────────────────
		{
			std::vector<std::string> ugLines;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::CREATURE_UPGRADE) continue;
				const auto & val = b.getValue<CampaignBonusCreatureUpgrade>();
				const auto * from = val.fromCreature.toCreature();
				const auto * to   = val.toCreature.toCreature();
				ugLines.push_back((from ? from->getNameSingularTranslated() : "?")
				                  + " → " + (to ? to->getNameSingularTranslated() : "?"));
			}
			if(!ugLines.empty())
			{
				const int lineH = 14;
				const int H = static_cast<int>(ugLines.size()) * lineH + 18;
				addSectionBg(y, H);
				addTitle(y, "Creature Upgrades");
				for(int i = 0; i < static_cast<int>(ugLines.size()); ++i)
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						HD_X + 8, y + 16 + i * lineH, FONT_TINY, ETextAlignment::TOPLEFT,
						TCOL, ugLines[i], HD_W - 16));
				y += H + 2;
			}
		}

		// ── 9d. Excluded Creatures ───────────────────────────────────────────
		{
			std::vector<std::string> exLines;
			for(const auto & b : persistentBonuses)
			{
				if(b.getType() != CampaignBonusType::EXCLUDE_CREATURE) continue;
				const auto & val = b.getValue<CampaignBonusExcludeCreature>();
				const auto * cr  = val.creature.toCreature();
				exLines.push_back(cr ? cr->getNameSingularTranslated() : "?");
			}
			if(!exLines.empty())
			{
				const int lineH = 14;
				const int H = static_cast<int>(exLines.size()) * lineH + 18;
				addSectionBg(y, H);
				addTitle(y, "Excluded Creatures");
				for(int i = 0; i < static_cast<int>(exLines.size()); ++i)
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						HD_X + 8, y + 16 + i * lineH, FONT_TINY, ETextAlignment::TOPLEFT,
						TCOL, exLines[i], HD_W - 16));
				y += H + 2;
			}
		}

		// ── 10. Remaining accumulated bonuses (text lines) ───────────────────
		{
			std::vector<std::string> lines;

			for(const auto & b : persistentBonuses)
			{
				switch(b.getType())
				{
					case CampaignBonusType::MOVEMENT_POINTS:
					{
						const auto & val = b.getValue<CampaignBonusMovementPoints>();
						lines.push_back("+" + std::to_string(val.points) + " Movement");
						break;
					}
					case CampaignBonusType::MORALE:
					{
						const auto & val = b.getValue<CampaignBonusMorale>();
						lines.push_back("+" + std::to_string(val.amount) + " Morale");
						break;
					}
					case CampaignBonusType::LUCK:
					{
						const auto & val = b.getValue<CampaignBonusLuck>();
						lines.push_back("+" + std::to_string(val.amount) + " Luck");
						break;
					}
					case CampaignBonusType::CREATURE_GROWTH:
					{
						const auto & val = b.getValue<CampaignBonusCreatureGrowth>();
						lines.push_back("+" + std::to_string(val.amount) + " Tier " + std::to_string(val.tier) + " Growth/week");
						break;
					}
					case CampaignBonusType::INCOME_GOLD:
					{
						const auto & val = b.getValue<CampaignBonusIncomeGold>();
						std::string pct = std::to_string(val.percent / 10) + "." + std::to_string(val.percent % 10) + "%";
						lines.push_back("+" + pct + " Gold Income");
						break;
					}
					case CampaignBonusType::INCOME_WOODORE:
					{
						const auto & val = b.getValue<CampaignBonusIncomeWoodOre>();
						std::string pct = std::to_string(val.percent / 10) + "." + std::to_string(val.percent % 10) + "%";
						lines.push_back("+" + pct + " Wood/Ore/Rare Income");
						break;
					}
					case CampaignBonusType::INCOME_RARE:
					{
						const auto & val = b.getValue<CampaignBonusIncomeRare>();
						if(val.percent > 0)
						{
							std::string pct = std::to_string(val.percent / 10) + "." + std::to_string(val.percent % 10) + "%";
							lines.push_back("+" + pct + " Rare Income (legacy)");
						}
						break;
					}
					case CampaignBonusType::TOWN_CREATURES:
					{
						const auto & val = b.getValue<CampaignBonusTownCreatures>();
						lines.push_back("+" + std::to_string(val.amount) + " Tier " + std::to_string(val.tier) + " Town Creatures");
						break;
					}
					case CampaignBonusType::MOVEMENT_CAP:
					{
						const auto & val = b.getValue<CampaignBonusMovementCap>();
						lines.push_back("Movement Cap: " + std::to_string(val.cap));
						break;
					}
					case CampaignBonusType::RETREAT_RECOVERY:
					{
						const auto & val = b.getValue<CampaignBonusRetreatRecovery>();
						lines.push_back("Retreat Recovery: " + std::to_string(val.percent) + "%");
						break;
					}
					case CampaignBonusType::EXTRA_HERO:
						lines.push_back("Extra Hero Enabled");
						break;
					case CampaignBonusType::EXTRA_HERO_EXP:
						lines.push_back("Extra Hero: Shares Experience");
						break;
					case CampaignBonusType::EXTRA_HERO_BUILD:
						lines.push_back("Extra Hero: 20% Building Discount");
						break;
					case CampaignBonusType::EXTRA_HERO_EXTRA_BUILD:
						lines.push_back("Extra Hero: +1 Building/day");
						break;
					case CampaignBonusType::EXTRA_HERO_RECRUIT_DISCOUNT:
						lines.push_back("Extra Hero: 10% Recruit Discount");
						break;
					case CampaignBonusType::EXTRA_HERO_FIXED_CHOICE:
						lines.push_back("Extra Hero: Fixed Choice");
						break;
					case CampaignBonusType::EXTRA_HERO_PRIMARY_SKILL:
						lines.push_back("Extra Hero: Inherits Primary Skills");
						break;
					case CampaignBonusType::EXTRA_HERO_SECONDARY_SKILL:
						lines.push_back("Extra Hero: Inherits Secondary Skills");
						break;
					case CampaignBonusType::EXTRA_HERO_SPELL:
						lines.push_back("Extra Hero: Inherits Spells");
						break;
					case CampaignBonusType::EXTRA_HERO_MOVEMENT:
						lines.push_back("Extra Hero: Inherits Movement");
						break;
					case CampaignBonusType::REVEAL_AI_RANGE:
						lines.push_back("Intel: Reveal AI Movement Range");
						break;
					case CampaignBonusType::REVEAL_AI_STATS:
						lines.push_back("Intel: Reveal AI Primary Stats");
						break;
					case CampaignBonusType::DOUBLE_CREATURE_GROWTH:
					{
						const auto & val = b.getValue<CampaignBonusDoubleCreatureGrowth>();
						lines.push_back("2x Tier " + std::to_string(val.tier) + " Growth");
						break;
					}
					case CampaignBonusType::DOUBLE_TOWN_CREATURES:
					{
						const auto & val = b.getValue<CampaignBonusDoubleTownCreatures>();
						lines.push_back("2x Tier " + std::to_string(val.tier) + " Town Creatures");
						break;
					}
					case CampaignBonusType::DOUBLE_INCOME:
					{
						const auto & val = b.getValue<CampaignBonusDoubleIncome>();
						lines.push_back(val.isGold ? "2x Gold Income %" : "2x Resource Income %");
						break;
					}
					case CampaignBonusType::MONDAY_GOLD_RESERVE:
					{
						const auto & val = b.getValue<CampaignBonusMondayGoldReserve>();
						lines.push_back("+" + std::to_string(val.percent) + "% Monday Gold Reserve");
						break;
					}
					default:
						break;
				}
			}

			if(!lines.empty())
			{
				const int lineH = 14;
				const int H = static_cast<int>(lines.size()) * lineH + 18;
				addSectionBg(y, H);
				addTitle(y, "Campaign Bonuses");
				for(int i = 0; i < static_cast<int>(lines.size()); ++i)
				{
					heroDetailWidgets.push_back(std::make_shared<CLabel>(
						HD_X + 8, y + 16 + i * lineH, FONT_TINY, ETextAlignment::TOPLEFT,
						TCOL, lines[i], HD_W - 16));
				}
				y += H + 2;
			}
		}
	}

	redraw();
}

std::string CRoguelikeStartScreen::getStartingResourcesText() const
{
	// Values mirror getDifficultyDescription() and config/difficulty.json
	static const std::array<std::string, 5> texts = {{
		"30k Gold\n30 Wood & Ore\n15 ea. Rare",
		"20k Gold\n20 Wood & Ore\n10 ea. Rare",
		"15k Gold\n15 Wood & Ore\n7 ea. Rare",
		"10k Gold\n10 Wood & Ore\n4 ea. Rare",
		"(none)",
	}};
	return texts[std::clamp(selectedDifficulty, 0, 4)];
}

// ─────────────────────────────────────────────────────────────────────────────
// Rendering
// ─────────────────────────────────────────────────────────────────────────────

void CRoguelikeStartScreen::showAll(Canvas & to)
{
	CWindowObject::showAll(to);

	// Highlight the selected difficulty icon with a yellow border.
	if(selectedDifficulty >= 0 && selectedDifficulty < 5 && diffIcons[selectedDifficulty])
		to.drawBorder(Rect::createAround(diffIcons[selectedDifficulty]->pos, 2),
		              Colors::BRIGHT_YELLOW, 2);
}

void CRoguelikeStartScreen::updateStartButton()
{
	buttonStart->block(selectedFactionIdx < 0 || selectedHeroIdx < 0);
}

// ─────────────────────────────────────────────────────────────────────────────
// Data
// ─────────────────────────────────────────────────────────────────────────────

std::string CRoguelikeStartScreen::getDifficultyDescription(int d) const
{
	// Values mirror the roguelike section of config/difficulty.json
	static const std::array<std::string, 5> descs = {{
		"Easy: 30k gold | 30 wood & ore | 15 rare resources\n"
		"Opening bonus rarity: low  (mostly Common / Uncommon)",

		"Knight: 20k gold | 20 wood & ore | 10 rare resources\n"
		"Opening bonus rarity: normal  (Common … Rare)",

		"Normal: 15k gold | 15 wood & ore | 7 rare resources\n"
		"Opening bonus rarity: good  (Uncommon … Epic)",

		"Hard: 10k gold | 10 wood & ore | 4 rare resources\n"
		"Opening bonus rarity: high  (Rare … Epic)",

		"Impossible: 0 starting resources\n"
		"Opening bonus rarity: maximum  (Rare … Legendary)",
	}};
	return descs[std::clamp(d, 0, 4)];
}

// ─────────────────────────────────────────────────────────────────────────────
// Navigation
// ─────────────────────────────────────────────────────────────────────────────

void CRoguelikeStartScreen::onStart()
{
	if(selectedFactionIdx < 0 || selectedHeroIdx < 0)
		return;

	// Pre-lock the draft so CBonusSelection::startMap() skips the draft popups.
	campaign->setDraftChoice(factionChoices[selectedFactionIdx],
	                          heroChoices[selectedHeroIdx]);

	// Persist the chosen difficulty for stage-0 bonus rarity and lobby sync.
	campaign->setRoguelikeStartDifficulty(static_cast<int8_t>(selectedDifficulty));

	// Persist the quick dominance victory flag.
	campaign->setQuickDominanceVictory(quickDominanceEnabled);

	// Persist the auto adventure checkbox flag.
	campaign->setAutoAdventureCheckbox(autoAdventureEnabled);

	ENGINE->windows().popWindows(1); // close this screen

	// Replicate CMainMenu::openCampaignLobby — the campaign state already has
	// draft locked and roguelikeStartDifficulty set.
	GAME->server().resetStateForLobby(EStartMode::CAMPAIGN,
	                                   ESelectionScreen::campaignList,
	                                   EServerMode::LOCAL, {});
	GAME->server().campaignStateToSend = campaign;
	ENGINE->windows().createAndPushWindow<CSimpleJoinScreen>();
}

void CRoguelikeStartScreen::onBack()
{
	ENGINE->windows().popWindows(1);
}
