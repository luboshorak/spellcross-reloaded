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

#ifndef SPELLCROSS_APP_VERSION_H
#define SPELLCROSS_APP_VERSION_H

#define SPELLCROSS_VERSION_MAJOR 1
#define SPELLCROSS_VERSION_MINOR 0
#define SPELLCROSS_VERSION_PATCH 0
#define SPELLCROSS_VERSION_BUILD 0

// Windows VERSIONINFO must remain numeric. The release label is separate:
// v0.9.5 is the release label; Windows numeric version is 0.9.5.0.
#define SPELLCROSS_VERSION_COMMA 1,0,0,0
#define SPELLCROSS_VERSION_STRING "1.0.0.0"
#define SPELLCROSS_VERSION_WSTRING L"1.0.0.0"
#define SPELLCROSS_RELEASE_LABEL "1.0.0-beta1"
#define SPELLCROSS_RELEASE_TAG "v1.0.0-beta1"

#define SPELLCROSS_PRODUCT_NAME "Spellcross Reloaded"
#define SPELLCROSS_PRODUCT_NAME_W L"Spellcross Reloaded"
#define SPELLCROSS_GITHUB_REPO "luboshorak/spellcross-reloaded"
#define SPELLCROSS_GITHUB_URL "https://github.com/luboshorak/spellcross-reloaded"
#define SPELLCROSS_GITHUB_RELEASES_URL "https://github.com/luboshorak/spellcross-reloaded/releases"

#endif
