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
#include "common/config-manager.h"
#include "common/events.h"
#include "common/formats/winexe.h"
#include "common/list.h"
#include "common/system.h"
#include "common/tokenizer.h"
#include "common/translation.h"
#include "engines/util.h"
#include "graphics/pixelformat.h"
#include "gui/message.h"

#include "xfiles/xfiles.h"
#include "xfiles/debug/agent.h"
#include "xfiles/debug/console.h"
#include "xfiles/media/movie.h"
#include "xfiles/media/pictures.h"
#include "xfiles/parse.h"
#include "xfiles/script/script.h"
#include "xfiles/script/vcdata.h"
#include "xfiles/ui/view_band.h"

namespace XFiles {

XFilesEngine *g_engine;

XFilesEngine::XFilesEngine(OSystem *syst, const ADGameDescription *gameDesc) : Engine(syst),
	_gameDescription(gameDesc),
	_randomSource("xfiles"),
	_data(nullptr),
	_script(nullptr),
	_menuX(nullptr),
	_menuEntries(nullptr),
	_menuClick(nullptr),
	_menuLoop(nullptr),
	_menuLoopSound(nullptr),
	_menuTop(nullptr),
	_nightVisionMask(nullptr),
	_binocularMask(nullptr),
	_binocularScaled(nullptr),
	_binocularScaledBeam(0),
	_flashlightMask(nullptr),
	_flashlightScaled(nullptr),
	_flashlightScaledKey(0),
	_bandTintOn(false),
	_bandTintTool(0),
	_viewfinder(nullptr),
	_counterFont(nullptr),
	_counterFontOwned(false),
	_menuReturn(nullptr),
	_menuIntroDone(false),
	_menuFading(false),
	_menuIntroPlay(false),
	_menuHelpEnd(5000),
	_menuHelpPlaying(false),
	_menuTopHot(false),
	_menuOpen(false),
	_menuLayout(false),
	_menuReopen(false),
	_paused(false),
	_pauseDepth(0),
	_pauseStart(0),
	_pausedTotal(0),
	_video(nullptr),
	_videoStarted(0),
	_viewId(0),
	_hotMovie(nullptr),
	_shots(0),
	_shotDue(0),
	_shotId(0),
	_shotView(0),
	_shotBox(false),
	_agent(false),
	_agentChannel(nullptr),
	_agentPhase(kAgentStart),
	_agentHeld(false),
	_agentId(0),
	_agentStart(0),
	_agentMs(-1),
	_agentSettledSince(0),
	_agentSettleMs(500),
	_agentMaxMs(120000),
	_agentSeed(0),
	_agentSeq(0),
	_agentSkipVideos(false),
	_nextStep(0),
	_waitVideo(0),
	_delayUntil(0),
	_waitTimer(-1),
	_dialogBoxView(0),
	_textsDll(nullptr),
	_texts(nullptr),
	_interface(nullptr),
	_cursors(nullptr),
	_dragIdea(0),
	_viewHover(0),
	_dragMoved(false),
	_timersPaused(false),
	_fastForwardClick(false),
	_movieCursor(false),
	_whiteHold(false),
	_barRevealed(false),
	_barRevealEnd(0),
	_sound(_discFiles) {
	g_engine = this;
	addHooks();
	_loadedSave = false;
	_checkpointNew = false;
	_gameEnded = false;
	_stepAnswer = -1;
	_pendingClipTime = -1;
	_pendingClip = 0;
	memset(_uberVariables, 0, sizeof(_uberVariables));
	_hover.kind = Interface::kHitNone;
	_hover.id = 0;
}

XFilesEngine::~XFilesEngine() {
	delete _agentChannel;
	_sound.clear();
	closeMenu();
	closeView();
	delete _interface;
	delete _cursors;
	delete _video;
	delete _viewfinder;
	delete _nightVisionMask;
	delete _binocularMask;
	delete _flashlightMask;
	if (_flashlightScaled) {
		_flashlightScaled->free();
		delete _flashlightScaled;
	}
	if (_binocularScaled) {
		_binocularScaled->free();
		delete _binocularScaled;
	}
	for (uint i = 0; i < _photoPictures.size(); i++) {
		if (_photoPictures[i].surface) {
			_photoPictures[i].surface->free();
			delete _photoPictures[i].surface;
		}
	}
	if (_counterFontOwned)
		delete _counterFont;
	delete _texts;
	delete _textsDll;
	delete _script;
	delete _data;
	_bandPass.free();
	_bandPrev.free();
	_bandScaled.free();
	_bandUntinted.free();
	_screen.free();
	g_engine = nullptr;
}

bool XFilesEngine::loadDatabases(bool fromSave) {
	// The databases are on disc 0: in the game directory or in cd1/MININST
	Common::SeekableReadStream *hdb = _discFiles.openFile(0, "XFiles.hdb");
	if (!hdb)
		return false;
	Common::SeekableReadStream *gam = nullptr;
	// xfiles_save names an original .X save: it takes the place of XFiles.gam
	// (it is a copy of it) and the game continues from it
	Common::Path savePath = fromSave ? ConfMan.getPath("xfiles_save") : Common::Path();
	Common::SeekableReadStream *saveStream = nullptr;
	if (!savePath.empty()) {
		saveStream = Common::FSNode(savePath).createReadStream();
		if (!saveStream) {
			warning("Cannot open the save %s", savePath.toString().c_str());
			delete hdb;
			return false;
		}
	} else {
		gam = _discFiles.openFile(0, "XFiles.gam");
		if (!gam) {
			delete hdb;
			return false;
		}
	}
	_data = new VCData();
	bool loaded = _data->load(*hdb, saveStream ? *saveStream : *gam);
	delete saveStream;
	delete gam;
	delete hdb;
	if (!loaded)
		return false;
	_loadedSave = !savePath.empty() && _data->getSave(_save);
	if (!savePath.empty() && !_loadedSave) {
		warning("%s is not a save", savePath.toString().c_str());
		return false;
	}
	if (_loadedSave) {
		// The .X is a copy of a .gam: another database build's variables, flags and object IDs do not fit this .hdb
		// (the file has no VCTitle, so its build is the one of its XFilesDbVersion)
		VCTitle title;
		if (_data->getTitle(title) && _data->getGamBuild() != title.build) {
			warning("%s is a save of database build %d, this game is build %d", savePath.toString().c_str(), _data->getGamBuild(), title.build);
			return false;
		}
	}
	debugC(1, kDebugDatabase, "Loaded %u classes from XFiles.hdb, %u from XFiles.gam",
		_data->getHdb().getClasses().size(), _data->getGam().getClasses().size());
	return true;
}

Common::Error XFilesEngine::run() {
	_discFiles.init(Common::FSNode(ConfMan.getPath("path")));
	if (!loadDatabases(true))
		return Common::Error(Common::kReadingFailed, "XFiles.hdb / XFiles.gam");

	// A scripted run's registry is fixed (B-207): the setting xfiles_prefs, not the player's settings. It is read
	// here because Auto Set Depth picks the screen format
	_agentDir = ConfMan.getPath("xfiles_agent");
	_agent = !_agentDir.empty();
	if (!ConfMan.get("xfiles_steps").empty() || _agent)
		_preferences.setScripted(ConfMan.get("xfiles_prefs"));
	_preferences.setTouchDefaults(g_system->hasFeature(OSystem::kFeatureTouchscreen));
	// The exe draws at the screen depth: 32 bits in its Quality configuration, 16 with Auto Set Depth L. ScummVM has
	// no desktop depth to keep, so H, N and A take the best depth the backend offers (B-217). The list overload of
	// initGraphics takes the backend's first format that the list holds, so the order here would not count: the
	// preferred format the backend lists is picked here. The OpenGL backend lists ARGB8888 but no XRGB8888
	Common::List<Graphics::PixelFormat> wanted;
	if (!_preferences.wantsReducedDepth()) {
		wanted.push_back(Graphics::PixelFormat(4, 8, 8, 8, 0, 16, 8, 0, 0));
		wanted.push_back(Graphics::PixelFormat::createFormatARGB32());
	}
	wanted.push_back(Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0));
	const Common::List<Graphics::PixelFormat> supported = g_system->getSupportedFormats();
	Graphics::PixelFormat format = wanted.back();
	for (const auto &candidate : wanted) {
		if (Common::find(supported.begin(), supported.end(), candidate) != supported.end()) {
			format = candidate;
			break;
		}
	}
	applyWidescreen(&format);
	_screen.create(kScreenWidth, kScreenHeight, g_system->getScreenFormat());
	setDebugger(new Console());

