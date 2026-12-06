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
#include <iterator>
int main() {
    using namespace spellcross_original_music;
    const auto tracks = Parse("MusicFiles {\n"
        " AddMusic(MUS00,2,L_MUS01,LBMUS01)\n"
        " addmusic(mus01,3,m_mus00,mbmus00)\n"
        " AddMusic(MUS06,3,M_MUS08,MBMUS08)\n"
        " ; AddMusic(FAKE,7,FAKE,FAKE)\n}\n");
    assert(tracks.size() == 3);
    assert(tracks.at("MUS00").cd == 2);
    assert(tracks.at("MUS01").cd == tracks.at("MUS06").cd);
    assert(tracks.at("MUS06").midi == "M_MUS08");
    assert(MissionAlias("none", "mus05") == "NONE");
    assert(MissionAlias("", "mus05") == "MUS05");
    assert(MissionAlias("mus01", "mus05") == "MUS01");
    assert(TrackName(7) == "Spellcross [7].ogg");

    MidiChannelGain mix;
    assert(mix.Effective(0) == 100);
    mix.SetChannel(0, 80);
    mix.SetChannel(9, 120);
    mix.SetGain(0.5);
    assert(mix.Effective(0) == 40);
    assert(mix.Effective(9) == 60);
    mix.SetChannel(0, 100); // MIDI file volume event must preserve user gain
    assert(mix.Effective(0) == 50);
    mix.SetGain(0.0);
    for (unsigned ch = 0; ch < 16; ++ch) assert(mix.Effective(ch) == 0);
    mix.ResetChannels();
    assert(mix.Effective(9) == 0);
    mix.SetGain(1.0);
    assert(mix.Effective(9) == 100);

    const short pcm[] = {100, -100, 200, -200, 300, -300};
    std::int16_t output[10]{};
    std::size_t position = 2;
    LoopStereo(pcm, 3, position, output, 5, 0.5);
    const std::int16_t expected[] = {150, -150, 50, -50, 100, -100, 150, -150, 50, -50};
    assert(std::equal(std::begin(output), std::end(output), std::begin(expected)));
    assert(position == 1);
    LoopStereo(pcm, 3, position, output, 5, 0.0);
    assert(std::all_of(std::begin(output), std::end(output), [](auto v) { return v == 0; }));
}
