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
#include "../tactical_navigation_rules.h"
#include "../tactical_ai_group_rules.h"
#include "../tactical_ai_target_rules.h"
#include "../runtime_diagnostics.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <climits>

// ----------------------------------------------------------------------------
// Unit Move Range Stuff
// ----------------------------------------------------------------------------

// Pathfinding and movement preview must use the SAME playable boundary.
// Renderer and camera still display the full map (no invisible companies).
bool SpellMap::IsTacticalMovementTile(MapXY tile, bool enforce_combat_bounds) const
{
    if (tile.x < 0 || tile.y < 0 || tile.x >= x_size || tile.y >= y_size)
        return false;
    // Generated battles seed companies BEFORE SetGameMode(1). Callers can
    // enforce the same retail navigation envelope during initial placement.
    if ((!game_mode && !enforce_combat_bounds) ||
        spellcross_tactical::IsWithinRetailNavigationEnvelope(
            tile.x, tile.y, x_size, y_size, m_retail_nav_padding))
        return true;

    // Scenario-authored staging / extraction / destination squares take
    // precedence, including user-created maps with unusual placements.
    auto explicitSquare = [&](const std::vector<MapXY>& marks) {
        return std::any_of(marks.begin(), marks.end(),
            [&](const MapXY& p) {return p.x == tile.x && p.y == tile.y;});
    };
    return explicitSquare(start) || explicitSquare(escape) ||
           explicitSquare(target);
}

// init move range finder
SpellMap::MoveRange::MoveRange(SpellMap* map)
{
	this->map = map;

	// make default nodes
	AStarNode node_init;
	range_nodes_buffer.assign(map->x_size * map->y_size, node_init);
	// fill with tile addresses
	auto* p_node = &range_nodes_buffer.at(0);
	for (int y = 0; y < map->y_size; y++)
		for (int x = 0; x < map->x_size; x++)
		{
			p_node->pos = MapXY(x, y);
			p_node++;
		}

	// init unit range map
	ap_left.assign(map->x_size * map->y_size, -1);
	fire_left.assign(map->x_size * map->y_size, -1);

	// All control fields must be initialized BEFORE a worker can observe them.
	// The former order started the thread while is_halted/was_halted were uninitialized.
	state = IDLE;
	is_halted = true;
	was_halted = 1;
	thread = new std::thread(&SpellMap::MoveRange::Worker, this);
}

// cleanup move range finder
SpellMap::MoveRange::~MoveRange()
{
	ctrl_lock.lock();
	is_halted = false;
	state = ThreadCtrl::EXIT;
	ctrl_lock.unlock();
	thread->join();
	delete thread;

	/*for(auto & task : pending)
	{
		if(task.unit)
			delete task.unit;
	}*/
}


// halt taks processing (curent task is finished, all others stays halted)
void SpellMap::MoveRange::Halt(bool clear_tasks)
{
	ctrl_lock.lock();
	was_halted++;
	is_halted = true;
	ctrl_lock.unlock();

	// A slow or stuck worker is recorded before the UI keeps waiting for safety.
	const auto start = std::chrono::steady_clock::now();
	bool warned = false;
	while (state == ThreadCtrl::BUSY)
	{
		if (!warned && std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
		{
			spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
				"MoveRange::Halt waiting over 5s for busy worker");
			warned = true;
		}
		std::this_thread::sleep_for(1ms);
	}

	if (clear_tasks)
	{
		//queue_lock.lock();
		ctrl_lock.lock();
		pending.clear();
		ctrl_lock.unlock();
		//queue_lock.unlock();
	}
}

// resume processing after Halt(), optional resume=false will restore previous state before Halt()
void SpellMap::MoveRange::Resume(bool resume)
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

// init range calculation
void SpellMap::MoveRange::FindRange(MapUnit* unit)
{
	// terminate current operation
	Halt(true);

    // Do not expose the previous company's movement overlay as if it were
    // computed for the new selection while this task is still pending.
    ResultLock(true);
    completed_range_unit = nullptr;
    ResultLock(false);

	// make new job
	//queue_lock.lock();
	ctrl_lock.lock();
	requested_range_unit = unit;
	pending.emplace_back(unit);
	ctrl_lock.unlock();
	//queue_lock.unlock();

	Resume(false);
}

