//=============================================================================
// Sound related Spellcross stuff (samples and MIDI)
// 
// This code is part of Spellcross Map Editor project.
// (c) 2022, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================
//#undef _HAS_STD_BYTE
//#define _HAS_STD_BYTE 0

#include "spell_midi.h"
#include "native_pak/assets.hpp"
#include <memory>
#include "other.h"

#include <string>
#include <vector>
#include <stdexcept>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <limits>
#include "RtAudio.h"
#include "runtime_diagnostics.h"

// The decoder is compiled here to avoid introducing another project/library dependency.
#define STB_VORBIS_NO_STDIO
#include "../../third_party/stb/stb_vorbis.c"

// Use standard channel volume messages instead of depending on optional
// MIDI Master Volume SysEx support (or the application's global mixer).
// PlayerAsync serializes MIDI messages and SetVolume under its mutex.
class SpellMusicMidiOutput final : public cxxmidi::output::Default {
    spellcross_original_music::MidiChannelGain mix;
    void SendChannelGain(unsigned channel) {
        const std::vector<uint8_t> cmd{
            static_cast<uint8_t>(0xB0u | channel), 7u,
            static_cast<uint8_t>(mix.Effective(channel))
        };
        cxxmidi::output::Default::SendCommand(&cmd);
    }
    void SendAllChannelGains() {
        for (unsigned channel = 0; channel < 16; ++channel)
            SendChannelGain(channel);
    }
public:
    explicit SpellMusicMidiOutput(unsigned port) : cxxmidi::output::Default(port) {}
    void SetVolume(double volume = 1.0) override {
        mix.SetGain(volume);
        SendAllChannelGains();
    }
    void ResetMix() {
        mix.ResetChannels();
        SendAllChannelGains();
    }
    void SendCommand(const std::vector<uint8_t>* msg) override {
        if (!msg || msg->empty()) return;
        const auto status = (*msg)[0];
        const unsigned channel = status & 0x0F;
        if (msg->size() == 3 && (status & 0xF0) == 0xB0 && (*msg)[1] == 7) {
            mix.SetChannel(channel, (*msg)[2]);
            SendChannelGain(channel);
            return;
        }
        cxxmidi::output::Default::SendCommand(msg);
        // GM reset and Reset All Controllers can change synth-side volume.
        if (msg->size() == 3 && (status & 0xF0) == 0xB0 && (*msg)[1] == 121)
            SendChannelGain(channel);
        if (msg->size() >= 6 && status == 0xF0 && (*msg)[1] == 0x7E &&
            (*msg)[3] == 0x09 && ((*msg)[4] == 0x01 || (*msg)[4] == 0x03))
            ResetMix();
    }
};

class SpellCdAudio {
    std::unique_ptr<RtAudio> output;
    std::unique_ptr<short, decltype(&std::free)> pcm{nullptr, &std::free};
    size_t frames = 0;
    size_t position = 0; // accessed only by the active audio callback
    std::atomic<double> volume{1.0};

    static int Render(void* buffer, void*, unsigned int count, double,
                      RtAudioStreamStatus, void* user) {
        auto& self = *static_cast<SpellCdAudio*>(user);
        auto* dest = static_cast<int16_t*>(buffer);
        const double gain = self.volume.load(std::memory_order_relaxed);
        spellcross_original_music::LoopStereo(self.pcm.get(), self.frames, self.position,
                                               dest, count, gain);
        return 0;
    }
public:
    ~SpellCdAudio() { Stop(); }
    void SetVolume(double value) { volume.store((std::max)(0.0, (std::min)(1.0, value))); }
    void Stop() {
        if (output) {
            if (output->isStreamRunning()) output->abortStream();
            if (output->isStreamOpen()) output->closeStream();
            output.reset();
        }
        pcm.reset();
        position = frames = 0;
    }
    bool Play(const std::filesystem::path& path) {
        Stop();
        try {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in) return false;
            const auto length = in.tellg();
            if (length <= 0 || length > (std::numeric_limits<int>::max)()) return false;
            std::vector<unsigned char> bytes(static_cast<size_t>(length));
            in.seekg(0);
            if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return false;
            int channels = 0, rate = 0;
            short* decoded = nullptr;
            const int count = stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()),
                                                       &channels, &rate, &decoded);
            pcm.reset(decoded);
            if (!pcm || count <= 0 || channels != 2 || rate != 44100) {
                Stop();
                return false;
            }
            frames = static_cast<size_t>(count);
            output = std::make_unique<RtAudio>();
            RtAudio::StreamParameters params{};
            params.deviceId = output->getDefaultOutputDevice();
            params.nChannels = 2;
            params.firstChannel = 0;
            unsigned int bufferFrames = 1024;
            if (output->openStream(&params, nullptr, RTAUDIO_SINT16, 44100, &bufferFrames,
                                   &Render, this) != RTAUDIO_NO_ERROR ||
                output->startStream() != RTAUDIO_NO_ERROR) {
                Stop();
                return false;
            }
            return true;
        } catch (...) {
            Stop();
            return false;
        }
    }
};