	_cursors = new Cursors(*_data, _discFiles);
	_cursors->init(_screen.format);
	_captions.loadFonts();
	_interface = new Interface(*_data, _discFiles);
	_interface->setFormat(_screen.format);
	if (!_dialogBox.load(*_data, _discFiles, _screen.format))
		warning("Cannot load the dialog box pictures from x.pff");
	// The language DLL with the topic texts (the exe loads it with LoadLibrary)
	_textsDll = _discFiles.openFile(0, "XFilesT.dll");
	if (!_textsDll)
		_textsDll = _discFiles.openFile(1, "XFilesT.dll");
	if (_textsDll)
		_texts = Common::WinResources::createFromEXE(_textsDll);
	if (!_texts)
		warning("Cannot load XFilesT.dll; topics show their authoring names");
	_interface->init(_texts);
	_headCredits.load(_discFiles);
	_subliminal.load(_discFiles);

	_shotsDir = ConfMan.getPath("xfiles_shots");
	_steps = Common::StringTokenizer(ConfMan.get("xfiles_steps")).split();
	if (isScripted()) {
		_mouse = Common::Point(320, 240); // tools/ref/run.ps1 Start-Game: move 320 240
		// xfiles_mouse=X,Y: another start point (the triage engine check uses -1,-1, under no item)
		Common::String start = ConfMan.get("xfiles_mouse");
		int32 x = 0, y = 0;
		const char *comma = start.empty() ? nullptr : parseInt(start.c_str(), x);
		if (comma && *comma == ',' && parseInt(comma + 1, y))
			_mouse = Common::Point(x, y);
	}
	if (_agent) {
		_mouse = Common::Point(320, 240);
		_agentChannel = new AgentChannel();
		if (!_agentChannel->open(_agentDir)) {
			warning("Cannot open the agent channel in %s", _agentDir.toString().c_str());
			delete _agentChannel;
			_agentChannel = nullptr;
			_agent = false;
		}
	}
	syncSoundSettings();
	_fastForward = Common::StringTokenizer(ConfMan.get("xfiles_fastforward")).split();
	warnMissingDiscs();

	_video = new Movie();
	// -x / --save-slot: load that save before the intro, and skip the intro and the menu
	int saveSlot = ConfMan.getInt("save_slot");
	if (saveSlot >= 0) {
		Common::Error status = loadGameState(saveSlot);
		if (status.getCode() != Common::kNoError)
			warning("Cannot load save slot %d: %s", saveSlot, status.getDesc().c_str());
	}
	// A step list starts the game at once, without the intro and the menu. The exe has shown the menu's fade-in by
	// then, so the X corner opens the still menu (g_menuIntroDone)
	bool play;
	if (_pendingLoad.valid || isScripted() || !_fastForward.empty() || _loadedSave) {
		_menuIntroDone = true;
		play = true;
	} else {
		play = playIntro() && runMenu();
	}
	// EndGame without a Try again takes the game down to the start-up menu (B-176); a scripted run has nobody there
	while (play && !shouldQuit()) {
		_gameEnded = false;
		runGame();
		play = _gameEnded && !isScripted() && !shouldQuit() && runMenu();
	}
	return Common::kNoError;
}

// -- Screen and input ---------------------------------------------------------

void XFilesEngine::endPress() {
	_dragIdea = 0;
	if (_script)
		_script->release();
}

void XFilesEngine::dropInput() {
	Common::Event event;
	while (g_system->getEventManager()->pollEvent(event)) {
		if (event.type == Common::EVENT_LBUTTONUP && !isScripted())
			endPress();
	}
}

bool XFilesEngine::isInputHeld() const {
	// 0x4cb440(held, 0), 0x4cb520: a draw loop until the shot has ended. Not under the menu (its frames do not end
	// the shot) nor during the Pause Game (a click ends it)
	return _sound.hasFollowUp() && !_menuOpen && !_scenePaused;
}

XFilesEngine::Input XFilesEngine::pollInput() {
	Input input;
	input.click = false;
	input.skip = false;
	input.escape = false;
	input.hint = false;
	input.rightClick = false;
	input.release = false;
	input.pauseKey = false;
	input.endPause = false;
	input.wheel = 0;
	input.arrow = -1;
	Common::Event event;
	while (g_system->getEventManager()->pollEvent(event)) {
		// The widescreen canvas has black sides: canvas x to screen x (clamped to the 640 columns)
		Common::Point canvasMouse = event.mouse;
		event.mouse = toScreen(canvasMouse);
		// The button-up and the mouse still count; quit, the debugger and the global menu are not seen here
		if (isInputHeld() && (event.type == Common::EVENT_LBUTTONDOWN || event.type == Common::EVENT_RBUTTONDOWN ||
							  event.type == Common::EVENT_WHEELUP || event.type == Common::EVENT_WHEELDOWN ||
							  event.type == Common::EVENT_CUSTOM_ENGINE_ACTION_START || event.type == Common::EVENT_KEYDOWN))
			continue;
		if (event.type == Common::EVENT_LBUTTONDOWN && !isScripted()) {
			// The click that ends the Pause Game does nothing else
			if (_scenePaused) {
				input.endPause = true;
			} else {
				input.click = true;
				input.pos = event.mouse;
			}
		} else if (event.type == Common::EVENT_LBUTTONUP && !isScripted()) {
			input.release = true;
			input.releasePos = event.mouse;
		} else if (event.type == Common::EVENT_MOUSEMOVE && !isScripted()) {
			// A step list (xfiles_steps) keeps the mouse where a reference
			// run puts it, whatever the real mouse does
			_mouse = event.mouse;
			_canvasMouse = canvasMouse;
			_canvasMouseScreen = _mouse;
			if (_dragIdea && (ABS(_mouse.x - _dragStart.x) > 3 || ABS(_mouse.y - _dragStart.y) > 3))
				_dragMoved = true;
		} else if ((event.type == Common::EVENT_WHEELUP || event.type == Common::EVENT_WHEELDOWN) && !isScripted()) {
			input.wheel += event.type == Common::EVENT_WHEELUP ? -1 : 1;
			input.wheelPos = event.mouse;
		} else if (event.type == Common::EVENT_RBUTTONDOWN) {
			// A right-click is a Mouse Double-Click on the object under the mouse; a video takes it as a skip
			input.rightClick = !isScripted();
			input.rightPos = event.mouse;
		} else if (event.type == Common::EVENT_CUSTOM_ENGINE_ACTION_START && event.customType == kActionEscape && !isScripted()) {
			// A step list has its own `escape` step
			if (_scenePaused) {
				input.endPause = true;
			} else {
				input.escape = true;
			}
		} else if (event.type == Common::EVENT_CUSTOM_ENGINE_ACTION_START && event.customType == kActionHint && !isScripted()) {
			if (_scenePaused) {
				input.endPause = true;
			} else {
				input.hint = true;
			}
		} else if (event.type == Common::EVENT_CUSTOM_ENGINE_ACTION_START && event.customType >= kActionLeft &&
				   event.customType <= kActionDown && !isScripted()) {
			if (_scenePaused)
				input.endPause = true;
			else
				input.arrow = event.customType - kActionLeft;
		} else if (event.type == Common::EVENT_KEYDOWN && _script && !isScripted()) {
			if ((event.kbd.flags & Common::KBD_ALT) && event.kbd.keycode == Common::KEYCODE_p) {
				input.pauseKey = true;
				continue;
			}
			// Any key-down ends the Pause Game (0x458280); only a character still reaches the script
			if (_scenePaused)
				input.endPause = true;
			uint key = getKeyValue(event.kbd);
			if (key)
				_script->keyPress(key);
		}
	}
	return input;
}

