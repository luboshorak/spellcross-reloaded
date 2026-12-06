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

// Run a synthetic fixture, or pass extracted retail CAN clips as arguments.
// No copyrighted fixtures are bundled.
#include "../source/can_video_decoder.h"
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv)
{
    if (argc < 2) {
        // One invented frame with uniform base index 7 and intensity 8.
        // Literal LZSS groups exercise header, palette lookup, blocks and PCM.
        std::vector<uint8_t> data(0x4414 + 44 * 735, 0);
        auto set32 = [&](size_t at, uint32_t n) {
            for (unsigned j = 0; j < 4; ++j)
                data[at + j] = static_cast<uint8_t>(n >> (j * 8));
        };
        set32(0, 1);
        set32(0x4408, 320);
        set32(0x440c, 200);
        set32(0x4410, 4);
        data[4 + 32 * 256 + 7] = 42;
        data[4 + 65 * 256 + 42 * 3] = 123;
        data[0x4414] = 255;
        const size_t length = data.size();
        data.resize(length + 4);
        for (size_t n = 0; n < 68000; n += 8) {
            data.push_back(255);
            for (size_t k = 0; k < 8; ++k)
                data.push_back((n + k) % 17 == 0 ? 7 : 8);
        }
        set32(length, static_cast<uint32_t>(data.size() - length - 4));
        spellcross_can::Decoded decoded;
        if (!spellcross_can::Decode(data.data(), data.size(), decoded) ||
            decoded.frames.size() != 1 || decoded.frames[0].size() != 64000 ||
            decoded.palette[42 * 3] != 123 || decoded.audio.size() != 735 ||
            decoded.audio[0] != 32512 ||
            !std::all_of(decoded.frames[0].begin(), decoded.frames[0].end(),
                [](uint8_t p) { return p == 42; })) return 1;
        spellcross_can::Decoded invalid;
        if (spellcross_can::Decode(data.data(), data.size() - 1, invalid)) return 1;
        std::cout << "Synthetic CAN fixture OK\n";
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        std::ifstream file(argv[i], std::ios::binary);
        if (!file) return 1;
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), {});
        spellcross_can::Decoded decoded;
        if (!spellcross_can::Decode(data.data(), data.size(), decoded)) {
            std::cerr << argv[i] << ": decode failed\n";
            return 1;
        }
        if (decoded.frames.size() != spellcross_can::ReadLE32(data.data()) ||
            decoded.audio.size() != decoded.frames.size() * 735) return 1;
        for (const auto& frame : decoded.frames)
            if (frame.size() != 320 * 200) return 1;
        spellcross_can::Decoded invalid;
        if (spellcross_can::Decode(data.data(), data.size() - 1, invalid)) return 1;
        std::cout << argv[i] << ": " << decoded.frames.size() << " frames OK\n";
    }
    return 0;
}
