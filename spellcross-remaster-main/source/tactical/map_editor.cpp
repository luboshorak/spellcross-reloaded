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
#include <cstdlib>
#include <vector>
#include <tuple>

//-------------------------------------------------------------------------------------------------
// Copy buffer stuff
//-------------------------------------------------------------------------------------------------

// set buffer content to object
int SpellMap::SetBuffer(SpellObject* obj)
{
	if (!obj)
		return(1);

	// try obtain data of object
	ClearBuffer();
	LockMap();
	int res = obj->GetObjectData(&copy_buf.pos, &copy_buf.tiles, &copy_buf.pnms);
	ReleaseMap();
	return(res);
}

// set buffer content to sprite
int SpellMap::SetBuffer(Sprite* spr)
{
	if (!spr)
		return(1);

	ClearBuffer();
	LockMap();
	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	if (spr->land_type)
	{
		// is L1 sprite
		tile.L1 = spr;
	}
	else
	{
		// is L2 sprite
		tile.L2 = spr;
	}
	tile.elev = 0;
	tile.flags = spr->GetMapFlags();
	copy_buf.tiles.push_back(tile);
	ReleaseMap();

	return(0);
}

// set buffer content to ANM
int SpellMap::SetBuffer(AnimL1* anm)
{
	if (!anm)
		return(1);

	ClearBuffer();
	LockMap();

	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	copy_buf.tiles.push_back(tile);
	MapLayer3 new_anm;
	new_anm.anim = anm;
	new_anm.frame_limit = anm->frames.size();
	new_anm.frame_ofs = rand() % new_anm.frame_limit;
	copy_buf.anms.push_back(new_anm);
	ReleaseMap();
	return(0);
}

// set buffer content to PNM
int SpellMap::SetBuffer(AnimPNM* pnm, int x_ofs, int y_ofs)
{
	if (!pnm || pnm->frames.empty())
		return(1);

	ClearBuffer();
	LockMap();
	copy_buf.pos.push_back(MapXY(0, 0));
	MapSprite tile;
	copy_buf.tiles.push_back(tile);
	MapLayer4 new_pnm;
	new_pnm.anim = pnm;
	new_pnm.x_ofs = x_ofs;
	new_pnm.y_ofs = y_ofs;
	new_pnm.frame_limit = pnm->frames.size();
	new_pnm.frame_ofs = rand() % new_pnm.frame_limit;
	copy_buf.pnms.push_back(new_pnm);
	ReleaseMap();

	return(0);
}

// set buffer with tool, eventually cycle objects of the tool (or randomize for multi-tile selection)
int SpellMap::SetBuffer(SpellTool& tool, int cycle)
{
	ClearBuffer();

	if (!tool.isActive())
		return(1);
	if (!tool.isTool())
		return(1);

	// get selection tiles
	auto rsel = GetRelSelection();
	if (rsel.size() > 1)
		cycle = 0;

	// select sprites (priority) or objects
	auto tool_sprites = terrain->GetToolSprites(tool);
	auto tool_objects = terrain->GetToolObjects(tool);
	int tool_items_count = tool_sprites.size();
	if (!tool_items_count)
		tool_items_count = tool_objects.size();
	if (!tool_items_count)
		return(1);

	// cycle tool items
	static int tool_item_id = 0;
	tool_item_id += cycle;
	if (cycle > 0 && tool_item_id >= tool_items_count)
		tool_item_id = 0;
	if (cycle < 0 && tool_item_id < 0)
		tool_item_id = tool_items_count - 1;
	if (cycle == 0)
		tool_item_id = rand() % tool_items_count;

	// no sprites, use objects?
	if (tool_sprites.empty())
		return(SetBuffer(tool_objects[tool_item_id]));

	// sprites mode
	LockMap();
	for (auto& pos : rsel)
	{
		if (rsel.size() > 1)
			tool_item_id = rand() % tool_items_count;
		auto tool_sprite = tool_sprites[tool_item_id];

		copy_buf.pos.push_back(pos);
		MapSprite tile;
		if (tool_sprite->land_type == 0)
			tile.L2 = tool_sprite;
		else
			tile.L1 = tool_sprite;
		tile.flags = tool_sprite->GetMapFlags();
		tile.elev = 0;
		copy_buf.tiles.push_back(tile);
	}
	ReleaseMap();

	return(0);
}