uint XFilesEngine::getKeyValue(const Common::KeyState &kbd) {
	// The exe posts a Key Press for the key-down of Backspace, Tab, Return and Delete (virtual-key codes), and
	// otherwise for the character of WM_CHAR (docs/subsystems/computers.md, "Text entry")
	switch (kbd.keycode) {
	case Common::KEYCODE_BACKSPACE:
		return 0x08;
	case Common::KEYCODE_TAB:
		return 0x09;
	case Common::KEYCODE_RETURN:
	case Common::KEYCODE_KP_ENTER:
		return 0x0d;
	case Common::KEYCODE_DELETE:
		return 0x2e;
	default:
		break;
	}
	if (kbd.ascii >= 0x20 && kbd.ascii < 0x7f)
		return kbd.ascii;
	// Latin-1 equals Windows-1252 here; the English editor refuses these (computers.md, "Text entry in the newer exe")
	if (kbd.ascii >= 0xa0 && kbd.ascii <= 0xff)
		return kbd.ascii;
	// The numpad without an ascii value
	if (kbd.keycode >= Common::KEYCODE_KP0 && kbd.keycode <= Common::KEYCODE_KP9)
		return '0' + (kbd.keycode - Common::KEYCODE_KP0);
	if (kbd.keycode == Common::KEYCODE_KP_MINUS)
		return '-';
	return 0;
}

Common::Point XFilesEngine::toScreen(const Common::Point &canvas) const {
	if (_bandZoomed)
		return _wide.toScreen(canvas);
	// The black sides act as the screen edge
	return Common::Point(CLIP<int16>(canvas.x - _wideDx, 0, kScreenWidth - 1), CLIP<int16>(canvas.y, 0, kScreenHeight - 1));
}

Common::Point XFilesEngine::toCanvas(const Common::Point &screen) const {
	if (_bandZoomed)
		return _wide.toCanvas(screen);
	return Common::Point(screen.x + _wideDx, screen.y);
}

// Surface::scale(..., true) (scaleBlitBilinear: the same tables and the same truncation) for 32 bit formats with 8 bit
// channels, written straight into the destination (B-369). The generic version unpacks every pixel through
// colorToARGB. Here a channel's lerp ((d * e >> 16) + a) is (a * (65536 - e) + b * e) >> 16, done for two channels at once
// in the 32 bit lanes of a uint64: first along the rows (each source row once), then between two rows.
static inline uint64 spreadEven(uint32 c) { return (c & 0xff) | ((uint64)(c & 0xff0000) << 16); }
static inline uint64 lerp2(uint64 a, uint64 b, uint32 e) {
	return ((a * (65536 - e) + b * e) >> 16) & UINT64_C(0x000000ff000000ff);
}

static bool scaleBilinear32(Graphics::Surface &dst, int dx, int dy, int dw, int dh, const Graphics::Surface &src) {
	const Graphics::PixelFormat &fmt = src.format;
	if (fmt.bytesPerPixel != 4 || fmt.rBits() != 8 || fmt.gBits() != 8 || fmt.bBits() != 8 || (fmt.aBits() && fmt.aBits() != 8))
		return false;
	const int spixelw = src.w - 1, spixelh = src.h - 1;
	const int sx = (int)(65536.0f * (float)spixelw / (float)(dw - 1));
	const int sy = (int)(65536.0f * (float)spixelh / (float)(dh - 1));
	const int ssx = (src.w << 16) - 1, ssy = (src.h << 16) - 1;
	Common::Array<int> sax(dw + 1), say(dh + 1);
	int cs = 0;
	for (int x = 0; x <= dw; x++) {
		sax[x] = cs;
		cs = MIN(cs + sx, ssx);
	}
	cs = 0;
	for (int y = 0; y <= dh; y++) {
		say[y] = cs;
		cs = MIN(cs + sy, ssy);
	}
	uint32 keep = 0xff << fmt.rShift | 0xff << fmt.gShift | 0xff << fmt.bShift;
	if (fmt.aBits())
		keep |= 0xffu << fmt.aShift;
	// The horizontal pass of two source rows, as even and odd byte lanes
	Common::Array<uint64> even[2], odd[2];
	int rowOf[2] = {-1, -1};
	for (int i = 0; i < 2; i++) {
		even[i].resize(dw);
		odd[i].resize(dw);
	}
	for (int y = 0; y < dh; y++) {
		const uint32 ey = say[y] & 0xffff;
		const int cy = say[y] >> 16;
		const int rows[2] = {cy, cy < spixelh ? cy + 1 : cy};
		int use[2];
		for (int k = 0; k < 2; k++) {
			int slot = rowOf[0] == rows[k] ? 0 : (rowOf[1] == rows[k] ? 1 : -1);
			if (slot < 0) {
				// Reuse the slot the other row of this frame does not hold
				slot = rowOf[0] == rows[1 - k] ? 1 : 0;
				rowOf[slot] = rows[k];
				const uint32 *sp = (const uint32 *)src.getBasePtr(0, rows[k]);
				uint64 *he = &even[slot][0], *ho = &odd[slot][0];
				for (int x = 0; x < dw; x++) {
					const uint32 ex = sax[x] & 0xffff;
					const int cx = sax[x] >> 16;
					const uint32 c0 = sp[cx], c1 = sp[cx < spixelw ? cx + 1 : cx];
					he[x] = lerp2(spreadEven(c0), spreadEven(c1), ex);
					ho[x] = lerp2(spreadEven(c0 >> 8), spreadEven(c1 >> 8), ex);
				}
			}
			use[k] = slot;
		}
		const uint64 *e0 = &even[use[0]][0], *e1 = &even[use[1]][0], *o0 = &odd[use[0]][0], *o1 = &odd[use[1]][0];
		uint32 *dp = (uint32 *)dst.getBasePtr(dx, dy + y);
		for (int x = 0; x < dw; x++) {
			const uint64 ve = lerp2(e0[x], e1[x], ey), vo = lerp2(o0[x], o1[x], ey);
			dp[x] = (((uint32)(ve | ve >> 16)) | ((uint32)(vo | vo >> 16)) << 8) & keep;
		}
	}
	return true;
}

void XFilesEngine::captureBandPass() {
	// Zoomed only with no shown layout and no menu; the caller checked the frame is the 600x240 band
	_bandCaptured = false;
	_wide.end();
	if (!_wideDx || _menuOpen || _menuLayout || _interface->hasLayouts())
		return;
	_bandPass.free();
	_bandPass.copyFrom(_screen.getSubArea(Common::Rect(kBandLeft, kBandTop, kBandRight, kBandBottom)));
	_bandCaptured = true;
	_wide.begin(_screen); // the UI pass records each element it draws from here on
}

