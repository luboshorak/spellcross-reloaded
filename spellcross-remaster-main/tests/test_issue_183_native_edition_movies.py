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

"""#183: EN / other editions must play original clips without Czech MP4 fallback."""
from pathlib import Path
import unittest

SOURCE = (Path(__file__).resolve().parents[1] /
          "source/forms/form_video_box.cpp").read_text(encoding="utf-8")
VIDEO = (Path(__file__).resolve().parents[1] /
         "source/spell_video.cpp").read_text(encoding="utf-8")


class NativeEditionVideoRegression(unittest.TestCase):
    def test_all_editions_use_native_archives(self):
        constructor = SOURCE.split("FormVideoBox::FormVideoBox(", 1)[1].split(
            "    // frame border graphics", 1)[0]
        self.assertIn("TryLoadLegacyVideo(spell_data, entry_name, m_video, legacy_error)", constructor)
        self.assertIn("Check the selected retail MOVIE.FS/SPEAKER.FS sources.", constructor)
        for removed in ("FindBundledMovieFallback", "movie_fallback", "MFPlay", "use_fallback"):
            self.assertNotIn(removed, SOURCE)

    def test_original_archive_sources_are_exhaustive_and_edition_scoped(self):
        lookup = SOURCE.split("bool TryLoadLegacyVideo(", 1)[1].split(
            "// load video and make form", 1
        )[0]
        self.assertIn("for (const auto& path : archive_candidates)", lookup)
        self.assertIn("for (const auto& entry : entries)", lookup)
        self.assertIn("SpellVideo(&archive, entry)", lookup)
        self.assertIn("if (czechEdition)", lookup)
        self.assertIn('entries.push_back(stem + ".DPK")', lookup)
        self.assertIn('entries.push_back(stem + ".CAN")', lookup)
        self.assertIn('entries.push_back(requested.filename().string())', lookup)
        smk = lookup.split('else if (ext == ".SMK")', 1)[1]
        self.assertLess(smk.index('entries.push_back(requested.filename().string())'),
                        smk.index('entries.push_back(stem + ".DPK")'))
        self.assertLess(lookup.index('entries.push_back(stem + ".DPK")', lookup.index('else\n        {')),
                        len(lookup))
        self.assertNotIn("std::wstring archive_path;", lookup)
        self.assertIn('selected edition MOVIE.FS/SPEAKER.FS archive not found', lookup)

    def test_can_picture_decoder_is_unconditional(self):
        decode = VIDEO.split("int SpellVideo::DecodeCAN(", 1)[1].split(
            "int SpellVideo::DecodeDPK(", 1)[0]
        self.assertIn("spellcross_can::Decode(", decode)
        self.assertIn("frames = std::move(decoded.frames)", decode)
        self.assertNotIn("ExperimentalCANEnabled", VIDEO)
        self.assertNotIn("SPELLCROSS_EXPERIMENTAL_CAN", VIDEO)
        self.assertNotIn("!m_video->isCAN()", SOURCE)

    def test_real_smk_decoder_is_wired_into_archive_playback(self):
        self.assertIn('else if(ext == ".SMK" && DecodeSMK(v_data, v_size))', VIDEO)
        self.assertIn('DecodeSmackerVideo(data, static_cast<size_t>(len), decoded, error)', VIDEO)
        self.assertIn('frame_palettes = std::move(decoded.palettes)', VIDEO)


if __name__ == "__main__":
    unittest.main()
