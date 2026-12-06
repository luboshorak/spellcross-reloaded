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

// Verify tactical/strategic save chapter recovery without retail game data.
#include "../source/portable_level_def_path.h"
#include <cassert>

int main()
{
    using namespace spellcross_save;
    assert(CanonicalLevelDefName(R"(C:\Games\Spellcross Reloaded v0.9.6.7 ENG\temp\COMMON\LEVEL_03.DEF)") == "LEVEL_03.DEF");
    assert(CanonicalLevelDefName("/mnt/games/temp/COMMON/level_09.def") == "LEVEL_09.DEF");
    assert(CanonicalLevelDefName("C:\\stuff\\LEVEL_03.DEF.bad").empty());
    assert(CanonicalLevelDefName("C:\\stuff\\SECRET.DEF").empty());

    assert(LevelDefFromMissionToken("r0303") == "LEVEL_03.DEF");
    assert(LevelDefFromMissionToken("R0502.MIS") == "LEVEL_05.DEF");
    assert(LevelDefFromMissionToken("M03_04A.DEF") == "LEVEL_03.DEF");
    assert(LevelDefFromMissionToken("/tmp/M11_02.DTA") == "LEVEL_11.DEF");
    assert(LevelDefFromMissionToken("INVALID").empty());

    assert(ExpectedLevelDefName("C:\\A\\LEVEL_03.DEF", "r0303") == "LEVEL_03.DEF");
    assert(ExpectedLevelDefName("", "r0303") == "LEVEL_03.DEF");
    assert(PortableStem("C:\\A\\LEVEL_03.DEF") == "LEVEL_03");
    assert(PortableStem("/tmp/level_03.def") == "LEVEL_03");
}
