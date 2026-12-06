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

static int MissionCommanderLossCount(const MapUnit* unit)
{
	if (!unit)
		return 0;

	// Strategic hierarchy commanders are carried by a host company. A company
	// may host battalion, regiment and brigade commanders simultaneously, so a
	// boolean is_commander would under-count a destroyed multi-command host.
	// formation_commander_mask keeps those three independent commander slots.
	unsigned int mask = static_cast<unsigned int>(unit->formation_commander_mask) & 0x07u;
	int count = 0;
	while (mask)
	{
		count += static_cast<int>(mask & 1u);
		mask >>= 1u;
	}
	if (count == 0 && unit->is_commander)
		count = 1; // legacy/standalone tactical saves pre-dating the mask
	return count;
}

void SpellMap::RecordMissionLoss(const MapUnit* unit)
{
	if (!unit || !unit->unit || !unit->isDead())
		return;

	if (!unit->is_enemy && unit->unit->type_id == 83)
		m_mission_end_req.campaign_defeat = true;
	QueueCommanderDeathNotification(unit);
	const bool air = unit->unit->isAir() != 0;
	const bool heavy = unit->unit->isArmored() != 0;
	const int commanderLosses = MissionCommanderLossCount(unit);
	if (unit->is_enemy)
	{
		if (air) ++m_mission_losses.enemy_air;
		else if (heavy) ++m_mission_losses.enemy_heavy;
		else ++m_mission_losses.enemy_light;
		// A commander is an additional casualty carried by the company, not a
		// replacement for the company's light/heavy/air loss. BIG_MAP.SAV stores
		// Alliance commander losses as a separate counter for exactly this reason.
		m_mission_losses.enemy_commanders += commanderLosses;
	}
	else
	{
		if (air) ++m_mission_losses.alliance_air;
		else if (heavy) ++m_mission_losses.alliance_heavy;
		else ++m_mission_losses.alliance_light;
		m_mission_losses.alliance_commanders += commanderLosses;
	}
}

SpellMap::MissionLossStats SpellMap::GetMissionLossStats() const
{
	MissionLossStats result = m_mission_losses;

	// A mission may end in the same tick in which a unit reached zero manpower,
	// before the normal cleanup path had a chance to extract it. Include such
	// lingering corpses here. Units already recorded above have been extracted,
	// so this cannot double-count them.
	for (auto* unit : units)
	{
		if (!unit || !unit->unit || !unit->isDead())
			continue;
		const bool air = unit->unit->isAir() != 0;
		const bool heavy = unit->unit->isArmored() != 0;
		const int commanderLosses = MissionCommanderLossCount(unit);
		if (unit->is_enemy)
		{
			if (air) ++result.enemy_air;
			else if (heavy) ++result.enemy_heavy;
			else ++result.enemy_light;
			result.enemy_commanders += commanderLosses;
		}
		else
		{
			if (air) ++result.alliance_air;
			else if (heavy) ++result.alliance_heavy;
			else ++result.alliance_light;
			result.alliance_commanders += commanderLosses;
		}
	}
	return result;
}

bool SpellMap::ConsumeMissionEndRequest(MissionEndRequest& out)
{
	if (!m_mission_end_req.pending)
		return false;
	out = m_mission_end_req;
	m_mission_end_req.pending = false;
	return true;
}

// Retreat is an explicit player-requested mission failure.  Do not route it
// through CheckAndTriggerMissionEnd(): that path is intended for objective/death
// conditions and would show the normal MISSION_FAILED message before returning.
bool SpellMap::RequestRetreatMissionEnd()
{
	if (!isGameMode() || m_mission_end_fired)
		return false;

	m_mission_end_fired = true;
	m_mission_end_shown = true;
	m_mission_end_ack = true;
	m_mission_end_req = MissionEndRequest();
	m_mission_end_req.success = false;
	m_mission_end_req.pending = true;
	return true;
}
