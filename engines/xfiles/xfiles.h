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

#ifndef XFILES_XFILES_H
#define XFILES_XFILES_H

#include "common/array.h"
#include "common/error.h"
#include "common/events.h"
#include "common/hashmap.h"
#include "common/keyboard.h"
#include "common/path.h"
#include "common/random.h"
#include "common/rect.h"
#include "common/scummsys.h"
#include "common/str-array.h"
#include "engines/engine.h"
#include "graphics/managed_surface.h"
#include "graphics/surface.h"

namespace Graphics {
class Font;
}

#include "xfiles/detection.h"
#include "xfiles/features/headcredits.h"
#include "xfiles/features/subliminal.h"
#include "xfiles/media/discfiles.h"
#include "xfiles/media/hot.h"
#include "xfiles/media/sound.h"
#include "xfiles/script/script.h"
#include "xfiles/ui/captions.h"
#include "xfiles/ui/cursors.h"
#include "xfiles/ui/dialogbox.h"
#include "xfiles/ui/interface.h"
#include "xfiles/ui/prefs.h"
#include "xfiles/ui/wide_layout.h"

namespace Common {
class WinResources;
}

namespace XFiles {

class AgentChannel;
struct AgentTarget;

/** Keymap actions (metaengine.cpp initKeymaps); text keys stay raw key events. */
enum XFilesAction : Common::CustomEventType {
	kActionNone,
	kActionEscape,
	kActionHint,
	kActionLeft,
	kActionRight,
	kActionUp,
	kActionDown
};

class Movie;
class PictureAsset;
class VCData;

class XFilesEngine : public Engine, public ScriptHooks {
public:
	XFilesEngine(OSystem *syst, const ADGameDescription *gameDesc);
	~XFilesEngine() override;

	bool hasFeature(EngineFeature f) const override {
		return f == kSupportsReturnToLauncher || f == kSupportsSubtitleOptions || f == kSupportsLoadingDuringRuntime ||
			   f == kSupportsSavingDuringRuntime || f == kSupportsChangingOptionsDuringRuntime;
	}

	Common::Language getLanguage() const { return _gameDescription->language; }

	const VCData &getData() const { return *_data; }
	const DiscFiles &getDiscFiles() const { return _discFiles; }
	/** The running game's interpreter, or nullptr before New Game. */
	Script *getScript() { return _script; }
	/**
	 * The engine's GameState_Save (XFiles.exe 0x4d9450): the Script's snapshot and what only
	 * the engine knows: the timers' times, the sounds' positions, the view's clip and its
	 * time, the head credits, the open dialog box. Photos on the camera are 0 until the
	 * camera is ported. (saveload.cpp)
	 */
	void fillSnapshot(VCSave &save);

	// Saves (saveload.cpp): the original's save content in ScummVM's stream
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;
	/** Parses the save and queues the load, which runs at the start of the next frame. */
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;
	/**
	 * Saving needs a running game whose view is active: no video on screen or queued, no
	 * travel or held view, no pressed item. The open in-game menu does not prevent it.
	 */
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	/** Loading is possible whenever the databases are loaded. */
	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	/** The game screen as it was when the in-game menu opened; nullptr while the menu is not up. */
	Graphics::ManagedSurface *getMenuShot() { return _menuOpen ? &_menuShot : nullptr; }

