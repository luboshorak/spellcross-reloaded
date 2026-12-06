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

#include "RtAudio.h"
#include "cstdint"
#include <atomic>
#include <vector>
#include <list>
#include <string>

using namespace std;

class SpellSample
{
public:
    vector<int16_t> data;
    int channels = 0;
    int samples = 0;
    int fs = 0;
    char name[13]{};

    SpellSample() = default;
};

class SpellSoundClassFile
{
public:
    int index;
    string name;
    vector<string> items_names;
    vector<SpellSample*> items;

    SpellSoundClassFile();
};


class SpellSound;

class SoundChannels
{    
private:
    std::mutex lock;
    std::vector<RtAudio*> channels;
    // Only the current owner may close a pooled stream during destruction.
    std::vector<SpellSound*> channel_owners;
    std::vector<int> chn_index;
    int last_channel;
    std::atomic<double> volume;
    std::atomic<unsigned int> background_mutes{0};
    std::vector<int> is_loop;
public:
    SoundChannels(int count=4);
    ~SoundChannels();
    RtAudio *GetChannel(int is_loop=false, SpellSound* owner=nullptr);
    void CloseOwnedStream(SpellSound* owner, RtAudio* channel);
    void SetVolume(double vol);
    double GetVolume();
    double GetPlaybackVolume(bool video_audio=false);

    // Scoped, reference-counted suppression; never changes the player's volume.
    class BackgroundMute
    {
        SoundChannels& channels;
    public:
        explicit BackgroundMute(SoundChannels& pool) : channels(pool) { ++channels.background_mutes; }
        ~BackgroundMute() { --channels.background_mutes; }
        BackgroundMute(const BackgroundMute&) = delete;
        BackgroundMute& operator=(const BackgroundMute&) = delete;
    };
    
    static constexpr double FAKE_STOP_TIME_MARK = 1e9;
};

class SpellSound
{
    friend struct SpellSoundPlaybackTestAccess;
private:
    bool video_audio = false;
    RtAudio* dac;
    vector<SpellSample*> samples;
    int sub_id;
    std::atomic<int> control;
    int mode;
    int channels;
    int count;
    int fs;
    int pos;
    std::atomic<int> is_playing;
    int auto_delete;
    int force_loop;
    int32_t left_vol;
    int32_t right_vol;

    void SpellSoundInit();

    SoundChannels* streams;

    std::function<void(void)> user_frame_callback;

public:

    static constexpr int NEXT_FRAME_CONTINUE = 0;
    static constexpr int NEXT_FRAME_STOP = 1;
    static constexpr int NEXT_FRAME_SKIP = 2;
    static constexpr int NEXT_FRAME_FADE = 3;

    static constexpr int MODE_RAND = 0;
    static constexpr int MODE_MOVE = 1;

    static constexpr int CTRL_IDLE = 0;
    static constexpr int CTRL_END_MOVE = 1;
    static constexpr int CTRL_STOP = 2;

    SpellSound(SpellSound &ref);
    SpellSound(SoundChannels* channels,SpellSoundClassFile& move_class);
    SpellSound(SoundChannels* channels,vector<SpellSample*> sounds);
    SpellSound(SoundChannels* channels,SpellSample* sound, bool video_audio=false);
    ~SpellSound();

    int SetPanning(double left_vol=1.0,double right_vol=1.0);
    int Play(bool auto_delete=false, bool loop=false, std::function<void(void)> frame_callback=NULL, double frame_step=0.02);
    void PlayAsync();
    double GetPlaybackTime();
    int StopMove();
    int Stop(double wait=0.0);
    int isDone();
    void cb_DoneFlag();
    int cb_GetFrame(int16_t* buffer,int count);
    int cb_GetSmplLeft();
    int cb_GetSmplSize();
    int16_t* cb_GetSmplData(int16_t* buffer, int count);
    int isAutoDelete();
    SpellSample *GetSample(int id=0);
    void cb_user_callback();
};


class SpellAttackSound
{
public:    
    SpellSound *shot;
    SpellSound *hit_flash;
    SpellSound *hit_armor;
    SpellSound *hit_miss;

    SpellAttackSound(SoundChannels* channels,SpellSoundClassFile* sound_class);
    SpellAttackSound(SpellAttackSound& ref);
    ~SpellAttackSound();
    int isDone();
};


class SpellSounds
{
private:
    // plain samples
    std::vector<SpellSample> samples;
    // sample classes
    std::vector<SpellSoundClassFile> attack_sounds;
    std::vector<SpellSoundClassFile> move_sounds;
    std::vector<SpellSoundClassFile> report_sounds;
    std::vector<SpellSoundClassFile> object_sounds;
    std::vector<SpellSoundClassFile> spec_sounds;
    std::vector<SpellSoundClassFile> hit_sounds;
    std::vector<SpellSound*> aux_sounds;
    
    vector<SpellSoundClassFile> ParseSoundClasses(std::string text);
    void ParseSoundClasses2(FSarchive* fs,const char* name,vector<SpellSoundClassFile>* cls);

public:
    
    SoundChannels* channels;
    
    SpellSounds(FSarchive* common_fs,const std::wstring &samples_fs_path, int count=16,std::function<void(std::string)> status_list=NULL,std::function<void(std::string)> status_item=NULL, std::function<void(size_t,size_t)> status_progress=nullptr);
    ~SpellSounds();
    SpellSample* GetSample(const char *name);
    SpellSample* GetSample(int id);
    int GetSamplesCount();

    SpellSound* GetSound(const char* name);
    SpellSound* GetMoveClass(int index);
    SpellSound* GetReportClass(int index);
    SpellSound* GetContactClass(int index);
    SpellAttackSound* GetAttackClass(int index);
    SpellSound* GetHitClass(int index);
    SpellSound* GetDieClass(int index);
    SpellSound* GetSpecialClass(int index);
    SpellSound* GetObjectHitClass(int index);
    SpellSound* GetObjectDestructClass(int index);

    class AuxSamples{
    public:
        SpellSound* turret_rotate;
        SpellSound* btn_end_turn;
        SpellSound* oponent_fire_aliance;
        SpellSound* oponent_fire_os;
        SpellSound* unit_level_up;
        SpellSound* btn_hover;
    };
    AuxSamples aux_samples;
        
};