using namespace std;


//=============================================================================
// MIDI related stuff.
//=============================================================================

// Spellcross MIDI file
SpellMIDIfile::SpellMIDIfile(std::vector<uint8_t>& data,std::string name)
{
    m_raw = data;
    filename = std::filesystem::path(name).replace_extension().string();
}
// return raw midi file data
std::vector<uint8_t>& SpellMIDIfile::GetData()
{
    return(m_raw);
}
// save loaded file data as
int SpellMIDIfile::SaveAs(std::wstring path)
{
    if(m_raw.empty())
        return(1);
    ofstream fw(path,ios::out | ios::binary);
    if(!fw)
        return(1);
    fw.write((char*)m_raw.data(),m_raw.size());
    fw.close();
    return(0);
}



// init MIDI engine
SpellMIDI::SpellMIDI(const std::wstring& music_fs_path, std::function<void(std::string)> status_list, std::function<void(std::string)> status_item, std::function<void(size_t,size_t)> status_progress)
{
    m_file = NULL;
    m_port = NULL;
    m_player = NULL;
    m_volume = 0.5;
    m_cd = std::make_unique<SpellCdAudio>();

    if(music_fs_path.empty())
    {
        if(status_list)
            status_list(" - MUSIC.FS not configured; continuing without music.");
        return;
    }

    // try to get first available midi port and open MIDI player
    if(status_list)
        status_list(" - Initiating MIDI playback engine...");
    m_port = new SpellMusicMidiOutput(0);
    m_player = new cxxmidi::player::PlayerAsync(m_port);

    // load music.fs (MIDI)
    if(status_list)
        status_list(" - Loading MUSIC.FS...");
    FSarchive* music_fs;
    try {
        music_fs = new FSarchive(music_fs_path,FSarchive::Options::DELZ_ALL);
    }catch(const runtime_error& error) {
        if(status_list)
            status_list("   - failed!");
        throw runtime_error(string_format("Loading MUSIC.FS archive failed (%s)!",error.what()));
    }
    size_t midiDone = 0;
    const size_t midiTotal = music_fs->Count();
    if (status_progress) status_progress(0, midiTotal);
    for(auto& file : music_fs->GetFiles())
    {
        if(status_item)
            status_item(file->name);
        try {
            SpellMIDIfile* midi_file = new SpellMIDIfile(file->data,file->name);
            m_midi.push_back(midi_file);
            if (status_progress) status_progress(++midiDone, midiTotal);
        }catch(const runtime_error&) {
            delete music_fs;
            if(status_list)
                status_list("   - failed!");
            throw runtime_error(string_format("Loading \"%s\" midi file failed!",file->name.c_str()));
        }
    }
    delete music_fs;
}