	// ScriptHooks
	bool callFunction(const HookCall &call) override;
	void playAsset(uint32 id, byte mode, bool positional, int16 x, int16 y) override;
	bool playGunShot(uint32 id, uint32 followUp) override;
	void restoreSound(uint32 id, bool loop, uint32 startMs) override;
	void playPhoneTone(uint32 id) override;
	void playShutter(uint32 id) override;
	void checkpoint() override { commitCheckpoint(); }
	bool discReady(uint disc) override;
	void discChanged(uint disc) override { _discFiles.setCurrentDisc(disc); }
	void showCursorAnimation(uint32 id) override;
	void reshowAIIcon() override;
	uint32 getPhotoTime() const override;
	void pauseTimedText(bool pause) override;
	bool getViewClipTime(uint32 &ms) const override;
	bool getVideoTime(uint32 id, uint32 &ms) const override;
	void setViewClipStart(uint32 ms) override { _pendingClipTime = ms; }
	void playClip(uint32 id, int16 x, int16 y) override;
	void stopViewAsset(uint32 id) override;
	bool readAssetFile(uint32 id, Common::Array<byte> &data) override;
	int measureText(const Common::U32String &text, int size, bool bold, int face) const override;
	bool queryInventoryIcon(uint32 id, bool &hasIcon) const override;
	void heldItemChanged(uint32 id) override;
	bool delayPlay(uint32 asset, uint ms) override;
	bool deferInventoryIcon(uint32 id) override;
	bool queryPreference(uint index, int32 &value) const override;
	void stopAllSounds() override;
	void showInventoryBar() override;
	void pauseTimers() override;
	void fadeToBlack() override;
	void fadeToWhite() override;
	bool getTimerLeft(uint32 id, uint32 &leftMs) override;
	void setAssetRange(uint32 asset, uint32 startMs, uint32 endMs) override;
	/** 0x5103b0: the whole screen fades to a colour (500 ms, then 1000 ms in 8 steps), then holds it. */
	void fadeToColor(byte r, byte g, byte b, uint32 holdMs);
	/** Scene_SuspendAll also stops the head credits and the subliminal words (0x5078f0, as TextOn(0) does). */
	void suspendScene() override {
		pauseGame(true);
		pauseTimedText(true);
	}
	/** ScummVM's volumes, scaled by the game volume preference (the exe's wave-out master volume). */
	void syncSoundSettings() override;
	/** ScummVM's menu closed: its captions and volumes into the game (the shared preferences). */
	void applyGameSettings() override;

protected:
	Common::Error run() override;
	/** The GMM and the save dialogs pause the game like the in-game menu does (nested). */
	void pauseEngineIntern(bool pause) override;

private:
	/** Input gathered by pollInput() for one frame. */
	struct Input {
		bool click;
		Common::Point pos;
		bool skip;
		bool escape;
		bool hint;
		bool rightClick; ///< The right button went down
		Common::Point rightPos;
		bool release; ///< The left button went up
		Common::Point releasePos;
		bool pauseKey; ///< Alt+P went down (Pause Game)
		bool endPause; ///< A key, a click or Escape ends the Pause Game
	int wheel;            ///< Wheel notches this frame: up negative, down positive (B-357)
	Common::Point wheelPos;
	int arrow; ///< An arrow key: 0 left, 1 right, 2 up, 3 down; -1 none
	};

	/** The main menu's entries, in order from the top. */
	enum MenuEntry {
		kMenuNone = -1,
		kMenuNew,
		kMenuLoad,
		kMenuSave,
		kMenuPrevious,
		kMenuOptions,
		kMenuHelp,
		kMenuQuit,
		kMenuEntryCount
	};

	struct TimerState {
		uint32 serial;
		uint32 started;
		uint32 ms;   ///< Delay of this run: the timer's, or what was left when the PDA paused it
		bool paused; ///< Stopped by pauseTimers() until no layout is shown
	};

	/** Load XFiles.hdb and the game state; fromSave: xfiles_save takes the place of XFiles.gam. */
	bool loadDatabases(bool fromSave);
	Input pollInput();
	/** What follows a gun shot is still to start: clicks and game keys do nothing, as the exe blocks there. */
	bool isInputHeld() const;
	/** The button went up: ends an idea icon's drag and the script's held item (no idea plays). */
	void endPress();
	/** Reads and drops the pending events of a blocking loop; a button-up still ends the press. */
	void dropInput();
	/**
	 * What a Key Press event carries (Game_KeyDown 0x458280): the virtual-key code of Backspace, Tab, Return and
	 * Delete, else the character of WM_CHAR (lowercase letters, digits, - ( ) , and so on). 0 for other keys.
	 */
	static uint getKeyValue(const Common::KeyState &kbd);
	void present();
	/** Widescreen: keep the finished band pass so present() scales it (B-353); framed when a layout or menu is up. */
	void captureBandPass();
	/** The widescreen canvas: framed, or with the band pass zoomed (B-353). */
	void composeWide(Graphics::Surface &canvas, bool zoomed);
	/** Canvas point to screen point: the zoomed band maps back through the inverse scale (B-353). */
	Common::Point toScreen(const Common::Point &canvas) const;
	/** Screen point to canvas point (the inverse of toScreen). */
	Common::Point toCanvas(const Common::Point &screen) const;
	void blit(const Graphics::Surface &src, int x, int y);
	/** A video of at least 600x400: centred on the screen, over the icons (0x472790, 0x488f50). */
	static bool isFullScreen(const Movie &movie);
	Common::Point getBandPosition(const Movie &movie) const;
	/** The gun in hand over a live .HOT entry of the shootout (kinds 221-223) at a screen position; its kind or 0. */
	uint32 hotKindAt(const Common::Point &pos) const;
	bool openMovie(Movie &movie, uint32 assetId);

