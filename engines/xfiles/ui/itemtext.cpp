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

#include "common/formats/winexe.h"

#include "xfiles/script/script.h"

namespace XFiles {

// The text of interface items: the layout of the exe's 0x4be2c0 (Courier New or Arial, wrapped, a line per
// newline) for the phone, the PDA and the computers, and the reading of text assets and text files

/**
 * Pixels from line to line: 12 gives 15 and 14 gives 17 (font.metrics of pda-usage-run1; the phone's 15 gives 17),
 * 11 (0x481160) gives 14, measured with GDI as no run has that size (docs/subsystems/pda.md).
 */
static int lineHeightOf(int size, int face) {
	if (face == Script::kFaceHand)
		return 22; // ZonkersHand 14: GDI height 22
	if (size == 11)
		return 14;
	return size <= 12 ? 15 : 17;
}

/** Courier New's advance: 7 px at 12, 8 px at 14. */
static int charWidthOf(int size) {
	return (size * 6 + 5) / 10;
}

/** The width of a text: Courier New's fixed advance, or Arial through the hook (an estimate without one). */
struct TextMeter {
	const ScriptHooks *hooks;
	int size;
	bool bold;
	int face;

	int width(const Common::U32String &text) const {
		if (face == Script::kFaceMono)
			return text.size() * charWidthOf(size);
		int w = hooks ? hooks->measureText(text, size, bold, face) : -1;
		if (w >= 0)
			return w;
		// Without fonts (vcdump): ZonkersHand averages 7 px; Arial 12 averages 5 px per character
		return face == Script::kFaceHand ? text.size() * 7 : text.size() * size * 5 / 12;
	}
};

/**
 * Word-wrap a line as DrawTextA's DT_WORDBREAK (checked against Windows' GDI on the journal pages): break at the
 * last space whose text before it fits, dropping that one space only (further spaces start the next line), even at
 * the line's first character; the line counts its trailing spaces, but a break that leaves nothing at the end of
 * the text adds no line. A word longer than a line breaks inside (GDI's rule for that is not modelled).
 */
static void wrapLine(const Common::U32String &line, int limit, const TextMeter &meter, bool lastLine, Common::U32StringArray &out) {
	Common::U32String rest = line;
	while (meter.width(rest) > limit) {
		int at = -1;
		uint fit = 0; // the characters that fit
		for (uint i = 0; i < rest.size(); i++) {
			if (meter.width(rest.substr(0, i + 1)) > limit)
				break;
			fit = i + 1;
		}
		for (uint i = 0; i <= fit && i < rest.size(); i++) {
			if (rest[i] == ' ')
				at = i;
		}
		if (at >= 0) {
			out.push_back(rest.substr(0, at));
			rest = rest.substr(at + 1);
			if (rest.empty() && lastLine)
				return;
		} else {
			fit = MAX<uint>(fit, 1);
			out.push_back(rest.substr(0, fit));
			rest = rest.substr(fit);
		}
	}
	out.push_back(rest);
}

void Script::setItemText(uint32 item, const Common::U32String &text, int size, bool bold, uint32 color, TextAlign align,
		bool shadow, int wrapWidth, int face) {
	ItemText &t = _itemTexts[item];
	t.lines.clear();
	t.color = color;
	t.bold = bold;
	t.face = face;
	t.size = size;
	t.lineHeight = lineHeightOf(size, face);
	t.align = align;
	t.shadow = shadow;
	t.firstLine = 0;
	// Courier New wraps at whole characters; Arial at the pixel width
	TextMeter meter = { _hooks, size, bold, face };
	int limit = face != Script::kFaceMono ? wrapWidth : MAX(1, wrapWidth / charWidthOf(size)) * charWidthOf(size);
	Common::U32String line;
	for (uint i = 0; i <= text.size(); i++) {
		if (i < text.size() && text[i] != '\n') {
			line += text[i];
			continue;
		}
		if (wrapWidth > 0)
			wrapLine(line, limit, meter, i == text.size(), t.lines);
		else
			t.lines.push_back(line);
		line.clear();
	}
}

void Script::setPDAText(uint32 item, const Common::U32String &text, int size, bool doubleWidth, uint32 color, bool bold,
		bool sans) {
	// 0x4be2c0: Courier New 400, black, left, no shadow; laid out at twice the item's width unless
	// +0x194 is set (it is 0 for every PDA text, which the callers pass as doubleWidth)
	VCInterfaceItem data;
	int width = 0;
	if (_data.getInterfaceItem(item, data))
		width = (data.rect.right - data.rect.left) * (doubleWidth ? 2 : 1);
	setItemText(item, text, size, bold, color, kAlignLeft, false, width, sans ? kFaceSans : kFaceMono);
}

// The exe's 0x447430, on every text it reads (0x45f690): a tab becomes four spaces, a CR next to an LF is
// dropped, a lone CR becomes LF
static Common::U32String cleanText(const Common::U32String &raw) {
	Common::U32String text;
	for (uint i = 0; i < raw.size(); i++) {
		if (raw[i] == '\t') {
			text += Common::U32String("    ");
		} else if (raw[i] == '\r') {
			bool nextLF = i + 1 < raw.size() && raw[i + 1] == '\n';
			bool prevLF = i > 0 && raw[i - 1] == '\n';
			if (!nextLF && !prevLF)
				text += '\n';
		} else {
			text += raw[i];
		}
	}
	return text;
}

bool Script::getTextAsset(uint32 entry, Common::U32String &text, bool trace) {
	if (trace)
		traceHookAsset(entry);
	// A text asset, or one that names a string of XFilesT.dll
	uint32 type, resource;
	if (_data.getResourceRef(entry, type, resource)) {
		if (!_texts || type != 6)
			return false;
		text = cleanText(_texts->loadString(resource).decode(Common::kWindows1252));
		return true;
	}
	if (!_data.getText(entry, text))
		return false;
	text = cleanText(text);
	return true;
}

bool Script::readTextFile(uint32 asset, Common::U32String &text, bool trace) {
	if (trace)
		traceHookAsset(asset);
	Common::Array<byte> data;
	if (!_hooks || !_hooks->readAssetFile(asset, data))
		return false;
	Common::String raw((const char *)data.data(), data.size());
	text = cleanText(Common::U32String(raw, Common::kWindows1252));
	return true;
}

} // End of namespace XFiles
