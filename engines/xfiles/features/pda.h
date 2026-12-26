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

#ifndef XFILES_PDA_H
#define XFILES_PDA_H

#include "common/array.h"
#include "common/hashmap.h"
#include "common/str-array.h"
#include "common/ustr.h"

#include "xfiles/script/hooks.h"

namespace XFiles {

class Script;
class VCData;
struct VCSave;

/**
 * The PDA (and the E-Mail layout): the e-mail lists and the inbox, the reader, the scroll texts, the address book
 * and the notepad (XFiles.exe 0x484810 to 0x48c680, 0x4ad130, 0x4e6220). Owned by Script on the pattern of
 * PhoneHooks (the research repo's docs/subsystems/interpreter.md, "Script areas").
 */
class PdaHooks {
public:
	PdaHooks(Script &script, const VCData &data);

	/** Add the e-mail, scroll text, address book and notepad hooks to the Script's table. */
	void addHooks(HookTable<Script> &table);

	/**
	 * Engine addition (B-357, not in the exe): a mouse wheel notch over a text, the inbox headers or an address list
	 * does what one click on its up (down false) or down scroll button does, only while both buttons are shown.
	 * true: the notch is used up.
	 */
	bool wheel(const Common::Point &pos, bool down);

	// What a save keeps (Script::snapshot and restore)
	/** Add an e-mail to VCEmail unless it is there (0x41ab40, as EmailFlushMess does). */
	void addEmail(uint32 id);
	const Common::Array<uint32> &getEmails() const { return _emails; }
	const Common::Array<uint32> &getEmailsRead() const { return _emailsRead; }
	const Common::Array<uint32> &getEmailsPending() const { return _emailPending; }
	const Common::Array<uint32> &getNotes() const { return _notes; }
	/** EnablePDANote (0x4e6660): a note is kept; one of the next day opens that day. */
	void enablePDANote(uint32 id);
	/** 0x4be560: the current scroll text gets another text, in its style (at `size` if given); nothing if there is none. */
	void replaceScrollText(const Common::U32String &text, int size = 0);
	/** The mail font size, 14 or (after EmailInit('P')) 12. */
	int mailFontSize() const { return _pdaFontSize; }
	/** EmailSend's recipients (0x475760): the PDA list, else "to" then the "cc" not in "to"; false if "to" and the PDA list are empty. */
	bool mailRecipients(Common::Array<uint32> &ids) const;
	/** Add an e-mail to VCEmailPending, as SendEmail does. */
	void queueEmail(uint32 id) { _emailPending.push_back(id); }
	/** Take the lists from a save. */
	void restore(const VCSave &save);
	/** Write the lists into a save. */
	void snapshot(VCSave &save) const;

	/** A layout item's object went away: the scroll text's item is forgotten with it. */
	void itemDeactivated(uint32 item) {
		if (item == _scrollItem)
			_scrollItem = 0;
	}

private:
	/** The hook functions of addHooks (features/pda.cpp): a nested struct reaches the private members. */
	struct Handlers;
	void displayInBox(int32 value);
	void initEmailRead(int32 item, int32 email);
	/** Lines of an e-mail's file (To, From, Subject, body), empty if it has none; cached. */
	const Common::U32StringArray &getEmailLines(uint32 email);
	void showInboxTexts();
	void setScrollText(uint32 item, const Common::U32String &text, int size, uint32 color = 0, bool bold = false,
		bool sans = false);
	void scrollTextList(int32 item, int32 asset, int32 color, int32 font, int32 size);
	void mainScroll(int32 n);
	void scrollHeaders(int32 n);
	void pdaInitAddr();
	void pdaFlipAddr(int32 n);
	void showAddress();
	void buildAddressList();
	void enableAllNotes();
	void notePadInit();
	struct AddrModeInfo {
		const uint32 *rows;
		const uint32 *checks;
		uint count;
	};
	bool setAddrMode(char c);
	bool buttonsShown(uint32 up, uint32 down) const;
	/** The union of the rects of items (an empty rect if one is missing). */
	Common::Rect itemsRect(const uint32 *items, uint count) const;
	AddrModeInfo addrModeInfo() const;
	uint addrShownCount() const;
	uint32 addrShownId(uint i) const;
	void drawAddrs();
	void displayAddrs(char c);
	void addrSelected(int32 n);
	void scrollAddrs(char c, int32 dir);
	void createAddrList(char c);
	void addrSelPDA(int32 n);
	void notesPreview(uint32 address);
	void noteFlipDay(int32 n);
	void showNoteDayText();
	Common::U32String noteDayText() const;
	void showNoteMarker();
	bool hasNote(uint32 id) const;
	bool dayHasNote(uint day, uint32 note) const;

	Script &_script;
	const VCData &_data;
	/** The compose screen's address book (EmailInit, DisplayAddrs and others). */
	struct AddrEntry {
		uint32 id;
		bool selected;
	};
	Common::Array<AddrEntry> _addrWork;                      ///< 0x6bd7d0
	Common::Array<uint32> _addrTo, _addrCc, _addrPda;        ///< 0x6bd8f8, 0x6bd8e0, 0x6bd958
	uint _addrTop;                                           ///< 0x6b1ed4
	char _addrMode;                                          ///< The last address mode letter, 0 for none
	Common::Array<uint32> *_addrDest;                        ///< 0x6bd7f4: the list CreateAddrList fills, nullptr for none
	/** VCEmail, VCEmailRead and VCEmailPending, and the inbox (globals 0x6bd914, 0x6bd86c). */
	Common::Array<uint32> _emails, _emailsRead, _emailPending;
	struct InboxRow {
		uint32 id;
		bool read;
	};
	Common::Array<InboxRow> _inboxRows;
	uint _inboxTop;
	int _pdaFontSize;                          ///< EmailInit(c): 12 for 'P', else 14
	bool _pdaLayout;                           ///< EmailInit('P'): the PDA's item tables
	Common::HashMap<uint32, Common::U32StringArray> _emailLines;  ///< Lines of the e-mail files read
	uint32 _scrollItem;                        ///< The item of the scroll text (0x42ca30), or 0
	int _scrollSize;                           ///< Its style, as setScrollText was given it
	uint32 _scrollColor;
	bool _scrollBold, _scrollSans;
	Common::Array<uint32> _addressList;        ///< Enabled assets of item 45307 (0x6b8390)
	uint _addressIndex;                        ///< 0x6b16b0
	void addNote(uint32 id);
	Common::Array<uint32> _notes;              ///< VCPDANotes
	uint _noteDay, _noteDays;                  ///< 0x6b1a4c, 0x6b1a54
	uint _noteOrder[23];                       ///< Newer exe 0x6b4a30: the day shown at each position (identity); never reset
	/** The day at a position (the newer exe maps each through _noteOrder). */
	uint noteDay(uint pos) const;
	/** NotePadInit of the newer exe: reorder the days by variables 5325 and 5328 to 5330, when the database has them. */
	void applyNoteOrder();
};

} // End of namespace XFiles

#endif // XFILES_PDA_H
