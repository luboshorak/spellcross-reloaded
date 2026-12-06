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
// Spellcross MAP related routines: Loading, saving, rendering, editting.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================



#include "../map.h"
#include "../other.h"
#include "../spellcross.h"
#include "../sprites.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

int SpellMap::EditElevNbrQuad(int x, int y, int elv, int* min)
{
	int i, j;

	// no quad yet
	int hquad[4];

	// --- for each possible quad ---
	for (j = 0; j < 4; j++)
	{
		// total neighbours higher than center tile
		int hcnt = 0;

		for (i = 0; i < 3; i++)
		{
			// for every tile in quad
			int tile = (7 + i + j * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// skip if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour higher?
			int nelv = tiles[ConvXY(nxy)].elev;
			if (nelv > elv)
				hcnt++;
		}

		// store count
		hquad[j] = hcnt;
	}

	// --- decide which quad needs to be aligned ---
	// find minimum
	int qmin = 4;
	int qminid;
	for (i = 0; i < 4; i++)
	{
		if (hquad[i] < qmin)
		{
			qmin = hquad[i];
			qminid = i;
		}
	}

	// return min count if requested
	if (min)
		*min = qmin;

	// and its id
	return(qminid);
}

int SpellMap::EditElevNbrDbl(int x, int y, int elv)
{
	int j, k;
	int hdbl[4] = { 0,0,0,0 };

	// --- for each corner ---
	for (j = 0; j < 4; j++)
	{
		for (k = 0; k < 3; k++)
		{
			// neighbour tile id
			int tile = (7 + k + j * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// higher?
			int nelv = tiles[ConvXY(nxy)].elev;
			hdbl[j] |= (nelv > elv);
		}
	}

	return((hdbl[0] & hdbl[2] & !hdbl[1] & !hdbl[3]) || (hdbl[1] & hdbl[3] & !hdbl[0] & !hdbl[2]));
}

void SpellMap::EditElevNbrRule(uint8_t* flag, TTileElevMod* mod, int x, int y, int elv)
{
	int mxy = ConvXY(x, y);

	// check neigbouring quads for valid one
	int qmin;
	EditElevNbrQuad(x, y, elv, &qmin);
	// neighbor pair?
	int dbl = EditElevNbrDbl(x, y, elv);

	// is there some valid?
	if (qmin > 0 || dbl)
	{
		// nope, increase center tile
		elv++;

		// store it
		tiles[mxy].elev = elv;
		// tile modified flag
		flag[mxy] = 1;

		// and mark as modified
		mod->x = x;
		mod->y = y;
		mod->elev = elv;
		mod->edir = +1;
	}
}

void SpellMap::EditElevNbr(uint8_t* flag, int elv, int edir, int x, int y)
{
	int i;

	if (edir != 0)
		flag[ConvXY(x, y)] = 1;

	// no modified neighbour yet
	TTileElevMod mod[8];
	for (i = 0; i < 8; i++)
		mod[i].elev = -1;

	// === check slopes for each neighbour ===
	for (i = 0; i < 8 && edir != 0; i++)
	{
		// neighbour position
		MapXY nxy = GetNeighborTile8D(x, y, i);

		// done if outside map
		if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
			continue;

		// get neighbour elev
		int nelv = tiles[ConvXY(nxy)].elev;
		int nelv_o = nelv;

		// limit diference to +/-1
		if (nelv - elv > 1)
			nelv = elv + 1;
		else if (nelv - elv < -1)
			nelv = elv - 1;

		// modified?
		if (nelv != nelv_o)
		{
			// yaha
			tiles[ConvXY(nxy)].elev = nelv;
			flag[ConvXY(nxy)] = 1;

			// set neighbour modified flag
			mod[i].x = nxy.x;
			mod[i].y = nxy.y;
			mod[i].elev = nelv;
			mod[i].edir = nelv - nelv_o;
		}
	}


	// === check quads for center tile ===
	int qmin;
	int qminid = EditElevNbrQuad(x, y, elv, &qmin);

	// terrain lowered and quad invalid?
	if (qmin > 0 && edir < 0)
	{
		// yaha, fix quad

		// for every tile in quad
		for (i = 0; i < 3; i++)
		{
			// tile
			int tile = (7 + i + qminid * 2) % 8;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour elevation
			int nelv = tiles[ConvXY(nxy)].elev;

			// align if neighbour higher
			tiles[ConvXY(nxy)].elev = elv;
			flag[ConvXY(nxy)] = 1;

			// set neighbour modified flag
			mod[tile].x = nxy.x;
			mod[tile].y = nxy.y;
			if (nelv > elv)
				mod[tile].edir = -1;
			else
				mod[tile].edir = 0;
			mod[tile].elev = elv;
		}
	}

	// === check invalid pattern ===
	int dbl = EditElevNbrDbl(x, y, elv);
	if (dbl && edir <= 0)
	{
		for (i = 0; i < 2; i++)
		{
			int tile = 4 + i * 2;

			// neighbour position
			MapXY nxy = GetNeighborTile8D(x, y, tile);

			// done if outside map
			if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
				continue;

			// neighbour elevation
			int nelv = tiles[ConvXY(nxy)].elev;

			if (nelv > elv)
			{
				// align if neighbour higher
				tiles[ConvXY(nxy)].elev = elv;
				flag[ConvXY(nxy)] = 1;

				// set neighbour modified flag
				mod[tile].x = nxy.x;
				mod[tile].y = nxy.y;
				mod[tile].edir = -1;
				mod[tile].elev = elv;
			}
		}
	}


	// === check quads for every neighbouring tile ===
	for (i = 0; i < 8; i++)
	{
		// neighbour position
		MapXY nxy = GetNeighborTile8D(x, y, i);

		// done if outside map
		if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
			continue;

		// get neighbour elev
		int nelv = tiles[ConvXY(nxy)].elev;

		// and check/fix
		if (edir > 0)
		{
			EditElevNbrRule(flag, &mod[i], nxy.x, nxy.y, nelv);
		}
		else if (edir < 0)
		{
			int dbl = EditElevNbrDbl(nxy.x, nxy.y, nelv);
			if (dbl)
			{
				mod[i].x = nxy.x;
				mod[i].y = nxy.y;
				mod[i].elev = nelv;
				mod[i].edir = 0;
			}
		}
	}


	// === now repeat for all modified tiles ===
	for (i = 0; i < 8; i++)
	{
		if (mod[i].elev >= 0)
		{
			// modified
			EditElevNbr(flag, mod[i].elev, mod[i].edir, mod[i].x, mod[i].y);
		}
	}
}

void SpellMap::EditElevSlope(uint8_t* flag)
{
	int i, j, k, m;

	const char slopes[16] = { 'A','K','C','M','E','A','D','B','H','J','A','L','G','I','F','A' };

	// === mark modified area ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			// for each neighbour
			for (k = 0; k < 8 && flag[ConvXY(i, j)] == 1; k++)
			{
				// neighbour position				
				MapXY nxy = GetNeighborTile8D(i, j, k);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// mark neigbours
				if (flag[ConvXY(nxy)] != 1)
					flag[ConvXY(nxy)] = 2;
			}
		}
	}

	// === find land slopes for each modified tile ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			if (flag[ConvXY(i, j)] > 0)
			{
				// center tile alt
				int alt = tiles[ConvXY(i, j)].elev;

				// corners
				int corn = 0x00;

				// check corner alts
				for (k = 0; k < 4; k++)
				{
					for (m = 0; m < 3; m++)
					{
						// neighbour tile id
						int tile = (7 + m + k * 2) % 8;

						// neighbour position
						MapXY nxy = GetNeighborTile8D(i, j, tile);

						// done if outside map
						if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
							continue;

						// current alt
						int nalt = tiles[ConvXY(nxy)].elev;
						if (nalt > alt)
							break;
					}

					// store corner alt
					corn |= (((m != 3) ? 1 : 0) << k);
				}
				char slp = slopes[corn];

				// try to get some tile of requested slope
				char sprname[9] = "PLx00_00"; // this should exist in each terrain
				sprname[2] = slp;
				Sprite* sprite = terrain->GetSprite(sprname);
				if (!sprite)
					continue; // skip if not found, but this should not happen

				// assign new sprite to L1
				tiles[ConvXY(i, j)].SetL1(sprite);

				// remove objects?
				if (slp != 'A')
				{
					tiles[ConvXY(i, j)].SetL2(NULL, 0);
				}
			}
		}
	}
}

