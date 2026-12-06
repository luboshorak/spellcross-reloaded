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

#pragma once

// Retail English/Czech JEDNOTKY.DEF uses the same type IDs. The genuine
// Alliance strategic roster lives in [0, 36]. Higher IDs are Other Side,
// scripted/scenario-only actors and temporary tactical transformations.
//
// Three Allied transform pairs confirmed from original special-action data:
//   7  <-> 8:  Mobile Infantry, ground <-> flying
//   17 <-> 73: Destructor, mobile <-> fortified
//   35 <-> 36: UDES, turret hidden <-> turret deployed
//
// Offer only the normal purchased configurations (7, 17, 36).
// Types 8 and 35 must still exist in JEDNOTKY.DEF for battle transformations.
// Type 73, although it has the same category and buy-id as 17 in units.json,
// is within the original scenario-only range 37..86 and must never enter
// the purchase/re-arm lists. Enemy Magotar 47 <-> 48 is also excluded.
//
// Radars 30 (Radar 1R) and 31 (Radar 2R) are distinct strategic models,
// not a tactical transformation pair. Both independently toggle radar_up
// via special action 1; their original detection radii are 11 and 14.
//
// Original 37..86 are excluded, but future mod-added types above 86 are
// deliberately left to the existing research, price and faction gates.
//
// Do not apply this rule to tactical loading, saves, mission events, or the
// unit definition database: both forms are needed in those contexts.
namespace spellcross_strategy
{
    inline bool IsStrategicPurchasableUnitType(int unitId)
    {
        return unitId >= 0 && unitId != 8 && unitId != 35 &&
            (unitId < 37 || unitId > 86);
    }
}
