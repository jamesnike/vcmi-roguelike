/*
 * RoguelikeRulesOverlay.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../gui/CIntObject.h"

class CMultiLineLabel;
class TransparentFilledRectangle;
class LRClickableArea;

class RoguelikeRulesOverlay : public CIntObject
{
	std::shared_ptr<TransparentFilledRectangle> background;
	std::shared_ptr<CMultiLineLabel> label;
	std::shared_ptr<LRClickableArea> clickArea;

	Point savedPosition;

	std::string buildRulesText() const;
	std::string buildPopupText() const;
	std::string getDailyEventShortText() const;

public:
	RoguelikeRulesOverlay(const Point & position);
	void rebuild();
	void show(Canvas & to) override;
};
