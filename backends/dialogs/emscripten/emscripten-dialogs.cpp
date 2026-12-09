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

#define FORBIDDEN_SYMBOL_EXCEPTION_FILE

#include "common/scummsys.h"

#if defined(__EMSCRIPTEN__) && defined(USE_SYSDIALOGS)

#include "backends/dialogs/emscripten/emscripten-dialogs.h"
#include "backends/fs/emscripten/local-fs.h"

#include <emscripten.h>

// The picked folder's name, "" on cancel, 0 when no picker could be shown. Caller frees.
EM_ASYNC_JS(char *, _localFsPickFolder, (), {
	const fs = globalThis['scummvmLocalFs'];
	if (!fs || !fs.pickFolder)
		return 0;
	const name = await fs.pickFolder();
	return name === null ? 0 : stringToNewUTF8(name);
});

Common::DialogManager::DialogResult EmscriptenDialogManager::showFileBrowser(const Common::U32String &title, Common::FSNode &choice, bool isDirBrowser) {
	// The browser can only hand over folders here; files use ScummVM's own browser
	if (!isDirBrowser)
		return kDialogError;

	char *name = _localFsPickFolder();
	endDialog();
	if (!name)
		return kDialogError;
	const Common::String folder(name);
	free(name);
	if (folder.empty())
		return kDialogCancel;

	choice = Common::FSNode(Common::Path(LOCAL_FS_PATH "/" + folder, '/'));
	return kDialogOk;
}

#endif