// copy map data for copy&paste actions
void SpellMap::CopyBuffer(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	ClearBuffer();

	if (posxy.empty())
		return;

	LockMap();

	// find base elevation
	int elev = 1 << 30;
	MapXY ref(1 << 30, 1 << 30);
	for (int k = 0; k < posxy.size(); k++)
	{
		ref.x = (std::min)(posxy[k].x, ref.x);
		ref.y = (std::min)(posxy[k].y, ref.y);
		int xy = ConvXY(posxy[k]);
		MapSprite sprite = tiles[xy];
		elev = (std::min)(sprite.elev, elev);
	}
	// reference position is cursor
	ref = posxy[0];
	// ref tile is on even tile
	bool y_is_even = !(ref.y & 1);


	// store tile list	
	MapXY ref2(1 << 30, 1 << 30);
	for (int k = 0; k < posxy.size(); k++)
	{
		// relative tile positions
		MapXY pos;
		pos.x = posxy[k].x - ref.x;
		pos.y = posxy[k].y - ref.y;
		if (!y_is_even && (posxy[k].y & 1))
			pos.x--; // aligning zig-zag tile x-offsets
		copy_buf.pos.push_back(pos);
		ref2.x = (std::min)(pos.x, ref2.x);
		ref2.y = (std::min)(pos.y, ref2.y);

		int xy = ConvXY(posxy[k]);
		MapSprite sprite = tiles[xy];
		sprite.elev -= elev;
		if (!layers.lay1)
		{
			// no terrain layer
			sprite.L1 = NULL;
		}
		if (!layers.lay2)
		{
			// no objects layer
			sprite.L2 = NULL;
		}
		if (!sprite.L1 && !sprite.L2)
			sprite.flags = 0x00;
		copy_buf.tiles.push_back(sprite);

		MapLayer3 tile_anm = MapLayer3(NULL, pos.x, pos.y);
		if (layers.anm)
		{
			for (auto& anm : L3)
			{
				if (anm.x_pos == posxy[k].x && anm.y_pos == posxy[k].y)
				{
					// some ANM found at target pos
					tile_anm = anm;
					break;
				}
			}
		}
		copy_buf.anms.push_back(tile_anm);

		MapLayer4 tile_pnm = MapLayer4(NULL, pos.x, pos.y);
		if (layers.pnm)
		{
			for (auto& pnm : L4)
			{
				if (pnm.x_pos == posxy[k].x && pnm.y_pos == posxy[k].y)
				{
					// some ANM found at target pos
					tile_pnm = pnm;
					break;
				}
			}
		}
		copy_buf.pnms.push_back(tile_pnm);


	}
	// align from 0,0 (lazy solution)
	for (int k = 0; k < copy_buf.pos.size(); k++)
	{
		copy_buf.pos[k].x -= ref2.x;
		copy_buf.anms[k].x_pos -= ref2.x;
		copy_buf.pnms[k].x_pos -= ref2.x;
	}

	ReleaseMap();
}

// cut map objects layer map data for copy&paste actions
void SpellMap::CutBuffer(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	layers.anm = false;
	layers.pnm = false;
	layers.lay1 = false;
	CopyBuffer(posxy, layers);
	if (layers.lay2)
		DeleteSelObjects(posxy, layers);
}

// clear copy buffer
void SpellMap::ClearBuffer()
{
	LockMap();
	copy_buf.pos.clear();
	copy_buf.tiles.clear();
	copy_buf.anms.clear();
	copy_buf.pnms.clear();
	ReleaseMap();
}

