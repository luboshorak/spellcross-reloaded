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
#include "../runtime_diagnostics.h"
#include "../tactical_navigation_rules.h"
#include "../tactical_ai_group_rules.h"
#include "../tactical_ai_target_rules.h"
#include "../other.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

static MapUnitType _normalize_enemy_behavior(const MapUnit* unit)
{
    if (!unit)
        return MapUnitType::NormalUnit;
    if (unit->behave == MapUnitType::PatrolUnit ||
        unit->behave == MapUnitType::WaitForContact ||
        unit->behave == MapUnitType::ToughDefence ||
        unit->behave == MapUnitType::NormalUnit)
        return unit->behave;
    return MapUnitType::NormalUnit;
}

void SpellMap::SetGroupOrder(AITacticalGroup& group, AIGroupOrder order, int target_unit_id, int target_group_id, int target_point_index)
{
    // This is an explicit new order/assignment. A representative-only
    // change uses SetAllianceRepresentative, which keeps the cohort.
    group.alliance_target_members.clear();
    group.order = order;
    group.target_unit_id = target_unit_id;
    group.target_group_id = target_group_id;
    group.target_point_index = target_point_index;
    group.target_pos.Clear();
    group.phase_scout_checked = false;
    group.phase_waypoints_prepared = false;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    group.phase_waypoint_objective.Clear();
    if (spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(order)) &&
        target_unit_id >= 0)
        ReconcileAllianceTarget(group, BuildAllianceClusters());
}

SpellMap::AITacticalGroup* SpellMap::FindEnemyAIGroupForUnit(const MapUnit* unit)
{
    if (!unit)
        return nullptr;
    for (auto& group : enemy_ai_groups)
        if (std::find(group.unit_ids.begin(), group.unit_ids.end(), unit->id) != group.unit_ids.end())
            return &group;
    return nullptr;
}

SpellMap::AITacticalGroup* SpellMap::FindEnemyAIGroupById(int id)
{
    for (auto& group : enemy_ai_groups)
        if (group.id == id)
            return &group;
    return nullptr;
}

MapXY SpellMap::GetAIGroupCenter(const AITacticalGroup& group) const
{
    long sx = 0, sy = 0, n = 0;
    for (int uid : group.unit_ids)
    {
        for (auto* u : units)
        {
            if (!u || u->id != uid || u->isDead())
                continue;
            sx += u->coor.x;
            sy += u->coor.y;
            ++n;
            break;
        }
    }
    if (!n)
        return MapXY();
    return MapXY((int)(sx / n), (int)(sy / n));
}

MapXY SpellMap::GetAIGroupLeaderPosition(const AITacticalGroup& group)
{
    MapUnit* leader = GetUnit(group.leader_unit_id);
    return leader && leader->unit && leader->is_enemy && !leader->isDead()
        ? leader->coor : MapXY();
}

MapXY SpellMap::GetAllianceClusterCenter(const std::vector<MapUnit*>& cluster) const
{
    if (cluster.empty())
        return MapXY();
    long sx = 0, sy = 0, n = 0;
    for (auto* u : cluster)
    {
        if (!u || u->is_enemy || u->isDead())
            continue;
        sx += u->coor.x;
        sy += u->coor.y;
        ++n;
    }
    return n ? MapXY((int)(sx / n), (int)(sy / n)) : MapXY();
}

std::vector<std::vector<MapUnit*>> SpellMap::BuildAllianceClusters() const
{
    std::vector<MapUnit*> alive;
    for (auto* u : units)
        if (u && !u->is_enemy && !u->isDead() && u->unit && IsTacticalMovementTile(u->coor))
            alive.push_back(u);

    std::vector<std::vector<MapUnit*>> clusters;
    std::vector<uint8_t> used(alive.size(), 0);
    for (size_t seed = 0; seed < alive.size(); ++seed)
    {
        if (used[seed])
            continue;
        used[seed] = 1;
        std::vector<size_t> queue{ seed };
        std::vector<MapUnit*> cluster;
        for (size_t qi = 0; qi < queue.size(); ++qi)
        {
            size_t i = queue[qi];
            cluster.push_back(alive[i]);
            for (size_t j = 0; j < alive.size(); ++j)
            {
                if (used[j])
                    continue;
                if (alive[i]->coor.Distance(alive[j]->coor) < 6.0)
                {
                    used[j] = 1;
                    queue.push_back(j);
                }
            }
        }
        clusters.push_back(std::move(cluster));
    }
    return clusters;
}

// A replacement representative is not a new order.
void SpellMap::SetAllianceRepresentative(AITacticalGroup& group, int target_id)
{
    if (group.target_unit_id == target_id)
        return;
    group.target_unit_id = target_id;
    group.phase_waypoints_prepared = false;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    group.phase_waypoint_objective.Clear();
}

bool SpellMap::ReconcileAllianceTarget(AITacticalGroup& group,
    const std::vector<std::vector<MapUnit*>>& clusters)
{
    if (!spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group.order)))
        return false;
    std::vector<std::vector<int>> ids;
    ids.reserve(clusters.size());
    for (const auto& cluster : clusters)
    {
        ids.emplace_back();
        for (auto* u : cluster)
            ids.back().push_back(u->id);
    }
    const int matched = spellcross_tactical::AISelectAllianceTargetCluster(
        group.alliance_target_members, group.target_unit_id, ids);
    if (matched < 0)
        return false;
    const auto index = static_cast<std::size_t>(matched);
    group.alliance_target_members = std::move(ids[index]);
    if (spellcross_tactical::AIContainsAllianceMember(group.alliance_target_members, group.target_unit_id))
        return true;
    MapUnit* representative = nullptr;
    int strongest = INT_MIN;
    for (auto* u : clusters[index])
    {
        const int power = spellcross_tactical::AICompanyPower(
            u->GetAttack(MapUnit::TARGET_TYPE::LIGHT), u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
            u->GetAttack(MapUnit::TARGET_TYPE::AIR));
        if (!representative || power > strongest || (power == strongest && u->id < representative->id))
        {
            representative = u;
            strongest = power;
        }
    }
    if (!representative)
        return false;
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Group %d retains Alliance cohort (%llu companies), representative %d -> %d",
        group.id, static_cast<unsigned long long>(group.alliance_target_members.size()),
        group.target_unit_id, representative->id);
    SetAllianceRepresentative(group, representative->id);
    return true;
}

MapUnit* SpellMap::SelectAllianceMovementTarget(MapUnit* enemy, const AITacticalGroup& group)
{
    auto eligible = [&](MapUnit* target) {
        return enemy && enemy->unit && target && !target->is_enemy && !target->isDead() &&
            target->unit && IsTacticalMovementTile(target->coor) && enemy->unit->canAttack(target->unit);
    };
    auto* preferred = GetUnit(group.target_unit_id);
    if (eligible(preferred))
        return preferred;
    MapUnit* best = nullptr;
    double best_distance = 1e30;
    for (int id : group.alliance_target_members)
    {
        auto* candidate = GetUnit(id);
        if (!eligible(candidate))
            continue;
        const double distance = enemy->coor.Distance(AIAlliancePlanningPosition(candidate));
        if (!best || distance < best_distance || (distance == best_distance && id < best->id))
        {
            best = candidate;
            best_distance = distance;
        }
    }
    return best;
}

bool SpellMap::CanFormInitialEnemyAIGroup(MapUnit* a, MapUnit* b, MapUnitType behavior)
{
    if (a->coor.Distance(b->coor) >= spellcross_tactical::kAIInitialGroupDistanceLimit)
        return false;

    // Only change fresh normal mobile ground groups. Fixed DEF behavior,
    // immobile companies, and air/teleport group policies stay as before.
    auto mobile_ground = [](MapUnit* u) {
        return u->unit && !u->unit->isAir() && !u->unit->isFly() &&
            !u->unit->usingTeleportMove() && u->GetWalkAP() > 0;
    };
    if (behavior != MapUnitType::NormalUnit || !mobile_ground(a) || !mobile_ground(b))
        return true;
    if (!IsTacticalMovementTile(a->coor) || !IsTacticalMovementTile(b->coor))
        return false;

    // DOS checks a route under six steps (EN file 0xc67e7..0xc6904).
    // Reloaded approximation: require terrain both companies can cross,
    // ignoring transient unit occupancy so a column in a gap can form up.
    const bool a_hover = a->unit->isHover(), a_walk = a->unit->isWalk();
    const bool b_hover = b->unit->isHover(), b_walk = b->unit->isWalk();
    return spellcross_tactical::HasShortAIGroupRoute(a->coor, b->coor,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            if (!IsTacticalMovementTile(pos))
                return false;
            const int flag = tiles[ConvXY(pos)].flags;
            return spellcross_tactical::IsMovementTerrainPassable(flag, a_hover, false, a_walk) &&
                spellcross_tactical::IsMovementTerrainPassable(flag, b_hover, false, b_walk);
        });
}

void SpellMap::BuildEnemyAIGroups()
{
    enemy_ai_groups.clear();
    next_enemy_ai_group_id = 1;

    std::vector<MapUnit*> alive;
    for (auto* u : units)
        if (u && u->is_enemy && !u->isDead())
            alive.push_back(u);

    std::vector<uint8_t> used(alive.size(), 0);
    for (size_t seed = 0; seed < alive.size(); ++seed)
    {
        if (used[seed])
            continue;

        const MapUnitType behavior = _normalize_enemy_behavior(alive[seed]);
        AITacticalGroup group;
        group.id = next_enemy_ai_group_id++;
        group.behavior = behavior;

        // Original startup mapping recovered from SPELCROS.EXE.
        if (behavior == MapUnitType::WaitForContact)
            group.order = AIGroupOrder::WAIT_CONTACT;
        else if (behavior == MapUnitType::ToughDefence)
            group.order = AIGroupOrder::SUICIDE_DEFENCE;
        else if (behavior == MapUnitType::PatrolUnit)
            group.order = AIGroupOrder::SCOUT;
        else
            group.order = AIGroupOrder::NONE;

        used[seed] = 1;
        std::vector<size_t> queue{ seed };
        for (size_t qi = 0; qi < queue.size(); ++qi)
        {
            size_t i = queue[qi];
            group.unit_ids.push_back(alive[i]->id);
            for (size_t j = 0; j < alive.size(); ++j)
            {
                if (used[j] || _normalize_enemy_behavior(alive[j]) != behavior)
                    continue;
                if (CanFormInitialEnemyAIGroup(alive[i], alive[j], behavior))
                {
                    used[j] = 1;
                    queue.push_back(j);
                }
            }
        }
        enemy_ai_groups.push_back(std::move(group));
    }

    enemy_ai_groups_initialized = true;
    RefreshEnemyAIGroupStats();
}

void SpellMap::PruneEnemyAIGroups()
{
    std::vector<int> alive_ids;
    alive_ids.reserve(units.size());
    for (auto* u : units)
        if (u && u->is_enemy && !u->isDead())
            alive_ids.push_back(u->id);

    for (auto& group : enemy_ai_groups)
    {
        group.unit_ids.erase(std::remove_if(group.unit_ids.begin(), group.unit_ids.end(), [&](int uid)
        {
            return std::find(alive_ids.begin(), alive_ids.end(), uid) == alive_ids.end();
        }), group.unit_ids.end());
    }
    enemy_ai_groups.erase(std::remove_if(enemy_ai_groups.begin(), enemy_ai_groups.end(), [](const AITacticalGroup& g)
    {
        return g.unit_ids.empty();
    }), enemy_ai_groups.end());
}

