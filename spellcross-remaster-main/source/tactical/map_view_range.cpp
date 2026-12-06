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
#include "map_visibility_internal.h"
#include "../runtime_diagnostics.h"
#include "../tactical_navigation_rules.h"
#include "../tactical_ai_target_rules.h"
#include "../tactical_reaction_fire_rules.h"
#include <wx/rawbmp.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <cstring>

using spellcross_map_detail::MarkObservedUnit;

void spellcross_map_detail::MarkObservedUnit(MapUnit* unit)
{
    if (unit->is_visible < 2)
        unit->was_moved = true;
    unit->is_visible = 2;
    unit->was_seen = true;
    unit->attack_contact_restore = -1;
}

// ----------------------------------------------------------------------------
// Unit View/Attack Ranging Stuff (uses thread, so carefuly handle race conditions!)
// ----------------------------------------------------------------------------
SpellMap::ViewRange::ViewRange(SpellMap* map)
{
	this->map = map;

	was_new_contact = false;

	// Publish initialized control fields before starting the view worker.
	// The constructor immediately submits initial mask/visibility work.
	state = ThreadCtrl::IDLE;
	is_halted = true;
	was_halted = 1;
	thread = new std::thread(&SpellMap::ViewRange::Worker, this);

	// make initial z-mask map
	PrepareUnitsViewMask(true);
	ClearUnitsView(ClearMode::RESET, true);

	// init attack range
	AttackRangeInit();

	// worker allowed to do stuff
	is_halted = true;
	was_halted = 1;
}
SpellMap::ViewRange::~ViewRange()
{
	// terminate thread
	ctrl_lock.lock();
	state = EXIT;
	ctrl_lock.unlock();
	thread->join();
	delete thread;

	ClearTasks();
}

// clear all pending tasks in queue, current task may still be running (thread safe)
void SpellMap::ViewRange::ClearTasks()
{
	ctrl_lock.lock();
	while (!pending.empty())
		pending.pop_front();
	ctrl_lock.unlock();
}

// lock/release result variables (use when accessing ranging results outside ranging functions)
void SpellMap::ViewRange::ResultLock(bool lock)
{
	if (lock)
		result_lock.lock();
	else
		result_lock.unlock();
}

// is worker ready to process next command (IDLE?)
int SpellMap::ViewRange::isIdle()
{
	// Worker publishes its state and deque under ctrl_lock; an atomic state
	// alone does NOT make inspecting std::deque concurrently safe.
	std::lock_guard<std::mutex> guard(ctrl_lock);
	return state == ThreadCtrl::IDLE && pending.empty();
}

// wait to idle state (thread safe), optional stop, optional lock of new tasks
int SpellMap::ViewRange::WaitIdle()
{
	if (is_halted)
		return(1);

	// Never silently proceed while a worker is still using map/unit memory.
	// Report prolonged waits, without spamming a 10ms frame-by-frame log.
	auto next_warning = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!isIdle())
	{
		if (std::chrono::steady_clock::now() >= next_warning)
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"ViewRange::WaitIdle waiting >5s (possible stalled visibility task)");
			next_warning = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		}
		std::this_thread::sleep_for(1ms);
	}
	return(0);
}
// wait to finish tasks, then lock addition of new tasks
/*void SpellMap::ViewRange::Lock()
{
	WaitIdle(false,true);
}*/
// unlock new tasks
/*void SpellMap::ViewRange::Unlock()
{
	queue_lock.unlock();
}*/
// halt execution of tasks, use it when changing anything in map arrays (map, units, events, ...)
//  optional clear_tasks=true will remove pending tasks from queue
//  returns previous state so it can be resumed
bool SpellMap::ViewRange::Halt(bool clear_tasks)
{
	ctrl_lock.lock();
	was_halted++;
	is_halted = true;
	ctrl_lock.unlock();

	// Do not free map/unit data while a view worker is still reading it.
	const auto start = std::chrono::steady_clock::now();
	bool warned = false;
	while (state == ThreadCtrl::BUSY)
	{
		if (!warned && std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"ViewRange::Halt waiting over 5s for busy worker");
			warned = true;
		}
		std::this_thread::sleep_for(1ms);
	}

	if (clear_tasks)
		ClearTasks();

	return(was_halted);
}
// resume execution of tasks after Halt(), optional resume=false will restore state before Halt()
void SpellMap::ViewRange::Resume(bool resume)
{
	ctrl_lock.lock();
	if (resume)
	{
		is_halted = false;
		was_halted = 0;
	}
	else
	{
		// Halt() can be nested (e.g. unit deletion while another view task
		// is paused). Do not collapse the nesting counter to a boolean:
		// releasing one layer must not restart the worker prematurely.
		if (was_halted > 0)
			--was_halted;
		is_halted = was_halted > 0;
	}
	ctrl_lock.unlock();
}

// stop all pending calculations (thread safe)
/*void SpellMap::ViewRange::Stop()
{
	if(isIdle())
		return;

	// terminate pending operations and wait to idle
	WaitIdle(true, true);
	ClearTasks();
	Unlock();
}*/





