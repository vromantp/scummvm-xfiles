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

#include "common/file.h"
#include "common/system.h"
#include "image/png.h"

#include "xfiles/media/movie.h"
#include "xfiles/parse.h"
#include "xfiles/script/vcdata.h"
#include "xfiles/ui/view_band.h"
#include "xfiles/debug/vcdump.h"
#include "xfiles/xfiles.h"

namespace XFiles {

// Comparison with reference runs: the xfiles_shots screenshots and the xfiles_steps step list

// The delays xfref.dll waits before its shots: after a view is activated
// and no video plays, and after the dialog box is drawn
static const uint32 kShotViewDelay = 1500;
static const uint32 kShotBoxDelay = 600;

void XFilesEngine::scheduleShot(const char *reason, uint32 id, uint32 delay) {
	// A later event replaces a pending shot, as in xfref.dll
	_shotReason = reason;
	_shotId = id;
	_shotDue = g_system->getMillis() + delay;
	if (!_shotDue)
		_shotDue = 1;
}

void XFilesEngine::updateShots() {
	if (_shotsDir.empty())
		return;
	// A view counts once it is activated (xfref.dll: obj.activate kind=4),
	// the box whenever it comes on screen (dbox.show on=1)
	if (_script->isViewActive() && _script->getView() != _shotView) {
		_shotView = _script->getView();
		scheduleShot("view", _shotView, kShotViewDelay);
	}
	bool box = _dialogBox.isOpen() && _script->getVideoQueue().empty();
	if (box && !_shotBox)
		scheduleShot("dbox", _dialogBox.getCharView(), kShotBoxDelay);
	_shotBox = box;
	if (_shotDue && _shotReason == "view" && !_script->getVideoQueue().empty())
		_shotDue = g_system->getMillis() + kShotViewDelay; // After the video
	if (_shotDue && (int32)(g_system->getMillis() - _shotDue) >= 0) {
		saveShot();
		_shotDue = 0;
	}
}

void XFilesEngine::saveShot() {
	Common::String name = Common::String::format("%04u-%s-%u.png", ++_shots, _shotReason.c_str(), _shotId);
	Common::DumpFile file;
	// The widescreen canvas (B-352): the shot is what present() sends, the screen at its offset between black sides
	Graphics::Surface canvas;
	if (_wideDx)
		composeWide(canvas, _bandZoomed);
	if (!file.open(_shotsDir.join(name), true) || !Image::writePNG(file, _wideDx ? canvas : _screen))
		warning("Cannot write the screenshot %s", name.c_str());
	canvas.free();
	debugC(1, kDebugScript, "-- shot %s", name.c_str());
}

void XFilesEngine::stepClickHot(const Common::String &step, const Common::Array<uint32> &queue) {
	// Engine only (B-177): wait until a .HOT entry of the view's clip is live (hot) or its window has
	// passed (hotlate), then click the middle of its rectangle
	bool late = step == "xclick:hotlate";
	if (_hotMovie && !_hotMovie->hasEnded() && (queue.empty() || _hotMovie == _video)) {
		uint32 now = _hotMovie->getTime();
		const Common::Array<HotEntry> &entries = _hot.getEntries();
		for (uint i = 0; i < entries.size(); i++) {
			const HotEntry &e = entries[i];
			if (late ? now >= e.endMs : (now >= e.startMs && now < e.endMs)) {
				Common::Point band = getBandPosition(*_hotMovie);
				Common::Point pos(band.x + (e.rect.left + e.rect.right) / 2, band.y + (e.rect.top + e.rect.bottom) / 2);
				debugC(1, kDebugScript, "-- xclick %s at %d,%d (clip time %u)", late ? "after the window" : "in the window", pos.x, pos.y,
					now);
				_mouse = pos;
				handleClick(pos);
				return;
			}
		}
	}
	_nextStep--; // not yet: try again next frame
}

void XFilesEngine::stepAnswer(const Common::String &step) {
	// Engine only (B-176): the answer to EndGame's "Try again?" (answer:yes, answer:no); waits for the question
	if (!_script->isEndGamePending() || _stepAnswer >= 0) {
		_nextStep--;
		return;
	}
	_stepAnswer = step == "answer:yes" ? 1 : 0;
}

void XFilesEngine::stepMouse(const Common::String &step) {
	// Engine only (B-228): move the mouse to a screen position, no click (the sim ignores it)
	int32 x = 0, y = 0;
	const char *comma = parseInt(step.c_str() + 6, x);
	if (comma && *comma == ',' && parseInt(comma + 1, y)) {
		_mouse = Common::Point(x, y);
		Common::Point canvas = toCanvas(Common::Point(x, y));
		g_system->warpMouse(canvas.x, canvas.y);
	}
}

void XFilesEngine::stepClickAt(const Common::String &step, const Common::Array<uint32> &queue) {
	// A click at a screen position (the menu's while it is up): xclick:X,Y (engine only), dead:X,Y (steps.py: a click the
	// exe ignores while its AI hint's still is shown; the sim does nothing, the engine must ignore it too)
	int32 x = 0, y = 0;
	const char *comma = parseInt(step.c_str() + step.findFirstOf(':') + 1, x);
	if (comma && *comma == ',' && parseInt(comma + 1, y)) {
		Common::Point pos(x, y);
		_mouse = pos;
		if (_menuOpen)
			menuChoice(clickMenu(pos));
		// The white takes no clicks (B-288); the X corner and the camera are live over a video (B-393)
		else if (((queue.empty() || isStillVideo(queue[0])) && !_whiteHold) ||
				 (step.hasPrefix("xclick:") && (takesCorner(pos) || (!_whiteHold && inCameraRect(pos)))))
			handleClick(pos);
	}
}

void XFilesEngine::fastForwardDeadClick(const Common::String &step) {
	// dead:X,Y in the fast-forward (steps.py): a click the exe ignores while its AI hint's still is shown. Nothing plays
	// there, so the still heading the script's queue stands in for the shown video; the click goes through handleClick,
	// which must drop it (a bug that navigates shows as a difference)
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	int32 x = 0, y = 0;
	const char *comma = parseInt(step.c_str() + 5, x);
	if (queue.empty() || !isStillVideo(queue[0]) || !comma || *comma != ',' || !parseInt(comma + 1, y))
		return;
	Common::Point pos(x, y);
	_mouse = pos;
	_fastForwardClick = true;
	_movieCursor = true;
	handleClick(pos);
	_movieCursor = false;
	_fastForwardClick = false;
}

void XFilesEngine::stepState(const Common::String &step) {
	// Engine only: write the state as `state json FILE` does
	VCSave snapshot;
	fillSnapshot(snapshot);
	Common::String json = dumpState(*_data, *_script, &snapshot);
	Common::DumpFile file;
	if (!file.open(Common::Path(step.substr(6), '/'), true) || file.write(json.c_str(), json.size()) != json.size())
		warning("Cannot write the state to %s", step.c_str() + 6);
}

void XFilesEngine::stepSaveLoad(const Common::String &step) {
	// Engine only: save to or load from a ScummVM slot (the load runs at the start of the next frame)
	int slot = parseIntOr0(step.c_str() + 9);
	Common::Error error = step[0] == 's' ? saveGameState(slot, "step") : loadGameState(slot);
	if (error.getCode() != Common::kNoError)
		warning("%s failed: %s", step.c_str(), error.getDesc().c_str());
}

void XFilesEngine::stepAIClick() {
	// Engine only: a click on the AI icon (a glowing one goes to its view, else the next hint)
	debugC(1, kDebugScript, "-- click: AI icon (step)");
	_script->updateHintSilent();
	if (_script->isAISuspended()) {
		debugC(1, kDebugScript, "   suspended: no hit");
		return;
	}
	if (_script->isHintGlowing())
		_script->clickAIIcon();
	else
		_script->clickAIHint();
}

void XFilesEngine::runSteps() {
	// xfref.dll holds input commands while a shot is pending (not while
	// it waits for a video). What follows a gun shot is waited for, as the exe blocks until it starts
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	if (!isScripted() || (_shotDue && queue.empty()) || _waitTimer >= 0 || _sound.hasFollowUp())
		return;
	// A trailing delay step waits out its time before the end-of-steps quit
	if (_nextStep >= _steps.size() && _delayUntil) {
		if ((int32)(gameMillis() - _delayUntil) < 0)
			return;
		_delayUntil = 0;
	}
	if (_nextStep >= _steps.size()) {
		// The agent control channel (agent.cpp) takes over when the step list, if any, is done
		if (_agent) {
			runAgent();
			return;
		}
		// Done: quit once the videos have played (and a tool's delayed clip has started)
		if (queue.empty() && _delayedPlays.empty())
			quitGame();
		return;
	}
	if (_waitVideo) {
		if (!queue.empty() && queue[0] == _waitVideo)
			return;
		_waitVideo = 0;
	}
	if (_delayUntil) {
		if ((int32)(gameMillis() - _delayUntil) < 0)
			return;
		_delayUntil = 0;
	}
	while (_nextStep < _steps.size()) {
		const Common::String &step = _steps[_nextStep++];
		if (step.hasPrefix("point:")) {
			// Engine only (B-292): log the screen point of a step (the route before it comes from xfiles_fastforward)
			logStepPoint(step.substr(6));
			continue;
		}
		if (step.hasPrefix("delay:")) {
			// Engine only: let MS of game time pass (the head credits, timers)
			_delayUntil = MAX<uint32>(1, gameMillis() + parseIntOr0(step.c_str() + 6));
			return;
		}
		if (step == "wait") {
			// The end of the playing video, in real time
			if (!queue.empty()) {
				_waitVideo = queue[0];
				return;
			}
			continue;
		}
		if (step == "skip") {
			// A right-click inside the playing video with Skip Clips on, as SoundObj_OnSkip ends it, looping or not
			if (queue.empty())
				continue;
			if (!_video || !_video->isPlaying()) {
				_nextStep--;
				return;
			}
			_video->stop();
			return;
		}
		if (step == "shot") {
			// The input command shot of xfref.dll: a screenshot now
			scheduleShot("shot", 0, 100);
			return;
		}
		if (step == "xclick:hot" || step == "xclick:hotlate") {
			stepClickHot(step, queue);
			return;
		}
		if (step.hasPrefix("answer:")) {
			stepAnswer(step);
			return;
		}
		if (step.hasPrefix("mouse:")) {
			stepMouse(step);
			continue;
		}
		if (step.hasPrefix("xclick:") || step.hasPrefix("dead:")) {
			stepClickAt(step, queue);
			return;
		}
		if (step.hasPrefix("state:")) {
			stepState(step);
			continue;
		}
		if (step.hasPrefix("savegame:") || step.hasPrefix("loadgame:")) {
			stepSaveLoad(step);
			return;
		}
		if (step == "aiclick") {
			stepAIClick();
			return;
		}
		if (step == "escape") {
			// Engine only: the Escape key
			escapeKey();
			return;
		}
		if (step.hasPrefix("arrow:")) {
			// Engine only: an arrow key, 0 left, 1 right, 2 up, 3 down
			handleArrow(step.lastChar() - '0');
			return;
		}
		if (step == "pausegame") {
			// Engine only: Alt+P
			setScenePause(!_scenePaused);
			return;
		}
		if (step.hasPrefix("timer:")) {
			// The engine's timers run in real time: wait for this one to
			// expire, if it runs
			uint timer = parseIntOr0(step.c_str() + 6);
			if (_script->getTimers().contains(timer)) {
				_waitTimer = timer;
				return;
			}
			continue;
		}
		// A character view clicked opens the dialog box, as handleClick does
		VCCharView cv;
		if (step.hasPrefix("click:") && _data->getCharView(parseIntOr0(step.c_str() + 6), cv)) {
			_script->click(cv.id);
			if (_script->opensBoxOnClick())
				openDialogBox(cv);
		} else if (step.hasPrefix("ask:")) {
			askTopic(parseIntOr0(step.c_str() + 4));
		} else {
			_script->step(step);
		}
		return;
	}
}

} // End of namespace XFiles
