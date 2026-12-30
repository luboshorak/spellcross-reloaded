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

"""Source metadata regression for the current release packaging pipeline."""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = (ROOT / "source/app_version.h").read_text(encoding="utf-8")
RESOURCE = (ROOT / "source/resources.rc").read_text(encoding="utf-8")
IDENTITY = (ROOT / "source/app_identity.h").read_text(encoding="utf-8")
PACKAGER = (ROOT.parent / "packaging/Build-CombinedRelease.ps1").read_text(encoding="utf-8")


def macro(name):
    match = re.search(r'^#define\s+' + re.escape(name) + r'\s+"([^"]+)"\s*$', HEADER, re.M)
    if not match:
        raise AssertionError(f"Missing {name}")
    return match.group(1)


def label_matches_version(label, version):
    match = re.fullmatch(r"([0-9]+\.[0-9]+\.[0-9]+)(?:\.([0-9]+))?(?:-(?:RC|beta)(?:0|[1-9][0-9]*))?", label)
    return bool(match and match[1] + "." + (match[2] or "0") == version)


class ReleaseMetadataTest(unittest.TestCase):
    def test_numeric_windows_resource_matches_header(self):
        # The release version changes frequently; verify that its four numeric
        # components agree across the executable VERSIONINFO and header.
        components = []
        for key in ("MAJOR", "MINOR", "PATCH", "BUILD"):
            match = re.search(
                r"^#define\s+SPELLCROSS_VERSION_" + key + r"\s+(\d+)\s*$",
                HEADER, re.M,
            )
            self.assertIsNotNone(match, f"Missing numeric version component: {key}")
            components.append(int(match.group(1)))
        version = ".".join(map(str, components))
        self.assertEqual(macro("SPELLCROSS_VERSION_STRING"), version)
        self.assertIn(
            "#define SPELLCROSS_VERSION_COMMA " + ",".join(map(str, components)),
            HEADER,
        )
        self.assertEqual(RESOURCE.count('"' + version + '\\0"'), 2)
        self.assertIn("FILEVERSION SPELLCROSS_VERSION_COMMA", RESOURCE)

    def test_release_label_and_tag(self):
        version = macro("SPELLCROSS_VERSION_STRING")
        label = macro("SPELLCROSS_RELEASE_LABEL")
        self.assertTrue(label_matches_version(label, version), (label, version))
        self.assertEqual(macro("SPELLCROSS_RELEASE_TAG"), "v" + label)
        self.assertIn("SPELLCROSS_RELEASE_LABEL", IDENTITY)

    def test_release_label_variants(self):
        for label in ("1.0.0", "1.0.0.0", "1.0.0-beta1", "1.0.0.0-beta1", "1.0.0-RC2"):
            with self.subTest(label=label):
                self.assertTrue(label_matches_version(label, "1.0.0.0"))
        self.assertTrue(label_matches_version("1.0.0.3-RC1", "1.0.0.3"))
        self.assertFalse(label_matches_version("1.0.0-beta1", "1.0.0.3"))
        for label in ("1.0.0-beta", "1.0.0-RC01", "1.0.0.2-beta1", "1.0.0-dev1"):
            with self.subTest(label=label):
                self.assertFalse(label_matches_version(label, "1.0.0.0"))

    def test_packaging_uses_label_but_checks_binary_version(self):
        self.assertIn('$packageVersion', PACKAGER)
        self.assertIn('Spellcross_Reloaded_v$packageVersion.zip', PACKAGER)
        self.assertIn('Spellcross_Reloaded_v$packageVersion.exe', PACKAGER)
        self.assertIn('$builtFileVersion.Trim() -ne $releaseVersion', PACKAGER)
        self.assertIn('$builtProductVersion.Trim() -ne $releaseVersion', PACKAGER)
        self.assertIn('Release tag: $releaseTag', PACKAGER)
    def test_packaging_has_no_converted_movie_dependency(self):
        for name in ("Build-CombinedRelease.ps1", "Build-UniversalNoRelease.ps1", "Release.ps1"):
            script = (ROOT.parent / "packaging" / name).read_text(encoding="utf-8")
            for removed in ("MovieSource", "movie_fallback", "MP4 integrity check", "movieCount"):
                self.assertNotIn(removed, script, name)
        project = (ROOT / "source/spellcross_map_editor.vcxproj").read_text(encoding="utf-8")
        self.assertNotIn("BundledMovieFallbackData", project)
        self.assertNotIn("movie_fallback", project)
        self.assertFalse((ROOT / "data/movie_fallback/MANIFEST.tsv").exists())

    def test_release_notes_present(self):
        notes = ROOT.parent / "packaging/releases/v0.9.5.md"
        self.assertTrue(notes.is_file())


if __name__ == "__main__":
    unittest.main()