// creates height map for unit view&fire range calculation, call this whenever map static content changes (destroyed walls), thread safe
int SpellMap::ViewRange::PrepareUnitsViewMask(bool immediate)
{
	// optional stop pending calculations
	if (immediate)
	{
		// cleanup pending tasks
		Halt(true);
	}

	// add task
	queue_lock.lock();
	ctrl_lock.lock();
	pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::MASK, false);
	ctrl_lock.unlock();
	queue_lock.unlock();

	// optional wait to finish
	if (immediate)
	{
		Resume();
		WaitIdle();
	}

	return(0);
}
// core function to be called from Worker() thread
int SpellMap::ViewRange::PrepareUnitsViewMaskCore()
{
	// allocate mask
	const int tile_size = VIEW_MASK_GRID;
	view_mask_x_size = (map->x_size) * tile_size + tile_size / 2 + 2;
	view_mask_y_size = (map->y_size + 1) * (tile_size / 2) + 2;
	if (!view_mask.size())
	{
		view_map.assign(view_mask_x_size * view_mask_y_size, 0);
		view_mask.assign(view_mask_x_size * view_mask_y_size, 0);
		view_mask_0.assign(view_mask_x_size * view_mask_y_size, 0);
	}

	// render mask
	for (int y = 0; y < map->y_size; y++)
	{
		for (int x = 0; x < map->x_size; x++)
		{
			int mxy = map->ConvXY(x, y);

			// tile origin (local coordinate system)
			int mxx = 1 + x * tile_size + (((y & 1) != 0) ? 0 : tile_size / 2);
			int myy = 1 + y * (tile_size / 2);

			// this tile L1 sprite
			Sprite* spr = map->tiles[mxy].L1;
			int flag = map->tiles[mxy].flags;

			// sprite origin (sprite coordinate system)
			double sxx = -40.0 + 0.5 * 80.0 / (tile_size - 1);
			double syy = -40.0 + 0.5 * 80.0 / (tile_size - 0);
			double ssx = 80.0 / (tile_size - 1);
			double ssy = 80.0 / (tile_size - 0);

			for (int n = 0; n < tile_size; n++)
			{
				for (int m = 0; m < tile_size - 1; m++)
				{
					if ((n < tile_size / 2 && m >= (tile_size / 2 - 1 - n) && m <= (tile_size / 2 - 1 + n)) || (n >= tile_size / 2 && m >= (n - tile_size / 2) && m <= (tile_size - 1 + tile_size / 2 - 1 - n)))
					{
						// get elevation of tile at this relative position
						double h = spr->GetTileZ(sxx + ssx * m, -(syy + ssy * n));
						// add terrain elevation
						h += map->tiles[mxy].elev * Sprite::TILE_ELEVATION;

						// store basic elevation (without objects)
						view_mask_0[mxx + m + (myy + n) * view_mask_x_size] = (unsigned)(std::max)(h, 0.0);
						view_map[mxx + m + (myy + n) * view_mask_x_size] = mxy;

						// include L2 objects to mask
						if (flag == 0x90)
						{
							// tree and stuff: elevate center part of tile
							const int rfrm = 1;
							if ((n >= rfrm + 1 && n < tile_size / 2 && m >= tile_size / 2 - 1 + rfrm - n && m <= tile_size / 2 - 1 - rfrm + n) ||
								(n >= tile_size / 2 && n <= tile_size - rfrm - 2 && m >= n - tile_size / 2 + rfrm - 0 && m <= tile_size - 1 + tile_size / 2 - 1 - n - (rfrm - 0)))
								h += 20.0;
						}
						else if (flag == 0x10 || flag == 0x20 || flag == 0x30)
						{
							// houses: elevete by hopefully height of object? this is unlear, but makes sense flag code is actual sprite z-size
							h += flag;
						}
						else if (flag == 0xA0 || flag == 0xB0 || flag == 0xC0 || flag == 0xD0 || flag == 0xE0 || flag == 0xF0)
						{
							// walls: full blocking
							if (n > 0 && n < tile_size - 1 && m > 0 && m < tile_size - 2)
								h += Sprite::TILE_ELEVATION;
						}
						view_mask[mxx + m + (myy + n) * view_mask_x_size] = (unsigned)(std::max)(h, 0.0);
					}
				}
			}
		}
	}
	return(0);
}

// render units view elevation map (mask) to bitmap (thread safe)
// do not forget destroy returned object!
wxBitmap* SpellMap::ViewRange::ExportUnitsViewZmap()
{
	// wait for valid data
	Halt();
	WaitIdle();
	ResultLock(true);
	Resume(false);

	// make raster for entire map
	wxBitmap* bmp = new wxBitmap(wxSize(view_mask_x_size, view_mask_y_size), 24);

	// get max Z
	int max_h = 0;
	for (auto& tile_h : view_mask)
		max_h = (std::max)(max_h, (int)tile_h);
	int gain = 65535 / max_h;

	// render 24bit RGB data to raw bmp buffer
	uint8_t* src = &view_mask[0];
	wxNativePixelData data(*bmp);
	wxNativePixelData::Iterator p(data);
	for (int y = 0; y < view_mask_y_size; y++)
	{
		uint8_t* scan = p.m_ptr;
		for (int x = 0; x < view_mask_x_size; x++)
		{
			uint8_t pix = (((uint32_t)*src * gain) >> 8);
			*scan++ = pix;
			*scan++ = pix;
			*scan++ = pix;
			src++;
		}
		p.OffsetY(data, 1);
	}

	ResultLock(false);

	return(bmp);
}

// get unit view map and mask <map tile ID, height>, where <x,y> are units_view...[] related coordinates (not equal to main render coordinates!)
tuple<int, int> SpellMap::ViewRange::GetUnitsViewMask(int x, int y, int plain_tile_id)
{
	int tile_id = view_map[x + y * view_mask_x_size];
	if (plain_tile_id == tile_id)
		return tuple(tile_id, view_mask_0[x + y * view_mask_x_size]);
	else
		return tuple(tile_id, view_mask[x + y * view_mask_x_size]);
}

