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

#include "spell_filter.h"

//#include <filesystem>
#include <fstream>
#include <algorithm>

using namespace std;

// create filter record
SpellFilterRec::SpellFilterRec(uint8_t* data,string name)
{
    this->name = name;
    memcpy(filter,data,256);
}
// make default filter
SpellFilterRec::SpellFilterRec(string name)
{
    this->name = name;
    for(unsigned i = 0; i <= 255; i++)
		filter[i] = (uint8_t)i;
}
// craete custom filter from palette and [R,G,B] weights <0.0;2.0>
void SpellFilterRec::SetFilter(uint8_t* pal,string name,double red,double green,double blue)
{	
	// make list of desired colors
	uint8_t color[256][3];
	for(int k = 0; k < 256; k++)
	{
		color[k][0] = (std::min)((unsigned)((std::min)(red,1.0)*pal[k*3 + 0] + 100.0*(std::max)(red-1.0,0.0)),255u);
		color[k][1] = (std::min)((unsigned)((std::min)(green,1.0)*pal[k*3 + 1] + 100.0*(std::max)(green-1.0,0.0)),255u);
		color[k][2] = (std::min)((unsigned)((std::min)(blue,1.0)*pal[k*3 + 2] + 100.0*(std::max)(blue-1.0,0.0)),255u);
	}
	
	// make default noll filter
	for(unsigned k = 0; k < 256; k++)
		filter[k] = k;

	// look for closest available color in input palette (that's how spellcross filters work)
	for(int k = 0; k < 256; k++)
	{
		if(k >= 240 && k < 250)
			continue; // skip water cycle.pal

		int best_dev = 1<<30;
		unsigned best_id  = k;
		for(int m = 0; m < 256; m++)
		{
			if(m >= 240 && m < 250)
				continue; // skip water cycle.pal
			
			int dev = 0;
			for(int c = 0; c < 3; c++)
				dev += abs((int)color[k][c] - (int)pal[m*3 + c])*abs((int)color[k][c] - (int)pal[m*3 + c]);
			if(dev < best_dev)
			{
				best_dev = dev;
				best_id = m;
			}
		}
		filter[k] = best_id;
	}
}

// save filter to Spellcross filter file (256 bytes long)
int SpellFilterRec::SaveFilter(wstring& path)
{
	ofstream fw(path,ios::out | ios::binary);
	if(!fw.is_open())
		return(1);
	fw.write((char*)filter, sizeof(filter));
	fw.close();
	return(0);
}


// make default void filter
SpellFilters::SpellFilters()
{
    // make void filter as first item in the list    
	list.emplace_back(new SpellFilterRec("nullfilter"));
	nullpal = list.back()->filter;

	// make temp filter (for generation of new ones)
	list.emplace_back(new SpellFilterRec("New Filter *"));
	temppal = list.back()->filter;
	
	// default fast links
	darkpal = nullpal;
	darkpal2 = nullpal;
	darker = nullpal;
	redpal = nullpal;
	bluepal = nullpal;
	dbluepal = nullpal;
	goldpal = nullpal;
}
// cleanup filters
SpellFilters::~SpellFilters()
{
	for(auto & filter : list)
		delete filter;
	list.clear();
}

// add new filter to the list
void SpellFilters::AddFilter(uint8_t* data,const char* name)
{
    // add new iterm hoping size of data is 256
	auto filter = new SpellFilterRec(data,string(name));	
	auto item = list.insert(list.begin()+1,filter);
	
	// try assign fast link
	if(!_strcmpi(name,"darkpal.pal"))
		darkpal = filter->filter;
	else if(!_strcmpi(name,"darkpal2.pal"))
		darkpal2 = filter->filter;
	else if(!_strcmpi(name,"darker.pal"))
		darker = filter->filter;
	else if(!_strcmpi(name,"bluepal.pal"))
		bluepal = filter->filter;
	else if(!_strcmpi(name,"dbluepal.pal"))
		dbluepal = filter->filter;
	else if(!_strcmpi(name,"redpal.pal"))
		redpal = filter->filter;
	else if(!_strcmpi(name,"goldpal.pal"))
		goldpal = filter->filter;
}

// get temp work filter
SpellFilterRec* SpellFilters::GetTempFilter()
{
	return(list.back());
}
