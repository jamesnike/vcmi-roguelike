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

class RoguelikeRulesOverlay : public CIntObject
{
	std::shared_ptr<TransparentFilledRectangle> background;
	std::shared_ptr<CMultiLineLabel> label;

	std::string buildRulesText() const;

public:
	RoguelikeRulesOverlay(const Point & position);
};