// get unit view map/mask center coordinates <x,y,z> of tile (these are related to local units_vies... coordinates), the mxy or <x,y> are tile coordinates
tuple<int, int, int> SpellMap::ViewRange::GetUnitsViewTileCenter(MapXY mxy)
{
	return GetUnitsViewTileCenter(mxy.x, mxy.y);
}
tuple<int, int, int> SpellMap::ViewRange::GetUnitsViewTileCenter(int x, int y)
{
	// tile origin
	int mxx = 1 + x * VIEW_MASK_GRID + (((y & 1) != 0) ? 0 : VIEW_MASK_GRID / 2) + VIEW_MASK_GRID / 2;
	int myy = 1 + y * (VIEW_MASK_GRID / 2) + VIEW_MASK_GRID / 2;
	return tuple(mxx, myy, view_mask_0[mxx + myy * view_mask_x_size]);
}

// get unit view map/mask pixel coordinates <x,y,z> of tile (these are related to local units_vies... coordinates), the mxy or <x,y> are tile coordinates
vector<Txyz> SpellMap::ViewRange::GetUnitsViewTilePixels(MapXY mxy, int all)
{
	return(GetUnitsViewTilePixels(mxy.x, mxy.y, all));
}
vector<Txyz> SpellMap::ViewRange::GetUnitsViewTilePixels(int x, int y, int all)
{
	const int tile_size = VIEW_MASK_GRID;
	// tile origin
	int mxx = 1 + x * tile_size + (((y & 1) != 0) ? 0 : tile_size / 2);
	int myy = 1 + y * (tile_size / 2);

	// make list of all belonging pixels
	vector<Txyz> list;
	if (all)
	{
		list.reserve(tile_size * tile_size);
		for (int n = 0; n < tile_size; n++)
		{
			for (int m = 0; m < tile_size - 1; m++)
			{
				if ((n < tile_size / 2 && m >= (tile_size / 2 - 1 - n) && m <= (tile_size / 2 - 1 + n)) || (n >= tile_size / 2 && m >= (n - tile_size / 2) && m <= (tile_size - 1 + tile_size / 2 - 1 - n)))
				{
					list.emplace_back(mxx + m, myy + n, (int)(unsigned)view_mask_0[mxx + m + (myy + n) * view_mask_x_size]);
				}
			}
		}
	}
	else
	{
		// only selection of points (center + corners)
		list.reserve(5);
		list.emplace_back(mxx + tile_size / 2, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + tile_size / 2) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size / 2, myy + 0, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + 0) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size / 2, myy + tile_size - 1, (int)(unsigned)view_mask_0[mxx + tile_size / 2 + (myy + tile_size - 1) * view_mask_x_size]);
		list.emplace_back(mxx + 0, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + 0 + (myy + tile_size / 2) * view_mask_x_size]);
		list.emplace_back(mxx + tile_size - 2, myy + tile_size / 2, (int)(unsigned)view_mask_0[mxx + tile_size - 2 + (myy + tile_size / 2) * view_mask_x_size]);
	}
	return(list);
}


// immediate reset units view state to desired state (stops pending calculations first)
int SpellMap::ViewRange::ClearUnitsView(ClearMode clear, bool immediate)
{
	if (immediate)
	{
		// immediate mode
		Halt(true);
		ctrl_lock.lock();
		ResultLock(true);
		ClearUnitsViewCore(clear);
		ResultLock(false);
		ctrl_lock.unlock();
		Resume(false);
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, clear, Action::CLEAR, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}

	return(0);
}
// reset units view state to desired state (core function without mutex locks to be called from Worker() only)
int SpellMap::ViewRange::ClearUnitsViewCore(ClearMode clear, std::vector<int>* p_view)
{
	// update result directly (default)?
	if (!p_view)
		p_view = &view;

	if (clear == ClearMode::RESET)
	{
		// all tiles to never seen state
		p_view->assign(map->x_size * map->y_size, 0);

		// no units seen yet
		for (auto& unit : map->units)
		{
			unit->was_seen = false;
			unit->is_visible = 0;
			unit->attack_contact_restore = -1;
		}
	}
	else if (clear == ClearMode::HIDE || clear == ClearMode::HIDE_ALL)
	{
		// all visible to seen, but not visible
		if (p_view->size() != map->x_size * map->y_size)
			p_view->assign(map->x_size * map->y_size, 0);
		for (auto& pos : *p_view)
			if (pos == 2)
				pos = 1;
	}
	if (clear == ClearMode::HIDE_UNITS || clear == ClearMode::HIDE_ALL || clear == ClearMode::HIDE_ENEMY)
	{
		if (p_view->size() != map->x_size * map->y_size)
			p_view->assign(map->x_size * map->y_size, 0);

		// hide units
		for (auto& unit : map->units)
			if (unit->is_visible > 1 && (clear != ClearMode::HIDE_ENEMY || unit->is_enemy) && p_view->at(map->ConvXY(unit->coor)) != 2)
				unit->is_visible = 1;
	}

	

	// HIDE is terrain-only. Every living allied radar is recalculated by
	// AddUnitsView/Worker with the same sight/contact rules as other units.
	// Do not inject a second radar radius here: that bypasses discovery,
	// ignores elevation and can leak an opposing radar into the player map.

	return(0);
}

