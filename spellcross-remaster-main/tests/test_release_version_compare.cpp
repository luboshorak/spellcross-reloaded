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

#include "../source/release_version_compare.h"
#include <cassert>
using spellcross_release::CompareVersions;

int main()
{
    bool comparable = false;
    assert(CompareVersions("v0.9.2.3", "v0.9.3-RC1", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.3-RC1", "v0.9.3-RC2", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.3-RC2", "v0.9.3", comparable) < 0 && comparable);
    assert(CompareVersions("0.9.3.0", "v0.9.3", comparable) == 0 && comparable);
    assert(CompareVersions("v0.9.3-RC1", "v0.9.3.0", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.3", "v0.9.3-RC1", comparable) > 0 && comparable);
    assert(CompareVersions("v0.9.4-RC1", "v0.9.3", comparable) > 0 && comparable);
    assert(CompareVersions("no-version", "v0.9.3", comparable) == 0 && !comparable);
    assert(CompareVersions("v0.9.3-RC1", "v0.9.4-RC2", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4-RC1", "v0.9.4-RC2", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4-RC2", "v0.9.4", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4-RC2", "v0.9.4.1", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4", "v0.9.4.1", comparable) < 0 && comparable);
    assert(CompareVersions("0.9.4.0", "v0.9.4.1", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4.1", "0.9.4.1", comparable) == 0 && comparable);
    assert(CompareVersions("v0.9.4.1", "v0.9.4.2", comparable) < 0 && comparable);
    assert(CompareVersions("v0.9.4.2", "0.9.4.2", comparable) == 0 && comparable);
    return 0;
}
