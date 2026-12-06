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

#include "level.h"
#include "spell_units.h"
#include "other.h"
#include <wx/string.h>

namespace spellcross_company
{
    // Original DEF/tactical names are CP895; strategic JSON/UI names are UTF-8.
    inline std::string OriginalNameToUtf8(const std::string& value)
    {
        const wxScopedCharBuffer utf8 = wxString(char2wstringCP895(value.c_str())).ToUTF8();
        return utf8 ? std::string(utf8.data()) : std::string();
    }

    inline std::string NormalizeStoredName(const std::string& value)
    {
        // Older saves accidentally wrote raw CP895 into custom_name. Repair
        // those names once, preserving valid UTF-8 player/imported names.
        return value.empty() || !wxString::FromUTF8(value).empty()
            ? value : OriginalNameToUtf8(value);
    }

    inline std::string TacticalName(const std::string& utf8Name)
    {
        return wstring2stringCP895(wxString::FromUTF8(NormalizeStoredName(utf8Name)).ToStdWstring());
    }

    inline void ApplyTacticalIdentity(MapUnit& unit, const LevelData::PlayerUnitAdd& company)
    {
        // VoluntUnit lasts for the strategic chapter. MissionUnit is reserved
        // for helpers that must disappear after this single tactical mission.
        unit.spec_type = company.temporary ? MapUnitType::VoluntUnit : MapUnitType::NormalUnit;
        unit.name = company.extra == "-" ? std::string() : company.extra;
    }
}