// clear unread detected events
void SpellMap::ViewRange::ClearEvents(bool cleanup)
{
	if (cleanup)
		Halt(true);

	ResultLock(true);
	was_new_contact = false;
	event_list.clear();
	ResultLock(false);

	Resume(false);
}

// add unit to task list with filtering of duplicite tasks (thread safe)
int SpellMap::ViewRange::AddViewUnitTask(MapUnit* unit, ClearMode clear, bool rec_events, bool report_contact)
{
	queue_lock.lock();
	ctrl_lock.lock();
	for (int k = pending.size() - 1; k >= 0; k--)
	{
		auto* task = &pending.at(k);
		if (task->action != Action::NONE)
			break;
		if (!task->unit)
			continue;
		if (task->unit->id != unit->id)
			continue;
		if (task->unit->coor != unit->coor)
			continue;
		if (task->clear != clear)
			continue;
		// Keep event detection when merging with a pending view-only task.
		task->detect_events = task->detect_events || rec_events;
		task->report_contact = task->report_contact || report_contact;
		ctrl_lock.unlock();
		queue_lock.unlock();
		return(1);
	}
	// no dupla found: add task	
	pending.emplace_back(unit, clear, Action::NONE, rec_events);
	pending.back().report_contact = report_contact;
	ctrl_lock.unlock();
	queue_lock.unlock();

	return(0);
}

// calculate unit view range, returns true if new contact detected and returns activated events list (thread safe)
//  with events new_contact waits to complete operation
void SpellMap::ViewRange::AddUnitView(MapUnit* unit, ClearMode clear, int* new_contact, vector<SpellMapEventRec*>* events)
{
	// Allied visibility must trigger events even when results are collected later.
	AddViewUnitTask(unit, clear, map->isGameMode() && !unit->is_enemy, new_contact != nullptr);

	// wait for results?
	if (!new_contact && !events)
		return;

	int contact = WaitResults(events);
	if (new_contact)
		*new_contact = contact;
}

// calculate unit view (thread safe), immediate = true wait for result
int SpellMap::ViewRange::CalcAttackRange(MapUnit* unit, bool immediate)
{
	queue_lock.lock();
	ctrl_lock.lock();
	pending.emplace_back(unit, ClearMode::NONE, Action::FIRE, false);
	ctrl_lock.unlock();
	queue_lock.unlock();

	// optional wait to finish
	if (immediate)
		WaitIdle();

	return(0);
}


// Side-effect-free direct-sight test for a single tile.  Defensive fire in the
// original game is a visibility event first and a weapon-range event second, so
// indirect-fire attack maps alone are not sufficient here.  This deliberately
// uses the same terrain mask, range rule and multisampled ray test as Worker().
bool SpellMap::ViewRange::HasDirectSight(MapUnit* unit, MapXY pos)
{
    return HasSightOrFireLineFrom(unit, unit ? unit->coor : MapXY(), pos, false);
}

bool SpellMap::ViewRange::HasFiringLineFrom(MapUnit* unit, MapXY from, MapXY pos)
{
    return HasSightOrFireLineFrom(unit, from, pos, true);
}

