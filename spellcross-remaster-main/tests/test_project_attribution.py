# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Attribution and redistribution safeguards."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "spellcross-remaster-main/source"
LICENSE = (ROOT / "LICENSE").read_text(encoding="utf-8")
TEMPLATE = (ROOT / "docs/legal/LICENSES/CPAL-1.0.txt").read_text(encoding="utf-8")
ATTRIBUTION = (SOURCE / "project_attribution.h").read_text(encoding="utf-8")
ABOUT = (SOURCE / "forms/form_about.cpp").read_text(encoding="utf-8")

class AttributionTest(unittest.TestCase):
    def test_cpal_body_is_unmodified_and_exhibit_b_populated(self):
        self.assertEqual(LICENSE.split("EXHIBIT A.", 1)[0], TEMPLATE.split("EXHIBIT A.", 1)[0])
        phrase = re.search(r"Attribution Phrase \(not exceeding 10 words\): (.+)", LICENSE).group(1)
        self.assertLessEqual(len(phrase.split()), 10)
        for value in ("Luboš Horák", "Stanislav Mašláň"):
            self.assertIn(value, phrase)
        self.assertIn(phrase, ATTRIBUTION)
        self.assertIn("Attribution Copyright Notice: Copyright (c) 2026 Luboš Horák", LICENSE)
        self.assertIn("Display of Attribution Information is required in Larger Works", LICENSE)
        self.assertIn("https://github.com/luboshorak/spellcross-reloaded", LICENSE)

    def test_legal_documents_are_organized(self):
        for name in ("AUTHORS.md", "NOTICE.md", "LICENSING.md", "THIRD_PARTY_NOTICES.md", "CHANGES.md"):
            self.assertTrue((ROOT / "docs/legal" / name).is_file(), name)
            self.assertFalse((ROOT / name).exists(), name)
        self.assertTrue((ROOT / ".github/CONTRIBUTING.md").is_file())
        self.assertFalse((ROOT / "CONTRIBUTING.md").exists())
        self.assertFalse((ROOT / "LICENSES").exists())

    def test_about_uses_attribution_and_library_notices(self):
        for name in ("Copyright", "Phrase", "Url", "License"):
            self.assertIn("spellcross_attribution::" + name, ABOUT)
        self.assertIn("libsmacker", ABOUT)
        self.assertIn("XMIDI", ABOUT)
        self.assertIn("SPDX-License-Identifier: CPAL-1.0", ATTRIBUTION)

    def test_legacy_mit_and_lgpl_notices_are_preserved(self):
        self.assertEqual((ROOT / "docs/legal/LICENSES/MIT-Maslan.txt").read_bytes(),
                         (ROOT / "spellcross-remaster-main/LICENSE").read_bytes())
        self.assertIn("MIT License", (ROOT / "docs/legal/LICENSES/MIT-legacy.txt").read_text())
        self.assertIn("GNU LIBRARY GENERAL PUBLIC LICENSE", (ROOT / "docs/legal/LICENSES/LGPL-2.0.txt").read_text())
        for script in ("Build-CombinedRelease.ps1", "Build-UniversalNoRelease.ps1"):
            self.assertIn("Add-DistributionLicenses.ps1", (ROOT / "packaging" / script).read_text(encoding="utf-8-sig"))
        helper = (ROOT / "packaging/Add-DistributionLicenses.ps1").read_text()
        for value in ("xmidi-lgpl-2.0.txt", "libsmacker-lgpl-2.1.txt",
                      "NOTICE.md", "LICENSES", "source-and-relinking.txt"):
            self.assertIn(value, helper)

    def test_source_is_available_from_github_without_custom_archive(self):
        helper = (ROOT / "packaging/Add-DistributionLicenses.ps1").read_text()
        for value in ("releases/tag/$ReleaseTag", "tree/$gameCommit",
                      "spellcross-reloaded-editor/archive/$editorCommit.zip"):
            self.assertIn(value, helper)
        for value in ("Compress-Archive", "Copy-CodeTree", "SourceArchive", "SOURCE-CODE.zip"):
            self.assertNotIn(value, helper)
        for script in ("Build-CombinedRelease.ps1", "Build-UniversalNoRelease.ps1",
                       "Publish-Release.ps1"):
            contents = (ROOT / "packaging" / script).read_text(encoding="utf-8-sig")
            self.assertNotIn("_source.zip", contents)
            self.assertNotIn("-SourceArchive", contents)
        notice = (ROOT / "packaging/SOURCE-AND-RELINKING.txt").read_text()
        self.assertIn("Source code (zip)", notice)
        self.assertIn("git submodule update --init --recursive", notice)
        for path in ("third_party/libsmacker/smacker.c",
                     "spellcross-remaster-main/source/cxxmidi/guts/cvt_xmi2mid.hpp"):
            self.assertTrue((ROOT / path).is_file(), path)

    def test_source_headers_identify_reload_and_keep_inherited_notices(self):
        # The inherited list was established against the original editor source.
        # Add future verified imports here, not to unrelated project-only files.
        mixed = {
            "LZ_spell.cpp",
            "LZ_spell.h",
            "forms/form_loader.cpp",
            "forms/form_map_options.cpp",
            "forms/form_map_options.h",
            "forms/form_map_units_list.cpp",
            "forms/form_map_units_list.h",
            "forms/form_message_box.cpp",
            "forms/form_message_box.h",
            "forms/form_minimap.cpp",
            "forms/form_minimap.h",
            "forms/form_unit_options.cpp",
            "forms/form_unit_options.h",
            "forms/form_video_box.cpp",
            "forms/form_video_box.h",
            "forms/fs_archive.cpp",
            "fs_archive.cpp",
            "fs_archive.h",
            "fsu_archive.cpp",
            "fsu_archive.h",
            "main.cpp",
            "application/main_deployment.cpp",
            "application/main_startup.cpp",
            "application/main_tactical_panels.cpp",
            "application/main_tactical_input.cpp",
            "application/main_tactical_canvas.cpp",
            "application/main_mission_flow.cpp",
            "application/main_save_context.cpp",
            "application/main_tutorial.cpp",
            "main.h",
            "map.cpp",
            "tactical/map_selection.cpp",
            "tactical/map_move_range.cpp",
            "tactical/map_view_range.cpp",
            "tactical/map_reaction_fire.cpp",
            "tactical/map_ai_groups.cpp",
            "tactical/map_render.cpp",
            "tactical/map_editor.cpp",
            "tactical/map_terrain_edit.cpp",
            "tactical/map_hud.cpp",
            "tactical/map_save.cpp",
            "tactical/map_ai_turn.cpp",
            "tactical/map_tick.cpp",
            "tactical/map_combat.cpp",
            "tactical/map_io.cpp",
            "tactical/map_mission.cpp",
            "map.h",
            "map_types.h",
            "other.cpp",
            "other.h",
            "riff_loader.cpp",
            "spell_filter.cpp",
            "spell_filter.h",
            "spell_font.cpp",
            "spell_font.h",
            "spell_graphics.cpp",
            "spell_graphics.h",
            "spell_hud_buttons.cpp",
            "spell_hud_buttons.h",
            "spell_map_event.cpp",
            "spell_map_event.h",
            "spell_midi.cpp",
            "spell_midi.h",
            "spell_sound.cpp",
            "spell_sound.h",
            "spell_texts.cpp",
            "spell_texts.h",
            "spell_units.cpp",
            "spell_units.h",
            "spell_video.cpp",
            "spell_video.h",
            "spellcross.cpp",
            "spellcross.h",
            "sprites.cpp",
            "sprites.h",
            "wx_other.h",
        }
        exempt = {
            "RtAudio.cpp", "RtAudio.h", "SimpleIni.h",
            "forms/form_midi.cpp", "forms/form_midi.h",
            "resource.h", "resources.rc", "riff_loader.h",
        }
        base = SOURCE.parent
        for directory in (SOURCE, base / "tests", base / "tools"):
            for path in directory.rglob("*"):
                if not path.is_file() or path.suffix not in {".cpp", ".h", ".hpp", ".c", ".rc", ".py"}:
                    continue
                rel = path.relative_to(SOURCE).as_posix() if directory == SOURCE else None
                if rel in exempt or (rel is not None and rel.startswith("cxxmidi/")):
                    continue
                content = path.read_text(encoding="utf-8-sig")
                pattern = (r"\A(?:[ \t]*(?:#[^\n]*)?\n)*" if path.suffix == ".py"
                           else r"\A(?:[ \t]*\n|[ \t]*//[^\n]*\n|[ \t]*/\*[\s\S]*?\*/[ \t]*(?:\n|$))*")
                notice = re.match(pattern, content).group(0)
                with self.subTest(path=path.relative_to(ROOT).as_posix()):
                    self.assertIn("SPDX-License-Identifier: CPAL-1.0", notice)
                    self.assertIn("Luboš Horák", notice)
                    self.assertNotIn("This code is part of Spellcross Map Editor project.", notice)
                    if rel in mixed:
                        self.assertIn("Stanislav Maslan", notice)
                        self.assertLess(notice.index("Spellcross Reloaded"), notice.index("Stanislav Maslan"))
                        self.assertIn("MIT", notice)
                    else:
                        self.assertNotRegex(notice, r"Stanislav\s+Ma(?:s|š)l[aá][nň]")
        self.assertTrue(all((SOURCE / name).is_file() for name in mixed))

if __name__ == "__main__":
    unittest.main()