// wait until worker finishes all pending tasks
void SpellMap::MoveRange::WaitIdle()
{
	int timeout = 5000; // preserve the original bounded caller wait
	while (timeout > 0)
	{
		bool pending_work = false;
		{
			std::lock_guard<std::mutex> guard(ctrl_lock);
			pending_work = state == ThreadCtrl::BUSY || (!is_halted && !pending.empty());
		}
		if (!pending_work)
			break;
		std::this_thread::sleep_for(1ms);
		timeout--;
	}
	if (timeout == 0)
		spellcross_diag::Log(spellcross_diag::Level::Warning, "WORKER",
			"MoveRange::WaitIdle timed out after 5s; movement preview may be stale");
}

// locks/unlocks data related to unit range
void SpellMap::MoveRange::ResultLock(bool state)
{
	if (state)
		result_lock.lock();
	else
		result_lock.unlock();
}

int SpellMap::MoveRange::GetCachedMoveAP(const MapUnit* unit, int mapIndex)
{
    std::lock_guard<std::mutex> guard(result_lock);
    if (completed_range_unit != unit || !HasCachedMoveRangeLocked(unit) ||
        mapIndex < 0 || static_cast<size_t>(mapIndex) >= ap_left.size())
        return -1;
    return ap_left[mapIndex];
}

bool SpellMap::MoveRange::HasCachedMoveRangeLocked(const MapUnit* unit) const
{
    // Never inspect a cache belonging to another unit or computed with its
    // previous action points/position. Render already owns result_lock.
    return unit && completed_range_unit == unit &&
        completed_range_ap == unit->action_points &&
        completed_range_pos.x == unit->coor.x &&
        completed_range_pos.y == unit->coor.y;
}

bool SpellMap::MoveRange::HasCachedMoveRange(const MapUnit* unit)
{
    std::lock_guard<std::mutex> guard(result_lock);
    return HasCachedMoveRangeLocked(unit);
}

bool SpellMap::MoveRange::IsRangePending(const MapUnit* unit)
{
    std::lock_guard<std::mutex> guard(ctrl_lock);
    return unit && !is_halted && requested_range_unit == unit &&
        (state == ThreadCtrl::BUSY || !pending.empty());
}

bool SpellMap::MoveRange::IsPaused() const
{
    return is_halted.load(std::memory_order_acquire);
}


AStarNode::AStarNode()
{
	g_cost = INIT_COST;
	h_cost = INIT_COST;
	f_cost = INIT_COST;
	closed = false;
	pos = { 0,0 };
	parent_pos = { -1,-1 };
}