// fix textures after elevation change (only basic, need to implement full map retexture)
void SpellMap::EditElevText(uint8_t* flag)
{
	int i, j, k;

	// === mark modified area ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			// for each neighbour
			for (k = 0; k < 8 && flag[ConvXY(i, j)] == 2; k++)
			{
				// neighbour position
				MapXY nxy = GetNeighborTile8D(i, j, k);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// mark neigbours
				if (flag[ConvXY(nxy)] == 0)
					flag[ConvXY(nxy)] = 3;
			}
		}
	}

	// === find land slopes for each modified tile ===
	for (j = 0; j < y_size; j++)
	{
		for (i = 0; i < x_size; i++)
		{
			if (flag[ConvXY(i, j)] > 0)
			{
				// center tile alt
				int alt = tiles[ConvXY(i, j)].elev;

				Sprite* sprite = tiles[ConvXY(i, j)].L1;
				char slp = sprite->GetSlope();

				int msk = 0;
				int mskh = 0;
				if (slp == 'A')
				{
					// --- A slope ---
					for (k = 0; k < 4; k++)
					{
						// neighbour tile
						int tile = (7 + k * 2) % 8;
						MapXY nxy = GetNeighborTile8D(i, j, tile);

						// center tile alt
						int nalt = tiles[ConvXY(nxy)].elev;

						// build mask
						msk |= (nalt < alt ? 1 : 0) << k;
					}
				}
				else if (slp == 'D' || slp == 'G' || slp == 'J' || slp == 'M')
				{
					int sid = (slp - 'D') / 3;
					int did = (7 + 2 * sid) % 8;
					int uid = (7 + 2 * (sid + 2)) % 8;

					MapXY dxy = GetNeighborTile8D(i, j, did);
					MapXY uxy = GetNeighborTile8D(i, j, uid);
					//MapXY sxy = GetTileNeihgborXY(i,j,uid);

					if (tiles[ConvXY(dxy)].elev == alt)
						msk |= (1 << sid);

					Sprite* sprite = tiles[ConvXY(uxy)].L1;
					if (sprite->GetSlope() == 'A')
						msk |= (1 << ((sid + 2) % 4));

				}
				else if (slp == 'C' || slp == 'E' || slp == 'H' || slp == 'K')
				{
					int sid = (slp == 'C') ? 0 : ((slp - 'E') / 3 + 1);
					int dna = (5 + sid * 2) % 8;
					int dnb = (7 + sid * 2) % 8;
					int uid = (2 + sid * 2) % 8;

					MapXY dnaxy = GetNeighborTile8D(i, j, dna);
					MapXY dnbxy = GetNeighborTile8D(i, j, dnb);
					MapXY uxy = GetNeighborTile8D(i, j, uid);

					if (tiles[ConvXY(dnaxy)].elev == alt)
						msk |= (1 << ((sid + 3) % 4));
					if (tiles[ConvXY(dnbxy)].elev == alt)
						msk |= (1 << ((sid + 0) % 4));

					Sprite* sprite = tiles[ConvXY(uxy)].L1;
					if (sprite->GetSlope() == 'A')
						mskh |= (1 << ((sid + 2) % 4));
				}
				else
				{
					int sid = (slp == 'B') ? 2 : ((slp == 'F') ? 3 : ((slp - 'I') / 3));

					int una = (5 + sid * 2) % 8;
					int unb = (7 + sid * 2) % 8;
					int did = (2 + sid * 2) % 8;

					MapXY axy = GetNeighborTile8D(i, j, una);
					Sprite* spr1 = tiles[ConvXY(axy)].L1;
					MapXY bxy = GetNeighborTile8D(i, j, unb);
					Sprite* spr2 = tiles[ConvXY(bxy)].L1;
					if (spr1->GetSlope() == 'A' && spr2->GetSlope() == 'A')
					{
						msk |= (1 << ((sid + 0) % 4));
						msk |= (1 << ((sid + 3) % 4));
					}

					MapXY dxy = GetNeighborTile8D(i, j, did);
					if (tiles[ConvXY(dxy)].elev == alt)
						mskh |= (1 << ((sid + 2) % 4));
				}

				// search suitable sprite
				char name[9] = "PLxdd_??";
				name[2] = slp;
				name[3] = msk + '0' + ((msk > 9) ? ('A' - '0' - 10) : 0);
				name[4] = mskh + '0' + ((mskh > 9) ? ('A' - '0' - 10) : 0);
				Sprite* spr = terrain->GetSpriteWild(name, Terrain::RANDOM);

				if (spr)
				{
					// update sprite
					tiles[ConvXY(i, j)].SetL1(spr);
				}


			}
		}
	}


}





