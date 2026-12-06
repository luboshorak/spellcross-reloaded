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

#include "../source/smacker_video_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void AppendU32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    bytes.push_back(static_cast<std::uint8_t>(value >> 16));
    bytes.push_back(static_cast<std::uint8_t>(value >> 24));
}

std::vector<std::uint8_t> SyntheticSmacker()
{
    // Minimal, independently generated 4x4 SMK2. All four Huffman tables use
    // the format's absent-tree representation, which decodes one black block.
    std::vector<std::uint8_t> bytes{'S', 'M', 'K', '2'};
    AppendU32(bytes, 4); // width
    AppendU32(bytes, 4); // height
    AppendU32(bytes, 1); // frames
    AppendU32(bytes, static_cast<std::uint32_t>(-6666)); // 15.0015 fps
    AppendU32(bytes, 0); // flags
    for (int i = 0; i < 7; ++i) AppendU32(bytes, 0); // max audio buffers
    AppendU32(bytes, 1); // combined Huffman stream size
    for (int i = 0; i < 4; ++i) AppendU32(bytes, 0); // unpacked tree sizes
    for (int i = 0; i < 7; ++i) AppendU32(bytes, 0); // audio metadata
    AppendU32(bytes, 0); // dummy
    AppendU32(bytes, 4); // one four-byte frame chunk
    bytes.push_back(0); // frame type
    bytes.push_back(0); // 4x absent Huffman trees (start/end bits)
    bytes.insert(bytes.end(), 4, 0); // frame data; absent trees consume no bits
    return bytes;
}

void VerifySynthetic()
{
    const auto source = SyntheticSmacker();
    Check(source.size() == 114, "Synthetic SMK layout changed");
    SmackerDecodedVideo decoded;
    std::string error;
    Check(DecodeSmackerVideo(source.data(), source.size(), decoded, error), error.c_str());
    Check(decoded.width == 4 && decoded.height == 4, "Synthetic SMK resolution mismatch");
    Check(decoded.frames.size() == 1 && decoded.frames[0].size() == 16,
        "Synthetic SMK frame count mismatch");
    Check(std::all_of(decoded.frames[0].begin(), decoded.frames[0].end(),
        [](std::uint8_t pixel) { return pixel == 0; }), "Synthetic SMK pixels mismatch");
    Check(decoded.palettes.size() == 1, "Synthetic SMK palette missing");
    Check(std::abs(decoded.fps - 15.0015) < 0.001, "Synthetic SMK frame rate mismatch");
    Check(decoded.audio_channels == 1 && decoded.audio_rate == 11025 &&
        decoded.audio_samples.size() == 735, "Silent SMK playback clock mismatch");
}

void VerifyRetailMovie(const char* path)
{
    std::ifstream input(path, std::ios::binary);
    Check(static_cast<bool>(input), "Cannot open retail SMK integration fixture");
    const std::vector<std::uint8_t> source((std::istreambuf_iterator<char>(input)), {});
    SmackerDecodedVideo decoded;
    std::string error;
    Check(DecodeSmackerVideo(source.data(), source.size(), decoded, error), error.c_str());
    Check(decoded.width == 320 && decoded.height == 200, "Retail SMK resolution mismatch");
    Check(decoded.frames.size() > 1 && decoded.frames.size() == decoded.palettes.size(),
        "Retail SMK frames/palettes missing");
    Check(decoded.audio_channels >= 1 && decoded.audio_rate > 0 &&
        !decoded.audio_samples.empty(), "Retail SMK audio missing");
    std::cout << "PASS retail SMK: " << path << " frames=" << decoded.frames.size()
              << " fps=" << decoded.fps << " audio=" << decoded.audio_channels
              << "ch@" << decoded.audio_rate << "Hz\n";
}
}

int main(int argc, char** argv)
{
    try
    {
        VerifySynthetic();
        for (int i = 1; i < argc; ++i)
            VerifyRetailMovie(argv[i]);
        std::cout << "PASS: native Smacker v2 decoder, frame palettes, audio and silent clock\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