void XFilesEngine::composeWide(Graphics::Surface &canvas, bool zoomed) {
	// The framed screen at the frame offset; zoomed, the band pass scaled 1.25x (bilinear: it is video) on black, and
	// the UI pass's elements pasted at the places WideLayout gives them (B-354)
	canvas.create(kWideWidth, kScreenHeight, _screen.format);
	if (_whiteHold && !_menuOpen) {
		// AlienBlast's white covers the whole screen, the sides too (B-475)
		canvas.fillRect(Common::Rect(canvas.w, canvas.h), canvas.format.RGBToColor(255, 255, 255));
		return;
	}
	canvas.fillRect(Common::Rect(canvas.w, canvas.h), 0);
	const int bpp = _screen.format.bytesPerPixel;
	if (!zoomed) {
		for (int y = 0; y < _screen.h; y++)
			memcpy(canvas.getBasePtr(_wideDx, y), _screen.getBasePtr(0, y), _screen.w * bpp);
		return;
	}
	// The scaled band is kept: a frame whose band pass equals the last one (a still video frame) reuses it (B-369)
	bool same = _bandPrev.getPixels() && _bandScaled.getPixels() && _bandPrev.w == _bandPass.w && _bandPrev.h == _bandPass.h &&
				_bandPrev.format == _bandPass.format;
	for (int y = 0; same && y < _bandPass.h; y++)
		same = !memcmp(_bandPrev.getBasePtr(0, y), _bandPass.getBasePtr(0, y), _bandPass.w * bpp);
	if (!same) {
		if (!_bandScaled.getPixels() || _bandScaled.format != _bandPass.format) {
			_bandScaled.free();
			_bandScaled.create(kZoomWidth, kZoomHeight, _bandPass.format);
		}
		if (!scaleBilinear32(_bandScaled, 0, 0, kZoomWidth, kZoomHeight, _bandPass)) {
			Graphics::Surface *scaled = _bandPass.scale(kZoomWidth, kZoomHeight, true);
			_bandScaled.copyRectToSurface(*scaled, 0, 0, Common::Rect(kZoomWidth, kZoomHeight));
			scaled->free();
			delete scaled;
		}
		_bandPrev.free();
		_bandPrev.copyFrom(_bandPass);
	}
	for (int y = 0; y < kZoomHeight; y++)
		memcpy(canvas.getBasePtr(kZoomLeft, kZoomTop + y), _bandScaled.getBasePtr(0, y), kZoomWidth * bpp);
	_wide.compose(canvas);
}

void XFilesEngine::present() {
	// The white hold takes the whole canvas also when a shown layout leaves the screen framed
	if (_wideDx && (_bandCaptured || (_whiteHold && !_menuOpen))) {
		if (_bandCaptured)
			_wide.mark(WideLayout::kOther, _screen);
		_wide.end();
		Graphics::Surface canvas;
		composeWide(canvas, true);
		g_system->copyRectToScreen(canvas.getPixels(), canvas.pitch, 0, 0, canvas.w, canvas.h);
		canvas.free();
		_bandZoomed = true;
	} else {
		if (_bandZoomed) {
			g_system->fillScreen(0); // the zoomed band reached into the black sides
			_bandZoomed = false;
		}
		g_system->copyRectToScreen(_screen.getPixels(), _screen.pitch, _wideDx, 0, _screen.w, _screen.h);
	}
	_bandCaptured = false;
	g_system->updateScreen();
	g_system->delayMillis(10);
}

void XFilesEngine::blit(const Graphics::Surface &src, int x, int y) {
	if (!src.getPixels())
		return;
	Common::Rect r(x, y, x + src.w, y + src.h);
	r.clip(Common::Rect(_screen.w, _screen.h));
	if (r.isEmpty())
		return;
	_screen.copyRectToSurface(src, r.left, r.top, Common::Rect(r.left - x, r.top - y, r.right - x, r.bottom - y));
}

bool XFilesEngine::isFullScreen(const Movie &movie) {
	// The exe leaves stills out; no still in the data is this large
	return movie.getWidth() >= kFullVideoWidth && movie.getHeight() >= kFullVideoHeight;
}

Common::Point XFilesEngine::getBandPosition(const Movie &movie) const {
	if (isFullScreen(movie))
		return Common::Point((kScreenWidth - (int)movie.getWidth()) / 2, (kScreenHeight - (int)movie.getHeight()) / 2);
	return Common::Point(kBandLeft + (kBandWidth - (int)movie.getWidth()) / 2, kBandTop + (kBandHeight - (int)movie.getHeight()) / 2);
}

uint32 XFilesEngine::hotKindAt(const Common::Point &pos) const {
	// Kind 29 objects test the point moved by the band origin (HitTestObject 0x519e40, 0x51ad80), before every
	// view object, and the first live one takes the click and the cursor even when nothing happens (B-031)
	if (!_hotMovie || _hotMovie->hasEnded())
		return 0;
	Common::Point band = getBandPosition(*_hotMovie);
	const HotEntry *e = _hot.find(_hotMovie->getTime(), Common::Point(pos.x - band.x, pos.y - band.y));
	return e ? e->kind : 0;
}

bool XFilesEngine::openMovie(Movie &movie, uint32 assetId) {
	VCAsset asset;
	if (!_data->getAsset(assetId, asset)) {
		warning("#%u is not a media asset", assetId);
		return false;
	}
	if (!movie.open(_discFiles, asset))
		return false;
	if (_assetRanges.contains(assetId)) {
		movie.setStart(_assetRanges[assetId].first);
		movie.setEnd(_assetRanges[assetId].second);
	}
	return true;
}

bool XFilesEngine::getTimerLeft(uint32 id, uint32 &leftMs) {
	const Common::HashMap<uint, Script::Timer> &timers = _script->getTimers();
	if (!timers.contains(id))
		return false;
	const Script::Timer &timer = timers[id];
	if (!_timerStates.contains(id) || _timerStates[id].serial != timer.serial) {
		// started, not yet counted by updateTimers
		uint32 elapsed = gameMillis() - timer.started;
		leftMs = elapsed < timer.ms ? timer.ms - elapsed : 0;
		return true;
	}
	const TimerState &state = _timerStates[id];
	uint32 elapsed = state.paused ? 0 : gameMillis() - state.started;
	leftMs = elapsed < state.ms ? state.ms - elapsed : 0;
	return true;
}

void XFilesEngine::setAssetRange(uint32 asset, uint32 startMs, uint32 endMs) {
	_assetRanges[asset] = Common::Pair<uint32, uint32>(startMs, endMs);
}

// -- Pause and the game clock -------------------------------------------------

uint32 XFilesEngine::gameMillis() const {
	return (_paused ? _pauseStart : g_system->getMillis()) - _pausedTotal;
}

void XFilesEngine::setScenePause(bool on) {
	// Alt+P (0x46c390 'P', ScenePause 0x519290): only while the menu is not up and the game runs
	if (on == _scenePaused)
		return;
	if (on && (_menuOpen || _menuLayout || !_script))
		return;
	debugC(1, kDebugScript, "-- pause game %s", on ? "on" : "off");
	if (on) {
		pauseGame(true);
		pauseTimedText(true);
		_script->displayLayout(62952);
	} else {
		if (_script)
			_script->undisplayLayout(62952);
		pauseGame(false);
		pauseTimedText(false);
	}
	_scenePaused = on;
}

void XFilesEngine::pauseGame(bool pause) {
	// Scene_SuspendAll: the timers (Timers_Pause), the scene's objects and
	// the game's timed objects stop, so everything goes on where it was. The menu and
	// the GMM (pauseEngineIntern) can both ask: the game runs again when
	// the last one resumes
	if (pause) {
		if (_pauseDepth++ > 0)
			return;
	} else {
		if (_pauseDepth == 0 || --_pauseDepth > 0)
			return;
	}
	if (pause) {
		_pauseStart = g_system->getMillis();
	} else {
		uint32 paused = g_system->getMillis() - _pauseStart;
		_pausedTotal += paused;
		debugC(1, kDebugScript, "-- game resumed after %u ms", paused);
	}
	_paused = pause;
	if (_video)
		_video->pause(pause);
	for (uint i = 0; i < _layers.size(); i++) {
		if (!_viewPaused) // a clip the layout holds stays stopped
			_layers[i]->pause(pause);
	}
	_sound.pause(pause);
}

void XFilesEngine::pauseEngineIntern(bool pause) {
	Engine::pauseEngineIntern(pause);
	if (pause)
		debugC(1, kDebugScript, "-- game paused by ScummVM");
	// Before a game runs there is nothing to pause
	pauseGame(pause);
}

// -- The game -----------------------------------------------------------------

