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

#include "common/textconsole.h"
#include "graphics/font.h"
#include "graphics/fonts/ttf.h"
#include "graphics/surface.h"

#include "xfiles/ui/dialogbox.h"
#include "xfiles/media/pictures.h"
#include "xfiles/ui/prefs.h"
#include "xfiles/ui/view_band.h"

namespace XFiles {

// The box's pictures (category 21, in x.pff), loaded by XFiles.exe 0x482f20
static const uint32 kPictureAssets[] = { 34761, 34760, 34762, 34763, 34759, 34764, 85383 };

enum {
	// Placement (0x4819b0): centred on the character's rectangle, inside
	// the view band, at this height
	kBoxTop = 285,
	// Parts of the folder, relative to its top left corner (static
	// rectangles initialised at 0x50de80 ... 0x50e140)
	kListX = 11, kListY = 20, kListW = 212, kListH = 90,
	kTalkTabX = 10, kTabY = 0, kTabW = 92, kTabH = 12,
	kHistoryTabX = 110,
	kScrollX = 232, kScrollY = 41,
	kArrowH = 10,
	// The small square at the top right; assumed to close the box
	kCloseX = 233, kCloseY = 16, kCloseW = 13, kCloseH = 14,
	// Topics (reference runs of XFiles.exe, 2026-10-11/12): Courier New with
	// lfHeight -12 (15-pixel lines), drawn with DrawTextA's word break at the
	// list's width, each 7 pixels below the one before, clipped to the list
	kFontSize = 12,
	kLineHeight = 15,
	kRowGap = 7
};

// Draw src over dst at 60% opacity, skipping the transparent blue. The exe
// draws the black History patch this way: in a reference run the tab's text
// shows at 40% of its brightness until a topic has been asked.
static void drawBlended(Graphics::Surface &dst, const Graphics::Surface &src, int x, int y) {
	for (int sy = 0; sy < src.h; sy++) {
		int dy = y + sy;
		if (dy < 0 || dy >= dst.h)
			continue;
		for (int sx = 0; sx < src.w; sx++) {
			int dx = x + sx;
			if (dx < 0 || dx >= dst.w)
				continue;
			byte sr, sg, sb, dr, dg, db;
			// r, g, b only: at 32 bit the pixel carries the picture's alpha, so it never equals RGBToColor(0, 0, 255)
			src.format.colorToRGB(src.getPixel(sx, sy), sr, sg, sb);
			if (sr == 0 && sg == 0 && sb == 255)
				continue;
			dst.format.colorToRGB(dst.getPixel(dx, dy), dr, dg, db);
			dst.setPixel(dx, dy, dst.format.RGBToColor((dr * 2 + sr * 3) / 5, (dg * 2 + sg * 3) / 5, (db * 2 + sb * 3) / 5));
		}
	}
}

DialogBox::DialogBox() : _smooth(true), _font(nullptr), _charView(0), _shown(true), _historyTab(false), _scroll(0), _loaded(false) {
	for (uint i = 0; i < kPicCount; i++)
		_pictures[i] = nullptr;
}

DialogBox::~DialogBox() {
	for (uint i = 0; i < kPicCount; i++) {
		delete _pictures[i];
	}
	delete _font;
}

bool DialogBox::load(const VCData &data, const DiscFiles &files, const Graphics::PixelFormat &format) {
	for (uint i = 0; i < kPicCount; i++) {
		_pictures[i] = loadPicture(data, files, kPictureAssets[i], format);
		if (!_pictures[i])
			return false;
	}
	loadFont();
	_loaded = true;
	return true;
}

void DialogBox::loadFont() {
#ifdef USE_FREETYPE2
	// Courier New's metrics
	Graphics::TTFRenderMode mode = smoothTextMode(_smooth, kGdiCourierNew, kFontSize, false);
	_font = Graphics::loadTTFFontFromArchive("LiberationMono-Regular.ttf", kFontSize, Graphics::kTTFSizeModeCharacter, 0, 0, mode);
#endif
	if (!_font)
		warning("DialogBox: cannot load the font from fonts.dat");
}

void DialogBox::setSmooth(bool smooth) {
	if (smooth == _smooth)
		return;
	_smooth = smooth;
	if (_font) {
		delete _font;
		_font = nullptr;
		loadFont();
	}
}

void DialogBox::open(uint32 charView, const Common::Rect &charRect) {
	if (!_loaded) // a picture is missing (load warned): no box rather than a null picture
		return;
	int width = _pictures[kPicTalk] ? _pictures[kPicTalk]->getWidth() : 0;
	int x = charRect.left + (charRect.width() - width) / 2;
	if (x + width > kBandRight)
		x = kBandRight - width;
	if (x < kBandLeft)
		x = kBandLeft;
	_pos = Common::Point(x, kBoxTop);
	_charView = charView;
	_shown = false; // the first setTopics() shows it and picks the tab
	_historyTab = false;
	_scroll = 0;
}

void DialogBox::close() {
	_charView = 0;
	_talk.clear();
	_history.clear();
}

void DialogBox::setTopics(const Common::Array<Topic> &talk, const Common::Array<Topic> &history, bool shown) {
	_talk = talk;
	_history = history;
	// DBox_SetShown 0x43ead0 picks the tab at every show of the box: Talk while an enabled topic is not asked yet
	// (0x435820), else History. In between only a click on a tab changes it
	if (shown && !_shown) {
		_historyTab = _talk.empty();
		_scroll = 0;
	}
	if (_history.empty())
		_historyTab = false;
	_shown = shown;
	_scroll = MIN(_scroll, getMaxScroll());
}

int DialogBox::getTextHeight(const Topic &topic) const {
	Common::Array<Common::U32String> lines;
	if (_font)
		_font->wordWrapText(topic.label, kListW, lines);
	return MAX<int>(1, lines.size()) * kLineHeight;
}

int DialogBox::getTopicAt(int y) const {
	const Common::Array<Topic> &topics = getTopics();
	int top = 0;
	for (uint i = _scroll; i < topics.size() && top < kListH; i++) {
		int bottom = top + getTextHeight(topics[i]) + kRowGap;
		if (y >= top && y < bottom)
			return i;
		top = bottom;
	}
	return -1;
}

uint DialogBox::getVisibleRows() const {
	// The topics whose text fits in the list from the scroll position, for
	// paging (at least one)
	const Common::Array<Topic> &topics = getTopics();
	uint rows = 0;
	int top = 0;
	for (uint i = _scroll; i < topics.size(); i++) {
		if (top + getTextHeight(topics[i]) > kListH)
			break;
		rows++;
		top += getTextHeight(topics[i]) + kRowGap;
	}
	return MAX<uint>(rows, 1);
}

uint DialogBox::getMaxScroll() const {
	// Scrolled until the last topic fits
	const Common::Array<Topic> &topics = getTopics();
	int height = 0;
	for (uint i = topics.size(); i > 0; i--) {
		height += getTextHeight(topics[i - 1]);
		if (height > kListH)
			return MIN<uint>(i, topics.size() - 1);
		height += kRowGap;
	}
	return 0;
}

Common::Rect DialogBox::getRect(int x, int y, int w, int h) const {
	return Common::Rect(_pos.x + x, _pos.y + y, _pos.x + x + w, _pos.y + y + h);
}

Common::Rect DialogBox::getThumbRect() const {
	const PictureAsset *bar = _pictures[kPicScrollBar], *thumb = _pictures[kPicThumb];
	int range = bar->getHeight() - thumb->getHeight();
	uint max = getMaxScroll();
	int y = max ? range * (int)_scroll / (int)max : 0;
	return getRect(kScrollX, kScrollY + y, thumb->getWidth(), thumb->getHeight());
}

bool DialogBox::contains(const Common::Point &pos) const {
	const PictureAsset *folder = _pictures[kPicTalk];
	return isVisible() && getRect(0, 0, folder->getWidth(), folder->getHeight()).contains(pos);
}

uint32 DialogBox::topicAt(const Common::Point &pos) const {
	if (!contains(pos) || !getRect(kListX, kListY, kListW, kListH).contains(pos))
		return 0;
	// The earlier areas of click() (close, tabs, scroll bar) lie outside the list
	int row = getTopicAt(pos.y - _pos.y - kListY);
	return row >= 0 ? getTopics()[row].id : 0;
}

bool DialogBox::wheel(const Common::Point &pos, bool down) {
	// Only while the scroll bar and its arrows are drawn
	if (!isVisible() || !getMaxScroll() || !getRect(kListX, kListY, kListW, kListH).contains(pos))
		return false;
	if (down && _scroll < getMaxScroll())
		_scroll++;
	else if (!down && _scroll > 0)
		_scroll--;
	return true;
}

DialogBox::Hit DialogBox::click(const Common::Point &pos, uint32 &topic) {
	if (!contains(pos))
		return kHitOutside;
	if (getRect(kCloseX, kCloseY, kCloseW, kCloseH).contains(pos))
		return kHitClose;
	if (getRect(kTalkTabX, kTabY, kTabW, kTabH).contains(pos)) {
		_historyTab = false;
		_scroll = 0;
		return kHitInside;
	}
	if (!_history.empty() && getRect(kHistoryTabX, kTabY, kTabW, kTabH).contains(pos)) {
		_historyTab = true;
		_scroll = 0;
		return kHitInside;
	}
	const PictureAsset *bar = _pictures[kPicScrollBar];
	if (getRect(kScrollX, kScrollY - kArrowH, bar->getWidth(), kArrowH).contains(pos)) {
		if (_scroll > 0)
			_scroll--;
		return kHitInside;
	}
	if (getRect(kScrollX, kScrollY + bar->getHeight(), bar->getWidth(), kArrowH).contains(pos)) {
		if (_scroll < getMaxScroll())
			_scroll++;
		return kHitInside;
	}
	if (getRect(kScrollX, kScrollY, bar->getWidth(), bar->getHeight()).contains(pos)) {
		// Page up or down from the thumb
		uint page = getVisibleRows();
		if (pos.y < getThumbRect().top)
			_scroll = _scroll > page ? _scroll - page : 0;
		else if (pos.y >= getThumbRect().bottom)
			_scroll = MIN(_scroll + page, getMaxScroll());
		return kHitInside;
	}
	if (getRect(kListX, kListY, kListW, kListH).contains(pos)) {
		int row = getTopicAt(pos.y - _pos.y - kListY);
		if (row >= 0) {
			topic = getTopics()[row].id;
			// The ask hides the box (0x46d0d0); setTopics() picks the tab when it is shown again
			_shown = false;
			return kHitTopic;
		}
	}
	return kHitInside;
}

void DialogBox::draw(Graphics::Surface &dst, const Common::Point &mouse, bool blueFolder) const {
	if (!isVisible())
		return;
	_pictures[_historyTab ? kPicHistory : kPicTalk]->draw(dst, _pos.x, _pos.y, blueFolder);
	if (_history.empty())
		drawBlended(dst, _pictures[kPicNoHistory]->getSurface(), _pos.x + kHistoryTabX, _pos.y + kTabY);

	if (getMaxScroll()) {
		const PictureAsset *bar = _pictures[kPicScrollBar];
		_pictures[kPicUp]->draw(dst, _pos.x + kScrollX, _pos.y + kScrollY - kArrowH);
		bar->draw(dst, _pos.x + kScrollX, _pos.y + kScrollY);
		_pictures[kPicDown]->draw(dst, _pos.x + kScrollX, _pos.y + kScrollY + bar->getHeight());
		Common::Rect thumb = getThumbRect();
		_pictures[kPicThumb]->draw(dst, thumb.left, thumb.top);
	}

	if (!_font)
		return;
	const Common::Array<Topic> &topics = getTopics();
	// SetTextColor values of the exe: Talk grey, History blue, lighter under the mouse
	uint32 normal = _historyTab ? dst.format.RGBToColor(46, 107, 140) : dst.format.RGBToColor(205, 205, 205);
	uint32 hover = _historyTab ? dst.format.RGBToColor(65, 140, 175) : dst.format.RGBToColor(255, 255, 255);
	Common::Rect list = getRect(kListX, kListY, kListW, kListH);
	list.clip(Common::Rect(dst.w, dst.h));
	if (list.isEmpty())
		return;
	Graphics::Surface clipped = dst.getSubArea(list);
	int hovered = list.contains(mouse) ? getTopicAt(mouse.y - _pos.y - kListY) : -1;
	int top = _pos.y + kListY - list.top;
	for (uint i = _scroll; i < topics.size() && top < kListH; i++) {
		Common::Array<Common::U32String> lines;
		_font->wordWrapText(topics[i].label, kListW, lines);
		for (uint j = 0; j < lines.size(); j++)
			_font->drawString(&clipped, lines[j], _pos.x + kListX - list.left, top + j * kLineHeight, kListW,
				(int)i == hovered ? hover : normal);
		top += getTextHeight(topics[i]) + kRowGap;
	}
}

} // End of namespace XFiles
