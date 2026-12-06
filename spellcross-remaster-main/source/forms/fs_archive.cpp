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


#include "fs_archive.h"
#include "other.h"
#include <cstdint>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cctype>

using namespace std;


static std::string str_to_lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)std::tolower(c); });
	return s;
}


// Heuristic check whether a buffer looks like Spellcross LZ (LZW) stream.
// Spellcross LZ starts with:
//   u16 initial_dict_len
//   u8  initial_bitwidth
//   [optional initial dictionary bytes when initial_dict_len < 0x100]
// followed by bitstream.
//
// We keep this check conservative; it's used only as a *secondary* pass
// when DELZ_* is enabled, to handle rare nested/double-packed LZ streams.
static bool looks_like_spellcross_lz(const uint8_t* buf, size_t len)
{
	if(!buf || len < 4)
		return false;

	// little-endian u16
	uint16_t dict_len = (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
	uint8_t bw = buf[2];

	// dictionary length: in practice 256 or 512 are common, but keep wider safety band
	if(dict_len < 2 || dict_len > 512)
		return false;

	// bit width is typically 9..12 in LZW variants; keep a safe band
	if(bw < 8 || bw > 13)
		return false;

	// header size: 2 bytes dict_len + 1 byte bw + optional dict bytes
	size_t hdr = 3;
	if((dict_len & 0x100) == 0)
		hdr += (size_t)dict_len;

	if(hdr >= len)
		return false;

	// cheap sanity: the bitstream part should have at least 1 byte
	return (len - hdr) >= 1;
}

// load entire archive file
FSarchive::FSarchive(wstring path, int options)
{
	m_lzw = NULL;
	m_options = 0;
	m_fs_name = std::filesystem::path(path).filename().string();
	Append(path, options);
}

// load more data to FS archive object
void FSarchive::Append(wstring path,int options)
{
	// try to open FS archive
	m_file_path = path;
	ifstream fr(path,ios::in | ios::binary);
	if(!fr)
		throw runtime_error(string_format("Cannot open \"%ls\"!",path.c_str()));

	// init options + LZW decoder
	// NOTE: Options may vary between Append() calls (different FS archives). We keep a UNION of options
	// for later lazy loading (LoadFile), otherwise a later Append(NO_LOAD) could accidentally disable deLZ.
	int append_options = options;
	m_options |= options;
	if((m_options & (Options::DELZ_ALL | Options::DELZ_LZ | Options::DELZ_LZ0)) && !m_lzw)
	{
		m_lzw = new LZWexpand(1000000);
		if(!m_lzw)
			throw runtime_error("Cannot create LZW decoder!");
	}

	// get count of files in archive
	uint32_t count;
	fr.read((char*)&count,sizeof(uint32_t));

	// rellocate file list
	m_files.reserve(m_files.size() + count);

	for(int i = 0; i < count; i++)
	{	
		// make file record
		FSfile *file = new FSfile();
		
		//read file name
		char name[14];
		std::memset(name,'\0',14);
		fr.read(name,13);
		file->name = name;
		
		// get file offset
		uint32_t afofs;
		fr.read((char*)&afofs,sizeof(uint32_t));

		// get file len
		uint32_t aflen;
		fr.read((char*)&aflen,sizeof(uint32_t));

		// file position and size on FS
		file->file_size = aflen;
		file->file_pos = afofs;

		if(append_options & FSarchive::Options::NO_LOAD)
		{
			// no load data mode - just store file params:
			file->is_loaded = false;
		}
		else
		{
			// load data mode:
			file->is_loaded = true;
			
			// copy file data to buffer		
			file->data.resize(aflen);
			streampos next = fr.tellg();
			fr.seekg(afofs);
			fr.read((char*)file->data.data(),aflen);
			fr.seekg(next);

	// optional deLZ of known types
			if(m_lzw)
			{
				std::string ext = str_to_lower(std::filesystem::path(name).extension().string());
				if(((m_options & (Options::DELZ_ALL | Options::DELZ_LZ)) && ext == ".lz")
					|| ((m_options & (Options::DELZ_ALL | Options::DELZ_LZ0)) && ext == ".lz0"))
				{				
					// Some assets may be nested/double-packed: FS contains *.LZ, first
					// deLZ produces another Spellcross LZ stream (often without the .LZ extension).
					// Decode repeatedly while the output still looks like Spellcross LZ.
					std::vector<uint8_t> cur = file->data;
					const int kMaxDepth = 4;
					for(int depth = 0; depth < kMaxDepth; depth++)
					{
						auto &dec = m_lzw->Decode(cur.data(), cur.data() + cur.size());
						if(dec.empty())
						{
							delete file;
							throw std::runtime_error(string_format("DeLZ of file \"%s\" failed!",name));
						}
						cur = dec;
						if(!looks_like_spellcross_lz(cur.data(), cur.size()))
							break;
					}
					file->data = cur;
				}
			}
		}

		// store file data to list
		m_files.push_back(file);
	}

	// close file
	fr.close();
}

// load file data for given file record if not loaded before
int FSarchive::LoadFile(FSfile *fsfile)
{
	if(fsfile->is_loaded)
		return(0);

	// try open FS archive
	ifstream fr(m_file_path,ios::in | ios::binary);
	if(!fr)
		return(1);

	// load file data to buffer
	fsfile->data.resize(fsfile->file_size);	
	fr.seekg(fsfile->file_pos);
	fr.read((char*)fsfile->data.data(),fsfile->file_size);
	fr.close();
	
	// Ensure LZW decoder for lazy deLZ
	if(!m_lzw && (m_options & (Options::DELZ_ALL | Options::DELZ_LZ | Options::DELZ_LZ0)))
	{
		m_lzw = new LZWexpand(1000000);
		if(!m_lzw)
			return(1);
	}

	// optional deLZ of known types
	if(m_lzw)
	{
		std::string ext = str_to_lower(std::filesystem::path(fsfile->name).extension().string());
		if(((m_options & (Options::DELZ_ALL | Options::DELZ_LZ)) && ext == ".lz")
			|| ((m_options & (Options::DELZ_ALL | Options::DELZ_LZ0)) && ext == ".lz0"))
		{
			std::vector<uint8_t> cur = fsfile->data;
			const int kMaxDepth = 4;
			for(int depth = 0; depth < kMaxDepth; depth++)
			{
				auto& dec = m_lzw->Decode(cur.data(), cur.data() + cur.size());
				if(dec.empty())
					return(1);
				cur = dec;
				if(!looks_like_spellcross_lz(cur.data(), cur.size()))
					break;
			}
			fsfile->data = cur;
		}
	}

	// mark file as loaded
	fsfile->is_loaded = true;

	return(0);
}

// free loaded file data (will be reloaded on next access)
int FSarchive::FreeFileData(FSfile* fsfile)
{
	if(!fsfile)
		return(1);
	fsfile->data.clear();
	fsfile->is_loaded = false;
	return(0);
}

// free loaded file data (will be reloaded on next access)
int FSarchive::FreeFileData(std::string name)
{
	return(FreeFileData(name.c_str()));
}
// free loaded file data (will be reloaded on next access)
int FSarchive::FreeFileData(const char *name)
{
	for(auto& file : m_files)
	{
		if(_strcmpi(file->name.c_str(),name) == 0)
		{
			FreeFileData(file);
			return(0);
		}
	}
	return(1);
}
// free loaded file data (will be reloaded on next access)
int FSarchive::FreeFileData(int id)
{
	if(id < 0 || id >= m_files.size())
		return(1);
	return(FreeFileData(m_files[id]));
}


// clear archive data
FSarchive::~FSarchive()
{
	for(auto & file : m_files)
		delete file;
	m_files.clear();

	if(m_lzw)
		delete m_lzw;
}

// return files count
int FSarchive::Count()
{
	return((int)m_files.size());
}

// return all files
std::vector<FSarchive::FSfile*> &FSarchive::GetFiles()
{
	return(m_files);
}

// get file by name
int FSarchive::GetFile(string &name,uint8_t** data,int* size)
{
	return(GetFile(name.c_str(), data, size));
}
int FSarchive::GetFile(const char* name, uint8_t** data, int* size)
{
	for(auto & file : m_files)
	{
		if (_strcmpi(file->name.c_str(), name) == 0)
		{
			if(!file->is_loaded)
			{
				// load file data first
				if(LoadFile(file))
					return(1);
			}
			
			// file loaded - just return
			if(data)
				*data = file->data.data();
			if(size)
				*size = file->data.size();
			return(0);
		}
	}
	return(1);
}

// get file by name
string FSarchive::GetFile(string &name)
{
	return(GetFile(name.c_str()));
}
string FSarchive::GetFile(const char* name)
{
	string text;
	uint8_t* data;
	int size;
	if(GetFile(name, &data, &size))
		return(text);
	text.resize(size);
	memcpy(&text[0],data,size);
	return(text);
}

// get file by order index (zero based)
int FSarchive::GetFile(int id, uint8_t** data, int* size, const char **name)
{	
	if (id >= m_files.size())
		return(1);
	if(LoadFile(m_files[id]))
		return(1);
	if (data)
		*data = m_files[id]->data.data();
	if (size)
		*size = m_files[id]->data.size();
	if (name)
		*name = m_files[id]->name.c_str();
	return(0);
}

// get name of file index
const char* FSarchive::GetFileName(int id)
{
	if(id >= m_files.size())
		return("");
	return(m_files[id]->name.c_str());
}

// get name of FS archive
std::string FSarchive::GetFSname(bool with_extension)
{
	if(with_extension)
		return(m_fs_name);
	else
		return(std::filesystem::path(m_fs_name).replace_extension().string());
}

// get wildcard filtered file names
std::vector<std::string> FSarchive::GetFileNames(std::string wild)
{
	std::vector<std::string> list;
	for(auto &file: m_files)
		if(wildcmp(wild.c_str(),file->name.c_str()))
			list.push_back(file->name);
	return(list);
}