void SpellMap::AttachUnassignedEnemyUnits()
{
    for (auto* unit : units)
    {
        if (!unit || !unit->is_enemy || unit->isDead() || FindEnemyAIGroupForUnit(unit))
            continue;

        MapUnitType behavior = _normalize_enemy_behavior(unit);
        AITacticalGroup* best = nullptr;
        double best_dist = 6.0;
        for (auto& group : enemy_ai_groups)
        {
            if (group.behavior != behavior)
                continue;
            for (int uid : group.unit_ids)
            {
                MapUnit* mate = GetUnit(uid);
                if (!mate || mate->isDead())
                    continue;
                double d = unit->coor.Distance(mate->coor);
                // Reuse startup connectivity for newly spawned companies:
                // a Reloaded consistency fix, not proven DOS attachment parity.
                if (d < best_dist && CanFormInitialEnemyAIGroup(unit, mate, behavior))
                {
                    best_dist = d;
                    best = &group;
                }
            }
        }

        if (best)
        {
            best->unit_ids.push_back(unit->id);
            continue;
        }

        AITacticalGroup group;
        group.id = next_enemy_ai_group_id++;
        group.behavior = behavior;
        group.unit_ids.push_back(unit->id);
        if (behavior == MapUnitType::WaitForContact) group.order = AIGroupOrder::WAIT_CONTACT;
        else if (behavior == MapUnitType::ToughDefence) group.order = AIGroupOrder::SUICIDE_DEFENCE;
        else if (behavior == MapUnitType::PatrolUnit) group.order = AIGroupOrder::SCOUT;
        enemy_ai_groups.push_back(std::move(group));
    }
}

void SpellMap::EnsureEnemyAIGroups()
{
    if (!enemy_ai_groups_initialized)
        BuildEnemyAIGroups();
    else
    {
        PruneEnemyAIGroups();
        AttachUnassignedEnemyUnits();
        RefreshEnemyAIGroupStats();
    }
}

void SpellMap::RefreshEnemyAIGroupStats()
{
    for (auto& group : enemy_ai_groups)
        RefreshEnemyAIGroupStats(group);
}

void SpellMap::RefreshEnemyAIGroupStats(AITacticalGroup& group)
{
    const int previous_leader = group.leader_unit_id;
    const int previous_speed = group.speed;
    int strongest_score = INT_MIN;
    int leader_score = INT_MAX;
    group.strongest_unit_id = -1;
    group.leader_unit_id = -1;
    group.strength = 0;
    group.speed = INT_MAX;

    for (int uid : group.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        if (!u || !u->is_enemy || u->isDead() || !u->unit)
            continue;

        // DOS 0xc73a5..0xc73ce and 0xc74ee: the separate group
        // power statistic sums light + 2*armour + 2*air attack.
        const int score = spellcross_tactical::AICompanyPower(
            u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
            u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
            u->GetAttack(MapUnit::TARGET_TYPE::AIR));
        group.strength += score;
        group.speed = (std::min)(group.speed,
            spellcross_tactical::AIBaseTilesPerTurn(u->GetMaxAP(), u->GetWalkAP()));
        if (score > strongest_score)
        {
            strongest_score = score;
            group.strongest_unit_id = u->id;
        }
        const int lscore = spellcross_tactical::AIGroupLeaderPriority(u->unit->utype);
        if (lscore < leader_score)
        {
            leader_score = lscore;
            group.leader_unit_id = u->id;
        }
    }
    if (group.speed == INT_MAX)
        group.speed = 0;
    // Casualties may remove the route owner or the slowest company.
    // Keep the persistent order/target; only invalidate derived references.
    if (previous_leader != group.leader_unit_id || previous_speed != group.speed)
    {
        group.phase_scout_checked = false;
        group.phase_waypoints_prepared = false;
        group.phase_leader_goal.Clear();
        group.phase_follower_goal.Clear();
        group.phase_waypoint_objective.Clear();
    }
}

const spellcross_tactical::AIContactMemory* SpellMap::FindAIAllianceContact(int id) const
{
    for (const auto& entry : ai_alliance_contacts)
        if (entry.unit_id == id)
            return &entry.memory;
    return nullptr;
}

void SpellMap::ObserveAIAllianceContact(const MapUnit* target, bool direct_sight)
{
    if (!target || target->is_enemy || target->isDead() || !target->unit ||
        !IsTacticalMovementTile(target->coor))
        return;
    for (auto& entry : ai_alliance_contacts)
        if (entry.unit_id == target->id)
        {
            entry.memory.Observe(target->coor, direct_sight);
            return;
        }
    AIAllianceContact entry;
    entry.unit_id = target->id;
    entry.memory.Observe(target->coor, direct_sight);
    ai_alliance_contacts.push_back(entry);
}

void SpellMap::ObserveAIContactsFrom(MapUnit* observer)
{
    if (!unit_view || !observer || !observer->is_enemy || observer->isDead() ||
        !observer->unit || !IsTacticalMovementTile(observer->coor))
        return;
    for (auto* target : units)
        if (target && !target->is_enemy && !target->isDead() && target->unit &&
            IsTacticalMovementTile(target->coor) &&
            unit_view->HasDirectSight(observer, target->coor))
            ObserveAIAllianceContact(target);
}

void SpellMap::RefreshAIAllianceContacts()
{
    // Age exactly once per enemy phase, then refresh visible companies.
    // The exact DOS cadence is not yet established; never age by render tick.
    for (auto& entry : ai_alliance_contacts)
        entry.memory.Age();
    ai_alliance_contacts.erase(std::remove_if(ai_alliance_contacts.begin(),
        ai_alliance_contacts.end(), [&](const AIAllianceContact& entry) {
            const auto* target = GetUnit(entry.unit_id);
            return !target || target->is_enemy || target->isDead() || !entry.memory.HasPosition();
        }), ai_alliance_contacts.end());
    if (!unit_view)
        return;

    // One side-wide pass, with early exit after the first real observer.
    for (auto* target : units)
    {
        if (!target || target->is_enemy || target->isDead() || !target->unit ||
            !IsTacticalMovementTile(target->coor))
            continue;
        for (auto* observer : units)
            if (observer && observer->is_enemy && !observer->isDead() && observer->unit &&
                IsTacticalMovementTile(observer->coor) &&
                unit_view->HasDirectSight(observer, target->coor))
            {
                ObserveAIAllianceContact(target);
                break;
            }
    }
}

bool SpellMap::AIAllianceRecentlyKnown(int id) const
{
    const auto* memory = FindAIAllianceContact(id);
    return memory && memory->Known();
}

MapXY SpellMap::AIAlliancePlanningPosition(const MapUnit* target) const
{
    if (!target || target->is_enemy || target->isDead())
        return MapXY();
    const auto* memory = FindAIAllianceContact(target->id);
    if (memory && memory->HasPosition() && IsTacticalMovementTile(memory->last_position))
        return memory->last_position;
    // Keep the original-evidenced strategic fallback for unknown groups.
    // This is not a new general fog-of-war restriction on the Other Side.
    return target->coor;
}

bool SpellMap::GroupHasDirectContact(AITacticalGroup& group, MapUnit** nearest_target)
{
    MapUnit* nearest = nullptr;
    double nearest_dist = 1e30;
    for (int uid : group.unit_ids)
    {
        MapUnit* observer = GetUnit(uid);
        if (!observer || observer->isDead())
            continue;
        for (auto* target : units)
        {
            if (!target || target->is_enemy || target->isDead())
                continue;
            if (!unit_view->HasDirectSight(observer, target->coor))
                continue;
            double d = observer->coor.Distance(target->coor);
            if (d < nearest_dist)
            {
                nearest_dist = d;
                nearest = target;
            }
        }
    }
    if (nearest)
    {
        group.contacted = true;
        ObserveAIAllianceContact(nearest);
    }
    if (nearest_target)
        *nearest_target = nearest;
    return nearest != nullptr;
}

MapUnit* SpellMap::FindNearestPlayerUnit(MapXY from, bool require_contact, const AITacticalGroup* observer_group)
{
    MapUnit* best = nullptr;
    double best_dist = 1e30;
    for (auto* target : units)
    {
        if (!target || target->is_enemy || target->isDead())
            continue;
        if (require_contact)
        {
            bool seen = false;
            if (observer_group)
            {
                for (int uid : observer_group->unit_ids)
                {
                    MapUnit* observer = GetUnit(uid);
                    if (observer && !observer->isDead() && unit_view->HasDirectSight(observer, target->coor))
                    {
                        seen = true;
                        break;
                    }
                }
            }
            if (!seen)
                continue;
        }
        double d = from.Distance(target->coor);
        if (d < best_dist)
        {
            best_dist = d;
            best = target;
        }
    }
    return best;
}

double SpellMap::EstimateAIGroupStrengthRatio(const AITacticalGroup& attackers, const std::vector<MapUnit*>& defenders) const
{
    int own_effect = 0;
    int enemy_effect = 0;
    size_t own_count = 0;
    size_t enemy_count = 0;
    for (auto* d : defenders)
        if (d && !d->is_enemy && !d->isDead() && d->unit)
            ++enemy_count;

    for (int uid : attackers.unit_ids)
    {
        MapUnit* a = nullptr;
        for (auto* u : units) if (u && u->id == uid) { a = u; break; }
        if (!a || !a->is_enemy || a->isDead() || !a->unit)
            continue;
        ++own_count;

        for (auto* d : defenders)
        {
            if (!d || d->is_enemy || d->isDead() || !d->unit)
                continue;

            // EN DOS 0xcb843..0xcb969: integer matchup estimates, only
            // Alliance's contribution is reduced by the strength fraction.
            // These are deterministic planning scores, not actual combat.
            const float health = spellcross_tactical::AIAllianceCompanyFraction(
                d->man, d->unit->GetHP(), d->damage_remainder);
            const int alliance_score = spellcross_tactical::AIGroupPairScore(
                d->GetAttack(a), a->GetDefence(),
                d->unit->hasFireAttack() && a->unit->isFireSensitive());
            enemy_effect += spellcross_tactical::AIAlliancePairContribution(alliance_score, health);

            int os_score = spellcross_tactical::AIGroupPairScore(
                a->GetAttack(d), d->GetDefence(),
                a->unit->hasFireAttack() && d->unit->isFireSensitive());
            // DOS 0xcb8a0..0xcb966: if the current form cannot score,
            // aircraft actions 7/8 can contribute a positive alternate-form
            // raw attack minus the target's defence, without morphing units.
            if (os_score == 0 && (a->unit->isActionTakeOff() || a->unit->isActionLand()) &&
                spelldata && spelldata->units)
            {
                SpellUnitRec* alternate = spelldata->units->GetUnit(a->unit->action_params[2]);
                if (alternate)
                {
                    const int raw_attack = d->unit->isAir() ? alternate->attack_air :
                        (d->unit->isArmored() ? alternate->attack_armored :
                         (d->unit->isLight() ? alternate->attack_light : 0));
                    os_score = spellcross_tactical::AIAlternateFormContribution(raw_attack, d->GetDefence());
                }
            }
            own_effect += os_score;
        }
    }

    return spellcross_tactical::AIGroupStrengthRatio(own_effect, enemy_effect, own_count, enemy_count);
}

