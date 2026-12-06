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
// Unsorted Spellcross data handling routines.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#pragma once

#include "windows.h"
#include "cstdint"
#include <vector>
#include <list>
#include <string>
#include <unordered_map>
#include "fs_archive.h"
#include "fsu_archive.h"
#include "sprites.h"
#include "spell_units.h"
#include "spell_font.h"
#include "spell_graphics.h"
#include "spell_sound.h"
#include "spell_midi.h"
#include "spell_texts.h"
#include "spell_video.h"

//using namespace std;

class SpellDefCmd
{
	public:
		// command name string
		std::string name;		
		vector<std::string> *parameters;
		std::string comment;
		std::string full_command;

		SpellDefCmd(std::string command, std::string params, std::string comment);
		~SpellDefCmd();
};

class SpellDefSection
{
private:
	vector<SpellDefCmd*> list;

public:
	SpellDefSection();
	~SpellDefSection();
		
	void Add(SpellDefCmd* cmd);
	int Size();
	SpellDefCmd* operator[](int index);
	vector<SpellDefCmd*> &GetData();
};

class SpellDEF
{
	private: 
		string data;

	public:
		SpellDEF(string str);
		SpellDEF(wstring &path);
		SpellDEF(uint8_t *data, int size);
		~SpellDEF();

		SpellDefSection *GetSection(std::string section);
};

class SpellClassFileRec
{
private:
public:
	int index;
	vector<string> head;
	vector<string> items;
};

class SpellClassFile
{
private:
public:
	vector<SpellClassFileRec> list;
	SpellClassFile(string text,string regexp_head,int reg_index_item=-1);
};


class SpellStringTableRec
{
private:
public:
	string label;
	string raw;
	wstring text;
	SpellStringTableRec(string label, string raw, wstring text);
};
class SpellStringTable
{
private:
	string raw_text;
	string lang;
public:
	SpellStringTable(FSarchive *fs, string name);
	string &GetRaw();
	
	vector<SpellStringTableRec> list;
};




struct SpellDataFiles
{
	std::wstring data_root;
	std::wstring cd_root;
	std::wstring common_fs;
	std::wstring terrain_t11_fs;
	std::wstring terrain_pust_fs;
	std::wstring terrain_devast_fs;
	std::wstring units_fsu;
	std::wstring texts_fs;
	std::wstring info_fs;
	std::wstring samples_fs; // optional; empty = silent SFX mode
	std::wstring music_fs;   // optional; empty = silent music mode
};

class SpellData
{
private:
	int GenerateSpecialTiles();
	int LoadAuxGraphics(FSarchive* fs,std::function<void(std::string)> status_item=NULL);

	SpellLang text_language = SpellLang::CZE;
	FSarchive* common_fs;
	FSarchive* terrain_fs;
	// Original retail CP895 tables, grouped by COMMON.FS resource stem.
	std::unordered_map<std::string, std::vector<std::string>> original_language_tables;

public:
	FSarchive* GetCommonFS() { return common_fs; }
	SpellLang GetTextLanguage() const { return text_language; }
	std::string GetOriginalText(const char* resource_stem, size_t index) const;
	// data paths
	std::wstring data_path;
	std::wstring cd_data_path;

	// terrains data array
	vector<Terrain*> terrain;
	// special tile graphics
	struct {
		Sprite select[13];
		Sprite grid[13];
		Sprite solid[13];
	} special;
	// units graphics (FSU)
	FSUarchive *units_fsu;
	// units
	SpellUnits* units;
	// palettes
	uint8_t map_pal[256][3]; /* map environment common pal (index: 128 - 255) */
	uint8_t strategy_pal[256][3]; /* strategic screens and VM_* resources */
	// fonts
	SpellFont* font;
	SpellFont* font7;
	// generic graphics
	SpellGraphics gres;
	// last path
	wstring spell_data_root;
	// info.fs
	FSarchive* info;
	// sound stuff
	SpellSounds* sounds;
	// sound stuff
	SpellMIDI* midi;
	// texts.fs
	SpellTexts* texts;
	// L2 object class parameters
	SpellL2classes *L2_classes;
	// unit bonuses (BONUSES.DEF)
	UnitBonuses *unit_bonuses;
	// videos
	SpellVideoResources *videos;


	SpellData(const SpellDataFiles& files, wstring& spec_path,std::function<void(std::string)> status_list=NULL,std::function<void(std::string)> status_item=NULL,std::function<void(size_t,size_t)> status_progress=nullptr);
	SpellData(wstring& data_path,wstring& cd_data_path,wstring& spec_path,std::function<void(std::string)> status_list=NULL,std::function<void(std::string)> status_item=NULL);
	~SpellData();	
	Terrain* GetTerrain(const char* name);
	Terrain* GetTerrain(int index);
	int GetTerrainCount();
	int BuildSpriteContextOfMaps(wstring folder,string terrain_name,std::function<void(std::string)> status_cb);	
	int BuildHouseObjectsOfMaps(wstring folder,string terrain_name,std::function<void(std::string)> status_cb);
};






