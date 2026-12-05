//=============================================================================
// Sound related Spellcross stuff (loaders)
// 
// This code is part of Spellcross Map Editor project.
// (c) 2022, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================
#pragma once

#include "fs_archive.h"
#include "cxxmidi/file.hpp"
#include "cxxmidi/output/default.hpp"
#include "cxxmidi/player/player_async.hpp"

#include "cstdint"
#include <vector>
#include <string>
#include <functional>
#include <memory>
#include <utility>
#include "original_music_rules.h"

class SpellCdAudio;


class SpellMIDIfile
{
private:
    std::vector<uint8_t> m_raw;    
public:
    SpellMIDIfile(std::vector<uint8_t> &data, std::string name);
    std::vector<uint8_t> &GetData();    
    std::string filename; /* no ext */
    int SaveAs(std::wstring path);
};

namespace sc::native_pak { class Provider; }

class SpellMIDI
{
private:
    // engine
    cxxmidi::output::Default* m_port;
    cxxmidi::player::PlayerAsync* m_player;
    double m_volume;
    std::unique_ptr<SpellCdAudio> m_cd;
    spellcross_original_music::Tracks m_original_tracks;
    std::filesystem::path m_cd_directory;
    std::string m_context, m_alias, m_legacy_name;
    bool m_cd_mode = false;
    unsigned int m_music_mutes = 0;
    void ReplayOriginal();
    void ApplyMusicVolume();

    // current file
    cxxmidi::File *m_file;
    std::string m_file_name;

    // all midi files
    std::vector<SpellMIDIfile*> m_midi;
    

public:

    SpellMIDI(const std::wstring &music_fs_path, std::function<void(std::string)> status_list=NULL, std::function<void(std::string)> status_item=NULL, std::function<void(size_t,size_t)> status_progress=nullptr);
    SpellMIDI(sc::native_pak::Provider& provider,std::function<void(std::string)> status_item=nullptr,std::function<void(size_t,size_t)> status_progress=nullptr);
    ~SpellMIDI();
    
    int Play(SpellMIDIfile *midi);
    int Play(std::string name);
    int Play(std::wstring path);
    void Stop();
    void ConfigureOriginalMusic(FSarchive* common, const std::filesystem::path& directory);
    void ConfigureOriginalMusicDefinition(const std::string& definition, const std::filesystem::path& directory);
    bool IsCdMode() const { return m_cd_mode; }
    void SetCdMode(bool enabled);
    void SetOriginalContext(std::string context, std::string alias);
    void InvalidateOriginalContext() { m_context.clear(); }
    void SetLegacyMusic(std::string name) { m_legacy_name = std::move(name); }
    class BackgroundMute {
        SpellMIDI& music;
    public:
        explicit BackgroundMute(SpellMIDI& player) : music(player) { ++music.m_music_mutes; music.ApplyMusicVolume(); }
        ~BackgroundMute() { --music.m_music_mutes; music.ApplyMusicVolume(); }
        BackgroundMute(const BackgroundMute&) = delete;
        BackgroundMute& operator=(const BackgroundMute&) = delete;
    };
    void SetVolume(double volume=1.0);
    double GetVolume();
    std::vector<SpellMIDIfile*> &GetMIDI();
    SpellMIDIfile *GetCurrent();
    std::string GetCurrentName();
    int SaveCurrent(std::wstring path);
    
    std::string GetInfo(cxxmidi::File *file);
    std::string GetInfo();
    std::string GetInfo(std::string name);
    std::string GetInfo(std::wstring path);
};