// change elevation of terrain by step for all selected tiles
int SpellMap::EditElev(int step, TScroll* scroll)
{
	int i, j;

	// leave if map not loaded
	if (!IsLoaded())
		return(1);

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// update map L1 flags
	SyncL1flags();

	// get selection tiles
	auto msel = GetSelections(scroll);
	if (!msel[0].IsSelected())
		return(2);

	// === for each selected ===
	int min = ELEV_MAX;
	int max = ELEV_MIN;
	for (i = 0; i < msel.size(); i++)
	{
		// selected tile
		int mxy = ConvXY(msel[i]);
		Sprite* sprite = tiles[mxy].L1;

		// tile slope
		char sn = sprite->name[2];

		// normal tile - use its alt
		int elv = tiles[mxy].elev;
		if (elv > max)
			max = elv;
		if (elv < min)
			min = elv;

		// find min/max
		if (sn != 'A' && step < 0)
		{
			// shaped tile - check neighbours
			for (j = 0; j < 8; j++)
			{
				MapXY nxy = GetNeighborTile8D(msel[i], j);

				// done if outside map
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// tile alt
				int nalt = tiles[ConvXY(nxy)].elev;

				if (nalt > max)
					max = nalt;
				if (nalt < min)
					min = nalt;
			}
		}
	}


	vector<TTileElevMod> elist;
	for (i = 0; i < msel.size(); i++)
	{
		// selected tile
		int mxy = ConvXY(msel[i]);
		Sprite* sprite = tiles[mxy].L1;

		// tile slope
		char sn = sprite->name[2];

		if (step > 0 || sn == 'A')
		{
			// update alt
			int elv = tiles[mxy].elev;
			int elv_o = elv;
			if ((step > 0 && elv == min) || (step < 0 && elv == max))
			{
				elv += step;
				if (elv < ELEV_MIN)
					elv = ELEV_MIN;
				if (elv > ELEV_MAX - 1)
					elv = ELEV_MAX - 1;
				tiles[mxy].elev = elv;

				// add tile to list of modified
				TTileElevMod pel;
				pel.x = msel[i].x;
				pel.y = msel[i].y;
				pel.edir = elv - elv_o; // delta elevation
				elist.push_back(pel);
			}
		}
		else
		{
			// shaped tile
			for (j = 0; j < 8; j++)
			{
				// skip if outside map
				MapXY nxy = GetNeighborTile8D(msel[i], j);
				if (nxy.x < 0 || nxy.x >= x_size || nxy.y < 0 || nxy.y >= y_size)
					continue;

				// tile alt down
				int alt = tiles[ConvXY(nxy)].elev;
				int alt_o = alt;

				if (alt == max)
				{
					alt += step;
					if (alt < ELEV_MIN)
						alt = ELEV_MIN;
					if (alt > ELEV_MAX - 1)
						alt = ELEV_MAX - 1;
					tiles[ConvXY(nxy)].elev = alt;

					// add tile to list of modified
					TTileElevMod pel;
					pel.x = nxy.x;
					pel.y = nxy.y;
					pel.edir = alt - alt_o; // delta elevation
					elist.push_back(pel);
				}
			}
		}
	}

	// allocate modification flag array
	uint8_t* flag = new uint8_t[x_size * y_size];
	std::memset((void*)flag, 0x00, x_size * y_size * sizeof(uint8_t));

	for (i = 0; i < elist.size(); i++)
	{
		// selected tile
		int x = elist[i].x;
		int y = elist[i].y;

		// modify heigth
		int elv = tiles[ConvXY(x, y)].elev;

		if (elist[i].edir != 0)
		{
			// update elevations
			EditElevNbr(flag, elv, elist[i].edir, x, y);

			// update land slopes
			EditElevSlope(flag);
		}
	}
	for (i = 0; i < elist.size(); i++)
	{
		if (elist[i].edir != 0)
		{
			// update land slopes
			EditElevSlope(flag);
		}
	}
	/*for(i = 0; i < elist.size(); i++)
	{
		if(elist[i].edir != 0)
		{
			// update land textures
			EditElevText(flag);
		}
	}*/

	// apply textures
	ReTexture(flag);


	// loose memory
	delete[] flag;

	//DrawCMapSectorForce();

	return(0);
}

