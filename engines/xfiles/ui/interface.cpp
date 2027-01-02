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
#include "common/formats/winexe.h"
#include "common/system.h"
#include "graphics/font.h"
#include "graphics/fonts/ttf.h"
#include "graphics/surface.h"

#include "xfiles/detection.h"
#include "xfiles/media/discfiles.h"
#include "xfiles/ui/interface.h"
#include "xfiles/media/movie.h"
#include "xfiles/media/pictures.h"
#include "xfiles/script/script.h"
#include "xfiles/script/vcdata.h"
#include "xfiles/ui/prefs.h"
#include "xfiles/ui/view_band.h"

namespace XFiles {

// The inventory bar: (0, 420)-(640, 480) (Game_Start, XFiles.exe 0x48cd70)
enum {
	kBarLeft = 0,
	kBarTop = 420,
	kBarRight = kScreenWidth,
	kBarBottom = kScreenHeight
};

enum {
	// Evidence kit (EvKit_Open 0x5188e0, Screen_PlaceEvIcon 0x50ee90): icons
	// stack upwards from the top of the kit's inventory icon, 5 px apart;
	// the kit area starts 2 px above that icon and reaches 5 px above the
	// highest kit icon
	kKitSpacing = 5,
	kKitAreaBelow = 2,
	kKitAreaAbove = 5,
	// Rollover text (Screen_RolloverText 0x437600): Arial at 9 px em, 12 px for
	// action and emotion icons, 2 px below the icon, centred on it and kept on
	// the screen
	kTextFontSize = 9,
	kLargeTextFontSize = 12,
	kTextGap = 2,
	kTextMargin = 3
};

// Panes (0x487060, 0x45b160): start without and with closed captions,
// spacing and direction; icons are placed by their top left corner, idea icons
// by their bottom left corner
static const struct {
	int16 x, y, captionsY;
	int16 spacing;
	int8 direction;
} kPanes[] = {
	{ 520, 340, 351, 20, -1 },  // Action icons
	{ 10, 420, 425, 5, 1 },     // Inventory
	{ 180, 340, 351, 20, 1 },   // Emotion icons
	{ 530, 48, 48, 5, 1 },      // AI icon
	{ 20, 80, 74, 5, 1 },       // Idea icons: the icon's bottom edge is on y; 74 with the rollover text on
	{ 20, 390, 390, 5, 1 }      // Evidence row (group 0): the icon's bottom edge is on y
};

// The AI icon's VCEvidenceIcon: RegAIIcon(0xdb79) at start (0x41b060)
static const uint32 kAIIcon = 56185;
static const uint32 kAIIconGraphic = 56700; // AI.pff, 8 frames

// The one item the suspend tint skips (0x433760 compares the item ID with 0x6b19b4): the paper folder's inner
// picture, which stays lit behind the folder's sheets
static const uint32 kNeverTintedItem = 56211;

/**
 * A font laid out as GDI's DrawTextA does: no kerning (FreeType applies the kern table, GDI does not).
 * Owns the wrapped font.
 */
class KerningFreeFont : public Graphics::Font {
public:
	explicit KerningFreeFont(Graphics::Font *font) : _font(font) {}
	~KerningFreeFont() override { delete _font; }