bool SpellMap::ViewRange::HasSightOrFireLineFrom(MapUnit* unit, MapXY ref_pos, MapXY pos, bool firing)
{
	if (!map || !unit || !unit->unit || !pos.IsSelected() || !ref_pos.IsSelected())
		return(false);
	if (pos.x >= map->x_size || pos.y >= map->y_size ||
        ref_pos.x >= map->x_size || ref_pos.y >= map->y_size)
		return(false);

    const int ref_mxy = map->ConvXY(ref_pos);
    const int next_mxy = map->ConvXY(pos);
    if (ref_mxy < 0 || next_mxy < 0 || ref_mxy >= (int)map->tiles.size() || next_mxy >= (int)map->tiles.size())
        return(false);
    const int ref_alt = map->tiles[ref_mxy].elev;
    const int next_alt = map->tiles[next_mxy].elev;

    if (firing)
    {
        // The conventional preview deliberately excludes the exceptional
        // radar and same-tile kamikaze fire-map modes.
        if (unit->unit->isActionKamikaze() ||
            (unit->radar_up && unit->unit->isActionToggleRadar()))
            return false;
        const auto* sprite = map->tiles[ref_mxy].L1;
        if (!sprite || ((unit->unit->fire_flags & SpellUnitRec::FIRE_NOT_SLOPES) &&
            map->tiles[ref_mxy].L1->GetSlope() != 'A'))
            return false;
        const bool indirect = unit->unit->isIndirectFire();
        if (!spellcross_tactical::AIPositionWithinWeaponRange(ref_pos, pos, unit->GetFireRange(),
            ref_alt, next_alt, indirect))
            return false;
        if (indirect)
            return true; // the normal indirect FIRE map does not cast rays
    }

	// Keep the height mask coherent with the normal view worker.  Map loading and
	// terrain edits normally prepare it already; the fallback is only for unusual
	// direct calls before the first view task has run.
	WaitIdle();
	if (view_mask.empty() || view_map.empty())
	{
		PrepareUnitsViewMask(true);
		WaitIdle();
	}
	if (view_mask.empty() || view_map.empty())
		return(false);

    if (!firing)
    {
        if (ref_pos == pos)
            return true;

        // Preserve the existing visibility rules; weapon previews use their
        // own range above, not the company's sight distance.
        if (unit->radar_up && unit->unit->isActionToggleRadar())
        {
            const int radar_range = unit->unit->action_params[2] +
                (std::max)(ref_alt - next_alt, 0);
            return (pos.Distance(ref_pos) - 0.5) <= radar_range;
        }
        const int view = unit->unit->sdir + (std::max)(ref_alt - next_alt, 0);
        if ((pos.Distance(ref_pos) - 0.5) > view)
            return false;
    }

	const int msx_ofs[4] = { 0,-1,-1, 0 };
	const int msy_ofs[4] = { 0, 0,-1,-1 };
	const int ms_count = 4;
	const int ms_count_min = 1;
	const int msx_org_ofs[4] = { 0,-1,-1, 0 };
	const int msy_org_ofs[4] = { 0, 0,-1,-1 };
	const int ms_org_count = 4;

	auto target_pix = GetUnitsViewTilePixels(pos, false);
	for (auto& target_pos : target_pix)
	{
		int rays_hit = 0;
		for (int org = 0; org < ms_org_count; ++org)
		{
			auto [x0b, y0b, z0b] = GetUnitsViewTileCenter(ref_pos);
			int x0 = x0b + msx_org_ofs[org];
			int y0 = y0b + msy_org_ofs[org];
			int z0 = (int)z0b + (unit->unit->isAir() ? 100 : 15);

			int x1 = target_pos.x;
			int y1 = target_pos.y;
			int z1 = target_pos.z + 8;

			int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
			int dy = abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
			int dz = abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
			int dm = (std::max)((std::max)(dx, dy), dz), i = dm;
			x1 = y1 = z1 = dm / 2;

			for (;;)
			{
				// These offsets stay inside the one-pixel padded view mask for all
				// points generated by GetUnitsViewTilePixels().
				auto [tile_id, ignored_h] = GetUnitsViewMask(x0, y0, ref_mxy);
				int pass = 0;
				for (int k = 0; k < ms_count; ++k)
				{
					auto [ms_tile_id, ms_hx] = GetUnitsViewMask(x0 + msx_ofs[k], y0 + msy_ofs[k], ref_mxy);
					(void)ms_tile_id;
					if (z0 >= ms_hx)
					{
						if (++pass >= ms_count_min)
							break;
					}
				}

				if (tile_id == next_mxy)
				{
					++rays_hit;
					break;
				}
				if (pass < ms_count_min)
					break;

				if (i-- == 0)
					break;
				x1 -= dx; if (x1 < 0) { x1 += dm; x0 += sx; }
				y1 -= dy; if (y1 < 0) { y1 += dm; y0 += sy; }
				z1 -= dz; if (z1 < 0) { z1 += dm; z0 += sz; }
			}

			// Worker() considers a target tile visible once two origin rays make
			// it through to any sampled target point.
			if (rays_hit >= 2)
				return(true);
		}
	}

	return(false);
}

// return new contact and optional unread events, does not wait to complete calcs (thread safe)
int SpellMap::ViewRange::GetResults(std::vector<SpellMapEventRec*>* events)
{
	// get events
	result_lock.lock();
	int new_contact = was_new_contact;
	was_new_contact = false;
	if (events)
	{
		*events = event_list;
		event_list.clear();
	}
	result_lock.unlock();

	return(new_contact);
}

// wait for pending tasks, return new contact and optional unread events (thread safe)
int SpellMap::ViewRange::WaitResults(std::vector<SpellMapEventRec*>* events)
{
	// wait to finish all tasks
	WaitIdle();
	// get'em		
	return(GetResults(events));
}

// add view range of all moved units of given type, clear moved flags (assynchronous), thread safe
int SpellMap::ViewRange::AddUnitsView(int unit_type, int clear, MapUnit* except_unit)
{
	for (auto& unit : map->units)
	{
		// filter unit types to view
		if (unit->is_enemy && !(unit_type & UNIT_TYPE_OS) || !unit->is_enemy && !(unit_type & UNIT_TYPE_ALIANCE))
			continue;
		if (except_unit == unit)
			continue;
		if (clear)
			unit->was_moved = false;

		// add view mask
		AddUnitView(unit, ClearMode::NONE);
	}

	return(0);
}

// initialize unit attack range (thread safe)
int SpellMap::ViewRange::AttackRangeInit()
{
	// clear current mask	
	if (attack_map.size() != map->x_size * map->y_size)
	{
		ResultLock(true);
		attack_map.assign(map->x_size * map->y_size, 0);
		ResultLock(false);
	}

	return(0);
}

