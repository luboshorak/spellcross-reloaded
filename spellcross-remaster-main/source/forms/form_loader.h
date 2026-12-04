#pragma once

#include <wx/dialog.h>
#include <wx/timer.h>
#include <wx/font.h>
#include <wx/gdicmn.h>
#include <thread>
#include <mutex>
#include <string>
#include <vector>
#include <cstddef>
#include "spellcross.h"

// Startup-only custom terminal; the worker never accesses wx controls.
class FormLoader : public wxDialog
{
private:
    struct Stage {
        std::string name;
        bool complete = false;
        size_t done = 0, total = 0;
    };
    struct State {
        std::vector<Stage> stages;
        std::vector<std::string> messages;
        std::string item;
        bool finished = false, failed = false;
    };
    std::mutex mutex;
    State shared, view;
    std::thread loader;
    wxTimer timer;
    wxFont terminalFont;
    wxRect exitRect;
    int firstRow = 0, visibleRows = 1, pulse = 0;
    bool follow = true;

    void Loader(std::wstring config_path, SpellData*& spell_data);
    void LoaderExit(bool hold = false);
    void UpdateItem(std::string text);
    void UpdateList(std::string text);
    void UpdateProgress(size_t done, size_t total);
    void OnClose(wxCloseEvent& ev);
    void OnTick(wxTimerEvent& ev);
    void OnPaint(wxPaintEvent& ev);
    void OnWheel(wxMouseEvent& ev);
    void OnKey(wxKeyEvent& ev);
    void OnClick(wxMouseEvent& ev);

public:
    FormLoader(wxWindow* parent, SpellData*& spell_data, std::wstring config_path,
        wxWindowID id = wxID_ANY, const wxString& title = "Loading Spellcross Data...",
        const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize(850, 680),
        long style = wxBORDER_NONE | wxSTAY_ON_TOP);
    ~FormLoader() override;
};