// paste from copy buffer
void SpellMap::PasteBuffer(std::vector<MapSprite>& tiles, std::vector<MapLayer3>& anms, std::vector<MapLayer4>& pnms, std::vector<MapXY>& start, std::vector<MapXY>& escape, std::vector<MapXY>& target, MapXY& posxy)
{
	if (copy_buf.pos.empty() || !posxy.IsSelected())
		return;

	LockMap();
	HaltUnitRanging(true);

	MapXY sel = posxy;
	// center of object
	int ref_x = 0;
	int ref_y = 0;
	for (const auto& pos : copy_buf.pos)
	{
		ref_x += pos.x;
		ref_y += pos.y;
	}
	ref_x /= copy_buf.pos.size();
	ref_y /= copy_buf.pos.size();
	//ref_y = (ref_y/2)*2;
	ref_x += ((ref_y & 1) && (sel.y & 1)) ? 1 : 0;

	sel = sel - MapXY(ref_x, ref_y);

	for (int k = 0; k < copy_buf.pos.size(); k++)
	{
		MapXY pos = copy_buf.pos[k];
		int x = sel.x + pos.x + (((sel.y & 1) && (pos.y & 1)) ? -1 : 0);
		int y = sel.y + pos.y;
		int mxy = ConvXY(x, y);
		if (x >= 0 && y >= 0 && x < x_size && y < y_size)
		{
			auto& tile = copy_buf.tiles[k];
			if (tile.L2 == start_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_START);
			}
			else if (tile.L2 == escape_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_ESCAPE);
			}
			else if (tile.L2 == target_sprite)
			{
				std::vector<MapXY> sspos = { MapXY(x,y) };
				PlaceStartEscape(sspos, start, escape, target, SpellMap::SPEC_TILE_TARGET);
			}
			else
			{
				// terrain and objects layers
				if (tile.L1 && !tile.L2 && !tiles[mxy].L2)
					tiles[mxy].flags = tile.flags;
				if (tile.L1)
				{
					tiles[mxy].L1 = tile.L1;
					tiles[mxy].elev += tile.elev;
				}
				if (tile.L2)
				{
					tiles[mxy].L2 = tile.L2;
					tiles[mxy].flags = tile.flags;
				}
			}
			if (k < copy_buf.anms.size())
			{
				// ANM layer
				auto new_anm = copy_buf.anms[k];
				if (new_anm.frame_limit)
					new_anm.frame_ofs = std::rand() % new_anm.frame_limit;
				new_anm.x_pos = x;
				new_anm.y_pos = y;
				// remove existing tile
				for (int m = 0; m < anms.size(); m++)
					if (anms[m].x_pos == x && anms[m].y_pos == y)
					{
						anms.erase(anms.begin() + m);
						break;
					}
				// place new one
				if (new_anm.anim)
					anms.push_back(new_anm);
			}
			if (k < copy_buf.pnms.size())
			{
				// PNM layer
				auto new_pnm = copy_buf.pnms[k];
				if (new_pnm.frame_limit)
					new_pnm.frame_ofs = std::rand() % new_pnm.frame_limit;
				new_pnm.x_pos = x;
				new_pnm.y_pos = y;
				// remove existing tile
				for (int m = 0; m < pnms.size(); m++)
					if (pnms[m].x_pos == x && pnms[m].y_pos == y)
					{
						pnms.erase(pnms.begin() + m);
						break;
					}
				// place new one
				if (new_pnm.anim)
					pnms.push_back(new_pnm);
			}
		}
	}


	ResumeUnitRanging(false);
	ReleaseMap();
}

// has copy buffer something in it?
bool SpellMap::isCopyBufferFull()
{
	return(copy_buf.pos.size() && copy_buf.tiles.size());
}


// delete selected objects from map
int SpellMap::DeleteSelObjects(std::vector<MapXY>& posxy, SpellMap::Layers layers)
{
	LockMap();
	HaltUnitRanging(true);
	int removed = 0;
	for (auto& pos : posxy)
	{
		if (!pos.IsSelected())
			continue;
		auto& tile = tiles[ConvXY(pos)];
		if (tile.L2 && layers.lay2)
		{
			tile.L2 = 0;
			tile.flags = 0x00;
			removed++;
		}
		if (layers.anm)
			removed += ~RemoveANM(&pos);
		if (layers.pnm)
			removed += ~RemovePNM(&pos);
	}
	ResumeUnitRanging(false);
	ReleaseMap();
	return(removed);
}

