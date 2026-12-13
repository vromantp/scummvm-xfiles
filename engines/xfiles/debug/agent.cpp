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
#include "common/formats/json.h"
#include "common/fs.h"
#include "common/hashmap.h"
#include "common/system.h"

#include "xfiles/debug/agent.h"
#include "xfiles/debug/vcdump.h"
#include "xfiles/media/movie.h"
#include "xfiles/parse.h"
#include "xfiles/script/script.h"
#include "xfiles/script/vcdata.h"
#include "xfiles/ui/view_band.h"
#include "xfiles/xfiles.h"

namespace XFiles {

// The agent control channel (docs/engine/agent-interface.md). AgentChannel is the transport, the XFilesEngine methods
// below are the commands. The engine sends IDs, rects and numbers only

// -- Transport ----------------------------------------------------------------

bool AgentChannel::open(const Common::Path &dir) {
	_inPath = dir.join("in.jsonl");
	_inOffset = 0;
	_buffer.clear();
	Common::FSNode in(_inPath);
	if (in.exists()) {
		Common::SeekableReadStream *stream = in.createReadStream();
		if (stream) {
			_inOffset = stream->size();
			delete stream;
		}
	}
	delete _out;
	_out = Common::FSNode(dir.join("out.jsonl")).createWriteStream(false);
	return _out != nullptr;
}

bool AgentChannel::poll(Common::String &line) {
	if (_buffer.find('\n') == Common::String::npos) {
		Common::FSNode in(_inPath);
		if (in.exists()) {
			Common::SeekableReadStream *stream = in.createReadStream();
			if (stream) {
				int64 size = stream->size();
				if (size > _inOffset && stream->seek(_inOffset)) {
					byte chunk[1024];
					while (_inOffset < size) {
						uint32 want = (uint32)MIN<int64>(sizeof(chunk), size - _inOffset);
						uint32 got = stream->read(chunk, want);
						if (!got)
							break;
						_buffer += Common::String((const char *)chunk, got);
						_inOffset += got;
					}
				}
				delete stream;
			}
		}
	}
	uint end = _buffer.find('\n');
	if (end == Common::String::npos)
		return false;
	line = _buffer.substr(0, end);
	_buffer = _buffer.substr(end + 1);
	while (!line.empty() && line.lastChar() == '\r')
		line.deleteLastChar();
	return true;
}

void AgentChannel::send(const Common::String &line) {
	_out->write(line.c_str(), line.size());
	_out->writeByte('\n');
	_out->flush();
}

// -- State ----------------------------------------------------------------------

void XFilesEngine::agentHold(bool hold) {
	// The game stands still while the client thinks: the freeze of Alt+P without its layout (setScenePause)
	if (hold == _agentHeld)
		return;
	_agentHeld = hold;
	if (hold) {
		pauseGame(true);
		pauseTimedText(true);
	} else {
		pauseGame(false);
		pauseTimedText(false);
	}
}

bool XFilesEngine::agentSettled() const {
	if (!_script || _pendingLoad.valid)
		return false;
	if (_menuReopen)
		return false;
	if (_menuOpen)
		return true;
	if (_menuLayout)
		return !_script->isBusy();
	if (_script->isEndGamePending())
		return _script->getEndGameValue() != 0 && getPreference(kPrefAutoRewind);
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	return (queue.empty() || isStillVideo(queue[0])) && _script->isViewActive() && !_script->isBusy() &&
		   !_script->isViewChangeQueued() && _delayedPlays.empty() && !_whiteHold;
}

static const char *interfaceKind(Interface::HitKind kind) {
	switch (kind) {
	case Interface::kHitItem:
		return "item";
	case Interface::kHitInventory:
		return "inventory";
	case Interface::kHitEmotion:
		return "emotion";
	case Interface::kHitAction:
		return "action";
	case Interface::kHitEvidence:
	case Interface::kHitEvidenceRow:
		return "evidence";
	case Interface::kHitAIIcon:
		return "ai";
	default:
		return nullptr;
	}
}

void XFilesEngine::scanTargets(Common::Array<AgentTarget> &out) {
	// The grid scan of logStepPoint for every step at once: one entry per step string, in order of the first point
	uint32 begin = g_system->getMillis();
	struct Found {
		Common::String step;
		int minX, minY, maxX, maxY;
		int64 sumX, sumY;
		Common::Array<Common::Point> points;
	};
	Common::Array<Found> found;
	Common::HashMap<Common::String, uint> index;
	bool hiddenBar = isBarHidden();
	_interface->updateBar(Common::Point(kScreenWidth / 2, kScreenHeight - 10), hiddenBar);
	for (int y = 2; y < kScreenHeight; y += 4) {
		for (int x = 2; x < kScreenWidth; x += 4) {
			Common::Point pos(x, y);
			Common::String step = stepAt(pos);
			if (step.empty())
				continue;
			if (!index.contains(step)) {
				index[step] = found.size();
				found.push_back(Found());
				Found &f = found.back();
				f.step = step;
				f.minX = f.maxX = x;
				f.minY = f.maxY = y;
				f.sumX = f.sumY = 0;
			}
			Found &f = found[index[step]];
			f.minX = MIN(f.minX, x);
			f.maxX = MAX(f.maxX, x);
			f.minY = MIN(f.minY, y);
			f.maxY = MAX(f.maxY, y);
			f.sumX += x;
			f.sumY += y;
			f.points.push_back(pos);
		}
	}
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	bool playing = !queue.empty() && !isStillVideo(queue[0]);
	Common::Rect video = movieRect();
	for (uint i = 0; i < found.size(); i++) {
		const Found &f = found[i];
		int cx = (int)(f.sumX / (int64)f.points.size()), cy = (int)(f.sumY / (int64)f.points.size());
		Common::Point best = f.points[0];
		int bestDist = 0x7fffffff;
		for (uint j = 0; j < f.points.size(); j++) {
			int dx = f.points[j].x - cx, dy = f.points[j].y - cy;
			if (dx * dx + dy * dy < bestDist) {
				bestDist = dx * dx + dy * dy;
				best = f.points[j];
			}
		}
		AgentTarget target;
		target.step = f.step;
		target.rect = Common::Rect(f.minX, f.minY, f.maxX + 1, f.maxY + 1);
		target.at = best;
		target.cls = 0;
		if (f.step.hasPrefix("ask:")) {
			target.kind = "topic";
		} else if (f.step == "aiclick") {
			target.kind = "ai";
		} else if (f.step.hasPrefix("nav:")) {
			target.kind = "nav";
		} else if (f.step.hasPrefix("menu:")) {
			target.kind = "menu";
		} else {
			const char *kind = interfaceKind(_interface->hitTest(best).kind);
			if (!kind) {
				ViewHit hit = hitView(best);
				kind = hit.kind == ViewHit::kCharView ? "character" : "explorable";
			}
			target.kind = kind;
		}
		if (target.step != "aiclick" && !target.step.hasPrefix("menu:"))
			target.cls = _data->getClassOf(parseIntOr0(target.step.c_str() + target.step.findFirstOf(':') + 1));
		if (playing) {
			// A click reaches an interface item, and the other interface kinds outside the video's rect (runMovieFrame)
			Common::String kind(target.kind);
			bool isInterface = kind == "item" || kind == "inventory" || kind == "emotion" || kind == "action" || kind == "evidence" || kind == "ai";
			bool inside = video.isEmpty() || video.contains(target.at);
			if (!(kind == "item" || (isInterface && !inside)))
				continue;
		}
		out.push_back(target);
	}
	_interface->updateBar(_mouse, hiddenBar);
	debugC(1, kDebugScript, "-- agent scan %u ms, %u targets", g_system->getMillis() - begin, out.size());
}

static Common::String rectJson(const Common::Rect &r) {
	return Common::String::format("[%d,%d,%d,%d]", r.left, r.top, r.right, r.bottom);
}

Common::String XFilesEngine::agentObservation(bool settled) {
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	Common::String o = Common::String::format("{\"seq\":%u,\"t\":%u,\"settled\":%s", ++_agentSeq, gameMillis(),
											  settled ? "true" : "false");
	o += Common::String::format(",\"pos\":[%u,%u,%u,%u],\"view_active\":%s", _script->getNode(), _script->getLocation(),
								_script->getViewPoint(), _script->getView(), _script->isViewActive() ? "true" : "false");
	if (!queue.empty())
		o += Common::String::format(",\"video\":[%u,%u]", queue[0], _video && _video->isOpen() ? _video->getTime() : 0);
	else
		o += ",\"video\":null";
	o += Common::String::format(",\"menu\":%s,\"menu_layout\":%s", _menuOpen ? "true" : "false", _menuLayout ? "true" : "false");
	bool question = _script->isEndGamePending() && _script->getEndGameValue() != 0 && getPreference(kPrefAutoRewind);
	o += question ? ",\"question\":\"try_again\"" : ",\"question\":null";

	Common::Array<AgentTarget> targets;
	scanTargets(targets);
	o += ",\"targets\":[";
	for (uint i = 0; i < targets.size(); i++) {
		const AgentTarget &t = targets[i];
		o += Common::String::format("%s{\"step\":\"%s\",\"kind\":\"%s\",\"cls\":%u,\"rect\":%s,\"at\":[%d,%d]}", i ? "," : "",
									t.step.c_str(), t.kind, t.cls, rectJson(t.rect).c_str(), t.at.x, t.at.y);
	}
	o += "],\"hot\":[";
	if (_hotMovie && !_hotMovie->hasEnded() && (queue.empty() || _hotMovie == _video)) {
		uint32 now = _hotMovie->getTime();
		Common::Point band = getBandPosition(*_hotMovie);
		const Common::Array<HotEntry> &entries = _hot.getEntries();
		bool first = true;
		for (uint i = 0; i < entries.size(); i++) {
			const HotEntry &e = entries[i];
			if (now < e.startMs || now >= e.endMs)
				continue;
			Common::Rect r(band.x + e.rect.left, band.y + e.rect.top, band.x + e.rect.right, band.y + e.rect.bottom);
			o += Common::String::format("%s{\"kind\":%u,\"rect\":%s,\"at\":[%d,%d],\"ms_left\":%u}", first ? "" : ",", e.kind,
										rectJson(r).c_str(), (r.left + r.right) / 2, (r.top + r.bottom) / 2, e.endMs - now);
			first = false;
		}
	}
	o += "],\"inventory\":[";
	const Common::Array<uint32> &inventory = _script->getInventory();
	for (uint i = 0; i < inventory.size(); i++)
		o += Common::String::format("%s%u", i ? "," : "", inventory[i]);
	o += "]";
	if (_script->isHolding())
		o += Common::String::format(",\"held\":[%u,%d]", _script->getHeldVariable(), _script->getHeldValue());
	else
		o += ",\"held\":null";
	if (_dialogBox.isOpen()) {
		Common::Array<uint32> topics;
		_script->getBoxTopics(_dialogBox.getCharView(), topics);
		o += Common::String::format(",\"dialog\":{\"charview\":%u,\"topics\":[", _dialogBox.getCharView());
		for (uint i = 0; i < topics.size(); i++)
			o += Common::String::format("%s%u", i ? "," : "", topics[i]);
		o += "]}";
	} else {
		o += ",\"dialog\":null";
	}
	Common::Array<uint> ids;
	const Common::HashMap<uint, Script::Timer> &timers = _script->getTimers();
	for (Common::HashMap<uint, Script::Timer>::const_iterator it = timers.begin(); it != timers.end(); ++it)
		ids.push_back(it->_key);
	Common::sort(ids.begin(), ids.end());
	o += ",\"timers\":[";
	for (uint i = 0; i < ids.size(); i++) {
		uint32 left = 0;
		getTimerLeft(ids[i], left);
		o += Common::String::format("%s{\"id\":%u,\"ms_left\":%u,\"periodic\":%d}", i ? "," : "", ids[i], left,
									timers[ids[i]].periodic ? 1 : 0);
	}
	int32 difficulty = _script->getPreferenceValue(kPrefActionSceneDifficulty);
	o += Common::String::format("],\"difficulty\":\"%c\",\"watch\":{", difficulty > 31 && difficulty < 127 ? (char)difficulty : '?');
	for (uint i = 0; i < _agentWatch.size(); i++)
		o += Common::String::format("%s\"%u\":%d", i ? "," : "", _agentWatch[i], _script->getVariable(_agentWatch[i]));
	o += "},\"text\":{";
	bool firstText = true;
	if (_captions.hasCard()) {
		o += Common::String::format("\"card\":[%d,%d,%d,%d]", _cardArgs[0], _cardArgs[1], _cardArgs[2], _cardArgs[3]);
		firstText = false;
	}
	if (!queue.empty() && _video && _video->isOpen() && getPreference(kPrefClosedCaptioning) && !_video->getCaption().empty())
		o += Common::String::format("%s\"caption\":[%u,%u]", firstText ? "" : ",", queue[0], _video->getTime());
	o += "}}";
	return o;
}

void XFilesEngine::agentReply(const char *error) {
	agentHold(true);
	Common::String reply = Common::String::format("{\"id\":%u,\"ok\":%s", _agentId, error ? "false" : "true");
	if (error)
		reply += Common::String::format(",\"error\":\"%s\"", error);
	if (_agentPhase == kAgentStart)
		reply += ",\"format\":\"xfiles-agent 1\"";
	reply += ",\"obs\":" + agentObservation(agentSettled()) + "}";
	_agentChannel->send(reply);
	_agentPhase = kAgentIdle;
}

void XFilesEngine::agentStartRun(int32 ms) {
	agentHold(false);
	_agentStart = g_system->getMillis();
	_agentMs = ms;
	_agentSettledSince = 0;
	_agentPhase = kAgentRun;
}

// -- Commands -------------------------------------------------------------------

static bool jsonInt(const Common::JSONObject &o, const char *key, int64 &value) {
	if (!o.contains(key) || !o.getVal(key)->isIntegerNumber())
		return false;
	value = o.getVal(key)->asIntegerNumber();
	return true;
}

void XFilesEngine::agentCommand(const Common::String &line) {
	Common::JSONValue *json = Common::JSON::parse(line.c_str());
	int64 id = 0;
	if (!json || !json->isObject() || !jsonInt(json->asObject(), "id", id) || id <= 0 || !json->asObject().contains("cmd") ||
		!json->asObject().getVal("cmd")->isString()) {
		_agentId = json && json->isObject() && jsonInt(json->asObject(), "id", id) && id > 0 ? (uint32)id : 0;
		delete json;
		agentReply("bad command");
		return;
	}
	_agentId = (uint32)id;
	const Common::JSONObject &o = json->asObject();
	const Common::String cmd = o.getVal("cmd")->asString();
	int64 n = 0;
	int32 ms = jsonInt(o, "ms", n) && n >= 0 ? (int32)n : -1;
	const char *error = nullptr;
	bool done = true; // reply now; a command that runs time sets this to false

	if (cmd == "observe") {
		// no time passes
	} else if (cmd == "state") {
		VCSave snapshot;
		fillSnapshot(snapshot);
		Common::String state = dumpState(*_data, *_script, &snapshot, true);
		// Raw line breaks are only layout in JSON: drop them so that the reply stays one line
		Common::String flat;
		for (uint i = 0; i < state.size(); i++) {
			if (state[i] != '\n' && state[i] != '\r')
				flat += state[i];
		}
		_agentChannel->send(Common::String::format("{\"id\":%u,\"ok\":true,\"state\":%s}", _agentId, flat.c_str()));
		delete json;
		return;
	} else if (cmd == "save") {
		if (!jsonInt(o, "slot", n) || n < 0)
			error = "bad command";
		else if (!canSaveGameStateCurrently(nullptr) || saveGameState((int)n, "agent").getCode() != Common::kNoError)
			error = "cannot save now";
	} else if (cmd == "seed") {
		if (!jsonInt(o, "n", n) || n <= 0) {
			error = "bad command";
		} else {
			_agentSeed = (uint32)n;
			_script->setFixedSeeds(_agentSeed);
			_script->setRandomSeed(_agentSeed);
		}
	} else if (cmd == "set") {
		if (o.contains("watch") && o.getVal("watch")->isArray()) {
			_agentWatch.clear();
			const Common::JSONArray &list = o.getVal("watch")->asArray();
			for (uint i = 0; i < list.size(); i++) {
				if (list[i]->isIntegerNumber())
					_agentWatch.push_back((uint32)list[i]->asIntegerNumber());
			}
		}
		if (jsonInt(o, "settle_ms", n) && n >= 0)
			_agentSettleMs = (uint32)n;
		if (jsonInt(o, "max_ms", n) && n > 0)
			_agentMaxMs = (uint32)n;
		if (o.contains("skip_videos") && o.getVal("skip_videos")->isBool())
			_agentSkipVideos = o.getVal("skip_videos")->asBool();
	} else if (cmd == "quit") {
		agentReply(nullptr);
		quitGame();
		delete json;
		return;
	} else if (cmd == "load") {
		if (!jsonInt(o, "slot", n) || n < 0) {
			error = "bad command";
		} else {
			agentHold(false);
			if (loadGameState((int)n).getCode() != Common::kNoError) {
				error = "load failed";
			} else {
				agentStartRun(-1);
				done = false;
			}
		}
	} else if (cmd == "step") {
		agentStartRun(ms);
		done = false;
	} else if (cmd == "act") {
		Common::String target = o.contains("target") && o.getVal("target")->isString() ? o.getVal("target")->asString() : Common::String();
		Common::Point offset;
		if (o.contains("at") && o.getVal("at")->isArray() && o.getVal("at")->asArray().size() == 2) {
			const Common::JSONArray &at = o.getVal("at")->asArray();
			if (at[0]->isIntegerNumber() && at[1]->isIntegerNumber())
				offset = Common::Point((int)at[0]->asIntegerNumber(), (int)at[1]->asIntegerNumber());
		}
		const Common::Array<uint32> &queue = _script->getVideoQueue();
		if (target.empty()) {
			error = "bad command";
		} else if (target.hasPrefix("click:") || target.hasPrefix("nav:") || target.hasPrefix("ask:") || target == "aiclick") {
			Common::Array<AgentTarget> targets;
			scanTargets(targets);
			uint i = 0;
			while (i < targets.size() && targets[i].step != target)
				i++;
			if (i == targets.size()) {
				error = "unknown target";
			} else {
				agentHold(false);
				_agentClickStep = offset.x || offset.y ? Common::String() : target; // an aimed click does not wait for the point
				_agentClickAt = Common::Point(targets[i].at.x + offset.x, targets[i].at.y + offset.y);
				_agentClickAt.x = CLIP<int16>(_agentClickAt.x, 0, kScreenWidth - 1);
				_agentClickAt.y = CLIP<int16>(_agentClickAt.y, 0, kScreenHeight - 1);
				_mouse = _agentClickAt;
				Common::Point canvas = toCanvas(_mouse);
				g_system->warpMouse(canvas.x, canvas.y);
				_agentMs = ms;
				_agentStart = g_system->getMillis();
				_agentPhase = kAgentClick;
				done = false;
			}
		} else if (target.hasPrefix("menu:")) {
			// A click on a menu entry; Save and Load take a slot instead of ScummVM's dialogs
			Common::Array<AgentTarget> targets;
			scanTargets(targets);
			uint i = 0;
			while (i < targets.size() && targets[i].step != target)
				i++;
			if (i == targets.size()) {
				error = "unknown target";
			} else {
				Common::Point point(CLIP<int>(targets[i].at.x + offset.x, 0, kScreenWidth - 1),
									CLIP<int>(targets[i].at.y + offset.y, 0, kScreenHeight - 1));
				MenuEntry entry = hitMenu(point);
				if ((entry == kMenuSave || entry == kMenuLoad) && (!jsonInt(o, "slot", n) || n < 0)) {
					error = "bad command";
				} else {
					_mouse = point;
					Common::Point canvas = toCanvas(_mouse);
					g_system->warpMouse(canvas.x, canvas.y);
					clickMenu(point); // the log line and the click sound
					if (entry == kMenuSave) {
						if (!canSaveGameStateCurrently(nullptr)) {
							error = "cannot save now";
						} else {
							commitCheckpoint();
							if (saveGameState((int)n, "agent").getCode() != Common::kNoError) {
								error = "cannot save now";
							} else {
								agentStartRun(ms);
								done = false;
							}
						}
					} else if (entry == kMenuLoad) {
						agentHold(false);
						if (loadGameState((int)n).getCode() != Common::kNoError) {
							error = "load failed";
						} else {
							agentStartRun(-1);
							done = false;
						}
					} else if (entry == kMenuQuit) {
						agentReply(nullptr); // reply before quitting
						menuChoice(entry);
						delete json;
						return;
					} else {
						menuChoice(entry);
						agentStartRun(ms);
						done = false;
					}
				}
			}
		} else if (target == "escape") {
			if (escapeKey()) {
				agentStartRun(ms);
				done = false;
			} else {
				error = "unknown target";
			}
		} else if (target.hasPrefix("hot:")) {
			uint kind = parseIntOr0(target.c_str() + 4);
			const HotEntry *live = nullptr;
			if (_hotMovie && !_hotMovie->hasEnded() && (queue.empty() || _hotMovie == _video)) {
				uint32 now = _hotMovie->getTime();
				const Common::Array<HotEntry> &entries = _hot.getEntries();
				for (uint i = 0; i < entries.size() && !live; i++) {
					if (entries[i].kind == kind && now >= entries[i].startMs && now < entries[i].endMs)
						live = &entries[i];
				}
			}
			if (!live) {
				error = "no live hot";
			} else {
				Common::Point band = getBandPosition(*_hotMovie);
				Common::Point pos(band.x + (live->rect.left + live->rect.right) / 2 + offset.x,
								  band.y + (live->rect.top + live->rect.bottom) / 2 + offset.y);
				agentHold(false);
				debugC(1, kDebugScript, "-- agent click hot:%u at %d,%d", kind, pos.x, pos.y);
				_mouse = pos;
				handleClick(pos);
				agentStartRun(ms);
				done = false;
			}
		} else if (target == "answer:yes" || target == "answer:no") {
			if (!_script->isEndGamePending() || _stepAnswer >= 0) {
				error = "unknown target";
			} else {
				agentHold(false);
				_stepAnswer = target == "answer:yes" ? 1 : 0;
				agentStartRun(ms);
				done = false;
			}
		} else if (target.hasPrefix("key:")) {
			int key = parseIntOr0(target.c_str() + 4);
			if (key <= 0) {
				error = "unknown target";
			} else {
				agentHold(false);
				_script->keyPress((uint)key);
				agentStartRun(ms);
				done = false;
			}
		} else if (target.hasPrefix("drag:")) {
			// drag:ICON:CHARVIEW: an idea icon of the open box dropped on a character view (the step idea:ICON:CHARVIEW)
			Common::Array<uint32> icons;
			_script->getBoxIdeaIcons(icons);
			uint icon = parseIntOr0(target.c_str() + 5);
			size_t colon = target.findFirstOf(':', 5);
			uint charView = colon == Common::String::npos ? 0 : parseIntOr0(target.c_str() + colon + 1);
			bool found = false;
			for (uint i = 0; i < icons.size(); i++)
				found = found || icons[i] == icon;
			if (!icon || !charView || !found || !_dialogBox.isOpen()) {
				error = "unknown target";
			} else {
				agentHold(false);
				_script->step(Common::String::format("idea:%u:%u", icon, charView));
				agentStartRun(ms);
				done = false;
			}
		} else if (target == "skip") {
			if (queue.empty() || !_video || !_video->isPlaying()) {
				error = "unknown target";
			} else {
				agentHold(false);
				_video->stop();
				agentStartRun(ms);
				done = false;
			}
		} else {
			error = "unknown target";
		}
	} else {
		error = "bad command";
	}
	delete json;
	if (done || error)
		agentReply(error);
}

// -- Frame ------------------------------------------------------------------------

void XFilesEngine::agentRunning() {
	uint32 now = g_system->getMillis();
	// skip_videos: a clip with no .HOT entries has nothing to click in it; ignores the Skip Clips preference
	const Common::Array<uint32> &queue = _script->getVideoQueue();
	if (_agentSkipVideos && !queue.empty() && !isStillVideo(queue[0]) && _video && _video->isPlaying() &&
		(_hotMovie != _video || _hot.isEmpty()))
		_video->stop();
	if (_agentMs >= 0) {
		if (now - _agentStart >= (uint32)_agentMs)
			agentReply(nullptr);
		return;
	}
	if (agentSettled()) {
		if (!_agentSettledSince)
			_agentSettledSince = MAX<uint32>(1, now);
		if (now - _agentSettledSince >= _agentSettleMs) {
			agentReply(nullptr);
			return;
		}
	} else {
		_agentSettledSince = 0;
	}
	if (now - _agentStart >= _agentMaxMs)
		agentReply("timeout");
}

void XFilesEngine::runAgent() {
	// Called at the end of every frame once the step list is done (runSteps): one command at a time
	switch (_agentPhase) {
	case kAgentStart:
		if (!_agentStart)
			_agentStart = MAX<uint32>(1, g_system->getMillis());
		agentRunning();
		break;
	case kAgentIdle: {
		Common::String line;
		if (_agentChannel->poll(line))
			agentCommand(line);
		break;
	}
	case kAgentClick: {
		uint32 now = g_system->getMillis();
		if (_agentClickStep.empty() || stepAt(_agentClickAt) == _agentClickStep) {
			debugC(1, kDebugScript, "-- agent click %s at %d,%d", _agentClickStep.c_str(), _agentClickAt.x, _agentClickAt.y);
			handleClick(_agentClickAt);
			agentStartRun(_agentMs);
		} else if (now - _agentStart > 2000) {
			agentReply("target gone");
		}
		break;
	}
	case kAgentRun:
		agentRunning();
		break;
	}
}

} // End of namespace XFiles