// this routine tries to fix textures of modified tiles
int SpellMap::ReTexture(uint8_t* modz, std::function<void(std::string)> status_cb)
{

	if (status_cb)
		status_cb("Texturing...");

	// shuffle context alternatives before texturing
	//terrain->ShuffleSpriteContext();

	SyncShading();

	dbg_ord.clear();

	// clear filter mask (using it to show failed textures)
	filter.assign(x_size * y_size, NULL);

	int mode = 0;

	if (mode == 0)
	{
		bool fail = false;

		vector<vector<Sprite*>> cand_map(x_size * y_size);
		vector<MapXY> tlist;
		vector<vector<MapXY>> tile_lists;

		while (!fail)
		{
			// all to non-assigned
			for (int k = 0; k < x_size * y_size; k++)
			{
				if (modz[k])
					modz[k] = 1;
				cand_map[k].clear();
			}

			// build ordered list of tiles to assign
			// using spiral order from outside from tile with most assigned neighbors			
			tlist.clear();
			tile_lists.clear();
			while (true)
			{
				// count fixed neghbors count for each unassigned tile
				vector<MapXY> mlist;
				vector<int> mcnt;
				for (int k = 0; k < x_size * y_size; k++)
				{
					if (modz[k] == 1)
					{
						MapXY mxy(k % x_size, k / x_size);
						mlist.push_back(mxy);
						int count = 0;
						for (int eid = 0; eid < 4; eid++)
						{
							MapXY nxy = GetNeighborTile(mxy, eid);
							if (nxy.IsSelected() && modz[ConvXY(nxy)] == 0)
								count++;
						}
						mcnt.push_back(count);
					}
				}
				if (!mlist.size())
					break; // done

				// add tile group to list of tile lists
				tile_lists.emplace_back();

				// max number of neghbors - start with this tile
				//int max_neig_cnt = *max_element(tncnt.begin(), tncnt.end());
				int max_neig = max_element(mcnt.begin(), mcnt.end()) - mcnt.begin();
				MapXY mxy = mlist[max_neig];

				// now spiral from initial tile to center ccw
				while (true)
				{
					// search first invalid edge (needed to follow inner edge of unassigned area)
					int edge_init = 0;
					for (int eid = 0; eid < 4; eid++)
					{
						MapXY nxy = GetNeighborTile(mxy, eid);
						if (nxy.IsSelected() && modz[ConvXY(nxy)] != 1)
						{
							edge_init = eid;
							break;
						}
					}
					// tile assigned
					modz[ConvXY(mxy)] = 2;
					tlist.push_back(mxy);
					tile_lists.back().push_back(mxy);

					// not find next tile of spiral
					int found = false;
					for (int eid = 0; eid < 4; eid++)
					{
						MapXY nxy = GetNeighborTile(mxy, (eid + edge_init) & 3);
						if (!nxy.IsSelected())
							continue;
						if (modz[ConvXY(nxy)] != 1)
							continue;
						mxy = nxy;
						found = true;
						break;
					}
					if (!found)
						break;
				}
				// repeat just in case there are several isolated islands of tiles to assign
			}
			// all to non-assigned
			for (int k = 0; k < x_size * y_size; k++)
				if (modz[k])
					modz[k] = 1;

			dbg_ord = tlist;


			// make map of possible candidates			
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if (modz[mxy] == 0)
					continue;

				Sprite* spr = tiles[mxy].L1;
				auto ref_class = L1_flags[mxy];
				int ref_slope = spr->GetSlope();
				auto ref_obj_class = spr->GetToolClass();
				auto ref_obj_grp = spr->GetToolClassGroup();

				vector<Sprite*> cand_list;
				vector<Sprite*> cand_list2;
				cand_list.reserve(terrain->GetSpriteCount());
				cand_list2.reserve(terrain->GetSpriteCount());
				cand_list.clear();

				// -- for each search phase (1. har assigned reference, 2. candidates reference, 3. lookahead filter)
				int first_neighbor;
				int next_first_neighbor = true;
				for (int phase = 0; phase < 3; phase++)
				{
					// -- for each tile edge (neighbor):
					for (int eid = 0; eid < 4; eid++)
					{
						// neighboring tile
						MapXY o_nxy = GetNeighborTile(tile_xy, eid);
						if (!o_nxy.IsSelected())
							continue; // outside map					
						int nxy = ConvXY(o_nxy);

						// neighbor tile
						Sprite* neig = tiles[nxy].L1;
						auto neig_class = L1_flags[nxy];
						auto neig_obj_class = neig->GetToolClass();
						auto neig_obj_grp = neig->GetToolClassGroup();

						// neighbor edge index
						int eid180 = (eid + 2) & 3;

						cand_list2.clear();

						first_neighbor = next_first_neighbor;

						if (phase == 0)
						{
							// -- 1. phase: make candidate list based on hard assigned neihbors only						
							if (modz[nxy] == 0)
							{
								// for each context sprite:
								for (int k = 0; k < neig->GetContextCount(eid180, ref_slope); k++)
								{
									Sprite* cspr = neig->GetContext(eid180, ref_slope, k);
									int is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
									//int is_object = true;
									// skip if class not match
									if (cspr->GetFlags() != ref_class)
										continue;
									if (is_object && cspr->GetToolClass() != ref_obj_class)
										continue;
									if (is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
										continue;
									if (!CheckTileShading(tile_xy, cspr))
										continue;

									if (first_neighbor)
									{
										// checking first neighbor: just add candidate to list
										next_first_neighbor = false;
										cand_list.push_back(cspr);
									}
									else
									{
										// checking next neighbor: select only previous candidate that matches the new one (if there is some)
										if (find(cand_list.begin(), cand_list.end(), cspr) != cand_list.end())
											cand_list2.push_back(cspr);
									}
								}
								if (!first_neighbor)
									cand_list = cand_list2; // move temp candidate list to working one for next edge test
							}
						}
						else if (phase == 1)
						{
							// -- 2. phase: filter candidate list by previously assigned candidates
							if (cand_map[nxy].size())
							{
								// process each candidate:
								for (auto& cand : cand_map[nxy])
								{
									// for each context sprite of neighbor:
									for (int k = 0; k < cand->GetContextCount(eid180, ref_slope); k++)
									{
										Sprite* cspr = cand->GetContext(eid180, ref_slope, k);
										int is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
										//int is_object = true;
										// skip if class not match
										if (cspr->GetFlags() != ref_class)
											continue;
										if (is_object && cspr->GetToolClass() != ref_obj_class)
											continue;
										if (is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
											continue;
										if (!CheckTileShading(tile_xy, cspr))
											continue;

										if (first_neighbor)
										{
											next_first_neighbor = false;
											// checking first neighbor: just add candidate to list
											if (find(cand_list.begin(), cand_list.end(), cspr) == cand_list.end())
												cand_list.push_back(cspr); // add only if no exist in list
										}
										else
										{
											// checking next neighbor: select only previous candidate that matches the new one (if there is some)
											if (find(cand_list.begin(), cand_list.end(), cspr) != cand_list.end())
												if (find(cand_list2.begin(), cand_list2.end(), cspr) == cand_list2.end())
													cand_list2.push_back(cspr);
										}
									}
								}
								if (!first_neighbor)
									cand_list = cand_list2; // move temp candidate list to working one for next edge test
							}
						}
						else if (phase == 2)
						{
							// 3. phase: look ahead to yet not assigned tiles and filter by their classes and stuff...

							/*for(const auto & cspr : terrain->sprites)
							{
								// skip nor matching types
								bool is_object = cspr->GetFlags() & Sprite::IS_OBJECT;
								if(cspr->GetSlope() != ref_slope)
									continue;
								if(cspr->GetFlags() != ref_class)
									continue;
								if(is_object && cspr->GetToolClass() != ref_obj_class)
									continue;
								if(is_object && ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
									continue;

								// for each context of this candidate in current direction (edge):
								// check if at least one context has required classes
								bool pass = false;
								for(int k = 0; k < cspr->GetContextCount(eid,ref_slope); k++)
								{
									Sprite* pspr = cspr->GetContext(eid,ref_slope,k);
									bool is_object = pspr->GetFlags() & Sprite::IS_OBJECT;
									// skip if class not match
									if(pspr->GetFlags() != neig_class)
										continue;
									if(is_object && pspr->GetToolClass() != neig_obj_class)
										continue;
									if(is_object && ref_obj_class && pspr->GetToolClassGroup() != neig_obj_grp)
										continue;
									pass = true;
									break;
								}
								if(!pass)
									continue;


								if(first_neighbor)
								{
									// checking first neighbor: just add candidate to list
									cand_list.push_back(cspr);
								}
								else
								{
									// checking next neighbor: select only previous candidate that matches the new one (if there is some)
									for(const auto& cc : cand_list)
									{
										if(cc == cspr)
										{
											cand_list2.push_back(cspr);
											break;
										}
									}
								}
							}*/
						}
					}
				}

				if (!cand_list.size())
				{
					// FAILED: no candidate found for this tile
					// this is likely caused by invalid surounding

					// mask red failed tile
					filter[mxy] = terrain->filter.redpal;

					fail = true;
					continue;
				}

				// store candidate list to candidate map
				cand_map[mxy] = cand_list;

			}
			if (fail)
			{
				if (status_cb)
					status_cb("Texturing ... failed initial search of tile candidates! Try invalidate region.");
				return(1);
			}

			// remove alternative candiates (pick one)
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);

				auto cand_list = cand_map[mxy];
				cand_map[mxy].clear();
				int count = cand_list.size();

				vector<int> done(count, false);
				vector<Sprite*> cand_list2;
				cand_list2.reserve(count);

				for (int cid = 0; cid < count; cid++)
				{
					auto& cand = cand_list[cid];
					if (done[cid])
						continue;
					// mark this candidate done
					done[cid] = true;
					cand_list2.push_back(cand);

					// mark all alternatives as done
					for (int aid = cid + 1; aid < count; aid++)
					{
						auto& alt = cand_list[aid];
						if (!done[aid] && cand->CompareSpriteContextAlt(alt))
						{
							done[aid] = true;
							cand_list2.push_back(alt);
						}
					}
					// select random altarnative and store to candidates map
					int count2 = cand_list2.size();
					if (count2 > 1)
						cand_map[mxy].push_back(cand_list2[rand() % count2]);
					else
						cand_map[mxy].push_back(cand_list2[0]);
				}
			}

			/*for(auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if(modz[mxy] == 0)
					continue;

				Sprite* spr = L1[mxy];
				auto ref_class = L1_flags[mxy];
				int ref_slope = spr->GetSlope();
				auto ref_obj_class = spr->GetToolClass();
				auto ref_obj_grp = spr->GetToolClassGroup();

				// initial list of candidates
				vector<Sprite*> cand_list;
				cand_list = cand_map[mxy];
				cand_map[mxy].clear();

				// process each candidate:
				for(auto & cand : cand_list)
				{
					// for each tile edge (neighbor):
					int pass = true;
					for(int eid = 0; eid < 4; eid++)
					{
						// neighboring tile
						MapXY o_nxy = GetNeighborTile(tile_xy.x,tile_xy.y,eid);
						if(!o_nxy.IsSelected())
							continue; // outside map
						int nxy = ConvXY(o_nxy);
						if(modz[nxy] != 1)
							continue; // not unassined tile

						// neighbor edge index
						int eid180 = (eid + 2)&3;

						// for each neighbor candidate:
						int found = false;
						for(auto & neig : cand_map[nxy])
						{
							// for each context sprite of neighbor:
							for(int k = 0; k < neig->GetContextCount(eid180,ref_slope); k++)
							{
								Sprite* cspr = neig->GetContext(eid180,ref_slope,k);
								if(cspr == cand)
								{
									// at least one potential neighbor allowed at this edge
									found = true;
									break;
								}
							}
							if(found)
								break;
						}
						if(!found)
						{
							// this edge's nighbor does not allow this tile candidate
							pass = false;
							break;
						}
					}
					if(pass)
					{
						// place only allowed candidates to filtered list
						cand_map[mxy].push_back(cand);
					}
				}

				if(!cand_map[mxy].size())
				{
					// FAILED: no candidate found for this tile
					// this is likely caused by invalid surounding

					// mask red failed tile
					filter[mxy] = terrain->filter.redpal;

					fail = true;
				}
			}*/
			if (fail)
			{
				if (status_cb)
					status_cb("Texturing ... failed filtering of tile candidates! Try invalidate region.");
				return(1);
			}


			// -- hard assign tiles where only one candidate exists:
			int repeat = false;
			for (auto& tile_xy : tlist)
			{
				int mxy = ConvXY(tile_xy);
				if (modz[mxy] == 0)
					continue;
				if (cand_map[mxy].size() <= 1)
				{
					// single candidate: hard assign, mark as assigned
					tiles[mxy].SetL1(cand_map[mxy][0]);
					modz[mxy] = 0;
					repeat = true;
				}
			}
			if (!repeat)
				break;
		}

		// -- build minimalist list of possible neighbors for each possible candidate of each map tile to assing:
		vector<vector<vector<vector<Sprite*>>>> cand_map_neig(x_size * y_size);
		for (auto& tile_xy : tlist)
		{
			int mxy = ConvXY(tile_xy);
			auto& cand_list = cand_map[mxy];

			// allocate list for each candidate
			cand_map_neig[mxy].resize(cand_list.size());

			// for each candidate in list:			
			for (int cid = 0; cid < cand_list.size(); cid++)
			{
				Sprite* cand = cand_list[cid];

				// allocate list for each edge
				cand_map_neig[mxy][cid].resize(4);

				// for each edge:
				for (int eid = 0; eid < 4; eid++)
				{
					MapXY nxy_pos = GetNeighborTile(tile_xy.x, tile_xy.y, eid);
					if (!nxy_pos.IsSelected())
						continue;
					int nxy = ConvXY(nxy_pos);

					// skip hard assigned tile edges
					if (modz[nxy] == 0)
						continue;

					/*Sprite* spr = L1[nxy];
					auto ref_class = L1_flags[nxy];
					int ref_slope = spr->GetSlope();
					auto ref_obj_class = spr->GetToolClass();
					auto ref_obj_grp = spr->GetToolClassGroup();*/

					// neighbor slope
					auto neig_slope = tiles[nxy].L1->GetSlope();

					// for each neighbor candidate of this candidate:
					for (int nid = 0; nid < cand->GetContextCount(eid, neig_slope); nid++)
					{
						Sprite* neig = cand->GetContext(eid, nid);

						// check match with local map neghbors candidates:
						for (const auto& nspr : cand_map[nxy])
						{
							if (neig == nspr)
							{
								// add candidate to list
								cand_map_neig[mxy][cid][eid].push_back(neig);
								break;
							}
						}
					}
				}
			}
		}

		string str = "";
		for (auto& cmap : cand_map)
		{
			if (cmap.size())
			{
				str = str + string_format("%d ", cmap.size());
			}
		}
		if (status_cb)
			status_cb("Texturing ... candidate list: " + str);

		//return(0);

		// randomizer seed
		unsigned seed = std::chrono::system_clock::now().time_since_epoch().count();

		// -- texturing start: for each isolated tiles group
		for (const auto& tile_list : tile_lists)
		{

			// reset all to non-assigned again
			for (int k = 0; k < x_size * y_size; k++)
			{
				if (modz[k])
					modz[k] = 1;
			}

			// candidate index map (points to candidate in cand_map[][index])
			vector<int> index_map(x_size * y_size, -1);
			vector<vector<int>> cand_lists(x_size * y_size);



			int level = 0;
			while (true)
			{
				// this tile
				auto tile_xy = tile_list[level];
				int mxy = ConvXY(tile_xy);

				// this tile candidate index
				int& index = index_map[mxy];

				// this tile
				if (index < 0)
				{
					// this level is still empty: fill in all possible tiles based on known tiles and known classes around

					// local candidate buffers (temp data, two swappable buffers)
					vector<Sprite*> cand_buf[2];
					auto* cand1 = &cand_buf[0];
					auto* cand2 = &cand_buf[1];

					// start with entire candidate list
					*cand1 = cand_map[mxy];
					cand2->reserve(cand1->size());
					cand2->clear();

					// for each edge (neighbor)
					for (int eid = 0; eid < 4; eid++)
					{
						int eid180 = (eid + 2) & 3;
						// neighbor xy
						MapXY nxy_pos = GetNeighborTile(tile_xy, eid);
						if (!nxy_pos.IsSelected())
							continue;
						int nxy = ConvXY(nxy_pos);
						// test only assigned tiles, but not hard assigned
						if (modz[nxy] != 2)
							continue;

						// filter candidate list by neighbor list						
						int neig_index = cand_lists[nxy][index_map[nxy]];
						auto& neig_list = cand_map_neig[nxy][neig_index][eid180];
						cand2->assign(cand1->size(), NULL);
						for (int k = 0; k < cand1->size(); k++)
						{
							if (cand1->at(k) && find(neig_list.begin(), neig_list.end(), cand1->at(k)) != neig_list.end())
								cand2->at(k) = cand1->at(k);
						}
						auto temp = cand1;
						cand1 = cand2;
						cand2 = temp;
					}

					// store candidate list (storing indexes of candidates selected from cand_map[][])
					cand_lists[mxy].reserve(cand1->size());
					cand_lists[mxy].clear();
					for (int k = 0; k < cand1->size(); k++)
					{
						if (cand1->at(k))
							cand_lists[mxy].push_back(k);
					}

					// shuffle candidates					
					std::shuffle(cand_lists[mxy].begin(), cand_lists[mxy].end(), std::default_random_engine(seed));

					// reset candidate index
					index = 0;
				}


				if (index >= cand_lists[mxy].size())
				{
					// all candidates tested (unsuccessfully) 

					// mark current position back as not assigned
					modz[mxy] = 1;

					// invalidate this level
					index = -1;

					// move level back
					level--;

					// move previous level index
					if (level >= 0)
					{
						auto tile_xy = tile_list[level];
						int mxy = ConvXY(tile_xy);
						index_map[mxy]++;
					}



				}
				else
				{
					// some candidate found
					Sprite* spr = cand_map[mxy][cand_lists[mxy][index]];

					// put new sprite to current position
					tiles[mxy].SetL1(spr);
					// mark it as temporarily assigned
					modz[mxy] = 2;

					// move to next level					
					level++;
				}

				if (level < 0)
				{
					// search failed:

					if (status_cb)
						status_cb("Texturing ... failed!");

					break;
				}
				if (level >= tile_list.size())
				{
					// texturing done with success:

					if (status_cb)
						status_cb("Texturing ... done!");

					break;
				}
			}

		}


	}
	else if (mode == 1)
	{
		// make list of modified tiles (zig-zag order)
		vector<MapXY> tlist;
		MapXY mxy;
		/*mxy.x = 0;
		mxy.y = 0;
		while(mxy.y < y_size)
		{
			while(mxy.x < x_size)
			{
				if(modz[ConvXY(mxy)])
				{
					tlist.push_back(mxy);
					modz[ConvXY(mxy)] = 1;
				}
				mxy.x++;
			}
			mxy.y++;
			if(mxy.y >= y_size)
				break;
			while(mxy.x > 0)
			{
				mxy.x--;
				if(modz[ConvXY(mxy)])
				{
					tlist.push_back(mxy);
					modz[ConvXY(mxy)] = 1;
				}
			}
			mxy.y++;
		}*/
		// all to non-assigned
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
				modz[k] = 1;
		}
		// search initial tile
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
			{
				mxy.x = k % x_size;
				mxy.y = k / x_size;
				tlist.push_back(mxy);
				modz[k] = 2; // assigned
				break;
			}
		}
		// now spiral from initial tile to center ccw
		while (true)
		{
			bool found = false;
			for (int eid = 0; eid < 4; eid++)
			{
				MapXY nxy = GetNeighborTile(mxy, eid);
				if (modz[ConvXY(nxy)] != 1)
					continue;
				mxy = nxy;
				tlist.push_back(mxy);
				modz[ConvXY(nxy)] = 2; // assigned
				found = true;
				break;
			}
			if (!found)
				break;
		}
		// reset all to non-assigned again
		for (int k = 0; k < x_size * y_size; k++)
		{
			if (modz[k])
				modz[k] = 1;
		}



		// make local candidate flags array
		Sprite** cand = new Sprite * [terrain->GetSpriteCount()];
		Sprite** cand2 = new Sprite * [terrain->GetSpriteCount()];


		vector<SpellMapTxt> seq;

		int level = 0;
		while (1)
		{
			if (level >= seq.size())
			{
				// new level
				SpellMapTxt rec;
				seq.push_back(rec);
			}

			// this level
			SpellMapTxt* rec = &seq[level];

			// this tile
			MapXY mxy = tlist[level];
			if (!rec->TilesCount())
			{
				// this level is still empty: fill in all possible tiles based on known tiles and known classes around

				// ref tile
				Sprite* spr = tiles[ConvXY(mxy)].L1;
				uint32_t ref_flags = L1_flags[ConvXY(mxy)];
				uint32_t ref_obj_class = spr->GetToolClass();
				uint32_t ref_obj_grp = spr->GetToolClassGroup();

				// step 1: make list based on already assigned tiles
				int cand_N = 0;
				for (int eid = 0; eid < 4; eid++)
				{
					// checking first neghbor?
					bool first_neighbor = (cand_N == 0);
					// neighbor tile
					MapXY nxy = GetNeighborTile(mxy, eid);
					if (!nxy.IsSelected())
						continue;
					// skip if not yet assigned
					if (modz[ConvXY(nxy)] == 1)
						continue;
					// neighbor edge index
					int eid180 = (eid + 2) & 3;
					// neighbor tile
					Sprite* neig = tiles[ConvXY(nxy)].L1;

					int neig_slope = spr->GetSlope();

					// for each context sprite:
					std::memset((void*)cand2, 0, cand_N * sizeof(Sprite*));
					for (int k = 0; k < neig->GetContextCount(eid180, neig_slope); k++)
					{
						Sprite* cspr = neig->GetContext(eid180, neig_slope, k);
						// skip if class not match
						if (cspr->GetFlags() != ref_flags)
							continue;
						if (cspr->GetToolClass() != ref_obj_class)
							continue;
						if (ref_obj_class && cspr->GetToolClassGroup() != ref_obj_grp)
							continue;


						if (first_neighbor)
						{
							// checking first neighbor: just add candidate to list
							cand[cand_N++] = cspr;
						}
						else
						{
							// checking next neighbor: need to check overlap with previous neighbor						
							for (int m = 0; m < cand_N; m++)
							{
								if (cand[m] == cspr)
									cand2[m] = cspr;
							}
						}
					}
					if (!first_neighbor)
					{
						Sprite** temp = cand;
						cand = cand2;
						cand2 = temp;
					}
				}

				// step 2: reduce list using remaining unassigned neighbors based on their classes
				//         this is kind of look ahead to get rid of candidates that at not assignable anyways
				//         so each of the candidates from step 1 must have at least one own candidate neighbor
				//   for each candidate:
				for (int cid = 0; cid < cand_N; cid++)
				{
					// skip unassigned candidate items
					Sprite* cspr = cand[cid];
					if (!cspr)
						continue;

					// for each neighbor:
					for (int eid = 0; eid < 4; eid++)
					{
						// neighbor tile
						MapXY nxy = GetNeighborTile(mxy, eid);
						if (!nxy.IsSelected())
							continue;
						// skip if assigned
						if (modz[ConvXY(nxy)] != 1)
							continue;

						int neig_slope = tiles[ConvXY(nxy)].L1->GetSlope();

						// for each context of candidate:
						bool allow = false;
						for (int k = 0; k < cspr->GetContextCount(eid, neig_slope); k++)
						{
							Sprite* nspr = cspr->GetContext(eid, neig_slope, k);
							// skip if neighbor class not match what should be in the position
							if (nspr->GetFlags() != L1_flags[ConvXY(nxy)])
								continue;
							allow = true;
							break;
						}
						if (!allow)
						{
							// not possible candidate: remove it from list
							cand[cid] = NULL;
							break;
						}
					}
				}
				// make condensed candidate list
				for (int m = 0; m < cand_N; m++)
				{
					if (cand[m])
						rec->AddTile(cand[m]);
				}
				// reset candidate index
				rec->Shuffle();
				rec->SetIndex();
			}

			// get candidate
			Sprite* spr = rec->GetTile();
			// move to next tile
			rec->NextIndex();
			if (!spr)
			{
				// all candidates tested (unsuccessfully) 

				// mark current position back as not assigned
				modz[ConvXY(mxy)] = 1;

				// move level back
				level--;
				// remove last level from stack
				seq.pop_back();
			}
			else
			{
				// some match found

				// put new sprite to current position
				tiles[ConvXY(mxy)].SetL1(spr);
				// mark it as temporarily assigned
				modz[ConvXY(mxy)] = 2;

				// move to next level
				level++;

				// reset search index
				/*if(level < seq.size())
					seq[level].SetIndex();*/
			}

			if (level < 0)
			{
				// search failed:

				if (status_cb)
					status_cb("Texturing ... failed!");

				break;
			}
			if (level >= tlist.size())
			{
				// texturing done with success:

				if (status_cb)
					status_cb("Texturing ... done!");

				break;
			}
		}

		delete[] cand;
		delete[] cand2;

	}



	return(0);
}


