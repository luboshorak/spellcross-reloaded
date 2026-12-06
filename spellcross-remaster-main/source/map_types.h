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
// Spellcross MAP related data types.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2022, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

#pragma once

#include <tuple>
#include <cmath>
#include <algorithm>
//#include "sprites.h"

#ifndef M_PI
#define M_PI 3.141592653589793238463
#endif

class MapXY
{
public:
	int x;
	int y;
	int IsSelected() const {return(x >= 0 && y >= 0);};
	int IsEqual(int x, int y) const {return(this->x == x && this->y == y);};
	MapXY() {x=-1;y=-1;};
	MapXY(int xpos, int ypos) { x=xpos;y=ypos; };
	void Clear() { x=-1;y=-1; };
	// geometric distance of tile
	double Distance(MapXY mxy) const { return(Distance(mxy.x,mxy.y)); };
	double Distance(int xx, int yy) const
	{		
		auto [dx,dy] = this->RelativePos(xx,yy);
		return(sqrt(dx*dx + dy*dy));
	};
	// realtive position of tile <dx,dy>
	std::tuple<double,double> RelativePos(MapXY mxy) const {return RelativePos(mxy.x,mxy.y);};
	std::tuple<double,double> RelativePos(int xx,int yy) const
	{
		int xx1 = xx * 2 + (((yy & 1) != 0) ? 0 : 1);
		int yy1 = yy * 1;
		int xx2 = x * 2 + (((y & 1) != 0) ? 0 : 1);
		int yy2 = y * 1;
		return std::tuple(0.707106*(double)(xx1-xx2),0.707106*(double)(yy1-yy2));
	};
	// angle of <xx,yy> from this pos
	double Angle(MapXY mxy) const {return Angle(mxy.x, mxy.y);};
	double Angle(int xx, int yy) const
	{
		int xx1 = xx * 2 + (((yy & 1) != 0) ? 0 : 1);
		int yy1 = yy * 1;
		int xx2 = x * 2 + (((y & 1) != 0) ? 0 : 1);
		int yy2 = y * 1;
		if(xx == x && yy == y)
			return(0);
		return atan2(yy2 - yy1, xx1 - xx2)*180.0/M_PI;
	};
	
	MapXY operator + (MapXY par)
	{
		MapXY res(x,y);
		if(res.IsSelected() && par.IsSelected())
		{
			res.x += par.x;
			res.y += par.y;
		}
		return(res);
	}
	MapXY operator - (MapXY par)
	{
		MapXY res(x,y);
		if(res.IsSelected() && par.IsSelected())
		{
			res.x -= par.x;
			res.y -= par.y;
		}
		return(res);
	}
	int operator == (MapXY par)
	{		
		return(this->x == par.x && this->y == par.y);
	}
	int operator != (MapXY par)
	{
		return(this->x != par.x || this->y != par.y);
	}
	MapXY Min(MapXY pos)
	{
		pos.x = (std::min)(this->x,pos.x);
		pos.y = (std::min)(this->y,pos.y);
		return(pos);
	}
	MapXY Max(MapXY pos)
	{
		pos.x = (std::max)(this->x,pos.x);
		pos.y = (std::max)(this->y,pos.y);
		return(pos);
	}
};