bool SpellMap::CanEnemyAIGroupRendezvous(const AITacticalGroup& from, const AITacticalGroup& to)
{
    const MapUnit* leader = GetUnit(to.leader_unit_id);
    if (!unit_range || !leader || !IsTacticalMovementTile(leader->coor))
        return false;
    const MapXY goal = leader->coor;

    // Local approximation for JOIN: at least one live company can reach the
    // other group's leader (or its occupied-tile stopping radius) on a full
    // budget. A centroid can lie on empty or impassable terrain. Ask the
    // actual pathfinder, without granting AP or moving a unit.
    for (int uid : from.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        if (!u || !u->is_enemy || u->isDead() || !u->unit || !u->coor.IsSelected())
            continue;
        if (u->coor.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)
            return true;
        const int max_ap = u->GetMaxAP();
        if (max_ap <= 0 || u->GetWalkAP() <= 0)
            continue;
        const auto path = unit_range->FindPathToward(u, goal, max_ap);
        if (!path.empty() && path.back().pos.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)
            return true;
    }
    return false;
}

bool SpellMap::UsesRoutedAIJoin(const AITacticalGroup& group)
{
    if (group.behavior != MapUnitType::NormalUnit || group.unit_ids.empty() ||
        !IsTacticalMovementTile(GetAIGroupLeaderPosition(group)))
        return false;
    for (int uid : group.unit_ids)
    {
        MapUnit* u = GetUnit(uid);
        // Dead/removed IDs can remain in persistent membership until the
        // next planning pass. They do not change the survivors' movement mode.
        if (!u || !u->is_enemy || u->isDead())
            continue;
        if (!u->unit || u->unit->isAir() || u->unit->isFly() || u->unit->usingTeleportMove() ||
            u->GetWalkAP() <= 0)
            return false;
    }
    return true;
}

std::vector<int> SpellMap::BuildEnemyAIJoinDistances(const AITacticalGroup& group)
{
    MapUnit* leader = GetUnit(group.leader_unit_id);
    if (!leader || !leader->unit || !IsTacticalMovementTile(leader->coor))
        return {};
    const bool hover = leader->unit->isHover();
    const bool walk = leader->unit->isWalk();
    return spellcross_tactical::BuildAIJoinDistances(leader->coor, x_size, y_size,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            return IsTacticalMovementTile(pos) &&
                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover, false, walk);
        });
}

int SpellMap::EnemyAIJoinApproachSteps(const std::vector<int>& distances, const AITacticalGroup& target)
{
    const MapXY goal = GetAIGroupLeaderPosition(target);
    if (!IsTacticalMovementTile(goal))
        return -1;
    return spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size, goal,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
}

bool SpellMap::CanRouteEnemyAIJoin(const AITacticalGroup& a, const AITacticalGroup& b)
{
    // Revalidate an active order against static terrain. Live blockers can
    // delay execution, but are not evidence that a bridge/route is gone.
    if (EnemyAIJoinApproachSteps(BuildEnemyAIJoinDistances(a), b) >= 0)
        return true;
    return EnemyAIJoinApproachSteps(BuildEnemyAIJoinDistances(b), a) >= 0;
}

void SpellMap::ConsolidateIdleEnemyGroups()
{
    // EN DOS 0xc9ab3..0xc9bd8: one idle consolidation branch ranks pairs
    // by a route result and can assign reciprocal JOIN orders. For normal
    // mobile ground groups use terrain-only leader approach hop counts as
    // an approximation; keep the existing special-group policy and size cap.
    struct Pair
    {
        int a = -1;
        int b = -1;
        double distance = 0.0;
    };

    std::vector<int> idle;
    idle.reserve(enemy_ai_groups.size());
    for (int i = 0; i < (int)enemy_ai_groups.size(); ++i)
    {
        const auto& g = enemy_ai_groups[i];
        if (g.order == AIGroupOrder::NONE && !g.unit_ids.empty() && g.unit_ids.size() < 20)
            idle.push_back(i);
    }
    if (idle.size() <= 1)
        return;

    // Keep only pair scores, not a full map per leader. Each eligible
    // leader floods once, so this does not pathfind separately for every pair.
    std::vector<uint8_t> routed(idle.size(), 0);
    for (size_t i = 0; i < idle.size(); ++i)
        routed[i] = UsesRoutedAIJoin(enemy_ai_groups[idle[i]]);
    std::vector<std::vector<int>> routes(idle.size(), std::vector<int>(idle.size(), -1));
    for (size_t i = 0; i < idle.size(); ++i)
    {
        if (!routed[i])
            continue;
        const auto distances = BuildEnemyAIJoinDistances(enemy_ai_groups[idle[i]]);
        for (size_t j = 0; j < idle.size(); ++j)
        {
            if (i == j || !routed[j] ||
                enemy_ai_groups[idle[i]].unit_ids.size() + enemy_ai_groups[idle[j]].unit_ids.size() > 20)
                continue;
            routes[i][j] = EnemyAIJoinApproachSteps(distances, enemy_ai_groups[idle[j]]);
        }
    }

    std::vector<Pair> pairs;
    for (size_t ia = 0; ia < idle.size(); ++ia)
    {
        const MapXY ca = GetAIGroupCenter(enemy_ai_groups[idle[ia]]);
        if (!ca.IsSelected())
            continue;
        for (size_t ib = ia + 1; ib < idle.size(); ++ib)
        {
            const MapXY cb = GetAIGroupCenter(enemy_ai_groups[idle[ib]]);
            if (!cb.IsSelected())
                continue;
            if (routed[ia] && routed[ib])
            {
                const int steps = spellcross_tactical::AIJoinPairSteps(routes[ia][ib], routes[ib][ia]);
                if (steps >= 0)
                    pairs.push_back({ idle[ia], idle[ib], static_cast<double>(steps) });
            }
            else
                pairs.push_back({ idle[ia], idle[ib], ca.Distance(cb) });
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y)
    {
        return x.distance < y.distance;
    });

    std::vector<uint8_t> consumed(enemy_ai_groups.size(), 0);
    const size_t max_pairs = idle.size() / 2;
    size_t selected = 0;
    for (const auto& p : pairs)
    {
        if (selected >= max_pairs)
            break;
        if (p.a < 0 || p.b < 0 || p.a >= (int)enemy_ai_groups.size() || p.b >= (int)enemy_ai_groups.size())
            continue;
        if (consumed[p.a] || consumed[p.b])
            continue;

        auto& a = enemy_ai_groups[p.a];
        auto& b = enemy_ai_groups[p.b];
        if (a.order != AIGroupOrder::NONE || b.order != AIGroupOrder::NONE)
            continue;
        if (a.unit_ids.size() + b.unit_ids.size() > 20)
            continue;

        // Special/mixed pairs keep the previous nearby dynamic-group guard.
        // Routed pairs have already been checked, including multi-turn detours.
        if (!(UsesRoutedAIJoin(a) && UsesRoutedAIJoin(b)) &&
            p.distance < 6.0 && a.behavior == MapUnitType::NormalUnit && b.behavior == MapUnitType::NormalUnit &&
            !CanEnemyAIGroupRendezvous(a, b) && !CanEnemyAIGroupRendezvous(b, a))
            continue;

        const int aid = a.id;
        const int bid = b.id;
        SetGroupOrder(a, AIGroupOrder::JOIN, -1, bid);
        SetGroupOrder(b, AIGroupOrder::JOIN, -1, aid);
        consumed[p.a] = consumed[p.b] = 1;
        ++selected;
    }
}

// EN DOS 0xbc238..0xbc35f builds one firing footprint per Alliance company.
// Keep the nominal, AP-independent mask and fail closed if it is unavailable.
std::vector<int> SpellMap::BuildEnemyRetreatThreat()
{
    if (!unit_view)
        return {};
    std::vector<int> retreat_threat(tiles.size(), 0);
    for (auto* shooter : units)
    {
        if (!shooter || shooter->is_enemy || shooter->isDead() || !shooter->unit ||
            !IsTacticalMovementTile(shooter->coor) || !CanUnitFireFromTerrain(shooter) ||
            shooter->GetMaxFireCount() <= 0)
            continue;
        if (shooter->GetAttack(MapUnit::TARGET_TYPE::LIGHT) <= 0 &&
            shooter->GetAttack(MapUnit::TARGET_TYPE::ARMOR) <= 0 &&
            shooter->GetAttack(MapUnit::TARGET_TYPE::AIR) <= 0)
            continue;
        unit_view->CalcAttackRange(shooter, true);
        if (shooter->attack_map.size() != retreat_threat.size())
            return {};
        spellcross_tactical::AIAccumulateThreatCoverage(retreat_threat, shooter->attack_map);
    }
    return retreat_threat;
}