// view/attack calculator worker thread
void SpellMap::ViewRange::Worker()
{
	while (true)
	{
		// task data
		MapUnit* target = NULL;
		ClearMode clear = ClearMode::NONE;
		Action action = Action::NONE;
		int detect_events = false;
		bool report_contact = false;

		// new task?
		ctrl_lock.lock();
		if (state == EXIT)
		{
			// terminate thread
			state = IDLE;
			ctrl_lock.unlock();
			return;
		}
		else if (is_halted)
		{
			// halted state
			state = HALTED;
		}
		else if (!pending.empty())
		{
			// new task
			state = BUSY;
			target = pending.front().unit;
			clear = pending.front().clear;
			action = pending.front().action;
			detect_events = pending.front().detect_events;
			report_contact = pending.front().report_contact;
			pending.pop_front();
		}
		else
		{
			// nothing to do...
			state = IDLE;
		}
		ctrl_lock.unlock();
		if (!target && action == Action::NONE)
		{
			std::this_thread::sleep_for(2ms);
			continue;
		}

		// fire range calculation mode?
		int is_fire = (action == Action::FIRE);
		if (is_fire)
		{
			// fire range mode
			AttackRangeInit();
			clear = ClearMode::NONE;
			detect_events = false;
		}

		if (action == Action::MASK)
		{
			// update view mask
			PrepareUnitsViewMaskCore();
			continue;
		}

		// get current view/attack map (all units combined view)
		std::vector<int> units_view;
		if (is_fire)
			units_view.assign(map->x_size * map->y_size, 0);
		else
			units_view = view;

		// this unit view/attack map
		vector<int> this_unit_view(map->x_size * map->y_size, 0);

		// clear view before new calculation?
		if (clear != ClearMode::NONE)
		{
			// ###todo: maybe exclusive lock to units before this?
			ClearUnitsViewCore(clear, &units_view);

			if (!target)
			{
				ResultLock(true);
				view = units_view;
				ResultLock(false);
			}
		}


		if (action == Action::STORE)
		{
			// store view mask?
			ResultLock(true);
			view_mem = view;
			ResultLock(false);
		}
		else if (action == Action::RESTORE)
		{
			// restore view mask?
			ResultLock(true);
			RestoreUnitsViewCore();
			ResultLock(false);
		}

		if (!target)
			continue;

		// The shared map belongs to Alliance only; AI uses independent LOS.
		if (!is_fire && map->isGameMode() &&
			(target->is_enemy || target->hide || target->isDead() || !target->isActive()))
			continue;
		if (!target->unit || !target->coor.IsSelected() ||
			target->coor.x < 0 || target->coor.y < 0 ||
			target->coor.x >= map->x_size || target->coor.y >= map->y_size)
			continue;

		// no new contact
		int new_contact = false;
		// no events detected
		std::vector<SpellMapEventRec*> events_list;

		// get unit view/attack range in tiles
		int is_radar = false;
		int ref_view;
		if (is_fire)
			ref_view = target->GetFireRange();
		else
			ref_view = target->unit->sdir;
		if (is_fire && ref_view < 1)
			ref_view = 1; // melee/adjacent attacks: minimum range 1 tile

		// reference position
		MapXY ref_pos = target->coor;
		int ref_mxy = map->ConvXY(ref_pos);
		int ref_alt = map->tiles[map->ConvXY(ref_pos)].elev;
		int ref_slope = map->tiles[ref_mxy].L1->GetSlope();

		if (target->radar_up && target->unit->isActionToggleRadar())
		{
			// radar mode
			ref_view = target->unit->action_params[2];
			is_radar = true;
		}

		if (is_fire && !map->CanUnitFireFromTerrain(target))
		{
			// cannot fire from slopes: finito
			ResultLock(true);
			attack_map = units_view;
			target->attack_map = units_view;
			ResultLock(false);
			continue;
		}

		if (is_fire && target->unit->isActionKamikaze())
		{
			// kamikaze can attack only to target directly below
			ResultLock(true);
			units_view[ref_mxy] = 2;
			attack_map = units_view;
			target->attack_map = units_view;
			ResultLock(false);
			continue;
		}

		// list of units in view range
		std::vector<int> seen_units;
		seen_units.reserve(100);

		// Radar, ray, building and stacked air/ground share the same contact bit.
		auto observe_tile = [&](int index)
		{
			if (is_fire || index < 0 || static_cast<size_t>(index) >= map->Lunit.size())
				return;
			for (MapUnit* observed = map->Lunit[index]; observed; observed = observed->next)
			{
				if (!observed->unit || (map->isGameMode() && (observed->hide || observed->isDead())))
					continue;
				if (observed->is_enemy != target->is_enemy)
				{
					seen_units.push_back(observed->id);
					const int previous_contact = observed->attack_contact_restore >= 0
						? observed->attack_contact_restore : observed->is_visible;
					if (detect_events && !target->is_enemy &&
						spellcross_tactical::IsNewEnemyContact(previous_contact))
						new_contact = true;
				}
				if (detect_events)
					for (auto& trig_event : observed->trig_events)
						if (trig_event->isSeeUnit() && !trig_event->is_done && !trig_event->hide)
						{
							trig_event->is_done = true;
							events_list.push_back(trig_event);
						}
				MarkObservedUnit(observed);
			}
		};

		// recursion buffer
		vector<int> dirz;
		vector<MapXY> posz;
		dirz.reserve(500);
		posz.reserve(500);

		// first tile
		if (!dirz.size())
		{
			dirz.push_back(0);
			posz.push_back(ref_pos);
		}



		// mark my position as visible
		units_view[map->ConvXY(ref_pos)] = 2;
		this_unit_view[map->ConvXY(ref_pos)] = 2;
		observe_tile(ref_mxy);
		if (!is_fire && detect_events && map->events->CheckEventMap(ref_mxy))
		{
			auto list = map->events->GetEvents(ref_mxy, true);
			events_list.insert(events_list.end(), list.begin(), list.end());
		}


		// proceed recoursively till max visibility
		int count = 0;
		while (true)
		{
			/*if(state == STOP)
				break;*/


				// go to next direction
			dirz.back()++;
			if (dirz.back() > 4)
			{
				// this recursion level is done: revert back
				dirz.erase(dirz.end() - 1);
				posz.erase(posz.end() - 1);
				if (!dirz.size())
					break; // all done
				continue;
			}
			MapXY this_pos = posz.back();

			// try look for next position
			MapXY next_pos = map->GetNeighborTile(this_pos, dirz.back() - 1);
			if (!next_pos.IsSelected())
				continue;
			int next_mxy = map->ConvXY(next_pos);

			// skip if already done
			if (units_view[next_mxy] > 2)
				continue;

			// next tile elevation
			int next_alt = map->tiles[next_mxy].elev;
			// Original manual: +1 tile of sight or firing distance for each
			// elevation level above the target, including deployed radar sight.
			// Radar still ignores intervening terrain rays (unlike normal sight).
			// Elevation extends projectile fire/sight, never physical melee.
			const int height_bonus = (is_fire && target->GetFireRange() <= 1)
				? 0 : (std::max)(ref_alt - next_alt, 0);
			const int view = ref_view + height_bonus;

			// visible?
			if ((next_pos.Distance(ref_pos) - 0.5) > view)
				continue; // nope: goto next tile
			// mark this tile as potentially visible (to stop recursion)
			units_view[next_mxy] += 3;
			this_unit_view[next_mxy] += 3;

			// -- send ray to target tile to find out if it is visible:				
			if (is_radar)
			{
				// in case of radar do not bother sending rays: all tiles in range visible
				units_view[next_mxy] = 5;
				this_unit_view[next_mxy] = 5;

				observe_tile(next_mxy);

				// events on tile
				if (!is_fire && detect_events && map->events->CheckEventMap(next_mxy))
				{
					auto list = map->events->GetEvents(next_mxy, true);
					events_list.insert(events_list.end(), list.begin(), list.end());
				}

			}
			else if (is_fire && target->unit->isIndirectFire())
			{
				// indirect fire: no need to check direct sight, only min distance
				if ((next_pos.Distance(ref_pos) - 0.5) > 2.0)
				{
					// min range ok
					units_view[next_mxy] += 3;
					this_unit_view[next_mxy] += 3;
				}
			}
			else if (!is_fire || !is_radar && units_view[next_mxy] < 5) // only if was not visible before
			{
				// multisampling mode (target)
				//const int msx_ofs[5] = {0,1,-1,0,0};
				//const int msy_ofs[5] = {0,0,0,1,-1};
				const int msx_ofs[5] = { 0,-1,-1, 0 };
				const int msy_ofs[5] = { 0, 0,-1,-1 };
				const int ms_count = 4;
				const int ms_count_min = 1;

				// multisampling mode (origin)
				const int msx_org_ofs[4] = { 0,-1,-1, 0 };
				const int msy_org_ofs[4] = { 0, 0,-1,-1 };
				const int ms_org_count = 4;

				// get list of all points belonging target tile (in view mask coordinate system)
				auto target_pix = GetUnitsViewTilePixels(next_pos, false);
				// for each target point: send ray and check if the tartget point is visible, if at least one ray is, mark tile as visible

				for (auto& target_pos : target_pix)
				{
					int rays_hit = 0;
					for (int org = 0; org < ms_org_count; org++)
					{
						// get view ray initial coordinates (unit)
						auto [x0b, y0b, z0b] = GetUnitsViewTileCenter(ref_pos);
						int x0 = x0b + msx_org_ofs[org];
						int y0 = y0b + msy_org_ofs[org];
						int z0 = (int)z0b;
						if (target->unit->isAir())
							z0 += 100; // air-unit height estimate
						else
							z0 += 15; // unit height estimate

						count++;

						// get target coordinates
						int x1 = target_pos.x;
						int y1 = target_pos.y;
						int z1 = target_pos.z;
						z1 += 8; // target height estimate

						// based on: http://members.chello.at/easyfilter/bresenham.html
						int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
						int dy = abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
						int dz = abs(z1 - z0), sz = z0 < z1 ? 1 : -1;
						int dm = (std::max)((std::max)(dx, dy), dz), i = dm; // maximum difference
						x1 = y1 = z1 = dm / 2; // error offset

						int last_tile_id = -1;
						for (;;) {  // loop

							// multisampling test (tries to send ray with +-1pixel offset)
							auto [tile_id, ms_hx] = GetUnitsViewMask(x0, y0, ref_mxy);
							int pass = 0;
							for (int k = 0; k < ms_count; k++)
							{
								auto [ms_tile_id, ms_hx] = GetUnitsViewMask(x0 + msx_ofs[k], y0 + msy_ofs[k], ref_mxy);
								if (z0 >= ms_hx/* && ms_tile_id == tile_id*/)
								{
									pass++;
									if (pass >= ms_count_min)
										break;
								}
							}
							if (pass < ms_count_min)
								pass = 0;

							if (tile_id == next_mxy)
							{
								// target reached: mark tile as visible and done
								//units_view[next_mxy] = 5;
								rays_hit++;
								break;
							}
							// at least one pixel of crossed tile must be visible
							if (!pass)
								break;

							last_tile_id = tile_id;

							if (i-- == 0) break;
							x1 -= dx; if (x1 < 0) { x1 += dm; x0 += sx; }
							y1 -= dy; if (y1 < 0) { y1 += dm; y0 += sy; }
							z1 -= dz; if (z1 < 0) { z1 += dm; z0 += sz; }
						}

						// done if ray passed to target
						/*if(units_view[next_mxy] == 5)
							break;*/
						if (rays_hit >= 2)
						{
							units_view[next_mxy] = 5;
							this_unit_view[next_mxy] = 5;

							observe_tile(next_mxy);
							if (!is_fire && detect_events && map->events->CheckEventMap(next_mxy))
							{
								// possibly some event here: get all undone events							
								auto list = map->events->GetEvents(next_mxy, true);
								events_list.insert(events_list.end(), list.begin(), list.end());
							}

							break;
						}
					}
					break;
				}
			}

			// -- expand view to entire objects (houses)
			if (!is_fire)
			{
				vector<int> hdir;
				vector<MapXY> hpos;
				hdir.push_back(0);
				hpos.push_back(next_pos);
				int mxy = map->ConvXY(next_pos);
				if (map->tiles[mxy].flags == 0x10 || map->tiles[mxy].flags == 0x20 || map->tiles[mxy].flags == 0x30)
				{
					while (1)
					{
						// go to next direction
						hdir.back()++;
						if (hdir.back() > 4)
						{
							// this recursion level is done: revert back
							hdir.erase(hdir.end() - 1);
							hpos.erase(hpos.end() - 1);
							if (!hdir.size())
								break; // all done
							continue;
						}
						MapXY hthis_pos = hpos.back();

						// try look for next position
						MapXY hnext_pos = map->GetNeighborTile(hthis_pos, hdir.back() - 1);
						if (!hnext_pos.IsSelected())
							continue;
						int hnext_mxy = map->ConvXY(hnext_pos);

						// skip if already done
						if (units_view[hnext_mxy] > 2)
							continue;

						// skip if not house
						if (map->tiles[hnext_mxy].flags != 0x10 && map->tiles[hnext_mxy].flags != 0x20 && map->tiles[hnext_mxy].flags != 0x30)
							continue;

						// mark as seen
							units_view[hnext_mxy] = 5;
							this_unit_view[hnext_mxy] = 5;

							observe_tile(hnext_mxy);
							if (detect_events && map->events->CheckEventMap(hnext_mxy))
							{
								// possibly some event here: get all undone events
								auto list = map->events->GetEvents(hnext_mxy, true);
								events_list.insert(events_list.end(), list.begin(), list.end());
							}

						// proceed to next position
						hdir.push_back(0);
						hpos.push_back(hnext_pos);
					}
				}
			}


			// proceed to next position allowed
			dirz.push_back(0);
			posz.push_back(next_pos);
		}


		// clear potentially visible tiles (temps)
		if (is_fire)
		{
			// fire range mode: keep only tiles with confirmed LOS (5) or indirect fire (6+)
			for (auto& tile : units_view)
				if (tile < 5)
					tile = 0;
			// no can fire to my own pos
			units_view[map->ConvXY(ref_pos)] = 0;


			// indirect fire: enforce minimum range (>= 3 hexes)
			if (target && target->unit && target->unit->isIndirectFire())
			{
				int x0 = ref_pos.x - 2; if (x0 < 0) x0 = 0;
				int x1 = ref_pos.x + 2; if (x1 > map->x_size - 1) x1 = map->x_size - 1;
				int y0 = ref_pos.y - 2; if (y0 < 0) y0 = 0;
				int y1 = ref_pos.y + 2; if (y1 > map->y_size - 1) y1 = map->y_size - 1;

				for (int y = y0; y <= y1; ++y)
				{
					for (int x = x0; x <= x1; ++x)
					{
						MapXY p(x, y);
						if (p.Distance(ref_pos) <= 2)
							units_view[map->ConvXY(p)] = 0;
					}
				}
			}

			// copy results
			result_lock.lock();
			attack_map = units_view;
			target->attack_map = units_view;
			result_lock.unlock();
		}
		else
		{
			// view range mode:
			for (auto& tile : units_view)
				if (tile > 2)
					tile -= 3;
			for (auto& tile : this_unit_view)
				if (tile > 2)
					tile -= 3;

			std::sort(seen_units.begin(), seen_units.end());
			seen_units.erase(std::unique(seen_units.begin(), seen_units.end()), seen_units.end());
			// detect newly seen oponents
			for (auto& id : seen_units)
				if (std::find(target->units_in_view.begin(), target->units_in_view.end(), id) == target->units_in_view.end())
				{
					// newly seen oponent: ###todo: implement oponent fire events?
				}
			target->units_in_view = seen_units;

			// copy results
			result_lock.lock();
			view = units_view;
			target->view_map = this_unit_view;
			was_new_contact |= report_contact && new_contact;
			event_list.insert(event_list.end(), events_list.begin(), events_list.end());
			result_lock.unlock();
		}
	}
}


