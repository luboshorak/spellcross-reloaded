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

// -----------------------------------------------------------------------------
// Original code from the Spellcross Map Editor project:
// Copyright (c) 2021-2025 Stanislav Maslan (MIT).
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#include "form_loader.h"
#include "app_identity.h"
#include "startup_log.h"
#include "app_version.h"
#include "game_menu_bar.h"
#include <wx/dcbuffer.h>
#include <wx/display.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <exception>
#include <typeinfo>
#include <wx/stdpaths.h>

#include <filesystem>
#include <vector>

#include "other.h"
#include "simpleini.h"
#include "spell_units.h"
#include <algorithm>
#include <string>

namespace
{
	std::filesystem::path ResolveConfiguredPath(const char* value,
		const std::filesystem::path& config_path,
		const std::filesystem::path& executable_dir)
	{
		namespace fs = std::filesystem;
		if (!value || !*value)
			return {};

		const fs::path configured = char2wstring(value);
		if (configured.is_absolute())
			return configured.lexically_normal();

		std::vector<fs::path> roots = {
			fs::current_path(),
			config_path.parent_path(),
			executable_dir
		};

		for (fs::path dir : { config_path.parent_path(), executable_dir })
		{
			for (;;)
			{
				roots.push_back(dir);
				const fs::path parent = dir.parent_path();
				if (parent.empty() || parent == dir)
					break;
				dir = parent;
			}
		}

		std::error_code ec;
		for (const auto& root : roots)
		{
			const fs::path candidate = (root / configured).lexically_normal();
			if (fs::exists(candidate, ec) && !ec)
				return candidate;
			ec.clear();
		}

		// Keep a deterministic path in diagnostics even when the item is missing.
		return (fs::current_path() / configured).lexically_normal();
	}
}


///////////////////////////////////////////////////////////////////////////

namespace
{
    constexpr int TotalStages = 21; // configuration + 18 SpellData stages + two auxiliary stages
    const wxColour Muted(85, 140, 72);
    const wxColour Warning(238, 170, 72);
    const wxColour Failed(246, 94, 78);

    wxString DisplayText(const std::string& value)
    {
        wxString result = wxString::FromUTF8(value.c_str());
        if (result.empty() && !value.empty())
            result = wxString(value.c_str(), wxConvISO8859_1);
        result.Replace("\n", " ");
        result.Replace("\r", " ");
        return result;
    }
}

FormLoader::FormLoader(wxWindow* parent, SpellData*& spell_data, std::wstring config_path,
    wxWindowID id, const wxString& title, const wxPoint& pos, const wxSize& size, long style)
    : wxDialog(parent, id, title, pos, size,
        (style & ~(wxCAPTION | wxCLOSE_BOX | wxSYSTEM_MENU | wxRESIZE_BORDER)) | wxBORDER_NONE),
      timer(this), terminalFont(spellcross_menu::MenuFont())
{
    spellcross_app::ApplyWindowIcon(this);
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetBackgroundColour(spellcross_menu::Background());
    const wxRect work = wxDisplay(0u).GetClientArea();
    const wxSize desired = FromDIP(size);
    SetClientSize(std::min(desired.x, work.width), std::min(desired.y, work.height));
    Centre(wxBOTH);
    Bind(wxEVT_PAINT, &FormLoader::OnPaint, this);
    Bind(wxEVT_TIMER, &FormLoader::OnTick, this, timer.GetId());
    Bind(wxEVT_MOUSEWHEEL, &FormLoader::OnWheel, this);
    Bind(wxEVT_LEFT_UP, &FormLoader::OnClick, this);
    Bind(wxEVT_CHAR_HOOK, &FormLoader::OnKey, this);
    Bind(wxEVT_CLOSE_WINDOW, &FormLoader::OnClose, this);

    const auto logPath = spellcross_startup_log::Begin(config_path, std::filesystem::current_path());
    UpdateList("Loading runtime configuration...");
    if (!logPath.empty()) {
        startupLogPath = wxString(logPath.wstring());
        const auto utf8 = startupLogPath.utf8_str();
        UpdateList(std::string("Startup log: ") + utf8.data());
    }
    else
        UpdateList("WARNING: Cannot create the startup log.");
    UpdateList(std::string("Build: ") + SPELLCROSS_VERSION_STRING);
    loader = std::thread([this, config_path, &spell_data]() {
        try { Loader(config_path, spell_data); }
        catch (const std::exception& error) {
            UpdateList(std::string("ERROR: Unhandled loader exception [") +
                typeid(error).name() + "]: " + error.what());
            LoaderExit(true);
        }
        catch (...) {
            UpdateList("ERROR: Unknown exception in the data loader.");
            LoaderExit(true);
        }
    });
    timer.Start(50);
}

