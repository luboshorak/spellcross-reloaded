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

enum class SpellLang { ENG, CZE, POL, ITA };

// The 206/207-byte unit-record layout is not a retail language identifier.
// Preserve the established CZ/ENG decision for those editions and mixed data.
// Localized-only archives are identified by their original language resources.
// Keep established precedence if multiple retail languages are present.
inline SpellLang SelectSpellLanguage(bool englishLayout, bool hasCzech,
    bool hasEnglish, bool hasPolish, bool hasItalian = false)
{
    if (hasPolish && !hasCzech && !hasEnglish)
        return SpellLang::POL;
    if (hasItalian && !hasCzech && !hasEnglish && !hasPolish)
        return SpellLang::ITA;
    return englishLayout ? SpellLang::ENG : SpellLang::CZE;
}

inline const char* SpellLanguageExtension(SpellLang language)
{
    switch (language)
    {
    case SpellLang::ITA: return ".IT";
    case SpellLang::POL: return ".PL";
    case SpellLang::ENG: return ".ENG";
    default: return ".CZ";
    }
}

inline const char* SpellMainFontResource(SpellLang language)
{
    if (language == SpellLang::ITA) return "FONT_IT.FNT";
    return language == SpellLang::POL ? "FONT_PL.FNT" : "FONT_001.FNT";
}