void SpellMap::PlanEnemyAIGroups()
{
    EnsureEnemyAIGroups();
    RefreshEnemyAIGroupStats();

    auto alliance = BuildAllianceClusters();
    if (alliance.empty())
        return;

    // EN DOS 0xc6f39..0xc6fb3: estimate each unknown company by the
    // integer mean of ALL living unmarked Alliance companies, not its
    // individually hidden power. The aggregate itself is omniscient in DOS.
    // Keep this separate from EstimateAIGroupStrengthRatio (0xcb6ea),
    // which actually iterates all living members of both groups.
    auto is_marked = [&](const MapUnit* member) {
        const auto* memory = FindAIAllianceContact(member->id);
        return memory && memory->HasPosition();
    };
    int unknown_power = 0;
    int unknown_count = 0;
    for (const auto& cluster : alliance)
        for (auto* u : cluster)
            if (!is_marked(u))
            {
                unknown_power += spellcross_tactical::AICompanyPower(
                    u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                    u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                    u->GetAttack(MapUnit::TARGET_TYPE::AIR));
                ++unknown_count;
            }
    const int unknown_average = spellcross_tactical::AIUnknownCompanyAverage(unknown_power, unknown_count);
    spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
        "Alliance knowledge estimate: unknown=%d average_power=%d", unknown_count, unknown_average);

    // EN DOS has two late-battle branches: one remaining group with
    // known Alliance contact (0xc7dc4..0xc7fa7), or multiple groups whose
    // largest has at most two companies (0xc8158..0xc82a8).
    size_t max_group_size = 0;
    for (const auto& g : enemy_ai_groups)
        max_group_size = (std::max)(max_group_size, g.unit_ids.size());
    const bool sole_group = enemy_ai_groups.size() == 1;
    // The short side-wide contact counter feeds the original known-group
    // branch; keep the separately evidenced global strategic fallback.
    const bool sole_direct_contact = sole_group && GroupHasDirectContact(enemy_ai_groups.front());
    const bool sole_contact = sole_group && (sole_direct_contact ||
        std::any_of(ai_alliance_contacts.begin(), ai_alliance_contacts.end(),
            [](const AIAllianceContact& entry) { return entry.memory.Known(); }));
    if (spellcross_tactical::AIUseKamikaze(enemy_ai_groups.size(), max_group_size, sole_contact))
    {
        struct KnownAllianceGroup
        {
            const std::vector<MapUnit*>* members;
            MapUnit* representative;
            int power;
        };
        std::vector<KnownAllianceGroup> known;
        // Short knowledge admits the cohort to the known list; the
        // strongest marked (including long memory) member represents it.
        // This separation follows 0xc6ea4..0xc6f22 and 0xc7063..0xc7175.
        for (const auto& cluster : alliance)
        {
            MapUnit* representative = nullptr;
            int strongest = INT_MIN;
            int marked_power = 0;
            int total = 0;
            int marked = 0;
            bool known_recently = false;
            for (auto* u : cluster)
            {
                if (!u || u->isDead() || !u->unit)
                    continue;
                ++total;
                known_recently = known_recently || AIAllianceRecentlyKnown(u->id);
                if (!is_marked(u))
                    continue;
                ++marked;
                const int score = spellcross_tactical::AICompanyPower(
                    u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                    u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                    u->GetAttack(MapUnit::TARGET_TYPE::AIR));
                marked_power += score;
                if (score > strongest)
                {
                    representative = u;
                    strongest = score;
                }
            }
            if (known_recently && representative)
                known.push_back({ &cluster, representative,
                    spellcross_tactical::AIEstimatedAlliancePower(marked_power, total, marked, unknown_average) });
        }

        for (auto& g : enemy_ai_groups)
        {
            // Mission-scripted fixed defence is not an ordinary idle group.
            // A dormant ambush can wake on its OWN contact, never merely
            // because the late-battle threshold or side-wide memory fired.
            const bool local_contact = g.order == AIGroupOrder::WAIT_CONTACT &&
                GroupHasDirectContact(g);
            if (!spellcross_tactical::AILateAttackAllowed(static_cast<unsigned>(g.order), local_contact))
                continue;
            MapUnit* target = nullptr;
            if (sole_group && !known.empty())
            {
                // Both outcomes of the original 0.8 check write order 14;
                // select the first known group, replacing it only with a
                // weaker qualifying group.
                const KnownAllianceGroup* best = &known.front();
                for (const auto& candidate : known)
                    if (candidate.power < best->power &&
                        spellcross_tactical::AIPreferSoleGroupTarget(best->power, candidate.power,
                            EstimateAIGroupStrengthRatio(g, *candidate.members)))
                        best = &candidate;
                target = best->representative;
            }
            else if (!sole_group && !known.empty() && UsesRoutedAIJoin(g))
            {
                // 0xc824d..0xc8271 ranks positive route results from the
                // movement-priority leader to known group representatives.
                // Reuse JOIN's static hop search once for this group.
                const auto distances = BuildEnemyAIJoinDistances(g);
                const auto best = spellcross_tactical::SelectAIRetreatRefuge(known,
                    [&](const KnownAllianceGroup& candidate, int) {
                        const MapXY goal = AIAlliancePlanningPosition(candidate.representative);
                        if (!IsTacticalMovementTile(goal))
                            return -1;
                        return spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size, goal,
                            [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
                    });
                if (best != known.end())
                    target = best->representative;
            }
            // Preserve the established global fallback for no known route,
            // unusual movement types and the still-unresolved no-contact DOS
            // branch. Do not make the last enemy passive behind fog of war.
            if (!target)
                target = FindNearestPlayerUnit(GetAIGroupCenter(g), false, nullptr);
            SetGroupOrder(g, AIGroupOrder::KAMIKAZE_MOVE_ATTACK, target ? target->id : -1);
            g.contacted = true;
        }
        return;
    }

    // Complete pending JOINs and legacy non-normal retreats. Normal retreats
    // use their routed destination after JOIN has remapped any group IDs.
    for (size_t i = 0; i < enemy_ai_groups.size(); ++i)
    {
        auto& g = enemy_ai_groups[i];
        if (g.order != AIGroupOrder::JOIN &&
            (g.order != AIGroupOrder::RETREAT || g.behavior == MapUnitType::NormalUnit))
            continue;
        AITacticalGroup* dst = FindEnemyAIGroupById(g.target_group_id);
        if (!dst || dst == &g || dst->unit_ids.empty())
        {
            SetGroupOrder(g, AIGroupOrder::NONE);
            continue;
        }
        const bool routed_join = g.order == AIGroupOrder::JOIN &&
            UsesRoutedAIJoin(g) && UsesRoutedAIJoin(*dst);
        bool reached = false;
        if (routed_join)
        {
            if (g.unit_ids.size() + dst->unit_ids.size() > 20)
            {
                SetGroupOrder(g, AIGroupOrder::NONE);
                continue;
            }
            reached = spellcross_tactical::HasReachedAIGroupApproach(
                GetAIGroupLeaderPosition(g), GetAIGroupLeaderPosition(*dst));
            if (!reached)
            {
                if (!CanRouteEnemyAIJoin(g, *dst))
                    SetGroupOrder(g, AIGroupOrder::NONE);
                continue; // A route is permission to move, not evidence of arrival.
            }
        }
        else
        {
            MapXY a = GetAIGroupCenter(g), b = GetAIGroupCenter(*dst);
            reached = a.IsSelected() && b.IsSelected() && a.Distance(b) < 6.0;
        }
        if (reached)
        {
            if (g.order == AIGroupOrder::JOIN)
            {
                if (!routed_join && g.behavior == MapUnitType::NormalUnit && dst->behavior == MapUnitType::NormalUnit &&
                    !CanEnemyAIGroupRendezvous(g, *dst) && !CanEnemyAIGroupRendezvous(*dst, g))
                {
                    SetGroupOrder(g, AIGroupOrder::NONE);
                    continue;
                }
                const int source_id = g.id;
                if (routed_join && dst->order == AIGroupOrder::JOIN && dst->target_group_id == source_id)
                    SetGroupOrder(*dst, AIGroupOrder::NONE, dst->target_unit_id);
                dst->unit_ids.insert(dst->unit_ids.end(), g.unit_ids.begin(), g.unit_ids.end());
                dst->contacted = dst->contacted || g.contacted;
                g.unit_ids.clear();
                for (auto& other : enemy_ai_groups)
                    if (other.target_group_id == source_id)
                        other.target_group_id = dst->id;
            }
            else
            {
                // USTUP shares the target-group movement path with JOIN but does
                // not merge.  Reaching the cover group ends the retreat.
                SetGroupOrder(g, AIGroupOrder::STATIC_DEFENCE);
            }
        }
    }
    PruneEnemyAIGroups();
    RefreshEnemyAIGroupStats();

    // Lazily rebuild the nominal Alliance footprint once for this planning
    // pass; execution obtains a fresh footprint before scheduling a retreat.
    std::vector<int> retreat_threat;
    bool retreat_threat_ready = false;
    auto ensure_retreat_threat = [&]() {
        if (retreat_threat_ready)
            return;
        retreat_threat_ready = true;
        retreat_threat = BuildEnemyRetreatThreat();
    };

    // First resolve groups which already have contact or a fixed DEF order.
    for (auto& group : enemy_ai_groups)
    {
        MapUnit* seen_target = nullptr;
        const bool direct_contact = GroupHasDirectContact(group, &seen_target);
        // A historic contact is not permanent permission to chase the
        // omniscient nearest company. Keep real incoming-fire memory too.
        if (!direct_contact && group.contacted)
        {
            const auto* memory = FindAIAllianceContact(group.target_unit_id);
            if (!memory || !memory->HasPosition())
                group.contacted = false;
        }
        // Validate the existing representative before refreshing it
        // from the closest contact. DOS validates target references
        // before fresh assignment (0xc7ce3..0xc7d6c); its allocator
        // only processes order 0 (0xc83fc). Keeping a valid 2/3 order
        // avoids changing objectives or retreating solely because
        // another enemy is now nearer or the ratio changed this turn.
        const bool tracks_cohort = spellcross_tactical::AIOrderTracksAllianceGroup(static_cast<unsigned>(group.order));
        const bool cohort_valid = tracks_cohort && ReconcileAllianceTarget(group, alliance);
        auto* assigned = GetUnit(group.target_unit_id);
        const bool valid_target = (!tracks_cohort || cohort_valid) && assigned && !assigned->is_enemy &&
            !assigned->isDead() && assigned->unit && IsTacticalMovementTile(assigned->coor);
        const auto lifecycle = spellcross_tactical::AIValidateAttackOrder(
            static_cast<unsigned>(group.order), valid_target);

        // A live representative can be isolated by permanent terrain (for
        // example a destroyed bridge). Only prove separation for ordinary
        // mobile ground groups. Cache per-member terrain floods lazily;
        // never treat occupied tiles, spent AP, LOS or a leader's movement
        // class alone as evidence that the whole group cannot fight.
        const bool routed_ground = UsesRoutedAIJoin(group);
        std::vector<std::vector<int>> member_routes;
        auto can_pursue = [&](const MapUnit* target) {
            if (!target || target->is_enemy || target->isDead() || !target->unit ||
                !IsTacticalMovementTile(target->coor))
                return false;
            if (!routed_ground)
                return true; // unsupported movement/mission behavior: unknown
            const auto elevation = [&](MapXY pos) { return static_cast<int>(tiles[ConvXY(pos)].elev); };
            const MapXY goal = AIAlliancePlanningPosition(target);
            if (!IsTacticalMovementTile(goal))
                return false;
            for (std::size_t i = 0; i < group.unit_ids.size(); ++i)
            {
                auto* member = GetUnit(group.unit_ids[i]);
                if (!member || !member->unit || !IsTacticalMovementTile(member->coor))
                    return true; // incomplete state
                const int act = member->unit->action_id;
                if (member->unit->isActionTakeOff() || member->unit->isActionLand() ||
                    member->unit->isActionToggleRadar() ||
                    act == SpellUnitRec::SPEC_ACT_LOWER_MORALE ||
                    act == SpellUnitRec::SPEC_ACT_PARALYZE ||
                    act == SpellUnitRec::SPEC_ACT_FREEZE ||
                    act == SpellUnitRec::SPEC_ACT_DRAGON_FEAR ||
                    act == SpellUnitRec::SPEC_ACT_AUTODESTRUCT ||
                    act == SpellUnitRec::SPEC_ACT_BREORN_SCREAM)
                    return true; // alternate form or special attack radius
                const int range = member->GetFireRange();
                if (spellcross_tactical::AIWithinPotentialFireRange(member->coor, goal,
                    range, elevation(member->coor), elevation(goal)))
                    return true;
                if (member_routes.empty())
                    member_routes.resize(group.unit_ids.size());
                auto& distances = member_routes[i];
                if (distances.empty())
                {
                    const bool hover = member->unit->isHover();
                    const bool walk = member->unit->isWalk();
                    distances = spellcross_tactical::BuildAIJoinDistances(member->coor, x_size, y_size,
                        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
                        [&](MapXY pos) {
                            return IsTacticalMovementTile(pos) &&
                                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover, false, walk);
                        });
                }
                if (spellcross_tactical::AIHasPotentialFireTile(distances, x_size, y_size,
                    goal, range, elevation))
                    return true;
            }
            return false;
        };

        // Keep the existing objective whenever any member could still
        // approach or fire. If only its representative is isolated, use a
        // reachable member of that same current Alliance cluster instead
        // of discarding the attack order and its original strength decision.
        auto reachable_representative = [&](MapUnit* target) -> MapUnit* {
            if (can_pursue(target))
                return target;
            for (const auto& cluster : alliance)
            {
                if (std::find(cluster.begin(), cluster.end(), target) == cluster.end())
                    continue;
                MapUnit* best = nullptr;
                double best_distance = 1e30;
                const MapXY center = GetAIGroupCenter(group);
                for (auto* candidate : cluster)
                {
                    if (candidate == target || !can_pursue(candidate))
                        continue;
                    const double distance = center.Distance(AIAlliancePlanningPosition(candidate));
                    if (distance < best_distance)
                    {
                        best = candidate;
                        best_distance = distance;
                    }
                }
                return best;
            }
            return nullptr;
        };

        if (valid_target &&
            (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Keep ||
             group.order == AIGroupOrder::MOVE_ATTACK))
        {
            auto* replacement = reachable_representative(assigned);
            if (replacement && replacement != assigned)
            {
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d replaces isolated representative %d with %d", group.id,
                    assigned->id, replacement->id);
                SetAllianceRepresentative(group, replacement->id);
                continue;
            }
            if (!replacement)
            {
                spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
                    "Group %d releases order %u: target %d separated by terrain",
                    group.id, static_cast<unsigned>(group.order), assigned->id);
                // Only use fresh, feasible contact for a new strength
                // decision. Otherwise return to the ordinary idle allocator.
                if (seen_target != assigned && can_pursue(seen_target))
                {
                    SetGroupOrder(group, AIGroupOrder::NONE, seen_target->id);
                    group.contacted = true;
                }
                else
                {
                    SetGroupOrder(group, AIGroupOrder::NONE);
                    group.contacted = false;
                    continue;
                }
            }
            else if (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Keep)
                continue;
            else if (group.order == AIGroupOrder::MOVE_ATTACK)
            {
                // Pending assault can transition on contact with its own
                // cohort, not merely an unrelated nearby company.
                MapUnit* cohort_contact = nullptr;
                double nearest = 1e30;
                for (int uid : group.unit_ids)
                {
                    auto* observer = GetUnit(uid);
                    if (!observer || observer->isDead() || !observer->unit)
                        continue;
                    for (int id : group.alliance_target_members)
                    {
                        auto* member = GetUnit(id);
                        if (!member || member->isDead() || !member->unit ||
                            !unit_view->HasDirectSight(observer, member->coor))
                            continue;
                        ObserveAIAllianceContact(member);
                        const double distance = observer->coor.Distance(member->coor);
                        if (distance < nearest)
                        {
                            nearest = distance;
                            cohort_contact = member;
                        }
                    }
                }
                if (!cohort_contact)
                    continue;
                seen_target = cohort_contact;
            }
        }
        if (lifecycle == spellcross_tactical::AIAttackOrderLifecycle::Release)
        {
            SetGroupOrder(group, AIGroupOrder::NONE);
            // Without fresh contact, enter the idle allocator again
            // rather than immediately reusing stale contact to pick a
            // new omniscient nearest target. Global idle pursuit stays.
            group.contacted = direct_contact;
        }
        if (seen_target)
            group.target_unit_id = seen_target->id;

        if (group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit)
        {
            const auto* refuge = FindEnemyAIGroupById(group.target_group_id);
            MapUnit* leader = GetUnit(group.leader_unit_id);
            const MapXY from = GetAIGroupLeaderPosition(group);
            const MapXY goal = refuge && refuge != &group && refuge->strength > group.strength &&
                refuge->order != AIGroupOrder::SCOUT ? GetAIGroupLeaderPosition(*refuge) : MapXY();
            const auto progress = spellcross_tactical::GetAIRetreatProgress(
                IsTacticalMovementTile(from) ? from : MapXY(),
                IsTacticalMovementTile(goal) ? goal : MapXY(), [&] {
                    ensure_retreat_threat();
                    return unit_range && !unit_range->FindSafePathToNeighbor(
                        leader, goal, spellcross_tactical::kAIRetreatRouteBudget, retreat_threat).empty();
                });
            if (progress == spellcross_tactical::AIRetreatProgress::Arrived)
            {
                SetGroupOrder(group, AIGroupOrder::STATIC_DEFENCE, group.target_unit_id);
                continue; // Do not immediately overwrite the completed order due to contact.
            }
            if (progress == spellcross_tactical::AIRetreatProgress::InProgress)
                continue; // A valid active retreat stays committed despite continuing contact.
            SetGroupOrder(group, AIGroupOrder::NONE, group.target_unit_id);
        }

        // Fixed mission-start orders recovered from the executable.
        if (group.order == AIGroupOrder::WAIT_CONTACT)
        {
            if (!direct_contact)
                continue;
            SetGroupOrder(group, AIGroupOrder::NONE, seen_target ? seen_target->id : -1);
            group.contacted = true;
        }
        if (group.order == AIGroupOrder::SUICIDE_DEFENCE)
            continue;
        // A patrol which was directly attacked must react to that contact,
        // even when it cannot currently see the shooter. Attack() records the
        // attacker's unit id in group.target_unit_id and marks contacted.
        if (group.order == AIGroupOrder::SCOUT && !direct_contact && !group.contacted)
            continue;
        if (group.order == AIGroupOrder::SCOUT && direct_contact)
            SetGroupOrder(group, AIGroupOrder::NONE, seen_target ? seen_target->id : -1);

        const bool committed_move = (group.order == AIGroupOrder::MOVE_TO || group.order == AIGroupOrder::JOIN ||
                                     group.order == AIGroupOrder::RETREAT || group.order == AIGroupOrder::DEEP_SCOUT ||
                                     group.order == AIGroupOrder::MOVE_ATTACK);
        // Routed normal retreats were handled above. Preserve aggression-based
        // replanning for the other committed moves, including legacy retreats.
        if (committed_move && !direct_contact && !group.contacted)
            continue;

        // A NormalUnit group which has never seen the Alliance stays at order 0
        // for now.  The original planner assigns authored tactical points,
        // MOVE_ATTACK or group consolidation in later passes below; it does not
        // give each company omniscient nearest-player knowledge.
        if (!direct_contact && !group.contacted)
            continue;

        MapXY center = GetAIGroupCenter(group);
        MapUnit* target = seen_target;
        if (!target && group.target_unit_id >= 0)
        {
            target = GetUnit(group.target_unit_id);
            if (target && (target->is_enemy || target->isDead()))
                target = nullptr;
        }
        if (!target)
            target = FindNearestPlayerUnit(center, false, nullptr);
        if (!target)
            continue;

        std::vector<MapUnit*> defenders;
        for (auto& cluster : alliance)
        {
            if (std::find(cluster.begin(), cluster.end(), target) != cluster.end())
            {
                defenders = cluster;
                break;
            }
        }
        if (defenders.empty())
            defenders.push_back(target);

        const double ratio = EstimateAIGroupStrengthRatio(group, defenders);
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Group contact id=%d target=%d ratio=%.3f",
            group.id, target->id, ratio);
        // DOS normally assigns order 4 in this ratio band. Retain
        // the anti-stall exception when a mobile weapon could engage
        // from another position. Use a real fire map, not just distance.
        auto defensive_order = [&]() {
            bool can_hold_and_fire = false;
            bool can_advance_and_fire = false;
            for (int uid : group.unit_ids)
            {
                auto* defender = GetUnit(uid);
                if (!defender || defender->isDead() || !defender->unit || !target->unit ||
                    !defender->unit->canAttack(target->unit) || defender->GetMaxFireCount() <= 0)
                    continue;
                if (EnemyCanFireFromPosition(defender, target))
                {
                    can_hold_and_fire = true;
                    break;
                }
                if (defender->GetWalkAP() > 0)
                    can_advance_and_fire = true;
            }
            return static_cast<AIGroupOrder>(spellcross_tactical::AIChooseDefenceOrder(
                can_hold_and_fire, can_advance_and_fire));
        };

        const unsigned attack_order = spellcross_tactical::AIContactAttackOrder(ratio);
        if (attack_order != 0)
        {
            // Do not immediately reacquire a provably isolated target on
            // the next phase just because it is still visible/remembered.
            target = reachable_representative(target);
            if (!target)
            {
                SetGroupOrder(group, AIGroupOrder::NONE);
                group.contacted = false;
                continue;
            }
            SetGroupOrder(group, static_cast<AIGroupOrder>(attack_order), target->id);
        }
        else if (ratio >= 0.5)
        {
            SetGroupOrder(group, defensive_order(), target->id);
        }
        else
        {
            // USTUP stores a friendly group as the destination.
            AITacticalGroup* refuge = nullptr;
            bool already_at_refuge = false;
            if (group.behavior == MapUnitType::NormalUnit)
            {
                MapUnit* leader = GetUnit(group.leader_unit_id);
                if (leader && leader->unit && IsTacticalMovementTile(leader->coor) && unit_range)
                {
                    // EN DOS 0xc8c43..0xc8cef accepts an unexposed route
                    // only and uses length to break ties. Retain the existing
                    // stronger-group and already-arrived consistency guards.
                    auto found = spellcross_tactical::SelectAIRetreatRefuge(enemy_ai_groups,
                        [&](const AITacticalGroup& other, int) {
                            if (&other == &group || other.unit_ids.empty() ||
                                other.strength <= group.strength || other.order == AIGroupOrder::SCOUT)
                                return -1;
                            const MapXY goal = GetAIGroupLeaderPosition(other);
                            if (!IsTacticalMovementTile(goal))
                                return -1;
                            if (spellcross_tactical::HasReachedAIGroupApproach(leader->coor, goal))
                                return 0;
                            // The incumbent is now a number of steps, not AP:
                            // never pass it to the AP-based pathfinder.
                            ensure_retreat_threat();
                            const auto path = unit_range->FindSafePathToNeighbor(leader, goal,
                                spellcross_tactical::kAIRetreatRouteBudget, retreat_threat);
                            if (path.empty())
                                return -1;
                            return spellcross_tactical::AIUnexposedRouteSteps(path,
                                [&](const AStarNode& step) {
                                    if (!IsTacticalMovementTile(step.pos))
                                        return -1;
                                    const auto index = static_cast<std::size_t>(step.pos.y) * x_size + step.pos.x;
                                    return index < retreat_threat.size() ? retreat_threat[index] : -1;
                                });
                        });
                    if (found != enemy_ai_groups.end())
                    {
                        refuge = &*found;
                        already_at_refuge = spellcross_tactical::HasReachedAIGroupApproach(
                            leader->coor, GetAIGroupLeaderPosition(*refuge));
                    }
                }
            }
            else
            {
                // Keep the existing policy for groups with mission-authored behavior.
                double best = 1e30;
                for (auto& other : enemy_ai_groups)
                {
                    if (&other == &group || other.unit_ids.empty() || other.strength <= group.strength)
                        continue;
                    const MapXY oc = GetAIGroupCenter(other);
                    if (!center.IsSelected() || !oc.IsSelected())
                        continue;
                    const double d = center.Distance(oc);
                    if (d < best)
                    {
                        best = d;
                        refuge = &other;
                    }
                }
            }
            if (already_at_refuge)
            {
                SetGroupOrder(group, AIGroupOrder::STATIC_DEFENCE, target->id);
            }
            else if (refuge)
            {
                SetGroupOrder(group, AIGroupOrder::RETREAT, -1, refuge->id);
            }
            else
            {
                SetGroupOrder(group, defensive_order(), target->id);
            }
        }
        group.contacted = true;
    }

    // Cache one static terrain flood per eligible leader for the idle
    // assignment passes. No live AP or unit occupancy is modified.
    std::vector<std::vector<int>> idle_routes(enemy_ai_groups.size());
    std::vector<uint8_t> idle_route_ready(enemy_ai_groups.size(), 0);
    auto idle_distance = [&](AITacticalGroup& g, MapXY goal, bool occupied_target) -> double
    {
        if (!IsTacticalMovementTile(goal))
            return -1.0;
        if (!UsesRoutedAIJoin(g))
        {
            // Preserve the previous policy for unsupported movement modes.
            const MapXY center = GetAIGroupCenter(g);
            return center.IsSelected() ? center.Distance(goal) : -1.0;
        }
        const auto i = static_cast<std::size_t>(&g - enemy_ai_groups.data());
        if (!idle_route_ready[i])
        {
            idle_routes[i] = BuildEnemyAIJoinDistances(g);
            idle_route_ready[i] = 1;
        }
        if (!occupied_target)
            return spellcross_tactical::AITacticalPostSteps(idle_routes[i], x_size, y_size, goal);
        return spellcross_tactical::AIJoinApproachSteps(idle_routes[i], x_size, y_size, goal,
            [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); });
    };

    // DOS planner pass around 0x9a243: EN file 0xc8edc..0xc8f79 and
    // 0xc9327..0xc93c4 assign authored tactical points by shortest valid
    // route, consuming one eligible group per point. Static hop counts
    // are a Reloaded approximation of the DOS route mode 4.
    std::vector<int> claimed_posts;
    for (const auto& g : enemy_ai_groups)
        if (g.order == AIGroupOrder::MOVE_TO && g.target_point_index >= 0)
            claimed_posts.push_back(g.target_point_index);

    for (int pi = 0; pi < (int)counter_attack_post_enemy.size(); ++pi)
    {
        if (std::find(claimed_posts.begin(), claimed_posts.end(), pi) != claimed_posts.end())
            continue;
        AITacticalGroup* best_group = nullptr;
        double best_dist = 1e30;
        for (auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::NONE || g.behavior != MapUnitType::NormalUnit || g.contacted)
                continue;
            const double d = idle_distance(g, counter_attack_post_enemy[pi], false);
            if (d >= 0.0 && d < best_dist)
            {
                best_dist = d;
                best_group = &g;
            }
        }
        if (best_group)
        {
            SetGroupOrder(*best_group, AIGroupOrder::MOVE_TO, -1, -1, pi);
            claimed_posts.push_back(pi);
        }
    }

    // DOS planner pass around 0x9a38a: EN file 0xc8fbb..0xc910f
    // chooses the strongest known, not-yet-claimed Alliance group, then
    // sends one idle group with ratio > 0.8 based on its route length.
    struct AssaultCandidate
    {
        const std::vector<MapUnit*>* members;
        MapUnit* representative;
        int power;
        bool known;
        bool claimed;
    };
    std::vector<AssaultCandidate> candidates;
    bool any_known = false;
    for (const auto& cluster : alliance)
    {
        int marked_power = 0;
        int total = 0;
        int marked = 0;
        int strongest_marked = INT_MIN;
        MapUnit* fallback = nullptr;
        MapUnit* marked_representative = nullptr;
        bool known = false;
        for (auto* u : cluster)
        {
            if (!u || u->isDead() || !u->unit)
                continue;
            ++total;
            if (!fallback)
                fallback = u;
            known = known || AIAllianceRecentlyKnown(u->id);
            if (!is_marked(u))
                continue;
            ++marked;
            const int power = spellcross_tactical::AICompanyPower(
                u->GetAttack(MapUnit::TARGET_TYPE::LIGHT),
                u->GetAttack(MapUnit::TARGET_TYPE::ARMOR),
                u->GetAttack(MapUnit::TARGET_TYPE::AIR));
            marked_power += power;
            if (power > strongest_marked)
            {
                strongest_marked = power;
                marked_representative = u;
            }
        }
        if (!fallback)
            continue;
        const int score = spellcross_tactical::AIEstimatedAlliancePower(marked_power, total, marked, unknown_average);
        any_known = any_known || known;
        // DOS 0xc8374..0xc83c3 marks groups targeted by orders 2/3.
        // Count pending order 11 too: it already owns this assignment
        // in Reloaded, whose phase execution and group IDs differ.
        bool claimed = false;
        for (const auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::FREE_ATTACK && g.order != AIGroupOrder::BOUND_ATTACK &&
                g.order != AIGroupOrder::MOVE_ATTACK)
                continue;
            if (std::any_of(cluster.begin(), cluster.end(), [&](const MapUnit* member) {
                return spellcross_tactical::AIContainsAllianceMember(g.alliance_target_members, member->id) ||
                    member->id == g.target_unit_id;
            }))
            {
                claimed = true;
                break;
            }
        }
        candidates.push_back({ &cluster, marked_representative ? marked_representative : fallback,
            score, known, claimed });
    }
    // Preserve strongest-first priority and one new assault per phase.
    // If no idle group can attack the strongest eligible target, try the
    // next eligible known target rather than blocking the whole allocator.
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const AssaultCandidate& a, const AssaultCandidate& b) { return a.power > b.power; });
    for (const auto& candidate : candidates)
    {
        // The short contact counter provides the known flag. In the
        // absence of any known group, keep global strategic pursuit.
        if (!spellcross_tactical::AIEligiblePrincipal(candidate.known, candidate.claimed, any_known))
            continue;
        const auto* principal = &candidate;
        AITacticalGroup* assault = nullptr;
        MapUnit* assault_target = nullptr;
        double best_dist = 1e30;
        for (auto& g : enemy_ai_groups)
        {
            if (g.order != AIGroupOrder::NONE || g.behavior != MapUnitType::NormalUnit || g.contacted)
                continue;
            if (EstimateAIGroupStrengthRatio(g, *principal->members) <= 0.8)
                continue;
            auto consider = [&](MapUnit* member) {
                if (!member || member->isDead() || !member->unit)
                    return;
                // A known cohort is approached through an observed or
                // remembered member, never an unseen member's live position.
                const auto* memory = FindAIAllianceContact(member->id);
                if (principal->known && (!memory || !memory->HasPosition()))
                    return;
                const MapXY goal = AIAlliancePlanningPosition(member);
                const double d = idle_distance(g, goal, true);
                if (d >= 0.0 && d < best_dist)
                {
                    best_dist = d;
                    assault = &g;
                    assault_target = member;
                }
            };
            consider(principal->representative);
            for (auto* member : *principal->members)
                if (member != principal->representative)
                    consider(member);
        }
        if (assault)
        {
            SetGroupOrder(*assault, AIGroupOrder::MOVE_ATTACK, assault_target->id);
            break;
        }
    }

    // Any NormalUnit groups which remain unassigned are handled by the
    // order-0 consolidation pattern recovered from 0x9ac57.
    ConsolidateIdleEnemyGroups();
}