// invalidate region of map (retexture)
int SpellMap::IvalidateTiles(vector<MapXY> tiles, std::function<void(std::string)> status_cb)
{
	// leave if map not loaded
	if (!IsLoaded())
		return(1);

	// get selection tiles
	if (!tiles.size() || !tiles[0].IsSelected())
		return(2);

	// update map L1 flags
	SyncL1flags();

	// allocate modification flag array
	vector<uint8_t> flag(x_size * y_size, 0);

	// === for each selected ===
	for (auto& xy : tiles)
	{
		// selected tile
		int mxy = ConvXY(xy);
		// set modified flag
		flag[mxy] = 1;
	}

	// apply textures
	ReTexture(flag.data(), status_cb);

	return(0);
}



int SpellMapTxt::TilesCount()
{
	return(tile_list.size());
}
// add tile to list
void SpellMapTxt::AddTile(Sprite* tile)
{
	tile_list.push_back(tile);
}
// clear tile list
void SpellMapTxt::ClearTiles()
{
	tile_list.clear();
}
// set tile index in the list
int SpellMapTxt::SetIndex(int id)
{
	if (id >= tile_list.size())
		return(1);
	index = id;
	return(0);
}
// shuffle candidates order
void SpellMapTxt::Shuffle()
{
	unsigned seed = std::chrono::system_clock::now().time_since_epoch().count();
	std::shuffle(tile_list.begin(), tile_list.end(), std::default_random_engine(seed));
}
// move tile index forward, return 1 if outside
int SpellMapTxt::NextIndex()
{
	index++;
	if (index >= tile_list.size())
		return(1);
	return(0);
}
// get current tile from list or -1 if empty
Sprite* SpellMapTxt::GetTile(int id)
{
	if (!tile_list.size() || index >= tile_list.size())
		return(NULL);
	if (id >= 0)
		return(tile_list[id]);
	else
		return(tile_list[index]);
}


