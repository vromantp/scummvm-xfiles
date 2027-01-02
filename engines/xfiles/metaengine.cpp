/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "backends/keymapper/action.h"
#include "backends/keymapper/keymapper.h"
#include "backends/keymapper/standard-actions.h"
#include "common/translation.h"
#include "graphics/managed_surface.h"
#include "graphics/scaler.h"

#include "xfiles/metaengine.h"
#include "xfiles/detection.h"
#include "xfiles/xfiles.h"

static const ADExtraGuiOptionsMap optionsList[] = {
	{
		GAMEOPTION_WIDESCREEN,
		{
			_s("Widescreen layout"),
			_s("Show the view larger on wide screens; text and controls keep their size. Menus and computer screens stay 4:3."),
			"xfiles_widescreen",
			false,
			0,
			0
		}
	},

	{
		GAMEOPTION_HINTS,
		{
			_s("Hints"),
			_s("Press the hint key (F1 by default) to see what to do next. Not every part of the game has hints."),
			"xfiles_hints",
			false,
			0,
			0
		}
	},

	AD_EXTRA_GUI_OPTIONS_TERMINATOR
};

const ADExtraGuiOptionsMap *XFilesMetaEngine::getAdvancedExtraGuiOptions() const {
	return optionsList;
}

const char *XFilesMetaEngine::getName() const {
	return "xfiles";
}

Common::Error XFilesMetaEngine::createInstance(OSystem *syst, Engine **engine, const ADGameDescription *desc) const {
	*engine = new XFiles::XFilesEngine(syst, desc);
	return Common::kNoError;
}

bool XFilesMetaEngine::hasFeature(MetaEngineFeature f) const {
	return checkExtendedSaves(f) || f == kSupportsLoadingDuringStartup;
}

Common::KeymapArray XFilesMetaEngine::initKeymaps(const char *target) const {
	using namespace Common;

	Keymap *keymap = new Keymap(Keymap::kKeymapTypeGame, "xfiles", _("Game keymappings"));
	Action *act;

	act = new Action(kStandardActionLeftClick, _("Left click"));
	act->setLeftClickEvent();
	act->addDefaultInputMapping("MOUSE_LEFT");
	act->addDefaultInputMapping("JOY_A");
	keymap->addAction(act);

	act = new Action(kStandardActionRightClick, _("Right click / Skip video"));
	act->setRightClickEvent();
	act->addDefaultInputMapping("MOUSE_RIGHT");
	act->addDefaultInputMapping("JOY_B");
	keymap->addAction(act);

	act = new Action(kStandardActionSkip, _("Game menu"));
	act->setCustomEngineActionEvent(XFiles::kActionEscape);
	act->addDefaultInputMapping("ESCAPE");
	act->addDefaultInputMapping("JOY_X");
	keymap->addAction(act);

	// Never a letter: letters are text entry on the computers
	act = new Action("HINT", _("Hint"));
	act->setCustomEngineActionEvent(XFiles::kActionHint);
	act->addDefaultInputMapping("F1");
	act->addDefaultInputMapping("JOY_Y");
	keymap->addAction(act);

	act = new Action(kStandardActionMoveLeft, _("Turn left"));
	act->setCustomEngineActionEvent(XFiles::kActionLeft);
	act->allowKbdRepeats();
	act->addDefaultInputMapping("LEFT");
	act->addDefaultInputMapping("JOY_LEFT");
	keymap->addAction(act);

	act = new Action(kStandardActionMoveRight, _("Turn right"));
	act->setCustomEngineActionEvent(XFiles::kActionRight);
	act->allowKbdRepeats();
	act->addDefaultInputMapping("RIGHT");
	act->addDefaultInputMapping("JOY_RIGHT");
	keymap->addAction(act);

	act = new Action(kStandardActionMoveUp, _("Go forward"));
	act->setCustomEngineActionEvent(XFiles::kActionUp);
	act->allowKbdRepeats();
	act->addDefaultInputMapping("UP");
	act->addDefaultInputMapping("JOY_UP");
	keymap->addAction(act);

	act = new Action(kStandardActionMoveDown, _("Go back"));
	act->setCustomEngineActionEvent(XFiles::kActionDown);
	act->allowKbdRepeats();
	act->addDefaultInputMapping("DOWN");
	act->addDefaultInputMapping("JOY_DOWN");
	keymap->addAction(act);

	return Keymap::arrayOf(keymap);
}

void XFilesMetaEngine::getSavegameThumbnail(Graphics::Surface &thumb) {
	// The menu covers the game: its picture is the copy made when it opened
	Graphics::ManagedSurface *shot = XFiles::g_engine ? XFiles::g_engine->getMenuShot() : nullptr;
	if (!shot || !createThumbnail(&thumb, shot))
		MetaEngine::getSavegameThumbnail(thumb);
}

#if PLUGIN_ENABLED_DYNAMIC(XFILES)
REGISTER_PLUGIN_DYNAMIC(XFILES, PLUGIN_TYPE_ENGINE, XFilesMetaEngine);
#else
REGISTER_PLUGIN_STATIC(XFILES, PLUGIN_TYPE_ENGINE, XFilesMetaEngine);
#endif
