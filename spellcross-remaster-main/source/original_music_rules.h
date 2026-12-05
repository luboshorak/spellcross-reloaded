#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <regex>
#include <sstream>
#include <string>

namespace spellcross_original_music {
struct Track { int cd = 0; std::string midi; };
using Tracks = std::map<std::string, Track>;

inline std::string Normalize(std::string value) {
    for (char& c : value)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return value;
}
inline Tracks Parse(const std::string& definition) {
    const std::regex entry(R"(AddMusic\s*\(\s*([A-Za-z0-9_]+)\s*,\s*([0-9]{1,3})\s*,\s*([A-Za-z0-9_]+)\s*,\s*([A-Za-z0-9_]+)\s*\))",
        std::regex::icase);
    Tracks result;
    std::istringstream input(definition);
    std::string line;
    while (std::getline(input, line)) {
        const auto comment = line.find(';');
        if (comment != std::string::npos) line.resize(comment);
        for (auto it = std::sregex_iterator(line.begin(), line.end(), entry);
             it != std::sregex_iterator(); ++it) {
            const auto& match = *it;
            result[Normalize(match[1].str())] = {std::stoi(match[2].str()), Normalize(match[3].str())};
        }
    }
    return result;
}
// An explicitly defined "none" is different from an absent mission override.
inline std::string MissionAlias(const std::string& mission, const std::string& territory) {
    return Normalize(mission.empty() ? territory : mission);
}
inline std::string TrackName(int track) {
    return "Spellcross [" + std::to_string(track) + "].ogg";
}
// Keep the MIDI file's own channel mix separate from the user's music gain.
// A new CC7 event must never overwrite the selected music volume.
class MidiChannelGain {
    std::array<unsigned, 16> channelVolume{};
    double gain = 1.0;
public:
    MidiChannelGain() { ResetChannels(); }
    void ResetChannels() { channelVolume.fill(100); }
    void SetGain(double value) { gain = (std::clamp)(value, 0.0, 1.0); }
    void SetChannel(unsigned channel, unsigned value) {
        channelVolume.at(channel) = (std::min)(value, 127u);
    }
    unsigned Effective(unsigned channel) const {
        return static_cast<unsigned>(std::lround(channelVolume.at(channel) * gain));
    }
};
// RtAudio requests arbitrary buffer sizes; wrap even across several loops.
inline void LoopStereo(const short* pcm, std::size_t frames, std::size_t& position,
                       std::int16_t* out, unsigned count, double volume) {
    if (!pcm || !frames) {
        std::fill_n(out, static_cast<std::size_t>(count) * 2, std::int16_t{0});
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        out[i * 2] = static_cast<std::int16_t>(pcm[position * 2] * volume);
        out[i * 2 + 1] = static_cast<std::int16_t>(pcm[position * 2 + 1] * volume);
        if (++position == frames) position = 0;
    }
}
} // namespace spellcross_original_music