void XFilesEngine::createScript() {
	_script = new Script(*_data);
	_preferences.setScript(_script);
	_script->setHooks(this);
	discChanged(_script->getDisc()); // a new Script is on disc 1 again
	_script->setOncePerProcess(&_onceFlags);
	_sound.attach(_data, _script);
	_script->setTexts(_texts);
	_script->setRandomSeed(_randomSource.getRandomNumber(0xFFFFFFFF));
	if (_agentSeed) {
		_script->setFixedSeeds(_agentSeed);
		_script->setRandomSeed(_agentSeed);
	}
}

void XFilesEngine::startNewGame() {
	// A new game starts from XFiles.gam, which allows the head credits
	// (XFiles.exe Game_Start 0x48cd70)
	_headCredits.setEnabled(true);
	flushPendingIcons();
	// No commit yet: Try again restarts from XFiles.gam
	_checkpointNew = true;
	_checkpoint = PendingLoad();
	_hintAsked = false;
	_script->start();
}

void XFilesEngine::restoreGame(const VCSave &save) {
	flushPendingIcons();
	_script->restore(save);
	// The view's clip plays from the saved time (0x51d200), the head
	// credits roll again if they were rolling, from the last credit
	// shown (0x4a80a0); the dialog box that was open is created again
	if (save.clip) {
		_pendingClipTime = save.clipTime;
		_pendingClip = save.clip;
	}
	if (save.credits != -1) {
		_headCredits.setEnabled(true);
		_headCredits.roll(gameMillis(), getPreference(kPrefSkipIntro), save.credits);
	}
	VCCharView boxView;
	if (save.dialogBox && _data->getCharView(save.dialogBox, boxView))
		openDialogBox(boxView);
}

void XFilesEngine::runGame() {
	if (_pendingLoad.valid) {
		// A save chosen before the game (the start-up menu, save_slot)
		applyPendingLoad();
		if (!_script)
			return;
	} else {
		createScript();
		if (!readyForStart(_loadedSave ? _save.disc : 1))
			return;
		if (_loadedSave)
			restoreGame(_save);
		else
			startNewGame();
	}
	// Fast-forward (xfiles_fastforward): the steps run in the script alone,
	// as vc_sim.py runs them, so nothing plays and no time passes; the
	// game goes on from where they end
	const uint cardStarts = _captions.cardStarts();
	for (uint i = 0; i < _fastForward.size(); i++) {
		// A Yes to "Try again?" restarts from the checkpoint, as handleEndGame does (the step alone only clears the question)
		bool again = _fastForward[i] == "answer:yes" && _script->isEndGamePending() && _script->getEndGameValue() != 0 &&
					 getPreference(kPrefAutoRewind);
		_script->step(_fastForward[i]);
		if (_pendingLoad.valid)
			break; // a cancelled travel: the other steps belong to the trip
		if (_fastForward[i].hasPrefix("dead:"))
			fastForwardDeadClick(_fastForward[i]);
		if (again) {
			debugC(1, kDebugScript, "-- end game: try again");
			if (_checkpoint.valid) {
				_pendingLoad = _checkpoint;
				applyPendingLoad();
			} else {
				restartGame();
			}
			if (!_script)
				return;
		}
	}
	_fastForward.clear();
	// A location card started by a skipped step is gone: no time passed (one from before them stays)
	if (_captions.cardStarts() != cardStarts)
		_captions.reset();
	// A clip whose end step was skipped is no longer playing in the script
	_sound.dropEndedClips();
	while (!shouldQuit()) {
		// A load queued by loadGameStream (from the global main menu, from the
		// steps) runs here, between two frames
		if (_pendingLoad.valid)
			applyPendingLoad();
		if (!_script)
			return;
		if (_script->isEndGamePending() && handleEndGame()) {
			if (_gameEnded || !_script)
				return;
			continue;
		}
		Input input = pollInput();
		if (input.pauseKey)
			setScenePause(!_scenePaused);
		else if (input.endPause)
			setScenePause(false);
		if (_menuReopen)
			reopenMenu();
		// Escape opens the menu, also during a video (as the X corner)
		if (input.escape)
			escapeKey();
		if (_menuOpen) {
			runMenuFrame(input);
			continue;
		}
		// The Options and Help layouts have no hints; a hint asked while a script runs waits for its end
		if (input.hint && !_menuLayout)
			_hintAsked = true;
		if (_hintAsked && !_script->isBusy() && _script->isViewActive())
			showHint();
		updateTimers();
		_sound.update(getPreference(kPref3DSound));
		_captions.update(gameMillis());
		{
			// The credit on screen goes when a video plays, the dialog box is open or a layout activated
			// (0x42b272); a credit due is held back by any layout but the Letter (0x442b50)
			bool canKeep = _script->getVideoQueue().empty() && !_dialogBox.isOpen() && !_interface->pausesView();
			_headCredits.update(gameMillis(), canKeep && !_interface->showsLayoutOtherThan(57082), canKeep);
		}
		// Screen +0x950 (B-010, 0x433e20): sticky. A queued clip's start recomputes it (0x510c30; a still gives 1); a view, the
		// location card, a head credit, interface items, a tool or the open kit set it (show events)
		{
			const Common::Array<uint32> &queue = _script->getVideoQueue();
			uint32 clip = queue.empty() ? 0 : queue[0];
			int tool = _script->heldToolType();
			bool shown = _captions.hasCard() || _headCredits.isShown() || _interface->showsLayoutOtherThan(57082) ||
						 (tool >= 1 && tool <= 4) || (_interface->isKitOpen() && _script->getKitIcons().size() >= 2);
			if (!clip)
				_compose = true; // the view is shown or resumed
			else if (clip != _composeClip) {
				// 0x488240 -> 0x433e20(screen, 0) at the clip's start; a still sets no sound +0x50 and the view stays
				// unsuspended, so 0x510c30 gives 1 (B-333)
				_compose = shown || isStillVideo(clip);
				debugC(1, kDebugScript, "-- compose %d at %u (clip %u)", _compose, gameMillis(), clip);
			} else if (shown)
				_compose = true; // a show event during the clip
			_composeClip = clip;
		}
		_subliminal.update(gameMillis(), *_script, getUberVariable(0), getUberVariable(1), getUberVariable(2), _compose);
		if (_navBeepPending && _script->getVideoQueue().empty()) {
			_navBeepPending = false;
			playNavBeep();
		}
		bool still = !_script->getVideoQueue().empty() && isStillVideo(_script->getVideoQueue()[0]);
		bool movie = !_script->getVideoQueue().empty() && !still;
		_movieCursor = movie || still;
		if (movie)
			_whiteHold = false;
		// Before the frame's clicks: the difficulty may have changed in the menu
		if (_hotMovie)
			_hot.update(_hotMovie->getTime(), _script->getPreferenceValue(kPrefActionSceneDifficulty));
		if (movie)
			runMovieFrame(input);
		else
			runViewFrame(input, still);
		// Options or Help was left in this frame: what was drawn is the bare game view. The layout stays on
		// screen until the menu is up
		if (_menuReopen)
			continue;
		present();
		updateShots();
		runSteps();
	}
}

void XFilesEngine::runMenuFrame(const Input &input) {
	updateMenu();
	hoverMenu(_mouse);
	if (input.click)
		menuChoice(clickMenu(input.pos));
	if (!_script)
		return; // New without disc 1: the game is down to the start-up menu
	if (input.release)
		endPress();
	if (_menuOpen) {
		_cursors->show(0);
		_cursors->update(getPreference(kPrefTranslucency));
		drawMenu();
	}
	present();
	updateShots();
	runSteps();
}

