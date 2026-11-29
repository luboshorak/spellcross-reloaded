#pragma once
#include <algorithm>
#include <cctype>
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
} // namespace spellcross_original_music