// update L1 class flags using current L1 sprite array (should be called whenever L1 was modified)
void SpellMap::SyncL1flags()
{
	// for each tile:
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			L1_flags[ConvXY(x, y)] = tiles[ConvXY(x, y)].L1->GetFlags();
		}
	}
}

// update map shading flags
void SpellMap::SyncShading()
{
	shading.assign(x_size * y_size, 0);
	shading_mask.assign(x_size * y_size, 0);

	Sprite ref;
	Sprite neig;

	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			int mxy = ConvXY(x, y);
			for (int eid = 0; eid < 4; eid++)
			{
				int eid180 = (eid + 2) & 3;
				auto nxy_pos = GetNeighborTile(x, y, eid);
				int nxy = ConvXY(nxy_pos);

				if (nxy_pos.IsSelected())
				{
					// make two fake sprites					
					ref.name.assign(9, '_');
					ref.name[2] = tiles[mxy].L1->name[2];
					neig.name.assign(9, '_');
					neig.name[2] = tiles[nxy].L1->name[2];

					if (ref.name[2] == 'M')
						ref.name[2] *= 1;

					// try to find valid edge shading combination
					ref.SetShadingFlags(0xFF00 | 0);
					neig.SetShadingFlags(0xFF00 | 0);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 0 << eid;
						continue;
					}
					ref.SetShadingFlags(0xFF00 | 1 << eid);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 1 << eid;
						continue;
					}
					neig.SetShadingFlags(0xFF00 | 1 << eid180);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 1 << eid;
						continue;
					}
					ref.SetShadingFlags(0xFF00 | 0);
					if (ref.CheckShadingValid(&neig, eid))
					{
						shading[mxy] |= 0 << eid;
						continue;
					}
				}
				else
				{
					// undecided
					shading_mask[mxy] |= 1 << eid;
				}
			}
		}
	}

}
// check tile candidate has allowed shading
int SpellMap::CheckTileShading(MapXY& pos, Sprite* spr)
{
	int mxy = ConvXY(pos);
	int ref_flag = shading[mxy] & 0x0F;
	int ref_mask = shading[mxy] & 0x0F;
	int spr_flag = spr->GetShadingFlags() & 0x0F;
	int spr_mask = spr->GetShadingMask() & 0x0F;

	// ignore edges that are masked by reference
	ref_flag &= ~ref_mask;
	spr_flag &= ~ref_mask;
	// ignore edge that are masked by sprite
	ref_flag &= ~spr_mask;
	spr_flag &= ~spr_mask;
	return(ref_flag == spr_flag);
}

