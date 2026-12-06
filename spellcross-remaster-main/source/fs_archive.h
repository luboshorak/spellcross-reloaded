//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */

// Original provenance and historical license notice:
//=============================================================================
// class FSarchive - Loading Spellcross FS archive data to memory.
// Works only for *.FS files, but not *.FSU file!
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#pragma once

#include <vector>
#include <string>
#include <cstdint>
#include <filesystem>
#include "LZ_spell.h"

class FSarchive
{
	public:

		class Options
		{
		public:
			static constexpr int NONE = 0x00;
			static constexpr int DELZ_LZ = 0x01;
			static constexpr int DELZ_LZ0 = 0x02;
			static constexpr int DELZ_ALL = DELZ_LZ | DELZ_LZ0;
			static constexpr int NO_LOAD = 0x04; // do not load files data
		};

		class FSfile
		{
		public:
			bool is_loaded;
			std::streampos file_pos;
			uint32_t file_size;
			std::string name;
			std::vector<uint8_t> data;
		};		

		FSarchive(std::wstring path, int options=Options::NONE);
		void Append(std::wstring path,int options=Options::NONE);
		~FSarchive();		
		std::vector<FSfile*> &GetFiles();
		int GetFile(const char* name, uint8_t** data, int* size);
		int GetFile(std::string &name,uint8_t** data,int* size);
		int GetFile(int id, uint8_t** data, int* size, const char** name=NULL);		
		inline std::string GetFile(const char* name);
		std::string GetFile(std::string& name);
		int FreeFileData(const char* name);
		int FreeFileData(std::string name);
                int FreeFileData(int id);
                int Count();
                const char *GetFileName(int id);
                std::string GetFSname(bool with_extension=true);
                std::vector<std::string> GetFileNames(std::string wild="*");
                int DumpToFolder(const std::filesystem::path& folder, bool skip_existing=true, bool verify_existing=false, bool prune_stale=false);

	private:			
		
		int m_options;
		std::wstring m_file_path;
		std::string m_fs_name;
		LZWexpand* m_lzw;
		std::vector<FSfile*> m_files;
		int LoadFile(FSfile* fsfile);
		int FreeFileData(FSfile* fsfile);
};

