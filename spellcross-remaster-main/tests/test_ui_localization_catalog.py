#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Checks that Reloaded UI catalogs stay complete as the interface grows.

Run from any directory: python spellcross-remaster-main/tests/test_ui_localization_catalog.py
No commercial game files or third-party packages are needed.
"""
from pathlib import Path
import re
import unittest
from source_scope import definition, strategic_sources, main_sources

ROOT = Path(__file__).resolve().parents[1]
LOCALES = ROOT / "locales"
SOURCES = [
    ROOT / "source" / "game_controls.h",
    *main_sources(ROOT / "source"),
    ROOT / "source" / "forms" / "form_about.cpp",
    *strategic_sources(ROOT / "source"),
    ROOT / "source" / "forms" / "form_mmenu.cpp",
]
CALL = re.compile(r'spellcross_ui_locale::Tr\(\s*"([^"]+)"')


def catalog(lang):
    data = {}
    for number, line in enumerate((LOCALES / f"{lang}.lang").read_text(encoding="utf-8-sig").splitlines(), 1):
        if not line.strip() or line.lstrip().startswith(("#", ";")):
            continue
        assert "=" in line, f"{lang}.lang:{number}: missing ="
        key, value = line.split("=", 1)
        key = key.strip()
        assert key, f"{lang}.lang:{number}: empty key"
        assert key not in data, f"{lang}.lang:{number}: duplicate {key}"
        assert value.strip(), f"{lang}.lang:{number}: empty translation {key}"
        data[key] = value
    return data


class LocalizationCatalogTests(unittest.TestCase):
    def test_all_languages_have_identical_nonempty_keys(self):
        en, cs = catalog("en"), catalog("cs")
        self.assertGreaterEqual(len(en), 80)
        self.assertEqual(en.keys(), cs.keys())

    def test_referenced_strings_are_translated(self):
        sources = "\n".join(src.read_text(encoding="utf-8") for src in SOURCES)
        referenced = set(CALL.findall(sources))
        referenced.update(re.findall(r'"(help\.[a-z_.]+)"', sources))
        # Dynamically constructed rank keys are intentionally not literal.
        referenced.update(f"stats.rank.{i}" for i in range(9))
        referenced.update(f"buy.rank.{i}" for i in range(9))
        for lang in ("en", "cs"):
            missing = referenced - catalog(lang).keys()
            self.assertFalse(missing, f"Missing {lang} keys: {sorted(missing)}")

    def test_edition_selection_and_fallback(self):
        app = definition("bool MyApp::OnInit()", main_sources())
        helper = (ROOT / "source" / "spell_ui_locale.h").read_text(encoding="utf-8")
        self.assertIn("spellcross_ui_locale::SetLanguageFromEdition(", app)
        self.assertIn('SetLanguage(englishRetailEdition ? "en" : "cs")', helper)
        self.assertIn("state.english.find(key)", helper)
        self.assertIn("englishFallback", helper)

    def test_about_window_keeps_divac1_beta_test_credit(self):
        source = (ROOT / "source" / "forms" / "form_about.cpp").read_text(encoding="utf-8")
        self.assertIn('Tr("about.special_thanks", "Special thanks")', source)
        self.assertIn('Tr("about.special_thanks_divac1",', source)
        for lang in ("en", "cs"):
            entries = catalog(lang)
            self.assertIn("Divac1", entries["about.special_thanks_divac1"])

    def test_native_buy_screen_uses_translations(self):
        sources = [path.read_text(encoding="utf-8-sig") for path in strategic_sources()]
        for key in (
            "buy.category.infantry",
            "buy.category.tanks",
            "buy.category.artillery",
            "buy.category.transporters",
            "buy.category.radars",
            "buy.category.air_defense",
            "buy.category.other",
            "buy.action.buy",
            "buy.stats.objects",
            "buy.stats.defense",
            "buy.stats.sight",
        ):
            self.assertTrue(any(f'spellcross_ui_locale::Tr("{key}"' in source for source in sources), key)
        self.assertTrue(any("LocalizedOriginalRankAbbrev(m_spellData, commander.rank)" in source
                            for source in sources))
        for source in sources:
            self.assertNotIn('L"Koupit"', source)
            self.assertNotIn(r'L"P\u011Bchota"', source)

    def test_generated_strategy_dialogs_follow_selected_language(self):
        sources = [path.read_text(encoding="utf-8-sig")
                   for path in strategic_sources(ROOT / "source")]
        for key in (
            "strategic.research_without_project.allocated",
            "strategic.research_without_project.lost",
            "strategic.research_without_project.confirm",
            "strategic.research_without_project.title",
            "strategic.unit_change_cancel.message",
            "strategic.unit_change_cancel.title",
            "strategic.research_allocation_caption",
            "strategic.strategic_points",
            "strategic.territory_resource_summary",
            "strategic.owned_resource_summary",
            "strategic.resource_ratio_summary",
            "strategic.launch.no_units",
            "strategic.launch.select_units",
            "strategic.launch.select_commander",
            "strategic.launch.title",
            "strategic.commander_arrived.message",
            "strategic.commander_arrived.title",
        ):
            self.assertTrue(any(f'spellcross_ui_locale::Tr("{key}"' in source
                                for source in sources), key)
        for source in sources:
            self.assertNotIn('L"Máte přidělené body do výzkumu', source)
            self.assertNotIn('L"Zrušit úpravy objednané', source)
            self.assertNotIn('ShowThemedMessage("No units selected for mission.', source)
            self.assertNotIn('ShowThemedMessage(L"Nov\\u00FD d\\u016Fstojn\\u00EDk', source)

    def test_menu_fallbacks_use_real_cpp_tab_escapes(self):
        source = (ROOT / "source" / "main.cpp").read_text(encoding="utf-8")
        menu_lines = [
            line for line in source.splitlines()
            if 'spellcross_ui_locale::Tr("menu.' in line
        ]
        shortcut_keys = {
            "menu.load_custom_map", "menu.main", "menu.load_strategic",
            "menu.save_game", "menu.load_game", "menu.confine_cursor",
            "menu.quick_units",
        }
        actual_keys = {
            line.split('Tr("', 1)[1].split('"', 1)[0]
            for line in menu_lines if r"\t" in line
        }
        self.assertEqual(actual_keys, shortcut_keys)
        self.assertTrue(any(
            'Tr("menu.confine_cursor"' in line and r"\tCtrl+X" in line
            for line in menu_lines
        ))
        self.assertTrue(any(
            'Tr("menu.quick_units"' in line and r"\tCtrl+U" in line
            for line in menu_lines
        ))
        # Double-escaped C++ source would display a literal \t in wx menus.
        self.assertFalse(any(r"\\t" in line for line in menu_lines))
        for lang in ("en", "cs"):
            entries = catalog(lang)
            for key in ("menu.load_custom_map", "menu.main",
                        "menu.load_strategic", "menu.save_game", "menu.load_game"):
                self.assertIn("\t", entries[key])

    def test_catalogs_resolve_from_release_and_development_roots(self):
        helper = (ROOT / "source" / "spell_ui_locale.h").read_text(encoding="utf-8")
        self.assertIn('dir / "locales"', helper)
        self.assertIn('dir / "spellcross-remaster-main" / "locales"', helper)
        self.assertIn("addParents(exe.parent_path())", helper)
        self.assertIn("addParents(cwd)", helper)

    def test_both_native_windows_use_catalogs(self):
        tactical = (ROOT / "source" / "main.cpp").read_text(encoding="utf-8")
        standalone = (ROOT / "source" / "forms" / "form_mmenu.cpp").read_text(encoding="utf-8")
        self.assertIn('spellcross_ui_locale::Tr("menu.file"', tactical)
        self.assertIn('spellcross_ui_locale::Tr("menu.options"', standalone)
        self.assertIn('spellcross_ui_locale::Tr("menu.home.editor"', standalone)
        self.assertIn('spellcross_ui_locale::Tr("menu.home.audio"', standalone)
        self.assertIn('spellcross_ui_locale::Tr("menu.home.screen"', standalone)
        for lang in ("en", "cs"):
            strings = catalog(lang)
            for key in ("menu.home.editor", "menu.home.editor_help",
                        "menu.home.open_editor", "menu.home.audio", "menu.home.screen"):
                self.assertIn(key, strings)
            self.assertIn("\t", strings["menu.home.audio"])
            self.assertIn("\t", strings["menu.home.screen"])

    def test_native_briefing_has_no_invented_caption(self):
        source = (ROOT / "source" / "forms" / "form_level.cpp").read_text(encoding="utf-8")
        self.assertIn("bool showCaption = true", source)
        self.assertIn("if (showCaption)", source)
        # Game-mode original text calls explicitly hide debug captions.
        self.assertEqual(source.count('english ? "Briefing" : "Instrukce", false, false'), 4)
        self.assertEqual(source.count('english ? "Counter-Attack Briefing" : "Instrukce k obraně", false, false'), 4)
        for path in strategic_sources():
            with self.subTest(path=path.name):
                self.assertNotIn('info << (english ? "*** COUNTER-ATTACK', path.read_text(encoding="utf-8-sig"))
        graphics = (ROOT / "source" / "forms" / "strategic" / "level_original_graphics.cpp").read_text(encoding="utf-8")
        self.assertIn('text.Replace("\\r\\n", "\\n");', graphics)
        self.assertIn('text.Replace("\\r", "\\n");', graphics)

    def test_retail_name_origin_is_reported_not_guessed(self):
        loader = (ROOT / "source" / "forms" / "form_loader.cpp").read_text(encoding="utf-8")
        self.assertIn('files.common_fs', loader)
        self.assertIn('files.texts_fs', loader)
        self.assertIn('spell_data->units->IsEnglish()', loader)
        self.assertIn('unit->name', loader)

    def test_imports_cannot_mix_archives_from_previous_editions(self):
        source = (ROOT / "source" / "application" / "main_startup.cpp").read_text(encoding="utf-8")
        # The new edition must be selected as a complete set of sources.
        self.assertIn("for (const auto& fresh : extracted)", source)
        self.assertIn("bool infoImported = false;", source)
        self.assertIn("if (!req.optional && !IsValidSourceFile(imported, req.filename))", source)
        self.assertIn("if (!req.optional && !IsValidSourceFile(candidate, req.filename))", source)
        self.assertNotIn("autoDiscoverFrom(localDataDir);", source)
        self.assertNotIn("autoDiscoverFrom(dataPath);", source)

    def test_imports_are_isolated_and_failed_attempts_are_cleaned(self):
        source = (ROOT / "source" / "application" / "main_startup.cpp").read_text(encoding="utf-8")
        self.assertIn('runtime_root / "game_data" / "imports"', source)
        self.assertIn("fs::create_directory(candidate, dirError)", source)
        self.assertIn("const auto cleanupFailedImport", source)
        self.assertIn("fs::remove_all(localDataDir, cleanupError)", source)
        self.assertRegex(source, r"if \(!extractedOk\)\s*\{\s*cleanupFailedImport\(\);")
        self.assertIn("const fs::path temporaryRoot = runtime_root / \"game_data\";", source)
        self.assertIn("fs::create_directories(temporaryRoot, stagingError)", source)
        self.assertIn("for (const auto& fresh : extracted)", source)

    def test_skipped_optional_audio_cannot_be_rediscovered_from_old_install(self):
        source = (ROOT / "source" / "application" / "main_startup.cpp").read_text(encoding="utf-8")
        self.assertIn('ini.GetBoolValue("FILES", req.skip_key, false)', source)
        self.assertIn('ini.SetValue("FILES", req.key, "");', source)
        self.assertIn('ini.SetBoolValue("FILES", req.skip_key, true, nullptr, true)', source)

    def test_force_edition_selection_with_existing_valid_archives(self):
        source = (ROOT / "source" / "application" / "main_startup.cpp").read_text(encoding="utf-8")
        self.assertIn('wxString(argv[i]) == "--select-game-data"', source)
        self.assertIn("if (missingRequired || forceSourceSelection)", source)
        self.assertIn("runtime_root, executable_dir, forceSourceSelection)", source)

    def test_all_original_language_resources_follow_selected_edition(self):
        engine = (ROOT / "source" / "spellcross.cpp").read_text(encoding="utf-8")
        header = (ROOT / "source" / "spellcross.h").read_text(encoding="utf-8")
        for resource in (
            "BIG_MAP", "BUTTONS", "DISPLAY", "HODNOSTI", "INFOTEXT",
            "MESIACE", "MOSTY", "MURY", "OTHER", "RESEARCH",
            "SELTAB", "SPECOBJ", "UNITS", "UPGRADES",
        ):
            self.assertIn('{"' + resource + '", ', engine)
        self.assertIn("text_language = SelectSpellLanguage(units->IsEnglish(),", engine)
        self.assertIn("SpellLanguageExtension(text_language)", engine)
        for extension in ("CZ", "ENG", "PL", "IT"):
            self.assertIn('common_fs->GetFile("UNITS.' + extension + '")', engine)
        self.assertIn("common_fs->GetFile(filename.c_str(), &data, &size)", engine)
        self.assertIn("ParseOriginalLanguageLines(data, size)", engine)
        self.assertIn("current[first] != ';'", engine)
        self.assertIn("ch == 0x1A", engine)
        self.assertIn("original_language_tables.emplace", engine)
        self.assertIn("std::string GetOriginalText(const char* resource_stem, size_t index) const", header)
        self.assertIn('resource.minimumEntries', engine)

    def test_original_units_are_taken_from_retail_language_resource(self):
        engine = (ROOT / "source" / "spellcross.cpp").read_text(encoding="utf-8")
        loader = (ROOT / "source" / "forms" / "form_loader.cpp").read_text(encoding="utf-8")
        self.assertIn('original_language_tables.find("UNITS")', engine)
        self.assertIn("ApplyOriginalUnitNames(units, nameTable->second)", engine)
        self.assertIn("names.size() != records.size()", engine)
        self.assertIn("names[i].size() >= sizeof(records[i]->name)", engine)
        self.assertIn("std::memcpy(records[i]->name, names[i].data(), names[i].size())", engine)
        self.assertIn('std::string("UNITS") + SpellLanguageExtension(spell_data->GetTextLanguage())', loader)

    def test_original_rank_names_are_full_and_short_pairs(self):
        source = (ROOT / "source" / "forms" / "form_level.cpp").read_text(encoding="utf-8")
        self.assertIn('RetailOriginalText(data, "HODNOSTI", static_cast<size_t>(rank * 2 + 1)', source)
        render = (ROOT / "source" / "forms" / "strategic" / "level_original_render.cpp").read_text(encoding="utf-8")
        self.assertIn('RetailOriginalText(m_spellData, "HODNOSTI",', render)
        self.assertIn("static_cast<size_t>(rank * 2)", render)
        buy = (ROOT / "source" / "forms" / "strategic" / "level_buy.cpp").read_text(encoding="utf-8")
        self.assertIn("return LocalizedOriginalRankAbbrev(m_spellData, rank)", buy)

    def test_research_upgrades_and_objects_do_not_prefer_stale_czech_sources(self):
        engine = (ROOT / "source" / "spellcross.cpp").read_text(encoding="utf-8")
        sources = [path.read_text(encoding="utf-8-sig")
                   for path in strategic_sources(ROOT / "source")]
        for group in ("MURY", "MOSTY", "SPECOBJ"):
            self.assertIn('applyObjectNames("' + group + '"', engine)
        for group in ("RESEARCH", "UPGRADES"):
            self.assertTrue(any(f'GetOriginalText("{group}"' in ui for ui in sources), group)
        for ui in sources:
            self.assertNotIn('for (const char* name : { "RESEARCH.CZ", "RESEARCH.ENG" })', ui)
            self.assertNotIn('for (const char* titleFile : { "UPGRADES.CZ", "UPGRADES.ENG" })', ui)

    def test_original_strategic_screen_uses_retail_labels(self):
        ui = (ROOT / "source" / "forms" / "strategic" / "level_original_render.cpp").read_text(encoding="utf-8")
        for group in ("BIG_MAP", "BUTTONS", "OTHER", "INFOTEXT"):
            self.assertIn('RetailOriginalText(m_spellData, "' + group + '"', ui)

    def test_original_text_is_not_in_ui_catalogs(self):
        # Mission text still comes from TEXTS.FS; catalogs contain only UI keys.
        engine = (ROOT / "source" / "spellcross.cpp").read_text(encoding="utf-8")
        self.assertIn('new SpellTexts(texts_fs, text_language, sounds)', engine)
        for lang in ("en", "cs"):
            keys = catalog(lang)
            self.assertFalse(any(k.startswith(("mission.text.", "texts_fs.")) for k in keys))

    def test_cr_only_original_wrapping_is_not_discarded(self):
        source = (ROOT / "source" / "forms" / "form_level.cpp").read_text(encoding="utf-8")
        self.assertRegex(
            source,
            r"if \(c == '\\r'\)\s*\{\s*s\.push_back\('\\n'\);",
        )


if __name__ == "__main__":
    unittest.main()