void XFilesEngine::runMovieFrame(const Input &input) {
	// B-290: a movie does not block the main loop. The X corner opens the menu unless the video's rect holds
	// it (docs/subsystems/main-menu.md), and the camera in hand comes before the video (camera.md). Otherwise a
	// click inside the video's rect goes only to the items, the evidence kit and a live .HOT entry (B-031);
	// outside it the bar's icons and items take it
	// updateDialogBox does not run here: the box a topic or an idea hid picks its tab when it is shown again
	if (!_script->isBoxShown())
		_dialogBox.setShown(false);
	if (input.click) {
		_dialogBox.setShown(false); // not drawn under a movie, so it takes no click; updateDialogBox sets it again
		Common::Rect rect = movieRect();
		Interface::Hit hit = hitInterface(input.pos);
		const bool overVideo = rect.isEmpty() || rect.contains(input.pos);
		if (hit.kind == Interface::kHitNone && (inCameraRect(input.pos) || takesCorner(input.pos))) {
			handleClick(input.pos);
		} else if (overVideo) {
			// Over the video: a layout's items (not those of a layout set as view), the evidence kit's icons, a live
			// .HOT entry
			if (hit.kind == Interface::kHitItem || hit.kind == Interface::kHitEvidence ||
					(_hotMovie == _video && hotKindAt(input.pos)))
				handleClick(input.pos);
		} else if (hit.kind != Interface::kHitNone) {
			handleClick(input.pos);
		}
	}
	// The mouse-up path runs under a movie (0x441480); the idea icon does not play
	if (input.release)
		endPress();
	Input in = input;
	if (in.rightClick) {
		Common::Rect rect = movieRect();
		if (!rect.isEmpty() && rect.contains(in.rightPos)) {
			// The video's sound object takes it (SoundObj_OnSkip 0x44da00), also under a live .HOT entry: the hit
			// test leaves those out for a right press (0x51ad80)
			if (getPreference(kPrefSkipClips))
				in.skip = true;
		} else {
			handleRightClick(in.rightPos);
		}
	}
	bool fullScreen = _video->isOpen() && isFullScreen(*_video);
	if (input.arrow >= 0 && !_whiteHold && !_menuOpen)
		handleArrow(input.arrow);
	if (!_script->getVideoQueue().empty())
		playQueuedVideo(in);
	// A clip that ended in this frame is closed but still on screen
	if (_video->isOpen())
		fullScreen = isFullScreen(*_video);
	// The bar, icon rolls and rollover text run under a movie; the rolls freeze inside the video's rect
	updateInterface(true);
	// The exe never hides the cursor for a movie: the refresh finds the playing video (B-285). A clip that ended or
	// was skipped in this frame is still on screen but has no rect any more: the cursor waits for what the next frame
	// shows, else the view's hand flashes between two clips
	if (_video->isOpen())
		updateCursor();
	// A playing movie: drawView does not run; the bar (open by the mouse, seen in the original 2026-11-09)
	// and the text layers still go over it. A full-screen video hides the inventory and idea icons and leaves
	// the others out of its rect (Screen_PlaySound 0x488240)
	if (!fullScreen)
		_interface->drawBar(_screen, &_wide);
	_captions.drawCard(_screen);
	_wide.mark(WideLayout::kCard, _screen);
	_headCredits.draw(_screen);
	_wide.mark(WideLayout::kCredits, _screen);
	_subliminal.draw(_screen);
	_wide.mark(WideLayout::kSubliminal, _screen);
	// A layout stays shown into a picture video: its items (key 0x7ff10 and below) are over the view group that
	// holds the video, and the PlayAssetAt clips (layer 0x16) over everything (screen-composition.md). A shown
	// layout also keeps the band unzoomed (captureBandPass)
	_interface->drawItems(_screen);
	_sound.drawClips(_screen, true);
}

void XFilesEngine::runViewFrame(Input input, bool still) {
	// A shown still is the sound object of a video: it takes the band's clicks, rolls and cursor for its 3 s
	// (asset-play.md, B-453)
	bool stillShown = false;
	if (still) {
		updateQueuedStill();
		stillShown = _video->isOpen() && !_script->getVideoQueue().empty();
	}
	else if (_video->isOpen()) {
		releaseVideoHot();
		_video->close(); // Stopped by the script
	}
	syncView();
	updateInterface(stillShown);
	updateViewPause();
	updateDialogBox();
	const bool up = input.release;
	if (_whiteHold) {
		// 59824 plays with the script and the input held in the exe (movie.start wait=1): only the X corner
		// answers a click until its end starts the death clip (B-288, B-393)
		input.click = input.click && takesCorner(input.pos);
		input.rightClick = false;
		input.release = false;
	}
	if (input.click)
		handleClick(input.pos);
	if (input.rightClick)
		handleRightClick(input.rightPos);
	// The button-up comes after the frame's click: down and up in one poll leave nothing held
	if (input.release)
		handleRelease(input.releasePos);
	if (up)
		endPress(); // also when the white hold dropped the up
	if (input.wheel)
		handleWheel(input.wheelPos, input.wheel);
	if (input.arrow >= 0 && !_whiteHold && !_menuOpen)
		handleArrow(input.arrow);
	// A clip queued but not open yet starts in the next frame and takes the cursor then (after a still, a click)
	if (_script->getVideoQueue().empty() || _video->isOpen())
		updateCursor();
	drawView();
	if (_whiteHold)
		_screen.fillRect(Common::Rect(_screen.w, _screen.h), _screen.format.RGBToColor(255, 255, 255));
}

void XFilesEngine::restartGame() {
	// New from the menu
	debugC(1, kDebugScript, "-- new game");
	if (!readyForStart(1))
		return;
	if (!teardownGame())
		return;
	createScript();
	startNewGame();
}

bool XFilesEngine::askForDisc(uint disc) {
	if (disc < 1 || disc > 7 || _discFiles.hasDisc(disc))
		return true;
	if (isScripted() || !_fastForward.empty()) {
		// Nobody to answer. xfiles_missing_disc=cancel takes Cancel, to test that path
		const bool cancel = ConfMan.get("xfiles_missing_disc") == "cancel";
		warning("Disc %u is missing: %s", disc, cancel ? "cancel" : "going on without it");
		return !cancel;
	}
	while (!shouldQuit()) {
		GUI::MessageDialog question(Common::U32String::format(
										_("The files of CD %u are missing. Copy the disc into the folder cd%u of the game directory, then try again."),
										disc, disc),
									_("Try again"), _("Cancel"));
		if (runDialog(question) != GUI::kMessageOK)
			break;
		_discFiles.rescan();
		if (_discFiles.hasDisc(disc))
			return true;
	}
	warning("Disc %u is missing: cancel", disc);
	return false;
}

bool XFilesEngine::discReady(uint disc) {
	if (askForDisc(disc))
		return true;
	// Cancel (0x493090, 3): the game restarts from the snapshot at the old position, at the top of the next frame
	if (!_pendingLoad.valid)
		_pendingLoad = _checkpoint;
	return false;
}

bool XFilesEngine::readyForStart(uint disc) {
	if (askForDisc(disc))
		return true;
	if (teardownGame())
		_gameEnded = true; // back to the start-up menu
	return false;
}

void XFilesEngine::warnMissingDiscs() {
	Common::String missing;
	for (uint i = 1; i <= 7; i++) {
		if (!_discFiles.hasDisc(i))
			missing += Common::String::format(missing.empty() ? "%u" : ", %u", i);
	}
	if (missing.empty())
		return;
	warning("Missing discs: %s", missing.c_str());
	if (isScripted() || !_fastForward.empty())
		return;
	GUI::MessageDialog message(Common::U32String::format(
		_("The files of these CDs are missing: %s. The game can start, but it needs them later."), missing.c_str()));
	runDialog(message);
}

void XFilesEngine::applyPendingLoad() {
	// Loading is Game_Start (0x48cd70) with a .X: the same teardown, then the
	// restore with the saved values over a fresh XFiles.gam
	debugC(1, kDebugScript, "-- load");
	PendingLoad load = _pendingLoad;
	_pendingLoad = PendingLoad();
	_hintAsked = false;
	if (!readyForStart(load.save.disc))
		return;
	// A load is the commit Try again restarts from (the .X is copied to Temp.gam)
	_checkpoint = load;
	_checkpointNew = false;
	if (!teardownGame())
		return;
	createScript();
	_script->applySaved(load.values);
	restoreGame(load.save);
}

