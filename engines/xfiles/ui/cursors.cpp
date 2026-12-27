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

#include "common/ptr.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "common/formats/winexe.h"
#include "graphics/cursorman.h"
#include "graphics/surface.h"
#include "graphics/wincursor.h"

#include "xfiles/ui/cursors.h"
#include "xfiles/media/discfiles.h"
#include "xfiles/media/pictures.h"
#include "xfiles/script/vcdata.h"

namespace XFiles {

// The cursor group XFiles.exe loads for the screen (0x4946b0) and shows
// when no VCCursor is shown. The screen also loads 132, shown instead
// while inventory value 9 is in hand (a tool mode, Cursors::kToolCursorId).
static const uint16 kDefaultCursorId = 129;
static const uint16 kToolCursorGroup = 132;

Cursors::Cursors(const VCData &data, const DiscFiles &files) : _data(data), _files(files), _default(nullptr), _tool(nullptr),
	_shown(0), _cursor(nullptr), _translucent(true), _frame(0), _frameStart(0) {
}

Cursors::~Cursors() {
	for (Common::HashMap<uint32, Cursor *>::iterator it = _cursors.begin(); it != _cursors.end(); ++it) {
		if (!it->_value)
			continue;
		for (uint i = 0; i < it->_value->frames.size(); i++)
			delete it->_value->frames[i];
		for (uint i = 0; i < it->_value->argb.size(); i++) {
			if (it->_value->argb[i])
				it->_value->argb[i]->free();
			delete it->_value->argb[i];
		}
		delete it->_value;
	}
	delete _default;
	delete _tool;
}

void Cursors::init(const Graphics::PixelFormat &format) {
	_format = format;
	Common::ScopedPtr<Common::SeekableReadStream> stream(_files.openFile(0, "XFiles.exe"));
	Common::WinResources *exe = stream ? Common::WinResources::createFromEXE(stream.get()) : nullptr;
	if (exe)
		_default = Graphics::WinCursorGroup::createCursorGroup(exe, Common::WinResourceID(kDefaultCursorId));
	if (exe)
		_tool = Graphics::WinCursorGroup::createCursorGroup(exe, Common::WinResourceID(kToolCursorGroup));
	delete exe;
	if (!_default || _default->cursors.empty())
		warning("Cursors: cannot load cursor %u of XFiles.exe; using the Windows arrow", kDefaultCursorId);
	showDefault();
	CursorMan.showMouse(true);
}

void Cursors::show(uint32 cursorId) {
	if (cursorId == _shown)
		return;
	_shown = cursorId;
	if (cursorId == kToolCursorId && _tool && !_tool->cursors.empty()) {
		_cursor = nullptr;
		CursorMan.replaceCursor(_tool->cursors[0].cursor);
		return;
	}
	_cursor = cursorId && cursorId != kToolCursorId ? getCursor(cursorId) : nullptr;
	if (!_cursor) {
		showDefault();
		return;
	}
	_frame = 0;
	_frameStart = g_system->getMillis();
	showFrame();
}

void Cursors::update(bool translucent) {
	if (translucent != _translucent) {
		_translucent = translucent;
		if (_cursor)
			showFrame();
	}
	if (!_cursor || _cursor->frames.size() < 2)
		return;
	uint32 now = g_system->getMillis();
	uint frame = _frame;
	// A frame without a duration stays
	while (_cursor->durations[frame] && now - _frameStart >= _cursor->durations[frame]) {
		_frameStart += _cursor->durations[frame];
		frame = (frame + 1) % _cursor->frames.size();
	}
	if (frame != _frame) {
		_frame = frame;
		showFrame();
	}
}

int Cursors::extentBelow(uint32 cursorId) {
	const Cursor *cursor = getCursor(cursorId);
	int below = 0;
	for (uint i = 0; cursor && i < cursor->frames.size(); i++)
		below = MAX<int>(below, cursor->frames[i]->getSurface().h - cursor->hotY);
	return below;
}

Cursors::Cursor *Cursors::getCursor(uint32 cursorId) {
	if (_cursors.contains(cursorId))
		return _cursors[cursorId];
	Cursor *cursor = nullptr;
	VCCursor vc;
	Common::Array<uint32> assets;
	if (_data.getCursor(cursorId, vc) && _data.getMembers(vc.assets, assets) && !assets.empty()) {
		cursor = new Cursor();
		cursor->hotX = vc.hotX;
		cursor->hotY = vc.hotY;
		cursor->blackBackground = cursorId == kXCursorId;
		if (!loadPictureFrames(_data, _files, assets[0], _format, cursor->frames, cursor->durations)) {
			delete cursor;
			cursor = nullptr;
		} else {
			cursor->argb.resize(cursor->frames.size());
		}
	}
	if (!cursor)
		warning("Cursors: VCCursor #%u has no picture", cursorId);
	_cursors[cursorId] = cursor;
	return cursor;
}

void Cursors::showDefault() {
	if (_default && !_default->cursors.empty()) {
		CursorMan.replaceCursor(_default->cursors[0].cursor);
		return;
	}
	Graphics::Cursor *cursor = Graphics::makeDefaultWinCursor();
	CursorMan.replaceCursor(cursor);
	delete cursor;
}

/**
 * Makes the black around an opaque picture transparent. The dark pixels reached from the border fade with their
 * brightness, so the picture's soft edge stays and looks the same as before over black; dark pixels inside stay opaque.
 */
static void clearBlackBackground(Graphics::Surface &argb) {
	static const int kOpaque = 64; // brightness from which a pixel belongs to the picture
	Common::Array<bool> done(argb.w * argb.h, false);
	Common::Array<Common::Point> open;
	for (int y = 0; y < argb.h; y++) {
		for (int x = 0; x < argb.w; x++) {
			if (x == 0 || y == 0 || x == argb.w - 1 || y == argb.h - 1)
				open.push_back(Common::Point(x, y));
		}
	}
	while (!open.empty()) {
		const Common::Point p = open.back();
		open.pop_back();
		if (p.x < 0 || p.y < 0 || p.x >= argb.w || p.y >= argb.h || done[p.y * argb.w + p.x])
			continue;
		done[p.y * argb.w + p.x] = true;
		byte r, g, b;
		argb.format.colorToRGB(argb.getPixel(p.x, p.y), r, g, b);
		const int brightness = MAX(r, MAX(g, b));
		if (brightness >= kOpaque)
			continue;
		const int alpha = brightness * 255 / kOpaque;
		uint32 color = 0;
		if (alpha)
			color = argb.format.ARGBToColor(alpha, MIN(r * 255 / alpha, 255), MIN(g * 255 / alpha, 255), MIN(b * 255 / alpha, 255));
		argb.setPixel(p.x, p.y, color);
		open.push_back(Common::Point(p.x + 1, p.y));
		open.push_back(Common::Point(p.x - 1, p.y));
		open.push_back(Common::Point(p.x, p.y + 1));
		open.push_back(Common::Point(p.x, p.y - 1));
	}
}

const Graphics::Surface &Cursors::getArgbFrame(Cursor &cursor, uint frame) {
	Graphics::Surface *&argb = cursor.argb[frame];
	if (!argb) {
		const PictureAsset &picture = *cursor.frames[frame];
		const Graphics::Surface &src = picture.getSurface();
		const byte *alpha = picture.getAlpha();
		argb = new Graphics::Surface();
		argb->create(src.w, src.h, Graphics::PixelFormat::createFormatARGB32());
		for (int y = 0; y < src.h; y++) {
			for (int x = 0; x < src.w; x++) {
				byte r, g, b;
				src.format.colorToRGB(src.getPixel(x, y), r, g, b);
				argb->setPixel(x, y, argb->format.ARGBToColor(alpha ? alpha[y * src.w + x] : 255, r, g, b));
			}
		}
		if (cursor.blackBackground && !alpha)
			clearBlackBackground(*argb);
	}
	return *argb;
}

void Cursors::showFrame() {
	// With translucency a cursor picture follows the picture rule (its alpha plane, else a blue corner keys, else
	// opaque); without it, or if the backend has no cursor alpha, pure blue is transparent
	if (_translucent && g_system->hasFeature(OSystem::kFeatureCursorAlpha))
		CursorMan.replaceCursor(getArgbFrame(*_cursor, _frame), _cursor->hotX, _cursor->hotY, 0);
	else
		CursorMan.replaceCursor(_cursor->frames[_frame]->getSurface(), _cursor->hotX, _cursor->hotY, _format.RGBToColor(0, 0, 255));
}

} // End of namespace XFiles
