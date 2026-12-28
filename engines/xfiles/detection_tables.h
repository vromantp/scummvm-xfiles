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

namespace XFiles {

const PlainGameDescriptor xfilesGames[] = {
	{ "xfiles", "The X-Files Game" },
	{ 0, 0 }
};

const ADGameDescription gameDescriptions[] = {
	// English, Windows, 7 CDs. The CDs go in subdirectories cd1 ... cd7 of the installation.
	{
		"xfiles",
		nullptr,
		AD_ENTRY2s("XFiles.hdb", "a87bbe0f3b51856303386db083c0321b", 6042472,
				   "XFiles.gam", "1de1e4d2a05c5185605232caee341661", 154656),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO3(GUIO_NOMIDI, GAMEOPTION_WIDESCREEN, GAMEOPTION_HINTS)
	},

	// French, Windows, 7 CDs. Database and script are the same files as the German release; only XFilesT.dll
	// (the texts) tells them apart.
	{
		"xfiles",
		nullptr,
		AD_ENTRY3s("XFiles.hdb", "de4e775a71d05ba0b5c5c7b0d71d6b3a", 6074064,
				   "XFiles.gam", "9fc99da2d65bee17e6bd9cf1f7b3fd59", 155544,
				   "XFilesT.dll", "76dea3991dc62f103a9abe6933ca2a89", 84480),
		Common::FR_FRA,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO3(GUIO_NOMIDI, GAMEOPTION_WIDESCREEN, GAMEOPTION_HINTS)
	},

	// German, Windows, 7 CDs.
	{
		"xfiles",
		nullptr,
		AD_ENTRY3s("XFiles.hdb", "de4e775a71d05ba0b5c5c7b0d71d6b3a", 6074064,
				   "XFiles.gam", "9fc99da2d65bee17e6bd9cf1f7b3fd59", 155544,
				   "XFilesT.dll", "37ea91c1e0aca4e03a8fc4b19ee37933", 84480),
		Common::DE_DEU,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO3(GUIO_NOMIDI, GAMEOPTION_WIDESCREEN, GAMEOPTION_HINTS)
	},

	// Spanish, Windows, 7 CDs.
	{
		"xfiles",
		nullptr,
		AD_ENTRY3s("XFiles.hdb", "de4e775a71d05ba0b5c5c7b0d71d6b3a", 6074064,
				   "XFiles.gam", "9fc99da2d65bee17e6bd9cf1f7b3fd59", 155544,
				   "XFilesT.dll", "3c8976dfadffb74e4a8cf429de5f5b24", 82432),
		Common::ES_ESP,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO3(GUIO_NOMIDI, GAMEOPTION_WIDESCREEN, GAMEOPTION_HINTS)
	},

	// Italian, Windows, 7 CDs.
	{
		"xfiles",
		nullptr,
		AD_ENTRY3s("XFiles.hdb", "de4e775a71d05ba0b5c5c7b0d71d6b3a", 6074064,
				   "XFiles.gam", "9fc99da2d65bee17e6bd9cf1f7b3fd59", 155544,
				   "XFilesT.dll", "6cbb0cc3e8b032a942e629269d26f9d4", 81408),
		Common::IT_ITA,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO3(GUIO_NOMIDI, GAMEOPTION_WIDESCREEN, GAMEOPTION_HINTS)
	},

	AD_TABLE_END_MARKER
};

} // End of namespace XFiles
