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

#ifdef EMSCRIPTEN

#define FORBIDDEN_SYMBOL_EXCEPTION_FILE

#include "backends/fs/emscripten/local-fs.h"
#include "backends/fs/fs-factory.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

#include <emscripten.h>

EM_JS(int, _localFsStat, (const char *pathPtr), {
	const fs = globalThis['scummvmLocalFs'];
	const node = fs ? fs.lookup(UTF8ToString(pathPtr)) : null;
	return node ? (node.kind === 'dir' ? 2 : 1) : 0;
});

// 1 when the folder `name` is not mounted and the page may ask the browser for it now (a recent click)
EM_JS(int, _localFsCanRestore, (const char *namePtr), {
	const fs = globalThis['scummvmLocalFs'];
	return fs && fs.canRestore && fs.canRestore(UTF8ToString(namePtr)) ? 1 : 0;
});

// Asks the browser again for a folder picked on an earlier visit; 1 when it is mounted afterwards
EM_ASYNC_JS(int, _localFsRestore, (const char *namePtr), {
	const fs = globalThis['scummvmLocalFs'];
	return fs && fs.restore && await fs.restore(UTF8ToString(namePtr)) ? 1 : 0;
});

// One line per child: 'd' or 'f', then the name. Caller frees.
EM_JS(char *, _localFsList, (const char *pathPtr), {
	const fs = globalThis['scummvmLocalFs'];
	const node = fs ? fs.lookup(UTF8ToString(pathPtr)) : null;
	if (!node || node.kind !== 'dir')
		return 0;
	let lines = "";
	for (const [name, child] of node.children)
		lines += (child.kind === 'dir' ? 'd' : 'f') + name + '\n';
	return stringToNewUTF8(lines);
});

EM_ASYNC_JS(int, _localFsOpen, (const char *pathPtr), {
	const fs = globalThis['scummvmLocalFs'];
	const node = fs ? fs.lookup(UTF8ToString(pathPtr)) : null;
	if (!node || node.kind !== 'file')
		return -1;
	try {
		const file = node.file || await node.handle.getFile();
		const id = fs.nextId++;
		fs.open[id] = file;
		return id;
	} catch (e) {
		console.error('local-fs open', e);
		return -1;
	}
});

EM_JS(double, _localFsSize, (int id), {
	const fs = globalThis['scummvmLocalFs'];
	const file = fs ? fs.open[id] : null;
	return file ? file.size : -1;
});

EM_ASYNC_JS(int, _localFsRead, (int id, double offset, byte *dst, int length), {
	const fs = globalThis['scummvmLocalFs'];
	const file = fs ? fs.open[id] : null;
	if (!file)
		return -1;
	try {
		const buffer = await file.slice(offset, offset + length).arrayBuffer();
		Module.writeArrayToMemory(new Uint8Array(buffer), dst);
		return buffer.byteLength;
	} catch (e) {
		console.error('local-fs read', e);
		return -1;
	}
});

EM_JS(void, _localFsClose, (int id), {
	const fs = globalThis['scummvmLocalFs'];
	if (fs)
		delete fs.open[id];
});

class LocalFsReadStream : public Common::SeekableReadStream {
public:
	LocalFsReadStream(int id, int64 size) : _id(id), _size(size), _pos(0), _eos(false), _err(false), _useCounter(0) {}
	~LocalFsReadStream() override {
		for (uint i = 0; i < kBlockCount; i++)
			delete[] _blocks[i].data;
		_localFsClose(_id);
	}

	uint32 read(void *dataPtr, uint32 dataSize) override;
	bool eos() const override { return _eos; }
	bool err() const override { return _err; }
	void clearErr() override { _eos = false; _err = false; }
	int64 pos() const override { return _pos; }
	int64 size() const override { return _size; }
	bool seek(int64 offset, int whence = SEEK_SET) override;

private:
	static const uint32 kBlockSize = 256 * 1024;
	static const uint kBlockCount = 4;
	struct Block {
		int64 start = -1;
		uint32 length = 0;
		uint32 lastUse = 0;
		byte *data = nullptr;
	};
	const Block *fetchBlock(int64 start);

	int _id;
	int64 _size, _pos;
	bool _eos, _err;
	uint32 _useCounter;
	Block _blocks[kBlockCount];
};

const LocalFsReadStream::Block *LocalFsReadStream::fetchBlock(int64 start) {
	Block *slot = &_blocks[0];
	for (uint i = 0; i < kBlockCount; i++) {
		if (_blocks[i].start == start) {
			_blocks[i].lastUse = ++_useCounter;
			return &_blocks[i];
		}
		if (_blocks[i].lastUse < slot->lastUse)
			slot = &_blocks[i];
	}
	if (!slot->data)
		slot->data = new byte[kBlockSize];
	const uint32 length = (uint32)MIN<int64>(kBlockSize, _size - start);
	if (_localFsRead(_id, (double)start, slot->data, (int)length) != (int)length) {
		slot->start = -1;
		slot->lastUse = 0;
		return nullptr;
	}
	slot->start = start;
	slot->length = length;
	slot->lastUse = ++_useCounter;
	return slot;
}