// update sprite context based on selected map tiles
int SpellMap::BuildSpriteContext()
{
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			// for each selection
			int mxy = ConvXY(x, y);
			if (!select[mxy])
				continue;

			// get center tile
			auto& this_tile = tiles[mxy];
			Sprite* tile = tiles[mxy].L1;
			int tid = terrain->GetSpriteID(tile);
			if (tid < 0)
				return(1);

			// for each neighbor
			for (int qid = 0; qid < 4; qid++)
			{
				// get neighbor
				auto nxy = GetNeighborTile(x, y, qid);
				if (nxy.IsSelected())
				{
					// add to list
					Sprite* sprite = tiles[ConvXY(nxy)].L1;
					terrain->sprites[tid]->AddContext(qid, sprite);
				}
			}

			// get map layer 2 flags from all sprites
			if (this_tile.flags && this_tile.L2)
			{
				// layer 2 object exist
				this_tile.L2->SetMapFlags(this_tile.flags);
			}
			else if (this_tile.flags)
			{
				// layer 1 only exist
				this_tile.L1->SetMapFlags(this_tile.flags);
			}
		}
	}

	return(0);
}

// auto scan map for objects consisting of DMA?_??? sprites, make non-duplicate objects
int SpellMap::BuildHouseObjects()
{
	// make or get target toolset
	std::string toolset_name = "DMA?_??? objects";
	auto toolset_id = terrain->GetToolSetID(toolset_name);
	if (toolset_id < 0)
	{
		terrain->AddToolSet(toolset_name, "Auto generated DMA?_??? objects");
		toolset_id = terrain->GetToolSetID(toolset_name);
		terrain->SetToolSetGlyphScalingMode(toolset_id, SpellToolsGroup::SCALE_MEAN);
		terrain->SetToolSetGlyphScaling(toolset_id, 100, 80);
	}
	SpellTool tool;
	tool.Set(toolset_id, -1);
	int house_id = 1 + terrain->GetToolObjects(tool).size();

	// used tiles flags
	std::vector<int> used(tiles.size(), 0);

	// for each tile:
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			int pxy = ConvXY(x, y);
			if (used[pxy])
				continue;
			auto tile = tiles[pxy];

			std::vector<MapXY> xylist;
			int found = BuildHouseObjectsScan(used, xylist, x, y);
			if (!found)
				continue;
			// found some house object



			// make list of object sprites
			auto L1_list = GetL1sprites(xylist);
			auto L2_list = GetL2sprites(xylist);
			auto flag_list = GetFlags(xylist);
			auto pnm_list = GetPNMs(xylist);

			// make object
			std::string name = string_format("House #%02d", house_id);
			if (!pnm_list.empty())
				name += " + PNM";
			SpellObject* obj = new SpellObject(xylist, L1_list, L2_list, flag_list, pnm_list, (uint8_t*)terrain->pal, name);

			// check duplicates
			if (terrain->CheckObjectDuplicates(obj, false))
			{
				delete obj;
				continue;
			}

			// add to list
			terrain->AddObject(obj);
			obj->SetToolClass(toolset_id + 1);
			house_id++;
		}
	}

	return(0);
}
int SpellMap::BuildHouseObjectsScan(std::vector<int>& used, std::vector<MapXY>& list, int x, int y)
{
	// add this tile to list
	int pxy = ConvXY(x, y);
	auto tile = tiles[pxy];
	if (!wildcmp("DMA?_???", tile.L1->name.c_str()))
		return(0);

	// we have suspect house tile
	used[pxy] = 1;
	list.emplace_back(x, y);
	int found = 1;

	// for each neighbor
	for (int q = 0; q < 4; q++)
	{
		if (tile.L1->GetEdgeClass(q))
			continue; // skip non-generic edge directions
		auto npos = GetNeighborTile(x, y, q);
		if (!npos.IsSelected())
			continue; // skip map outsiders
		int nxy = ConvXY(npos);
		if (used[nxy])
			continue; // skip already tested tiles
		// try look further
		found += BuildHouseObjectsScan(used, list, npos.x, npos.y);
	}

	return(found);
}


