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
#include "common/system.h"
#include "common/textconsole.h"
#include "video/qt_decoder.h"

#include "xfiles/detection.h"
#include "xfiles/media/discfiles.h"
#include "xfiles/media/movie.h"
#include "xfiles/script/vcdata.h"

namespace XFiles {

// Sound files are decoded this far ahead: a whole song at once stalls the game (the stereo, 72106-72108: over a second)
static const uint32 kSoundBufferMs = 5000;

// The Photo-JPEG movies with a luma DC quantiser of 2, which the exe shows with the luma scaled by 65/64 about mid
// grey (measured, docs/subsystems/colour-depth.md); sorted
static const uint32 kScaledLumaAssets[] = {
	19666, 27694, 29739, 49587, 61046, 64421, 64422, 64432, 64437, 64657, 64665, 64666, 67749, 67753, 73728};

Audio::Mixer::SoundType Movie::getSoundType(const Common::String &file) {
	// XFiles.exe gives each file type a sound type (table at 0x65c380) and
	// sets the volume from the matching preference (0x469fb0): .amv sound
	// effects, .mus and .mmv music, .nmv none, everything else (.dmv, the
	// videos) dialogue.
	if (file.hasSuffixIgnoreCase(".nmv"))
		return Audio::Mixer::kPlainSoundType;
	if (file.hasSuffixIgnoreCase(".amv"))
		return Audio::Mixer::kSFXSoundType;
	if (file.hasSuffixIgnoreCase(".mus") || file.hasSuffixIgnoreCase(".mmv"))
		return Audio::Mixer::kMusicSoundType;
	return Audio::Mixer::kSpeechSoundType;
}

Movie::Movie() : _decoder(nullptr), _assetId(0), _startMs(0), _endMs(0), _loop(false), _ended(false), _decoded(false), _endSet(false), _paused(false) {
	_format = g_system->getScreenFormat();
}

Movie::~Movie() {
	close();
}

bool Movie::open(const DiscFiles &files, const VCAsset &asset) {
	close();
	uint index = 0;
	Common::SeekableReadStream *stream = files.openAsset(asset, index);
	if (!stream) {
		warning("Movie: no file of asset #%u found", asset.id);
		return false;
	}
	const VCMediaFile &f = asset.files[index];
	_decoder = new Video::QuickTimeDecoder();
	_decoder->setSoundType(getSoundType(f.file));
	_decoder->setAudioOnlyBuffer(kSoundBufferMs);
	if (!_decoder->loadStream(stream)) {
		warning("Movie: cannot decode %s (asset #%u)", f.file.c_str(), asset.id);
		delete _decoder;
		_decoder = nullptr;
		return false;
	}
	_decoder->setOutputPixelFormat(_format);
	_assetId = asset.id;
	_startMs = f.start;
	_endMs = f.end;
	debugC(2, kDebugFiles, "Movie: #%u is disc %u %s, %u-%u ms", asset.id, f.disc, f.file.c_str(), f.start, f.end);
	return true;
}

void Movie::close() {
	delete _decoder;
	_decoder = nullptr;
	_frame.free();
	_assetId = 0;
	_ended = false;
	_decoded = false;
	_endSet = false;
	_paused = false;
}

void Movie::play(bool loop, int32 fromMs) {
	// fromMs >= 0: this play starts there (a restored view's clip time,
	// 0x51d200); a loop still goes back to the start time
	if (!_decoder)
		return;
	_loop = loop;
	bool wasEnded = _ended;
	_ended = false;
	// stop() leaves the pause level at 1 and the rate at 1, so start() below would do nothing: start clean
	if (wasEnded && _decoder->isPlaying())
		_decoder->stop();
	// Both times are clamped to the movie (SetSegment 0x4566d0), so a seek never
	// goes past the last sample; an out-point past the end plays to the end
	uint32 duration = _decoder->getDuration().msecs();
	uint32 start = MIN<uint32>(fromMs >= 0 ? (uint32)fromMs : _startMs, duration);
	uint32 end = MIN<uint32>(_endMs, duration);
	// A start at or past the out point (a restored clip time) would play on into the file's other segments: it
	// starts on the last millisecond of the range instead, so a clip saved at its end loads as its last frame
	bool ranged = _endMs > _startMs && end > 0;
	if (ranged && start >= end)
		start = end - 1;
	else if (fromMs >= 0 && duration && start >= duration)
		start = duration - 1;
	if (start || wasEnded)
		_decoder->seek(Audio::Timestamp(start, 1000));
	if (ranged) {
		_decoder->setEndTime(Audio::Timestamp(end, 1000));
		_endSet = true;
	} else if (_endSet) {
		// A stale end time from an earlier play: the file's own end
		_decoder->setEndTime(Audio::Timestamp(duration, 1000));
		_endSet = false;
	}
	_decoder->start();
}

bool Movie::showStill() {
	return showStillAt(_startMs);
}

bool Movie::showStillAtEnd() {
	if (!_decoder)
		return false;
	uint32 end = _endMs > _startMs ? _endMs : _decoder->getDuration().msecs();
	return showStillAt(end > _startMs ? end - 1 : _startMs);
}

bool Movie::showStillAt(uint32 ms) {
	if (!_decoder)
		return false;
	ms = MIN<uint32>(ms, _decoder->getDuration().msecs());
	// A still is silent: a playing decoder would restart its sound at the seek
	if (_decoder->isPlaying())
		_decoder->stop();
	// A movie that has decoded a frame is somewhere after its start, also when that is 0 ms
	if (ms || _decoded)
		_decoder->seek(Audio::Timestamp(ms, 1000));
	const Graphics::Surface *frame = _decoder->decodeNextFrame();
	if (!frame) {
		warning("Movie: no frame at %u ms in asset #%u", ms, _assetId);
		return false;
	}
	copyFrame(frame);
	_ended = true;
	return true;
}

void Movie::update() {
	if (!_decoder || _ended)
		return;
	if (_decoder->needsUpdate()) {
		const Graphics::Surface *frame = _decoder->decodeNextFrame();
		if (frame)
			copyFrame(frame);
	}
	if (_decoder->endOfVideo()) {
		if (_loop) {
			_decoder->seek(Audio::Timestamp(MIN<uint32>(_startMs, _decoder->getDuration().msecs()), 1000));
			if (!_decoder->isPlaying())
				_decoder->start();
		} else {
			stop();
		}
	}
}

void Movie::stop() {
	if (_decoder && _decoder->isPlaying())
		_decoder->pauseVideo(true);
	_ended = true;
}

void Movie::halt() {
	if (_decoder)
		_decoder->stop();
	_ended = true;
}

bool Movie::hasAudio() const {
	return _decoder && _decoder->getAudioTrackCount() > 0;
}

void Movie::pause(bool pause) {
	if (!_decoder || pause == _paused)
		return;
	// A stopped movie or a still is not playing
	if (pause && (_ended || !_decoder->isPlaying()))
		return;
	_paused = pause;
	_decoder->pauseVideo(pause);
}

void Movie::rewind() {
	if (!_decoder)
		return;
	pause(false);
	_decoder->seek(Audio::Timestamp(MIN<uint32>(_startMs, _decoder->getDuration().msecs()), 1000));
}

void Movie::seekTo(uint32 ms) {
	// A still or an ended movie stays as it is
	if (!_decoder || _ended || !_decoder->isPlaying())
		return;
	bool paused = _paused;
	pause(false);
	_decoder->seek(Audio::Timestamp(MIN<uint32>(ms, _decoder->getDuration().msecs()), 1000));
	pause(paused);
}

uint32 Movie::getTime() const {
	return _decoder ? _decoder->getTime() : 0;
}

bool Movie::isPlaying() const {
	return _decoder && !_ended && _decoder->isPlaying();
}

int Movie::getCurFrame() const {
	return _decoder ? _decoder->getCurFrame() : -1;
}

void Movie::setVolume(byte volume) {
	if (_decoder)
		_decoder->setVolume(volume);
}

void Movie::setBalance(int8 balance) {
	if (_decoder)
		_decoder->setBalance(balance);
}

uint16 Movie::getWidth() const {
	return _decoder ? _decoder->getWidth() : 0;
}

uint16 Movie::getHeight() const {
	return _decoder ? _decoder->getHeight() : 0;
}

Common::U32String Movie::getCaption() const {
	if (!_decoder || _ended)
		return Common::U32String();
	uint32 time = _decoder->getTime();
	for (int i = (int)_decoder->getTextTrackCount() - 1; i >= 0; i--) {
		const Common::Array<Video::QuickTimeDecoder::TextCue> &cues = _decoder->getTextCues(i);
		for (uint j = 0; j < cues.size(); j++) {
			if (time < cues[j].startTime || time >= cues[j].endTime)
				continue;
			Common::String text = cues[j].text;
			for (uint k = 0; k < text.size(); k++) {
				if (text[k] == '\r' || text[k] == '\n')
					text.setChar(' ', k);
			}
			text.trim();
			return Common::U32String(text, Common::kMacRoman);
		}
	}
	return Common::U32String();
}

void Movie::copyFrame(const Graphics::Surface *frame) {
	_decoded = true;
	_frame.free();
	if (frame->format == _format) {
		_frame.copyFrom(*frame);
	} else {
		Graphics::Surface *converted = frame->convertTo(_format, _decoder->getPalette());
		_frame.copyFrom(*converted);
		converted->free();
		delete converted;
	}
	scaleLuma();
}

void Movie::scaleLuma() {
	if (_frame.format.bytesPerPixel != 4 ||
		Common::find(kScaledLumaAssets, kScaledLumaAssets + ARRAYSIZE(kScaledLumaAssets), _assetId) ==
			kScaledLumaAssets + ARRAYSIZE(kScaledLumaAssets))
		return;
	for (int y = 0; y < _frame.h; y++) {
		uint32 *pixel = (uint32 *)_frame.getBasePtr(0, y);
		for (int x = 0; x < _frame.w; x++, pixel++) {
			byte r, g, b;
			_frame.format.colorToRGB(*pixel, r, g, b);
			// (Y - 128) / 64, rounded, on the luma; the chroma stays, so R, G and B move alike
			int delta = (((77 * r + 150 * g + 29 * b + 128) >> 8) - 96) >> 6;
			*pixel = _frame.format.RGBToColor(CLIP(r + delta, 0, 255), CLIP(g + delta, 0, 255), CLIP(b + delta, 0, 255));
		}
	}
}

} // End of namespace XFiles
