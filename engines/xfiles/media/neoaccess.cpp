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
#include "common/endian.h"
#include "common/textconsole.h"

#include "xfiles/media/neoaccess.h"

namespace XFiles {

enum {
	kHeaderSize = 0x14,
	kClassEntrySize = 43,
	kNodeHeaderSize = 8,
	kLeafFlag = 0x8000
};

NeoFile::NeoFile() : _version(0), _freeListRoot(0), _classRoot(0), _classCount(0), _nextId(0), _budget(0) {
}

bool NeoFile::load(Common::SeekableReadStream &stream) {
	_classes.clear();
	_data.clear();
	if (stream.size() < kHeaderSize) {
		warning("NeoFile: %d bytes is too short for the header", (int)stream.size());
		return false;
	}
	_data.resize(stream.size());
	if (stream.read(_data.data(), _data.size()) != _data.size())
		return false;

	_version = readUint32(0);
	_freeListRoot = readUint32(4);
	_classRoot = readUint32(8);
	_classCount = readUint32(12);
	_nextId = readUint32(16);
	if (_version != 5) {
		warning("NeoFile: unsupported version %u", _version);
		return false;
	}
	Common::HashMap<uint32, uint> index;
	if (!readClassTable(_classRoot, index))
		return false;
	Common::sort(_classes.begin(), _classes.end(), [](const NeoClass &a, const NeoClass &b) {
		return a.id < b.id;
	});
	return true;
}

byte NeoFile::readByte(uint32 offset) const {
	return offset < _data.size() ? _data[offset] : 0;
}

uint16 NeoFile::readUint16(uint32 offset) const {
	if (offset > _data.size() || _data.size() - offset < 2)
		return 0;
	return READ_BE_UINT16(&_data[offset]);
}

uint32 NeoFile::readUint32(uint32 offset) const {
	if (offset > _data.size() || _data.size() - offset < 4)
		return 0;
	return READ_BE_UINT32(&_data[offset]);
}

bool NeoFile::readNodeHeader(uint32 mark, bool &leaf, uint16 &count) const {
	if (mark > _data.size() || _data.size() - mark < kNodeHeaderSize || readUint32(mark + 2) != 1) {
		warning("NeoFile: no node at 0x%x", mark);
		return false;
	}
	leaf = (readUint16(mark) & kLeafFlag) != 0;
	count = readUint16(mark + 6);
	return true;
}

bool NeoFile::spendEntries(uint count, uint depth) const {
	// A real tree reaches every entry once and an entry takes at least four bytes of the file; a damaged one
	// that shares nodes would be walked exponentially often
	if (depth == 0)
		_budget = _data.size() / 4 + 1;
	if (count > _budget) {
		warning("NeoFile: node tree reaches more entries than the file can hold");
		return false;
	}
	_budget -= count;
	return true;
}

bool NeoFile::walk(uint32 root, Common::Array<NeoEntry> &entries, uint depth) const {
	if (!root)
		return true;
	if (depth >= kMaxDepth) {
		warning("NeoFile: node tree deeper than %u levels", kMaxDepth);
		return false;
	}
	bool leaf;
	uint16 count;
	if (!readNodeHeader(root, leaf, count) || !spendEntries(count, depth))
		return false;
	for (uint i = 0; i < count; i++) {
		if (leaf) {
			NeoEntry entry;
			entry.mark = readUint32(root + kNodeHeaderSize + 8 * i);
			entry.key = readUint32(root + kNodeHeaderSize + 8 * i + 4);
			entries.push_back(entry);
		} else if (!walk(readUint32(root + kNodeHeaderSize + 4 * i), entries, depth + 1)) {
			return false;
		}
	}
	return true;
}

bool NeoFile::readClassTable(uint32 root, Common::HashMap<uint32, uint> &index, uint depth) {
	if (depth >= kMaxDepth) {
		warning("NeoFile: node tree deeper than %u levels", kMaxDepth);
		return false;
	}
	bool leaf;
	uint16 count;
	if (!readNodeHeader(root, leaf, count) || !spendEntries(count, depth))
		return false;
	for (uint i = 0; i < count; i++) {
		if (!leaf) {
			if (!readClassTable(readUint32(root + kNodeHeaderSize + 4 * i), index, depth + 1))
				return false;
			continue;
		}
		uint32 e = root + kNodeHeaderSize + kClassEntrySize * i;
		NeoClass c;
		c.id = readUint32(e + 11);
		c.count = readUint32(e + 15);
		c.subclasses = readByte(e + 9);
		c.root = readUint32(e + 31);
		for (int j = 0; j < 4; j++)
			c.key += (char)readByte(e + 39 + j);

		// A later entry with the same ID replaces an earlier one
		if (index.contains(c.id)) {
			_classes[index[c.id]] = c;
		} else {
			index[c.id] = _classes.size();
			_classes.push_back(c);
		}
	}
	return true;
}

const NeoClass *NeoFile::getClass(uint32 id) const {
	for (uint i = 0; i < _classes.size(); i++) {
		if (_classes[i].id == id)
			return &_classes[i];
	}
	return nullptr;
}

bool NeoFile::getObjects(uint32 classId, Common::Array<NeoEntry> &entries) const {
	const NeoClass *c = getClass(classId);
	return c && walk(c->root, entries);
}

bool NeoFile::readIdIndex(uint32 root, Common::Array<uint32> &ids, uint depth) const {
	if (!root)
		return true;
	if (depth >= kMaxDepth) {
		warning("NeoFile: node tree deeper than %u levels", kMaxDepth);
		return false;
	}
	bool leaf;
	uint16 count;
	if (!readNodeHeader(root, leaf, count) || !spendEntries(count, depth))
		return false;
	for (uint i = 0; i < count; i++) {
		uint32 value = readUint32(root + kNodeHeaderSize + 4 * i);
		if (leaf)
			ids.push_back(value);
		else if (!readIdIndex(value, ids, depth + 1))
			return false;
	}
	return true;
}

bool NeoFile::readObjectList(uint32 mark, Common::Array<uint32> &ids) const {
	uint32 count = readUint32(mark);
	uint32 start = ids.size();
	if (!readIdIndex(readUint32(mark + 4), ids))
		return false;
	if (ids.size() - start != count) {
		warning("NeoFile: list at 0x%x has %u IDs, header says %u", mark, ids.size() - start, count);
		return false;
	}
	return true;
}

Common::U32String NeoFile::getString(uint32 mark, uint32 length) const {
	Common::String raw;
	for (uint32 i = 0; i < length && mark + i < _data.size() && _data[mark + i]; i++)
		raw += (char)_data[mark + i];
	return Common::U32String(raw, Common::kMacRoman);
}

} // End of namespace XFiles
