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
    wxRect exitRect, historyRect, logPathRect;
    wxString startupLogPath, clipboardStatus;
    bool historyMode = false, historyFollow = true;
    int historyFirst = 0, historyVisible = 1, historyCount = 0;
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
    void ToggleHistory();
    void CopyDiagnostics(bool pathOnly);
    void ScrollRows(int delta, bool home = false, bool end = false);

public:
    FormLoader(wxWindow* parent, SpellData*& spell_data, std::wstring config_path,
        wxWindowID id = wxID_ANY, const wxString& title = "Loading Spellcross Data...",
        const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxSize(850, 680),
        long style = wxBORDER_NONE | wxSTAY_ON_TOP);
    ~FormLoader() override;
};
