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
// LZW decoder/encoder for Spellcross. It is almost standard LZW, 
// but there are few changes. It is quite nasty code, but seems to work.
// It keeps dictionary buffer and local output data buffer allocated so
// it can be reused for many files, which is essential for decoding FSU 
// archive with 20000+ sprites.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#ifndef LZ_spellH
#define LZ_spellH
//---------------------------------------------------------------------------
#include <cstdint>
#include <vector>

// max dictionary len
#define DMLEN 4096
// max chunk len
#define CMLEN 4096


class LZWdictElem
{
public:
	int len;
	int ofs;
	uint8_t *data;
};

class LZWdct
{
	// initial dictionary
	LZWdictElem idict[DMLEN];
	int idict_len;
	// initial stream bitwidth
	int ibw;

	// maximum dictionary data size
	uint8_t *data;
	int data_used;
	
	public:
		LZWdct();
		~LZWdct();
		int Load(uint8_t** src, uint8_t* end);		
		int LZWreinitDict();

		int inline isclr(int code);

		int ins(LZWdictElem* ita, LZWdictElem* itb);
		LZWdictElem *get(int code);

		// current dictionary
		LZWdictElem cdict[DMLEN];
		int cdict_len;
		// current stream bitwidth
		int cbw;
};

class LZWexpand
{
private:
	// local output buffer
	std::vector<uint8_t> buffer;
	int output_size;

	// dictionary
	LZWdct dct;

	// bit stream bit offset
	int bofs;

	// static stuff to safe time
	uint8_t temp_chunk[CMLEN];

	int GetWord(uint8_t** dsrc, uint8_t* dend);

	int DecodeCore(uint8_t* dsrc,uint8_t* dend);

public:

	LZWexpand(int buf_size);
	~LZWexpand();
	
	int Decode(uint8_t* dsrc, uint8_t* dend, uint8_t** dest, int* dlen);
	std::vector<uint8_t> &Decode(uint8_t* dsrc,uint8_t* dend);

};





// Spellcross LZ encoder
#define DCMAXN 4096

typedef struct {
	uint8_t val;
	int pfx;
	int left;
	int right;
	int first;
}TDCitem;

class LZdct {
public:
	// initial dictionary
	int idn;
	int ibw;
	uint8_t idc[256];
	uint8_t map[256];

	// working dictionary
	int dcn;
	int bw;
	TDCitem dc[DCMAXN];

	LZdct(uint8_t* data,int len);
	void DCfillIDC(void);
	int DCadd(TDCitem* item);
	int DCfindAdd(TDCitem* item);
private:

};

class LZspell {
private:
	std::vector<uint8_t> data;
	//int dlen;
	int duse;
	int rlen;

	LZdct lzd;
	int LZmemAdd(int len);
	int LZbitPut(void** dsrc,int bw,int id);
	int LZputDC(void);
	int LZputItem(int id);
	int LZputClear(void);
	int Encode(uint8_t* sdat,int len);

public:
	LZspell(uint8_t* data,int len);
	LZspell(uint8_t* data,int len,std::vector<uint8_t> &lzdata);
	~LZspell(void);
	void LZgetData(uint8_t** lzdat,int* lzlen);

};





#endif