	/** A load read by loadGameStream, waiting for the frame boundary. */
	struct PendingLoad {
		PendingLoad() : valid(false) {}
		bool valid;
		Script::SavedValues values;
		VCSave save;
	};

	void runGame();
	/** One main-loop frame with the menu open: update, click, draw. */
	void runMenuFrame(const Input &input);
	/** One main-loop frame with a movie playing: clicks, the video, the bar and the text layers over it. */
	void runMovieFrame(const Input &input);
	/** One main-loop frame of the view (a still may be over it): sync, clicks, cursor, draw. */
	void runViewFrame(Input input, bool still);
	void createScript();
	/** The new-game half of runGame (Game_Start, XFiles.exe 0x48cd70). */
	void startNewGame();
	/** Game_Start's teardown, then a fresh game from XFiles.gam. */
	void restartGame();
	/** Game_Start's teardown: the running game goes, XFiles.gam is the database again. false: it cannot be read. */
	bool teardownGame();
	/** Continue from a save: the original's restore (Script::restore) and the engine's parts of it. */
	void restoreGame(const VCSave &save);
	/** A queued load (loadGameStream): teardown, a new Script with the saved values, restore. */
	void applyPendingLoad();
	/** The save of the running game (saveGameStream's data); false when no game runs. */
	bool buildSave(PendingLoad &out);
	/** GameState_Save (0x4d9450) commits the running game: the checkpoint Try again restarts from. */
	void commitCheckpoint();
	/**
	 * EndGame ran (B-176): ask "Try again?" when the variable and Pref_bAutoRewind say so. Yes queues the checkpoint,
	 * No ends the game (teardown). false: still waiting for a scripted answer. true: the game ended or restarts.
	 */
	bool handleEndGame();
	/** The disc check (0x492a20): asks for a missing CD until it is there. false: cancelled. */
	bool askForDisc(uint disc);
	/** The check before a new game or a load. false: cancelled, the game is down to the start-up menu. */
	bool readyForStart(uint disc);
	/** One warning at start-up, naming the CDs that are missing. */
	void warnMissingDiscs();

	// The intro and the main menu, also the one the X corner opens during play (menu.cpp)
	bool playIntro();
	bool runMenu();
	void startMenu();
	void closeMenu();
	void updateMenu();
	void drawMenu();
	void darkenMenuEntries(); ///< The entries movie at the exe's brightness
	MenuEntry hitMenu(const Common::Point &pos) const;
	/** A click on the menu: the entry hit (it plays its sound), kMenuNone if none. */
	MenuEntry clickMenu(const Common::Point &pos);
	/** MainMenu mouse move (0x45eac0): the help text of the entry under the cursor, the top strip. */
	void hoverMenu(const Common::Point &pos);
	/** What an entry does while the menu is open over the game. */
	void menuChoice(MenuEntry entry);
	/** XCorner_OpenMenu (0x4ab9e0): put the item back, pause, show the menu. */
	void openGameMenu();
	/** Options and Help: hide the menu, show the layout over the paused game (the pause stays). */
	void openMenuLayout(uint32 layout);
	/**
	 * Options and Help at the start-up menu: a Script for the layout alone, on a black screen, until a back button
	 * or Escape unshows it; then the menu again (exe-unverified background).
	 */
	void runMenuLayout(uint32 layout);
	/** ReturnMainMenu / ReturnFromHelp, once the layout is unshown: the menu again. */
	void reopenMenu();
	/** Escape over Options or Help: Game_KeyDown fires the Mouse Click of item 50464 or 49841. */
	bool escapeMenuLayout();
	/** Game_KeyDown's Escape (main-menu.md): opens the menu, or leaves Options/Help; true when it did something. */
	bool escapeKey();
	/** The step "menu:NAME" of a click on the menu entry at pos, empty if none. */
	Common::String menuStepAt(const Common::Point &pos) const;
	/**
	 * Menu_AskSave before New and Quit, by Pref_bSaveGameOnExit: 'A' asks (New: whether to save, yes
	 * opens the save dialog; Quit: only to confirm), 'Y' writes the autosave slot, 'N' does nothing.
	 * false: the player cancelled, so New or Quit must not go on.
	 */
	bool saveOnExit(bool quit);
	/** The start-up menu's Previous: load the most recent save (autosave included). false if there is none. */
	bool loadMostRecentSave();