// find walkable range of unit thread
void SpellMap::MoveRange::Worker()
{
	// clear range filters
	vector<int> unit_ap_left;
	vector<int> unit_fire_left;

	while (true)
	{
		MapUnit* unit = NULL;

		ctrl_lock.lock();
		if (state == ThreadCtrl::EXIT)
		{
			// terminate
			state = IDLE;
			ctrl_lock.unlock();
			break;
		}
		else if (is_halted)
		{
			// go to halt state
			if (pending.empty())
			{
				// go to IDLE if nothing to do
				state = ThreadCtrl::IDLE;
			}
			else
				state = ThreadCtrl::HALTED;
		}
		else if (!pending.empty())
		{
			// take some task
			auto task = pending.front();
			pending.pop_front();
			unit = task.unit;
			state = ThreadCtrl::BUSY;
		}
		else
		{
			// nothing to do: idle
			state = ThreadCtrl::IDLE;
		}
		ctrl_lock.unlock();
		if (!unit)
		{
			// chill out till caller wants to do stuff..
			this_thread::sleep_for(1ms);
			continue;
		}

		// Snapshot the exact movement state used to compute this range. Firing,
		// moving and turn changes can alter AP without switching selected unit.
		const MapXY range_pos = unit->coor;
		const int range_ap = unit->action_points;

		// processed tiles flags
		vector<int> done(map->x_size * map->y_size, false);

		// clear local range filters
		unit_ap_left.assign(map->x_size * map->y_size, -1);
		unit_fire_left.assign(map->x_size * map->y_size, -1);

		// JEDNOTKY.DEF movement cost 0 marks a stationary unit. Never
		// let a zero-cost unit flood-fill the entire board for free.
		if (!unit || !unit->unit || unit->GetWalkAP() <= 0 ||
			!unit->coor.IsSelected() || unit->radar_up || !unit->isActive())
		{
			ResultLock(true);
			ap_left = unit_ap_left;
			fire_left = unit_fire_left;
            completed_range_unit = unit;
			completed_range_pos = range_pos;
			completed_range_ap = range_ap;
			ResultLock(false);
			continue;
		}

		// recoursive tiles search buffer
		vector<int> dirz;
		vector<MapXY> posz;
		dirz.reserve(500);
		posz.reserve(500);

		// initial tile
		dirz.push_back(-1);
		posz.push_back(unit->coor);
		done[map->ConvXY(unit->coor)] = true;

		// recoursively expand move range untill no path is found
		while (true)
		{
			// leave if run no longer needed
			if (state != BUSY)
				break;

			dirz.back()++;
			if (dirz.back() >= 8)
			{
				// this tile is done
				dirz.pop_back();
				posz.pop_back();
				if (dirz.empty())
				{
					// all done: store range data atomically					
					ResultLock(true);
					ap_left = unit_ap_left;
					fire_left = unit_fire_left;
                    completed_range_unit = unit;
			completed_range_pos = range_pos;
			completed_range_ap = range_ap;
					ResultLock(false);
					break;
				}
			}

			// look for next neighbor
			MapXY neig_pos = map->GetNeighborTile8D(posz.back(), dirz.back());
            if (!map->IsTacticalMovementTile(neig_pos))
                continue;

			// skip done tiles
			if (done[map->ConvXY(neig_pos)])
				continue;
			done[map->ConvXY(neig_pos)] = true;

			// skip if unit in path
			auto tile_unit = map->Lunit[map->ConvXY(neig_pos)];
			int no_pasaran = false;
			while (tile_unit)
			{
				if (unit->unit->isAir() && tile_unit->unit->isAir() || !unit->unit->isAir() && !tile_unit->unit->isAir())
				{
					no_pasaran = true;
					break;
				}
				tile_unit = tile_unit->next;
			}
			if (no_pasaran)
				continue;


			// get tile infoz
			Sprite* spr = map->tiles[map->ConvXY(neig_pos)].L1;
			int flag = map->tiles[map->ConvXY(neig_pos)].flags;
			//int class_flags = spr->GetFlags();
			//int slope = spr->GetSlope();

			int is_bridge = (flag == 0x70);
			int is_forest = (flag == 0x90);
			int is_object = flag && !is_bridge && !is_forest; // any obstacle but trees
			int is_obstacle = flag && !is_bridge; // any obstacle
			int is_hoverable = !is_obstacle || (flag == 0x60); // can hover over

			// skip invalid targets to save time
			if (unit->unit->isHover())
			{
				if (!is_hoverable)
					continue;
			}
			else if (!unit->unit->isAir() && !unit->unit->usingTeleportMove())
			{
				if (is_object)
					continue;
				if (is_forest && !unit->unit->isWalk())
					continue;
			}

			// try to get path to target tile
			auto path = FindPath(unit, neig_pos);

			if (path.empty())
				continue;

			// mark tiles accessible			
			if (!unit->unit->usingTeleportMove() || !is_obstacle)
			{
				int ap_left = unit->action_points - path.back().g_cost;
				int fire_count = unit->GetFireCount(ap_left);
				unit_ap_left[map->ConvXY(neig_pos)] = ap_left;
				unit_fire_left[map->ConvXY(neig_pos)] = fire_count;
			}

			// path found and all tests ok: step forward in recursion
			dirz.push_back(-1);
			posz.push_back(neig_pos);
		}
	}
}

// Keep heap priorities immutable. A* may improve a tile's score after it
// has already been inserted, so ordering pointers to mutable nodes violates
// std::push_heap's strict weak ordering requirement in Debug builds.
struct FindUnitPathHeapEntry
{
	AStarNode* node;
	int f_cost;
	int h_cost;
	int g_cost;
};

struct FindUnitPathCompareHeap
{
	bool operator()(const FindUnitPathHeapEntry& a, const FindUnitPathHeapEntry& b) const
	{
		// Min-heap by total estimated cost, with deterministic tie breaks.
		if (a.f_cost != b.f_cost) return a.f_cost > b.f_cost;
		if (a.h_cost != b.h_cost) return a.h_cost > b.h_cost;
		if (a.g_cost != b.g_cost) return a.g_cost > b.g_cost;
		if (a.node->pos.y != b.node->pos.y) return a.node->pos.y > b.node->pos.y;
		return a.node->pos.x > b.node->pos.x;
	}
};