FormLoader::~FormLoader()
{
    timer.Stop();
    if (loader.joinable()) loader.join();
}

void FormLoader::OnClose(wxCloseEvent& ev)
{
    if (!view.finished) {
        if (ev.CanVeto()) ev.Veto();
        return;
    }
    timer.Stop();
    if (loader.joinable()) loader.join();
    if (IsModal()) EndModal(view.failed ? 0 : 1);
}

void FormLoader::OnTick(wxTimerEvent&)
{
    const bool wasFailed = view.failed;
    {
        std::lock_guard<std::mutex> lock(mutex);
        view = shared;
    }
    ++pulse;
    if (view.finished && view.failed && !wasFailed) {
        clipboardStatus.clear();
        historyMode = true;
        historyFollow = true;
    }
    if (historyFollow)
        historyFirst = std::max(0, historyCount - historyVisible);
    if (follow)
        firstRow = std::max(0, static_cast<int>(view.stages.size()) - visibleRows);
    Refresh(false);
    if (view.finished && !view.failed && IsModal()) {
        Update(); // render the final real 100% before handing off to the game
        timer.Stop();
        if (loader.joinable()) loader.join();
        EndModal(1);
    }
}

void FormLoader::ScrollRows(int delta, bool home, bool end)
{
    int& first = historyMode ? historyFirst : firstRow;
    bool& following = historyMode ? historyFollow : follow;
    const int count = historyMode ? historyCount : static_cast<int>(view.stages.size());
    const int visible = historyMode ? historyVisible : visibleRows;
    const int maxRow = std::max(0, count - visible);
    first = home ? 0 : end ? maxRow : std::clamp(first + delta, 0, maxRow);
    following = first == maxRow;
    Refresh(false);
}

void FormLoader::ToggleHistory()
{
    historyMode = !historyMode;
    Refresh(false);
    Update(); // calculate wrapped history rows before the next navigation event
}

void FormLoader::CopyDiagnostics(bool pathOnly)
{
    if (pathOnly && startupLogPath.empty()) {
        clipboardStatus = "NO STARTUP LOG WAS CREATED";
        Refresh(false);
        return;
    }
    wxString text = startupLogPath;
    if (!pathOnly) {
        // Copy from a fresh snapshot so messages arriving between timer ticks
        // are not omitted. Never hold the worker mutex during clipboard calls.
        std::vector<std::string> messages;
        {
            std::lock_guard<std::mutex> lock(mutex);
            messages = shared.messages;
        }
        text = startupLogPath.empty() ? wxString("Startup log: not created\n") :
            wxString("Startup log: ") + startupLogPath + "\n";
        for (const auto& message : messages)
            text += DisplayText(message) + "\n";
    }
    if (wxTheClipboard->Open()) {
        const bool copied = wxTheClipboard->SetData(new wxTextDataObject(text));
        wxTheClipboard->Close();
        clipboardStatus = copied ? (pathOnly ? "LOG PATH COPIED" : "DIAGNOSTICS COPIED") :
            "CLIPBOARD COPY FAILED";
    } else {
        clipboardStatus = "CLIPBOARD UNAVAILABLE";
    }
    Refresh(false);
}

void FormLoader::OnWheel(wxMouseEvent& ev)
{
    if (ev.GetWheelRotation() != 0)
        ScrollRows(ev.GetWheelRotation() > 0 ? -3 : 3);
}