bool XFilesEngine::buildSave(PendingLoad &out) {
	if (!_script)
		return false;
	out.valid = false;
	fillSnapshot(out.save);
	// An icon still waiting for the reveal's timer is saved in the bar; the running game keeps waiting
	for (uint i = 0; i < _pendingIcons.size(); i++) {
		if (Common::find(out.save.inventory.begin(), out.save.inventory.end(), _pendingIcons[i].asset) == out.save.inventory.end())
			out.save.inventory.push_back(_pendingIcons[i].asset);
	}
	_script->getSaved(out.values);
	out.valid = true;
	return true;
}

void XFilesEngine::commitCheckpoint() {
	// GameState_Save commits the working database to Temp.gam
	if (buildSave(_checkpoint))
		_checkpointNew = false;
}

bool XFilesEngine::handleEndGame() {
	// 0x4cc870: the dialog box closes; a non-zero bReplay with Pref_bAutoRewind asks "Try again?"
	bool ask = _script->getEndGameValue() != 0 && getPreference(kPrefAutoRewind);
	bool again = false;
	if (ask) {
		if (isScripted()) {
			// A scripted run has nobody to answer: the answer: step does
			if (_stepAnswer < 0)
				return false;
			again = _stepAnswer != 0;
			_stepAnswer = -1;
		} else {
			_dialogBox.close();
			GUI::MessageDialog question(_("Try again?"), _("Yes"), _("No"));
			again = question.runModal() == GUI::kMessageOK;
		}
	}
	if (_dialogBox.isOpen())
		_dialogBox.close();
	_script->answerEndGame(ask);
	// A load chosen in the GMM while the question was up wins: the frame top applies it
	if (_pendingLoad.valid)
		return true;
	const char *what = !ask ? "no question" : (again ? "try again" : "no");
	debugC(1, kDebugScript, "-- end game: %s", what);
	if (again) {
		// Yes reopens Temp.gam: the last commit, or a new game when there is none
		if (_checkpoint.valid) {
			_pendingLoad = _checkpoint;
			applyPendingLoad();
		} else {
			restartGame();
		}
		return true;
	}
	// No: g_gameLoaded = 0, the start-up menu (Game_Start kind 1)
	if (teardownGame())
		_gameEnded = true;
	return true;
}

bool XFilesEngine::teardownGame() {
	// Game_Start (0x48cd70) destroys every timer, stops the head credits and
	// the subliminal words, removes the sounds and videos and opens the state
	// database again, so the game starts from the unchanged XFiles.gam
	if (_scenePaused) {
		pauseGame(false);
		pauseTimedText(false);
		_scenePaused = false;
	}
	_whiteHold = false;
	_navBeepPending = false;
	VCData *savedData = nullptr;
	if (_loadedSave) {
		// The save is a modified copy of XFiles.gam: read the original before anything is deleted, so that a
		// failure leaves the game as it was
		savedData = _data;
		_data = nullptr;
		if (!loadDatabases(false)) {
			warning("Cannot load XFiles.gam again");
			delete _data;
			_data = savedData;
			quitGame();
			return false;
		}
		_loadedSave = false;
	}
	closeMenu();
	_menuOpen = false;
	_menuLayout = false;
	_menuReopen = false;
	_timerStates.clear();
	_timersPaused = false;
	_pressedItems.clear();
	_sound.clear();
	_video->close();
	_videoStarted = 0;
	closeView();
	_dialogBox.close();
	_dialogBoxView = 0;
	_captions.reset();
	_headCredits.reset();
	_headCredits.setEnabled(false); // only a new game, or a restore with the credits rolling, allows them
	_subliminal.stop();
	_compose = true; // start-up and the menu set the flag (0x4903fb, 0x44e204)
	_composeClip = 0;
	_interface->setSuspended(false, *_script);
	_dragIdea = 0;
	_hover.kind = Interface::kHitNone;
	_hover.id = 0;
	_wasModal = false;
	_firingCursor = 0;
	_bandTintOn = false;
	_bandTintTool = 0;
	_movieCursor = false;
	_pendingClipTime = -1;
	_pendingClip = 0;
	_shotDue = 0;
	_shotView = 0;
	_shotBox = false;
	_waitVideo = 0;
	_waitTimer = -1;
	// A tool reaction due after the click and a bomb clip's range belong to the game that goes
	_delayedPlays.clear();
	_assetRanges.clear();
	// Whatever asked for the pause (the menu) is gone with the game
	_pauseDepth = _paused ? 1 : 0;
	pauseGame(false);
	_agentHeld = false;

	_sound.attach(nullptr, nullptr);
	delete _script;
	_script = nullptr;
	_preferences.setScript(nullptr);
	delete _interface;
	_interface = nullptr;
	delete _cursors;
	_cursors = nullptr;
	delete savedData;
	_cursors = new Cursors(*_data, _discFiles);
	_cursors->init(_screen.format);
	_interface = new Interface(*_data, _discFiles);
	_interface->setFormat(_screen.format);
	_interface->init(_texts);
	return true;
}

// -- C++ functions ------------------------------------------------------------

bool XFilesEngine::callFunction(const HookCall &call) {
	return _hookTable.run(*this, call) == kHookHandled;
}

void XFilesEngine::addHooks() {
	HookTable<XFilesEngine> &t = _hookTable;
	t.add("SaveGameState", [](XFilesEngine &e, const HookCall &c) {
		e.commitCheckpoint();
		return true;
	});
	t.add("StartVideoText", [](XFilesEngine &e, const HookCall &c) {
		e.startVideoText(c.action, c.args);
		return true;
	});
	// The layouts' buttons unshow the layout, then these create the menu object again (MainMenu_ctor)
	t.add("ReturnMainMenu", [](XFilesEngine &e, const HookCall &c) {
		e.savePreferences();
		e._menuReopen = e._menuLayout;
		return e._menuLayout;
	});
	t.add("ReturnFromHelp", [](XFilesEngine &e, const HookCall &c) {
		e._menuReopen = e._menuLayout;
		return e._menuLayout;
	});
	t.add("RegPreferences", [](XFilesEngine &e, const HookCall &c) {
		e.registerPreferences(c.action);
		return true;
	});
	t.add("RollHdCredits", [](XFilesEngine &e, const HookCall &c) {
		e._headCredits.roll(e.gameMillis(), e.getPreference(kPrefSkipIntro));
		return true;
	});
	t.add("SetStartView", [](XFilesEngine &e, const HookCall &c) {
		e.applyPreferences(false); // Game_BuildObjects 0x477940 calls Prefs_Apply 0x452b20
		return true;
	});
	t.add("RegUberVars", [](XFilesEngine &e, const HookCall &c) {
		e.registerUberVariables(c.action);
		return true;
	});

	// The inventory bar and the evidence kit; RegCurrInvVar, OnInvClick and OnIntInvClick are handled by Script
	// (iCurrInventory)
	t.add("RollOnEvKit", [](XFilesEngine &e, const HookCall &c) {
		if (!c.has(2))
			return false;
		// 0x4efda0: nothing while that item is in hand; open the kit above
		// the item's icon, or close it once the mouse has left it
		Common::Rect from;
		if ((uint32)c.args[0] == e._interface->getHeld())
			return true;
		if (c.args[1] && e._interface->getInventoryRect(c.args[0], &from))
			e._interface->openKit(from);
		else if (!c.args[1] && !e._interface->isMouseInKit())
			e._interface->closeKit();
		return true;
	});
	t.add("EvKitIconClick", [](XFilesEngine &e, const HookCall &c) {
		// 0x4efc90: the kit is taken in hand; the hidden bar closes
		e._interface->closeKit();
		if (e._preferences.variable(kPrefInventory) && e._script->getVariable(e._preferences.variable(kPrefInventory)) == 'H')
			e._interface->closeBar();
		return true;
	});
	t.add("DisplayDBox", [](XFilesEngine &e, const HookCall &c) {
		// The Script hook has opened or closed the box's script side
		if (!c.has(1))
			return false;
		VCCharView charView;
		if (c.args[0] == 0) {
			e._dialogBox.close();
			return true;
		}
		if (!e._data->getCharView(c.args[0], charView))
			return false;
		e.openDialogBox(charView, false);
		return true;
	});
	t.add("AddIFLExcept", [](XFilesEngine &e, const HookCall &c) {
		if (!c.has(1))
			return false;
		e._interface->addModalException(c.args[0]);
		return true;
	});
	t.add("ClearIFLExcept", [](XFilesEngine &e, const HookCall &c) {
		e._interface->clearModalExceptions();
		return true;
	});
	t.add("TextOn", [](XFilesEngine &e, const HookCall &c) {
		// 0x5078f0: for the head credits and the subliminal object, 0 pauses (0x46c970: stop the timers, hide),
		// else resumes (0x49fae0)
		if (!c.has(1))
			return false;
		e.pauseTimedText(!c.args[0]);
		return true;
	});
	t.add("FadeBack", [](XFilesEngine &e, const HookCall &c) {
		// 0x48a9f0 is Scene_SuspendObjects (0x40be40): the view, icons, interface items and inventory are dimmed
		// (Interface::draw, drawView). It only tints them (slot +0x20, 0x4a04f0): the pause flag +0xc that
		// HitTestObject tests stays clear, so a dimmed interface item still rolls and takes clicks
		if (!c.has(1))
			return false;
		e._interface->setSuspended(c.args[0] != 0, *e._script);
		return true;
	});
	t.add("FadeToBlack", [](XFilesEngine &e, const HookCall &c) {
		e.fadeToBlack();
		return true;
	});
}