	int getFontHeight() const override { return _font->getFontHeight(); }
	int getFontAscent() const override { return _font->getFontAscent(); }
	int getFontDescent() const override { return _font->getFontDescent(); }
	int getFontLeading() const override { return _font->getFontLeading(); }
	int getMaxCharWidth() const override { return _font->getMaxCharWidth(); }
	int getCharWidth(uint32 chr) const override { return _font->getCharWidth(chr); }
	int getKerningOffset(uint32 left, uint32 right) const override { return 0; }
	Common::Rect getBoundingBox(uint32 chr) const override { return _font->getBoundingBox(chr); }
	void drawChar(Graphics::Surface *dst, uint32 chr, int x, int y, uint32 color) const override {
		_font->drawChar(dst, chr, x, y, color);
	}

private:
	Graphics::Font *_font;
};

// -- Graphic ------------------------------------------------------------------

Interface::Graphic::Graphic() : _picture(nullptr), _movie(nullptr), _frame(0), _frameStart(0), _playing(false) {
}

Interface::Graphic::~Graphic() {
	delete _picture;
	delete _movie;
	for (uint i = 0; i < _frames.size(); i++)
		delete _frames[i];
}

bool Interface::Graphic::loadFrames(const VCData &data, const DiscFiles &files, uint32 assetId, const Graphics::PixelFormat &format) {
	Common::Array<PictureAsset *> frames;
	Common::Array<uint32> durations;
	// An asset of one entry is not decoded again
	VCAsset asset;
	if (!_picture || !data.getAsset(assetId, asset) || asset.files.empty() || asset.files[0].end <= asset.files[0].start)
		return false;
	if (!loadPictureFrames(data, files, assetId, format, frames, durations))
		return false;
	if (frames.size() < 2) {
		for (uint i = 0; i < frames.size(); i++)
			delete frames[i];
		return false;
	}
	_frames = frames;
	_durations = durations;
	_frame = 0;
	_playing = false;
	return true;
}

void Interface::Graphic::play(bool on) {
	if (_movie) {
		// A movie rolls on from its start and loops, and rolls off to its first frame
		if (on) {
			_movie->play(true);
		} else {
			_movie->rewind();
			_movie->showStill();
		}
		return;
	}
	if (_frames.empty())
		return;
	_frame = 0;
	_playing = on;
	_frameStart = g_system->getMillis();
}

const PictureAsset *Interface::Graphic::current() const {
	return _frames.empty() ? _picture : _frames[_frame];
}

bool Interface::Graphic::open(const VCData &data, const DiscFiles &files, uint32 assetId, const Graphics::PixelFormat &format, bool still) {
	VCAsset asset;
	if (!data.getAsset(assetId, asset) || asset.files.empty())
		return false;
	if (asset.files[0].file.hasSuffixIgnoreCase(".pff")) {
		_picture = loadPicture(data, files, assetId, format);
		return _picture != nullptr;
	}
	_movie = new Movie();
	if (!_movie->open(files, asset)) {
		delete _movie;
		_movie = nullptr;
		return false;
	}
	if (still)
		_movie->showStill();
	else
		_movie->play(true);
	return true;
}

void Interface::Graphic::update() {
	if (_playing) {
		// A frame without a duration stays
		const uint32 now = g_system->getMillis();
		while (_durations[_frame] && now - _frameStart >= _durations[_frame]) {
			_frameStart += _durations[_frame];
			_frame = (_frame + 1) % _frames.size();
		}
	}
	if (_movie)
		_movie->update();
}

const Graphics::Surface *Interface::Graphic::getSurface() const {
	if (const PictureAsset *picture = current())
		return &picture->getSurface();
	if (_movie && _movie->getFrame().getPixels())
		return &_movie->getFrame();
	return nullptr;
}

void Interface::Graphic::draw(Graphics::Surface &dst, int x, int y) const {
	if (const PictureAsset *picture = current())
		picture->draw(dst, x, y);
	else if (_movie && _movie->getFrame().getPixels())
		blit(dst, _movie->getFrame(), x, y);
}

// -- Interface ----------------------------------------------------------------

Interface::Interface(const VCData &data, const DiscFiles &files) : _data(data), _files(files), _aiGlow(false), _kitOpen(false),
	_evidenceRowShown(false), _inventorySeeded(false), _texts(nullptr), _smooth(true), _font(nullptr), _largeFont(nullptr),
	_rolloverText(false), _barClosed(false), _barOpen(false),
	_mouseInBar(false), _enteredBar(false), _suspended(false), _held(0) {
	static const uint32 kClasses[] = { kClassActionIcon, kClassInventory, kClassEmotionIcon };
	for (uint i = 0; i < ARRAYSIZE(kClasses); i++) {
		Common::Array<NeoEntry> entries;
		data.getHdb().getObjects(kClasses[i], entries);
		for (uint j = 0; j < entries.size(); j++)
			_classOrder[i].push_back(entries[j].key);
	}
	for (uint i = 0; i < ARRAYSIZE(kNonModalLayouts); i++)
		_modalExceptions.push_back(kNonModalLayouts[i]);
}

Interface::~Interface() {
	setHeld(0);
	freeIcons(_inventory);
	freeIcons(_emotions);
	freeIcons(_actions);
	freeIcons(_kit);
	freeIcons(_evidence);
	freeIcons(_aiIcon);
	freeIcons(_ideas);
	freeItems();
	delete _font;
	delete _largeFont;
	for (Common::HashMap<uint, Graphics::Font *>::iterator it = _itemFonts.begin(); it != _itemFonts.end(); ++it)
		delete it->_value;
}

void Interface::init(Common::WinResources *texts) {
	_texts = texts;
	loadFont();
	if (!_font || !_largeFont)
		warning("Interface: cannot load the rollover text font from fonts.dat");
}

void Interface::loadFont() {
#ifdef USE_FREETYPE2
	// Arial is not available: Liberation Sans has its metrics
	Graphics::TTFRenderMode mode = smoothTextMode(_smooth, kGdiArial, kTextFontSize, false);
	_font = Graphics::loadTTFFontFromArchive("LiberationSans-Regular.ttf", kTextFontSize, Graphics::kTTFSizeModeCharacter, 0, 0, mode);
	mode = smoothTextMode(_smooth, kGdiArial, kLargeTextFontSize, false);
	_largeFont = Graphics::loadTTFFontFromArchive("LiberationSans-Regular.ttf", kLargeTextFontSize, Graphics::kTTFSizeModeCharacter, 0, 0, mode);
#endif
}

void Interface::setSmooth(bool smooth) {
	if (smooth == _smooth)
		return;
	_smooth = smooth;
	if (_font || _largeFont) {
		delete _font;
		delete _largeFont;
		_font = _largeFont = nullptr;
		loadFont();
	}
	// The item fonts are loaded on use
	for (Common::HashMap<uint, Graphics::Font *>::iterator it = _itemFonts.begin(); it != _itemFonts.end(); ++it)
		delete it->_value;
	_itemFonts.clear();
}

Interface::Graphic *Interface::loadGraphic(uint32 assetList, bool still) const {
	Common::Array<uint32> assets;
	if (!assetList || !_data.getMembers(assetList, assets) || assets.empty())
		return nullptr;
	return loadAsset(assets[0], still);
}

Interface::Graphic *Interface::loadAsset(uint32 assetId, bool still) const {
	if (!assetId)
		return nullptr;
	Graphic *graphic = new Graphic();
	if (!graphic->open(_data, _files, assetId, _format, still)) {
		delete graphic;
		return nullptr;
	}
	return graphic;
}

void Interface::update(const Script &script, const Common::Point &mouse, bool captions, bool hiddenBar, bool rolloverText) {
	_mouse = mouse;
	_rolloverText = rolloverText;
	syncItems(script);
	syncIcons(script, kClassActionIcon, _actions);
	syncIcons(script, kClassEmotionIcon, _emotions);
	syncIcons(script, kClassInventory, _inventory);
	syncIdeas(script);
	syncKit(script);
	syncEvidence(script);
	_evidenceRowShown = script.isEvidenceRowShown();
	placeIcons(_actions, kPaneAction, captions);
	placeIcons(_emotions, kPaneEmotion, captions);
	placeIcons(_inventory, kPaneInventory, captions);
	placeIcons(_aiIcon, kPaneAIIcon, captions);
	if (!_aiIcon.empty() && _aiIcon[0].graphic)
		_aiIcon[0].graphic->update();
	placeIcons(_ideas, kPaneIdea, _rolloverText);
	placeIcons(_evidence, kPaneEvidence, false);
	placeKit();

	// The kit closes when the mouse leaves it and the icon it opened from
	// (EvKitArea_OnRoll 0x518b20, RollOnEvKit), or when a layout takes the
	// input (kit icons are suspended)
	if (_kitOpen && (!isMouseInKit() || isModal()))
		closeKit();
	updateBar(mouse, hiddenBar);
	rollIcons(_actions);
	rollIcons(_emotions);
	rollIcons(_inventory);
	rollIcons(_ideas);
	rollIcons(_evidence);
	rollIcons(_kit);
}

void Interface::rollIcons(Common::Array<Icon> &icons) {
	for (uint i = 0; i < icons.size(); i++) {
		bool hover = icons[i].rect.contains(_mouse) && !isModal();
		if (hover == icons[i].hover)
			continue;
		icons[i].hover = hover;
		// Icon_OnRoll (0x4631b0): a movie graphic plays while the mouse is over the icon
		if (icons[i].graphic)
			icons[i].graphic->play(hover);
	}
}

void Interface::updateBar(const Common::Point &mouse, bool hiddenBar) {
	// The bar opens while the mouse is over it, or always if the inventory
	// preference is "visible" (InvBar_OnRoll 0x468330); the open kit holds
	// it open; a modal layout closes it
	bool inBar = Common::Rect(kBarLeft, kBarTop, kBarRight, kBarBottom).contains(mouse) && !isModal();
	_enteredBar = inBar && !_mouseInBar;
	_mouseInBar = inBar;
	if (!inBar)
		_barClosed = false;
	_barOpen = !isModal() && (!hiddenBar || ((inBar || _kitOpen) && !_barClosed));
}

Interface::Icon Interface::makeIcon(uint32 id) const {
	VCIcon data;
	Icon icon;
	icon.id = id;
	icon.graphic = nullptr;
	icon.rollover = nullptr;
	icon.hover = false;
	if (!_data.getIcon(id, data))
		return icon;
	// An icon's movie plays only while the mouse is over it (Icon_SetRollover 0x43bcb0)
	icon.graphic = loadGraphic(data.graphic, true);
	icon.rollover = loadGraphic(data.rollover);
	// The rollover text is an asset without media naming a string of
	// XFilesT.dll (RT_STRING = 6), as the topic labels
	Common::Array<uint32> texts;
	uint32 type, string;
	if (_texts && data.rolloverText && _data.getMembers(data.rolloverText, texts) && !texts.empty() &&
			_data.getResourceRef(texts[0], type, string) && type == 6) {
		Common::String text = _texts->loadString(string);
		icon.text = Common::U32String(text, Common::kWindows1252);
	}
	return icon;
}

bool Interface::showAIIcon(bool shown) {
	// The icon has no rollover graphic and no rollover text; its glow is AI.pff looping (Icon_SetRollover 0x43bcb0)
	if (shown && _aiIcon.empty()) {
		_aiIcon.push_back(makeIcon(kAIIcon));
		_aiGlow = false;
		if (_aiIcon[0].graphic) {
			_aiIcon[0].graphic->loadFrames(_data, _files, kAIIconGraphic, _format);
			_aiIcon[0].graphic->play(_aiGlow);
		}
		return true;
	}
	if (!shown)
		freeIcons(_aiIcon);
	return false;
}

void Interface::setAIGlow(bool glow) {
	if (glow == _aiGlow)
		return;
	_aiGlow = glow;
	if (!_aiIcon.empty() && _aiIcon[0].graphic)
		_aiIcon[0].graphic->play(glow);
}

void Interface::syncKit(const Script &script) {
	// The kit's icons are the script's, in order, while enabled
	const Common::Array<uint32> &ids = script.getKitIcons();
	for (uint i = 0; i < _kit.size();) {
		if (Common::find(ids.begin(), ids.end(), _kit[i].id) == ids.end() || !script.isEnabled(_kit[i].id)) {
			delete _kit[i].graphic;
			delete _kit[i].rollover;
			_kit.remove_at(i);
		} else {
			i++;
		}
	}
	for (uint i = 0; i < ids.size(); i++) {
		bool found = false;
		for (uint j = 0; j < _kit.size() && !found; j++)
			found = _kit[j].id == ids[i];
		if (!found && script.isEnabled(ids[i])) {
			debugC(1, kDebugScript, "-- kit icon #%u", ids[i]);
			_kit.push_back(makeIcon(ids[i]));
		}
	}
	for (uint i = 0; i < _kit.size(); i++) {
		if (_kit[i].graphic)
			_kit[i].graphic->update();
	}
}

void Interface::placeKit() {
	int x = _kitFrom.left, bottom = _kitFrom.top;
	for (uint i = 0; i < _kit.size(); i++) {
		const Graphics::Surface *surface = _kit[i].graphic ? _kit[i].graphic->getSurface() : nullptr;
		int w = surface ? surface->w : 0, h = surface ? surface->h : 0;
		_kit[i].rect = Common::Rect(x, bottom - h, x + w, bottom);
		bottom -= h + kKitSpacing;
	}
}

Common::Rect Interface::getKitArea() const {
	Common::Rect area(_kitFrom.left, _kitFrom.top - kKitAreaBelow, _kitFrom.right, _kitFrom.top);
	if (_evidenceRowShown)
		return area;
	for (uint i = 0; i < _kit.size(); i++) {
		Common::Rect r = _kit[i].rect;
		r.top -= kKitAreaAbove;
		area.extend(r);
	}
	return area;
}

void Interface::openKit(const Common::Rect &from) {
	if (_kitOpen && _kitFrom == from)
		return;
	debugC(1, kDebugScript, "-- evidence kit opened");
	_kitOpen = true;
	_kitFrom = from;
	placeKit();
}

void Interface::closeKit() {
	if (!_kitOpen)
		return;
	debugC(1, kDebugScript, "-- evidence kit closed");
	_kitOpen = false;
}

bool Interface::isMouseInKit() const {
	return _kitOpen && (getKitArea().contains(_mouse) || _kitFrom.contains(_mouse));
}

void Interface::syncEvidence(const Script &script) {
	// The row (group 0) is the script's pairs whose flag is 1 and whose icon is
	// enabled, in order; the icons close up when one goes (0x4a1940)
	const Common::Array<uint32> &pairs = script.getEvidence();
	Common::Array<uint32> ids;
	for (uint i = 0; i + 2 <= pairs.size(); i += 2) {
		if (pairs[i + 1] && script.isEnabled(pairs[i]))
			ids.push_back(pairs[i]);
	}
	bool same = ids.size() == _evidence.size();
	for (uint i = 0; same && i < ids.size(); i++)
		same = ids[i] == _evidence[i].id;
	if (!same) {
		freeIcons(_evidence);
		for (uint i = 0; i < ids.size(); i++) {
			debugC(1, kDebugScript, "-- evidence row icon #%u", ids[i]);
			_evidence.push_back(makeIcon(ids[i]));
		}
	}
	for (uint i = 0; i < _evidence.size(); i++) {
		if (_evidence[i].graphic)
			_evidence[i].graphic->update();
	}
}

void Interface::syncIcons(const Script &script, uint32 classId, Common::Array<Icon> &icons) {
	// Disabled icons go; newly enabled ones join at the end, as
	// the exe creates their objects when they are enabled (0x4201a0)
	for (uint i = 0; i < icons.size();) {
		if (!script.isEnabled(icons[i].id)) {
			delete icons[i].graphic;
			delete icons[i].rollover;
			icons.remove_at(i);
		} else {
			i++;
		}
	}
	// A restored game starts with the inventory in the order of the save,
	// without the enable check (Game_BuildObjects 0x477940); icons enabled
	// later join at the end as usual
	if (classId == kClassInventory && !_inventorySeeded && script.isRestored()) {
		const Common::Array<uint32> &saved = script.getInventory();
		for (uint i = 0; i < saved.size(); i++) {
			debugC(1, kDebugScript, "-- icon #%u shown (saved order)", saved[i]);
			icons.push_back(makeIcon(saved[i]));
		}
	}
	if (classId == kClassInventory)
		_inventorySeeded = true;
	// The inventory's order is Script's (a new game's class order, then the order items were enabled in),
	// which is also what a save keeps
	const Common::Array<uint32> &order = classId == kClassInventory ? script.getInventory()
		: _classOrder[classId == kClassActionIcon ? 0 : 2];
	for (uint i = 0; i < order.size(); i++) {
		uint32 id = order[i];
		if (!script.isEnabled(id))
			continue;
		bool found = false;
		for (uint j = 0; j < icons.size() && !found; j++)
			found = icons[j].id == id;
		if (found)
			continue;
		debugC(1, kDebugScript, "-- icon #%u shown", id);
		icons.push_back(makeIcon(id));
	}
	for (uint i = 0; i < icons.size(); i++) {
		if (icons[i].graphic)
			icons[i].graphic->update();
	}
}

void Interface::freeIcons(Common::Array<Icon> &icons) {
	for (uint i = 0; i < icons.size(); i++) {
		delete icons[i].graphic;
		delete icons[i].rollover;
	}
	icons.clear();
}

void Interface::placeIcons(Common::Array<Icon> &icons, Pane pane, bool captions) {
	// Each icon takes the next slot; the exe keeps the slots of icons that
	// were hidden until the pane is empty, here the icons close up
	int x = kPanes[pane].x;
	int y = captions ? kPanes[pane].captionsY : kPanes[pane].y;
	for (uint i = 0; i < icons.size(); i++) {
		const Graphics::Surface *surface = icons[i].graphic ? icons[i].graphic->getSurface() : nullptr;
		int w = surface ? surface->w : 0, h = surface ? surface->h : 0;
		int top = pane == kPaneIdea || pane == kPaneEvidence ? y - h : y;
		icons[i].rect = Common::Rect(x, top, x + w, top + h);
		x += (w + kPanes[pane].spacing) * kPanes[pane].direction;
	}
}

void Interface::syncIdeas(const Script &script) {
	// The box's idea icons, in map order; the same list keeps its objects
	Common::Array<uint32> ids;
	script.getBoxIdeaIcons(ids);
	bool same = ids.size() == _ideas.size();
	for (uint i = 0; same && i < ids.size(); i++)
		same = ids[i] == _ideas[i].id;
	if (!same) {
		freeIcons(_ideas);
		for (uint i = 0; i < ids.size(); i++) {
			debugC(1, kDebugScript, "-- icon #%u shown (idea)", ids[i]);
			_ideas.push_back(makeIcon(ids[i]));
		}
	}
	for (uint i = 0; i < _ideas.size(); i++) {
		if (_ideas[i].graphic)
			_ideas[i].graphic->update();
	}
}

void Interface::syncItems(const Script &script) {
	const Common::Array<Script::Layout> &layouts = script.getLayouts();
	Common::Array<uint32> layoutIds, itemIds;
	Common::Array<bool> viewFlags;
	for (uint i = 0; i < layouts.size(); i++) {
		layoutIds.push_back(layouts[i].id);
		viewFlags.push_back(script.isViewLayout(layouts[i].id));
		for (uint j = 0; j < layouts[i].items.size(); j++)
			itemIds.push_back(layouts[i].items[j]);
	}
	if (layoutIds == _layouts && itemIds == _itemIds && viewFlags == _viewFlags) {
		for (uint i = 0; i < _items.size(); i++) {
			if (_items[i].graphic)
				_items[i].graphic->update();
		}
		syncItemTexts(script);
		return;
	}

	// Items keep their object across a change of the lists, as the exe makes an item's object once at its activation
	// (0x41fe60): the picture picked then stays (a movie goes on playing, nothing is decoded again); only an item no
	// longer listed is freed, a new one is loaded. A changed layout position updates the key and layoutIndex
	Common::Array<Item> old = _items;
	_items.clear();
	Common::Array<bool> reused(old.size(), false);
	_layouts = layoutIds;
	_itemIds = itemIds;
	_viewFlags = viewFlags;
	for (uint i = 0; i < layouts.size(); i++) {
		for (uint j = 0; j < layouts[i].items.size(); j++) {
			uint32 id = layouts[i].items[j];
			Item item;
			uint k = 0;
			while (k < old.size() && (reused[k] || old[k].id != id))
				k++;
			if (k < old.size()) {
				reused[k] = true;
				item = old[k];
			} else {
				VCInterfaceItem data;
				if (!_data.getInterfaceItem(id, data))
					continue;
				item.id = data.id;
				item.layer = data.layer & 0xff; // only the low byte is the drawing layer
				item.rect = toRect(data.rect);
				// The picture is the first enabled asset of the list (0x41fe60)
				const uint32 asset = script.firstEnabled(data.assets);
				item.graphic = loadAsset(asset);
				// A .pff of several entries loops with the archive's durations (0x40b6c0 case 2)
				if (item.graphic && item.graphic->loadFrames(_data, _files, asset, _format))
					item.graphic->play(true);
				item.hasText = false;
			}
			item.layoutIndex = i;
			// The screen's layer key (docs/subsystems/screen-composition.md): a layout shown later has its keys below
			// every earlier one (0x42b250: lowest shown key minus 0x100), the low byte of the layer adds to it
			// A layout set as view (SetIFLAsView, 0x41b3e0) has its items in the view group: 0x80800 plus the layer
			item.view = viewFlags[i];
			item.key = item.view ? 0x80800 + item.layer : 0x80010 - 0x100 * (i + 1) + item.layer;
			// The lower key is on top, so higher keys are drawn first. In one layout the phone shows it: its body is
			// layer 200, the pressed buttons 198-199, the display and the buttons' hot areas 100, and the full-screen
			// item that closes it on a click outside 201. Equal keys keep the activation order.
			uint pos = _items.size();
			while (pos > 0 && _items[pos - 1].key < item.key)
				pos--;
			_items.insert_at(pos, item);
		}
		debugC(1, kDebugScript, "-- layout #%u shown with %u items", layouts[i].id, layouts[i].items.size());
	}
	for (uint k = 0; k < old.size(); k++) {
		if (!reused[k])
			delete old[k].graphic;
	}
	syncItemTexts(script);
}

void Interface::syncItemTexts(const Script &script) {
	for (uint i = 0; i < _items.size(); i++) {
		const Script::ItemText *text = script.getItemText(_items[i].id);
		_items[i].hasText = text != nullptr;
		if (text)
			_items[i].text = *text;
		Common::Point origin;
		if (script.getItemOrigin(_items[i].id, origin))
			_items[i].rect.moveTo(origin);
		Common::Rect rect;
		if (script.getItemRect(_items[i].id, rect))
			_items[i].rect = rect;
	}
}

void Interface::freeItems() {
	for (uint i = 0; i < _items.size(); i++)
		delete _items[i].graphic;
	_items.clear();
	_layouts.clear();
	_itemIds.clear();
	_viewFlags.clear();
}

void Interface::setSuspended(bool suspended, const Script &script) {
	_suspended = suspended;
	_suspendedItems.clear();
	if (!suspended)
		return;
	// _items is as of the last update(): a layout the same click has hidden is still drawn this frame, but its objects
	// are gone in the exe, so it is not dimmed (the PDA map would flash dark)
	const Common::Array<Script::Layout> &layouts = script.getLayouts();
	for (uint i = 0; i < _items.size(); i++) {
		bool listed = false;
		for (uint j = 0; j < layouts.size() && !listed; j++)
			listed = Common::find(layouts[j].items.begin(), layouts[j].items.end(), _items[i].id) != layouts[j].items.end();
		if (listed)
			_suspendedItems.push_back(_items[i].id);
	}
}

bool Interface::isModal() const {
	if (_suspended)
		return true;
	for (uint i = 0; i < _layouts.size(); i++) {
		if (Common::find(_modalExceptions.begin(), _modalExceptions.end(), _layouts[i]) == _modalExceptions.end() &&
				!isAlwaysNonModalLayout(_layouts[i]))
			return true;
	}
	return false;
}

bool Interface::showsLayoutOtherThan(uint32 id) const {
	for (uint i = 0; i < _layouts.size(); i++) {
		if (_layouts[i] != id)
			return true;
	}
	return false;
}

bool Interface::pausesView() const {
	// The Letter, the drawer, two cabinets and the bulletin board skip the pause (0x42b250)
	static const uint32 fieldOffice[] = {57082, 84328, 84370, 58553, 72504};
	for (uint i = 0; i < _layouts.size(); i++) {
		if (Common::find(fieldOffice, fieldOffice + ARRAYSIZE(fieldOffice), _layouts[i]) == fieldOffice + ARRAYSIZE(fieldOffice))
			return true;
	}
	return false;
}

void Interface::tintRect(Graphics::Surface &dst, const Common::Rect &rect) {
	Common::Rect area = rect;
	area.clip(Common::Rect(dst.w, dst.h));
	const Graphics::PixelFormat &fmt = dst.format;
	for (int y = area.top; y < area.bottom; y++) {
		for (int x = area.left; x < area.right; x++) {
			uint32 pixel = dst.getPixel(x, y);
			uint8 r, g, b;
			fmt.colorToRGB(pixel, r, g, b);
			pixel = fmt.RGBToColor(r * 60 / 255, g * 60 / 255, b * 60 / 255);
			dst.setPixel(x, y, pixel);
		}
	}
}

void Interface::addModalException(uint32 layout) {
	if (Common::find(_modalExceptions.begin(), _modalExceptions.end(), layout) == _modalExceptions.end())
		_modalExceptions.push_back(layout);
}

bool Interface::getInventoryRect(uint32 id, Common::Rect *rect) const {
	for (uint i = 0; i < _inventory.size(); i++) {
		if (_inventory[i].id == id) {
			if (rect)
				*rect = _inventory[i].rect;
			return true;
		}
	}
	return false;
}

uint32 Interface::labelButton(uint32 id, const Common::Point &pos) const {
	// Engine addition (B-358, not in the exe): on the ING search screen (layout 15108) a click on a radio button's label
	// acts as one on its 12x12 button. The label rects of the database group overlap by 2 pixels, so the row is the
	// button's own band, one pixel above and below (the rows are 14 apart).
	static const struct {
		uint32 label, button;
	} kLabels[] = {
		{37505, 37390}, {37506, 37392}, {37507, 37394}, {37510, 37400},
		{37511, 37402}, {37512, 37404}, {37513, 37406}, {37514, 37408}
	};
	bool isLabel = false;
	for (uint i = 0; i < ARRAYSIZE(kLabels); i++)
		isLabel = isLabel || kLabels[i].label == id;
	if (!isLabel)
		return id;
	// Another label's row may be the one under the mouse in the overlap
	for (uint i = 0; i < ARRAYSIZE(kLabels); i++) {
		VCInterfaceItem label, button;
		if (!_data.getInterfaceItem(kLabels[i].label, label) || !_data.getInterfaceItem(kLabels[i].button, button))
			continue;
		if (pos.x >= label.rect.left && pos.x < label.rect.right && pos.y >= button.rect.top - 1 &&
				pos.y < button.rect.bottom + 1)
			return kLabels[i].button;
	}
	return id;
}

Interface::Hit Interface::hitTest(const Common::Point &pos, bool skipView) const {
	Hit hit;
	hit.kind = kHitNone;
	hit.id = 0;
	// A dimmed item (under a modal layout or FadeBack(1)) is hit as a lit one: the suspension only tints it, and
	// HitTestObject (0x519e40) drops only objects with the pause flag +0xc (set by the game menu's Scene_SuspendAll)
	for (uint i = _items.size(); i-- > 0;) {
		if (skipView && _items[i].view)
			continue; // under a playing video's sound object (HitTestObject 0x519e40: 0x45a0a0 before 0x439d10)
		if (_items[i].rect.contains(pos)) {
			hit.kind = kHitItem;
			hit.id = labelButton(_items[i].id, pos);
			return hit;
		}
	}
	if (isModal())
		return hit;
	if (_kitOpen && !_evidenceRowShown) {
		for (uint i = 0; i < _kit.size(); i++) {
			if (_kit[i].rect.contains(pos)) {
				hit.kind = kHitEvidence;
				hit.id = _kit[i].id;
				return hit;
			}
		}
	}
	for (uint i = 0; i < _evidence.size(); i++) {
		if (_evidence[i].rect.contains(pos)) {
			hit.kind = kHitEvidenceRow;
			hit.id = _evidence[i].id;
			return hit;
		}
	}
	if (_barOpen) {
		for (uint i = 0; i < _inventory.size(); i++) {
			if (_inventory[i].rect.contains(pos)) {
				hit.kind = kHitInventory;
				hit.id = _inventory[i].id;
				return hit;
			}
		}
	}
	for (uint i = 0; i < _emotions.size(); i++) {
		if (_emotions[i].rect.contains(pos)) {
			hit.kind = kHitEmotion;
			hit.id = _emotions[i].id;
			return hit;
		}
	}
	for (uint i = 0; i < _actions.size(); i++) {
		if (_actions[i].rect.contains(pos)) {
			hit.kind = kHitAction;
			hit.id = _actions[i].id;
			return hit;
		}
	}
	for (uint i = 0; i < _ideas.size(); i++) {
		if (_ideas[i].rect.contains(pos)) {
			hit.kind = kHitIdea;
			hit.id = _ideas[i].id;
			return hit;
		}
	}
	if (!_aiIcon.empty() && !_aiSuspended && _aiIcon[0].rect.contains(pos)) {
		hit.kind = kHitAIIcon;
		hit.id = _aiIcon[0].id;
	}
	return hit;
}

uint32 Interface::getHeldCursor() const {
	// Inv_SetHeldCursor (0x4b0710): the item's VCCursor (VCIcon +30)
	VCIcon icon;
	return _held && _data.getIcon(_held, icon) ? icon.cursor : 0;
}

void Interface::blit(Graphics::Surface &dst, const Graphics::Surface &src, int x, int y) {
	Common::Rect r(x, y, x + src.w, y + src.h);
	r.clip(Common::Rect(dst.w, dst.h));
	if (r.isEmpty())
		return;
	dst.copyRectToSurface(src, r.left, r.top, Common::Rect(r.left - x, r.top - y, r.right - x, r.bottom - y));
}

void Interface::tintChanged(Graphics::Surface &dst, const Graphics::Surface &before, const Common::Rect &area) {
	if (area.isEmpty() || before.w != area.width())
		return;
	for (int py = area.top; py < area.bottom; py++) {
		for (int px = area.left; px < area.right; px++) {
			if (dst.getPixel(px, py) != before.getPixel(px - area.left, py - area.top))
				tintRect(dst, Common::Rect(px, py, px + 1, py + 1));
		}
	}
}

void Interface::drawTinted(Graphics::Surface &dst, const Common::Rect &rect, const Graphic *graphic, int x, int y) {
	Common::Rect area = rect;
	area.clip(Common::Rect(dst.w, dst.h));
	Graphics::Surface before;
	if (!area.isEmpty())
		before.copyFrom(dst.getSubArea(area));
	graphic->draw(dst, x, y);
	tintChanged(dst, before, area);
	before.free();
}

void Interface::drawIcons(Graphics::Surface &dst, const Common::Array<Icon> &icons, bool dim, uint32 heldId) const {
	for (uint i = 0; i < icons.size(); i++) {
		const Graphic *graphic = icons[i].graphic;
		// The held item keeps its rollover image (InvIcon_OnRoll)
		bool lit = heldId && icons[i].id == heldId;
		if (icons[i].rollover && (lit || icons[i].rect.contains(_mouse)) && !isModal())
			graphic = icons[i].rollover;
		if (!graphic)
			continue;
		if (dim)
			drawTinted(dst, icons[i].rect, graphic, icons[i].rect.left, icons[i].rect.top);
		else
			graphic->draw(dst, icons[i].rect.left, icons[i].rect.top);
	}
}

void Interface::drawDragged(Graphics::Surface &dst, uint32 ideaId, const Common::Point &pos) const {
	for (uint i = 0; i < _ideas.size(); i++) {
		const Graphic *graphic = _ideas[i].graphic;
		if (_ideas[i].id != ideaId || !graphic || !graphic->getSurface())
			continue;
		const Graphics::Surface *surface = graphic->getSurface();
		graphic->draw(dst, pos.x - surface->w / 2, pos.y - surface->h / 2);
		return;
	}
}

void Interface::drawBarPart(Graphics::Surface &dst, int part, bool dim) const {
	switch (part) {
	case 0:
		drawIcons(dst, _actions, dim);
		break;
	case 1:
		drawIcons(dst, _emotions, dim);
		break;
	case 2:
		if ((_aiSuspended || dim) && !_aiIcon.empty() && _aiIcon[0].graphic) {
			// The suspend tint (colour RGB 60, 60, 60, 0x5086b0) multiplies the icon's pixels: in the reference screenshots a
			// suspended icon is the lit one times about 60/255. Only the pixels the icon draws change
			const Icon &icon = _aiIcon[0];
			drawTinted(dst, icon.rect, icon.graphic, icon.rect.left, icon.rect.top);
		} else {
			drawIcons(dst, _aiIcon, dim);
		}
		break;
	case 3:
		drawIcons(dst, _ideas, dim);
		break;
	case 4:
		drawIcons(dst, _evidence, dim);
		break;
	case 5:
		if (_barOpen) {
			drawIcons(dst, _inventory, dim, _held);
		} else if (_held && !isModal()) {
			// A closed bar hides every icon but the one in hand (InvBar_OnShow 0x437050, Tool_BarIcons 0x4e2060)
			Common::Array<Icon> heldIcon;
			for (uint i = 0; i < _inventory.size(); i++) {
				if (_inventory[i].id == _held)
					heldIcon.push_back(_inventory[i]);
			}
			drawIcons(dst, heldIcon, dim, _held);
		}
		break;
	case 6:
		// Kit icons have no rollover text (0x437600 leaves out group 1)
		if (_kitOpen && !_evidenceRowShown)
			drawIcons(dst, _kit, dim);
		break;
	case 7:
		drawRolloverText(dst, _actions, _largeFont, kLargeTextFontSize);
		break;
	case 8:
		drawRolloverText(dst, _emotions, _largeFont, kLargeTextFontSize);
		break;
	case 9:
		drawRolloverText(dst, _ideas, _font, kTextFontSize);
		break;
	case 10:
		drawRolloverText(dst, _evidence, _font, kTextFontSize);
		break;
	case 11:
		if (_barOpen)
			drawRolloverText(dst, _inventory, _font, kTextFontSize);
		break;
	}
}

void Interface::drawBar(Graphics::Surface &dst, WideLayout *wide) const {
	// A shown modal layout (or FadeBack) suspends the icons, the inventory and the items of the layouts under it:
	// their pixels are multiplied by the suspend tint (B-007)
	bool dim = isModal();
	// Widescreen (B-354): each pane is recorded as it is drawn, to be placed on the canvas
	static const WideLayout::Element kElements[12] = {WideLayout::kActions, WideLayout::kEmotions, WideLayout::kAIIcon,
		WideLayout::kIdeas, WideLayout::kEvidence, WideLayout::kInventory, WideLayout::kKit, WideLayout::kActions,
		WideLayout::kEmotions, WideLayout::kIdeaText, WideLayout::kEvidence, WideLayout::kInventory};
	// The icons are antialiased: drawn alone over black and over white too, their alpha follows (B-359). A tinted
	// (suspended) icon has no alpha to recover
	if (wide && !_ideas.empty()) {
		int top = _ideas[0].rect.top;
		for (uint i = 1; i < _ideas.size(); i++)
			top = MIN<int>(top, _ideas[i].rect.top);
		wide->setIdeasTop(top);
	}
	bool pair = wide && wide->isActive() && !dim && !_aiSuspended;
	Graphics::Surface black, white;
	if (pair) {
		const Graphics::PixelFormat format = Graphics::PixelFormat::createFormatARGB32();
		black.create(dst.w, dst.h, format);
		white.create(dst.w, dst.h, format);
		black.fillRect(Common::Rect(black.w, black.h), format.RGBToColor(0, 0, 0));
		white.fillRect(Common::Rect(white.w, white.h), format.RGBToColor(255, 255, 255));
	}
	for (int part = 0; part < 12; part++) {
		drawBarPart(dst, part, dim);
		if (!wide)
			continue;
		// The rollover text sits on its own black backing: no alpha
		if (pair && kElements[part] != WideLayout::kIdeaText) {
			drawBarPart(black, part, dim);
			drawBarPart(white, part, dim);
			wide->markAlpha(kElements[part], dst, &black, &white);
		} else {
			if (pair) {
				drawBarPart(black, part, dim);
				drawBarPart(white, part, dim);
			}
			wide->mark(kElements[part], dst);
		}
	}
	black.free();
	white.free();
}

void Interface::drawItems(Graphics::Surface &dst) const {
	// The modal layout is the last shown one that is not excepted; the layouts before it are suspended with their
	// items, those from it on are not
	int modalLayout = -1;
	for (uint i = 0; i < _layouts.size(); i++) {
		if (Common::find(_modalExceptions.begin(), _modalExceptions.end(), _layouts[i]) == _modalExceptions.end() &&
				!isAlwaysNonModalLayout(_layouts[i]))
			modalLayout = i;
	}
	for (uint i = 0; i < _items.size(); i++) {
		if (_items[i].view)
			continue; // drawn with the view (drawViewItems)
		// FadeBack(1) suspends the items already shown; an item activated after it stays lit: a layout shown with it
		// (the PDA, a photo) and Help's explanation (items 50470 and 51090 come after 68589's FadeBack(1))
		bool dimItem = _items[i].id != kNeverTintedItem &&
		               ((int)_items[i].layoutIndex < modalLayout ||
		                (_suspended && Common::find(_suspendedItems.begin(), _suspendedItems.end(),
			_items[i].id) != _suspendedItems.end()));
		if (dimItem) {
			Common::Rect area = _items[i].rect;
			area.clip(Common::Rect(dst.w, dst.h));
			Graphics::Surface before;
			if (!area.isEmpty())
				before.copyFrom(dst.getSubArea(area));
			if (_items[i].graphic)
				_items[i].graphic->draw(dst, _items[i].rect.left, _items[i].rect.top);
			if (_items[i].hasText)
				drawItemText(dst, _items[i]);
			tintChanged(dst, before, area);
			before.free();
			continue;
		}
		if (_items[i].graphic)
			_items[i].graphic->draw(dst, _items[i].rect.left, _items[i].rect.top);
		if (_items[i].hasText)
			drawItemText(dst, _items[i]);
	}
}

void Interface::drawViewItems(Graphics::Surface &dst) const {
	// Not dimmed here: the modal dim of drawView comes after and covers them as part of the view
	for (uint i = 0; i < _items.size(); i++) {
		if (!_items[i].view)
			continue;
		if (_items[i].graphic)
			_items[i].graphic->draw(dst, _items[i].rect.left, _items[i].rect.top);
		if (_items[i].hasText)
			drawItemText(dst, _items[i]);
	}
}

Graphics::Font *Interface::getItemFont(int size, bool bold, int face) const {
	uint key = size << 3 | face << 1 | (bold ? 1 : 0);
	if (_itemFonts.contains(key))
		return _itemFonts[key];
	Graphics::Font *font = nullptr;
#ifdef USE_FREETYPE2
	if (face == Script::kFaceHand) {
		// ZonkersHand: the game's Jrn.ttr at GDI's lfHeight -14 (character height). GDI's advances are the
		// hinted ones (FT_LOAD_TARGET_MONO gives the same for every character), also when smoothed, and it
		// does not kern: this wraps every journal page and suicide note as the exe does
		Common::SeekableReadStream *stream = _files.openFile(0, "Jrn.ttr");
		// Jrn.ttr has no gasp table: smoothed at every size (docs/subsystems/preferences.md)
		Graphics::TTFRenderMode handMode = smoothTextMode(_smooth, kGdiNoGasp, size, false) == Graphics::kTTFRenderModeLight ?
			Graphics::kTTFRenderModeNormalWithGridFitting : Graphics::kTTFRenderModeMonochrome;
		if (stream)
			font = Graphics::loadTTFFont(stream, DisposeAfterUse::YES, size, Graphics::kTTFSizeModeCharacter, 0, 0, handMode);
		if (font)
			font = new KerningFreeFont(font);
		if (!font)
			face = Script::kFaceSans; // Liberation Sans stands in
	}
	if (!font) {
		if (face == Script::kFaceSans) {
			// Arial: Liberation Sans has its metrics
			Graphics::TTFRenderMode mode = smoothTextMode(_smooth, kGdiArial, size, bold);
			font = Graphics::loadTTFFontFromArchive(bold ? "LiberationSans-Bold.ttf" : "LiberationSans-Regular.ttf", size,
				Graphics::kTTFSizeModeCharacter, 0, 0, mode);
		} else {
			// Courier New: Liberation Mono has its metrics
			Graphics::TTFRenderMode mode = smoothTextMode(_smooth, kGdiCourierNew, size, bold);
			font = Graphics::loadTTFFontFromArchive(bold ? "LiberationMono-Bold.ttf" : "LiberationMono-Regular.ttf", size,
				Graphics::kTTFSizeModeCharacter, 0, 0, mode);
		}
	}
#endif
	_itemFonts[key] = font;
	return font;
}

int Interface::measureItemText(const Common::U32String &text, int size, bool bold, int face) const {
	Graphics::Font *font = getItemFont(size, bold, face);
	return font ? font->getStringWidth(text) : -1;
}

void Interface::drawItemText(Graphics::Surface &dst, const Item &item) const {
	// Item text (the phone's display 0x4d6250, the PDA's texts 0x4be2c0): laid out by the
	// script, drawn from the item's top left, a line per line height, clipped to the item.
	// A shadow is the same in black, 1 px right and down, drawn first.
	const Script::ItemText &text = item.text;
	Graphics::Font *font = getItemFont(text.size, text.bold, text.face);
	if (!font)
		return;
	Common::Rect clip = item.rect;
	clip.clip(Common::Rect(dst.w, dst.h));
	if (clip.isEmpty())
		return;
	Graphics::Surface area = dst.getSubArea(clip);
	Graphics::TextAlign align = text.align == Script::kAlignCenter ? Graphics::kTextAlignCenter :
		text.align == Script::kAlignRight ? Graphics::kTextAlignRight : Graphics::kTextAlignLeft;
	uint32 colors[2] = { dst.format.RGBToColor(0, 0, 0),
		dst.format.RGBToColor((text.color >> 16) & 0xff, (text.color >> 8) & 0xff, text.color & 0xff) };
	// GDI puts the baseline 15 px (ZonkersHand's ascent at 14) below the line top; FreeType's ascent differs
	static const int kHandAscent = 15;
	int dy = text.face == Script::kFaceHand ? kHandAscent - font->getFontAscent() : 0;
	for (int pass = text.shadow ? 0 : 1; pass < 2; pass++) {
		int offset = pass == 0 ? 1 : 0;
		for (uint i = text.firstLine; i < text.lines.size(); i++) {
			int y = (int)(i - text.firstLine) * text.lineHeight;
			if (y >= item.rect.height())
				break;
			font->drawString(&area, text.lines[i], item.rect.left - clip.left + offset,
				item.rect.top - clip.top + y + offset + dy, item.rect.width(), colors[pass], align);
		}
	}
}

void Interface::drawRolloverText(Graphics::Surface &dst, const Common::Array<Icon> &icons, const Graphics::Font *font, int ascent) const {
	if (!_rolloverText || !font || isModal())
		return;
	for (uint i = 0; i < icons.size(); i++) {
		const Icon &icon = icons[i];
		if (icon.text.empty() || !icon.rect.contains(_mouse))
			continue;
		// White Arial; GDI's ascent is 9 at 9 px em and 12 at 12 px, FreeType's may differ
		// (docs/subsystems/evidence-kit.md, "Rollover text style")
		int w = font->getStringWidth(icon.text);
		int x = CLIP<int>((icon.rect.left + icon.rect.right - w) / 2, kTextMargin, kScreenWidth - w);
		int y = icon.rect.bottom + kTextGap + ascent - font->getFontAscent();
		font->drawString(&dst, icon.text, x, y, w, dst.format.RGBToColor(255, 255, 255));
	}
}

} // End of namespace XFiles