// paste random sprites from a list
int SpellMap::PasteRandSprites(std::vector<MapSprite>& tiles, std::vector<MapXY>& posxy, std::vector<Sprite*>& sprites, bool force_rand = false)
{
	if (sprites.empty())
		return(1);

	LockMap();
	HaltUnitRanging(true);

	// regenerate random sprite ids?
	static std::vector<int> rand_list = {};
	auto max_rnd = std::max_element(rand_list.begin(), rand_list.end());
	if (rand_list.size() != posxy.size() || rand_list.empty() || *max_rnd >= sprites.size() || force_rand)
	{
		rand_list.assign(posxy.size(), 0);
		std::generate(rand_list.begin(), rand_list.end(), [sprites]() {return rand() % sprites.size(); });
	}

	// for each selection:
	for (int k = 0; k < posxy.size(); k++)
	{
		MapXY pos = msel[k];
		if (pos.x < 0 || pos.y < 0 || pos.x >= x_size || pos.y >= y_size)
			continue;

		auto mpos = ConvXY(pos);
		auto sid = rand_list[k];
		auto sprite = sprites[sid];
		if (!sprite->land_type)
			tiles[mpos].L2 = sprite;
		else
			tiles[mpos].L1 = sprite;
	}

	ResumeUnitRanging(false);
	ReleaseMap();
	return(0);
}


// update map persistent selection by list of selected tiles
void SpellMap::SelectTiles(vector<MapXY> tiles, int mode)
{
	// modify selection array
	for (int k = 0; k < tiles.size(); k++)
	{
		if (mode == SELECT_ADD)
			select[ConvXY(tiles[k])] = 1;
		else if (mode == SELECT_CLEAR)
			select[ConvXY(tiles[k])] = 0;
		else if (mode == SELECT_XOR)
			select[ConvXY(tiles[k])] ^= 1;
	}
}
// (de)select all tiles in visible map range (ignores borders where are mostly some texture mismatches)
void SpellMap::SelectTiles(int mode)
{
	for (int y = 0; y < y_size; y++)
		for (int x = 0; x < x_size; x++)
			if (mode == SELECT_ADD && TileIsVisible(x, y))
				select[ConvXY(x, y)] = 1;
			else if (mode == SELECT_CLEAR)
				select[ConvXY(x, y)] = 0;
}
// return list of persistent selections
vector<MapXY> SpellMap::GetPersistSelections()
{
	vector<MapXY> list;
	for (int y = 0; y < y_size; y++)
		for (int x = 0; x < x_size; x++)
		{
			if (select[ConvXY(x, y)])
			{
				MapXY pxy(x, y);
				list.push_back(pxy);
			}
		}
	return(list);
}




