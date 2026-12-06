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

// -----------------------------------------------------------------------------
// Original code from the Spellcross Map Editor project:
// Copyright (c) 2021-2025 Stanislav Maslan (MIT).
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#pragma once

#include <string>
#include <tuple>
#include <array>
#include "fs_archive.h"
#include "spell_sound.h"



// video resource
class SpellVideoResource
{
public:
    SpellVideoResource(std::string name,FSarchive* fs) { this->name = name; this->fs = fs; };
    std::string name;
    FSarchive* fs;
};

// list of all found spellcross video resources
class SpellVideoResources
{
private:

    std::vector<SpellVideoResource> vid_list;
    std::vector<FSarchive*> fs_list; // list of loaded FS archives
    
public:

    SpellVideoResources(std::vector<std::wstring> folders);
    ~SpellVideoResources();

    std::vector<std::string> GetNames(std::string wild="*");

};


// vide file
class SpellVideo
{
private:

    enum class SpellVideoType {
        CAN = 1,
        DPK,
        DP2,
        SMK
    };

    SpellSample audio;
    vector<vector<uint8_t>> frames;
    vector<array<uint8_t, 256 * 3>> frame_palettes;
    uint8_t pal[256][3];
    int x_size;
    int y_size;
    double fps;
    SpellVideoType type;

    int DecodeCAN(uint8_t* data,int len);
    int DecodeDPK(uint8_t* data,int len);
    int DecodeDP2(uint8_t* dp2,int dp2_len,uint8_t* riff,int riff_len);
    int DecodeSMK(uint8_t* data, int len);

public:       
    
    SpellVideo(FSarchive *fs, std::string name);
    SpellVideo(std::wstring path);

    std::tuple<int,int> GetResolution();
    int GetFramesCount();
    int SaveFrames(std::wstring folder_path);
    uint8_t* GetFrame(int id);
    int GetFrameID(double time);
    uint8_t* GetPalette(int frame_id = -1);
    SpellSample *GetSound();
    bool isDPK() {return(type == SpellVideoType::DPK);};
    bool isCAN() { return(type == SpellVideoType::CAN); };
    bool isDP2() { return(type == SpellVideoType::DP2); };
    bool isSMK() { return(type == SpellVideoType::SMK); };


};
