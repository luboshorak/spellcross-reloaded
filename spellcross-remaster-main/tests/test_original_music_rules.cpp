#include "../source/original_music_rules.h"
#include <cassert>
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
}
