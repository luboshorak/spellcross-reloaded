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