void FormLoader::OnKey(wxKeyEvent& ev)
{
    const int key = ev.GetKeyCode();
    if (view.finished && view.failed &&
        (key == WXK_ESCAPE || key == WXK_RETURN || key == WXK_NUMPAD_ENTER)) {
        Close();
        return;
    }
    if (key == WXK_F2 || key == WXK_TAB) {
        ToggleHistory();
        return;
    }
    if (key == WXK_F3) {
        CopyDiagnostics(true);
        return;
    }
    if (ev.ControlDown() && (key == 'C' || key == 'c')) {
        CopyDiagnostics(false);
        return;
    }
    if (key == WXK_UP || key == WXK_DOWN || key == WXK_PAGEUP || key == WXK_PAGEDOWN ||
        key == WXK_HOME || key == WXK_END) {
        const int visible = historyMode ? historyVisible : visibleRows;
        ScrollRows(key == WXK_UP ? -1 : key == WXK_DOWN ? 1 :
            key == WXK_PAGEUP ? -visible : visible, key == WXK_HOME, key == WXK_END);
        return;
    }
    if (key != WXK_ESCAPE) ev.Skip();
}

void FormLoader::OnClick(wxMouseEvent& ev)
{
    if (view.finished && view.failed && exitRect.Contains(ev.GetPosition())) Close();
    else if (historyRect.Contains(ev.GetPosition())) ToggleHistory();
    else if (logPathRect.Contains(ev.GetPosition())) CopyDiagnostics(true);
}