// place/remove start/escape tiles to map data
int SpellMap::PlaceStartEscape(vector<MapXY>& posxy, std::vector<MapXY>& start, std::vector<MapXY>& escape, std::vector<MapXY>& target, int spec_tile_type)
{
	if (posxy.empty())
		return(1);

	std::vector<MapXY>* list;
	std::vector<std::vector<MapXY>*> other_lists;
	if (spec_tile_type == SpellMap::SPEC_TILE_START)
	{
		list = &start;
		other_lists = { &escape, &target };
	}
	else if (spec_tile_type == SpellMap::SPEC_TILE_ESCAPE)
	{
		list = &escape;
		other_lists = { &start, &target };
	}
	else if (spec_tile_type == SpellMap::SPEC_TILE_TARGET)
	{
		list = &target;
		other_lists = { &start, &escape };
	}
	else
		return(1);

	std::vector<MapXY> new_list = *list;
	for (auto& new_pos : posxy)
	{
		if (new_pos.x < 0 || new_pos.y < 0 || new_pos.x >= x_size || new_pos.y >= y_size)
			continue;
		auto old_pos = std::find(new_list.begin(), new_list.end(), new_pos);
		bool is_there = old_pos != new_list.end();
		if (!is_there)
		{
			// add new tile
			new_list.push_back(new_pos);

			// make sure the same tile is not in the other lists!
			for (auto other_list : other_lists)
			{
				auto other_pos = std::find(other_list->begin(), other_list->end(), new_pos);
				if (other_pos != other_list->end())
					other_list->erase(other_pos);
			}
		}
		else
		{
			// remove tile
			new_list.erase(old_pos);
		}
	}
	*list = new_list;
	return(0);
}

// Edit map class
int SpellMap::EditClass(vector<MapXY>& selection, SpellTool* tool, std::function<void(std::string)> status_cb)
{
	// leave if map not loaded
	if (!IsLoaded())
		return(1);




	// update map L1 flags
	SyncL1flags();

	if (tool->isObject())
		return(1);

	// get tool sprites
	/*auto tool_sprites = terrain->GetToolSprites(*tool);
	if(!tool_sprites.empty() && tool_sprites[0]->land_type == 0)
	{
		if(tool_sprites[0] == start_sprite)
		{
			PlaceStartEscape(selection, SpellMap::SPEC_TILE_START);
			return(0);
		}
		if(tool_sprites[0] == escape_sprite)
		{
			PlaceStartEscape(selection,SpellMap::SPEC_TILE_ESCAPE);
			return(0);
		}
		if(tool_sprites[0] == target_sprite)
		{
			PlaceStartEscape(selection,SpellMap::SPEC_TILE_TARGET);
			return(0);
		}

		// is objects layer tool
		PasteRandSprites(tiles, selection, tool_sprites, true);
		return(0);
	}*/


	if (status_cb)
		status_cb("Changing terrain class...");

	// get tool selection
	auto [tool_id, item_id] = tool->GetTool();

	Sprite* tspr = NULL;
	for (auto const& sid : terrain->sprites)
	{
		if (sid->GetToolClass() == tool_id + 1 &&
			sid->GetToolClassGroup() == item_id + 1 &&
			(sid->GetGlyphFlags() & Sprite::IS_TOOL_ITEM_GLYPH))
		{
			// matching sprite found: 
			tspr = sid;
			break;
		}
	}

	if (!tspr)
		return(1);


	// make modified flags array
	uint8_t* modz = new uint8_t[x_size * y_size];
	std::memset((void*)modz, 0, x_size * y_size);


	typedef struct {
		MapXY pos;
		uint32_t flags;
	}Task;
	vector<Task> task_list;

	// make initial list of tasks to do
	for (auto& tsel : selection)
	{
		Task task = { tsel, tspr->GetFlags() };
		task_list.push_back(task);
	}

	for (int tid = 0; tid < task_list.size(); tid++)
	{
		Task task = task_list[tid];

		uint32_t tool_flags = task.flags;

		uint32_t terr_base = (Sprite::CLASS_DARK_GRASS | Sprite::IS_SAND | Sprite::IS_MUD | Sprite::IS_SWAPM | Sprite::IS_BLOOD | Sprite::IS_WATER);
		uint32_t mask_others = terr_base & ~tool_flags;

		if (task.pos.IsSelected())
		{
			int pxy = ConvXY(task.pos);

			if (modz[pxy])
				continue;

			auto flag = L1_flags[pxy];

			if (tool_flags & Sprite::IS_GRASS)
			{
				if (flag & Sprite::IS_GRASS)
				{
					flag = tool_flags;
				}
				else
				{
					flag |= tool_flags;
					flag &= ~Sprite::IS_RIDGE;
				}
			}
			else if (tool_flags & terr_base)
			{
				if (flag & tool_flags)
				{
					flag &= ~Sprite::IS_GRASS;
				}
				else
				{
					if (flag & mask_others)
						flag |= Sprite::IS_GRASS;
					flag |= tool_flags;
					flag &= ~mask_others;
				}
			}

			//L1[pxy] = tspr;
			L1_flags[pxy] = flag;
			tiles[pxy].SetL1(terrain->GetTileGlyph(tspr, flag));
			if (!tiles[pxy].L1)
				tiles[pxy].SetL1(terrain->GetSprite("START"));

			// tile definitive
			modz[pxy] = 1;



			// --- fix neighbors


			uint32_t ref_flags = flag;

			// for all 8 neighbors check:
			for (int nid = 0; nid < 8; nid++)
			{
				// neighbor tile agnle (45, 135, 225, 315, 0, 90, 180, 270)
				int n_angle = (nid & 3) * 2 + !(nid >> 2);
				MapXY n_pos = GetNeighborTile8D(task.pos, n_angle);
				if (!n_pos.IsSelected())
					continue;
				int nxy = ConvXY(n_pos);

				// skip if already assigned
				if (modz[nxy])
					continue;

				uint32_t n_flags = L1_flags[ConvXY(n_pos)];
				uint32_t new_flags = n_flags;

				if (!(ref_flags & Sprite::IS_GRASS))
				{
					// ref tile is single class: need to make transition to neighbors

					if ((ref_flags & terr_base) != (n_flags & terr_base))
					{
						new_flags = ref_flags & terr_base;
						Task task = { n_pos, new_flags };
						task_list.push_back(task);
					}
				}
				else if ((n_flags & terr_base) != (ref_flags & terr_base) && !(n_flags & Sprite::IS_GRASS))
				{
					// neighbor is single class, but different than desired: base

					new_flags = Sprite::IS_GRASS;

					Task task = { n_pos, new_flags };
					task_list.push_back(task);
				}

			}

		}

	}


	// expand modified area by 1 (possibly not enough for many terrains?)
	for (int y = 0; y < y_size; y++)
	{
		for (int x = 0; x < x_size; x++)
		{
			for (int nid = 0; nid < 8; nid++)
			{
				MapXY n_pos = GetNeighborTile8D(x, y, nid);
				int nxy = ConvXY(n_pos);

				if (!n_pos.IsSelected())
					continue;

				if (modz[ConvXY(x, y)] != 1)
					continue;

				if (modz[nxy] != 0)
					continue;

				modz[nxy] = 2;
			}
		}
	}

	// try retexture
	ReTexture(modz, status_cb);

	delete[] modz;

	return(0);
}


