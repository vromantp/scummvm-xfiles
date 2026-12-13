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

#ifndef XFILES_VCDUMP_H
#define XFILES_VCDUMP_H

#include "common/str.h"
#include "common/ustr.h"

#include "xfiles/script/script_trace.h"

namespace XFiles {

class NeoFile;
class Script;
class VCData;
struct VCSave;

/*
 * Readable dumps of the databases for the debugger. The text is UTF-8 and
 * matches the research tools (neoaccess.py, vc_classes.py) line for line,
 * so the two can be diffed.
 */

/** Header and class table of a database, with the number of objects found by walking each index. */
Common::String dumpClassTable(const NeoFile &db);

/** The first limit actions, one per line. */
Common::String dumpActions(const VCData &data, uint limit);

/**
 * The scene graph Title > Node > Locaton > ViewPoint > View with each
 * view's exits; optionally only nodes whose name contains nodeFilter, and
 * with every object's triggers.
 */
Common::String dumpSceneTree(const VCData &data, const Common::String &nodeFilter, bool withTriggers);

/**
 * The script's state as JSON with the keys of a save's delta (the research
 * repo's tools/save_delta.py): every variable's value, every VCEnabled's
 * flag (by VCEnabled ID), the lists (conversation_history, emails...) and
 * game_state with all its fields. tools/save_compare.py compares it with a
 * save. snapshot: the engine's full snapshot (XFilesEngine::fillSnapshot);
 * without it the game state is Script::snapshot's, with the fields only
 * the engine knows (sounds, timers, the view's clip, credits) empty.
 * hashStrings: write each VCString as "#<first 16 hex of SHA-256>:<length>" (the
 * drawn-text form of tools/ref/run_fixture.py) instead of its hex bytes; the
 * agent channel sends no game text.
 */
Common::String dumpState(const VCData &data, const Script &script, const VCSave *snapshot = nullptr, bool hashStrings = false);

} // End of namespace XFiles

#endif // XFILES_VCDUMP_H