// Order 6 uses a separate reconnaissance allocation (EN 0xbcbad..0xbccfd).
// Prefer a reachable marked cohort not already selected this phase. The
// original uses a per-group visited bit; track membership IDs in Reloaded.
// Keep this objective stable during the current phase, including callbacks.
MapXY SpellMap::PrepareEnemyScoutGoal(AITacticalGroup& group)
{
    if (group.phase_scout_checked)
        return group.target_pos;
    group.phase_scout_checked = true;
    group.target_pos.Clear();
    auto* leader = GetUnit(group.leader_unit_id);
    if (!leader || !leader->unit || leader->isDead() || leader->GetWalkAP() <= 0 ||
        !IsTacticalMovementTile(leader->coor) || !unit_range)
        return group.target_pos;

    const bool hover = leader->unit->isHover();
    const bool ignores_ground = leader->unit->isAir() || leader->unit->usingTeleportMove();
    const bool walk = leader->unit->isWalk();
    const auto distances = spellcross_tactical::BuildAIJoinDistances(leader->coor, x_size, y_size,
        [this](MapXY pos, int dir) { return GetNeighborTile8D(pos, dir); },
        [&](MapXY pos) {
            return IsTacticalMovementTile(pos) &&
                spellcross_tactical::IsMovementTerrainPassable(tiles[ConvXY(pos)].flags, hover,
                    ignores_ground, walk);
        });
    const auto alliance = BuildAllianceClusters();
    std::vector<spellcross_tactical::AIScoutGroupRank> ranks;
    std::vector<MapXY> goals;
    for (const auto& cluster : alliance)
    {
        bool claimed = false;
        int best_steps = INT_MAX;
        MapXY best;
        for (auto* member : cluster)
        {
            if (spellcross_tactical::AIContainsAllianceMember(ai_scout_claimed_members, member->id))
                claimed = true;
            const auto* memory = FindAIAllianceContact(member->id);
            if (!memory || !memory->HasPosition() || !IsTacticalMovementTile(memory->last_position))
                continue;
            const MapXY pos = memory->last_position;
            // Seek the remembered tile or its neighborhood. The DOS
            // scout executor selects a member of its marked target group;
            // using recorded rather than hidden live coordinates is the
            // existing Reloaded memory policy, not exact DOS path mode 4.
            const int steps = spellcross_tactical::AIJoinApproachSteps(distances, x_size, y_size,
                pos, [this](MapXY tile, int dir) { return GetNeighborTile8D(tile, dir); });
            if (steps > 0 && steps < best_steps)
            {
                best_steps = steps;
                best = pos;
            }
        }
        ranks.push_back({best.IsSelected() != 0, claimed});
        goals.push_back(best);
    }
    const int selected = spellcross_tactical::AIChooseScoutGroup(ranks);
    if (selected >= 0)
    {
        const auto index = static_cast<std::size_t>(selected);
        if (ranks[index].claimed)
            ai_scout_claimed_members.clear(); // all reachable groups already visited
        for (auto* member : alliance[index])
            if (!spellcross_tactical::AIContainsAllianceMember(ai_scout_claimed_members, member->id))
                ai_scout_claimed_members.push_back(member->id);
        group.target_pos = goals[index];
        spellcross_diag::Log(spellcross_diag::Level::Info, "AI",
            "Scout group %d marked cohort goal=(%d,%d)", group.id, group.target_pos.x, group.target_pos.y);
        return group.target_pos;
    }

    // EN DOS 0xcafa4..0xcb0e6 picks randomly from the farthest one-tile
    // band of its movement candidates (max 50). Use actual affordable
    // tiles, not a random point on the far side of the battlefield.
    const auto reachable = unit_range->FindScoutRange(leader);
    const auto frontier = spellcross_tactical::AIScoutFrontier(reachable, leader->coor);
    if (!frontier.empty())
        group.target_pos = frontier[static_cast<std::size_t>(rand()) % frontier.size()];
    return group.target_pos;
}

