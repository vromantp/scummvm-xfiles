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

#ifndef LOCAL_FILESYSTEM_H
#define LOCAL_FILESYSTEM_H

#include "backends/fs/abstract-fs.h"

#define LOCAL_FS_PATH "/local"

/**
 * Read-only node for a folder the user picked in the browser (dists/emscripten/custom_shell.html).
 * The folder tree is indexed in JavaScript (globalThis.scummvmLocalFs); file data is read by byte range.
 */
class LocalFilesystemNode : public AbstractFSNode {
public:
	enum Type { kMissing = 0, kFile = 1, kDirectory = 2 };

	LocalFilesystemNode(const Common::String &path);

	bool exists() const override { return _type != kMissing; }
	Common::U32String getDisplayName() const override { return _displayName; }
	Common::String getName() const override { return _displayName; }
	Common::String getPath() const override { return _path; }
	bool isDirectory() const override { return _type == kDirectory; }
	bool isReadable() const override { return exists(); }
	bool isWritable() const override { return false; }

	AbstractFSNode *getChild(const Common::String &n) const override;
	bool getChildren(AbstractFSList &list, ListMode mode, bool hidden) const override;
	AbstractFSNode *getParent() const override;

	Common::SeekableReadStream *createReadStream() override;
	Common::SeekableWriteStream *createWriteStream(bool atomic) override { return nullptr; }
	bool createDirectory() override { return false; }

protected:
	LocalFilesystemNode(const Common::String &path, const Common::String &displayName, Type type);

	Common::String _path;
	Common::String _displayName;
	Type _type;
};

#endif
