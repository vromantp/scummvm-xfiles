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

#include "common/debug.h"
#include "common/textconsole.h"

#include "xfiles/detection.h"
#include "xfiles/script/script.h"
#include "xfiles/script/script_trace.h"

namespace XFiles {

enum ConditionOp {
	kCondEqual = 0,
	kCondNotEqual = 1,
	kCondGreater = 2,
	kCondLess = 3,
	kCondGreaterEqual = 4,
	kCondLessEqual = 5,
	kCondAnd = 6,
	kCondOr = 7
};

enum StatementOp {
	kStatAssign = 0,
	kStatIncrement = 1,
	kStatDecrement = 2,
	kStatAdd = 3,
	kStatSubtract = 4,
	kStatMultiply = 5,
	kStatDivide = 6,
	kStatModulo = 7
};

/** Offset of the VCTriggerList field in each class that owns triggers (VCAssetRef: see VCAsset::triggers). */
static uint32 getTriggerOffset(uint32 classId) {
	switch (classId) {
	case kClassTitle:
		return 64;
	case kClassNode:
		return 36;
	case kClassLocation:
	case kClassViewPoint:
		return 40;
	case kClassView:
	case kClassActionIcon:
	case kClassEmotionIcon:
	case kClassEvidenceIcon:
	case kClassIdeaIcon:
	case kClassInventory:
		return 26;
	case kClassNav:
		return 14;
	case kClassCharView:
		return 34;
	case kClassConversation:
	case kClassExplorable:
		return 18;
	case kClassInterfaceItem:
		return 22;
	default:
		return 0;
	}
}

Script::Script(const VCData &data) : _data(data), _hooks(nullptr), _phone(*this, data), _computer(*this), _pda(*this, data),
	_prefs(*this), _texts(nullptr), _timerSerial(0), _random(1), _fixedSeeds(false), _seedBase(0), _restoreMode(-1),
	_disc(1), _photosOnCamera(0), _evidenceRowShown(false), _tint(0), _restored(false), _restorePending(false),
	_focus(0), _held(0), _currNodeVariable(0), _viewSpecialVariable(0), _inEvent(false),
	_fireDepth(0), _nextId(0), _baseNextId(0), _traceHook(false), _traceAssetsLogged(0), _traceFlushing(false), _endGamePending(false), _endGameVar(0), _endGameValue(0), _prefArtificialIntuition(0),
	_cookEmailCount(0), _cookEmailFlag(0), _uberParanoia(0), _journalLeft(0), _bibleLeft(0) {
	memset(_prefVariables, 0, sizeof(_prefVariables));
	_once = &_ownOnce;
	memset(_flashlight, 0, sizeof(_flashlight));
	memset(_tintColor, 0, sizeof(_tintColor));
	addHooks();
	// The next free object ID: a save has the game state's six objects in its header count, a new game takes them
	// at its start (5323-5328; phone.md "Original behaviour")
	Common::Array<NeoEntry> states;
	data.getGam().getObjects(kClassGameState, states);
	_nextId = data.getGam()._nextId + (states.empty() ? 6 : 0);
	_baseNextId = _nextId;
	Common::Array<NeoEntry> entries;
	data.getGam().getObjects(kClassVariable, entries);
	for (uint i = 0; i < entries.size(); i++) {
		VCVariable v;
		if (data.getVariable(entries[i].key, v))
			_variables[v.id] = (int32)v.value;
	}
	entries.clear();
	data.getGam().getObjects(kClassEnabled, entries);
	for (uint i = 0; i < entries.size(); i++) {
		uint32 target;
		bool enabled;
		if (data.getEnabled(entries[i].key, target, enabled))
			_enabled[target] = enabled;
	}
}

bool Script::isLogging() const {
	return debugChannelSet(1, kDebugScript);
}

void Script::log(const Common::String &line) {
	// A hook's writes and text reads are logged before the next line, as the exe logs a write when it is made
	if (_traceHook && !_traceFlushing)
		flushHookEffects();
	writeLog(line);
}

void Script::writeLog(const Common::String &line) {
	debugC(1, kDebugScript, "%s", line.c_str());
}

void Script::playPhoneTone(uint32 id) {
	if (id)
		log(Common::String::format("      phone: tone #%u", id));
	if (_hooks)
		_hooks->playPhoneTone(id);
}

void Script::gunClick() {
	// 0x4cb520: the location picks a remark (docs/exe/tool-objects.md "The gun's own click"); the warehouse ones
	// need iCurrNode 12, or 11 with cViewState 'd'
	uint32 remark = 0;
	switch (_pos.location) {
	case 303:
	case 4535:
	case 6523:
	case 10611:
	case 10785:
	case 23807:
		remark = 19654;
		break;
	case 3825:
		remark = 19656;
		break;
	case 1713:
	case 2572:
	case 2735:
	case 3059: {
		int32 node = getCurrentNode();
		if (node == 12 || (node == 11 && _pos.stateVariable && getVariable(_pos.stateVariable) == 'd'))
			remark = 43070;
		break;
	}
	default:
		break;
	}
	log(Common::String::format("      gun: miss #%u, shot #%u, remark #%u", _pos.location, kGunShot, remark));
	if (_hooks)
		_hooks->playGunShot(kGunShot, remark);
}

bool Script::isEnabled(uint32 id) const {
	return !_enabled.contains(id) || _enabled[id];
}

int32 Script::getVariable(uint32 id) const {
	return _variables.contains(id) ? _variables[id] : 0;
}

Common::String Script::getString(uint32 variableId) const {
	uint32 stringId = getVariable(variableId);
	Common::String text;
	if (_strings.contains(stringId))
		return _strings[stringId];
	_data.getString(stringId, text);
	return text;
}

void Script::setString(uint32 variableId, const Common::String &value) {
	// 0x5ce4e0: a changed text is a new VCString with the database's next free ID, which replaces the old one in the
	// variable; the same text changes nothing (the callers test it, 0x41bcb0)
	if (getString(variableId) == value)
		return;
	replaceString(variableId, value);
}

void Script::replaceString(uint32 variableId, const Common::String &value) {
	_strings.erase(getVariable(variableId));
	uint32 newId = _nextId++;
	_strings[newId] = value;
	_variables[variableId] = (int32)newId;
}

const Script::ItemText *Script::getItemText(uint32 itemId) const {
	return _itemTexts.contains(itemId) ? &_itemTexts[itemId] : nullptr;
}

void Script::keyPress(uint key) {
	// The focused item's Key Press triggers; the event's field 0 is the key
	if (!_focus)
		return;
	EventFields fields;
	fields.push_back(key);
	fire(_focus, kEventKeyPress, fields);
}

bool Script::getItemOrigin(uint32 itemId, Common::Point &origin) const {
	Common::HashMap<uint32, Common::Point>::const_iterator it = _itemOrigins.find(itemId);
	if (it == _itemOrigins.end())
		return false;
	origin = it->_value;
	return true;
}

bool Script::getItemRect(uint32 itemId, Common::Rect &rect) const {
	Common::HashMap<uint32, Common::Rect>::const_iterator it = _itemRects.find(itemId);
	if (it == _itemRects.end())
		return false;
	rect = it->_value;
	return true;
}

void Script::takePressedItems(Common::Array<uint32> &items) {
	items.push_back(_pressed);
	_pressed.clear();
}

void Script::releaseItem(uint32 itemId) {
	// The Enable action PhoneButton queues (0x4c8870, 0x4083d0)
	log(Common::String::format("  (button #%u up)", itemId));
	_enabled[itemId] = false;
	updateLayoutItem(itemId, false);
}

// -- Triggers and actions -----------------------------------------------------

uint32 Script::getTriggers(uint32 id) const {
	uint32 classId, mark;
	if (!_data.lookup(id, classId, mark))
		return 0;
	if (classId == kClassAssetRef) {
		VCAsset asset;
		return _data.getAsset(id, asset) ? asset.triggers : 0;
	}
	uint32 offset = getTriggerOffset(classId);
	return offset ? _data.getHdb().readUint32(mark + offset) & 0xffffff : 0;
}

bool Script::firesOnRestore(uint32 id) const {
	// Obj_OnActivate while a restore runs (docs/formats/saves.md): mode 1
	// fires none, mode 2 only objects of kind 3 (viewpoint), 4 (view), 5 (nav),
	// 6 (character view) and 20 (explorable), other modes all
	if (_restoreMode == 1)
		return false;
	if (_restoreMode != 2)
		return true;
	uint32 classId = _data.getClassOf(id);
	return classId == kClassViewPoint || classId == kClassView || classId == kClassNav || classId == kClassCharView ||
		classId == kClassExplorable;
}

void Script::fire(uint32 id, int event, const EventFields &fields) {
	if (_restoreMode >= 0 && event == kEventObjectActivation && !firesOnRestore(id))
		return;
	if (event == kEventObjectActivation)
		cover('O', id);
	beginEvent();
	if (fields.empty() && (event == kEventObjectActivation || event == kEventObjectDeactivation)) {
		// An object event's fields are the object's class and ID (Event::ObjClass, Event::ObjID, 0x5d0a90)
		EventFields objectFields;
		objectFields.push_back((int32)_data.getClassOf(id));
		objectFields.push_back((int32)id);
		fireTriggers(id, event, objectFields);
	} else {
		fireTriggers(id, event, fields);
	}
	endEvent();
}

void Script::beginEvent() {
	_fireDepth++;
}

void Script::endEvent() {
	_fireDepth--;
	settleEvent();
}

void Script::settleEvent() {
	// XFiles.exe carries out a pending travel (0x493090) once the event queue
	// is empty: after the action list and the triggers it set off
	// The Object Deactivation of a sound, clip or video a Stop action stopped comes on a later pass (0x4336e0,
	// asset-play.md "A stop")
	// Not between a click's playlist and its triggers (one event, see _inEvent): ask() flushes after them
	while (_fireDepth == 0 && (_travel.pending || (!_inEvent && !_media.pendingStops.empty()))) {
		if (_travel.pending)
			travel();
		else
			flushStops();
	}
}

void Script::flushStops() {
	Common::Array<uint32> ids;
	ids.swap(_media.pendingStops);
	for (uint i = 0; i < ids.size(); i++) {
		endSound(ids[i], "stopped");
		endClip(ids[i], "stopped");
		if (!_media.videoQueue.empty() && _media.videoQueue[0] == ids[i]) {
			// One event: the held view, the Deactivation and the next video run before a travel they set
			EventScope scope(*this);
			endVideo("stopped");
		}
	}
}

void Script::fireTriggers(uint32 id, int event, const EventFields &fields) {
	Common::Array<uint32> triggers;
	_data.getMembers(getTriggers(id), triggers);
	for (uint i = 0; i < triggers.size(); i++) {
		VCTrigger t;
		if (_data.getTrigger(triggers[i], t) && t.event == event) {
			cover('T', t.id);
			debugC(2, kDebugScript, "trigger T:%u", t.id);
			runActions(t.actions, event, fields);
		}
	}
}

bool Script::isTestedOnClick(uint32 id, uint32 variable, int event) const {
	// 0x4d2ee0 looks at the conditional actions of each Mouse Click action
	// list for one with the variable as an operand
	Common::Array<uint32> triggers;
	_data.getMembers(getTriggers(id), triggers);
	for (uint i = 0; i < triggers.size(); i++) {
		VCTrigger t;
		if (!_data.getTrigger(triggers[i], t) || t.event != event)
			continue;
		for (uint j = 0; j < t.actions.size(); j++) {
			VCAction a;
			if (!_data.getAction(t.actions[j], a) || !a.conditional)
				continue;
			const VCExpression &c = a.condition;
			bool tested = (c.lhs.kind == kOperandVariable && c.lhs.value == variable) ||
				(c.rhs.kind == kOperandVariable && c.rhs.value == variable);
			if (!tested)
				continue;
			// 0x4d2ee0 compares the operands for equality whatever the condition's operator: "held != X" takes only X
			// (docs/subsystems/cursors.md, "Takes the held item")
			VCExpression equal = c;
			equal.op = kCondEqual;
			if (test(equal, EventFields(), LocalVariables()))
				return true;
		}
	}
	return false;
}

void Script::runActions(const Common::Array<uint32> &actions, int event, const EventFields &fields) {
	LocalVariables locals; // Local variables live for one action list
	_actionFrames.push_back(ActionFrame(&actions, 0));
	uint frame = _actionFrames.size() - 1;
	for (uint i = 0; i < actions.size(); i++) {
		_actionFrames[frame].next = i + 1;
		VCAction a;
		if (!_data.getAction(actions[i], a)) {
			warning("Script: bad action #%u", actions[i]);
			continue;
		}
		if (a.conditional && !test(a.condition, fields, locals)) {
			cover('F', a.id);
			continue;
		}
		cover('A', a.id);
		execute(a, event, fields, locals);
	}
	_actionFrames.pop_back();
}

bool Script::isViewChangeQueued() const {
	// 0x46f210: the exe's event queue holds a Set View action (condition not evaluated) or a nav's view change.
	// A trigger queues its whole action list at once, so the later actions of every running list count
	if (_travel.navViewQueued)
		return true;
	for (uint f = 0; f < _actionFrames.size(); f++) {
		const Common::Array<uint32> &list = *_actionFrames[f].actions;
		for (uint i = _actionFrames[f].next; i < list.size(); i++) {
			VCAction a;
			if (_data.getAction(list[i], a) && a.type == kActionSetView)
				return true;
		}
	}
	return false;
}

bool Script::isHintVisible(const VCAction &a, const LocalVariables &locals, int depth) const {
	if (a.type == kActionStatement)
		return a.statement.lhs.kind != kOperandLocal;
	if (a.type != kActionFunction || (a.function != "DoActionList" && a.function != "DoActionListID") || a.args.size() < 2)
		return true;
	// The list runs with local variables of its own (runActions)
	Common::Array<uint32> members;
	if (depth > 8 || !_data.getMembers(getValue(a.args[1], EventFields(), locals), members))
		return true;
	LocalVariables own;
	for (uint i = 0; i < members.size(); i++) {
		VCAction member;
		if (!_data.getAction(members[i], member) || (member.conditional && !test(member.condition, EventFields(), own)))
			continue;
		if (isHintVisible(member, own, depth + 1))
			return true;
		if (member.type == kActionStatement) {
			if (member.statement.op != kStatAssign)
				return true;
			own[member.statement.lhs.value] = getValue(member.statement.rhs, EventFields(), own);
		}
	}
	return false;
}

bool Script::findVisibleHint(uint &cursor, LocalVariables &locals) const {
	// Not in the original, on purpose: the exe lights the AI icon whenever a condition of the hint list holds
	// (0x508c40), also when a click on it then does nothing
	Common::Array<uint32> members;
	if (!_ai.list || !_data.getMembers(_ai.list, members) || members.empty())
		return false;
	uint n = members.size();
	Common::Array<VCAction> actions(n);
	Common::Array<bool> known(n, false);
	for (uint i = 0; i < n; i++)
		known[i] = _data.getAction(members[i], actions[i]);

	uint pos = cursor < n ? cursor : 0;
	LocalVariables vars = locals;
	for (uint walk = 0; walk < 2 * n + 2; walk++) {
		uint i = pos;
		Common::Array<uint> queued;
		do {
			const VCAction &a = actions[i];
			bool run = known[i] && (!a.conditional || test(a.condition, EventFields(), vars));
			uint member = i;
			i = (i + 1) % n;
			if (run) {
				queued.push_back(member);
				if (a.type != kActionStatement)
					break;
			}
		} while (i != pos);

		LocalVariables next = vars;
		bool changed = false;
		for (uint j = 0; j < queued.size(); j++) {
			const VCAction &a = actions[queued[j]];
			if (a.conditional && !test(a.condition, EventFields(), next))
				continue;
			// Only an assignment to a local is followed (the data has no other operator there)
			if (isHintVisible(a, next) || (a.type == kActionStatement && a.statement.op != kStatAssign)) {
				cursor = pos;
				locals = vars;
				return true;
			}
			if (a.type == kActionStatement) {
				uint32 local = a.statement.lhs.value;
				int32 value = getValue(a.statement.rhs, EventFields(), next);
				changed = changed || !next.contains(local) || next[local] != value;
				next[local] = value;
			}
		}
		if (!changed && i == pos)
			break;
		pos = i;
		vars = next;
	}
	return false;
}

void Script::updateHintSilent() {
	if (isBusy())
		return;
	uint cursor = _ai.cursor;
	LocalVariables locals = _ai.locals;
	_ai.silent = !_ai.glowOn && _ai.list && isHintAvailable() && !findVisibleHint(cursor, locals);
}

int32 Script::getValue(const VCOperand &operand, const EventFields &fields, const LocalVariables &locals) const {
	switch (operand.kind) {
	case kOperandVariable:
		return getVariable(operand.value);
	case kOperandLocal:
		return locals.contains(operand.value) ? locals[operand.value] : 0;
	case kOperandEvent:
		return operand.value < fields.size() ? fields[operand.value] : 0;
	default:
		return (int32)operand.value;
	}
}

bool Script::test(const VCExpression &c, const EventFields &fields, const LocalVariables &locals) const {
	int32 a = getValue(c.lhs, fields, locals);
	int32 b = getValue(c.rhs, fields, locals);
	switch (c.op) {
	case kCondEqual:
		return testEqual(c, a, b);
	case kCondNotEqual:
		return !testEqual(c, a, b);
	case kCondGreater:
		return a > b;
	case kCondLess:
		return a < b;
	case kCondGreaterEqual:
		return a >= b;
	case kCondLessEqual:
		return a <= b;
	case kCondAnd:
		return a && b;
	case kCondOr:
		return a || b;
	default:
		warning("Script: unknown condition operator %u", c.op);
		return false;
	}
}

bool Script::getStringOperand(const VCOperand &operand, Common::String &text) const {
	VCVariable variable;
	if (operand.kind != kOperandVariable || !_data.getVariable(operand.value, variable) || (variable.flags & 0x7f) != 3)
		return false;
	text = getString(operand.value);
	return true;
}

bool Script::testEqual(const VCExpression &c, int32 a, int32 b) const {
	// A string variable's number is its first character; it equals a number only while it is one
	// character long (0x5cf870, 0x5cfc20). Locals and event fields against a string are not checked.
	Common::String lhs, rhs;
	bool lhsString = getStringOperand(c.lhs, lhs);
	bool rhsString = getStringOperand(c.rhs, rhs);
	if (lhsString && rhsString)
		return lhs == rhs;
	if (lhsString)
		return lhs.size() == 1 && (int32)(int8)lhs[0] == b;
	if (rhsString && c.lhs.kind == kOperandVariable)
		return rhs.size() == 1 && (int32)(int8)rhs[0] == a;
	if (rhsString && (c.lhs.kind == kOperandInt || c.lhs.kind == kOperandChar))
		return rhs.size() < 2 && (int32)(int8)(rhs.empty() ? 0 : rhs[0]) == a;
	return a == b;
}

void Script::execute(const VCAction &a, int event, const EventFields &fields, LocalVariables &locals) {
	switch (a.type) {
	case kActionStatement: {
		const VCExpression &s = a.statement;
		int32 rhs = getValue(s.rhs, fields, locals);
		bool local = s.lhs.kind == kOperandLocal;
		VCVariable lhsVar;
		if (!local && s.op == kStatAssign && _data.getVariable(s.lhs.value, lhsVar) && (lhsVar.flags & 0x7f) == 3) {
			// 0x5ce8cf: always a new VCString with the right side's text (docs/formats/vc-actions.md)
			Common::String text;
			if (!getStringOperand(s.rhs, text)) {
				int8 c = (int8)rhs;
				if (c >= 0x21 && c <= 0x7e)
					text = Common::String((char)c);
			}
			replaceString(s.lhs.value, text);
			if (_traceHook)
				_traceScript.push_back(s.lhs.value);
			break;
		}
		int32 old = local ? (locals.contains(s.lhs.value) ? locals[s.lhs.value] : 0) : getVariable(s.lhs.value);
		int32 value;
		switch (s.op) {
		case kStatAssign:
			value = rhs;
			break;
		case kStatIncrement:
			value = old + 1;
			break;
		case kStatDecrement:
			value = old - 1;
			break;
		case kStatAdd:
			value = old + rhs;
			break;
		case kStatSubtract:
			value = old - rhs;
			break;
		case kStatMultiply:
			value = old * rhs;
			break;
		case kStatDivide:
			value = rhs ? old / rhs : old;
			break;
		case kStatModulo:
			value = rhs ? old % rhs : old;
			break;
		default:
			warning("Script: unknown statement operator %u", s.op);
			return;
		}
		if (local)
			locals[s.lhs.value] = value;
		else {
			_variables[s.lhs.value] = value;
			if (_traceHook)
				_traceScript.push_back(s.lhs.value); // a nested action list's write, not the hook's
		}
		break;
	}
	case kActionEnable: {
		uint32 target;
		bool enabled;
		if (_data.getEnabled(a.target, target, enabled) && target)
			enableTarget(target, a.value != 0);
		break;
	}
	case kActionAsset:
	case kActionSound3D: {
		// XFiles.exe Action_DoAsset 0x47a4e0: play once and play loop play
		// only the list's first enabled asset (0x41fe60); a stop stops every
		// asset of the list, enabled or not
		const VCAction *sound3D = a.type == kActionSound3D ? &a : nullptr;
		if (a.mode == kModeStop) {
			Common::Array<uint32> assets;
			_data.getMembers(a.assetList, assets);
			for (uint i = 0; i < assets.size(); i++)
				playAsset(assets[i], a.mode, sound3D);
		} else if (uint32 asset = firstEnabled(a.assetList)) {
			playAsset(asset, a.mode, sound3D);
		}
		break;
	}
	case kActionTimer:
		if (a.command == 0) {
			Timer &timer = _timers[a.timer];
			timer.ms = a.ms;
			timer.serial = ++_timerSerial;
			timer.periodic = a.periodic;
			timer.started = _hooks ? _hooks->gameMillis() : 0;
			log(Common::String::format("      timer %u started (%u ms%s)", a.timer, a.ms, a.periodic ? ", periodic" : ""));
		} else {
			_timers.erase(a.timer);
		}
		break;
	case kActionSetView:
		// The exe activates and draws nothing for the view already shown
		// (newgame-to-comityinn, action 61115); a held view counts as shown
		if (_travel.viewLeaving) {
			// The Set View of the leaving view's Deactivation (0x46a950 queues it): the last one wins, and it
			// is entered once the view is gone (view 45822 sets 45857; entering at once would leave it again)
			_travel.leavePending = true;
			for (int i = 0; i < 4; i++)
				_travel.leavePath[i] = a.path[i];
		} else if (a.path[1] != _pos.node || a.path[2] != _pos.location || a.path[3] != _pos.viewPoint || a.path[0] != _pos.view)
			enter(a.path[1], a.path[2], a.path[3], a.path[0]);
		break;
	case kActionInterface:
		log(Common::String(a.mode ? "      hide" : "      show") + " interface " + getObjectLabel(_data, a.layout));
		if (a.mode)
			hideLayout(a.layout);
		else
			showLayout(a.layout);
		break;
	case kActionFunction:
		callFunction(a, event, fields, locals);
		break;
	default:
		warning("Script: unknown action type %u in #%u", a.type, a.id);
		break;
	}
}

void Script::callFunction(const VCAction &a, int event, const EventFields &fields, const LocalVariables &locals) {
	Common::Array<int32> args;
	for (uint i = 0; i < a.args.size(); i++)
		args.push_back(getValue(a.args[i], fields, locals));
	HookCall call(a, args, event, fields);
	// The values of its variable arguments follow the call, as a reference run logs them
	Common::String values;
	for (uint i = 0; i < a.args.size(); i++) {
		if (a.args[i].kind == kOperandVariable)
			values += Common::String::format("%s%d", values.empty() ? "" : ", ", args[i]);
	}
	Common::String callLine = "      call " + describeAction(_data, a.id, event, false) + (values.empty() ? "" : " [" + values + "]");

	if (a.function == "SetStartView" && args.size() >= 4) {
		// Game_BuildObjects (0x477940) makes an object for every enabled
		// VCInventory in class order; a restore uses the save's list
		if (!_restorePending) {
			Common::Array<NeoEntry> icons;
			_inventory.clear();
			_data.getHdb().getObjects(kClassInventory, icons);
			for (uint i = 0; i < icons.size(); i++) {
				if (isEnabled(icons[i].key))
					_inventory.push_back(icons[i].key);
			}
		}
		if (_restorePending)
			restoreView();
		else
			enter(args[0], args[1], args[2], args[3]);
		// The exe also builds the game objects there (0x486a10 calls
		// Game_BuildObjects 0x477940)
		if (_hooks)
			_hooks->callFunction(call);
		logHook(a.function, kHookHandled);
	} else if ((a.function == "DoActionList" || a.function == "DoActionListID") && args.size() >= 2) {
		// DoActionListID takes the two IDs from variables (0x50a200)
		if (a.function == "DoActionListID")
			log(callLine);
		runActionList(args[1], event, fields);
		logHook(a.function, kHookHandled);
	} else {
		log(callLine);
		// The Script's own hooks first (this file and the area files), then the engine's
		// The variables the call changes and the text assets it reads are logged before the next line (flushHookEffects),
		// for the run comparison (tools/ref/compare.py): variables by ID, then assets, each once
		bool trace = isLogging();
		bool outermost = trace && !_traceHook; // a hook run by another hook's action list reports its own effects
		if (outermost) {
			_traceHook = true;
			_traceBefore = _variables;
			_traceAssets.clear();
			_traceAssetsLogged = 0;
			_traceScript.clear();
		}
		HookStatus status = _hookTable.run(*this, call);
		if (_hooks && _hooks->callFunction(call))
			status = kHookHandled;
		if (trace) {
			flushHookEffects();
			if (outermost)
				_traceHook = false;
		}
		logHook(a.function, status);
	}
}

bool Script::regShanksNode(int node, uint count, const HookCall &c) {
	// 0x4c42f0, 0x4c4510, 0x48e8d0: each argument variable is kept in its own global, in argument order
	if (c.action.args.size() < count)
		return false;
	_shanksVars[node].clear();
	for (uint i = 0; i < count; i++) {
		if (!c.isVariable(i))
			return false;
		_shanksVars[node].push_back(c.action.args[i].value);
	}
	return true;
}

bool Script::regNodeVars(int slot, uint count, const HookCall &c) {
	// 0x467350, 0x432440, 0x452360, 0x4556d0, 0x467450, 0x457790, 0x47b720: each argument variable is kept in its own
	// global, in argument order, only when every argument is a variable (docs/exe/hooks/nodes.md)
	if (c.action.args.size() < count)
		return false;
	Common::Array<uint32> vars;
	for (uint i = 0; i < count; i++) {
		if (!c.isVariable(i))
			return false;
		vars.push_back(c.action.args[i].value);
	}
	_nodeVars[slot] = vars;
	return true;
}

bool Script::setNodeDone(int slot) {
	// 0x4ad400..0x4ad760 (docs/exe/hooks/nodes.md): the "complete" flag, the slot's last variable, is written on every
	// call, 1 when the rule holds, else 0; nothing is written without a registered node or slot
	const Common::Array<uint32> &v = _nodeVars[slot];
	if (!_currNodeVariable || v.empty())
		return true;
	int32 node = getCurrentNode();
	int32 value = 0;
	switch (slot) {
	case 0: // 0x4ad400: v = 4335, 1991, 2045
		value = node == 2 && getVariable(v[0]) == 1 && getVariable(v[1]) > 2;
		break;
	case 1: { // 0x4ad480: v = 2047, 2046, 1956, 2048; 5122 bN3DidFieldOfficeCookThing is found by ID
		const uint32 kDidFieldOfficeCookThing = 5122;
		if (!_variables.contains(kDidFieldOfficeCookThing))
			return true;
		int32 translated = getVariable(v[2]);
		int32 processed = getVariable(v[1]);
		value = node == 3 && getVariable(kDidFieldOfficeCookThing) == 1 && getVariable(v[0]) == 1 &&
				((translated == 1 && processed > 2) || (translated == 0 && processed > 1));
		break;
	}
	case 2: // 0x4ad5c0: v = 2049, 2051
		value = node == 4 && getVariable(v[0]) == 1;
		break;
	case 3: // 0x4ad620: v = 1992, 2050, 2052
		value = node == 5 && getVariable(v[1]) == 1 && getVariable(v[0]) == 1;
		break;
	case 4: // 0x4ad6a0: v = 1994, 2053
		value = node == 6 && getVariable(v[0]) == 1;
		break;
	case 5: // 0x4ad700: v = 2575, 2055
		value = node == 12 && getVariable(v[0]) == 1;
		break;
	case 6: // 0x4ad760: v = 2574, 2056
		value = node == 13 && getVariable(v[0]) == 1;
		break;
	}
	setVariable(v.back(), value);
	return true;
}

namespace {
// Positions in the RegShanksNode2, 3 and 6 argument lists
enum {
	kGotLapTop = 0,
	kGotPhone,
	kGotLicense,
	kBeenToWarehouse,
	kGotBlackPowder,
	kGotBlood,
	kGotBullet,
	kPowderToLab,
	kBloodToLab,
	kBulletToLab,
	kTalkedToWong,
	kDoneWithWong,
	kWongBackgroundChecked,
	kTellGoBackToComity,
	kTellGetLicense,
	kTellGoBackToWarehouse,
	kTellTalkToWong,
	kTellRunBackgroundCheck,
	kTellTakeEvidenceToCrimeLab,
	kTellLooksCompleteToMe,
	kN2Count
};
enum {
	kAllWongBoatEvidence = 0,
	kHarbormasterQuestioned,
	kAllQuestionsHarborMaster,
	kVisitedTarakan,
	kAllTarakanEvidence,
	kTalkedToCoroner,
	kGotWongBullet,
	kKnowsMSDidAutopsies,
	kKnowsBodiesAreMissing,
	kLogBookToLab,
	kLeadSphereToLab,
	kWongBulletToLab,
	kTellTakeYourEvidence,
	kTellGoBackToWong,
	kTellMissedAtTarakan,
	kTellTalkToCoroner,
	kTellTalkToCoronerAgain,
	kTellTalkToHarbormaster,
	kN3Count
};
enum { kBeenToSmolWarehouse = 0,
	   kGotSmolGun,
	   kSmolGunToLab,
	   kTellTieSmol,
	   kTellTakeEvidence6,
	   kN6Count };
// Variables the exe finds by ID
static const uint32 kCalledComputerCrimes = 5054, kTellCallComputerCrimes = 5053, kHadEncounterWithNSA = 4553,
					kArrestedSmolnikoff = 5155, kSkinnerIsInSeattle = 1990, kFoundWarehouseInING = 5051,
					kSentWarehouseEmail = 5052;
static const uint32 kWarehouseEmail = 88440;

} // namespace

bool Script::shanksTellRule2(uint32 var, int32 node, int32 &value) {
	const Common::Array<uint32> &n2 = _shanksVars[0];
	if (var == n2[kTellGoBackToComity]) {
		value = node == 2 && (!getVariable(n2[kGotPhone]) || !getVariable(n2[kGotLapTop]));
		return true;
	} else if (var == n2[kTellGetLicense]) {
		value = node == 2 && !getVariable(n2[kGotLicense]);
		return true;
	} else if (var == kTellCallComputerCrimes) {
		value = node == 2 && getVariable(n2[kGotLapTop]) == 1 && getVariable(kCalledComputerCrimes) == 0;
		return true;
	} else if (var == n2[kTellGoBackToWarehouse]) {
		value = node == 2 && getVariable(n2[kBeenToWarehouse]) == 1 && getVariable(kHadEncounterWithNSA) == 0;
		return true;
	} else if (var == n2[kTellTalkToWong]) {
		value = node == 2 && getVariable(n2[kTalkedToWong]) == 1 && !getVariable(n2[kDoneWithWong]);
		return true;
	} else if (var == n2[kTellTakeEvidenceToCrimeLab]) {
		value = node == 2 && getVariable(n2[kBeenToWarehouse]) == 1 && getVariable(n2[kGotBlackPowder]) == 1 &&
				getVariable(n2[kGotBlood]) == 1 && getVariable(n2[kGotBullet]) == 1 &&
				(!getVariable(n2[kPowderToLab]) || !getVariable(n2[kBloodToLab]) || !getVariable(n2[kBulletToLab]));
		return true;
	} else if (var == n2[kTellRunBackgroundCheck]) {
		value = node == 2 && getVariable(n2[kDoneWithWong]) == 1 && getVariable(kSkinnerIsInSeattle) == 0 &&
				!getVariable(n2[kWongBackgroundChecked]);
		return true;
	} else if (var == n2[kTellLooksCompleteToMe]) {
		value = 1;
		return true;
	}
	return false;
}

bool Script::shanksTellRule3(uint32 var, int32 node, int32 &value) {
	const Common::Array<uint32> &n3 = _shanksVars[1];
	if (var == n3[kTellGoBackToWong]) {
		value = node == 3 && !getVariable(n3[kAllWongBoatEvidence]);
		return true;
	} else if (var == n3[kTellTalkToHarbormaster]) {
		value = node == 3 && getVariable(n3[kHarbormasterQuestioned]) == 1 && !getVariable(n3[kAllQuestionsHarborMaster]);
		return true;
	} else if (var == n3[kTellMissedAtTarakan]) {
		value = node == 3 && getVariable(n3[kAllQuestionsHarborMaster]) == 1 && !getVariable(n3[kAllTarakanEvidence]);
		return true;
	} else if (var == n3[kTellTalkToCoroner]) {
		value = node == 3 && getVariable(n3[kAllTarakanEvidence]) == 1 && !getVariable(n3[kTalkedToCoroner]);
		return true;
	} else if (var == n3[kTellTalkToCoronerAgain]) {
		value = node == 3 && getVariable(n3[kTalkedToCoroner]) == 1 &&
				(!getVariable(n3[kGotWongBullet]) || !getVariable(n3[kKnowsMSDidAutopsies]) ||
				 !getVariable(n3[kKnowsBodiesAreMissing]));
		return true;
	} else if (var == n3[kTellTakeYourEvidence]) {
		value = node == 3 && getVariable(n3[kGotWongBullet]) == 1 &&
				(!getVariable(n3[kLogBookToLab]) || !getVariable(n3[kLeadSphereToLab]) || !getVariable(n3[kWongBulletToLab]));
		return true;
	}
	return false;
}

bool Script::shanksTellRule6(uint32 var, int32 node, int32 &value) {
	const Common::Array<uint32> &n6 = _shanksVars[2];
	if (var == n6[kTellTieSmol]) {
		value = node == 6 && getVariable(n6[kBeenToSmolWarehouse]) == 1 && getVariable(kArrestedSmolnikoff) == 0;
		return true;
	} else if (var == n6[kTellTakeEvidence6]) {
		value = node == 6 && getVariable(n6[kGotSmolGun]) == 1 && !getVariable(n6[kSmolGunToLab]);
		return true;
	}
	return false;
}

void Script::setShanksVar(uint32 var) {
	// SetShanksVar 0x4c4710 (docs/exe/hooks/shanks.md): the argument is a "tell will" flag; it is set to 1 when its
	// rule holds, else 0, and the call ends with the warehouse e-mail check
	const Common::Array<uint32> &n2 = _shanksVars[0], &n3 = _shanksVars[1], &n6 = _shanksVars[2];
	if (n2.size() != kN2Count || n3.size() != kN3Count || n6.size() != kN6Count)
		return;
	// The variables found by ID must exist (never missing in this data), else the call ends before the tail
	static const uint32 kFound[] = {kCalledComputerCrimes, kTellCallComputerCrimes, kHadEncounterWithNSA,
									kArrestedSmolnikoff, kSkinnerIsInSeattle, kFoundWarehouseInING, kSentWarehouseEmail};
	for (uint i = 0; i < ARRAYSIZE(kFound); i++) {
		if (!_variables.contains(kFound[i]))
			return;
	}

	int32 node = getCurrentNode();
	int32 value = 0;
	if ((shanksTellRule2(var, node, value) || shanksTellRule3(var, node, value) || shanksTellRule6(var, node, value)) && var)
		_variables[var] = value;

	// The tail, after every call: the first review after the laptop and phone are found sends the warehouse e-mail
	if (node == 2 && !getVariable(n2[kTellGoBackToComity]) && !getVariable(kFoundWarehouseInING) &&
		!getVariable(kSentWarehouseEmail)) {
		_pda.addEmail(kWarehouseEmail);
		_variables[kSentWarehouseEmail] = 1;
	}
}

void Script::click(uint32 id, const Common::Point *at) {
	// A click on an inventory item or the evidence kit closes the box before the item's triggers (dbox.close, dbox.show on=0
	// in box-click-kinds and newgame-to-comityinn); any other click leaves it open (the next topic click is still a box
	// click, the box's topics are not activated again): a view object's click does not close it, the character view's
	// deactivation does (conversation.md "Closing the box", B-378)
	uint32 clickClass = _data.getClassOf(id);
	_dlg.clickOpensBox = !isHolding();
	if (clickClass == kClassInventory || clickClass == kClassEvidenceIcon) {
		_dlg.box = 0;
		_dlg.boxShown = false;
	}
	if (!isEnabled(id) && !isViewObjectActive(id)) {
		log("  " + getObjectLabel(_data, id) + " is disabled");
		return;
	}
	VCCharView clicked;
	if (clickClass == kClassCharView && _data.getCharView(id, clicked))
		_travel.clickPoint = at ? *at : Common::Point((clicked.rect.left + clicked.rect.right) / 2,
			(clicked.rect.top + clicked.rect.bottom) / 2);
	fire(id, kEventMouseClick);
	// A character view with an item in hand that no trigger took (0x436080): the slot's clip plays as a sound, with
	// no trigger; none (slot 10 or empty) opens the box as with nothing in hand. With the gun the shot plays to
	// its end first (0x4cb440(held, 0)): the clip follows it. Where nothing plays the shot, the clip starts at once
	_dlg.clickOpensBox = !isHolding();
	if (clickClass == kClassCharView && isHolding() && !isTestedOnClick(id, _tool.variable)) {
		if (uint32 asset = getHeldReaction(id)) {
			if (!isGunHeld() || !_hooks || !_hooks->playGunShot(kGunShot, isEnabled(asset) ? asset : 0))
				playStock(asset);
		} else {
			_dlg.clickOpensBox = true;
		}
	}
	// A click on an emotion or action icon removes all of them (0x49bfe0, 0x4c0660); each one's deactivation
	// (0x485020, 0x4c0610) also clears its enable flag (0x40f050)
	uint32 classId = _data.getClassOf(id);
	if (classId == kClassEmotionIcon || classId == kClassActionIcon)
		spendIcons(classId);
}

void Script::press(uint32 id) {
	// A mouse-down on an interface item captures it until the button goes up (0x441480 clears it)
	_held = _data.getClassOf(id) == kClassInterfaceItem ? id : 0;
	click(id);
}

void Script::release() {
	_held = 0;
}

void Script::spendIcons(uint32 classId) {
	// Removing an icon deactivates it, and the deactivation of an emotion or action icon sets its enable
	// flag to 0 (0x485020, 0x4c0610 -> 0x40f050); the saves of save-comityinn have them at 0
	Common::Array<NeoEntry> entries;
	_data.getHdb().getObjects(classId, entries);
	for (uint i = 0; i < entries.size(); i++) {
		if (isEnabled(entries[i].key)) {
			// The flag is already 0 when the Deactivation trigger's actions run (0x4c0610); only icon 66362 has one
			_enabled[entries[i].key] = false;
			if (hasTriggerFor(entries[i].key, kEventObjectDeactivation))
				fire(entries[i].key, kEventObjectDeactivation);
		}
	}
}

bool Script::hasTriggerFor(uint32 id, int event) {
	Common::Array<uint32> triggers;
	if (!_data.getMembers(getTriggers(id), triggers))
		return false;
	for (uint i = 0; i < triggers.size(); i++) {
		VCTrigger t;
		if (_data.getTrigger(triggers[i], t) && t.event == event)
			return true;
	}
	return false;
}

void Script::doubleClick(uint32 id) {
	// Only InvIcon_OnDoubleClick (0x4a7ce0) closes the box; other classes only fire their triggers
	if (_data.getClassOf(id) == kClassInventory) {
		_dlg.box = 0;
		_dlg.boxShown = false;
	}
	if (!isEnabled(id) && !isViewObjectActive(id))
		log("  " + getObjectLabel(_data, id) + " is disabled");
	else
		fire(id, kEventMouseDoubleClick);
}

void Script::roll(uint32 id, bool into) {
	if (!isEnabled(id) && !isViewObjectActive(id))
		return;
	fire(id, into ? kEventRollInto : kEventRollOutOf);
	// CharView_OnRoll 0x443010: rolling into a character with an Atoms topic with the gun, handcuffs or stiletto in
	// hand that its triggers do not take: S5 "Don't do that"
	if (into && isHolding() && _data.getClassOf(id) == kClassCharView && !isTestedOnClick(id, _tool.variable, kEventRollInto)) {
		int32 item = getVariable(_tool.variable);
		uint32 slots[kReactionSlots];
		if ((item == 9 || item == 10 || item == 23) && getReactionSlots(id, slots))
			playStock(slots[5]);
	}
}

bool Script::holdsTimer(uint32 id, uint n) const {
	// 0x416620, 0x480e70: an object holds the timer IDs that the conditions
	// of its Timer Expiration actions compare an event field with
	Common::Array<uint32> triggers;
	_data.getMembers(getTriggers(id), triggers);
	for (uint i = 0; i < triggers.size(); i++) {
		VCTrigger t;
		if (!_data.getTrigger(triggers[i], t) || t.event != kEventTimerExpiration)
			continue;
		for (uint j = 0; j < t.actions.size(); j++) {
			VCAction a;
			if (!_data.getAction(t.actions[j], a) || !a.conditional)
				continue;
			const VCOperand &lhs = a.condition.lhs, &rhs = a.condition.rhs;
			const VCOperand *other = lhs.kind == kOperandEvent ? &rhs : rhs.kind == kOperandEvent ? &lhs : nullptr;
			if (other && (other->kind == kOperandInt || other->kind == kOperandChar) && other->value == n)
				return true;
		}
	}
	return false;
}

void Script::expireTimer(uint n, bool stale) {
	// 0x42fa20: a periodic timer keeps running, a one-shot timer goes away.
	// The event reaches every active object in the order of their kinds
	// (0x41d3b0); one fires its triggers only if it holds the timer (0x41d430).
	if (_timers.contains(n)) {
		if (!_timers[n].periodic)
			_timers.erase(n);
	} else if (!stale) {
		return;
	}
	VCTitle title;
	_data.getTitle(title);
	// A view held behind a video or already left has no object that takes events (its activation has not run)
	const uint32 path[5] = { title.id, _pos.node, _pos.location, _pos.viewPoint, _pos.active ? _pos.view : 0 };
	Common::Array<uint32> ids(path, 5);
	const uint32 kinds[3] = { kClassNav, kClassCharView, kClassExplorable };
	for (int i = 0; i < 3; i++) {
		for (uint j = 0; j < _pos.objects.size(); j++) {
			if (_data.getClassOf(_pos.objects[j]) == kinds[i])
				ids.push_back(_pos.objects[j]);
		}
		if (kinds[i] == kClassCharView) {
			// Then the icons on screen: action icons (kind 14), emotion icons (15)
			const uint32 icons[2] = { kClassActionIcon, kClassEmotionIcon };
			for (int j = 0; j < 2; j++) {
				Common::Array<NeoEntry> entries;
				_data.getHdb().getObjects(icons[j], entries);
				for (uint k = 0; k < entries.size(); k++) {
					if (isEnabled(entries[k].key))
						ids.push_back(entries[k].key);
				}
			}
		}
	}
	for (uint i = 0; i < _layouts.size(); i++)
		ids.push_back(_layouts[i].items);
	for (uint i = 0; i < _pos.objects.size(); i++) {
		if (_data.getClassOf(_pos.objects[i]) == kClassAssetRef)
			ids.push_back(_pos.objects[i]);
	}
	if (!_media.videoQueue.empty())
		ids.push_back(_media.videoQueue[0]);

	EventFields fields;
	fields.push_back(n);
	// The holders run as one event: a travel one of them set waits for the rest (S2#3)
	EventScope scope(*this);
	for (uint i = 0; i < ids.size(); i++) {
		if (ids[i] && holdsTimer(ids[i], n))
			fire(ids[i], kEventTimerExpiration, fields);
	}
}

} // End of namespace XFiles