	/** The game's own clock: getMillis() without the time spent paused. */
	uint32 gameMillis() const override;
	/** Freeze or resume the game's time, its videos and sounds. Nested: each pause needs its resume. */
	void pauseGame(bool pause);
	/** The Alt+P Pause Game: the scene is suspended and layout 62952 shows (0x519290). */
	void setScenePause(bool on);

	void playQueuedVideo(const Input &input);
	bool isStillVideo(uint32 id) const;
	void updateQueuedStill();
	void updateTimers();
	void syncView();
	bool canPlayTransition() const;
	/** The view's layers in the band (no captions, no tool overlay), into band (600 x 240). */
	void drawBand(Graphics::Surface &band);
	void playTransition(int mode, const Graphics::Surface &oldBand, const Graphics::Surface &newBand);
	void closeView();
	/** underMovie (B-290): the rolls are frozen while the mouse is inside the playing video's rect. */
	void updateInterface(bool underMovie = false);
	/** The on-screen rect of the playing picture video; empty with no video shown; a shown still counts (B-290, B-453). */
	Common::Rect movieRect() const;
	bool isBarHidden() const;
	/** Stop or resume the view's movies under a shown layout (B-007). */
	void updateViewPause();
	void drawView();
	void clearScreen();
	/** The SetLBoxTint multiply over the band (B-209); keepUntinted saves the plain band for drawFlashlight. */
	void applyBandTint(bool keepUntinted);
	void latchBandTint();
	/** Latch the tint if the held tool changed; the movie path calls this alone (B-309). */
	void relatchBandTint();
	/** The camera in hand: the viewfinder over the band at the mouse, with the photos left (Camera, 0x4f2b30). */
	void drawViewfinder();
	/** The tool in hand over the band, keyed on Script::heldToolType (B-228, docs/exe/tool-objects.md "Overlay drawing"). */
	void drawToolOverlay();
	bool hasToolOverlay() const;
	/** Night vision (0x50f8c0): the band tinted by RGB(0, 150, 100), the frame 34751 over it. */
	void drawNightVision(Graphics::Surface &band);
	/** Binoculars in mode 0 (0x51c3c0): the band black, the view zoomed 2x through the soft mask 34753 at the mouse. */
	void drawBinoculars(Graphics::Surface &band);
	/** The flashlight (0x4d7e80): the n = 2 look, the untinted picture shown through the mask 34745 over the tinted band. */
	void drawFlashlight(Graphics::Surface &band);
	/** The photo viewer's thumbnails and enlarged picture, over the layout (0x4afb80 pictures). */
	void drawPhotos();
	/** The picture of a photo scaled to w x h (a frame of its asset at its time, cropped), cached; null without a frame. */
	const Graphics::Surface *getPhotoPicture(const VCPhoto &photo, int w, int h);
	void handleClick(const Common::Point &pos);
	/** Mouse wheel notches (up negative): the dialog box's topics, a scroll text, the inbox, the address book, the photos. */
	void handleWheel(const Common::Point &pos, int notches);
	/** An arrow key (0 left, 1 right, 2 up, 3 down): the view's object with that cursor, or the nav beep. */
	void handleArrow(int dir);
	/** The beep of an arrow key with nothing to do (62422); one still playing is stopped first. */
	void playNavBeep();
	/** The hint box (option xfiles_hints): what to do next, from features/hints.cpp. It writes nothing to the game. */
	void showHint();
	/** handleClick with the dialog box open: a topic, a click inside, outside or on an icon. true: the click is used up. */
	bool clickDialogBox(const Interface::Hit &hit, const Common::Point &pos);
	/** AIIconObj's click (0x5091d0). */
	void clickAIIcon();
	/** A click on a character view: the view's triggers, then the dialog box unless a reaction clip plays. */
	void clickCharView(uint32 id);
	/** The step a click at pos gives, as handleClick resolves it ("click:ID", "nav:ID", "ask:ID", "aiclick"), or empty. */
	Common::String stepAt(const Common::Point &pos) const;
	/** Interface::hitTest, without the items of a layout set as view where a video or shown still covers them. */
	Interface::Hit hitInterface(const Common::Point &pos) const;
	/**
	 * In the X corner (XCorner_ctor's rectangle). Widescreen with the band zoomed: only as low as keeps its cursor above
	 * the band, which then starts at the corner's bottom edge.
	 */
	bool inMenuCorner(const Common::Point &pos) const;
	bool takesCorner(const Common::Point &pos) const;
	bool inCameraRect(const Common::Point &pos) const;
	/** Debug: log the screen point that gives step (`-- point STEP X,Y`, or `off-screen`), found on a 4-pixel grid. */
	void logStepPoint(const Common::String &step);

