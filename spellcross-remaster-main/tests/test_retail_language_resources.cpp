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

#include "../source/spellcross.h"
#include "../source/spell_font.h"
#include "../source/spell_texts.h"
#include "../source/other.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>

static void Check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

static std::map<std::string, std::vector<uint8_t>> ReadArchive(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    Check(bool(file), "Cannot open test archive");
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto u32 = [&](size_t offset) {
        Check(offset + 4 <= bytes.size(), "Truncated archive index");
        uint32_t value;
        std::memcpy(&value, bytes.data() + offset, 4);
        return value;
    };
    const auto count = u32(0);
    Check(count <= (bytes.size() - 4) / 21, "Invalid archive count");
    std::map<std::string, std::vector<uint8_t>> result;
    for (size_t i = 0; i < count; ++i)
    {
        const auto record = 4 + i * 21;
        const char* name = reinterpret_cast<const char*>(bytes.data() + record);
        const auto length = std::find(name, name + 13, '\0') - name;
        const size_t offset = u32(record + 13), size = u32(record + 17);
        Check(offset <= bytes.size() && size <= bytes.size() - offset, "Invalid archive bounds");
        result.emplace(std::string(name, length),
            std::vector<uint8_t>(bytes.begin() + offset, bytes.begin() + offset + size));
    }
    return result;
}

int main(int argc, char** argv)
{
    try
    {
        // Exhaust all resource-presence combinations and both existing DEF layouts.
        for (int english = 0; english < 2; ++english)
            for (int mask = 0; mask < 16; ++mask)
            {
                const auto selected = SelectSpellLanguage(english != 0,
                    (mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0);
                const auto legacy = english ? SpellLang::ENG : SpellLang::CZE;
                const auto expected = (mask & 7) == 4 ? SpellLang::POL :
                    (mask == 8 ? SpellLang::ITA : legacy);
                Check(selected == expected,
                    "CZ/ENG or mixed-archive selection changed");
            }
        Check(std::string(SpellMainFontResource(SpellLang::CZE)) == "FONT_001.FNT", "CZ font changed");
        Check(std::string(SpellMainFontResource(SpellLang::ENG)) == "FONT_001.FNT", "EN font changed");
        Check(std::string(SpellMainFontResource(SpellLang::POL)) == "FONT_PL.FNT", "PL font incorrect");
        Check(std::string(SpellMainFontResource(SpellLang::ITA)) == "FONT_IT.FNT", "IT font incorrect");
        Check(SpellTextRec("English text", SpellLang::ENG).text == L"English text", "EN text regression");
        Check(SpellTextRec("Cesky text", SpellLang::CZE).text == L"Cesky text", "CZ text regression");
        Check(SpellTextRec("\x8C" "ciana", SpellLang::POL).text == L"\u015Aciana", "PL text decoding failed");
        Check(SpellTextRec("unit\xE0, perch\xE9, citt\xE0", SpellLang::ITA).text ==
            L"unit\u00E0, perch\u00E9, citt\u00E0", "IT text decoding failed");
        for (int i = 1; i < argc; ++i)
        {
            auto archive = ReadArchive(argv[i]);
            auto& definitions = archive.at("JEDNOTKY.DEF");
            const auto language = SelectSpellLanguage(definitions.size() % 207 == 0,
                archive.count("UNITS.CZ") != 0, archive.count("UNITS.ENG") != 0,
                archive.count("UNITS.PL") != 0, archive.count("UNITS.IT") != 0);
            const auto resource = SpellMainFontResource(language);
            auto& bytes = archive.at(resource);
            SpellFont font(bytes.data(), static_cast<int>(bytes.size()));
            Check(font.GetHeight() > 0 && font.GetSymbolWidth(L'A') > 0, "Retail font failed to decode");
            Check(archive.count(std::string("UNITS") + SpellLanguageExtension(language)) != 0,
                "Selected unit-name table missing");
            FSarchive fs(std::filesystem::path(argv[i]).wstring(), FSarchive::Options::NO_LOAD);
            for (const auto* group : { "MURY", "MOSTY", "SPECOBJ" })
            {
                const std::string definition = fs.GetFile((std::string(group) + ".DEF").c_str());
                const bool special = std::string(group) == "SPECOBJ";
                SpellClassFile classes(definition, special
                    ? ";\\s*(SOAx[^\\s]+)\\s*-\\s*([^\\n\\r]+)\\r?\\n?([^;]+)"
                    : ";\\s*typ\\s*([\\d]+)\\s*:\\s*([^\\n\\r]+)\\r?\\n?([^;]+)", special ? -1 : 0);
                SpellStringTable names(&fs, group);
                Check(names.list.size() == classes.list.size(), "Object definitions/name count mismatch");
                if (language == SpellLang::ITA && special)
                    Check(names.list.size() == 13 && names.list.front().text == L"Scudo" &&
                        names.list.back().text == L"Palizzata ", "Italian first/last object entry lost");
            }
            std::cout << "PASS: " << argv[i] << " -> " << SpellLanguageExtension(language)
                << ", " << resource << ", decoded font height " << font.GetHeight() << '\n';
        }
        std::cout << "PASS: all 32 edition-selection cases and CZ/ENG/PL/IT text paths.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