uint32 LocalFsReadStream::read(void *dataPtr, uint32 dataSize) {
	byte *out = (byte *)dataPtr;
	uint32 done = 0;
	while (done < dataSize) {
		if (_pos >= _size) {
			_eos = true;
			break;
		}
		const uint32 want = (uint32)MIN<int64>(dataSize - done, _size - _pos);
		if (want >= kBlockSize) {
			// Large read: one JS call, no cache
			if (_localFsRead(_id, (double)_pos, out + done, (int)want) != (int)want) {
				_err = true;
				break;
			}
			_pos += want;
			done += want;
			continue;
		}
		const int64 blockStart = _pos - _pos % kBlockSize;
		const Block *block = fetchBlock(blockStart);
		if (!block) {
			_err = true;
			break;
		}
		const uint32 offset = (uint32)(_pos - blockStart);
		const uint32 n = MIN<uint32>(want, block->length - offset);
		memcpy(out + done, block->data + offset, n);
		_pos += n;
		done += n;
	}
	return done;
}

bool LocalFsReadStream::seek(int64 offset, int whence) {
	int64 newPos;
	if (whence == SEEK_SET)
		newPos = offset;
	else if (whence == SEEK_CUR)
		newPos = _pos + offset;
	else
		newPos = _size + offset;
	if (newPos < 0 || newPos > _size)
		return false;
	_pos = newPos;
	_eos = false;
	return true;
}

LocalFilesystemNode::LocalFilesystemNode(const Common::String &path, const Common::String &displayName, Type type)
	: _path(path), _displayName(displayName), _type(type) {}

LocalFilesystemNode::LocalFilesystemNode(const Common::String &path) {
	_path = Common::normalizePath(path, '/');
	_displayName = Common::lastPathComponent(_path, '/');
	_type = (Type)_localFsStat(_path.c_str());
	if (_type == kMissing && _path.hasPrefix(LOCAL_FS_PATH "/")) {
		// A folder picked on an earlier visit is mounted again only after a user gesture (see web-build.md)
		const Common::String rest = _path.substr(sizeof(LOCAL_FS_PATH "/") - 1);
		const size_t slash = rest.findFirstOf('/');
		const Common::String root = slash == Common::String::npos ? rest : rest.substr(0, slash);
		if (!root.empty() && _localFsCanRestore(root.c_str()) && _localFsRestore(root.c_str()))
			_type = (Type)_localFsStat(_path.c_str());
	}
}

AbstractFSNode *LocalFilesystemNode::getChild(const Common::String &n) const {
	assert(!n.contains('/'));
	return new LocalFilesystemNode(_path + "/" + n);
}

bool LocalFilesystemNode::getChildren(AbstractFSList &list, ListMode mode, bool hidden) const {
	if (_type != kDirectory)
		return false;
	char *lines = _localFsList(_path.c_str());
	if (!lines)
		return false;
	const char *p = lines;
	while (*p) {
		const char *end = strchr(p, '\n');
		const bool isDir = *p == 'd';
		const Common::String name(p + 1, end);
		p = end + 1;
		if (!hidden && name.hasPrefix("."))
			continue;
		if ((mode == Common::FSNode::kListFilesOnly && isDir) || (mode == Common::FSNode::kListDirectoriesOnly && !isDir))
			continue;
		list.push_back(new LocalFilesystemNode(_path + "/" + name, name, isDir ? kDirectory : kFile));
	}
	free(lines);
	return true;
}

AbstractFSNode *LocalFilesystemNode::getParent() const {
	// _path is normalized and starts with LOCAL_FS_PATH, so it has at least one '/'
	const char *start = _path.c_str();
	const char *end = start + _path.size();
	while (end > start && *(end - 1) != '/')
		end--;
	const Common::String parent = end - 1 == start ? Common::String("/") : Common::String(start, end - 1);
	return g_system->getFilesystemFactory()->makeFileNodePath(parent);
}

Common::SeekableReadStream *LocalFilesystemNode::createReadStream() {
	if (_type != kFile)
		return nullptr;
	const int id = _localFsOpen(_path.c_str());
	if (id < 0) {
		warning("LocalFilesystemNode: cannot open %s", _path.c_str());
		return nullptr;
	}
	return new LocalFsReadStream(id, (int64)_localFsSize(id));
}

#endif