	/** A view object under the mouse, found in the order clicks take them. */
	struct ViewHit {
		enum Kind {
			kNone,
			kExplorable,
			kCharView,
			kNav
		} kind;
		uint32 id;
		uint32 cursor; ///< Its VCCursor (a nav's: its hotspot's)
	};

	ViewHit hitView(const Common::Point &pos, bool skipCharViews = false) const;
	void updateCursor();
	/** The VCCursor to show for what is at a point; 0 for the default cursor. */
	uint32 getCursorAt(const Common::Point &pos) const;
	bool _viewPaused = false; ///< A shown layout or a picture clip holds the view's movies stopped (B-007, B-246)
	bool _clipHold = false;   ///< A picture clip plays over the held view (Scene_PauseView from SoundObj_OnActivate)
	HotFile _viewHot;         ///< The held view's .HOT entries while a clip has _hot
	Movie *_viewHotMovie = nullptr;
	bool _wasModal = false;   ///< A layout had the input at the last frame (its closing resumes the AI icon, 0x509520)
	uint32 _firingCursor = 0; ///< The VCCursor a gun hit flashes (73520, the red sight) until the next cursor refresh, 0 for none
	/** The second click of a double-click: Mouse Double-Click instead of Mouse Click. */
	void handleDoubleClick(const Interface::Hit &hit);
	void handleRightClick(const Common::Point &pos);
	/** The button went up: an idea icon held down is played on the character under the mouse (OnDrop_PlayItemTopic). */
	void handleRelease(const Common::Point &pos);
	void clickInventory(uint32 inventory);
	/** An item is in hand: iCurrInventory (RegCurrInvVar) is not Inventory_None. */
	bool isHolding() const;
	/** Put the item in hand back into the bar (Inv_PutBack, XFiles.exe 0x429f00). */
	void putBack();
	/** Fill _hookTable with the hooks the engine implements. */
	void addHooks();
	void openDialogBox(const VCCharView &charView, bool openScript = true);
	/** Close the box if its character left the view, and update its topics. */
	void updateDialogBox();
	void askTopic(uint32 conversation);
	void drawCaptions(const Movie &movie, const Common::Point &pos);
	void releaseVideoHot();
	void startVideoText(const VCAction &action, const Common::Array<int32> &args);
	void registerPreferences(const VCAction &action);
	/** ReturnMainMenu (0x490450) saves the preferences in the registry: here the ScummVM settings. */
	void savePreferences();
	/**
	 * Prefs_Apply (0x452b20): the AI icon, the volumes and the subliminal messages to the running game; resume:
	 * the menu's Previous (else SetStartView, before the icons are made).
	 */
	void applyPreferences(bool resume);
	/** A preference's value, 0 before RegPreferences. */
	bool getPreference(uint index) const;
	void registerUberVariables(const VCAction &action);
	/** Loss (0), paranoia (1) or X-track (2), 0 before RegUberVars. */
	int32 getUberVariable(uint index) const;

