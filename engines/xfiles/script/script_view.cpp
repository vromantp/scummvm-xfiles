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

#include "common/algorithm.h"
#include "common/debug.h"
#include "common/textconsole.h"

#include "xfiles/detection.h"
#include "xfiles/parse.h"
#include "xfiles/script/script.h"
#include "xfiles/script/script_internal.h"
#include "xfiles/script/script_trace.h"

namespace XFiles {

static Common::String formatRect(const VCRect &r) {
	return Common::String::format("(%d, %d, %d, %d)", r.left, r.top, r.right, r.bottom);
}

// -- Navigation ---------------------------------------------------------------

void Script::answerEndGame(bool asked) {
	if (asked)
		setVariable(_endGameVar, 0); // 0x4fbd60 writes the changed value back, after the answer
	_endGamePending = false;
	// Game_Start (0x48cd70, Yes and No alike) tears the game down: the held-item object's deactivation
	// (0x437c20) resets iCurrInventory, with no put back of the icon
	if (isHolding()) {
		// Logged as the call's effect, as the run comparison counts the exe's write (~30 ms after the call)
		bool trace = isLogging() && !_traceHook;
		if (trace) {
			_traceBefore = _variables;
			_traceScript.clear();
		}
		clearHeldItem();
		_tool.cursorItem = 0;
		if (trace)
			flushHookEffects();
	}
}

void Script::travel() {
	if (_hooks)
		_hooks->checkpoint(); // 0x5068b0 snapshots the game before it travels
	_travel.pending = false;
	if (_travel.disc) {
		if (_hooks && !_hooks->discReady(_travel.disc))
			return;
		_disc = _travel.disc;
		if (_hooks)
			_hooks->discChanged(_disc);
	}
	// 0x5068b0, 0x493090: the emotion and action icons are deactivated first (0x44d850; clears their enable
	// flags, idea icons keep theirs), then all four old objects, whatever the new path shares, then the new
	// four are activated. The exe also hides the inventory icon and clears the letterbox tint; the engine does
	// not model those yet
	spendIcons(kClassEmotionIcon);
	spendIcons(kClassActionIcon);
	// The AI icon is hidden at 0x5068b0 and shown again here (0x493090) before the new node: its show handler
	// applies the glow from the level alone. The engine draws no hidden frame in between
	if (_hooks)
		_hooks->reshowAIIcon();
	// A SwapDisc in the triggers of the travel waits for it to finish
	_fireDepth++;
	enter(_travel.to[0], _travel.to[1], _travel.to[2], _travel.to[3], true);
	_fireDepth--;
}

void Script::stopAllForTravel() {
	// 0x493090 deactivates every active sound object before it travels (script-flow.md "Every sound stops
	// before the travel", read from the exe only: no log has a sound still active at a SwapDisc). Each one
	// stops as at a Stop action, with its Object Deactivation, after the old path's and before the new
	// node's activation. It is no end: a playlist gets no "child ended", so queued topic clips are dropped
	// without a topic end or a box re-show (SoundObj_OnDeactivate 0x43a970)
	if (_hooks)
		_hooks->stopAllSounds();
	Common::Array<uint32> clips;
	for (Common::HashMap<uint32, bool>::const_iterator it = _media.clips.begin(); it != _media.clips.end(); ++it)
		clips.push_back(it->_key);
	Common::sort(clips.begin(), clips.end());
	for (uint i = 0; i < clips.size() && _hooks; i++)
		_hooks->playAsset(clips[i], kModeStop, false, 0, 0);
	Common::Array<uint32> sounds;
	for (Common::HashMap<uint32, bool>::const_iterator it = _media.sounds.begin(); it != _media.sounds.end(); ++it)
		sounds.push_back(it->_key);
	Common::sort(sounds.begin(), sounds.end());
	Common::Array<uint32> videos;
	videos.swap(_media.videoQueue);
	Common::Array<VideoPlay> plays;
	plays.swap(_media.videoPlays);
	_dlg.ideaTopic = 0;
	_media.heldSounds.clear();
	_media.pendingStops.clear();
	for (uint i = 0; i < sounds.size(); i++)
		endSound(sounds[i], "stopped");
	for (uint i = 0; i < clips.size(); i++)
		endClip(clips[i], "stopped");
	for (uint i = 0; i < videos.size(); i++) {
		log(Common::String::format("  << video #%u stopped", videos[i]));
		if (!plays[i].viewLoop)
			deactivateAsset(videos[i]);
	}
}

void Script::stopShownVideos(bool dropQueued, bool fireEvent) {
	// 0x4b4170: sound objects with a picture get a stop request (sounds without one keep playing). The
	// engine's shown ones are the queued videos and the clips; they end as at a Stop action
	if (dropQueued)
		_media.heldSounds.clear();
	Common::Array<uint32> clips;
	for (Common::HashMap<uint32, bool>::const_iterator it = _media.clips.begin(); it != _media.clips.end(); ++it)
		clips.push_back(it->_key);
	Common::sort(clips.begin(), clips.end());
	for (uint i = 0; i < clips.size() && _hooks; i++)
		_hooks->playAsset(clips[i], kModeStop, false, 0, 0);
	Common::Array<uint32> videos;
	videos.swap(_media.videoQueue);
	Common::Array<VideoPlay> plays;
	plays.swap(_media.videoPlays);
	// A dropped video's stop still waiting must not stop a later play of its asset
	for (uint i = 0; i < videos.size(); i++)
		forgetStop(videos[i]);
	// The stop request of 0x4b4170 is silent (0x4a9680 -> 0x504c90 marks the asset object, +0x174); the
	// deactivation of 0x4b3fb0 is not
	for (uint i = 0; i < clips.size(); i++)
		endClip(clips[i], "stopped", fireEvent);
	for (uint i = 0; i < videos.size(); i++) {
		log(Common::String::format("  << video #%u stopped", videos[i]));
		if (!plays[i].viewLoop) {
			deactivateAsset(videos[i], fireEvent);
			if (fireEvent)
				_ai.soundEndPending = true;
		}
	}
	// The sounds the videos held back start, as at a video's end
	if (fireEvent && _media.videoQueue.empty())
		releaseHeldSounds();
}

void Script::deactivateView() {
	// The shown asset's deactivation runs before the view's own triggers (0x458e10, B-112)
	// The view is being left: an asset enabled by the deactivations (the shown asset's included) is not started
	// (0x46f210)
	_pos.active = false;
	const bool wasLeaving = _travel.viewLeaving;
	_travel.viewLeaving = true;
	deactivateViewAsset();
	if (_pos.view && !_pos.held)
		fire(_pos.view, kEventObjectDeactivation);
	deactivateViewObjects();
	_travel.viewLeaving = wasLeaving;
}

void Script::enterLeavePath() {
	if (!_travel.leavePending)
		return;
	_travel.leavePending = false;
	enter(_travel.leavePath[1], _travel.leavePath[2], _travel.leavePath[3], _travel.leavePath[0]);
}

int Script::hotActionFor(uint32 kind, bool &gunAnimation) const {
	// HotSpotObj_OnMouseClick (0x4b4470): kind -> action number of 0x4b4a20 (docs/formats/hot.md, the census table;
	// read from the exe, only 221-223 are confirmed by a run). "Gun" is the gun in hand, "stiletto" inventory value 23
	const bool gun = isGunHeld();
	const bool stiletto = getHeldValue() == 23;
	gunAnimation = false;
	switch (kind) {
	case 100:
		gunAnimation = true;
		return gun ? 27 : -1;
	case 101:
	case 103:
		return gun ? 1 : -1;
	case 102:
	case 104:
		return gun ? 2 : -1;
	case 111:
	case 113:
	case 121:
	case 131:
	case 141:
		return gun ? 4 : -1;
	case 112:
	case 114:
	case 122:
	case 132:
	case 142:
		return gun ? 5 : -1;
	case 201:
		return gun ? 9 : -1;
	case 211:
		return gun ? 10 : -1;
	case 221:
	case 222:
	case 223:
		return gun ? (int)(kind - 221 + 6) : -1;
	case 401:
		return gun ? 11 : -1;
	case 411:
		return gun ? 12 : -1;
	case 421:
		return gun ? 13 : -1;
	case 431:
		return gun ? 14 : -1;
	case 432:
		return gun ? 15 : -1;
	case 434:
		return gun ? 23 : -1;
	case 433:
		if (stiletto)
			return 17;
		gunAnimation = true;
		return gun ? 16 : -1;
	case 441:
		return 18;
	case 442:
		return gun ? 19 : -1;
	case 451:
		return 20;
	case 461:
		gunAnimation = gun;
		return gun || stiletto ? 21 : -1;
	case 462:
		return stiletto ? 22 : (gun ? 24 : -1);
	case 463:
		return 25;
	case 470:
		gunAnimation = gun;
		return gun || stiletto ? 26 : -1;
	case 500:
		gunAnimation = true;
		return gun ? 27 : -1;
	case 600:
		gunAnimation = true;
		return gun ? 28 : -1;
	case 666:
		gunAnimation = true;
		return gun ? 3 : -1;
	default:
		return -1; // 2400, 6000, 8000 and the kinds without a case: a click that does nothing
	}
}

void Script::hotClick(uint32 kind) {
	bool animation;
	int action = hotActionFor(kind, animation);
	if (action < 0) {
		if (!isGunHeld())
			log("  (no gun in hand)");
		return;
	}
	// The shot before 3, 16, 21 and 26-28 (0x4cb440(held, 1)): restarted, and the action follows at once
	if (animation && _hooks)
		_hooks->playGunShot(kGunShot, 0);
	// One event: a travel the click's actions set waits for the rest of the click (S2#6)
	EventScope scope(*this);
	hotAction(action);
}

void Script::setViewState(char letter) {
	// ViewState_Set (0x51ce80): the variable RegViewState registered
	if (_pos.stateVariable)
		_variables[_pos.stateVariable] = (unsigned char)letter;
}

void Script::clickAIIcon() {
	if (_ai.glow > 0) {
		EventScope scope(*this);
		setViewByExe(_ai.glow);
	}
}

void Script::clickAIHint() {
	// AIIconObj's click without a glow (0x5097e0): walk the hint list from the cursor, which persists between
	// clicks. An action whose condition holds (the hint trigger as context) runs; the cursor advances and wraps.
	// The walk ends after the first run action that is not a Statement, or when the cursor is back at its start
	Common::Array<uint32> actions;
	if (!_ai.list || !_data.getMembers(_ai.list, actions) || actions.empty()) {
		debugC(1, kDebugScript, "-- click: AI icon, no hint list");
		return;
	}
	// Not in the original: the walks that would show nothing are skipped
	uint cursor = _ai.cursor;
	LocalVariables visibleLocals = _ai.locals;
	if (findVisibleHint(cursor, visibleLocals)) {
		_ai.cursor = cursor;
		_ai.locals = visibleLocals;
	}
	EventScope scope(*this); // the whole walk is one event (S2#6)
	uint n = actions.size();
	uint start = _ai.cursor < n ? _ai.cursor : 0;
	uint i = start;
	Common::Array<VCAction> queued;
	do {
		VCAction a;
		EventFields fields;
		bool run = _data.getAction(actions[i], a) && (!a.conditional || test(a.condition, fields, _ai.locals));
		i = (i + 1) % n;
		if (run) {
			// The exe closes the open dialog box first for a Play Once of a kind 1 or 2 asset (0x447340; which
			// media kinds is not read: every Play Once closes it here)
			if (a.type == kActionAsset && a.mode == kModePlayOnce)
				closeBox();
			queued.push_back(a);
			if (a.type != kActionStatement)
				break;
		}
	} while (i != start);
	_ai.cursor = i;
	// The queued actions run after the walk and test their condition again (0x433540)
	LocalVariables locals = _ai.locals;
	for (uint j = 0; j < queued.size(); j++) {
		EventFields fields;
		if (queued[j].conditional && !test(queued[j].condition, fields, locals))
			continue;
		execute(queued[j], kEventMouseClick, fields, locals);
		if (queued[j].type == kActionStatement)
			_ai.locals = locals;
	}
}

bool Script::isHintAvailable() {
	// 0x508c40: the glow flag, else the first hint-list action whose condition holds (the walk of clickAIHint, running nothing)
	if (_ai.glowOn)
		return true;
	Common::Array<uint32> actions;
	if (!_ai.list || !_data.getMembers(_ai.list, actions))
		return false;
	for (uint i = 0; i < actions.size(); i++) {
		VCAction a;
		if (!_data.getAction(actions[i], a))
			continue;
		EventFields fields;
		if (!a.conditional || test(a.condition, fields, _ai.locals))
			return true;
	}
	return false;
}

void Script::setViewByExe(uint32 view) {
	// The exe's own Set View (0x4b3bc0). The exe also drops the start/end notes of .HOT entries not yet handled
	// (0x44cf60); the engine keeps none: hotKindAt reads the clip's time, and syncView clears the old view's entries
	// before the next click
	VCAction a;
	a.id = 0;
	a.type = kActionSetView;
	if (!findViewPath(view, a.path)) {
		warning("Script: .HOT click: no owner for view %u", view);
		return;
	}
	LocalVariables locals;
	EventFields fields;
	EventScope scope(*this);
	execute(a, kEventMouseClick, fields, locals);
}

void Script::hotAction(int n) {
	// HotSpot_ClickAction (0x4b4a20), docs/formats/hot.md "Click actions". Only 6-8 are confirmed by a run (B-031);
	// the rest is read from the exe
	struct Action {
		char state;      // the view state letter, 0 for none
		bool cursor;     // VCCursor 73520 after the click
		uint32 asset;    // played once, 0 for none
		bool reshow;     // the view is entered again
		uint32 setView;  // the Set View that follows, 0 for none
		bool stopSounds; // every sound object is deactivated first
	};
	static const Action kActions[] = {
		{0, true, 21672, true, 8138, false},     // 0 (dead code: no kind maps to it)
		{'t', true, 21664, true, 8138, false},   // 1
		{'d', true, 21662, true, 8138, false},   // 2
		{'m', true, 0, true, 0, true},           // 3
		{'t', true, 21718, true, 0, false},      // 4
		{'d', true, 21716, true, 0, false},      // 5
		{0, true, 21230, false, 0, false},       // 6
		{0, true, 21232, false, 0, false},       // 7
		{0, true, 21234, false, 0, false},       // 8
		{'r', true, 28456, true, 0, false},      // 9
		{'r', true, 21238, false, 5501, false},  // 10
		{'r', true, 21812, true, 0, false},      // 11
		{'r', true, 21818, true, 0, false},      // 12
		{'r', true, 21808, true, 0, false},      // 13
		{'r', true, 44483, false, 44283, false}, // 14
		{'r', true, 49014, false, 14519, false}, // 15
		{'z', false, 80090, false, 0, true},     // 16
		{'z', false, 49013, false, 0, true},     // 17
		{'z', false, 21782, false, 0, false},    // 18
		{'r', true, 21784, false, 0, false},     // 19
		{'t', false, 0, false, 0, false},        // 20
		{0, false, 80090, false, 0, false},      // 21
		{0, false, 23434, false, 0, false},      // 22
		{'w', true, 49022, false, 49374, false}, // 23
		{'d', true, 49022, false, 49374, false}, // 24
		{0, false, 23430, false, 0, false},      // 25
		{'b', false, 0, false, 0, false},        // 26
		{'S', false, 0, false, 0, false},        // 27
		{0, false, 19656, false, 0, false},      // 28
	};
	if (n < 0 || n >= (int)ARRAYSIZE(kActions))
		return;
	Action act = kActions[n];
	log(Common::String::format("  == .HOT click action %d", n));

	// Actions 1, 2, 4, 5 first rewrite the enable flags of the view's assets (0x4b5680, 0x4b59f0); "success" is
	// that no asset is left enabled. Action 0 would disable them all, but no kind maps to it
	bool success = false;
	if (n == 1 || n == 2 || n == 4 || n == 5)
		success = hotRewriteAssetFlags(n);

	// The view state is written before the view's deactivation runs: the exe only queues it (0x42b230), and the
	// view's Object Deactivation tests the state (view 5487: 'r' kills the stairs goon and enables its exits)
	if (act.state)
		setViewState(act.state);
	// 0x4b5680 (actions 0-2) sets `a` after it when no asset is left: the Rauch porch shows no NSA men then
	if (success && (n == 1 || n == 2))
		setViewState('a');
	// 27 and 28: the shown videos are stopped and the screen fades before the view's deactivation runs (0x4b4a20)
	if (n == 27 || n == 28) {
		stopShownVideos(true);
		if (_hooks)
			_hooks->fadeToBlack();
	}
	// The current view's deactivation is queued
	deactivateView();
	_pos.gone = true;
	// A Set View in the view's Deactivation (45822 sets 45857): entered below unless the action has its own
	const bool leaveSet = _travel.leavePending;
	uint32 leavePath[4] = {_travel.leavePath[0], _travel.leavePath[1], _travel.leavePath[2], _travel.leavePath[3]};
	_travel.leavePending = false;

	if (act.stopSounds)
		stopAllForTravel(); // 0x44d850(scene, 27): approximated by the travel sweep of the sounds
	if (n == 26)
		stopShownVideos(false, true); // 0x4b3fb0: an ordinary deactivation, after the view's
	if (n == 27 || n == 28) {
		// Scene_SuspendAll(scene, 1), after the stop, the fade and the view's deactivation
		if (_hooks)
			_hooks->suspendScene();
		if (n == 27) {
			hotSuicideNote();
			return;
		}
	}
	if (n == 3) {
		hotEasterCandy();
		return;
	}
	if (act.cursor && _hooks)
		_hooks->showCursorAnimation(73520);
	if (act.asset)
		playAsset(act.asset, kModePlayOnce, nullptr);
	if (success && (n == 4 || n == 5))
		playAsset(38448, kModePlayOnce, nullptr);
	if (act.reshow && !success) {
		// 0x46a370: a new view object for the same view data
		_pos.gone = false;
		activateOrHoldView();
	}
	if (success && (n == 1 || n == 2))
		setViewByExe(8138);
	else if (n > 2 && act.setView)
		setViewByExe(act.setView);
	else if (leaveSet && !(act.reshow && !success))
		enter(leavePath[1], leavePath[2], leavePath[3], leavePath[0]);
}

bool Script::hotRewriteAssetFlags(int n) {
	VCView v;
	Common::Array<uint32> assets;
	if (_data.getView(_pos.view, v))
		_data.getMembers(v.assets, assets);
	uint count = assets.size();
	uint chosen = count;
	if (!assets.empty() && isEnabled(assets[0]))
		chosen = (n == 1 || n == 4) ? 2 : 1;
	for (uint i = 0; i < count; i++)
		_enabled[assets[i]] = i == chosen;
	return chosen >= count;
}

void Script::hotSuicideNote() {
	// Suicide Note White or Yellow (table 0x6549a0); no cursor, asset or re-show
	static const uint32 kLayouts[2] = {62847, 62849};
	Dice dice = newDice(0x4b4ffe);
	showLayout(kLayouts[roll(dice, 0, 1)]);
}

void Script::hotEasterCandy() {
	// Easter candy: Mel shot 1-5 (table 0x6549a8)
	static const uint32 kLayouts[5] = {84686, 84695, 84704, 84713, 84722};
	Dice dice = newDice(0x4b4c7f);
	uint32 layout = kLayouts[roll(dice, 0, 4)];
	if (_hooks)
		_hooks->showCursorAnimation(73520);
	showLayout(layout);
	_pos.gone = false;
	activateOrHoldView();
}

void Script::enter(uint32 node, uint32 location, uint32 viewPoint, uint32 view, bool deactivateAll) {
	const uint32 newPath[4] = { node, location, viewPoint, view };
	const uint32 oldPath[4] = { _pos.node, _pos.location, _pos.viewPoint, _pos.view };
	// Only a nav click passes a view mode (0x46ae70); every other way into a view cuts
	_travel.transition = _travel.navTransition;
	_travel.transitionCentre = _travel.navTransitionCentre;
	_travel.transitionEmpty = _travel.navTransitionEmpty;
	_travel.navTransition = kTransitionCut;
	int first = 0;
	while (!deactivateAll && first < 4 && oldPath[first] == newPath[first])
		first++;
	const bool wasDeactivating = _travel.enterDeactivating;
	_travel.enterDeactivating = true;
	for (int i = 3; i >= first; i--) {
		// A view still held (below) was never activated: entering another
		// one drops it, as Action_DoSetView (0x46a950) cancels its activation
		// The shown asset's deactivation runs before the view's own triggers (0x458e10, B-112)
		if (i == 3) {
			// After a gun click the scene has no view left to drop (hotClick)
			if (!_pos.gone)
				deactivateView();
			_pos.gone = false;
		} else if (oldPath[i])
			fire(oldPath[i], kEventObjectDeactivation);
	}
	_travel.enterDeactivating = wasDeactivating;
	if (first < 4) {
		_pos.held = false;
		_pos.active = false;
		_pos.assetHeld = false;
	}
	_pos.node = node;
	_pos.location = location;
	_pos.viewPoint = viewPoint;
	_pos.view = view;
	_dlg.box = 0;
	log("  == enter " + getObjectLabel(_data, node) + " / " + getObjectLabel(_data, location) + " / " +
		getObjectLabel(_data, viewPoint) + " / " + getObjectLabel(_data, view));
	if (deactivateAll)
		stopAllForTravel();
	if (_travel.dropped) {
		// AlienBlast ran in the deactivations: the queued activations are dropped (0x41a770), the old picture stays.
		// The path goes back to the old one, else syncView plays the dropped view (with its nav transition) under
		// the white fade (B-289)
		_travel.dropped = false;
		_pos.node = oldPath[0];
		_pos.location = oldPath[1];
		_pos.viewPoint = oldPath[2];
		_pos.view = oldPath[3];
		_travel.transition = kTransitionCut;
		return;
	}
	for (int i = first; i < 3; i++)
		fire(newPath[i], kEventObjectActivation);
	if (first < 4)
		activateOrHoldView();
	showView();
	enterLeavePath();
}

void Script::activateOrHoldView() {
	// While a video plays, XFiles.exe's event loop holds the activation
	// of views (0x433000, the table 0x6bbff8 that 0x44f860 raises when a
	// video's movie starts and lowers when it ends): the view, its
	// triggers and its objects come after the video
	if (_media.videoQueue.empty()) {
		activateView();
	} else {
		_pos.held = true;
		// The view's activation is one event in the exe's queue: it waits for every video queued before it, and
		// comes before those queued after it (exe-map.md "Held events"). The first video already plays, unless
		// one has just ended (videoNextPending)
		for (uint i = 0; i < _media.videoPlays.size(); i++)
			_media.videoPlays[i].viewWait = i > 0 || _media.videoNextPending;
		log("      view held until the video ends");
	}
}

void Script::activateView() {
	// The mark of the view's own activation: the exe logs it after the Activations of its node, location and viewpoint
	log("  == view activated " + getObjectLabel(_data, _pos.view));
	_pos.held = false;
	_pos.active = true;
	// The exe activates the view's asset before the view's own actions run (B-151),
	// its character views after them (tarakan-to-evidence2: view 11705's
	// Activation actions run before character view 24182 is activated, B-167)
	Common::Array<uint32> chars, others;
	collectViewObjects(chars, others);
	activateViewAsset();
	fire(_pos.view, kEventObjectActivation);
	for (uint i = 0; i < chars.size(); i++)
		activateViewObject(chars[i]);
	for (uint i = 0; i < others.size(); i++)
		activateViewObject(others[i]);
}

void Script::collectViewObjects(Common::Array<uint32> &chars, Common::Array<uint32> &others) {
	// The view's activation (0x4402e0) reads the flags of its character views, navs and explorables before its
	// Activation actions run: one those actions disable is still activated and stays active, hit-tested and
	// clickable with its flag at 0 until the view is left (view-objects-timers.md "Entering a view", B-009)
	VCView v;
	if (!_data.getView(_pos.view, v))
		return;
	const uint32 lists[3] = { v.characters, v.navs, v.explorables };
	Common::Array<uint32> ids;
	for (int i = 0; i < 3; i++) {
		ids.clear();
		_data.getMembers(lists[i], ids);
		for (uint j = 0; j < ids.size(); j++) {
			if (isEnabled(ids[j]))
				(i == 0 ? chars : others).push_back(ids[j]);
		}
	}
}

void Script::deactivateViewAsset() {
	// Leaving a view queues the shown asset's Object Deactivation (0x458e10, from the view's removal event) after
	// the view's own Deactivation trigger is queued but before its actions run: the asset's comes first (reference
	// run manual1, 2026-10-13: view 1214's background 38994 disables the explorables its activation enabled)
	Common::Array<uint32> ids = _pos.objects;
	for (uint j = 0; j < ids.size(); j++) {
		if (_data.getClassOf(ids[j]) != kClassAssetRef)
			continue;
		Common::Array<uint32>::iterator it = Common::find(_pos.objects.begin(), _pos.objects.end(), ids[j]);
		if (it != _pos.objects.end())
			_pos.objects.erase(it);
		deactivateAsset(ids[j]);
	}
}

void Script::deactivateViewObjects() {
	// Then the view deactivates its navs, character views and explorables (0x438770)
	Common::Array<uint32> ids = _pos.objects;
	_pos.objects.clear();
	const uint32 kinds[3] = { kClassNav, kClassCharView, kClassExplorable };
	// a character view's deactivation closes the box (0x45b440)
	for (uint j = 0; j < ids.size(); j++) {
		if (_data.getClassOf(ids[j]) == kClassCharView) {
			_dlg.box = 0;
			_dlg.boxShown = false;
		}
	}
	for (int i = 0; i < 3; i++) {
		for (uint j = 0; j < ids.size(); j++) {
			if (_data.getClassOf(ids[j]) == kinds[i])
				fire(ids[j], kEventObjectDeactivation);
		}
	}
}

bool Script::isInView(uint32 id) const {
	VCView v;
	if (!_data.getView(_pos.view, v))
		return false;
	uint32 list;
	switch (_data.getClassOf(id)) {
	case kClassCharView:
		list = v.characters;
		break;
	case kClassNav:
		list = v.navs;
		break;
	case kClassExplorable:
		list = v.explorables;
		break;
	default:
		return false;
	}
	Common::Array<uint32> ids;
	_data.getMembers(list, ids);
	return Common::find(ids.begin(), ids.end(), id) != ids.end();
}

void Script::activateViewObject(uint32 id) {
	// Only an active view makes objects: while the old path is left `_pos.view` is still the old view, and a held
	// view's objects come with its activation (collectViewObjects)
	if (!_pos.active || !isInView(id) || Common::find(_pos.objects.begin(), _pos.objects.end(), id) != _pos.objects.end())
		return;
	_pos.objects.push_back(id);
	fire(id, kEventObjectActivation);
	// A character view, once its Object Activation has run, plays the first
	// enabled asset of its asset list as a Do Asset action would (sound
	// object, then the clip): reference run newgame-to-comityinn, 21993
	// plays 19746 after trigger 56118, 22631 plays 19983 (and not 20031,
	// enabled after it). Those clips' Deactivation disables them, so each
	// plays once (B-092)
	VCCharView cv;
	// While a restore activates its list the character view's activation
	// (0x436f80) makes no player: GameState_Restoring is set, so the asset
	// stays enabled and unplayed
	if (_restoreMode >= 0 || !_data.getCharView(id, cv))
		return;
	Common::Array<uint32> assets;
	_data.getMembers(cv.assets, assets);
	for (uint i = 0; i < assets.size(); i++) {
		VCAsset a;
		if (!isEnabled(assets[i]) || !_data.getAsset(assets[i], a) || a.files.empty())
			continue;
		playAsset(assets[i], kModePlayOnce, nullptr);
		break;
	}
}

void Script::deactivateViewObject(uint32 id) {
	Common::Array<uint32>::iterator it = Common::find(_pos.objects.begin(), _pos.objects.end(), id);
	if (it == _pos.objects.end() || !isInView(id))
		return;
	_pos.objects.erase(it);
	if (_data.getClassOf(id) == kClassCharView) {
		_dlg.box = 0;
		_dlg.boxShown = false;
	}
	fire(id, kEventObjectDeactivation);
}

void Script::updateViewAsset(uint32 id, bool value) {
	// 0x4494d0 (disable), 0x47a260 (enable): for an asset of the current
	// view's list, unless a view change is pending (0x46f210), the view
	// object is made again: its old asset is deactivated at once (event kind
	// 12), the first enabled one activated by kind 11, which a video holds
	// (exe-map.md "Held events"). Crime Lab view 10788: Amis's greeting 71783
	// disables the clip 33974, whose Deactivation stops timer 0 (B-052).
	// See view-objects-timers.md "Enable action on an asset"
	VCView v;
	if (!_pos.active || _pos.held || _travel.pending || isViewChangeQueued() || !_data.getView(_pos.view, v))
		return;
	Common::Array<uint32> ids;
	_data.getMembers(v.assets, ids);
	uint pos = 0;
	while (pos < ids.size() && ids[pos] != id)
		pos++;
	if (pos == ids.size())
		return;
	// An enable (0x47a260) stops at an earlier enabled asset of the list: it remakes the view object only for the
	// asset that becomes the shown one. A disable (0x4494d0) remakes it for any asset of the list
	if (value) {
		for (uint i = 0; i < pos; i++) {
			if (isEnabled(ids[i]))
				return;
		}
	}
	// The shown asset is deactivated even when it stays the same (rauchvisitors-to-base: disabling 7651 stops and
	// starts 25997 of view 8138), then the first enabled one is activated, held while a video plays
	for (uint i = 0; i < _pos.objects.size(); i++) {
		if (_data.getClassOf(_pos.objects[i]) != kClassAssetRef)
			continue;
		uint32 old = _pos.objects[i];
		_pos.objects.remove_at(i);
		deactivateAsset(old);
		break;
	}
	_pos.assetHeld = !_media.videoQueue.empty();
	if (_pos.assetHeld)
		return;
	// The old asset's Deactivation trigger may have enabled or disabled an asset of this list, which remade the
	// view object inside this call (view 6963, asset 21096). The exe's outer make then reuses the object the inner
	// one made and counts it a second time (0x4a0a70 finds it on the kind 28 list, no second Activation), so
	// leaving the view later does not deactivate it [exe, not seen in a run]
	Common::Array<uint32> now;
	uint32 background;
	getViewAssets(now, background);
	if (!now.empty() && Common::find(_pos.objects.begin(), _pos.objects.end(), now[0]) != _pos.objects.end()) {
		_media.assetActive[now[0]]++;
		return;
	}
	activateViewAsset();
}

void Script::activateViewAsset() {
	_pos.assetHeld = false;
	Common::Array<uint32> ids;
	uint32 background;
	getViewAssets(ids, background);
	if (ids.empty() || Common::find(_pos.objects.begin(), _pos.objects.end(), ids[0]) != _pos.objects.end())
		return;
	_pos.objects.push_back(ids[0]);
	logViewAsset(ids[0], background);
	activateAsset(ids[0]);
}

void Script::activateAsset(uint32 id) {
	// XFiles.exe 0x446580 shares the asset object of a second user; its Object Activation fires on the first
	// use only (0x45a330, B-162)
	uint &count = _media.assetActive[id];
	if (count++ == 0)
		fire(id, kEventObjectActivation);
}

void Script::deactivateAsset(uint32 id, bool fireEvent) {
	if (!_media.assetActive.contains(id))
		return;
	uint &count = _media.assetActive[id];
	if (--count > 0)
		return;
	_media.assetActive.erase(id);
	if (fireEvent)
		fire(id, kEventObjectDeactivation);
}

void Script::getViewAssets(Common::Array<uint32> &assets, uint32 &background) const {
	assets.clear();
	background = 0;
	VCView v;
	Common::Array<uint32> ids;
	if (!_data.getView(_pos.view, v))
		return;
	_data.getMembers(v.assets, ids);
	// The view's player (view object +0x148) holds one asset: the first
	// enabled one of the list, a still or a looping clip. Later ones are
	// fallbacks (reference run, 2026-10-12: view 889 shows its loop 38812,
	// never the still 26360 after it)
	for (uint i = 0; i < ids.size(); i++) {
		VCAsset asset;
		if (!_data.getAsset(ids[i], asset) || !isEnabled(ids[i]) || asset.files.empty())
			continue;
		if (asset.flags & kAssetStill)
			background = ids[i];
		assets.push_back(ids[i]);
		break;
	}
}

void Script::logViewAssets() {
	Common::Array<uint32> ids;
	uint32 background;
	getViewAssets(ids, background);
	for (uint i = 0; i < ids.size(); i++)
		logViewAsset(ids[i], background);
}

void Script::logViewAsset(uint32 id, uint32 background) {
	VCAsset asset;
	_data.getAsset(id, asset);
	log(Common::String::format("      %s #%u ", id == background ? "background" : "overlay", id) +
		formatFile(asset.files[0]) + "  \"" + nameOrNone(_data, asset.name) + "\"");
}

void Script::showView() {
	VCView v;
	if (!_data.getView(_pos.view, v))
		return;

	logViewAssets();

	Common::Array<uint32> ids;
	_data.getMembers(v.characters, ids);
	for (uint i = 0; i < ids.size(); i++) {
		VCCharView cv;
		if (!isEnabled(ids[i]) || !_data.getCharView(ids[i], cv))
			continue;
		VCCharacter character;
		uint32 characterName = _data.getCharacter(cv.character, character) ? character.name : 0;
		Common::String line = Common::String::format("      character view #%u ", ids[i]) + nameOrNone(_data, characterName) +
			" at " + formatRect(cv.rect);
		Common::Array<uint32> topics;
		_data.getMembers(cv.conversations, topics);
		Common::String list;
		for (uint j = 0; j < topics.size(); j++) {
			VCConversation c;
			if (!isEnabled(topics[j]) || !_data.getConversation(topics[j], c))
				continue;
			Common::U32String name;
			list += Common::String::format("%s%u:", list.empty() ? "" : ", ", topics[j]) +
				(_data.getName(c.name, name) ? pythonRepr(name) : Common::String("None"));
		}
		if (!list.empty())
			line += "; topics " + list;
		log(line);
	}

	ids.clear();
	_data.getMembers(v.explorables, ids);
	for (uint i = 0; i < ids.size(); i++) {
		VCExplorable e;
		if (isEnabled(ids[i]) && _data.getExplorable(ids[i], e))
			log(Common::String::format("      explorable #%u at ", ids[i]) + formatRect(e.rect));
	}

	ids.clear();
	_data.getMembers(v.navs, ids);
	Common::String exits;
	for (uint i = 0; i < ids.size(); i++) {
		VCNav nav;
		if (!isEnabled(ids[i]) || !_data.getNav(ids[i], nav))
			continue;
		VCHotSpot hotSpot;
		VCRect rect = { 0, 0, 0, 0 };
		if (_data.getHotSpot(nav.hotSpot, hotSpot))
			rect = hotSpot.rect;
		exits += Common::String::format("%snav:%u->", exits.empty() ? "" : "; ", ids[i]) + getObjectLabel(_data, nav.target) +
			" " + formatRect(rect);
	}
	if (!exits.empty())
		log("      exits: " + exits);
}

bool Script::isSpecialView() const {
	static const int32 kViews[] = { 1, 1228, 1236, 7878, 7879, 19684, 19688, 19692, 23486, 70706, 70710, 70712, 71914, 84307 };
	if (!_viewSpecialVariable)
		return false;
	int32 value = getVariable(_viewSpecialVariable);
	for (uint i = 0; i < ARRAYSIZE(kViews); i++) {
		if (kViews[i] == value)
			return true;
	}
	return false;
}

void Script::followNav(uint32 navId) {
	VCNav nav;
	if (!_data.getNav(navId, nav)) {
		warning("Script: #%u is not a nav", navId);
		return;
	}
	// The nav's view change is queued after its Mouse Click runners (0x46ae70), so the click's triggers see it
	// The click and the view change are one event: a travel the click's actions set (SwapDisc) waits for the change
	// (S2#5). The location is read before the click's actions run
	EventScope scope(*this);
	VCLocation location;
	const bool haveLocation = _data.getLocation(_pos.location, location);
	_travel.navViewQueued = nav.target != _pos.view;
	fire(navId, kEventMouseClick);
	_travel.navViewQueued = false;
	if (!haveLocation)
		return;
	setNavTransition(nav);
	for (uint i = 0; i < location.viewPoints.size(); i++) {
		VCViewPoint vp;
		if (!_data.getViewPoint(location.viewPoints[i], vp))
			continue;
		for (uint j = 0; j < vp.views.size(); j++) {
			if (vp.views[j] == nav.target) {
				enter(_pos.node, _pos.location, vp.id, nav.target);
				return;
			}
		}
	}
	warning("Script: nav #%u leads out of the location", navId);
}

void Script::setNavTransition(const VCNav &nav) {
	// 0x46ae70: the view mode comes from the cursor of the nav's hotspot, 284 Left, 285 Right, 286 Forward (the
	// literals at 0x6b2aac); any other cursor cuts. The wipe opens from the middle of the hotspot's rectangle, from
	// the click point when the rectangle is empty
	_travel.navTransition = kTransitionCut;
	_travel.navTransitionEmpty = true;
	_travel.navTransitionCentre = _travel.clickPoint;
	VCHotSpot hotSpot;
	if (!_data.getHotSpot(nav.hotSpot, hotSpot))
		return;
	if (hotSpot.cursor >= 284 && hotSpot.cursor <= 286)
		_travel.navTransition = kTransitionLeft + (hotSpot.cursor - 284);
	_travel.navTransitionEmpty = hotSpot.rect.left >= hotSpot.rect.right || hotSpot.rect.top >= hotSpot.rect.bottom;
	if (!_travel.navTransitionEmpty)
		_travel.navTransitionCentre = Common::Point((hotSpot.rect.left + hotSpot.rect.right) / 2,
			(hotSpot.rect.top + hotSpot.rect.bottom) / 2);
}

void Script::goTo(uint32 target) {
	// Breadth-first search over enabled navs to views
	struct Step {
		uint32 from, nav;
	};
	Common::HashMap<uint32, Step> prev;
	Common::Array<uint32> todo;
	Step root = { 0, 0 };
	prev[_pos.view] = root;
	todo.push_back(_pos.view);
	for (uint next = 0; next < todo.size() && !prev.contains(target); next++) {
		VCView v;
		Common::Array<uint32> navs;
		if (_data.getView(todo[next], v))
			_data.getMembers(v.navs, navs);
		for (uint i = 0; i < navs.size(); i++) {
			VCNav nav;
			if (!_data.getNav(navs[i], nav))
				continue;
			if (isEnabled(navs[i]) && !prev.contains(nav.target) && _data.getClassOf(nav.target) == kClassView) {
				Step s = { todo[next], navs[i] };
				prev[nav.target] = s;
				todo.push_back(nav.target);
			}
		}
	}
	if (!prev.contains(target)) {
		log("  no enabled path to " + getObjectLabel(_data, target));
		return;
	}
	Common::Array<uint32> path;
	for (uint32 v = target; prev[v].nav; v = prev[v].from)
		path.push_back(prev[v].nav);
	for (int i = path.size() - 1; i >= 0; i--)
		step(Common::String::format("nav:%u", path[i]));
}

void Script::step(const Common::String &s) {
	log("-- " + s);
	Common::String kind = s, arg;
	size_t colon = s.findFirstOf(':');
	if (colon != Common::String::npos) {
		kind = s.substr(0, colon);
		arg = s.substr(colon + 1);
	}
	uint32 id = (uint32)parseIntOr0(arg.c_str());
	// EndGame with 0 asks nothing: the game ends at the next frame top (XFilesEngine::handleEndGame), before
	// this step's input
	if (_endGamePending && _endGameValue == 0 && kind != "answer")
		answerEndGame(false);
	// The phone's buttons pressed by the last step go up (100 ms later in the exe)
	for (uint i = 0; i < _pressed.size(); i++)
		releaseItem(_pressed[i]);
	_pressed.clear();
	if (kind == "wait" && isVideoLooped())
		log(Common::String::format("  (video #%u loops)", _media.videoQueue[0]));
	else if (kind == "wait" || (kind == "skip" && !_media.videoQueue.empty()))
		finishVideo(); // skip: the right-click ends a looping video too
	else if (kind == "aiclick") {
		// Engine only: a click on the AI icon (a glowing one goes to its view, else the next hint); the
		// frame's sound-end check has run by then
		aiSoundEndCheck();
		if (_ai.suspended)
			log("   suspended: no hit");
		else if (_ai.glowOn)
			clickAIIcon();
		else
			clickAIHint();
	} else if (kind == "click" && _data.getClassOf(id) == kClassInventory)
		selectInventory(id); // an inventory icon takes its cursor (0x49c180)
	else if (kind == "click") {
		click(id);
		// A character view clicked with nothing in hand opens its box, as
		// XFilesEngine::openDialogBox does: the topics activate now, not
		// at the first ask
		VCCharView charView;
		if (_dlg.clickOpensBox && _dlg.box != id && _data.getCharView(id, charView) && hasTopicOrIdea(id))
			openBox(id);
	} else if (kind == "answer") {
		answerEndGame(true); // the question of EndGame answered (the engine reads yes or no from the step)
	} else if (kind == "hot") {
		hotClick(id);
	} else if (kind == "photo") {
		// the camera tool clicked in the band at x,y
		size_t comma = arg.findFirstOf(',');
		cameraClick(Common::Point(id, comma == Common::String::npos ? 0 : parseIntOr0(arg.substr(comma + 1).c_str())));
	} else if (kind == "press")
		press(id);
	else if (kind == "release")
		release();
	else if (kind == "putback")
		putBack(); // the mouse moved into the bar while holding (InvBar_OnRoll 0x468330)
	else if (kind == "dclick")
		doubleClick(id);
	else if (kind == "rollin" || kind == "rollout")
		roll(id, kind == "rollin");
	else if (kind == "timer")
		expireTimer(id, true); // pda-usage-run1: expiries queued before a stop still run
	else if (kind == "ask")
		ask(id);
	else if (kind == "idea") {
		// idea:ICON[:CHARVIEW]: the icon dropped on that character view (the exe plays the topic of the one under the
		// drop; tarakan-to-evidence2, B-167)
		size_t second = arg.findFirstOf(':');
		idea(id, second == Common::String::npos ? 0 : (uint32)parseIntOr0(arg.c_str() + second + 1));
	} else if (kind == "goto")
		goTo(id);
	else if (kind == "nav")
		followNav(id);
	else if (kind == "seed")
		setFixedSeeds(id);
	else if (kind == "enable" || kind == "disable")
		enableTarget(id, kind == "enable"); // an Enable or Disable action on the object, as if a trigger ran it
	else if (kind == "do") {
		// one action by ID, run alone as a trigger's action list would (the condition applies)
		Common::Array<uint32> actions;
		actions.push_back(id);
		runActions(actions, kEventMouseClick, EventFields());
	} else if (kind == "key")
		keyPress(id);
	else if (kind == "layout")
		showLayout(id); // shown from exe code, not by a Show Layout action
	else if (kind == "end")
		finishSound(id);
	else if (kind == "icon")
		addInventoryIcon(id); // the exe log's late activation of the icon (the hidden bar's 500 ms, 0x4a1fb0)
	else if (kind == "menu") {
		// menu:new|load|previous|quit: a click in the start-up menu after a game end (steps.py, B-203). The restart is
		// the caller's (vcdump, the engine's runMenu); nothing happens in the interpreter
	} else if (kind == "media")
		_media.soundEnds = true; // the step list has the sound ends (steps.py `end:`): later plays of a playing asset are dropped
}

const uint32 kNonModalLayouts[23] = {
	37197, 40403, 40440, 49738, 49781, 49783, 49785, 50460, 52242, 53263, 53268, 57255,
	60115, 62952, 81530, 72504, 57082, 84328, 84370, 58553, 32600, 32660, 61792
};

bool isAlwaysNonModalLayout(uint32 id) {
	static const uint32 always[] = { 49738, 49781, 49783, 49785, 72933, 50460 };
	return Common::find(always, always + ARRAYSIZE(always), id) != always + ARRAYSIZE(always);
}

bool isNonModalLayout(uint32 id) {
	return isAlwaysNonModalLayout(id) ||
	       Common::find(kNonModalLayouts, kNonModalLayouts + ARRAYSIZE(kNonModalLayouts), id) != kNonModalLayouts + ARRAYSIZE(kNonModalLayouts);
}

void Script::availableSteps(Common::Array<Common::String> &steps) {
	steps.clear();
	auto hasEvent = [this](uint32 id, int event) { return hasTriggerFor(id, event); };
	Common::HashMap<Common::String, bool> seen;
	struct Adder {
		Common::Array<Common::String> &steps;
		Common::HashMap<Common::String, bool> &seen;
		void operator()(const Common::String &s) {
			if (seen.contains(s))
				return;
			seen[s] = true;
			steps.push_back(s);
		}
	} add = {steps, seen};

	if (!_media.videoQueue.empty())
		add("wait");

	Common::Array<uint> timers;
	for (Common::HashMap<uint, Timer>::const_iterator it = _timers.begin(); it != _timers.end(); ++it)
		timers.push_back(it->_key);
	Common::sort(timers.begin(), timers.end());
	for (uint i = 0; i < timers.size(); i++)
		add(Common::String::format("timer:%u", timers[i]));

	Common::Array<uint32> ends;
	for (Common::HashMap<uint32, bool>::const_iterator it = _media.sounds.begin(); it != _media.sounds.end(); ++it)
		ends.push_back(it->_key);
	for (Common::HashMap<uint32, bool>::const_iterator it = _media.clips.begin(); it != _media.clips.end(); ++it)
		ends.push_back(it->_key);
	Common::sort(ends.begin(), ends.end());
	for (uint i = 0; i < ends.size(); i++)
		add(Common::String::format("end:%u", ends[i])); // every playing sound: its end also deactivates the asset object

	if (_endGamePending) {
		add("answer:yes");
		add("answer:no");
	}

	if (_dlg.box) {
		Common::Array<uint32> topics, icons;
		getBoxTopics(_dlg.box, topics);
		for (uint i = 0; i < topics.size(); i++) {
			// the box lists the enabled topics (updateDialogBox)
			if (isEnabled(topics[i]))
				add(Common::String::format("ask:%u", topics[i]));
		}
		getBoxIdeaIcons(icons);
		for (uint i = 0; i < icons.size(); i++)
			add(Common::String::format("idea:%u:%u", icons[i], _dlg.box));
	}

	// A shown layout that is not non-modal suspends the view objects, the icons, the bar and the AI icon (B-375,
	// Scene_SuspendObjects 0x40be40): only layout items take clicks
	bool modal = false;
	for (uint i = 0; i < _layouts.size(); i++) {
		// the save and load screens (82537, 82634) are closed by the exe's menu code, which the sim does not run
		if (!isNonModalLayout(_layouts[i].id) && _layouts[i].id != 82537 && _layouts[i].id != 82634)
			modal = true;
	}

	// The layout items another shown item with a lower key (equal: later) lies over entirely never get the mouse
	// (the PDA map dots under their hot areas); the key is the screen's layer key (Interface::setLayouts)
	struct Placed {
		uint32 id;
		Common::Rect rect;
		uint32 key;
	};
	Common::Array<Placed> placed;
	for (uint i = 0; i < _layouts.size(); i++) {
		for (uint j = 0; j < _layouts[i].items.size(); j++) {
			VCInterfaceItem data;
			if (!_data.getInterfaceItem(_layouts[i].items[j], data))
				continue;
			Placed p;
			p.id = data.id;
			p.rect = toRect(data.rect);
			Common::Point origin;
			if (getItemOrigin(p.id, origin))
				p.rect.moveTo(origin);
			Common::Rect rect;
			if (getItemRect(p.id, rect))
				p.rect = rect;
			uint32 layer = data.layer & 0xff;
			p.key = isViewLayout(_layouts[i].id) ? 0x80800 + layer : 0x80010 - 0x100 * (i + 1) + layer;
			placed.push_back(p);
		}
	}
	auto covered = [&placed](uint32 id) {
		int me = -1;
		for (uint k = 0; k < placed.size(); k++) {
			if (placed[k].id == id)
				me = k;
		}
		if (me < 0)
			return false;
		for (uint k = 0; k < placed.size(); k++) {
			if ((int)k == me)
				continue;
			bool above = placed[k].key < placed[me].key || (placed[k].key == placed[me].key && (int)k > me);
			const Common::Rect &r = placed[k].rect, &m = placed[me].rect;
			if (above && r.left <= m.left && r.top <= m.top && r.right >= m.right && r.bottom >= m.bottom)
				return true;
		}
		return false;
	};

	// The view's objects the hit test (HitTestObject 0x519e40: character views, explorables, navs, the first whose rect
	// holds the point) never gives: one wholly inside the rect of an earlier live one (a nav under an explorable)
	struct Live {
		uint32 id;
		Common::Rect rect;
	};
	Common::Array<Live> live;
	VCView viewData;
	if (_data.getView(_pos.view, viewData)) {
		for (int group = 0; group < 3; group++) {
			Common::Array<uint32> ids;
			uint32 list = viewData.navs;
			if (group == 0)
				list = viewData.characters;
			else if (group == 1)
				list = viewData.explorables;
			_data.getMembers(list, ids);
			for (uint i = 0; i < ids.size(); i++) {
				if (!isEnabled(ids[i]) && !isViewObjectActive(ids[i]))
					continue;
				VCRect r;
				VCCharView cv;
				VCExplorable ex;
				VCNav nav;
				VCHotSpot hot;
				if (group == 0 && _data.getCharView(ids[i], cv))
					r = cv.rect;
				else if (group == 1 && _data.getExplorable(ids[i], ex))
					r = ex.rect;
				else if (group == 2 && _data.getNav(ids[i], nav) && _data.getHotSpot(nav.hotSpot, hot))
					r = hot.rect;
				else
					continue;
				Live l;
				l.id = ids[i];
				l.rect = toRect(r);
				live.push_back(l);
			}
		}
	}
	auto viewCovered = [&live](uint32 id) {
		for (uint k = 0; k < live.size(); k++) {
			if (live[k].id == id)
				return false;
			// an earlier live object holds every point of this one's rect
			for (uint m = k + 1; m < live.size(); m++) {
				if (live[m].id == id) {
					const Common::Rect &r = live[k].rect, &c = live[m].rect;
					if (r.left <= c.left && r.top <= c.top && r.right >= c.right && r.bottom >= c.bottom)
						return true;
					break;
				}
			}
		}
		return false;
	};

	// Mouse steps on one object; `always` is the click that needs no trigger
	Common::Array<uint32> objects;
	if (!modal)
		objects = _pos.objects;
	uint viewCount = objects.size();
	for (uint i = 0; i < _layouts.size(); i++) {
		for (uint j = 0; j < _layouts[i].items.size(); j++)
			objects.push_back(_layouts[i].items[j]);
	}
	for (uint i = 0; i < objects.size(); i++) {
		uint32 id = objects[i];
		// The first _pos.objects.size() entries are the active view objects and the shown asset: a character view,
		// nav or explorable among them stays with its flag at 0 (B-009), an asset does not
		if (!isEnabled(id) && (i >= viewCount || _data.getClassOf(id) == kClassAssetRef))
			continue;
		uint32 classId = _data.getClassOf(id);
		bool isLayoutItem = i >= viewCount;
		if (isLayoutItem ? covered(id) : viewCovered(id))
			continue;
		if (!isLayoutItem && classId == kClassNav)
			add(Common::String::format("nav:%u", id));
		else if (!isLayoutItem && classId == kClassCharView)
			add(Common::String::format("click:%u", id));
		else if (hasEvent(id, kEventMouseClick))
			add(Common::String::format("click:%u", id));
		if (hasEvent(id, kEventMouseDoubleClick))
			add(Common::String::format("dclick:%u", id));
		if (hasEvent(id, kEventRollInto))
			add(Common::String::format("rollin:%u", id));
		if (hasEvent(id, kEventRollOutOf))
			add(Common::String::format("rollout:%u", id));
	}

	// Icons: the enabled action and emotion icons
	static const uint32 iconClasses[2] = {kClassActionIcon, kClassEmotionIcon};
	for (uint c = 0; c < 2 && !modal; c++) {
		Common::Array<NeoEntry> entries;
		_data.getHdb().getObjects(iconClasses[c], entries);
		for (uint i = 0; i < entries.size(); i++) {
			if (isEnabled(entries[i].key))
				add(Common::String::format("click:%u", entries[i].key));
		}
	}

	if (modal) {
		// the bar is suspended: no putback, no inventory click
	} else if (isHolding())
		add("putback");
	else {
		for (uint i = 0; i < _inventory.size(); i++) {
			add(Common::String::format("click:%u", _inventory[i]));
			if (hasEvent(_inventory[i], kEventMouseDoubleClick))
				add(Common::String::format("dclick:%u", _inventory[i]));
		}
	}

	if (!modal && getPreferenceValue(kPrefArtificialIntuition) != 0 && !isAISuspended() && (_ai.glowOn || isHintAvailable()))
		add("aiclick");

	if (_focus) {
		add("key:13");
		add("key:27");
	}
}

} // End of namespace XFiles
