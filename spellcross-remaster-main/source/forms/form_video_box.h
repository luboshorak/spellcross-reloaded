#pragma once

#include "spellcross.h"
#include "spell_video.h"
#include <wx/frame.h>
#include <wx/window.h>
#include <wx/panel.h>
#include <wx/bitmap.h>
#include <wx/timer.h>
#include <string>
#include <memory>
#include <chrono>


class FormVideoBox
{
public:

    FormVideoBox(wxPanel* parent,wxWindowID win_id,SpellData* spell_data,std::string name,int zoom=2);
    ~FormVideoBox();

private:
    SpellData* m_spelldata;
    SpellSound* m_sound;
    std::unique_ptr<SoundChannels::BackgroundMute> m_background_mute;
    std::unique_ptr<SpellMIDI::BackgroundMute> m_music_mute;
    // The legacy video image is advanced on the GUI thread; the audio thread
    // never captures FormVideoBox or dispatches wxWidgets events.
    wxTimer m_video_timer;
    std::chrono::steady_clock::time_point m_video_start;
    wxBitmap* m_frame;
    SpellVideo *m_video;
    int m_frame_id;
    int m_zoom;
    
    wxWindow* form;
    
    wxPoint m_click_pos;
    int m_in_move;

    void StopPlayback();

    void OnClose(wxCloseEvent& ev);
    void OnPaintTab(wxPaintEvent& event);    
    void OnKeyPress(wxKeyEvent& event);
    void OnLeaveWin(wxMouseEvent& event);
    void OnWinClick(wxMouseEvent& event);    
    void OnWinMouseMove(wxMouseEvent& event);    

    void OnVideoTimer(wxTimerEvent& event);

    bool m_closing = false;       // aby se Close() nevolalo opakovan
    bool m_done_sent = false;     // aby se parentovi neposlal done event vckrt

};