// store/restore units view to mem (thread safe)
int SpellMap::ViewRange::StoreUnitsView(bool immediate)
{
	// optional wait to idle
	if (immediate)
	{
		// immediate mode
		WaitIdle();
		ctrl_lock.lock();
		result_lock.lock();
		view_mem = view;
		result_lock.unlock();
		ctrl_lock.unlock();
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::STORE, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}
	return(0);
}
// restore view from mem (thread safe)
int SpellMap::ViewRange::RestoreUnitsView(bool immediate)
{
	if (immediate)
	{
		// immediate mode
		Halt(true);
		result_lock.lock();
		RestoreUnitsViewCore();
		result_lock.unlock();
		Resume(false);
	}
	else
	{
		// task mode
		queue_lock.lock();
		ctrl_lock.lock();
		pending.emplace_back((MapUnit*)NULL, ClearMode::NONE, Action::RESTORE, false);
		ctrl_lock.unlock();
		queue_lock.unlock();
	}
	return(0);
}
// core function
int SpellMap::ViewRange::RestoreUnitsViewCore()
{
	if (view_mem.size() == view.size())
	{
		for (int tid = 0; tid < view_mem.size(); tid++)
		{
			if (view[tid] >= 1 && !view_mem[tid])
				view_mem[tid] = 1;
		}
		view = view_mem;
	}
	return(0);
}
