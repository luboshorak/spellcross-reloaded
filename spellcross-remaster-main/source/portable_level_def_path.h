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

// Resolve chapter identity from a save without using the author's installation
// directory. std::filesystem::path does not split Windows backslashes on Linux.
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace spellcross_save
{
    inline std::string PortableFileName(std::string_view source)
    {
        const auto sep = source.find_last_of("/\\");
        return std::string(source.substr(sep == std::string_view::npos ? 0 : sep + 1));
    }

    inline std::string Upper(std::string value)
    {
        for (char& ch : value)
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        return value;
    }

    inline std::string PortableStem(std::string_view path)
    {
        std::string name = PortableFileName(path);
        const auto dot = name.find_last_of('.');
        if (dot != std::string::npos)
            name.resize(dot);
        return Upper(std::move(name));
    }

    inline std::string CanonicalLevelDefName(std::string_view storedPath)
    {
        std::string name = Upper(PortableFileName(storedPath));
        if (name.size() != 12 || name.compare(0, 6, "LEVEL_") != 0 ||
            !std::isdigit(static_cast<unsigned char>(name[6])) ||
            !std::isdigit(static_cast<unsigned char>(name[7])) ||
            name.compare(8, 4, ".DEF") != 0)
            return {};
        return name;
    }

    inline std::string LevelDefFromMissionToken(std::string_view missionPath)
    {
        const std::string token = PortableStem(missionPath);
        // Scripted M03_03/M03_03A and generated R0303 both belong to chapter 03.
        const bool scripted = token.size() >= 6 && token[0] == 'M' && token[3] == '_' &&
            std::isdigit(static_cast<unsigned char>(token[4])) &&
            std::isdigit(static_cast<unsigned char>(token[5]));
        const bool generated = token.size() == 5 && token[0] == 'R' &&
            std::isdigit(static_cast<unsigned char>(token[3])) &&
            std::isdigit(static_cast<unsigned char>(token[4]));
        if ((!scripted && !generated) ||
            !std::isdigit(static_cast<unsigned char>(token[1])) ||
            !std::isdigit(static_cast<unsigned char>(token[2])))
            return {};
        return "LEVEL_" + token.substr(1, 2) + ".DEF";
    }

    inline std::string ExpectedLevelDefName(std::string_view savedPath,
        std::string_view missionToken)
    {
        const std::string savedName = CanonicalLevelDefName(savedPath);
        return !savedName.empty() ? savedName : LevelDefFromMissionToken(missionToken);
    }
}