MapXY SpellMap::ResolveEnemyGroupGoal(AITacticalGroup& group)
{
    if (group.order == AIGroupOrder::JOIN || group.order == AIGroupOrder::RETREAT)
    {
        AITacticalGroup* target_group = FindEnemyAIGroupById(group.target_group_id);
        if (!target_group)
            return MapXY();
        // Scripted removal or reaction fire can invalidate the destination's
        // leader during this phase. Repair only derived stats, never merge
        // or rebuild the active execution roster.
        if (!IsTacticalMovementTile(GetAIGroupLeaderPosition(*target_group)))
            RefreshEnemyAIGroupStats(*target_group);
        if (group.order == AIGroupOrder::RETREAT && group.behavior == MapUnitType::NormalUnit)
            return GetAIGroupLeaderPosition(*target_group);
        if (group.order == AIGroupOrder::JOIN && UsesRoutedAIJoin(group) && UsesRoutedAIJoin(*target_group))
            return GetAIGroupLeaderPosition(*target_group);
        return GetAIGroupCenter(*target_group);
    }

    if (group.order == AIGroupOrder::MOVE_TO)
    {
        if (group.target_point_index >= 0 && group.target_point_index < (int)counter_attack_post_enemy.size())
            return counter_attack_post_enemy[group.target_point_index];
        if (group.target_pos.IsSelected())
            return group.target_pos;
    }

    if (group.order == AIGroupOrder::FREE_ATTACK || group.order == AIGroupOrder::BOUND_ATTACK ||
        group.order == AIGroupOrder::MOVE_ATTACK || group.order == AIGroupOrder::KAMIKAZE_MOVE_ATTACK ||
        group.order == AIGroupOrder::MOBILE_DEFENCE)
    {
        MapUnit* target = GetUnit(group.target_unit_id);
        if (target && !target->is_enemy && !target->isDead())
            return AIAlliancePlanningPosition(target);
    }

    if (group.order == AIGroupOrder::SCOUT)
        return PrepareEnemyScoutGoal(group);

    // Order 9 has a required target-group identity. If restored from an
    // existing save, execute toward that cohort, rather than discarding its
    // assigned objective and substituting an unrelated random destination.
    // No new DEEP_SCOUT assignment or DOS transition is inferred here.
    if (group.order == AIGroupOrder::DEEP_SCOUT)
        return AIAlliancePlanningPosition(GetUnit(group.target_unit_id));

    if (group.order == AIGroupOrder::RANDOM_MOVE)
    {
        MapXY center = GetAIGroupCenter(group);
        if (!group.target_pos.IsSelected() || (center.IsSelected() && center.Distance(group.target_pos) < 2.0))
        {
            // Legacy order 1 chooses its own exploratory destination.  Do not
            // reuse the DTA counter-attack-position layer as patrol waypoints.
            if (x_size > 2 && y_size > 2)
                group.target_pos = MapXY(1 + rand() % (x_size - 2), 1 + rand() % (y_size - 2));
        }
        return group.target_pos;
    }

    return MapXY();
}

