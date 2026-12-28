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

#ifndef XFILES_FEATURES_HINTS_H
#define XFILES_FEATURES_HINTS_H

#include "common/array.h"
#include "common/scummsys.h"

namespace XFiles {

class Script;
class VCData;

/** What the hint rules read of the game. */
class HintState {
public:
	virtual ~HintState() {}
	virtual int32 getVariable(uint32 id) const = 0;
	virtual bool isEnabled(uint32 id) const = 0;
	virtual uint32 getLocation() const = 0;
};

/** The running game's state. */
class ScriptHintState : public HintState {
public:
	ScriptHintState(const VCData &data, const Script &script) : _data(data), _script(script) {}
	int32 getVariable(uint32 id) const override;
	bool isEnabled(uint32 id) const override;
	uint32 getLocation() const override;

private:
	const VCData &_data;
	const Script &_script;
};

struct Hint {
	const char *id;
	const char *text; ///< English, marked with _s()
};

/** Every hint that may be shown now, best first. */
void findHints(const HintState &state, Common::Array<Hint> &hints);

} // End of namespace XFiles

#endif