/** FadeToBlack holds the black screen for 2000 ms (0x5521c0). */

void XFilesEngine::registerPreferences(const VCAction &action) {
	_preferences.registerVariables(action);
}

bool XFilesEngine::queryPreference(uint index, int32 &value) const {
	return _preferences.query(index, value);
}

void XFilesEngine::savePreferences() {
	_preferences.save();
}

void XFilesEngine::applyPreferences(bool resume) {
	// Prefs_Apply also sets the captions, the inventory bar and the translucency; this port reads those from the
	// preference variables where they are used.
	// Prefs_ApplyAIIcon (0x452780): Artificial Intuition on makes the AI icon if there is none; off removes it
	// and every action icon there is (their deactivation clears their enable flags, 0x4c0610). At SetStartView
	// no action icon exists yet: Game_BuildObjects (0x477940) makes them after Prefs_Apply, whatever the
	// preference
	bool intuition = _script->getPreferenceValue(kPrefArtificialIntuition) != 0;
	if (_interface->showAIIcon(intuition)) {
		_script->aiIconShown();
		_script->recheckAIIcon();
	}
	if (!intuition && resume)
		_script->removeActionIcons();
	// Smooth Text (SPI_SETFONTSMOOTHING, and the captions' text mode): the engine's own text is anti-aliased or
	// monochrome; the fonts reload when it changes
	bool smooth = getPreference(kPrefSmoothText);
	_captions.setSmooth(smooth);
	_dialogBox.setSmooth(smooth);
	_interface->setSmooth(smooth);
	_headCredits.setSmooth(smooth);
	_subliminal.setSmooth(smooth);
	if (_counterFontOwned)
		delete _counterFont;
	_counterFont = nullptr;
	_counterFontOwned = false;
	syncSoundSettings();
	bool subliminals = getPreference(kPrefSubliminalMessages);
	if (subliminals && !_subliminal.isRunning())
		_subliminal.start(gameMillis());
	else if (!subliminals && _subliminal.isRunning())
		_subliminal.stop();
}

int XFilesEngine::wantedWideDx() const {
	// B-352: a scripted run keeps the 4:3 canvas (fixtures and goldens); xfiles_widescreen_scripted=true lets a
	// headless check shoot the wide canvas
	const bool scriptedOk = ConfMan.hasKey("xfiles_widescreen_scripted") && ConfMan.getBool("xfiles_widescreen_scripted");
	if ((ConfMan.get("xfiles_steps").empty() || scriptedOk) && ConfMan.hasKey("xfiles_widescreen") && ConfMan.getBool("xfiles_widescreen"))
		return (kWideWidth - kScreenWidth) / 2;
	return 0;
}

void XFilesEngine::applyWidescreen(const Graphics::PixelFormat *format) {
	const int dx = wantedWideDx();
	if (format) {
		// First call, from run: the canvas is created with the chosen pixel format
		_wideDx = dx;
		initGraphics(_wideDx ? kWideWidth : kScreenWidth, kScreenHeight, format);
		if (_wideDx)
			g_system->fillScreen(0);
		return;
	}
	// The option changed while the game runs; the canvas is resized with the format it already has
	if (dx == _wideDx)
		return;
	const Graphics::PixelFormat keep = _screen.format;
	_wideDx = dx;
	// The stale wide state: no zoomed band, no recorded rects (they are canvas coordinates)
	_bandCaptured = false;
	_bandZoomed = false;
	_bandPass.free();
	_bandPrev.free();
	_bandScaled.free();
	_wide.reset();
	_canvasMouse = Common::Point();
	_canvasMouseScreen = Common::Point(-1, -1);
	initGraphics(_wideDx ? kWideWidth : kScreenWidth, kScreenHeight, &keep);
	g_system->fillScreen(0);
	// The mouse stays on the same screen point; the frame is redrawn from the current screen at once
	// (-1,-1): under no item (e.g. the dead gap between the pane groups), the cursor stays where it is
	if (_mouse.x >= 0)
		g_system->warpMouse(_mouse.x + _wideDx, _mouse.y);
	present();
}

void XFilesEngine::applyGameSettings() {
	// ScummVM's menu closed (kSupportsChangingOptionsDuringRuntime): its captions and volumes into the game
	// (syncSoundSettings follows it)
	_preferences.syncFromScummVM();
	applyWidescreen();
}

void XFilesEngine::syncSoundSettings() {
	Engine::syncSoundSettings();
	// 0x469f50 sets every wave-out device to the game volume (0 to 100)
	int32 game = _preferences.gameVolume();
	static const Audio::Mixer::SoundType types[] = {
		Audio::Mixer::kPlainSoundType, Audio::Mixer::kMusicSoundType, Audio::Mixer::kSFXSoundType,
		Audio::Mixer::kSpeechSoundType
	};
	for (uint i = 0; i < ARRAYSIZE(types); i++)
		_mixer->setVolumeForSoundType(types[i], _mixer->getVolumeForSoundType(types[i]) * game / 100);
}

void XFilesEngine::registerUberVariables(const VCAction &action) {
	// RegUberVars(iUberLoss, iUberParanoia, iUberXTrack), 0x48ba50: the
	// subliminal words read them (0x468cf0)
	for (uint i = 0; i < action.args.size() && i < ARRAYSIZE(_uberVariables); i++)
		_uberVariables[i] = action.args[i].kind == kOperandVariable ? action.args[i].value : 0;
	if (_script)
		_script->registerUberParanoia(_uberVariables[1]);
}

int32 XFilesEngine::getUberVariable(uint index) const {
	return _uberVariables[index] ? _script->getVariable(_uberVariables[index]) : 0;
}

bool XFilesEngine::getPreference(uint index) const {
	return _preferences.isSet(index);
}

void XFilesEngine::startVideoText(const VCAction &action, const Common::Array<int32> &args) {
	// StartVideoText(asset, iDayNight, iCurrTime, bWithTime): the asset's
	// name is the location
	VCAsset asset;
	Common::U32String location;
	if (args.size() < 4 || !_data->getAsset(args[0], asset) || !_data->getName(asset.name, location)) {
		warning("StartVideoText: bad arguments in #%u", action.id);
		return;
	}
	for (uint i = 0; i < 4; i++)
		_cardArgs[i] = args[i];
	_captions.startCard(Captions::formatCard(location, args[1], args[2], args[3] == 1), gameMillis());
}

} // End of namespace XFiles