	const ADGameDescription *_gameDescription;
	Common::RandomSource _randomSource;
	VCData *_data;
	DiscFiles _discFiles;
	Script *_script;
	Graphics::Surface _screen;
	/** Widescreen layout (B-352): x offset of the 640x480 screen on the canvas, 0 when the option is off. */
	int _wideDx = 0;
	int wantedWideDx() const;
	/** Sets the canvas from the option: with a format (run) it initialises the graphics, without one (B-356) it switches a running game when the option changed. */
	void applyWidescreen(const Graphics::PixelFormat *format = nullptr);
	/** Widescreen zoomed band (B-353): the band pass captured this frame, and whether the last present() zoomed it. */
	Graphics::Surface _bandPass;
	Graphics::Surface _bandPrev;   ///< The band pass the kept scaled band was made from
	Graphics::Surface _bandScaled; ///< The band pass scaled 1.25x
	bool _bandCaptured = false;
	bool _bandZoomed = false;
	/** Widescreen UI placement (B-354): the records of the UI pass, and the canvas mouse (with the screen mouse it maps to). */
	WideLayout _wide;
	Common::Point _canvasMouse;
	Common::Point _canvasMouseScreen;
	Captions _captions;
	int32 _cardArgs[4]; ///< The arguments of the last StartVideoText (asset, day/night, time, with time), for the agent
	HeadCredits _headCredits;
	Subliminal _subliminal;
	bool _compose = true;    ///< Screen +0x950 (B-010): the picture is composed, so the words can show
	uint32 _composeClip = 0; ///< The queued clip whose start last recomputed _compose (0: none)
	DialogBox _dialogBox;
	uint32 _dialogBoxView;                 ///< The view the box was opened in
	Common::SeekableReadStream *_textsDll; ///< XFilesT.dll; _texts reads it lazily, so it lives as long as _texts
	Common::WinResources *_texts;          ///< XFilesT.dll: topic texts (string table)
	Common::Point _mouse;
	uint32 _dragIdea; ///< The idea icon held with the button down, 0 for none
	Common::Point _dragStart;
	bool _dragMoved;                    ///< The mouse moved since the button went down (0x44bae0)
	HookTable<XFilesEngine> _hookTable; ///< The C++ function hooks the engine implements, by name
	Movie *_menuX;                      ///< The main menu's movies (49583 the X, 49587 the entries)
	Movie *_menuEntries;
	Movie *_menuClick;                   ///< The click sound of an entry
	Movie *_menuLoop;                    ///< 49585, the X loop (MIDloop.mov)
	Movie *_menuLoopSound;               ///< 94320, the loop's sound
	Movie *_menuTop;                     ///< 49589, the top strip (a still)
	PictureAsset *_nightVisionMask;      ///< 34751 nightvisiongogmask.pic, loaded when night vision is first in hand
	PictureAsset *_binocularMask;        ///< 34753 binocularmask.pic
	Graphics::Surface *_binocularScaled; ///< the mask scaled for the beam size in _binocularScaledBeam
	int32 _binocularScaledBeam;
	PictureAsset *_flashlightMask;        ///< 34745 flashlightmask.pic
	Graphics::Surface *_flashlightScaled; ///< the mask scaled for the beam size and c1 in _flashlightScaledKey
	int32 _flashlightScaledKey;
	Graphics::Surface _bandUntinted; ///< the band before the tint, kept while the n = 2 flashlight is in hand
	bool _bandTintOn;                ///< the letterbox tint in force: latched at a view play and at a tool show/hide (B-286)
	byte _bandTintRGB[3];
	int _bandTintTool;                  ///< the held tool and binoculars mode the latch was taken with
	PictureAsset *_viewfinder;          ///< 34749 moveableviewfinder.pic, loaded when the camera first shows
	const Graphics::Font *_counterFont; ///< the camera counter: Liberation Sans Bold 13, else the GUI font
	struct PhotoPicture {
		Common::String key;
		Graphics::Surface *surface;
	};
	Common::Array<PhotoPicture> _photoPictures; ///< drawPhotos' cache
	bool _counterFontOwned;                     ///< _counterFont is ours to delete
	PictureAsset *_menuReturn;                  ///< 72895 return.pic over Previous, only from the game
	bool _menuIntroDone;                        ///< g_menuIntroDone (0x6b1980): the fade-in has played this run, never cleared
	bool _menuFading;                           ///< The X is still fading in, alone
	bool _menuIntroPlay;                        ///< The entries run to frame 75 after the fade-in
	uint32 _menuHelpEnd;                        ///< End of the help segment shown (0x46ba00's +0x110); 5000 for none
	bool _menuHelpPlaying;                      ///< A help segment runs; at its end the still at _menuHelpEnd shows
	bool _menuTopHot;                           ///< The cursor was over the top strip
	bool _menuOpen;                             ///< The menu is up over the running game
	bool _menuLayout;                           ///< Options or Help (layout 49738, 50460) is up over the paused game
	bool _menuReopen;                           ///< ReturnMainMenu or ReturnFromHelp ran: the menu reopens next frame
	bool _paused;
	uint _pauseDepth;                   ///< Pauses asked for (menu, GMM, dialogs)
	Graphics::ManagedSurface _menuShot; ///< The screen when the menu opened (the saves' thumbnail)
	uint32 _pauseStart;                 ///< getMillis() when the game was paused
	uint32 _pausedTotal;                ///< Milliseconds the game spent paused before
	Preferences _preferences;           ///< The preferences' owner (prefs.h)
	uint32 _uberVariables[3];           ///< iUberLoss, iUberParanoia, iUberXTrack, from RegUberVars