void FormLoader::OnPaint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC dc(this);
    const auto green = spellcross_menu::Text();
    const auto accent = spellcross_menu::Accent();
    const auto background = spellcross_menu::Background();
    const int w = GetClientSize().x, h = GetClientSize().y;
    const int pad = FromDIP(22), right = w - pad;
    dc.SetBackground(wxBrush(background));
    dc.Clear();
    dc.SetFont(terminalFont);
    const int line = std::max(FromDIP(21), dc.GetCharHeight() + FromDIP(4));
    const int row = line + FromDIP(7);
    auto text = [&](wxString value, int x, int y, int width, wxColour colour) {
        if (width <= 0) return;
        dc.SetTextForeground(colour);
        dc.SetClippingRegion(x, y, width, line);
        if (dc.GetTextExtent(value).x > width) {
            while (!value.empty() && dc.GetTextExtent(value + "...").x > width)
                value.RemoveLast();
            value += "...";
        }
        dc.DrawText(value, x, y);
        dc.DestroyClippingRegion();
    };
    auto rule = [&](int y) {
        dc.SetPen(wxPen(Muted));
        dc.DrawLine(pad, y, right, y);
    };
    auto bar = [&](int x, int y, int width, int height, int percent, bool active, bool error) {
        if (width < 4 || height < 4) return;
        dc.SetPen(wxPen(Muted));
        dc.SetBrush(wxBrush(wxColour(13, 35, 10)));
        dc.DrawRectangle(x, y, width, height);
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(error ? Failed : accent));
        const int inner = width - 4;
        if (percent >= 0) {
            const int fill = inner * std::clamp(percent, 0, 100) / 100;
            if (fill > 0) dc.DrawRectangle(x + 2, y + 2, fill, height - 4);
        } else if (active) {
            const int block = std::max(1, inner / 5);
            const int travel = inner - block;
            const int offset = travel ? (pulse * FromDIP(6)) % (2 * travel) : 0;
            dc.DrawRectangle(x + 2 + std::min(offset, 2 * travel - offset), y + 2, block, height - 4);
        }
    };
    dc.SetPen(wxPen(Muted, FromDIP(2)));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRectangle(1, 1, w - 2, h - 2);

    int y = pad;
    text("SPELLCROSS RELOADED  //  ALLIANCE COMMAND", pad, y, right-pad, green); y += line;
    text(wxString("BOOT SEQUENCE  /  BUILD ") + SPELLCROSS_VERSION_STRING, pad, y, right-pad, Muted); y += line;
    rule(y); y += FromDIP(9);

    int complete = 0;
    for (const auto& stage : view.stages) if (stage.complete) ++complete;
    int percent = 100 * complete / TotalStages;
    if (view.finished && !view.failed) percent = 100;
    else if (!view.stages.empty() && !view.stages.back().complete && view.stages.back().total)
        percent = static_cast<int>(100.0 * (complete +
            static_cast<double>(view.stages.back().done) / view.stages.back().total) / TotalStages);
    text(wxString::Format("SYSTEM INITIALIZATION  %02d/%02d  [%d%%]", complete, TotalStages, percent),
        pad, y, right-pad, green); y += line;
    bar(pad, y, right-pad, FromDIP(14), percent, false, view.failed); y += FromDIP(24);

    const int footer = h - pad - 5 * line - FromDIP(16);
    visibleRows = std::max(1, (footer - y - FromDIP(8)) / row);
    const int count = static_cast<int>(view.stages.size());
    const int maxRow = std::max(0, count - visibleRows);
    firstRow = follow ? maxRow : std::clamp(firstRow, 0, maxRow);
    if (historyMode) {
        // Wrap diagnostics instead of clipping the only copy of a warning.
        // Store all STEP messages, not the high-volume ITEM notifications.
        struct HistoryLine { wxString text; wxColour colour; };
        std::vector<HistoryLine> lines;
        const int width = std::max(1, right-pad);
        for (const auto& message : view.messages) {
            wxString remaining = DisplayText(message);
            wxString lower = remaining.Lower();
            const auto colour = lower.Contains("error:") || lower.Contains("failed!") ? Failed :
                lower.Contains("warning") || lower.Contains("not found") ||
                lower.Contains("missing") || lower.Contains("continuing") ? Warning : green;
            if (remaining.empty()) lines.push_back({remaining, colour});
            while (!remaining.empty()) {
                size_t length = remaining.length();
                if (dc.GetTextExtent(remaining).x > width) {
                    size_t lo = 1, hi = length;
                    while (lo < hi) {
                        const size_t mid = lo + (hi-lo+1)/2;
                        if (dc.GetTextExtent(remaining.Left(mid)).x <= width) lo = mid;
                        else hi = mid-1;
                    }
                    length = lo;
                }
                lines.push_back({remaining.Left(length), colour});
                remaining = remaining.Mid(length);
            }
        }
        historyCount = static_cast<int>(lines.size());
        historyVisible = std::max(1, (footer-y-FromDIP(8))/line);
        const int historyMax = std::max(0, historyCount-historyVisible);
        historyFirst = historyFollow ? historyMax : std::clamp(historyFirst, 0, historyMax);
        for (int i = historyFirst; i < historyCount && i < historyFirst+historyVisible; ++i) {
            text(lines[i].text, pad, y, width, lines[i].colour);
            y += line;
        }
    } else {
    const int barWidth = std::max(FromDIP(60), (right-pad) / 4);
    const int barX = right - barWidth - FromDIP(78);
    for (int i = firstRow; i < count && i < firstRow + visibleRows; ++i) {
        const auto& stage = view.stages[i];
        const bool active = i == count - 1 && !stage.complete;
        const bool failed = active && view.failed;
        const int progress = stage.complete ? 100 : stage.total
            ? static_cast<int>(100.0 * stage.done / stage.total) : -1;
        if (active) {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(spellcross_menu::Highlight()));
            dc.DrawRectangle(pad - FromDIP(5), y, right-pad+FromDIP(10), row);
        }
        text(wxString::Format("%02d > ", i+1) + DisplayText(stage.name), pad, y,
            barX-pad-FromDIP(8), failed ? Failed : green);
        bar(barX, y + FromDIP(5), barWidth, FromDIP(13), progress, active && !failed, failed);
        const wxString status = failed ? wxString("FAIL") : progress >= 0 ? wxString::Format("%3d%%", progress) : wxString("BUSY");
        text(status, barX+barWidth+FromDIP(10), y, FromDIP(68), failed ? Failed : green);
        y += row;
    }
    }
    rule(footer);
    y = footer + FromDIP(7);
    historyRect = wxRect(pad, y, right-pad, line);
    const int displayedCount = historyMode ? historyCount : count;
    const int displayedFirst = historyMode ? historyFirst : firstRow;
    const int displayedVisible = historyMode ? historyVisible : visibleRows;
    text(wxString(historyMode ? "DIAGNOSTICS" : "DATA CHANNEL") +
        wxString::Format("  %d-%d/%d  [F2: ", displayedCount ? displayedFirst+1 : 0,
            std::min(displayedCount, displayedFirst+displayedVisible), displayedCount) +
        (historyMode ? "STAGES]" : "HISTORY]"), pad, y, right-pad, accent); y += line;
    text("ITEM > " + DisplayText(view.item.empty() ? "--" : view.item), pad, y, right-pad, green); y += line;
    // Keep the familiar two-line live tail, but never discard the history.
    // On failure reserve its last line for the real log path.
    const size_t tail = view.failed ? 1 : 2;
    for (size_t i = view.messages.size() > tail ? view.messages.size()-tail : 0; i < view.messages.size(); ++i) {
        const auto& message = view.messages[i];
        text(DisplayText(message), pad, y, right-pad, view.failed ? Failed :
            message.find("WARNING") != std::string::npos ? Warning : Muted);
        y += line;
    }
    logPathRect = wxRect();
    if (view.failed) {
        logPathRect = wxRect(pad, y, right-pad, line);
        text(startupLogPath.empty() ? wxString("LOG > NOT CREATED") :
            wxString("LOG > ") + startupLogPath, pad, y, right-pad, Warning);
    }
    const int bottom = h - pad - line;
    exitRect = wxRect(right-FromDIP(150), bottom-FromDIP(2), FromDIP(150), line+FromDIP(4));
    if (view.failed) {
        const wxString status = !clipboardStatus.empty() ? clipboardStatus :
            startupLogPath.empty() ? wxString("BOOT FAILED / CTRL+C: COPY DIAGNOSTICS") :
            wxString("BOOT FAILED / F3: COPY PATH / CTRL+C: DIAGNOSTICS");
        text(status, pad, bottom, exitRect.x-pad-FromDIP(5), Failed);
        dc.SetPen(wxPen(Failed)); dc.SetBrush(*wxTRANSPARENT_BRUSH); dc.DrawRectangle(exitRect);
        text("[ EXIT / ESC ]", exitRect.x+FromDIP(6), bottom, exitRect.width-FromDIP(10), Failed);
    } else {
        text(!clipboardStatus.empty() ? clipboardStatus :
            view.finished ? wxString("SYSTEM ONLINE  //  READY") :
            wxString("SYSTEM INITIALIZING  //  STAND BY"), pad, bottom, right-pad, green);
    }
}