SpellMIDI::SpellMIDI(sc::native_pak::Provider& provider,std::function<void(std::string)> status_item,std::function<void(size_t,size_t)> status_progress)
    : m_port(nullptr),m_player(nullptr),m_volume(0.5),m_cd(std::make_unique<SpellCdAudio>()),m_file(nullptr)
{
    using namespace sc::native_pak;
    Assets assets(provider);
    std::vector<std::unique_ptr<SpellMIDIfile>> pending;
    const auto records=provider.archive_resources("MUSIC.FS");
    size_t nativeTotal=0,nativeDone=0;
    for(auto* r:records)if(r->payload.ends_with("/music.mid"))++nativeTotal;
    if(status_progress)status_progress(0,nativeTotal);
    for(auto* r:records){
        if(!r->payload.ends_with("/music.mid"))continue;
        auto bytes=assets.midi(r->id);
        auto name=leaf(r->name);
        // Existing campaign references use lower-case musNN.
        for(auto& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
        pending.push_back(std::make_unique<SpellMIDIfile>(bytes,name));
        if(status_item)status_item(name);
        if(status_progress)status_progress(++nativeDone,nativeTotal);
    }
    if(pending.empty())return; // e.g. original English edition lacks MUSIC.FS
    auto port=std::make_unique<SpellMusicMidiOutput>(0);
    auto player=std::make_unique<cxxmidi::player::PlayerAsync>(port.get());
    m_midi.reserve(pending.size());m_port=port.release();m_player=player.release();
    for(auto& track:pending)m_midi.push_back(track.release());
}

// cleanup MIDI engine
SpellMIDI::~SpellMIDI()
{
    // stop playback
    Stop();
    // loose engine stuff
    if(m_player)
        delete m_player;
    m_player = NULL;
    if(m_port)
        delete m_port;
    m_port = NULL;

    // loose midi files
    for(auto & mid : m_midi)
        delete mid;
    m_midi.clear();
}

// stop playback and cleanup
void SpellMIDI::Stop()
{
    if (m_cd) m_cd->Stop();
    if(!m_player || !m_port)
        return;
    m_player->Pause();
    m_player->SetFile(NULL);
    if(m_file)
        delete m_file;
    m_file = NULL;
}

// load and start playback of MIDI file
int SpellMIDI::Play(SpellMIDIfile* midi)
{
    if(!m_player || !m_port || !midi)
        return(1);

    // stop old playback
    Stop();

    // load new MIDI file
    try {
        m_file = new cxxmidi::File(midi->GetData());
    }
    catch(...) {
        return(1);
    }

    // store current file name
    m_file_name = midi->filename;

    // assign to engine
    m_player->SetFile(m_file);
    static_cast<SpellMusicMidiOutput*>(m_port)->ResetMix();
    ApplyMusicVolume();

    // start playback
    m_player->Play();

    return(0);
}

// load and start playback of MIDI file
int SpellMIDI::Play(std::string name)
{
    for(auto & mid : m_midi)
        if(mid->filename.compare(name) == 0) {
            const int result = Play(mid);
            if (result == 0 && !m_cd_mode) m_legacy_name = mid->filename;
            return result;
        }
    return(1);
}

// play custom MIDI file
int SpellMIDI::Play(std::wstring path)
{
    // read file local buffer and close
    ifstream fr(path,ios::in | ios::binary | ios::ate);
    if(!fr)
        return(1);
    streampos flen = fr.tellg();
    fr.seekg(0);
    std::vector<uint8_t> data(flen);
    fr.read((char*)data.data(),flen);
    fr.close();

    // play it
    SpellMIDIfile file(data, std::filesystem::path(path).filename().string());
    Play(&file);

    return(0);
}


// set volume <0;1>
void SpellMIDI::SetVolume(double volume)
{
    m_volume = (std::max)(0.0, (std::min)(1.0, volume));
    ApplyMusicVolume();
}
// get volume <0;1>
double SpellMIDI::GetVolume()
{
    return(m_volume);
}

// get all loaded midi files
std::vector<SpellMIDIfile*>& SpellMIDI::GetMIDI()
{
    return(m_midi);
}

// get currently selected/played MIDI file
SpellMIDIfile* SpellMIDI::GetCurrent()
{
    for(auto & mid : m_midi)
        if(mid->filename.compare(m_file_name) == 0)
            return(mid);
    return(NULL);
}

// get currently selected/played MIDI file
std::string SpellMIDI::GetCurrentName()
{
    return(m_file_name);
}

// export currently loaded midi file
int SpellMIDI::SaveCurrent(std::wstring path)
{
    if(!m_file)
        return(1);

    return(m_file->SaveAs(path));
}

// get file info string
std::string SpellMIDI::GetInfo(cxxmidi::File* mid)
{
    if(!mid)
        return("");

    std::string info;
    if(mid->Tracks() > 1)
    {
        // loop over tracks 
        int tid = 1;
        for(const auto& track : *mid)
        {
            info += string_format("Track %d: %s\n", tid, track.GetText().c_str());
            tid++;
        }
    }
    else
        for(const auto& track : *mid)
            info = track.GetText();
    
    return(info);
}
std::string SpellMIDI::GetInfo()
{
    if(!m_file)
        return("");
    return(GetInfo(m_file));
}
std::string SpellMIDI::GetInfo(std::string name)
{
    for(auto& mid : m_midi)
        if(mid->filename.compare(name) == 0)
        {
            cxxmidi::File file(mid->GetData());
            return(GetInfo(&file));
        }
    return("");
}
std::string SpellMIDI::GetInfo(std::wstring path)
{
    cxxmidi::File mid(path);
    return(GetInfo(&mid));
}


void SpellMIDI::ApplyMusicVolume()
{
    const double effective = m_music_mutes ? 0.0 : m_volume;
    // Update the actual PCM gain first; MIDI I/O must not delay CD volume.
    if (m_cd) m_cd->SetVolume(effective);
    if (m_player && m_file) m_player->SetVolume(effective);
}

void SpellMIDI::ConfigureOriginalMusic(FSarchive* common, const std::filesystem::path& directory)
{
    m_cd_directory = directory;
    uint8_t* raw = nullptr;
    int size = 0;
    if (common && common->GetFile("MUSIC.DEF", &raw, &size) == 0 && raw && size > 0)
        m_original_tracks = spellcross_original_music::Parse(
            std::string(reinterpret_cast<const char*>(raw), static_cast<size_t>(size)));
}

void SpellMIDI::ConfigureOriginalMusicDefinition(const std::string& definition, const std::filesystem::path& directory)
{
    m_cd_directory=directory;
    m_original_tracks=spellcross_original_music::Parse(definition);
}

void SpellMIDI::SetCdMode(bool enabled)
{
    if (m_cd_mode == enabled) return;
    m_cd_mode = enabled;
    // Always close the old backend, even if the current context is empty.
    Stop();
    m_file_name.clear();
    spellcross_diag::Log(spellcross_diag::Level::Info, "MUSIC",
        "CD soundtrack %s", enabled ? "enabled" : "disabled");
    if (enabled) {
        if (!m_context.empty()) ReplayOriginal();
    } else if (!m_legacy_name.empty()) {
        // Unchecked restores the pre-CD MIDI preference, not the new
        // automatic mission playlist. An empty preference means silence.
        Play(m_legacy_name);
    }
}

void SpellMIDI::SetOriginalContext(std::string context, std::string alias)
{
    alias = spellcross_original_music::Normalize(std::move(alias));
    if (context == m_context && alias == m_alias) return;
    m_context = std::move(context);
    m_alias = std::move(alias);
    if (m_cd_mode) ReplayOriginal();
}

void SpellMIDI::ReplayOriginal()
{
    if (!m_cd_mode) return;
    Stop();
    m_file_name.clear();
    using spellcross_diag::Level;
    if (m_alias.empty() || m_alias == "NONE") {
        spellcross_diag::Log(Level::Info, "MUSIC", "%s: no music alias", m_context.c_str());
        return;
    }
    auto it = m_original_tracks.find(m_alias);
    if (it == m_original_tracks.end()) {
        // Preserve the old configured MIDI only when the entire definition is absent.
        if (m_original_tracks.empty() && !m_legacy_name.empty())
            Play(m_legacy_name);
        else
            spellcross_diag::Log(Level::Warning, "MUSIC", "%s: unknown alias %s",
                m_context.c_str(), m_alias.c_str());
        return;
    }
    const auto& track = it->second;
    if (m_cd_mode && track.cd >= 2 && track.cd <= 7 && m_cd) {
        ApplyMusicVolume();
        if (m_cd->Play(m_cd_directory / spellcross_original_music::TrackName(track.cd))) {
            m_file_name = m_alias;
            spellcross_diag::Log(Level::Info, "MUSIC", "%s: %s CD track %02d",
                m_context.c_str(), m_alias.c_str(), track.cd);
            return;
        }
        spellcross_diag::Log(Level::Warning, "MUSIC", "%s: CD track %02d unavailable; trying GM MIDI %s",
            m_alias.c_str(), track.cd, track.midi.c_str());
    }
    // Use the original GM counterpart only as a fallback in enabled CD mode.
    for (auto* midi : m_midi)
        if (spellcross_original_music::Normalize(midi->filename) == track.midi) {
            if (Play(midi) == 0) {
                spellcross_diag::Log(Level::Info, "MUSIC", "%s: %s GM MIDI %s",
                    m_context.c_str(), m_alias.c_str(), track.midi.c_str());
                return;
            }
            break;
        }
    spellcross_diag::Log(Level::Warning, "MUSIC", "%s: MIDI %s unavailable",
        m_alias.c_str(), track.midi.c_str());
}
