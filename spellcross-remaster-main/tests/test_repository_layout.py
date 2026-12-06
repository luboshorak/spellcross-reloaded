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

"""Guard the repository's game-source path and release entry points."""
from pathlib import Path
import subprocess
import json
import hashlib
import unittest

ROOT = Path(__file__).resolve().parents[2]
GAME = "spellcross-remaster-main"
LEGACY = "spellcross-map-" + "edit-main"


class RepositoryLayoutTest(unittest.TestCase):
    def test_game_and_editor_build_projects_exist(self):
        self.assertTrue((ROOT / GAME / "source/spellcross_map_editor.vcxproj").is_file())
        self.assertTrue((ROOT / GAME / "source/spellcross_map_editor.sln").is_file())
        self.assertTrue((ROOT / GAME / "source/project_attribution.h").is_file())
        self.assertTrue((ROOT / GAME / "locales/cs.lang").is_file())
        self.assertTrue((ROOT / GAME / "locales/en.lang").is_file())
        self.assertTrue((ROOT / "third_party/libsmacker/smacker.c").is_file())
        self.assertIn("external/map-editor", (ROOT / ".gitmodules").read_text())
        self.assertIn("path = external/asset-converter", (ROOT / ".gitmodules").read_text())
        self.assertNotIn("path = spellcross-asset-converter", (ROOT / ".gitmodules").read_text())

    def test_no_tracked_legacy_directory_or_stale_text_reference(self):
        # Use tracked paths only: a developer may still have untracked old
        # build artifacts locally after pulling the directory rename.
        files = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
        self.assertFalse([p for p in files if p.startswith(LEGACY + "/")])
        result = subprocess.run(
            ["git", "grep", "-I", "-n", "-i", "-F", LEGACY, "--"],
            cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        self.assertIn(result.returncode, (0, 1), result.stderr)
        unexpected = []
        for line in result.stdout.splitlines():
            if line.startswith("docs/archive/README.md:") and "The original paths were under" in line:
                continue
            if line.startswith("docs/repository-layout.md:") and "Removed after archiving" in line:
                continue
            if "github.com/luboshorak/spellcross_restoration_tools/" in line:
                continue  # historical upstream URL, not a path in this checkout
            unexpected.append(line)
        self.assertFalse(unexpected, "\n".join(unexpected))

    def test_legacy_research_is_consolidated(self):
        files = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
        retired = ("spell_decomp/", "spell_extractfs/", "spellcross-master-pytools/")
        self.assertFalse([p for p in files if p.startswith(retired)])
        archive = ROOT / "spellcross-legacy-tools"
        self.assertTrue((archive / "README.md").is_file())
        self.assertTrue((ROOT / "docs/tools.md").is_file())
        self.assertFalse([p for p in files if p.startswith("spellcross-legacy-tools/") and p.lower().endswith(".exe")])
        for layout in (archive / "ui/reference/layouts").glob("*.json"):
            project = json.loads(layout.read_text(encoding="utf-8"))
            for layer in [project.get("background"), *project.get("layers", [])]:
                if layer and layer.get("file"):
                    self.assertTrue((layout.parent / layer["file"]).is_file(), str(layout) + ": " + layer["file"])

    def test_runtime_player_saves_are_untracked_and_ignored(self):
        files = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
        for prefix in ("save/", GAME + "/save/", GAME + "/source/save/"):
            with self.subTest(prefix=prefix):
                self.assertFalse([p for p in files if p.startswith(prefix)])
                for relative in ("strategic/slot_01.json", "strategic/level_02/autosave.json", "battle.scsave"):
                    result = subprocess.run(
                        ["git", "check-ignore", "--no-index", "--", prefix + relative],
                        cwd=ROOT, capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, 0, prefix + relative + ": " + result.stderr)

    def test_golden_library_integrity(self):
        library = ROOT / GAME / "tests/fixtures/golden"
        self.assertTrue(library.is_dir(), library)
        scenarios = sorted(p for p in library.glob("GR-*") if p.is_dir())
        self.assertTrue(scenarios, "Golden library must not be empty")
        for scenario in scenarios:
            with self.subTest(scenario=scenario.name):
                manifest_path = scenario / "manifest.json"
                self.assertTrue(manifest_path.is_file(), manifest_path)
                manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
                self.assertEqual(manifest["scenario"], scenario.name)
                trace = manifest["trace"]
                filename = trace["file"]
                self.assertRegex(filename, r"^golden-[a-zA-Z0-9_-]+\.txt$")
                self.assertRegex(trace["sha256"], r"^[0-9a-f]{64}$")
                trace_path = scenario / filename
                self.assertTrue(trace_path.is_file(), trace_path)
                # Hash raw bytes, not text: CRLF/LF changes must be detected.
                data = trace_path.read_bytes()
                self.assertTrue(data, f"{trace_path}: empty trace")
                self.assertEqual(hashlib.sha256(data).hexdigest(),
                                 trace["sha256"], f"{trace_path}: SHA-256 mismatch")

    def test_packagers_use_new_game_root(self):
        for name in ("Build-CombinedRelease.ps1", "Build-UniversalNoRelease.ps1",
                     "Release.ps1", "Add-DistributionLicenses.ps1"):
            script = (ROOT / "packaging" / name).read_text(encoding="utf-8-sig")
            self.assertIn(GAME, script, name)
            self.assertNotIn(LEGACY, script, name)


if __name__ == "__main__":
    unittest.main()