// -------------------------------------------------------------------------------------------------
// Data loader thread
// -------------------------------------------------------------------------------------------------
void FormLoader::Loader(std::wstring config_path,SpellData* &spell_data)
{
	spell_data = NULL;
	
	// try load config.ini
	CSimpleIniA ini;
	ini.SetUnicode();
	if(ini.LoadFile(config_path.c_str()) != SI_OK)
	{
		UpdateList("ERROR: Loading INI file failed!");
		LoaderExit(true);
		return;
	}

	const std::filesystem::path config_file = std::filesystem::absolute(config_path).lexically_normal();
	const std::filesystem::path exe_path =
		std::filesystem::path(::wxStandardPaths::Get().GetExecutablePath().ToStdWstring()).parent_path();

	// Legacy directory roots are kept as fallbacks for old configs and for
	// dynamic resources (videos, ad-hoc archive lookup). The actual core data
	// archives are now resolved individually from [FILES].
	wstring spelldata_path = ResolveConfiguredPath(ini.GetValue("SPELCROS", "spell_path", ""), config_file, exe_path).wstring();
	wstring spellcd_path = ResolveConfiguredPath(ini.GetValue("SPELCROS", "spellcd_path", ""), config_file, exe_path).wstring();
	wstring spec_folder = ResolveConfiguredPath(ini.GetValue("DATA", "spec_data_path", ""), config_file, exe_path).wstring();
	wstring units_aux_data_path = ResolveConfiguredPath(ini.GetValue("DATA", "units_aux_data_path", ""), config_file, exe_path).wstring();

	auto resolveSource = [&](const char* key, const std::wstring& legacyRoot, const wchar_t* legacyName, bool optional=false) -> std::wstring
	{
		const char* configured = ini.GetValue("FILES", key, "");
		if(configured && *configured)
			return ResolveConfiguredPath(configured, config_file, exe_path).wstring();
		if(optional)
			return {};
		if(!legacyRoot.empty())
			return (std::filesystem::path(legacyRoot) / legacyName).wstring();
		return {};
	};

	SpellDataFiles files;
	files.data_root = spelldata_path;
	files.cd_root = spellcd_path;
	files.common_fs = resolveSource("common_fs", spelldata_path, L"COMMON.FS");
	files.terrain_t11_fs = resolveSource("t11_fs", spelldata_path, L"T11.FS");
	files.terrain_pust_fs = resolveSource("pust_fs", spelldata_path, L"PUST.FS");
	files.terrain_devast_fs = resolveSource("devast_fs", spelldata_path, L"DEVAST.FS");
	files.units_fsu = resolveSource("units_fsu", spelldata_path, L"UNITS.FSU");
	files.texts_fs = resolveSource("texts_fs", spelldata_path, L"TEXTS.FS");
	files.info_fs = resolveSource("info_fs", spellcd_path, L"INFO.FS");
	files.samples_fs = resolveSource("samples_fs", spelldata_path, L"SAMPLES.FS", true);
	files.music_fs = resolveSource("music_fs", spelldata_path, L"MUSIC.FS", true);

	if(files.data_root.empty() && !files.common_fs.empty())
		files.data_root = std::filesystem::path(files.common_fs).parent_path().wstring();
	if(files.cd_root.empty() && !files.info_fs.empty())
		files.cd_root = std::filesystem::path(files.info_fs).parent_path().wstring();

	UpdateList("Resolved runtime sources:");
	UpdateList(string_format(" - config: %ls", config_file.wstring().c_str()));
	UpdateList(string_format(" - COMMON.FS: %ls", files.common_fs.c_str()));
	UpdateList(string_format(" - UNITS.FSU: %ls", files.units_fsu.c_str()));
	UpdateList(string_format(" - TEXTS.FS: %ls", files.texts_fs.c_str()));
	UpdateList(string_format(" - INFO.FS: %ls", files.info_fs.c_str()));
	UpdateList(string_format(" - SAMPLES.FS: %ls", files.samples_fs.empty() ? L"<disabled>" : files.samples_fs.c_str()));
	UpdateList(string_format(" - MUSIC.FS: %ls", files.music_fs.empty() ? L"<disabled>" : files.music_fs.c_str()));
	UpdateList(string_format(" - program data: %ls", spec_folder.c_str()));

    // Archives are configured individually. A stale COMMON.FS from another ISO
    // can silently supply English unit names beside Czech TEXTS.FS briefings.
    // Report divergent source folders instead of silently pretending one
    // "selected ISO" controls all game assets.
    if (!files.common_fs.empty() && !files.texts_fs.empty())
    {
        std::error_code sourceEc;
        const std::filesystem::path unitSource = std::filesystem::path(files.common_fs).parent_path();
        const std::filesystem::path textSource = std::filesystem::path(files.texts_fs).parent_path();
        const bool sameDirectory = std::filesystem::equivalent(unitSource, textSource, sourceEc);
        if (!sourceEc && !sameDirectory)
            UpdateList("WARNING: COMMON.FS and TEXTS.FS come from different directories. "
                "This can mix English unit names and Czech mission texts.");
    }

	// try load spellcross data
	try{
		spell_data = new SpellData(files,spec_folder,bind(&FormLoader::UpdateList,this,placeholders::_1),bind(&FormLoader::UpdateItem,this,placeholders::_1),
            bind(&FormLoader::UpdateProgress,this,placeholders::_1,placeholders::_2));
	}catch(const runtime_error& error){
		UpdateList(std::string(error.what()));
		LoaderExit(true);
		return;
	}
	
    // Show the selected original display-name resource separately from the
    // JEDNOTKY.DEF layout. The DEF name bytes are not localized in CZ retail.
    if (spell_data && spell_data->units)
    {
        UpdateList(string_format(" - JEDNOTKY.DEF layout: %s",
            spell_data->units->IsEnglish() ? "EN (207-byte records)" : "CZ (206-byte records)"));
        UpdateList(string_format(" - original unit name table: %s",
            (std::string("UNITS") + SpellLanguageExtension(spell_data->GetTextLanguage())).c_str()));
        for (int typeId = 0; typeId < 5; ++typeId)
        {
            if (auto* unit = spell_data->units->GetUnit(typeId))
            {
                const char* begin = unit->name;
                const char* end = std::find(begin, begin + sizeof(unit->name), '\0');
                const std::string rawName(begin, end);
                UpdateList(string_format(" - unit #%d display name: %s", typeId, rawName.c_str()));
            }
        }
    }

	// try load units.fsu aux metadata (optional)
	UpdateList("Loading units aux data...");
	if (spell_data->units_fsu->LoadAuxData(units_aux_data_path))
	{
		// OPTIONAL: don't kill the whole loader, just continue
		UpdateList(string_format(" - missing/failed, continuing without aux data (''%ls'')", units_aux_data_path.c_str()));

		// pokud máš nějaký flag, nastav ho:
		// spell_data->units_fsu->has_aux_data = false;

		// a hlavně NEVOLAT:
		// delete spell_data;
		// spell_data = NULL;
		// LoaderExit(true);
		// return;
	}
	else
	{
		UpdateList(" - OK");
	}


	// for each terrain load tile context
	UpdateList("Loading terrain context data...");
	size_t terrainDone = 0;
    UpdateProgress(0, spell_data->terrain.size());
	for(auto & terr : spell_data->terrain)
	{
		UpdateList(string_format(" - loading ''%s''...",terr->name.c_str()));

		// make INI section
		string sec_name = "TERRAIN::" + terr->name;

		// try to load context
		wstring cont_path = ResolveConfiguredPath(ini.GetValue(sec_name.c_str(), "context_path", ""), config_file, exe_path).wstring();
		if(terr->InitSpriteContext(cont_path))
		{
			UpdateList(string_format("   - context ''%ls'' not found...",cont_path.c_str()));
		}
		// try add special tools
		terr->AddSpecialTools();
        UpdateProgress(++terrainDone, spell_data->terrain.size());
	}			

	// exit
	LoaderExit();
}