// try to find path for unit to target position
vector<AStarNode> SpellMap::MoveRange::FindPath(MapUnit* unit, MapXY target)
{
	return FindPathInternal(unit, target, unit ? unit->action_points : 0, false);
}

vector<AStarNode> SpellMap::MoveRange::FindPath(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, false);
}

// EN group movement uses the same terrain cost and collision rules as normal
// movement, but the command point may be farther away than this round's AP.
// Find the full route (or the reachable tile closest to the command point) and
// let the group driver stop at the last node affordable this round.
vector<AStarNode> SpellMap::MoveRange::FindPathToward(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, true);
}

vector<AStarNode> SpellMap::MoveRange::FindPathToNeighbor(MapUnit* unit, MapXY target, int max_ap)
{
	return FindPathInternal(unit, target, max_ap, false, spellcross_tactical::kAIGroupApproachRadius);
}

vector<AStarNode> SpellMap::MoveRange::FindSafePathToNeighbor(MapUnit* unit, MapXY target,
    int max_ap, const std::vector<int>& threat)
{
    return FindPathInternal(unit, target, max_ap, false,
        spellcross_tactical::kAIGroupApproachRadius, &threat);
}

// Synchronous, AP-bounded Dijkstra over the same movement graph as A*.
 // Do not touch the asynchronous HUD result or temporarily grant AP.
std::vector<MapXY> SpellMap::MoveRange::FindScoutRange(MapUnit* unit)
{
    std::vector<MapXY> reachable;
    if (unit && unit->action_points > 0)
        FindPathInternal(unit, unit->coor, unit->action_points, false, 0.0, nullptr, &reachable);
    return reachable;
}

