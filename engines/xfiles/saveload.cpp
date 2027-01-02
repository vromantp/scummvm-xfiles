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
#include "common/language.h"
#include "common/serializer.h"
#include "common/stream.h"
#include "common/textconsole.h"
#include "common/translation.h"

#include "xfiles/xfiles.h"
#include "xfiles/media/movie.h"
#include "xfiles/script/vcdata.h"

namespace XFiles {

/**
 * The stream of a save: what the original's save holds (docs/subsystems/save-load.md,
 * docs/formats/saves.md), in ScummVM's stream. Little-endian; ScummVM appends its own trailer.
 * Add fields only with a version bump and syncAs...(x, firstVersion).
 */
enum {
	kSaveVersion = 4,
	kMaxListCount = 65536 ///< Most records of any list a real save holds; the gzip stream's size() is the footer's, so it bounds nothing
};

/** A list of records of per values each: the number of records, then the values. */
static bool syncValues(Common::Serializer &s, Common::Array<uint32> &list, uint per, uint32 limit) {
	uint32 count = list.size() / per;
	s.syncAsUint32LE(count);
	if (s.isLoading()) {
		// Every value takes four bytes of the stream
		if (count > MIN<uint32>(limit / 4 / per, kMaxListCount))
			return false;
		list.resize(count * per);
	}
	for (uint i = 0; i < list.size(); i++)
		s.syncAsUint32LE(list[i]);
	return true;
}

static bool syncStrings(Common::Serializer &s, Script::SavedValues &values, uint32 limit) {
	uint32 count = values.stringIds.size();
	s.syncAsUint32LE(count);
	if (s.isLoading()) {
		// An entry takes an id (four bytes) and a string (at least one)
		if (count > MIN<uint32>(limit / 5, kMaxListCount))
			return false;
		values.stringIds.resize(count);
		values.strings.resize(count);
	}
	for (uint i = 0; i < count; i++) {
		s.syncAsUint32LE(values.stringIds[i]);
		s.syncString(values.strings[i]);
	}
	return true;
}

/** What a save says about the game it was made in (version 4; empty and 0 for an older save). */
struct SaveOrigin {
	Common::String language; ///< Common::getLanguageCode
	int32 build = 0;         ///< VCTitle's database build
};

/** Save or load according to s; limit: the stream's size, which bounds every count. false if the data is not a save. */
static bool syncSave(Common::Serializer &s, Script::SavedValues &values, VCSave &save, SaveOrigin &origin, uint32 limit) {
	if (!s.matchBytes("XFSV", 4))
		return false;
	if (!s.syncVersion(kSaveVersion))
		return false;

	bool ok = syncValues(s, values.variables, 2, limit) && syncValues(s, values.enabled, 2, limit) && syncStrings(s, values, limit);
	if (!ok)
		return false;

	// The VCGameState in the order of docs/formats/saves.md (+6 to +130)
	for (int i = 0; i < 4; i++)
		s.syncAsUint32LE(save.position[i]);
	ok = syncValues(s, save.history, 1, limit) && syncValues(s, save.notes, 1, limit) && syncValues(s, save.emails, 1, limit) &&
		syncValues(s, save.emailsRead, 1, limit) && syncValues(s, save.emailsPending, 1, limit);
	if (!ok)
		return false;
	s.syncAsSint32LE(save.disc);
	s.syncAsSint32LE(save.photos);
	s.syncAsUint32LE(save.hintList);
	s.syncAsUint32LE(save.hintTrigger);
	s.syncAsSint32LE(save.hintGlow);
	s.syncAsSint32LE(save.credits);
	ok = syncValues(s, save.sounds, 3, limit) && syncValues(s, save.inventory, 1, limit) && syncValues(s, save.evidence, 2, limit) &&
		syncValues(s, save.kit, 1, limit) && syncValues(s, save.timers, 3, limit);
	if (!ok)
		return false;
	s.syncBytes(save.flashlight, sizeof(save.flashlight));
	s.syncAsByte(save.tint);
	s.syncBytes(save.tintColor, sizeof(save.tintColor));
	s.syncAsUint32LE(save.clip);
	s.syncAsByte(save.clipFlag);
	s.syncAsSint32LE(save.clipTime);
	s.syncAsUint32LE(save.dialogBox);
	s.syncAsUint32LE(save.layout);
	s.syncAsSint16LE(save.positionMode);

	// Version 2: the photos, after the state
	uint32 count = save.photoList.size();
	s.syncAsUint32LE(count, 2);
	if (s.getVersion() >= 2) {
		if (s.isLoading()) {
			// A photo takes 18 bytes of the stream
			if (count > MIN<uint32>(limit / 18, kMaxListCount))
				return false;
			save.photoList.resize(count);
		}
		for (uint i = 0; i < count; i++) {
			VCPhoto &photo = save.photoList[i];
			s.syncAsUint32LE(photo.asset);
			s.syncAsUint32LE(photo.clipTime);
			for (int j = 0; j < 4; j++)
				s.syncAsSint16LE(photo.crop[j]);
			s.syncAsByte(photo.disc);
			byte downloaded = photo.downloaded;
			s.syncAsByte(downloaded);
			photo.downloaded = downloaded != 0;
			if (s.isLoading())
				photo.normaliseCrop();
		}
	}
	// Version 3: the next free object ID
	s.syncAsUint32LE(values.nextId, 3);
	// Version 4: the language and the database build of the game that made the save
	s.syncString(origin.language, 4);
	s.syncAsSint32LE(origin.build, 4);
	return true;
}

Common::Error XFilesEngine::saveGameStream(Common::WriteStream *stream, bool isAutosave) {
	if (!_script)
		return Common::kWritingFailed;
	PendingLoad snapshot;
	buildSave(snapshot);

	SaveOrigin origin;
	origin.language = Common::getLanguageCode(getLanguage());
	VCTitle title;
	origin.build = _data && _data->getTitle(title) ? title.build : 0;
	Common::Serializer s(nullptr, stream);
	syncSave(s, snapshot.values, snapshot.save, origin, 0);
	debugC(1, kDebugScript, "-- game saved (%u bytes)", s.bytesSynced());
	return stream->err() ? Common::kWritingFailed : Common::kNoError;
}

Common::Error XFilesEngine::loadGameStream(Common::SeekableReadStream *stream) {
	// Only parse here: this runs from inside the event polling (the global
	// main menu), where the game cannot be torn down. The next frame loads.
	PendingLoad load;
	Common::Serializer s(stream, nullptr);
	SaveOrigin origin;
	if (!syncSave(s, load.values, load.save, origin, stream->size()) || stream->err() || stream->eos()) {
		warning("The save is not valid");
		return Common::kReadingFailed;
	}
	// A save of another language or database build names variables, flags and objects this game does not have; a
	// version 3 save does not say and is taken (the language's own saves folder normally keeps them apart)
	VCTitle title;
	if (_data && _data->getTitle(title) && origin.build && origin.build != title.build) {
		warning("The save is of database build %d, this game is build %d", origin.build, title.build);
		return Common::Error(Common::kReadingFailed, _s("this save is of another database build"));
	}
	if (!origin.language.empty() && origin.language != Common::getLanguageCode(getLanguage())) {
		warning("The save is of language %s, this game is %s", origin.language.c_str(), Common::getLanguageCode(getLanguage()));
		return Common::Error(Common::kReadingFailed, _s("this save is of another language"));
	}
	VCView view;
	if (!_data || !_data->getView(load.save.position[3], view)) {
		warning("The save names a view the game does not have");
		return Common::kReadingFailed;
	}
	load.valid = true;
	_pendingLoad = load;
	debugC(1, kDebugScript, "-- game load pending");
	return Common::kNoError;
}

bool XFilesEngine::canSaveGameStateCurrently(Common::U32String *msg) {
	// The moment of the original's save: the view is active (no travel, no
	// held view), no video plays or waits, no phone button is down. The
	// menu being open does not matter, it is where the original saves, after
	// its put back: nothing is in hand (the ScummVM menu opens without it).
	if (_script && _script->isHolding()) {
		if (msg)
			*msg = _("Put the item back first");
		return false;
	}
	// Moments the save would not hold: the Try again question (the autosave runs from its dialog), the white fade
	// of AlienBlast, a clip PlayAssetAt placed, a tool's reaction due in 2 s and what follows a gun shot
	if (_script && (_script->isEndGamePending() || _whiteHold || _sound.hasClips() || _sound.hasFollowUp() ||
					!_delayedPlays.empty()))
		return false;
	return _script && !_pendingLoad.valid && _script->isViewActive() && !_script->isBusy() && _script->getVideoQueue().empty()
		&& !_video->isOpen() &&
		_pressedItems.empty();
}

bool XFilesEngine::canLoadGameStateCurrently(Common::U32String *msg) {
	return _data != nullptr;
}

static const uint32 kVarReplayPadTimers = 5059;

void XFilesEngine::fillSnapshot(VCSave &save) {
	// GameState_Save (0x4d9450); Script knows its part
	_script->snapshot(save);
	if (_dialogBox.isOpen())
		save.dialogBox = _dialogBox.getCharView();

	// Timers in the order they were started: a one-shot one keeps its
	// remaining time (padded), a periodic one its period
	uint32 now = gameMillis();
	const Common::HashMap<uint, Script::Timer> &timers = _script->getTimers();
	Common::Array<uint> numbers;
	for (Common::HashMap<uint, Script::Timer>::const_iterator it = timers.begin(); it != timers.end(); ++it)
		numbers.push_back(it->_key);
	for (uint i = 1; i < numbers.size(); i++) {
		for (uint j = i; j > 0 && timers.getVal(numbers[j]).serial < timers.getVal(numbers[j - 1]).serial; j--)
			SWAP(numbers[j], numbers[j - 1]);
	}
	save.timers.clear();
	for (uint i = 0; i < numbers.size(); i++) {
		const Script::Timer &timer = timers.getVal(numbers[i]);
		uint32 time = timer.ms;
		if (!timer.periodic) {
			uint32 delay = timer.ms;
			if (_timerStates.contains(numbers[i]) && _timerStates[numbers[i]].serial == timer.serial) {
				// A timer the PDA paused keeps what it had left
				const TimerState &state = _timerStates[numbers[i]];
				uint32 elapsed = state.paused ? 0 : now - state.started;
				time = elapsed < state.ms ? state.ms - elapsed : 0;
				delay = state.ms;
			}
			// bReplay_PadTimers: at least 3/4 of the delay (0x4d9e56..0x4d9ff5)
			if (_script->getVariable(kVarReplayPadTimers) != 0) {
				uint32 pad = (uint32)(((uint64)delay * 3) / 4);
				if (pad > time)
					time = pad;
			}
			// The original's timer resolution
			if (time == 0)
				time = 100;
		}
		save.timers.push_back(numbers[i]);
		save.timers.push_back(time);
		save.timers.push_back(timer.periodic ? 1 : 0);
	}

	// Sounds, with their position in ms from the start of the file
	save.sounds.clear();
	_sound.getSaved(save.sounds);

	// The asset the view shows, with its time in the file
	save.clip = 0;
	save.clipFlag = 0;
	save.clipTime = 0;
	VCAsset pending;
	if (_pendingClip && _pendingClipTime >= 0 && _data->getAsset(_pendingClip, pending)) {
		// A save in the frame of a load: the view is not played yet, the restored clip and time are still pending
		save.clip = pending.id;
		save.clipFlag = (pending.flags & kAssetLoop) != 0;
		save.clipTime = _pendingClipTime;
	} else if (!_layers.empty() && !_viewAssets.empty()) {
		VCAsset asset;
		if (_data->getAsset(_viewAssets[0], asset)) {
			save.clip = asset.id;
			save.clipFlag = (asset.flags & kAssetLoop) != 0;
			// The layer that shows the asset: syncView skips an asset that does not open
			for (uint i = 0; i < _layers.size(); i++) {
				if (_layers[i]->getAssetId() == _viewAssets[0]) {
					save.clipTime = _layers[i]->getTime();
					break;
				}
			}
		}
	}
	save.credits = _headCredits.getLastCredit();
}

} // End of namespace XFiles