MapUnit* SpellMap::SelectGroupAttackTarget(MapUnit* enemy, const AITacticalGroup& group)
{
    if (!enemy || enemy->GetFireCount() <= 0)
        return nullptr;

    unit_view->CalcAttackRange(enemy, true);
    MapUnit* preferred = GetUnit(group.target_unit_id);
    auto attackable = [&](MapUnit* target) -> bool
    {
        if (!target || target->is_enemy || target->isDead() || !target->unit ||
            !IsTacticalMovementTile(target->coor))
            return false;
        const int pos = ConvXY(target->coor);
        if (pos < 0 || pos >= (int)enemy->attack_map.size() || !enemy->attack_map[pos])
            return false;
        if (!enemy->unit->canAttack(target->unit))
            return false;
        if (enemy->unit->isIndirectFire() && target->unit->isLand() && enemy->coor.Distance(target->coor) <= 2)
            return false;

        // EN DOS 0xc0cd2..0xc0ce0 and 0xcab65..0xcab82 check
        // the short company knowledge byte for OS target selection.
        // Long-term position memory alone is not firing knowledge.
        if (AIAllianceRecentlyKnown(target->id))
            return true;
        // An event or terrain change can reveal a company after the
        // phase snapshot. Accept actual side-wide sight, including radar,
        // not an artificial personal-LOS restriction for artillery.
        for (auto* observer : units)
            if (observer && observer->is_enemy && !observer->isDead() &&
                observer->unit && IsTacticalMovementTile(observer->coor) &&
                unit_view->HasDirectSight(observer, target->coor))
            {
                ObserveAIAllianceContact(target);
                return true;
            }
        return false;
    };

    // Retail direct-fire selection 0xC425E..0xC4292 uses the COMPLETE
    // 0xCA2C1 -> 0xCA507 evaluator. Keep the existing group assignment
    // and legal/known target gates; this is shot selection, not global
    // movement allocation or a rewrite of 0xCB843 group strength.
    auto target_score = [&](MapUnit* target) -> int
    {
        namespace retail = spellcross_tactical::retail_target;
        retail::EffectInput effect;
        effect.attack = enemy->GetAttack(target);
        effect.defence = target->GetDefence(); // base effective defence, no dig bonus
        effect.disabled = enemy->paralyze_turns > 0 || enemy->freeze_turns > 0;
        effect.ap_draining = enemy->unit->stealsActionPoints();
        // Retail subtracts pending stolen AP from max AP here (0x43E534).
        // SR does not track that separate next-phase debt yet. Do not
        // mistake current spent AP (especially healing) for stolen AP.
        effect.target_next_ap = target->GetMaxAP();
        effect.target_ap_per_shot = target->GetAPperFire();
        effect.fire_bonus = enemy->unit->hasFireAttack() && target->unit->isFireSensitive();
        if (effect.attack > 0 && !effect.disabled && !effect.ap_draining)
        {
            // 0xAB7C1..0xAB857: one 0..5 roll with the difficulty/side sign.
            if (GetGameDifficulty() == GameDifficulty::HARD)
                effect.difficulty_adjustment = std::rand() % 6;
            else if (GetGameDifficulty() == GameDifficulty::EASY)
                effect.difficulty_adjustment = -(std::rand() % 6);
        }
        const int base_effect = retail::WeaponEffect(effect);
        if (base_effect <= 0)
            return 0;
        retail::TargetInput value;
        value.type = target->unit->type_id;
        value.nominal = target->unit->cnt;
        value.active = target->man;
        value.wounded = target->wounded;
        value.damage = target->damage_remainder;
        value.counterattack = target->GetAttack(enemy);
        value.defence = target->GetDefence();
        value.healing = target->healing;
        // Retail slots 48/49 are reserved for the two SpecUnits; SR IDs
        // can be remapped, so use their semantic type, not arbitrary IDs.
        value.special_slot = target->spec_type == MapUnitType::SpecUnit;
        value.commander = target->is_commander || target->formation_commander_mask != 0;
        return retail::TargetScore(base_effect, value);
    };

    // Preserve a scripted/pinned target when there is no assigned cohort.
    if (group.alliance_target_members.empty() && attackable(preferred) &&
        target_score(preferred) > 0)
        return preferred;

    MapUnit* best = nullptr;
    int best_score = 0;
    auto consider = [&](MapUnit* target) {
        if (!attackable(target))
            return;
        const int score = target_score(target);
        if (spellcross_tactical::retail_target::BetterCandidate(
            score, target->id, best_score, best ? best->id : INT_MAX))
        {
            best_score = score;
            best = target;
        }
    };
    for (int id : group.alliance_target_members)
        consider(GetUnit(id));
    if (best)
        return best;
    // Preserve local retaliation when the assigned cohort cannot be hit.
    for (auto* target : units)
        consider(target);
    return best;
}

bool SpellMap::MoveEnemyToward(MapUnit* enemy, MapXY goal, bool stop_in_attack_range, bool require_shot_this_turn)
{
    if (!enemy || !enemy->unit || !unit_range || !IsTacticalMovementTile(goal) || enemy->action_points <= 0)
        return false;

    const MapUnit* combat_target = nullptr;
    if (stop_in_attack_range)
    {
        const auto* group = FindEnemyAIGroupForUnit(enemy);
        const auto* target = group ? GetUnit(group->target_unit_id) : nullptr;
        if (target && !target->is_enemy && !target->isDead() && target->unit &&
            spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id), target->coor, goal) &&
            enemy->unit->canAttack(target->unit))
            combat_target = target;
        if (!combat_target && group)
            for (int id : group->alliance_target_members)
            {
                auto* member = GetUnit(id);
                if (member && !member->is_enemy && !member->isDead() && member->unit &&
                    spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(member->id), member->coor, goal) &&
                    enemy->unit->canAttack(member->unit))
                {
                    combat_target = member;
                    break;
                }
            }
    }
    // A coordinate from the intelligence ledger may no longer contain
    // a company. Investigate it as a movement objective: do not stop at
    // a fictional weapon envelope, or claim a shot-capable advance.
    if (stop_in_attack_range && !combat_target)
    {
        if (require_shot_this_turn)
            return false;
        stop_in_attack_range = false;
    }
    // A kamikaze attack is legal only directly above its target. The
    // conventional nominal weapon radius is not its stopping condition.
    if (enemy->unit->isActionKamikaze())
    {
        if (require_shot_this_turn)
            return false;
        stop_in_attack_range = false;
    }
    const bool preview_fire = stop_in_attack_range && unit_view && combat_target && enemy->unit->canAttack(combat_target->unit) &&
        enemy->GetMaxFireCount() > 0 && !enemy->unit->isActionKamikaze() &&
        !enemy->radar_up && !enemy->unit->usingTeleportMove();
    if (require_shot_this_turn && !preview_fire)
        return false;

    // Ordinary fire is attempted before movement. If the real FIRE map
    // already permits the shot, stay here even when remaining AP is too
    // low for another shot; moving would needlessly lose entrenchment.
    if (preview_fire && EnemyCanFireFromPosition(enemy, combat_target))
        return false;

    std::unordered_map<int, bool> fire_preview_cache;
    auto firing_tile = [&](MapXY pos) {
        const int index = ConvXY(pos);
        const auto cached = fire_preview_cache.find(index);
        if (cached != fire_preview_cache.end())
            return cached->second;
        const bool result = unit_view->HasFiringLineFrom(enemy, pos, goal);
        fire_preview_cache.emplace(index, result);
        return result;
    };

    auto tile_free = [&](MapXY t) -> bool
    {
        if (!t.IsSelected() || t.x < 0 || t.y < 0 || t.x >= x_size || t.y >= y_size)
            return false;
        int pxy = ConvXY(const_cast<MapXY&>(t));
        for (auto* other = Lunit[pxy]; other; other = other->next)
        {
            if (other == enemy)
                continue;
            if (!other->unit)
                continue;
            if ((enemy->unit->isAir() && other->unit->isAir()) || (!enemy->unit->isAir() && !other->unit->isAir()))
                return false;
        }
        return true;
    };

    // Once the unit reaches its non-combat destination, stop. Otherwise the
    // zero-length path is discarded and the 8 neighboring candidates can
    // force a pointless A->B->A move on successive AI decisions. If the exact
    // goal is occupied, standing on an adjacent tile is the attainable end.
    if (!stop_in_attack_range &&
        (enemy->coor == goal ||
         (!tile_free(goal) && enemy->coor.Distance(goal) <= spellcross_tactical::kAIGroupApproachRadius)))
        return false;

    std::vector<MapXY> destinations;
    destinations.reserve(9);
    if (tile_free(goal))
        destinations.push_back(goal);
    for (int dir = 0; dir < 8; ++dir)
    {
        MapXY t = GetNeighborTile8D(goal, dir);
        if (tile_free(t))
            destinations.push_back(t);
    }

    // The animation scheduler returns to this same company until it is
    // finished. Remember endpoints only for this objective, not for future
    // phases or a changed goal. Revisiting an old endpoint cannot advance
    // an unchanged order and can otherwise drain AP in an A-B-A loop.
    if (ai_advance_unit_id != enemy->id || !ai_advance_goal.IsEqual(goal.x, goal.y) ||
        ai_advance_combat != stop_in_attack_range)
    {
        ai_advance_unit_id = enemy->id;
        ai_advance_goal = goal;
        ai_advance_combat = stop_in_attack_range;
        ai_advance_visited.clear();
    }
    if (!spellcross_tactical::AIHasVisitedAdvance(ai_advance_visited, enemy->coor))
        ai_advance_visited.push_back(enemy->coor);

    MapXY best_advance;
    std::vector<AStarNode> best_path;
    spellcross_tactical::AICombatAdvanceRank best_rank;
    const int fire_range = enemy->GetFireRange();

    auto consider_path = [&](const std::vector<AStarNode>& path) {
        if (path.size() < 2)
            return;
        MapXY advance = enemy->coor;
        int cost = 0;
        int last_step = 0;
        bool firing = false;
        for (int i = 1; i < (int)path.size(); ++i)
        {
            if (path[i].g_cost > enemy->action_points)
                break;
            advance = path[i].pos;
            cost = path[i].g_cost;
            last_step = i;
            if (preview_fire)
            {
                // A nominal range hit is not a firing position if a ridge,
                // forbidden slope or the artillery dead zone blocks it.
                firing = firing_tile(advance);
                if (firing)
                    break;
            }
            else if (stop_in_attack_range && fire_range > 0)
            {
                // Preserve exceptional/unsupported movement and weapon modes.
                const double d = advance.Distance(goal);
                const bool min_ok = !(enemy->unit->isIndirectFire() && d <= 2.0);
                const int heightBonus = fire_range <= 1 ? 0 : (std::max)(0,
                    tiles[ConvXY(advance)].elev - tiles[ConvXY(goal)].elev);
                if (d <= fire_range + heightBonus && min_ok)
                    break;
            }
        }
        if (advance == enemy->coor ||
            spellcross_tactical::AIHasVisitedAdvance(ai_advance_visited, advance))
            return;
        const spellcross_tactical::AICombatAdvanceRank rank{
            firing, firing && enemy->GetFireCount(enemy->action_points - cost) > 0,
            preview_fire ? advance.Distance(goal) : static_cast<double>((int)advance.Distance(goal)), cost};
        if (spellcross_tactical::AIPreferCombatAdvance(rank, best_rank))
        {
            best_rank = rank;
            best_advance = advance;
            best_path.assign(path.begin(), path.begin() + last_step + 1);
        }
    };

    for (auto dest : destinations)
    {
        // Explore past the current turn without exposing temporary AP to the
        // movement-range worker. The path prefix still obeys actual AP above.
        auto path = unit_range->FindPath(enemy, dest, 200000);
        consider_path(path);
    }

    // Approaching the occupied target is not always the right maneuver:
    // artillery inside minimum range must back away, and direct fire may
    // need a lateral position. Probe a bounded set of nearby, potentially
    // legal firing tiles only if the ordinary routes found no firing tile
    // and we are near the target or have no ordinary advance at all.
    if (preview_fire && !best_rank.firing_position &&
        (!best_advance.IsSelected() ||
         spellcross_tactical::AIWithinPotentialFireRange(enemy->coor, goal, fire_range,
             tiles[ConvXY(enemy->coor)].elev, tiles[ConvXY(goal)].elev)))
    {
        struct FireCandidate { MapXY pos; double distance; };
        std::vector<FireCandidate> candidates;
        const int goal_elevation = tiles[ConvXY(goal)].elev;
        const bool indirect = enemy->unit->isIndirectFire();
        for (int y = 0; y < y_size; ++y)
            for (int x = 0; x < x_size; ++x)
            {
                MapXY pos(x, y);
                if (pos == enemy->coor || !IsTacticalMovementTile(pos))
                    continue;
                const auto& tile = tiles[ConvXY(pos)];
                if (!tile.L1 ||
                    ((enemy->unit->fire_flags & SpellUnitRec::FIRE_NOT_SLOPES) && tile.L1->GetSlope() != 'A') ||
                    !spellcross_tactical::AIPositionWithinWeaponRange(pos, goal, fire_range,
                        tile.elev, goal_elevation, indirect) ||
                    !spellcross_tactical::IsMovementTerrainPassable(tile.flags, enemy->unit->isHover(),
                        enemy->unit->isAir(), enemy->unit->isWalk()) || !tile_free(pos))
                    continue;
                candidates.push_back({pos, enemy->coor.Distance(pos)});
            }
        std::stable_sort(candidates.begin(), candidates.end(),
            [](const FireCandidate& a, const FireCandidate& b) { return a.distance < b.distance; });
        // Bound both ray and A* work per company/action. This is a local
        // firing-position recovery, not a replacement for the pathfinder.
        int ray_probes = 0;
        int path_probes = 0;
        for (const auto& candidate : candidates)
        {
            if (++ray_probes > 48 || path_probes >= 12)
                break;
            if (!firing_tile(candidate.pos))
                continue;
            ++path_probes;
            const auto path = unit_range->FindPath(enemy, candidate.pos, enemy->action_points);
            if (!path.empty())
                consider_path(path);
        }
    }

    // If every exact approach failed, use the existing best-effort search
    // once. Only accept an objective whose full reachable endpoint improves
    // the distance; the affordable prefix may legitimately head around a wall.
    // No such fallback for a shot-required shared advance or special weapons.
    if (!best_advance.IsSelected() && !require_shot_this_turn &&
        (!stop_in_attack_range || preview_fire))
    {
        const auto path = unit_range->FindPathToward(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
        if (path.size() > 1 && path.back().pos.Distance(goal) < enemy->coor.Distance(goal))
            consider_path(path);
    }

    if (require_shot_this_turn && !best_rank.shot_this_turn)
        return false;
    if (!best_advance.IsSelected() || !StartMoveOnPreparedPath(enemy, best_path))
        return false;
    // Record a scheduled endpoint too: a script/occupancy interruption must
    // not cause repeated scheduling to the same blocked endpoint this phase.
    ai_advance_visited.push_back(best_advance);
    return true;
}