// analyze map selection
vector<MapXY>& SpellMap::GetSelections(TScroll* scroll)
{
	int m, n, i, j;

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// check & fix surface and scroll ranges
	if (!RenderPrepare(scroll))
	{
		// default no selection
		MapXY selxy = sel;

		if (scroll->Commit())
		{
			// no select found yet
			selxy.x = -1;
			selxy.y = -1;

			// get scroll position
			auto [dx, dy] = scroll->GetScroll();
			// get cursor position relative to scroll
			auto [xref, yref] = scroll->GetCursor();

			const int smooth = 1;

			// ###todo: this whole thing is just awful and should be reworked! Here should not be direct access to sprite data - move to Sprite class.
			//          also it is ineffective. Should be more analytical to reduce search range.
			// find selection tiles
			for (m = 0; m < ys_size; m++)
			{
				if (m + ys_ofs * 2 >= y_size)
					break;
				for (n = 0; n < xs_size; n++)
				{
					if (n + xs_ofs >= x_size)
						break;
					// --- for every valid tile ---

					// get map tile
					auto* tile = &tiles[(m + ys_ofs * 2) * x_size + n + xs_ofs];
					Sprite* sid = tile->L1;
					int sof = tile->elev;

					// get dimensions for current tile slope
					char sn = sid->name[2]; /* tile slope */
					int so = sid->y_ofs; /* vertical offset */
					int sx = spelldata->special.solid[sn - 'A'].x_size;
					int sy = spelldata->special.solid[sn - 'A'].y_size;


					// pixel coordinates of search rect
					int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
					int ymn = -((dy / 48 <= MSYOFST ? (dy / 48) * 48 : MSYOFST * 48) + (dy % 48) * smooth);
					int xmn = mxx - ((dx >= 80 ? (80) : (0)) + (dx % 80) * smooth);
					if (sn == 'C' || sn == 'D' || sn == 'M' || sn == 'B')
						ymn += (m * 24 - sy + 47 - sof * 18 + MSYOFS + 50);
					else if (sn == 'L' || sn == 'F')
						ymn += (m * 24 - sy + 29 - sof * 18 + MSYOFS + 50);
					else
						ymn += (m * 24 - sof * 18 + MSYOFS + 50);

					// now decide which tile is selected in search rect
					if (yref != -1 && yref > ymn && yref < ymn + sy &&
						xref != -1 && xref > xmn && xref < xmn + sx)
					{
						// we are somewhere in the expected tile area - check if we are in tile polygons
						// tile data
						unsigned char* seld = spelldata->special.solid[sn - 'A'].data.data();
						int sla = 0;
						for (i = 0; i < sy; i++)
						{
							unsigned char oo = *((unsigned int*)seld); seld += 4;
							unsigned char nn = *((unsigned int*)seld); seld += 4;
							if (nn == 0)
								continue;
							if ((yref - ymn) == i && (xref - xmn) >= oo && (xref - xmn) < (oo + nn) &&
								seld[xref - xmn - oo] != 0)
							{
								sla = 1;
								break;
							}
							seld += nn;
						}

						// some valid?
						if (sla)
						{
							// yaha, remember which one and leave
							selxy.x = n + xs_ofs;
							selxy.y = m + ys_ofs * 2;
							goto seldone;
						}
					}
				}
			}
		seldone:

			// store selection
			sel = selxy;

			// first multiselect item is always central
			msel.clear();
			msel.push_back(selxy);

			// find multiselect tiles:
			if (selxy.IsSelected())
			{
				// selection size
				int size = scroll->GetSize();
				int minref = -(size - 1) / 2;

				for (j = 0; j < size; j++)
				{
					for (i = 0; i < size; i++)
					{
						// this point
						MapXY pxy;
						pxy.x = (selxy.x * 2 + ((selxy.y % 2) ? 0 : 1) + minref + i + minref + j) >> 1;
						pxy.y = selxy.y + minref + j - (minref + i);

						// skip point if center point
						if (pxy.x == selxy.x && pxy.y == selxy.y)
							continue;

						// put new point to list
						if (pxy.x < x_size && pxy.x >= 0 && pxy.y < y_size && pxy.y >= 0)
							msel.push_back(pxy);
					}
				}
			}

		}
	}

	return(msel);
}
// get selector tiles relative to center
std::vector<MapXY> SpellMap::GetRelSelection(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// first multiselect item is always central
	std::vector<MapXY> list;
	MapXY selxy = { 100,100 };
	list.push_back(selxy - selxy);

	// selection size
	int size = scroll->GetSize();
	int minref = -(size - 1) / 2;
	for (int j = 0; j < size; j++)
	{
		for (int i = 0; i < size; i++)
		{
			// this point
			MapXY pxy;
			pxy.x = (selxy.x * 2 + ((selxy.y % 2) ? 0 : 1) + minref + i + minref + j) >> 1;
			pxy.y = selxy.y + minref + j - (minref + i);

			// skip point if center point
			if (pxy.x == selxy.x && pxy.y == selxy.y)
				continue;

			// put new point to list
			list.push_back(pxy - selxy);
		}
	}
	return(list);
}

// clear last selection (when leaving valid map area)
void SpellMap::ClearSelections()
{
	msel.clear();
}
// get center selection
MapXY SpellMap::GetSelection(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	vector<MapXY>& sel = GetSelections(scroll);
	if (sel.size())
		return(sel[0]);
	else
		return(MapXY());
}


// get selection elevation
int SpellMap::GetElevation(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);
	if (sel.IsSelected())
	{
		return((tiles[ConvXY(sel)].elev));
	}
	else
		return(0);
}
// get L1 terrain tile name
const char* SpellMap::GetL1tileName(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected())
	{
		// return tile name
		return(tiles[ConvXY(sel)].L1->name.c_str());
	}
	else
		return(NULL);
}

// get L2 object tile name
const char* SpellMap::GetL2tileName(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected() && tiles[ConvXY(sel)].L2)
	{
		// return tile name
		return(tiles[ConvXY(sel)].L2->name.c_str());
	}
	else
		return(NULL);
}

