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

#include "../source/original_music_rules.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <vector>

#define STB_VORBIS_NO_STDIO
#include "../../third_party/stb/stb_vorbis.c"

int main(int argc, char** argv) {
    const std::filesystem::path folder = argc > 1 ? argv[1] : "packaging/music";
    const double seconds[] = {89, 339, 305, 436, 271, 337};
    for (int track = 2; track <= 7; ++track) {
        const auto name = spellcross_original_music::TrackName(track);
        std::ifstream input(folder / name, std::ios::binary);
        assert(input);
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), {});
        assert(!bytes.empty());
        int channels = 0, rate = 0;
        short* raw = nullptr;
        int frames = stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()),
                                               &channels, &rate, &raw);
        std::unique_ptr<short, decltype(&std::free)> pcm(raw, &std::free);
        assert(pcm && frames > 0 && channels == 2 && rate == 44100);
        const double duration = static_cast<double>(frames) / rate;
        assert(std::abs(duration - seconds[track - 2]) < 4.0);
        std::cout << name << ": " << duration << " seconds, stereo " << rate << " Hz\n";
    }
}