bool SpellMap::MoveEnemyToRefuge(MapUnit* enemy, MapXY goal, int movement_ap_limit)
{
    if (!enemy || !goal.IsSelected() || enemy->action_points <= 0 || movement_ap_limit == 0)
        return false;

    // Use the same destination radius as the planner, even when the leader
    // occupies the tile or the route initially leads away from that tile.
    auto path = unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    std::size_t end = 1;
    for (size_t i = 1; i < path.size() && path[i].g_cost <= enemy->action_points; ++i)
    {
        if (movement_ap_limit >= 0 && path[i].g_cost > movement_ap_limit)
            break;
        end = i + 1;
    }
    if (end < 2)
        return false;
    path.resize(end);
    return StartMoveOnPreparedPath(enemy, path);
}

// Use the very route that passed the zero-exposure search, not an ordinary
// shortest path to its endpoint. Rebuild the footprint at each scheduling
// decision: Alliance losses, terrain changes and scripted movement may have
// changed it since planning. No live AP is overwritten.
bool SpellMap::MoveEnemyToSafeRefuge(MapUnit* enemy, MapXY goal)
{
    if (!enemy || !unit_range || !IsTacticalMovementTile(goal) ||
        enemy->action_points <= 0 ||
        spellcross_tactical::HasReachedAIGroupApproach(enemy->coor, goal))
        return false;

    const auto threat = BuildEnemyRetreatThreat();
    auto path = unit_range->FindSafePathToNeighbor(enemy, goal,
        spellcross_tactical::kAIRetreatRouteBudget, threat);
    std::size_t end = 1;
    while (end < path.size() && path[end].g_cost <= enemy->action_points)
        ++end;
    if (end < 2)
        return false;
    path.resize(end);
    return StartMoveOnPreparedPath(enemy, path);
}

// Test the nominal current firing position without consuming AP.
bool SpellMap::EnemyCanFireFromPosition(MapUnit* enemy, const MapUnit* target)
{
    if (!unit_view || !enemy || !enemy->unit || !target || !target->unit ||
        enemy->isDead() || target->isDead() || target->is_enemy ||
        !enemy->unit->canAttack(target->unit) ||
        enemy->GetMaxFireCount() <= 0 || !CanUnitFireFromTerrain(enemy) ||
        !IsTacticalMovementTile(enemy->coor) || !IsTacticalMovementTile(target->coor) ||
        !spellcross_tactical::AIIsKnownFiringObjective(AIAllianceRecentlyKnown(target->id),
            target->coor, AIAlliancePlanningPosition(target)))
        return false;
    unit_view->CalcAttackRange(enemy, true);
    const auto index = static_cast<std::size_t>(target->coor.y) * x_size + target->coor.x;
    return index < enemy->attack_map.size() && enemy->attack_map[index] != 0;
}

// Prepare shared references once per phase/order for normal ground
// JOIN and 10/11/14. Preserve RETREAT and ordinary 2/3 attack policies.
void SpellMap::PrepareEnemyGroupWaypoints(AITacticalGroup& group, MapXY goal)
{
    if (group.phase_waypoints_prepared)
    {
        // An empty objective marks the deliberate flight-form disable.
        if (!group.phase_waypoint_objective.IsSelected())
            return;
        const bool same_goal = group.phase_waypoint_objective.IsEqual(goal.x, goal.y);
        if (same_goal && (group.phase_leader_goal.IsSelected() ||
            group.phase_waypoint_revision == group.phase_motion_revision))
            return;
    }
    group.phase_waypoints_prepared = true;
    group.phase_waypoint_objective = goal;
    group.phase_waypoint_revision = group.phase_motion_revision;
    group.phase_leader_goal.Clear();
    group.phase_follower_goal.Clear();
    if (!unit_range || group.unit_ids.size() < 2 || group.speed <= 0 ||
        !IsTacticalMovementTile(goal) || !UsesRoutedAIJoin(group))
        return;
    const bool joining = group.order == AIGroupOrder::JOIN;
    if (!spellcross_tactical::AIOrderUsesSharedWaypoints(static_cast<unsigned>(group.order)))
        return;
    const bool combat = spellcross_tactical::AIOrderUsesAttackWaypoints(static_cast<unsigned>(group.order));
    auto* leader = GetUnit(group.leader_unit_id);
    if (!leader || leader->isDead())
        return;

    auto path = (joining || combat)
        ? unit_range->FindPathToNeighbor(leader, goal, spellcross_tactical::kAIRetreatRouteBudget)
        : unit_range->FindPath(leader, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.empty() && !joining && !combat)
        path = unit_range->FindPathToNeighbor(leader, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.size() < 2)
        return;
    const auto indices = spellcross_tactical::AISelectGroupWaypoints(
        path.size(), group.speed, joining);
    group.phase_leader_goal = path[indices.leader].pos;
    group.phase_follower_goal = path[indices.followers].pos;
}

bool SpellMap::MoveEnemyGroupFollower(MapUnit* enemy, const AITacticalGroup& group, MapXY goal)
{
    const bool joining = group.order == AIGroupOrder::JOIN;
    const bool combat = spellcross_tactical::AIOrderUsesAttackWaypoints(static_cast<unsigned>(group.order));
    const auto* leader = GetUnit(group.leader_unit_id);
    if (!unit_range || !leader || leader->isDead() ||
        !IsTacticalMovementTile(leader->coor) ||
        !group.phase_follower_goal.IsSelected())
    {
        // Invalid/blocked preparation must not strand the group.
        return joining ? MoveEnemyToRefuge(enemy, goal) : MoveEnemyToward(enemy, goal, combat);
    }

    auto path = (joining || combat)
        ? unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget)
        : unit_range->FindPath(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.empty() && !joining && !combat)
        path = unit_range->FindPathToNeighbor(enemy, goal, spellcross_tactical::kAIRetreatRouteBudget);
    if (path.size() == 1)
        return false; // already at the attainable objective

    // DOS 0xbf811..0xbf887 / 0xc3940..0xc39b9: use a reachable
    // path tile near the leader's live position, otherwise the shared
    // farther reference tile. All path costs and AP are still real.
    const int index = spellcross_tactical::AISelectFollowerAdvance(path, leader->coor,
        enemy->action_points, joining,
        [](const AStarNode& step) { return step.pos; },
        [](const AStarNode& step) { return step.g_cost; });
    if (index >= 0)
    {
        if (index == 0)
            return false; // holding inside the recovered radius is intentional
        path.resize(static_cast<std::size_t>(index) + 1);
        return StartMoveOnPreparedPath(enemy, path);
    }

    // If separated from the leader, first try to close the actual gap
    // rather than blindly chase a farther precomputed waypoint. A blocked
    // rendezvous still falls back to the original shared reference.
    if (spellcross_tactical::AIGroupTileDistance(enemy->coor, leader->coor) >= (joining ? 6 : 5) &&
        MoveEnemyToRefuge(enemy, leader->coor))
        return true;
    return MoveEnemyToRefuge(enemy, group.phase_follower_goal);
}

bool SpellMap::MoveEnemyRandomly(MapUnit* enemy, const AITacticalGroup& group)
{
    (void)group;
    if (!enemy || enemy->action_points <= 0)
        return false;
    std::vector<MapXY> candidates;
    for (int dir = 0; dir < 8; ++dir)
    {
        MapXY t = GetNeighborTile8D(enemy->coor, dir);
        if (t.IsSelected())
            candidates.push_back(t);
    }
    while (!candidates.empty())
    {
        size_t idx = (size_t)(rand() % candidates.size());
        MapXY t = candidates[idx];
        candidates.erase(candidates.begin() + idx);
        if (StartMove_NoRangeCheck(enemy, t))
            return true;
    }
    return false;
}
