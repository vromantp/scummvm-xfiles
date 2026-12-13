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

#ifndef XFILES_DEBUG_AGENT_H
#define XFILES_DEBUG_AGENT_H

#include "common/array.h"
#include "common/fs.h"
#include "common/path.h"
#include "common/rect.h"
#include "common/str.h"
#include "common/stream.h"

namespace XFiles {

/**
 * The transport of the agent control channel (docs/engine/agent-interface.md): JSON lines in the files
 * DIR/in.jsonl (the client appends) and DIR/out.jsonl (the engine writes). Every line the engine reads or
 * writes goes through poll() and send(), so a socket can replace the files without touching the messages.
 */
class AgentChannel {
public:
	AgentChannel() : _out(nullptr), _inOffset(0) {}
	~AgentChannel() { delete _out; }

	/** Opens out.jsonl (truncated; DIR must exist) and notes the size of in.jsonl: lines already there are skipped. */
	bool open(const Common::Path &dir);
	/** The next complete line (up to its newline, a trailing carriage return dropped) that the client appended. */
	bool poll(Common::String &line);
	/** Writes one line (no newline inside it) and flushes. */
	void send(const Common::String &line);

private:
	Common::Path _inPath;
	Common::SeekableWriteStream *_out; ///< Written in place (not atomically): the client reads it while it grows
	int64 _inOffset;
	Common::String _buffer;
};

/** A click target of the scan (XFilesEngine::scanTargets). */
struct AgentTarget {
	Common::String step; ///< click:N, nav:N, ask:N or aiclick
	const char *kind;    ///< item, inventory, emotion, action, evidence, ai, topic, character, explorable, nav
	uint32 cls;          ///< The VC class of N; 0 for aiclick
	Common::Rect rect;   ///< The grid points' bounding box, right and bottom exclusive
	Common::Point at;    ///< The grid point nearest their centre: the click goes here
};

} // End of namespace XFiles

#endif