// get map flag array's object height
int SpellMap::GetFlagHeight(MapXY* sel)
{
	return((tiles[ConvXY(sel)].flags >> 4) & 0x0F);
}
// get map flag array's flag part
int SpellMap::GetFlagFlag(MapXY* sel)
{
	return((tiles[ConvXY(sel)].flags) & 0x0F);
}
// get flags for given tile (###todo: decode what those flags actually means?)
tuple<int, int, int> SpellMap::GetTileFlags(TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// fix selection
	MapXY sel = GetSelection(scroll);

	if (sel.IsSelected())
	{
		// return tile name
		return { GetFlagFlag(&sel), GetFlagHeight(&sel), tiles[ConvXY(sel)].flags };
	}
	else
		return { 0,0,0 };
}
// return vector of sprites matching the given selection
vector<Sprite*> SpellMap::GetL1sprites(vector<MapXY>& selection)
{
	vector<Sprite*> list;
	for (int k = 0; k < selection.size(); k++)
	{
		Sprite* spr = NULL;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].L1;
		list.push_back(spr);
	}
	return(list);
}
// return vector of sprites matching the given selection
vector<Sprite*> SpellMap::GetL2sprites(vector<MapXY>& selection)
{
	vector<Sprite*> list;
	for (int k = 0; k < selection.size(); k++)
	{
		Sprite* spr = NULL;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].L2;
		list.push_back(spr);
	}
	return(list);
}
// return vector of PNM matching the given selection
vector<MapLayer4> SpellMap::GetPNMs(vector<MapXY>& selection)
{
	vector<MapLayer4> list;
	for (auto& pos : selection)
	{
		for (auto& pnm : L4)
			if (pnm.x_pos == pos.x && pnm.y_pos == pos.y)
			{
				list.push_back(pnm);
				break;
			}
	}
	return(list);
}
// return vector of L1/2 flags matching the given selection
vector<uint8_t> SpellMap::GetFlags(vector<MapXY>& selection)
{
	vector<uint8_t> list;
	for (int k = 0; k < selection.size(); k++)
	{
		uint8_t spr = 0x00;
		if (selection[k].IsSelected())
			spr = tiles[ConvXY(selection[k])].flags;
		list.push_back(spr);
	}
	return(list);
}
// return tile flags of the given selection
int SpellMap::GetFlags(MapXY selection)
{
	if (!selection.IsSelected() || selection.x >= x_size || selection.y >= y_size)
		return(0x00);
	return(tiles[ConvXY(selection)].flags);
}
// set tile flags
void SpellMap::SetFlags(MapXY selection, int flags)
{
	if (!selection.IsSelected() || selection.x >= x_size || selection.y >= y_size)
		return;
	tiles[ConvXY(selection)].flags = flags;
}
// set tile flags to multiple tiles
void SpellMap::SetFlags(std::vector<MapXY> selections, int flags)
{
	for (auto& pos : selections)
		SetFlags(pos, flags);
}


// edit map tile sprite (either terrain layer or objects layer) and try update tile flags
int SpellMap::EditTileSprite(Sprite* spr, MapXY* pos)
{
	if (!spr)
		return(1);

	// default position?
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (!posxy.IsSelected())
		return(1);

	LockMap();
	auto& tile = tiles[mxy];
	if (spr->land_type)
	{
		// terrain layer
		tile.L1 = spr;
		if (!tile.L2)
			tile.flags = spr->GetMapFlags();
	}
	else
	{
		// objects layer
		tile.L2 = spr;
		tile.flags = spr->GetMapFlags();
	}
	ReleaseMap();

	return(0);
}

// get map tile at position or current cursor if no explicit position given
MapSprite* SpellMap::GetTile(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(NULL);
	return(&tiles[mxy]);
}
// check presence of object at position or current cursor if no explicit position given
MapSprite* SpellMap::CheckObj(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(NULL);
	if (tiles[mxy].L2)
		return(&tiles[mxy]);
	return(NULL);
}
// remove object sprite at position or current cursor if no explicit position given
int SpellMap::RemoveObj(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto mxy = ConvXY(posxy);
	if (mxy < 0)
		return(1);
	LockMap();
	if (tiles[mxy].L2)
		tiles[mxy].flags = 0x00;
	tiles[mxy].L2 = NULL;
	ReleaseMap();
	return(0);
}

