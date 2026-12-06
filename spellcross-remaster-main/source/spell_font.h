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
// Spellcross font related stuff. Uses FONT_001.FNT file.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2022, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#pragma once

#include <vector>
#include <string>
#include "cstdint"

using namespace std;

class SpellFontSymbol
{
private:
    std::string name;
        
public:
    
    vector<vector<uint8_t>> pixels;
    
    SpellFontSymbol(int sym_h=1,int sym_w=2);
    SpellFontSymbol(uint8_t **buf,uint8_t* buf_end, int is_sfe20 = false);
    int GetWidth();
    int GetHeight();
    int IsBlank();
};

class SpellFont
{    
private:
    vector<SpellFontSymbol> m_symbols;
    int m_max_y;
    int m_max_x;
    int m_symbol_gap_x;
    string m_font_name;
    uint8_t *m_filter;
    int next_y;

public:    
    enum FontShadow : int
    {
        NONE = 0,
        DIAG,
        RIGHT_DOWN,
        DIAG2,
        DIAG3,
        SOLID
    };
    enum FontAlign : int
    {
        LEFT = 0,
        RIGHT
    };
    
    SpellFont(uint8_t* data,int len);
    SpellFont(std::wstring font_path);
    void SetFilter(uint8_t *filter);
    int Merge(SpellFont& font);
    int RenderSymbol(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,int code,int color,int bg_color=-1);    
    int Render(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,std::wstring text,int color,int bg_color=-1,FontShadow shadow=NONE,FontAlign align=LEFT);
    int Render(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,std::string text, int color,int bg_color=-1,FontShadow shadow=NONE,FontAlign align=LEFT);
    int Render(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,int x_limit,int y_limit,vector<std::string> text,vector<int> color,int bg_color,FontShadow shadow=NONE);
    int Render(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,int x_limit,int y_limit,vector<std::string> text,int color,int bg_color,FontShadow shadow=NONE);
    int Render(uint8_t* buffer,uint8_t* buf_end,int buf_x_size,int x_pos,int y_pos,int x_limit,int y_limit,std::string text,int color,int bg_color,FontShadow shadow=NONE);
    int GetNextY() {return(next_y);};
    int GetHeight();
    int GetSymbolWidth(wchar_t sym);
    int GetTextWidth(string &text);

    
};


