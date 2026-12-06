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

#include "../source/menu_video_names.h"
#include <string_view>

using namespace spellcross_menu_video;
static_assert(std::string_view(Intro(true)) == "INTRO.CAN");
static_assert(std::string_view(Credits(true)) == "CREDITS.DPK");
static_assert(std::string_view(Intro(false)) == "INTRO.SMK");
static_assert(std::string_view(Credits(false)) == "CREDITS.SMK");
int main() {}

static_assert(std::string_view(Victory(true)[0]) == "TITAN1.CAN");
static_assert(std::string_view(Victory(true)[1]) == "TITAN2.CAN");
static_assert(std::string_view(Victory(true)[2]) == "S_10.DP2");
static_assert(std::string_view(Victory(true)[3]) == "LOGO.CAN");
static_assert(std::string_view(Victory(true)[4]) == "CREDITS.DPK");
static_assert(std::string_view(Victory(false)[0]) == "TITAN1.SMK");
static_assert(std::string_view(Victory(false)[1]) == "TITAN2.SMK");
static_assert(std::string_view(Victory(false)[2]) == "S_10.DP2");
static_assert(std::string_view(Victory(false)[3]) == "LOGO.SMK");
static_assert(std::string_view(Victory(false)[4]) == "CREDITS.SMK");
static_assert(std::string_view(Defeat()) == "S_OVER.DP2");
