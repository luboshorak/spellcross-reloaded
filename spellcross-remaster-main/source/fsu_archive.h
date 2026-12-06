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
// class FSUarchive - Loading Spellcross FSU units graphics resource archive.
// It loads all resources from FSU, decompresses LZW compressed sprites
// and stores the sprites to lists. IT can take some time to decode'em as there 
// are a lot of them (>20000).
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#ifndef fsu_archiveH
#define fsu_archiveH
//---------------------------------------------------------------------------
#include "LZ_spell.h"
#include "sprites.h"
#include <vector>
#include <fstream>
#include <string>
#include <functional>

class FSU_sprite
{
public:
	char name[4];
	int y_size;
	int y_ofs;
	// used range of pixels
	int x_min;
	int x_max;
	// sprite data
	uint8_t* data;

	FSU_sprite();
	~FSU_sprite();
	void Render(uint8_t* buffer, uint8_t* buf_end, int buf_x_pos, int buf_y_pos, int buf_x_size, uint8_t* shadow_filter,uint8_t* filter=NULL,int zoom=1);
};

class FSU_resource
{
public:
	// unit tag name
	char name[6];
	// unit data offset in FSU
	uint32_t offset;
	// total sprites count
	uint16_t tot_sprites;
	// sprite list
	std::vector<FSU_sprite*> list;

	class Txy{
	public:
		int x;
		int y;
		Txy() {x = 0; y = 0;};
		Txy(int xx, int yy) {x=xx;y=yy;};
	};
	
	// --- sorted sprites groups (standing, moving, animation, ...)
	struct {
		// slopes available (only for tanks, otherwise 1)
		int slopes;
		// azimuths available
		int azimuths;
		// standing unit (flesh ones) or tanks (no animations) [slope][azimuth]
		FSU_sprite** lists['M' - 'A' + 1];
		// fire origin [slope][azimuth]
		std::vector<Txy> fire_origin['M' - 'A' + 1];
		// turret (unit) center for fire azimuth calculation
		Txy fire_center['M' - 'A' + 1];
	} stat;
	
	struct {
		// frames count
		int frames;
		// azimuths count
		int azimuths;
		int slopes; /* alternative to azimuths, used only for hell cavalery */
		// lists of sprites [azimuth/slope][frame]
		FSU_sprite*** lists;
		// fire origin [azimuth/slope]
		std::vector<Txy> fire_origin;
		// turret (unit) center for fire azimuth calculation
		Txy fire_center;
	} anim;	

	Txy GetStatFireOriginMean(int slope);
	Txy GetAnimFireOriginMean();
	int GetAnimAzim(double angle);
	double GetAnimAngle(int azim);
	int GetStaticAzim(double angle);
	double GetStaticAngle(int azim);
	int GetStaticFireAzim(int slope,double angle);
	int GetAnimFireAzim(double angle);

	FSU_resource();
	~FSU_resource();
};


class FSUarchive{
	private:
		// graphics resource list
		std::vector<FSU_resource*> list;		
		
		int LoadResource(uint8_t* data, int rid, FSU_resource* res, LZWexpand* delz);
		int LoadResourceGroup(uint8_t* data, int first, int count, int step, std::vector<FSU_resource*> *list,std::function<void(std::string)> status_item=NULL);

		std::wstring aux_data_path;

	public:
		int xmin;
		int xmax;
		int ymin;
		int ymax;

		int GetCount();
		std::wstring GetAuxDataPath() {return(aux_data_path);};

		FSUarchive(std::wstring &path,std::function<void(std::string)> status_item=NULL,std::function<void(size_t,size_t)> status_progress=nullptr);
		~FSUarchive();
		FSU_resource* GetResource(const char* name);
		int SaveAuxData(std::wstring path);
		int LoadAuxData(std::wstring path);
};


#endif