// get pointer to ANM sprite at position or current cursor if no explicit position given
MapLayer3* SpellMap::CheckANM(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& anm : L3)
		if (anm.x_pos == posxy.x && anm.y_pos == posxy.y)
			return(&anm);
	return(NULL);
}
// remove ANM sprite at position or current cursor if no explicit position given
int SpellMap::RemoveANM(MapXY* pos)
{
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (int k = 0; k < L3.size(); k++)
		if (L3[k].x_pos == posxy.x && L3[k].y_pos == posxy.y)
		{
			L3.erase(L3.begin() + k);
			ReleaseMap();
			return(0);
		}
	ReleaseMap();
	return(1);
}
// place or replace ANM at pos or current cursor if no explicit position given
int SpellMap::PlaceANM(MapXY* pos, AnimL1* anm)
{
	if (!anm)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	if (!pos->IsSelected())
		return(1);

	// remove eventual old anm
	RemoveANM(pos);

	// add new ANM
	LockMap();
	L3.emplace_back(anm, posxy.x, posxy.y, rand() % anm->frames.size(), anm->frames.size());
	ReleaseMap();

	return(0);
}
// try select ANM
void SpellMap::SelectANM(MapLayer3* anm)
{
	LockMap();
	if (!anm && anm_selection)
		anm_selection->in_placement = false;
	anm_selection = NULL;
	for (auto& item : L3)
		if (&item == anm)
			anm_selection = anm;
	ReleaseMap();
}
// get selected ANM
MapLayer3* SpellMap::SelectedANM()
{
	LockMap();
	for (auto& anm : L3)
		if (&anm == anm_selection)
		{
			ReleaseMap();
			return(anm_selection);
		}
	anm_selection = NULL;
	ReleaseMap();
	return(anm_selection);
}
// move ANM to new position
int SpellMap::MoveANM(MapLayer3* anm, MapXY pos)
{
	if (!anm)
		return(1);
	if (!pos.IsSelected())
		return(1);

	// do not allow overlap with other PNM
	for (auto& item : L3)
		if (item.x_pos == pos.x && item.y_pos == pos.y)
			return(1);

	LockMap();
	anm->x_pos = pos.x;
	anm->y_pos = pos.y;
	ReleaseMap();
	return(0);
}


// get pointer to PNM animation at position or current cursor if no explicit position given
MapLayer4* SpellMap::CheckPNM(MapXY* pos)
{
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& pnm : L4)
		if (pnm.x_pos == posxy.x && pnm.y_pos == posxy.y)
			return(&pnm);
	return(NULL);
}
// remove PNM animation at position or current cursor if no explicit position given
int SpellMap::RemovePNM(MapXY* pos)
{
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (int k = 0; k < L4.size(); k++)
		if (L4[k].x_pos == posxy.x && L4[k].y_pos == posxy.y)
		{
			pnm_selection = NULL;
			L4.erase(L4.begin() + k);
			ReleaseMap();
			return(0);
		}
	ReleaseMap();
	return(1);
}
// place or replace PNM at pos or current cursor if no explicit position given
int SpellMap::PlacePNM(MapXY* pos, AnimPNM* pnm, int x_ofs, int y_ofs)
{
	if (!pnm)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	if (!pos->IsSelected())
		return(1);

	// remove eventual old PNM
	RemovePNM(pos);

	// add new PNM
	LockMap();
	L4.emplace_back(pnm, posxy.x, posxy.y, x_ofs, y_ofs, rand() % pnm->frames.size(), pnm->frames.size());
	ReleaseMap();

	return(0);
}
// try select PNM
void SpellMap::SelectPNM(MapLayer4* pnm)
{
	LockMap();
	if (!pnm && pnm_selection)
		pnm_selection->in_placement = false;
	pnm_selection = NULL;
	for (auto& item : L4)
		if (&item == pnm)
			pnm_selection = pnm;
	ReleaseMap();
}
// get selected PNM
MapLayer4* SpellMap::SelectedPNM()
{
	LockMap();
	for (auto& pnm : L4)
		if (&pnm == pnm_selection)
		{
			ReleaseMap();
			return(pnm_selection);
		}
	pnm_selection = NULL;
	ReleaseMap();
	return(pnm_selection);
}
// move PNM to new position
int SpellMap::MovePNM(MapLayer4* pnm, MapXY pos)
{
	if (!pnm)
		return(1);
	if (!pos.IsSelected())
		return(1);

	// do not allow overlap with other PNM
	for (auto& item : L4)
		if (item.x_pos == pos.x && item.y_pos == pos.y)
			return(1);

	LockMap();
	pnm->x_pos = pos.x;
	pnm->y_pos = pos.y;
	ReleaseMap();
	return(0);
}