	Movie *_video;                     ///< The play-once video on screen
	uint32 _videoStarted;              ///< When it started (getMillis)
	int32 _viewLoopTime = -1;          ///< Where the topic's last view-loop piece stopped, in ms; -1 for none
	Common::Array<uint32> _viewAssets; ///< What the view layers show
	int32 _pendingClipTime;            ///< A restored save's clip time for the first view played; -1 if none
	uint32 _pendingClip;               ///< The asset that time belongs to (a load); 0: the first asset played takes it
	uint32 _viewId;
	Common::Array<Movie *> _layers; ///< Background and overlays of the view
	HotFile _hot;                   ///< The .HOT entries of the view's clip (B-177)
	Movie *_hotMovie;               ///< The layer whose time opens and closes their windows
	Interface *_interface;
	Cursors *_cursors;
	Interface::Hit _hover; ///< What the mouse is over, for Roll Into and Roll Out Of
	uint32 _viewHover;     ///< The character view, explorable or nav the mouse is over, for Roll Into and Roll Out Of
	Common::HashMap<uint, TimerState> _timerStates;
	Common::HashMap<uint, Common::Pair<uint32, uint32>> _assetRanges; ///< PrepBombTime's play ranges, per asset
	bool _timersPaused;                                               ///< The PDA paused the timers (0x6b1680)
	struct PressedItem {
		uint32 id;
		uint32 since;
	};
	static const uint32 kButtonUpDelay = 100;
	struct DelayedPlay {
		uint32 asset;
		uint32 due; ///< gameMillis()
	};
	Common::Array<DelayedPlay> _delayedPlays; ///< A tool's reaction clip, 2 s after the click (Script::toolReaction)
	// The hidden bar's reveal for a new item (0x4a1fb0): its icon joins
	// after 500 ms, the bar hides again 1000 ms after that
	static const uint32 kIconJoinDelay = 500;
	static const uint32 kRevealHideDelay = 1000;
	Script::OncePerProcess _onceFlags;        ///< Set pieces that play once per process: kept across a load, New and Try again
	Common::Array<DelayedPlay> _pendingIcons; ///< Items whose icon joins the bar at `due` (asset: the VCInventory)
	bool _fastForwardClick;                   ///< A dead:X,Y step of the fast-forward is clicking: a queued still takes the band
	bool _movieCursor;                        ///< A picture video heads the queue: it takes the cursor hit test (B-285)
	bool _scenePaused = false;                ///< Alt+P Pause Game is on
	bool _hintAsked = false;                  ///< The hint key was pressed: the box opens once no script runs
	bool _navBeepPending = false;             ///< A nav beep asked for under a video: it sounds when the video ends
	bool _whiteHold;                          ///< AlienBlast's white stays on screen until a video or another fade (B-287)
	bool _barRevealed;                        ///< The reveal shows the hidden bar until _barRevealEnd
	uint32 _barRevealEnd;                     ///< gameMillis()
	/** The pending icons are dropped (a new game, a load); a save copies them into its snapshot instead. */
	void flushPendingIcons();
	Common::Array<PressedItem> _pressedItems; ///< Phone buttons shown pressed (Script::takePressedItems)
	SoundPlayer _sound;                       ///< The sounds and placed clips (sound.cpp)