// Worker-side updates: no GUI API calls, including from parallel sprite decoders.
void FormLoader::LoaderExit(bool hold)
{
    spellcross_startup_log::Write(hold ? "FAILED" : "COMPLETE",
        hold ? "Data loading stopped; waiting for Exit." : "Data loading finished.");
    std::lock_guard<std::mutex> lock(mutex);
    if (!hold && !shared.stages.empty()) shared.stages.back().complete = true;
    shared.finished = true;
    shared.failed = hold;
}

void FormLoader::UpdateItem(std::string text)
{
    spellcross_startup_log::Write("ITEM", text);
    std::lock_guard<std::mutex> lock(mutex);
    shared.item = std::move(text);
}

void FormLoader::UpdateProgress(size_t done, size_t total)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (shared.stages.empty() || !total) return;
    auto& stage = shared.stages.back();
    stage.total = total;
    // Parallel callbacks may arrive out of order.
    stage.done = std::max(stage.done, std::min(done, total));
}

void FormLoader::UpdateList(std::string text)
{
    spellcross_startup_log::Write("STEP", text);
    std::lock_guard<std::mutex> lock(mutex);
    // Top-level loader messages delimit real sequential stages. Indented
    // messages are diagnostics within the current stage, not extra work.
    if (text.size() >= 3 && text.compare(text.size()-3, 3, "...") == 0 &&
        (text.rfind("Loading ", 0) == 0 || text.rfind("Exporting ", 0) == 0)) {
        if (!shared.stages.empty()) shared.stages.back().complete = true;
        shared.stages.push_back({text});
        shared.item.clear();
    }
    else if (!text.empty() && text.front() == ' ' && text.size() >= 3 &&
        text.compare(text.size()-3, 3, "...") == 0) {
        shared.item.clear();
    }
    shared.messages.push_back(std::move(text));
    // Keep the full diagnostic history for the lifetime of the loader.
}
