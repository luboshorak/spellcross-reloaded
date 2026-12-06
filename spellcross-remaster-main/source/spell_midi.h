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

// Original provenance and historical license notice:
//=============================================================================
// Sound related Spellcross stuff (loaders)
// 
// Original code from the Spellcross Map Editor project.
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
    ~SpellMIDI();
    
    int Play(SpellMIDIfile *midi);
    int Play(std::string name);
    int Play(std::wstring path);
    void Stop();
    void ConfigureOriginalMusic(FSarchive* common, const std::filesystem::path& directory);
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

