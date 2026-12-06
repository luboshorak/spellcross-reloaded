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

"""Regression guard for About / full-release update localization and behavior.

These are source-level tests. A Windows wxWidgets UI smoke build is still required
for checking the actual rendered icon size and theme behavior.
"""
from __future__ import annotations

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
SOURCE = ROOT / "spellcross-remaster-main" / "source"
LOCALES = ROOT / "spellcross-remaster-main" / "locales"


def catalog(language: str) -> dict[str, str]:
    result = {}
    for raw_line in (LOCALES / f"{language}.lang").read_text(encoding="utf-8-sig").splitlines():
        line = raw_line.strip()
        if not line or line.startswith(("#", ";")) or "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.strip()
        if key in result:
            raise AssertionError(f"duplicate {language} key: {key}")
        result[key] = value
    return result


class AboutUpdateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.about = (SOURCE / "forms" / "form_about.cpp").read_text(encoding="utf-8")
        cls.main = (SOURCE / "main.cpp").read_text(encoding="utf-8")
        cls.cs = catalog("cs")
        cls.en = catalog("en")

    def test_every_about_and_startup_update_label_has_both_translations(self):
        on_init = self.main.split("bool MyApp::OnInit()", 1)[1]
        update = on_init.split("// Check GitHub on startup once retail CZ/EN language has been detected.", 1)[1].split("#endif", 1)[0]
        keys = set(re.findall(r'\bTr\(\s*"([^"]+)"', self.about + "\n" + update))
        self.assertGreaterEqual(len(keys), 35)
        for language, translations in (("cs", self.cs), ("en", self.en)):
            self.assertFalse(keys - translations.keys(), f"missing {language}: {keys - translations.keys()}")
            for key in keys:
                self.assertTrue(translations[key], f"empty {language} key: {key}")

    def test_czech_and_english_are_distinct(self):
        for key in ("about.title", "about.subtitle", "about.description",
                    "updates.install", "updates.confirm", "updates.startup_question"):
            self.assertNotEqual(self.cs[key], self.en[key], key)

    def test_header_uses_large_resource_icon_and_restores_text_backgrounds(self):
        self.assertIn('wxIcon icon("IDI_ICON2", wxBITMAP_TYPE_ICO_RESOURCE, logoPixels, logoPixels)', self.about)
        self.assertIn("const int logoPixels = FromDIP(64);", self.about)
        apply_theme = self.about.index("spellcross_strategic_ui::Apply(this);")
        restore = self.about.index("for (wxStaticText* headerText : {appName, subtitle, version})")
        self.assertLess(apply_theme, restore)
        self.assertIn("headerText->SetBackgroundColour(spellcross_menu::Highlight());", self.about)

    def test_startup_uses_detected_retail_edition(self):
        on_init = self.main.split("bool MyApp::OnInit()", 1)[1]
        locale = on_init.index("spellcross_ui_locale::SetLanguageFromEdition(")
        offer = on_init.index("// Check GitHub on startup once retail CZ/EN language has been detected.")
        self.assertLess(locale, offer)
        self.assertIn('Tr("updates.startup_question"', on_init)
        self.assertIn('Tr("updates.later"', on_init)
        self.assertNotIn('SetYesNoLabels("Install patch"', self.about)

    def test_full_download_replaces_patch_client(self):
        updater = (SOURCE / "release_update.h").read_text(encoding="utf-8")
        installer = (ROOT / "packaging" / "Publish-Release.ps1").read_text(encoding="utf-8")
        packager = (ROOT / "packaging" / "Build-CombinedRelease.ps1").read_text(encoding="utf-8")

        self.assertIn("FetchLatestReleaseTag", updater)
        self.assertIn("DownloadAndLaunchFullRelease", updater)
        self.assertIn('L"github.com"', updater)
        self.assertIn("WinHttpReadData", updater)
        self.assertIn("wxProgressDialog progress(", updater)
        self.assertIn("wxPD_CAN_ABORT", updater)
        self.assertIn("ShellExecuteW(", updater)
        self.assertIn("receivedTotal != expected", updater)
        self.assertIn("mz[0] != 'M' || mz[1] != 'Z'", updater)
        self.assertNotIn("StartPatchInstaller", updater)
        self.assertNotIn("IsPatchClientInstalled", updater)
        self.assertNotIn("Install-Patch.ps1", packager)
        self.assertNotIn("New-Patch.ps1", packager)
        self.assertNotIn("patch-manifest", installer)
        self.assertIn("Full SFX installer missing", installer)

    def test_startup_suppression_does_not_disable_manual_update(self):
        self.assertIn('ini.GetBoolValue("STATE", "suppress_update_prompt", false)', self.main)
        self.assertIn('ini.SetBoolValue("STATE", "suppress_update_prompt", true)', self.main)
        self.assertIn("wxRichMessageDialog offer", self.main)
        self.assertIn("offer.ShowCheckBox(", self.main)
        self.assertIn("offer.IsCheckBoxChecked()", self.main)
        self.assertIn("DownloadAndLaunchFullRelease(", self.main)
        self.assertIn("void FormAbout::OnDownloadUpdate", self.about)
        self.assertIn("DownloadAndLaunchFullRelease(", self.about)
        self.assertNotIn("m_downloadUpdate->Disable()", self.about)
        for language in (self.cs, self.en):
            for key in ("updates.dont_ask", "updates.download_title",
                        "updates.downloading", "updates.install"):
                self.assertIn(key, language)


if __name__ == "__main__":
    unittest.main()