vector<AStarNode> SpellMap::MoveRange::FindPathInternal(MapUnit* unit, MapXY target,
	int max_ap, bool return_best, double goal_radius, const std::vector<int>* threat,
    std::vector<MapXY>* reachable)
{
	vector<AStarNode> path;
	if (!unit || !unit->unit || unit->GetWalkAP() <= 0 ||
        !unit->coor.IsSelected() || unit->coor.x >= map->x_size || unit->coor.y >= map->y_size ||
        !map->IsTacticalMovementTile(target))
		return path;

    // Filter the actual search, not just its cheapest result. A longer,
    // unexposed route can exist even if the ordinary route crosses fire.
    // Preserve the recovered zero-exposure rule, including the source.
    if (threat && (threat->size() != map->tiles.size() ||
        !spellcross_tactical::AIThreatTileClear(*threat, map->ConvXY(unit->coor))))
        return path;

	// The HUD movement-range worker and AI may both call FindPath(). Never
	// reuse or mutate the shared node array simultaneously on two threads.
	std::lock_guard<std::mutex> path_guard(path_mutex);

	// local nodes map
	vector<AStarNode>* nodes = &range_nodes;
	nodes->resize(map->x_size * map->y_size);
	memcpy(&nodes->at(0), &range_nodes_buffer[0], map->x_size * map->y_size * sizeof(AStarNode));

	MapXY start_pos = unit->coor;

	vector<FindUnitPathHeapEntry> open_set;
	open_set.reserve(500);

	AStarNode* start_node = &nodes->at(map->ConvXY(start_pos));
	start_node->f_cost = 0;
	start_node->h_cost = 0;
	start_node->g_cost = 0;
	open_set.push_back({ start_node, start_node->f_cost, start_node->h_cost, start_node->g_cost });
	push_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());

	AStarNode* best_node = start_node;
	double best_distance = start_pos.Distance(target);
	int best_cost = 0;

	auto retrace = [&](AStarNode* node) -> vector<AStarNode>
	{
		vector<AStarNode> result;
		if (!node)
			return result;
		result.reserve(30);
		while (true)
		{
			result.push_back(*node);
			if (!node->parent_pos.IsSelected())
				break;
			node = &nodes->at(map->ConvXY(node->parent_pos));
		}
		reverse(result.begin(), result.end());
		return result;
	};

	while (!open_set.empty())
	{
		pop_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());
		const FindUnitPathHeapEntry entry = open_set.back();
		open_set.pop_back();
		AStarNode* current_node = entry.node;

		// An improved route makes older queued copies obsolete. Do not
		// process stale entries or depend on changing a queued priority.
		if (current_node->closed ||
			current_node->f_cost != entry.f_cost ||
			current_node->g_cost != entry.g_cost)
			continue;
		current_node->closed = true;

		if (return_best)
		{
			double distance = current_node->pos.Distance(target);
			if (distance < best_distance || (distance == best_distance && current_node->g_cost < best_cost))
			{
				best_node = current_node;
				best_distance = distance;
				best_cost = current_node->g_cost;
			}
		}

        if (reachable)
        {
            if (current_node != start_node)
                reachable->push_back(current_node->pos);
        }
		else if (current_node->pos == target ||
			(goal_radius > 0.0 && current_node->pos.Distance(target) <= goal_radius))
			return retrace(current_node);

		Sprite* current_spr = map->tiles[map->ConvXY(current_node->pos)].L1;
		int current_slope = current_spr->GetSlope();

		for (int nid = 0; nid < 8; nid++)
		{
			MapXY n_pos = map->GetNeighborTile8D(current_node->pos, nid);
            if (!map->IsTacticalMovementTile(n_pos))
                continue;
			int n_idx = map->ConvXY(n_pos);
            if (threat && !spellcross_tactical::AIThreatTileClear(*threat, n_idx))
                continue;
			AStarNode* neighbor_node = &nodes->at(n_idx);

			if (neighbor_node->closed)
				continue;

			// Original EN group movement still treats other units as ordinary
			// obstacles. Members are moved nearest-to-target first specifically so
			// the front of the group clears space before followers are replanned.
			auto tile_unit = map->Lunit[n_idx];
			bool no_pasaran = false;
			while (tile_unit)
			{
				if (tile_unit != unit &&
					(unit->unit->isAir() == tile_unit->unit->isAir()))
				{
					no_pasaran = true;
					break;
				}
				tile_unit = tile_unit->next;
			}
			if (no_pasaran)
				continue;

			double ap_step_w = (double)unit->GetWalkAP();
			double ap_step = ap_step_w;

			const int flag = map->tiles[n_idx].flags;
			const bool hover = unit->unit->isHover();
			const bool ignores_ground = unit->unit->isAir() || unit->unit->usingTeleportMove();
			if (!spellcross_tactical::IsMovementTerrainPassable(flag, hover, ignores_ground,
				unit->unit->isWalk()))
				continue;

			Sprite* spr = map->tiles[n_idx].L1;
			int class_flags = spr->GetFlags();
			int slope = spr->GetSlope();

			if (hover)
			{
				if (slope != 'A' && current_slope != 'A')
					ap_step = (ap_step_w * 11.0 / 9.0);
			}
			else if (!ignores_ground)
			{
				if (flag == 0x90)
					ap_step = (ap_step_w * 10.0 / 9.0);
				else if (slope != 'A' && current_slope != 'A')
					ap_step = (ap_step_w * 11.0 / 9.0);

				double cost = 1.0;
				if (class_flags & Sprite::IS_DIRT_ROAD)
					cost = 0.9;
				else if (class_flags & Sprite::IS_ROAD)
					cost = 0.75;
				ap_step *= cost;
			}

			int next_g = current_node->g_cost + (int)round(ap_step * current_node->pos.Distance(n_pos));
			// An approach search ranks retreats by AP cost. Its lower bound
			// allows for the fastest road discount and per-step rounding.
			const double heuristic_step = goal_radius > 0.0
				? (std::max)(0.0, ap_step_w * 0.75 - 1.0) : ap_step_w;
			int next_h = reachable ? 0 :
                (int)(heuristic_step * (std::max)(0.0, neighbor_node->pos.Distance(target) - goal_radius));
			int next_f = next_g + next_h;

			if (max_ap >= 0 && next_g > max_ap)
				continue;

			if (neighbor_node->f_cost == AStarNode::INIT_COST || neighbor_node->f_cost > next_f)
			{
				neighbor_node->g_cost = next_g;
				neighbor_node->h_cost = next_h;
				neighbor_node->f_cost = next_f;
				neighbor_node->parent_pos = current_node->pos;
				open_set.push_back({ neighbor_node, next_f, next_h, next_g });
				push_heap(open_set.begin(), open_set.end(), FindUnitPathCompareHeap());
			}
		}
	}

	if (return_best && best_node != start_node)
		return retrace(best_node);
	return path;
}