	// Comparison with reference runs of the original (the research repo's
	// docs/reference-runs.md, "Screenshots"): the xfiles_shots setting names a
	// folder for screenshots taken at the events xfref.dll takes them at,
	// xfiles_steps a step list (as Script::step takes) played from the start (refrun.cpp)
	void scheduleShot(const char *reason, uint32 id, uint32 delay);
	void updateShots();
	void saveShot();
	void runSteps();
	// The engine-only steps of runSteps, one per method (each ends the frame's step run, or goes on to the next step)
	void stepClickHot(const Common::String &step, const Common::Array<uint32> &queue);
	void stepAnswer(const Common::String &step);
	void stepMouse(const Common::String &step);
	void stepClickAt(const Common::String &step, const Common::Array<uint32> &queue);
	void fastForwardDeadClick(const Common::String &step);
	void stepState(const Common::String &step);
	void stepSaveLoad(const Common::String &step);
	void stepAIClick();
	Common::Path _shotsDir;
	uint _shots;
	uint32 _shotDue; ///< getMillis() of the pending shot; 0: none
	Common::String _shotReason;
	uint32 _shotId;
	uint32 _shotView; ///< The view the last view shot was for
	bool _shotBox;    ///< The dialog box was on screen at the last frame
	Common::StringArray _steps;

	// The agent control channel (debug/agent.cpp, the setting xfiles_agent=DIR, docs/engine/agent-interface.md)
	enum AgentPhase { kAgentStart, kAgentIdle, kAgentClick, kAgentRun };
	/** A step list or an agent plays the game: no intro, menu, real input, fade or question. */
	bool isScripted() const { return !_steps.empty() || _agent; }
	void runAgent();
	void agentRunning();
	void agentCommand(const Common::String &line);
	void agentHold(bool hold);
	bool agentSettled() const;
	void agentReply(const char *error);
	void agentStartRun(int32 ms);
	Common::String agentObservation(bool settled);
	void scanTargets(Common::Array<AgentTarget> &out);
	bool _agent;                  ///< xfiles_agent is set and its folder opened
	Common::Path _agentDir;
	AgentChannel *_agentChannel;
	AgentPhase _agentPhase;
	bool _agentHeld;              ///< pauseGame and pauseTimedText were taken for the agent's thinking time
	uint32 _agentId;              ///< The command in flight
	uint32 _agentStart;           ///< getMillis() when the command's run began
	int32 _agentMs;               ///< Run time of the command; -1: until settled
	uint32 _agentSettledSince;    ///< getMillis() since agentSettled held on every frame; 0: not settled
	uint32 _agentSettleMs;
	uint32 _agentMaxMs;
	Common::String _agentClickStep; ///< The target of kAgentClick
	Common::Point _agentClickAt;
	uint32 _agentSeed;            ///< 0: none
	Common::Array<uint32> _agentWatch;
	uint32 _agentSeq;
	bool _agentSkipVideos; ///< set skip_videos: stop a clip that has no .HOT entries
	bool _loadedSave; ///< xfiles_save: the game continues from an original .X save
	VCSave _save;
	PendingLoad _pendingLoad;
	PendingLoad _checkpoint;          ///< The latest commit of the working database (Temp.gam in the exe)
	bool _checkpointNew;              ///< The game began with New: no commit yet, Try again restarts from XFiles.gam
	bool _gameEnded;                  ///< EndGame took the game down: back to the start-up menu
	int _stepAnswer;                  ///< The answer: step for "Try again?": 1 Yes, 0 No, -1 none yet
	Common::StringArray _fastForward; ///< xfiles_fastforward: steps run headless before the game starts (cleared after)
	uint _nextStep;
	uint32 _waitVideo;  ///< A wait step waits for this video to end
	uint32 _delayUntil; ///< A delay step waits until gameMillis() reaches this; 0: none
	int _waitTimer;     ///< A timer step waits for this timer to expire; -1: none
};

extern XFilesEngine *g_engine;

} // End of namespace XFiles

#endif // XFILES_XFILES_H