// check presence of sound at pos or current cursor if no explicit position given
MapSound* SpellMap::CheckSound(MapXY* pos, MapSound::SoundType type)
{
	if (!sounds)
		return(NULL);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	for (auto& snd : sounds->sounds)
		if (snd.GetPosition() == posxy && (snd.GetType() == type || type == MapSound::SoundType::BOTH))
			return(&snd);
	return(NULL);
}
// try select sound
void SpellMap::SoundSelect(MapSound* sound)
{
	if (!sounds)
		return;
	LockMap();
	if (!sound && sound_selection)
		sound_selection->in_placement = false;
	sound_selection = NULL;
	for (auto& snd : sounds->sounds)
		if (&snd == sound)
			sound_selection = sound;
	ReleaseMap();
}
// get selected sound
MapSound* SpellMap::SoundSelected()
{
	if (!sounds)
		return(NULL);
	LockMap();
	for (auto& snd : sounds->sounds)
		if (&snd == sound_selection)
		{
			ReleaseMap();
			return(sound_selection);
		}
	sound_selection = NULL;
	ReleaseMap();
	return(sound_selection);
}
// move sound to new position
int SpellMap::SoundMove(MapSound* sound, MapXY pos, bool remap)
{
	if (!sounds)
		return(1);
	if (!sound)
		return(1);

	// do not allow overlap with other sound
	for (auto& snd : sounds->sounds)
		if (snd.GetPosition() == pos)
			return(1);

	LockMap();
	if (remap)
	{
		//###todo: add sounds lock?
		sounds->ClearSounds();
	}
	sound->SetPosition(pos);
	if (remap)
	{
		sounds->InitSounds();
		sounds->UpdateMaps();
	}
	ReleaseMap();
	return(0);
}
// remove map sound
int SpellMap::SoundRemove(MapXY* pos)
{
	if (!sounds)
		return(1);
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;

	LockMap();
	//###todo: add sounds lock?
	sounds->ClearSounds();
	for (int k = 0; k < sounds->sounds.size(); k++)
		if (sounds->sounds[k].GetPosition() == posxy)
		{
			if (&sounds->sounds[k] == sound_selection)
				sound_selection = NULL;
			sounds->sounds.erase(sounds->sounds.begin() + k);
			break;
		}
	sounds->InitSounds();
	sounds->UpdateMaps();
	ReleaseMap();
	return(0);
}
// edit sound at position
int SpellMap::SoundEdit(SpellSample* new_sound, MapSound::SoundType type, MapXY* pos)
{
	if (!sounds)
		return(1);
	LockMap();
	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	auto snd = CheckSound(&posxy);
	if (snd)
	{
		//###todo: add sounds lock?
		sounds->ClearSounds();
		if (new_sound)
			snd->SetSample(new_sound);
		if (type != MapSound::SoundType::BOTH)
			snd->SetType(type);
		sounds->InitSounds();
		sounds->UpdateMaps();
	}
	ReleaseMap();
	return(0);
}
// add new sound at position
MapSound* SpellMap::SoundAdd(SpellSample* new_sound, MapSound::SoundType type, MapXY* pos)
{
	if (!sounds)
		return(NULL);
	if (!new_sound)
		return(NULL);

	auto posxy = GetSelection();
	if (pos)
		posxy = *pos;
	LockMap();
	//###todo: add sounds lock?
	sounds->ClearSounds();
	auto snd = CheckSound(&posxy);
	if (snd)
		SoundRemove(&posxy);
	sounds->sounds.emplace_back(posxy, new_sound, type);
	sounds->InitSounds();
	sounds->UpdateMaps();
	ReleaseMap();
	return(&sounds->sounds.back());
}



