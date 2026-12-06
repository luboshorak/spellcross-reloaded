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

#include "../form_level.h"
#include "level_internal.h"
#include "../../spellcross.h"
#include "../../other.h"
#include "../../game_menu_bar.h"
#include "../../strategic_ui_theme.h"
#include "../../game_dialogs.h"
#include "../../strategic_formation_bonus_rules.h"
#include "../../strategic_unit_timer_rules.h"
#include "../../strategic_hierarchy_layout.h"

#include <wx/dcbuffer.h>
#include <wx/choicdlg.h>
#include <wx/dnd.h>
#include <algorithm>
#include <set>
#include <utility>
#include <unordered_set>

using spellcross_level_detail::kCleanUiMargin;
using spellcross_level_detail::kCleanButtonHeight;
using spellcross_level_detail::kMapChromeW;
using spellcross_level_detail::kStrategicScreenH;

namespace
{
static bool endsWith(const std::string& s, const std::string& suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

    struct HierarchyDragData
    {
        bool valid = false;
        bool fromSlot = false;
        std::string slotId;
        std::string type;
        uint32_t commander_uid = 0; // for commanders
        int rank = -1; // for commanders
        wxString name;
    };

    HierarchyDragData ParseHierarchyDragData(const wxString& data)
    {
        HierarchyDragData parsed;
        wxArrayString tokens = wxSplit(data, ':', '\0');
        if (tokens.empty())
            return parsed;

        const wxString kind = tokens[0];

        // unit:<uid>:<name>
        // unit:<name>
        if (kind == "unit" && tokens.size() >= 2)
        {
            parsed.valid = true;
            parsed.type = "unit";
            if (tokens.size() >= 3)
            {
                long uid = 0;
                if (tokens[1].ToLong(&uid) && uid > 0)
                    parsed.commander_uid = static_cast<uint32_t>(uid); // reused as generic uid carrier for legacy drag payload parsing
                parsed.name = tokens[2];
            }
            else
            {
                parsed.name = tokens[1];
            }
            return parsed;
        }

        // commander:<uid>:<rank>:<name>
        // commander:<rank>:<name>  (backward compatibility)
        // commander:<name>         (very old compatibility)
        if (kind == "commander" && tokens.size() >= 2)
        {
            parsed.valid = true;
            parsed.type = "commander";
            if (tokens.size() >= 4)
            {
                long uid = 0;
                long r = -1;
                if (tokens[1].ToLong(&uid) && uid > 0)
                    parsed.commander_uid = (uint32_t)uid;
                if (tokens[2].ToLong(&r))
                    parsed.rank = (int)r;
                parsed.name = tokens[3];
            }
            else if (tokens.size() >= 3)
            {
                long r = -1;
                if (tokens[1].ToLong(&r))
                    parsed.rank = (int)r;
                parsed.name = tokens[2];
            }
            else
            {
                parsed.name = tokens[1];
            }
            return parsed;
        }

        // slot:<slotId>:<type>:<name>
        // slot:<slotId>:unit:<uid>:<name>
        // slot:<slotId>:commander:<uid>:<rank>:<name>
        // slot:<slotId>:commander:<rank>:<name>
        if (kind == "slot" && tokens.size() >= 4)
        {
            parsed.valid = true;
            parsed.fromSlot = true;
            parsed.slotId = tokens[1].ToStdString();
            parsed.type = tokens[2].ToStdString();

            if (parsed.type == "unit" && tokens.size() >= 5)
            {
                long uid = 0;
                if (tokens[3].ToLong(&uid) && uid > 0)
                    parsed.commander_uid = static_cast<uint32_t>(uid); // reused as generic uid carrier
                parsed.name = tokens[4];
            }
            else if (parsed.type == "commander" && tokens.size() >= 6)
            {
                long uid = 0;
                long r = -1;
                if (tokens[3].ToLong(&uid) && uid > 0)
                    parsed.commander_uid = (uint32_t)uid;
                if (tokens[4].ToLong(&r))
                    parsed.rank = (int)r;
                parsed.name = tokens[5];
            }
            else if (parsed.type == "commander" && tokens.size() >= 5)
            {
                long r = -1;
                if (tokens[3].ToLong(&r))
                    parsed.rank = (int)r;
                parsed.name = tokens[4];
            }
            else
            {
                parsed.name = tokens[3];
            }
            return parsed;
        }

        return parsed;
    }

    class HierarchySlotDropTarget : public wxTextDropTarget
    {
    public:
        HierarchySlotDropTarget(StrategicLevelFrame* owner, std::string slotId)
            : m_owner(owner)
            , m_slotId(std::move(slotId))
        {
        }

        bool OnDropText(wxCoord, wxCoord, const wxString& data) override
        {
            if (!m_owner)
                return false;
            m_owner->ApplyHierarchyDrop(m_slotId, data);
            return true;
        }

    private:
        StrategicLevelFrame* m_owner = nullptr;
        std::string m_slotId;
    };

    class HierarchyPoolDropTarget : public wxTextDropTarget
    {
    public:
        HierarchyPoolDropTarget(StrategicLevelFrame* owner, std::string type)
            : m_owner(owner)
            , m_type(std::move(type))
        {
        }

        bool OnDropText(wxCoord, wxCoord, const wxString& data) override
        {
            if (!m_owner)
                return false;
            HierarchyDragData parsed = ParseHierarchyDragData(data);
            if (!parsed.valid || !parsed.fromSlot || parsed.type != m_type)
                return false;
            m_owner->ClearHierarchySlot(parsed.slotId);
            return true;
        }

    private:
        StrategicLevelFrame* m_owner = nullptr;
        std::string m_type;
    };
}

wxTextDropTarget* spellcross_level_detail::MakeHierarchyPoolDropTarget(StrategicLevelFrame* owner, std::string type)
{
    return new HierarchyPoolDropTarget(owner, std::move(type));
}

void StrategicLevelFrame::BuildHierarchyPage(wxPanel* parent)
{
    auto* hs = new wxBoxSizer(wxVERTICAL);

    m_hierarchyBook = new wxSimplebook(parent, wxID_ANY);
    m_hierarchyBook->AddPage(BuildHierarchyBookPage(m_hierarchyBook, 1), "Page 1", true);
    m_hierarchyBook->AddPage(BuildHierarchyBookPage(m_hierarchyBook, 2), "Page 2", false);
    hs->Add(m_hierarchyBook, 1, wxALL | wxEXPAND, kCleanUiMargin);

    // Plain form control instead of an absolute-positioned button embedded in
    // the old HIERARCH artwork.
    auto* pageRow = new wxBoxSizer(wxHORIZONTAL);
    pageRow->AddStretchSpacer(1);
    m_btnHierarchyPageToggle = new spellcross_strategic_ui::Button(parent, wxID_ANY, "Part 2");
    m_btnHierarchyPageToggle->SetMinSize(wxSize(120, kCleanButtonHeight));
    m_btnHierarchyPageToggle->Bind(wxEVT_BUTTON, &StrategicLevelFrame::OnHierarchyTogglePage, this);
    pageRow->Add(m_btnHierarchyPageToggle, 0);
    hs->Add(pageRow, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, kCleanUiMargin);

    parent->SetSizer(hs);
}

wxPanel* StrategicLevelFrame::BuildHierarchyFormation(wxWindow* parent,
    const wxString& label,
    const wxColour& color,
    wxSizer* contents)
{
    auto* panel = new spellcross_strategic_ui::Panel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_THEME);

    auto* borderSizer = new wxBoxSizer(wxVERTICAL);
    auto* title = new wxStaticText(panel, wxID_ANY, label);
    wxFont titleFont = m_fontText;
    titleFont.SetWeight(wxFONTWEIGHT_BOLD);
    title->SetFont(titleFont);
    (void)color;
    borderSizer->Add(title, 0, wxALL, 7);
    borderSizer->Add(contents, 0, wxLEFT | wxRIGHT | wxBOTTOM, 7);
    panel->SetSizer(borderSizer);
    return panel;
}

wxPanel* StrategicLevelFrame::BuildHierarchySlot(wxWindow* parent,
    const wxString& placeholder,
    const std::string& slotId,
    const std::string& type)
{
    // Plain native slot; drag/drop and assignment behaviour are unchanged.
    const wxSize slotSize(180, 24);

    auto* panel = new spellcross_strategic_ui::Panel(parent, wxID_ANY, wxDefaultPosition, slotSize, wxBORDER_THEME);

    auto* label = new wxStaticText(panel, wxID_ANY, placeholder,
        wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
    label->SetFont(m_fontText);

    auto* sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(label, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 6);
    panel->SetSizer(sizer);

    RegisterHierarchySlot(slotId, type, label, placeholder);

    if (type == "commander")
    {
        // Commander slots: drag & drop from the commanders roster.
        panel->SetDropTarget(new HierarchySlotDropTarget(this, slotId));

        // Drag from label OR panel (move commander between slots)
        auto bindDrag = [this, slotId](wxWindow* w) {
            w->Bind(wxEVT_LEFT_DOWN, [this, slotId](wxMouseEvent& ev) {
                BeginHierarchySlotDrag(slotId, static_cast<wxWindow*>(ev.GetEventObject()));
                ev.Skip();
                });
            };
        bindDrag(label);
        bindDrag(panel);
    }
    else if (type == "unit")
    {
        // Unit slots:
        // - left click on empty slot => choose a unit instance from roster
        // - left click on filled slot => mark it as the commander's assigned unit
        // - right click => always open chooser (change/clear)
        auto bindHandlers = [this, slotId](wxWindow* w) {
            w->Bind(wxEVT_LEFT_UP, [this, slotId](wxMouseEvent& ev) {
                auto it = m_hierarchySlotIndex.find(slotId);
                if (it != m_hierarchySlotIndex.end())
                {
                    HierarchySlot& s = m_hierarchySlots[it->second];
                    if (s.unit_uid == 0)
                        ChooseUnitForHierarchySlot(slotId);
                    else
                        TryAssignCommanderToUnitSlot(slotId);
                }
                ev.Skip();
                });
            w->Bind(wxEVT_RIGHT_UP, [this, slotId](wxMouseEvent& ev) {
                ChooseUnitForHierarchySlot(slotId);
                ev.Skip();
                });
            };
        bindHandlers(label);
        bindHandlers(panel);
    }

    return panel;
}


wxWindow* StrategicLevelFrame::BuildHierarchyBookPage(wxWindow* parent, int brigadeIndex)
{
    // NOTE: We intentionally do NOT use nested sizers here.
    // The original Spellcross hierarchy screen is a hand-placed tree.
    // We mimic that by using a fixed canvas with absolute positions + painted connector lines.

    class HierarchyCanvas : public wxPanel
    {
    public:
        HierarchyCanvas(StrategicLevelFrame* owner, wxWindow* parent,
            wxColour frameCol, wxColour lineCol, const wxBitmap& background)
            : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
            , m_owner(owner)
            , m_frameCol(frameCol)
            , m_lineCol(lineCol)
            , m_background(background)
        {
            SetBackgroundColour(owner->m_palette.background);
            SetBackgroundStyle(wxBG_STYLE_PAINT);
            Bind(wxEVT_PAINT, &HierarchyCanvas::OnPaint, this);
            Bind(wxEVT_SIZE, &HierarchyCanvas::OnSize, this);
        }

        void AddLine(wxPoint a, wxPoint b) { m_lines.push_back({ a, b }); }

        void AddPlacedWindow(wxWindow* window, const wxRect& logicalRect)
        {
            if (!window)
                return;
            m_placements.push_back({ window, logicalRect });
            ApplyLayout();
        }

        void ApplyLayout()
        {
            const wxSize size = GetClientSize();
            if (size.x <= 0 || size.y <= 0)
                return;

            for (const auto& placement : m_placements)
            {
                if (!placement.window)
                    continue;
                const wxRect& r = placement.logicalRect;
                placement.window->SetSize(wxRect(
                    r.x * size.x / kMapChromeW,
                    r.y * size.y / kStrategicScreenH,
                    std::max(1, r.width * size.x / kMapChromeW),
                    std::max(1, r.height * size.y / kStrategicScreenH)));
            }
        }

    private:
        struct Placement
        {
            wxWindow* window = nullptr;
            wxRect logicalRect;
        };

        void OnSize(wxSizeEvent& ev)
        {
            ApplyLayout();
            m_scaledBackground = wxBitmap();
            ev.Skip();
            Refresh(false);
        }

        void OnPaint(wxPaintEvent&)
        {
            wxAutoBufferedPaintDC dc(this);
            dc.SetBackground(wxBrush(GetBackgroundColour()));
            dc.Clear();

            const wxSize size = GetClientSize();
            if (size.x <= 0 || size.y <= 0)
                return;

            if (m_background.IsOk())
            {
                if (!m_scaledBackground.IsOk() ||
                    m_scaledBackground.GetWidth() != size.x ||
                    m_scaledBackground.GetHeight() != size.y)
                {
                    m_scaledBackground = wxBitmap(m_background.ConvertToImage().Scale(
                        size.x, size.y, wxIMAGE_QUALITY_NEAREST));
                }
                if (m_scaledBackground.IsOk())
                    dc.DrawBitmap(m_scaledBackground, 0, 0, false);
                return; // the original asset already contains all tree lines
            }

            // Fallback for installations missing the original asset.
            dc.SetPen(wxPen(m_lineCol, 1));
            for (const auto& ln : m_lines)
            {
                dc.DrawLine(
                    ln.first.x * size.x / kMapChromeW,
                    ln.first.y * size.y / kStrategicScreenH,
                    ln.second.x * size.x / kMapChromeW,
                    ln.second.y * size.y / kStrategicScreenH);
            }
        }

        StrategicLevelFrame* m_owner = nullptr;
        wxColour m_frameCol;
        wxColour m_lineCol;
        wxBitmap m_background;
        wxBitmap m_scaledBackground;
        std::vector<std::pair<wxPoint, wxPoint>> m_lines;
        std::vector<Placement> m_placements;
    };

    // -------------------------------------------------------------------------
    // TUNING PARAMETERS (edit these only)
    // -------------------------------------------------------------------------
    struct Layout
    {
        // Native coordinates measured from HIERARCH.LZ after it is inserted at
        // (6,8) in VMH_FULL.  The four columns and seven command groups now sit
        // directly inside the rectangles painted by the DOS artwork.
        int canvasW = kMapChromeW;
        int canvasH = kStrategicScreenH;
        int canvasMargin = 0;

        int x_units = 12;
        int x_bcmd = 164;
        int x_rcmd = 217;
        int x_brig = 260;

        int unitSlotW = 146;
        int commandSlotW = 134;
        int brigadeSlotW = 136;
        int slotH = 18;
        int gapY = 5;
        int commandPairGapY = 2;

        int regTopY = 25;
        int regBlockHeight = 208;
        int regCommanderOffsetY = 75;
        int battalionPairGapY = 104;
        int unitsStackOffsetY = 0;
        int brigadeCommanderY = 207;

        // Connectors share the menu accents.
        wxColour frameCol = spellcross_strategic_ui::Border();
        wxColour lineCol = spellcross_menu::Accent();

        // Connector geometry tweaks (helps if you want junction-style later)
        int lineInset = 0; // e.g. 2..6 if you want lines not touching borders
    } L;

    // -------------------------------------------------------------------------
    // UI setup
    // -------------------------------------------------------------------------
    auto* page = new wxWindow(parent, wxID_ANY);

    // Do not paint the original HIERARCH artwork in the plain wx branch.
    wxBitmap hierarchyBackground;
    auto* canvas = new HierarchyCanvas(
        this, page, L.frameCol, L.lineCol, hierarchyBackground);
    canvas->SetMinSize(wxSize(1, 1));

    // Helper to place slot widgets at exact coordinates.
    auto place = [&](int x, int y, const wxString& ph, const std::string& id, const std::string& type) {
        wxPanel* p = BuildHierarchySlot(canvas, ph, id, type);
        const int width = (x == L.x_units) ? L.unitSlotW
            : ((x == L.x_brig) ? L.brigadeSlotW : L.commandSlotW);
        const wxRect rect(x, y, width, L.slotH);
        p->SetSize(rect);
        canvas->AddPlacedWindow(p, rect);
        return p;
        };

    // Derived helpers
    auto slotMidY = [&](int yTop) { return yTop + L.slotH / 2; };

    // Battalion blocks (4 per brigade page)
    const int battalionBase = (brigadeIndex - 1) * 4;

    // Place battalions stacked vertically (2 regiments, each has 2 battalions).
    auto battalionTopY = [&](int bLocal) {
        const int regLocal = bLocal / 2;  // 0 or 1
        const int inReg = bLocal % 2;  // 0 or 1
        const int regY = L.regTopY + regLocal * L.regBlockHeight;
        return regY + inReg * L.battalionPairGapY;
        };

    // -------------------------------------------------------------------------
    // Battalions: units + battalion commander + assigned unit
    // -------------------------------------------------------------------------
    for (int bLocal = 0; bLocal < 4; ++bLocal)
    {
        const int bIndex = battalionBase + bLocal + 1;
        const int y0 = battalionTopY(bLocal);

        // 4 unit slots
        for (int u = 0; u < 4; ++u)
        {
            const std::string id = "battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u + 1);
            const int y = y0 + L.unitsStackOffsetY + u * (L.slotH + L.gapY);
            place(L.x_units, y, "unit", id, "unit");
        }

        // Battalion pair is centred beside its four-unit stack in the
        // pre-painted HIERARCH.LZ openings.
        const int yCommander = y0 + 23;
        place(L.x_bcmd, yCommander, "commander",
            "battalion_" + std::to_string(bIndex) + "_commander", "commander");
        place(L.x_bcmd, yCommander + L.slotH + L.commandPairGapY, "?",
            "battalion_" + std::to_string(bIndex) + "_commander_unit", "unit");

        // connector: units stack -> battalion commander
        const int yMidUnits = y0 + L.unitsStackOffsetY + 1 * (L.slotH + L.gapY) + L.slotH / 2;
        canvas->AddLine(wxPoint(L.x_units + L.unitSlotW - L.lineInset, yMidUnits),
            wxPoint(L.x_bcmd + L.lineInset, yMidUnits));
    }

    // -------------------------------------------------------------------------
    // Regiments: one commander per 2 battalions
    // -------------------------------------------------------------------------
    for (int rLocal = 0; rLocal < 2; ++rLocal)
    {
        const int regimentIndex = (brigadeIndex - 1) * 2 + rLocal + 1;
        const int yReg = L.regTopY + rLocal * L.regBlockHeight + L.regCommanderOffsetY;

        place(L.x_rcmd, yReg, "commander",
            "regiment_" + std::to_string(regimentIndex) + "_commander", "commander");
        place(L.x_rcmd, yReg + L.slotH + L.commandPairGapY, "?",
            "regiment_" + std::to_string(regimentIndex) + "_unit", "unit");

        // connectors: both battalion commander nodes -> regiment commander
        const int b0 = rLocal * 2;
        const int b1 = rLocal * 2 + 1;
        const int y0 = battalionTopY(b0) + 23 + L.slotH / 2;
        const int y1 = battalionTopY(b1) + 23 + L.slotH / 2;

        const int xFrom = L.x_bcmd + L.commandSlotW - L.lineInset;
        const int xTo = L.x_rcmd + L.lineInset;
        const int yTo = yReg + L.slotH / 2;

        canvas->AddLine(wxPoint(xFrom, y0), wxPoint(xTo, yTo));
        canvas->AddLine(wxPoint(xFrom, y1), wxPoint(xTo, yTo));
    }

    // -------------------------------------------------------------------------
    // Brigade: commander per brigade page
    // -------------------------------------------------------------------------
    {
        const int yBrig = L.brigadeCommanderY;

        place(L.x_brig, yBrig, "commander",
            "brigade_" + std::to_string(brigadeIndex) + "_commander", "commander");
        place(L.x_brig, yBrig + L.slotH + L.commandPairGapY, "?",
            "brigade_" + std::to_string(brigadeIndex) + "_unit", "unit");

        // connectors: both regiment nodes -> brigade node
        const int xFrom = L.x_rcmd + L.commandSlotW - L.lineInset;
        const int xTo = L.x_brig + L.lineInset;

        const int yR0 = L.regTopY + 0 * L.regBlockHeight + L.regCommanderOffsetY + L.slotH / 2;
        const int yR1 = L.regTopY + 1 * L.regBlockHeight + L.regCommanderOffsetY + L.slotH / 2;

        canvas->AddLine(wxPoint(xFrom, yR0), wxPoint(xTo, yBrig + L.slotH / 2));
        canvas->AddLine(wxPoint(xFrom, yR1), wxPoint(xTo, yBrig + L.slotH / 2));
    }

    // Put canvas into scroller
    auto* s = new wxBoxSizer(wxVERTICAL);
    s->Add(canvas, 1, wxEXPAND | wxALL, L.canvasMargin);
    page->SetSizer(s);
    canvas->ApplyLayout();
    return page;
}



void StrategicLevelFrame::RegisterHierarchySlot(const std::string& slotId,
    const std::string& type,
    wxStaticText* label,
    const wxString& placeholder)
{
    HierarchySlot slot;
    slot.id = slotId;
    slot.type = type;
    slot.label = label;
    slot.placeholder = placeholder;
    slot.rank = -1;
    m_hierarchySlotIndex[slotId] = m_hierarchySlots.size();
    m_hierarchySlots.push_back(std::move(slot));
}

std::vector<StrategicLevelFrame::HierarchyPersistRec>
StrategicLevelFrame::CaptureHierarchyAssignments() const
{
    std::vector<HierarchyPersistRec> out;
    out.reserve(m_hierarchySlots.size());
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.commander_uid == 0 && slot.unit_uid == 0 && slot.assigned_unit_uid == 0)
            continue;
        HierarchyPersistRec rec;
        rec.slot_id = slot.id;
        rec.commander_uid = slot.commander_uid;
        rec.unit_uid = slot.unit_uid;
        rec.assigned_unit_uid = slot.assigned_unit_uid;
        out.push_back(std::move(rec));
    }
    return out;
}

void StrategicLevelFrame::RestoreHierarchyAssignments(
    const std::vector<HierarchyPersistRec>& records)
{
    // Reset without calling ClearHierarchySlot recursively; some records are
    // the paired commander-assignment unit slots and must be restored together.
    for (auto& slot : m_hierarchySlots)
    {
        slot.rank = -1;
        slot.commander_uid = 0;
        slot.commander_name.clear();
        slot.unit_uid = 0;
        slot.unit_display.clear();
        slot.assigned_unit_uid = 0;
        slot.assigned_unit_display.clear();
        if (slot.label)
            slot.label->SetLabel(slot.placeholder);
    }

    auto unitDisplay = [&](uint32_t uid) -> wxString
    {
        const int idx = FindUnitIndexByUid(uid);
        if (idx < 0 || idx >= static_cast<int>(m_playerUnits.size()))
            return {};
        if (idx < static_cast<int>(m_unitStates.size()) &&
            !m_unitStates[static_cast<size_t>(idx)].custom_name.empty())
        {
            return wxString::FromUTF8(
                m_unitStates[static_cast<size_t>(idx)].custom_name);
        }
        return GetUnitDisplayName(m_playerUnits[static_cast<size_t>(idx)].unit_id);
    };

    auto findCommander = [&](uint32_t uid) -> const CommanderRec*
    {
        for (const auto& c : m_playerCommanders)
            if (c.uid == uid)
                return &c;
        return nullptr;
    };

    // First restore unit and commander occupancy.
    // Legacy/hand-edited saves can reference the same officer in multiple
    // slots. One UID represents only one person; ambiguous duplicate slots
    // must stay empty rather than joining two names/entities (#156).
    std::unordered_set<uint32_t> restoredCommanderIds;
    for (const auto& rec : records)
    {
        const auto it = m_hierarchySlotIndex.find(rec.slot_id);
        if (it == m_hierarchySlotIndex.end())
            continue;
        HierarchySlot& slot = m_hierarchySlots[it->second];

        if (slot.type == "unit" && rec.unit_uid != 0)
        {
            const wxString display = unitDisplay(rec.unit_uid);
            if (!display.empty())
            {
                slot.unit_uid = rec.unit_uid;
                slot.unit_display = display;
                if (slot.label)
                    slot.label->SetLabel(display);
            }
        }
        else if (slot.type == "commander" && rec.commander_uid != 0)
        {
            const CommanderRec* c = findCommander(rec.commander_uid);
            if (c && restoredCommanderIds.insert(c->uid).second)
            {
                slot.commander_uid = c->uid;
                slot.rank = c->rank;
                slot.commander_name = c->name;
            }
        }
    }

    // Older saves can contain two different host UIDs. The assignment box
    // is what the player saw and selected. Fall back to the commander record
    // for saves that only recorded the assignment there.
    for (const auto& rec : records)
    {
        const auto it = m_hierarchySlotIndex.find(rec.slot_id);
        if (it == m_hierarchySlotIndex.end())
            continue;
        HierarchySlot& slot = m_hierarchySlots[it->second];
        if (slot.type != "commander" || slot.commander_uid == 0)
            continue;

        const std::string hostSlotId = slot.id.rfind("battalion_", 0) == 0
            ? slot.id + "_unit"
            : slot.id.substr(0, slot.id.size() - std::string("_commander").size()) + "_unit";
        const auto hostSlot = m_hierarchySlotIndex.find(hostSlotId);
        const uint32_t visibleUid = hostSlot == m_hierarchySlotIndex.end()
            ? 0 : m_hierarchySlots[hostSlot->second].unit_uid;
        const uint32_t hostUid = visibleUid != 0 ? visibleUid : rec.assigned_unit_uid;
        const wxString display = unitDisplay(hostUid);
        if (!display.empty())
        {
            slot.assigned_unit_uid = hostUid;
            slot.assigned_unit_display = display;
        }
    }

    for (auto& slot : m_hierarchySlots)
    {
        if (slot.type == "commander" && slot.commander_uid != 0)
            UpdateCommanderHierarchyLabel(slot.id);
        if (slot.label && slot.label->GetParent())
            slot.label->GetParent()->Layout();
    }
}


void StrategicLevelFrame::ApplyHierarchyDrop(const std::string& slotId, const wxString& data)
{
    auto it = m_hierarchySlotIndex.find(slotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    const HierarchySlot& slot = m_hierarchySlots[it->second];
    HierarchyDragData parsed = ParseHierarchyDragData(data);
    if (!parsed.valid)
        return;
    if (parsed.type != slot.type)
        return;

    bool applied = false;
    if (slot.type == "commander")
    {
        uint32_t cmdUid = parsed.commander_uid;
        int rank = parsed.rank;
        wxString name = parsed.name;

        if ((cmdUid == 0 || rank < 0 || name.empty()) && parsed.fromSlot)
        {
            auto its = m_hierarchySlotIndex.find(parsed.slotId);
            if (its != m_hierarchySlotIndex.end())
            {
                const HierarchySlot& src = m_hierarchySlots[its->second];
                if (src.type == "commander")
                {
                    if (cmdUid == 0)
                        cmdUid = src.commander_uid;
                    if (rank < 0)
                        rank = src.rank;
                    if (name.empty())
                        name = wxString::FromUTF8(src.commander_name);
                }
            }
        }

        if (cmdUid == 0 || rank < 0 || name.empty())
        {
            const std::string needle = name.ToStdString();
            for (const auto& c : m_playerCommanders)
            {
                if ((!needle.empty() && c.name == needle) && (rank < 0 || c.rank == rank))
                {
                    cmdUid = c.uid;
                    if (rank < 0)
                        rank = c.rank;
                    if (name.empty())
                        name = wxString::FromUTF8(c.name);
                    break;
                }
            }
        }

        applied = AssignCommanderToHierarchySlot(slotId, cmdUid, rank, name);
    }
    else
    {
        uint32_t uid = parsed.commander_uid;
        wxString display = parsed.name;

        if (parsed.fromSlot)
        {
            auto its = m_hierarchySlotIndex.find(parsed.slotId);
            if (its != m_hierarchySlotIndex.end())
            {
                const HierarchySlot& src = m_hierarchySlots[its->second];
                if (src.type == "unit")
                {
                    uid = src.unit_uid;
                    if (display.empty())
                        display = src.unit_display;
                }
            }
        }

        if ((uid == 0 || display.empty()) && !display.empty())
        {
            const auto items = GetRosterPickItems();
            for (const auto& rosterItem : items)
            {
                if (rosterItem.display == display || rosterItem.label == display)
                {
                    uid = rosterItem.uid;
                    display = rosterItem.display;
                    break;
                }
            }
        }

        applied = AssignUnitToHierarchySlot(slotId, uid, display);
    }

    if (applied && parsed.fromSlot && parsed.slotId != slotId)
        ClearHierarchySlot(parsed.slotId);
}

void StrategicLevelFrame::ClearHierarchySlot(const std::string& slotId)
{
    auto it = m_hierarchySlotIndex.find(slotId);
    if (it == m_hierarchySlotIndex.end())
        return;
    HierarchySlot& slot = m_hierarchySlots[it->second];

    if (slot.type == "unit")
    {
        // Clearing a unit slot should NOT wipe commander state.
        const uint32_t oldUid = slot.unit_uid;
        slot.unit_uid = 0;
        slot.unit_display.clear();
        slot.label->SetLabel(slot.placeholder);
        slot.label->GetParent()->Layout();

        // Removing a physical company also invalidates commander hosts at every
        // level above it. Clearing only a host reference affects that commander.
        if (oldUid != 0)
        {
            const std::string commanderId = GetCommanderSlotForUnitSlot(slotId);
            const bool physicalSlot = slotId.rfind("battalion_", 0) == 0 &&
                slotId.find("_unit_") != std::string::npos;
            for (auto& cs : m_hierarchySlots)
            {
                if (cs.type == "commander" && cs.assigned_unit_uid == oldUid &&
                    (physicalSlot || cs.id == commanderId))
                {
                    cs.assigned_unit_uid = 0;
                    cs.assigned_unit_display.clear();
                    UpdateCommanderHierarchyLabel(cs.id);
                }
            }
        }
        return;
    }

    // Commander slot: clear commander + its assignment.
    slot.label->SetLabel(slot.placeholder);
    slot.rank = -1;
    slot.commander_uid = 0;
    slot.commander_name.clear();
    slot.assigned_unit_uid = 0;
    slot.assigned_unit_display.clear();

    // Also clear the paired "assignment unit" slot (the "?" slot under commander nodes), if present.
    {
        std::string assignmentId;
        if (slotId.find("battalion_") == 0 && endsWith(slotId, "_commander"))
            assignmentId = slotId + "_unit"; // battalion_X_commander -> battalion_X_commander_unit
        else if (slotId.find("regiment_") == 0 && endsWith(slotId, "_commander"))
            assignmentId = slotId.substr(0, slotId.size() - std::string("_commander").size()) + "_unit";
        else if (slotId.find("brigade_") == 0 && endsWith(slotId, "_commander"))
            assignmentId = slotId.substr(0, slotId.size() - std::string("_commander").size()) + "_unit";

        if (!assignmentId.empty())
            ClearHierarchySlot(assignmentId);
    }
    slot.label->GetParent()->Layout();
}

const char* StrategicLevelFrame::GetUnitStatusIconAsset(size_t unitIndex) const
{
    if (unitIndex >= m_unitStates.size()) return nullptr;
    const auto& st = m_unitStates[unitIndex];
    if (st.cooldown_turns <= 0) return nullptr;
    if (st.cooldown_reason == 4) return "UF_BUY.ICO";
    if (st.pending_kind == 2 || st.pending_kind == 3 ||
        spellcross_strategy::HasPendingTechUpgrade(st.pending_upgrade_id) || st.cooldown_reason == 3)
        return "UF_UPGRD.ICO";
    if (st.pending_kind == 1 || st.cooldown_reason == 2) return "UF_RECRU.ICO";
    if (st.cooldown_reason == 1) return "UF_ATACK.ICO";
    return nullptr;
}

void StrategicLevelFrame::ClearOriginalHierarchyPoolSelection()
{
    m_originalHierarchyPoolSelectionKind = OriginalHierarchyPoolSelectionKind::None;
    m_originalHierarchySelectedUnitUid = 0;
    m_originalHierarchySelectedUnitDisplay.clear();
    m_originalHierarchySelectedCommanderUid = 0;
    m_originalHierarchySelectedCommanderRank = -1;
    m_originalHierarchySelectedCommanderName.clear();
}

bool StrategicLevelFrame::AssignCommanderToHierarchySlot(const std::string& commanderSlotId,
    uint32_t commanderUid,
    int rank,
    const wxString& commanderName)
{
    auto it = m_hierarchySlotIndex.find(commanderSlotId);
    if (it == m_hierarchySlotIndex.end())
        return false;

    HierarchySlot& slot = m_hierarchySlots[it->second];
    if (slot.type != "commander" || commanderUid == 0 || rank < 0 || commanderName.empty())
        return false;

    int requiredRank = 0;
    if (commanderSlotId.rfind("regiment_", 0) == 0)
        requiredRank = 3;
    else if (commanderSlotId.rfind("brigade_", 0) == 0)
        requiredRank = 6;

    if (rank < requiredRank)
    {
        spellcross_dialog_ui::ShowThemedMessage(
            wxString::Format("This commander needs at least %s for this slot.",
                requiredRank == 6 ? "MajGen." : requiredRank == 3 ? "Maj." : "any rank"),
            "Hierarchy", wxOK | wxICON_INFORMATION, this);
        return false;
    }

    // Re-selecting the same commander must not silently detach their host.
    if (slot.commander_uid == commanderUid)
        return true;

    for (auto& other : m_hierarchySlots)
    {
        if (other.id == commanderSlotId || other.type != "commander")
            continue;
        if (other.commander_uid == commanderUid)
        {
            ClearHierarchySlot(other.id);
            break;
        }
    }

    slot.rank = rank;
    slot.commander_uid = commanderUid;
    wxString baseName = commanderName;
    const wxString abbr = GetRankAbbrev(rank);
    if (baseName.StartsWith(abbr + " "))
        baseName = baseName.Mid(abbr.length() + 1);
    slot.commander_name = baseName.ToUTF8().data();
    slot.assigned_unit_uid = 0;
    slot.assigned_unit_display.clear();
    UpdateCommanderHierarchyLabel(commanderSlotId);
    return true;
}

bool StrategicLevelFrame::AssignUnitToHierarchySlot(const std::string& unitSlotId,
    uint32_t unitUid,
    const wxString& unitDisplay)
{
    auto it = m_hierarchySlotIndex.find(unitSlotId);
    if (it == m_hierarchySlotIndex.end())
        return false;

    HierarchySlot& slot = m_hierarchySlots[it->second];
    if (slot.type != "unit" || unitUid == 0 || unitDisplay.empty())
        return false;

    const int rosterIndex = FindUnitIndexByUid(unitUid);
    if (rosterIndex >= 0 && IsTemporaryUnitIndex(static_cast<size_t>(rosterIndex)))
    {
        spellcross_dialog_ui::ShowThemedMessage("Support units cannot be assigned to higher combat formations.",
            "Hierarchy", wxOK | wxICON_INFORMATION, this);
        return false;
    }

    auto endsWithLocal = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    };
    const bool isBattalionAssign = endsWithLocal(unitSlotId, "_commander_unit");
    const bool isRegimentAssign = (unitSlotId.rfind("regiment_", 0) == 0) && endsWithLocal(unitSlotId, "_unit");
    const bool isBrigadeAssign = (unitSlotId.rfind("brigade_", 0) == 0) && endsWithLocal(unitSlotId, "_unit");

    if (isBattalionAssign || isRegimentAssign || isBrigadeAssign)
    {
        const std::string commanderId = GetCommanderSlotForUnitSlot(unitSlotId);
        auto itc = m_hierarchySlotIndex.find(commanderId);
        if (itc == m_hierarchySlotIndex.end())
            return false;
        HierarchySlot& cslot = m_hierarchySlots[itc->second];
        if (cslot.type != "commander" || !cslot.label)
            return false;
        if (cslot.label->GetLabel() == cslot.placeholder)
        {
            spellcross_dialog_ui::ShowThemedMessage(
                "Assign a commander first, then choose which of their units they are part of.",
                "Hierarchy", wxOK | wxICON_INFORMATION, this);
            return false;
        }

        std::vector<std::string> candidateSlotIds;
        auto parseNumberBetween = [](const std::string& s, const std::string& pre, const std::string& suf, int& out) {
            if (s.rfind(pre, 0) != 0)
                return false;
            const size_t p = s.find(suf, pre.size());
            if (p == std::string::npos)
                return false;
            const std::string num = s.substr(pre.size(), p - pre.size());
            if (num.empty())
                return false;
            try { out = std::stoi(num); return true; }
            catch (...) { return false; }
        };

        if (isBattalionAssign)
        {
            int bIndex = 0;
            if (parseNumberBetween(unitSlotId, "battalion_", "_commander_unit", bIndex))
                for (int u = 1; u <= 4; ++u)
                    candidateSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
        }
        else if (isRegimentAssign)
        {
            int rIndex = 0;
            if (parseNumberBetween(unitSlotId, "regiment_", "_unit", rIndex))
            {
                const int brigadeIndex = (rIndex - 1) / 2 + 1;
                const int rLocal = (rIndex - 1) % 2;
                const int battalionBase = (brigadeIndex - 1) * 4;
                const int b0 = battalionBase + rLocal * 2 + 1;
                const int b1 = battalionBase + rLocal * 2 + 2;
                for (int u = 1; u <= 4; ++u)
                {
                    candidateSlotIds.push_back("battalion_" + std::to_string(b0) + "_unit_" + std::to_string(u));
                    candidateSlotIds.push_back("battalion_" + std::to_string(b1) + "_unit_" + std::to_string(u));
                }
            }
        }
        else if (isBrigadeAssign)
        {
            int brigIndex = 0;
            if (parseNumberBetween(unitSlotId, "brigade_", "_unit", brigIndex))
            {
                const int battalionBase = (brigIndex - 1) * 4;
                for (int b = 1; b <= 4; ++b)
                {
                    const int bIndex = battalionBase + b;
                    for (int u = 1; u <= 4; ++u)
                        candidateSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
                }
            }
        }

        bool found = false;
        for (const auto& sid : candidateSlotIds)
        {
            auto itu = m_hierarchySlotIndex.find(sid);
            if (itu == m_hierarchySlotIndex.end())
                continue;
            const HierarchySlot& us = m_hierarchySlots[itu->second];
            if (us.type == "unit" && us.unit_uid == unitUid)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            spellcross_dialog_ui::ShowThemedMessage(
                "The chosen unit is not present in this commander's subtree.\n\n"
                "Pick one of the units already placed directly under this commander.",
                "Hierarchy", wxOK | wxICON_INFORMATION, this);
            return false;
        }

        slot.unit_uid = unitUid;
        slot.unit_display = unitDisplay;
        slot.label->SetLabel(unitDisplay);
        slot.label->GetParent()->Layout();

        cslot.assigned_unit_uid = unitUid;
        cslot.assigned_unit_display = unitDisplay;
        UpdateCommanderHierarchyLabel(commanderId);
        return true;
    }

    // Retail allows companies to be arranged before a commander is appointed.
    // Membership alone grants no bonuses; activation still checks the host.
    const std::string commanderId = GetCommanderSlotForUnitSlot(unitSlotId);

    // Only the numbered battalion unit slots are real placements. The
    // commander assignment slots reference one of those same units and may
    // therefore legitimately carry the same UID.
    for (const auto& other : m_hierarchySlots)
    {
        const bool physicalSlot = other.type == "unit" &&
            other.id.rfind("battalion_", 0) == 0 &&
            other.id.find("_unit_") != std::string::npos;
        if (other.id == unitSlotId || !physicalSlot)
            continue;
        if (other.unit_uid != 0 && other.unit_uid == unitUid)
        {
            spellcross_dialog_ui::ShowThemedMessage(
                "This exact unit instance is already assigned elsewhere in the hierarchy.",
                "Hierarchy", wxOK | wxICON_INFORMATION, this);
            return false;
        }
    }

    const uint32_t oldUid = slot.unit_uid;
    if (oldUid != 0 && oldUid != unitUid)
        ClearHierarchySlot(unitSlotId);
    slot.unit_uid = unitUid;
    slot.unit_display = unitDisplay;
    slot.label->SetLabel(unitDisplay);
    slot.label->GetParent()->Layout();

    if (oldUid != 0 && oldUid != unitUid)
    {
        auto itc = m_hierarchySlotIndex.find(commanderId);
        if (itc != m_hierarchySlotIndex.end())
        {
            HierarchySlot& cs = m_hierarchySlots[itc->second];
            if (cs.type == "commander" && cs.assigned_unit_uid == oldUid)
            {
                cs.assigned_unit_uid = 0;
                cs.assigned_unit_display.clear();
                UpdateCommanderHierarchyLabel(commanderId);
            }
        }
    }

    TryAssignCommanderToUnitSlot(unitSlotId);
    return true;
}

bool StrategicLevelFrame::ApplyOriginalHierarchyPoolSelectionToSlot(const std::string& slotId)
{
    if (m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Commander)
        return AssignCommanderToHierarchySlot(slotId,
            m_originalHierarchySelectedCommanderUid,
            m_originalHierarchySelectedCommanderRank,
            m_originalHierarchySelectedCommanderName);
    if (m_originalHierarchyPoolSelectionKind == OriginalHierarchyPoolSelectionKind::Unit)
        return AssignUnitToHierarchySlot(slotId,
            m_originalHierarchySelectedUnitUid,
            m_originalHierarchySelectedUnitDisplay);
    return false;
}

void StrategicLevelFrame::BeginHierarchySlotDrag(const std::string& slotId, wxWindow* source)
{
    auto it = m_hierarchySlotIndex.find(slotId);
    if (it == m_hierarchySlotIndex.end())
        return;
    HierarchySlot& slot = m_hierarchySlots[it->second];
    if (slot.label->GetLabel() == slot.placeholder)
        return;
    wxTextDataObject dataObject(
        slot.type == "commander"
        ? wxString::Format("slot:%s:%s:%u:%d:%s", slot.id.c_str(), slot.type.c_str(),
            (unsigned)slot.commander_uid, slot.rank,
            slot.commander_name.empty() ? slot.label->GetLabel() : wxString::FromUTF8(slot.commander_name))
        : wxString::Format("slot:%s:%s:%u:%s", slot.id.c_str(), slot.type.c_str(),
            (unsigned)slot.unit_uid,
            slot.unit_display.empty() ? slot.label->GetLabel() : slot.unit_display));
    wxDropSource dropSource(dataObject, source);
    dropSource.DoDragDrop(wxDrag_CopyOnly);
}


std::vector<StrategicLevelFrame::RosterPickItem> StrategicLevelFrame::GetRosterPickItems() const
{
    std::vector<RosterPickItem> out;
    out.reserve(m_playerUnits.size());

    // Only permanent/core companies may be placed in higher formations.
    // Read directly from the strategic model rather than the visible wx list,
    // because the latter also contains support units used for mission selection.
    for (size_t i = 0; i < m_playerUnits.size(); ++i)
    {
        if (IsTemporaryUnitIndex(i) || i >= m_unitStates.size())
            continue;
        const uint32_t uid = m_unitStates[i].uid;
        if (uid == 0)
            continue;
        wxString display = GetUnitDisplayName(m_playerUnits[i].unit_id);
        if (!m_unitStates[i].custom_name.empty())
            display = wxString::FromUTF8(m_unitStates[i].custom_name);

        RosterPickItem item;
        item.uid = uid;
        item.display = display;
        item.label = wxString::Format("%s  [#%u]", display, (unsigned)uid);
        out.push_back(std::move(item));
    }
    return out;
}

std::string StrategicLevelFrame::GetCommanderSlotForUnitSlot(const std::string& unitSlotId) const
{
    // battalion_X_commander_unit -> battalion_X_commander
    // regiment_X_unit           -> regiment_X_commander
    // brigade_X_unit            -> brigade_X_commander
    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
        };

    // battalion_X_unit_N -> battalion_X_commander (unit slots are numbered, so they don't end with "_unit")
    {
        const std::string pre = "battalion_";
        const std::string mid = "_unit_";
        if (unitSlotId.rfind(pre, 0) == 0)
        {
            const size_t p = unitSlotId.find(mid);
            if (p != std::string::npos)
            {
                const std::string idx = unitSlotId.substr(pre.size(), p - pre.size());
                // idx should be numeric, but even if not, keep best-effort.
                return pre + idx + "_commander";
            }
        }
    }

    if (endsWith(unitSlotId, "_commander_unit"))
        return unitSlotId.substr(0, unitSlotId.size() - std::string("_unit").size());

    if (endsWith(unitSlotId, "_unit"))
    {
        std::string base = unitSlotId.substr(0, unitSlotId.size() - std::string("_unit").size());
        if (base.find("_commander") == std::string::npos)
            base += "_commander";
        return base;
    }

    return std::string();
}

void StrategicLevelFrame::ChooseCommanderForHierarchySlot(const std::string& commanderSlotId)
{
    auto it = m_hierarchySlotIndex.find(commanderSlotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& slot = m_hierarchySlots[it->second];
    if (slot.type != "commander")
        return;

    int requiredRank = 0;
    if (commanderSlotId.rfind("regiment_", 0) == 0)
        requiredRank = 3;
    else if (commanderSlotId.rfind("brigade_", 0) == 0)
        requiredRank = 6;

    wxArrayString choices;
    choices.Add("<none>");
    std::vector<const CommanderRec*> commanders;
    commanders.reserve(m_playerCommanders.size());
    for (const auto& c : m_playerCommanders)
    {
        if (c.rank < requiredRank)
            continue;
        commanders.push_back(&c);
        choices.Add(wxString::Format("%s %s  [#%u]",
            GetRankAbbrev(c.rank), wxString::FromUTF8(c.name), (unsigned)c.uid));
    }

    int selection = 0;
    if (slot.commander_uid != 0)
    {
        for (size_t i = 0; i < commanders.size(); ++i)
        {
            if (commanders[i]->uid == slot.commander_uid)
            {
                selection = static_cast<int>(i) + 1;
                break;
            }
        }
    }

    wxSingleChoiceDialog dlg(this,
        "Choose a commander for this formation:",
        "Assign Commander", choices);
    dlg.SetSelection(selection);
    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    const int picked = dlg.GetSelection();
    if (picked <= 0)
    {
        ClearHierarchySlot(commanderSlotId);
        return;
    }
    const size_t index = static_cast<size_t>(picked - 1);
    if (index >= commanders.size() || !commanders[index])
        return;

    const CommanderRec& commander = *commanders[index];
    AssignCommanderToHierarchySlot(commanderSlotId,
        commander.uid,
        commander.rank,
        wxString::FromUTF8(commander.name));
}

void StrategicLevelFrame::ChooseUnitForHierarchySlot(const std::string& unitSlotId)
{
    auto it = m_hierarchySlotIndex.find(unitSlotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& slot = m_hierarchySlots[it->second];
    if (slot.type != "unit")
        return;

    // Special case: assignment slot (the "?" slot under commander nodes). This slot must NOT
    // allow picking any roster unit. Instead, it selects ONE of the units already present in
    // the commander's subtree (4/8/16).
    {
        auto endsWith = [](const std::string& s, const std::string& suf) {
            return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
            };
        const bool isBattalionAssign = endsWith(unitSlotId, "_commander_unit");
        const bool isRegimentAssign = (unitSlotId.rfind("regiment_", 0) == 0) && endsWith(unitSlotId, "_unit");
        const bool isBrigadeAssign = (unitSlotId.rfind("brigade_", 0) == 0) && endsWith(unitSlotId, "_unit");
        if (isBattalionAssign || isRegimentAssign || isBrigadeAssign)
        {
            ChooseAssignedUnitForCommanderAssignmentSlot(unitSlotId);
            return;
        }
    }

    // If commander above is missing, still allow CLEARING a filled slot, but block ASSIGNING a new unit.
    const std::string commanderId = GetCommanderSlotForUnitSlot(unitSlotId);
    bool commanderPresent = true;
    if (!commanderId.empty())
    {
        auto itc = m_hierarchySlotIndex.find(commanderId);
        if (itc != m_hierarchySlotIndex.end())
        {
            const HierarchySlot& cslot = m_hierarchySlots[itc->second];
            if (cslot.label && cslot.label->GetLabel() == cslot.placeholder)
                commanderPresent = false;
        }
    }

    // The picker should only offer roster units that are genuinely free.
    // Higher-level commander assignment slots (battalion_X_commander_unit,
    // regiment_X_unit, brigade_X_unit) merely reference a company already
    // placed in a battalion and therefore must not count as a second use.
    auto isPhysicalHierarchyUnitSlot = [](const HierarchySlot& hs) {
        return hs.type == "unit" &&
            hs.id.rfind("battalion_", 0) == 0 &&
            hs.id.find("_unit_") != std::string::npos;
    };

    std::set<uint32_t> assignedUnitUids;
    for (const auto& hs : m_hierarchySlots)
    {
        if (hs.id == unitSlotId || !isPhysicalHierarchyUnitSlot(hs))
            continue;
        if (hs.unit_uid != 0)
            assignedUnitUids.insert(hs.unit_uid);
    }

    const auto allItems = GetRosterPickItems();
    std::vector<RosterPickItem> items;
    items.reserve(allItems.size());
    for (const auto& item : allItems)
    {
        // Keep the unit already occupying this slot visible so editing a filled
        // slot is stable; everything assigned to another physical slot is hidden.
        if (item.uid == slot.unit_uid || assignedUnitUids.count(item.uid) == 0)
            items.push_back(item);
    }

    wxArrayString choices;
    choices.Add("<none>");
    for (const auto& item : items)
        choices.Add(item.label);

    int sel = 0;
    if (slot.unit_uid != 0)
    {
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].uid == slot.unit_uid)
            {
                sel = (int)i + 1; // +1 due to <none>
                break;
            }
        }
    }

    wxSingleChoiceDialog dlg(
        this,
        "Choose a unit to assign under this commander:",
        "Assign Unit",
        choices);
    dlg.SetSelection(sel);

    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    const wxString picked = dlg.GetStringSelection();
    if (picked == "<none>")
    {
        ClearHierarchySlot(unitSlotId);
        return;
    }

    if (!commanderPresent)
    {
        spellcross_dialog_ui::ShowThemedMessage(
            "Assign a commander first, then choose a unit for this commander.\n\n"
            "(You can still remove an already assigned unit via <none>.)",
            "Hierarchy",
            wxOK | wxICON_INFORMATION,
            this);
        return;
    }

    // Resolve picked item -> uid
    uint32_t uid = 0;
    wxString display;
    for (const auto& it : items)
    {
        if (it.label == picked)
        {
            uid = it.uid;
            display = it.display;
            break;
        }
    }
    if (uid == 0 || display.empty())
        return;

    // Safety net: a physical company may occupy only one actual battalion
    // unit slot. Commander-host assignment slots are references to an already
    // placed company and intentionally share the same UID.
    for (const auto& other : m_hierarchySlots)
    {
        if (other.id == unitSlotId || !isPhysicalHierarchyUnitSlot(other))
            continue;
        if (other.unit_uid != 0 && other.unit_uid == uid)
        {
            spellcross_dialog_ui::ShowThemedMessage(
                "This exact unit instance is already assigned elsewhere in the hierarchy.",
                "Hierarchy",
                wxOK | wxICON_INFORMATION,
                this);
            return;
        }
    }

    AssignUnitToHierarchySlot(unitSlotId, uid, display);
}

void StrategicLevelFrame::ChooseAssignedUnitForCommanderAssignmentSlot(const std::string& assignmentSlotId)
{
    auto it = m_hierarchySlotIndex.find(assignmentSlotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& aslot = m_hierarchySlots[it->second];
    if (aslot.type != "unit")
        return;

    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
        };

    const bool isBattalionAssign = endsWith(assignmentSlotId, "_commander_unit");
    const bool isRegimentAssign = (assignmentSlotId.rfind("regiment_", 0) == 0) && endsWith(assignmentSlotId, "_unit");
    const bool isBrigadeAssign = (assignmentSlotId.rfind("brigade_", 0) == 0) && endsWith(assignmentSlotId, "_unit");

    // Identify owning commander slot
    const std::string commanderId = GetCommanderSlotForUnitSlot(assignmentSlotId);
    auto itc = m_hierarchySlotIndex.find(commanderId);
    if (itc == m_hierarchySlotIndex.end())
        return;
    HierarchySlot& cslot = m_hierarchySlots[itc->second];
    if (cslot.type != "commander" || !cslot.label)
        return;

    if (cslot.label->GetLabel() == cslot.placeholder)
    {
        spellcross_dialog_ui::ShowThemedMessage(
            "Assign a commander first, then choose which of their units they are part of.",
            "Hierarchy",
            wxOK | wxICON_INFORMATION,
            this);
        return;
    }

    // Gather candidate unit slots from the commander's subtree
    std::vector<std::string> candidateSlotIds;
    candidateSlotIds.reserve(16);

    auto parseNumberBetween = [](const std::string& s, const std::string& pre, const std::string& suf, int& out) {
        if (s.rfind(pre, 0) != 0)
            return false;
        const size_t p = s.find(suf, pre.size());
        if (p == std::string::npos)
            return false;
        const std::string num = s.substr(pre.size(), p - pre.size());
        if (num.empty())
            return false;
        try { out = std::stoi(num); return true; }
        catch (...) { return false; }
        };

    if (isBattalionAssign)
    {
        int bIndex = 0;
        if (parseNumberBetween(assignmentSlotId, "battalion_", "_commander_unit", bIndex))
        {
            for (int u = 1; u <= 4; ++u)
                candidateSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
        }
    }
    else if (isRegimentAssign)
    {
        int rIndex = 0;
        if (parseNumberBetween(assignmentSlotId, "regiment_", "_unit", rIndex))
        {
            const int brigadeIndex = (rIndex - 1) / 2 + 1;
            const int rLocal = (rIndex - 1) % 2; // 0/1 within brigade
            const int battalionBase = (brigadeIndex - 1) * 4;
            const int b0 = battalionBase + rLocal * 2 + 1;
            const int b1 = battalionBase + rLocal * 2 + 2;
            for (int u = 1; u <= 4; ++u)
            {
                candidateSlotIds.push_back("battalion_" + std::to_string(b0) + "_unit_" + std::to_string(u));
                candidateSlotIds.push_back("battalion_" + std::to_string(b1) + "_unit_" + std::to_string(u));
            }
        }
    }
    else if (isBrigadeAssign)
    {
        int brigIndex = 0;
        if (parseNumberBetween(assignmentSlotId, "brigade_", "_unit", brigIndex))
        {
            const int battalionBase = (brigIndex - 1) * 4;
            for (int b = 1; b <= 4; ++b)
            {
                const int bIndex = battalionBase + b;
                for (int u = 1; u <= 4; ++u)
                    candidateSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
            }
        }
    }

    struct Choice { uint32_t uid; wxString display; wxString label; };
    std::vector<Choice> choices;
    choices.reserve(candidateSlotIds.size());

    for (const auto& sid : candidateSlotIds)
    {
        auto itu = m_hierarchySlotIndex.find(sid);
        if (itu == m_hierarchySlotIndex.end())
            continue;
        const HierarchySlot& us = m_hierarchySlots[itu->second];
        if (us.type != "unit" || us.unit_uid == 0 || us.unit_display.empty())
            continue;
        Choice c;
        c.uid = us.unit_uid;
        c.display = us.unit_display;
        c.label = wxString::Format("%s  [#%u]", us.unit_display, (unsigned)us.unit_uid);
        choices.push_back(c);
    }

    wxArrayString pick;
    pick.Add("<none>");
    for (const auto& c : choices)
        pick.Add(c.label);

    int sel = 0;
    const uint32_t current = (cslot.assigned_unit_uid != 0) ? cslot.assigned_unit_uid : aslot.unit_uid;
    if (current != 0)
    {
        for (size_t i = 0; i < choices.size(); ++i)
        {
            if (choices[i].uid == current)
            {
                sel = (int)i + 1;
                break;
            }
        }
    }

    wxSingleChoiceDialog dlg(
        this,
        "Choose which unit this commander is part of (must be one of the units directly under them):",
        "Assign Commander",
        pick);
    dlg.SetSelection(sel);
    spellcross_strategic_ui::Apply(&dlg);
    if (dlg.ShowModal() != wxID_OK)
        return;

    const wxString picked = dlg.GetStringSelection();
    if (picked == "<none>")
    {
        // Clear assignment only
        aslot.unit_uid = 0;
        aslot.unit_display.clear();
        aslot.label->SetLabel(aslot.placeholder);
        cslot.assigned_unit_uid = 0;
        cslot.assigned_unit_display.clear();
        UpdateCommanderHierarchyLabel(commanderId);
        aslot.label->GetParent()->Layout();
        return;
    }

    uint32_t uid = 0;
    wxString display;
    for (const auto& c : choices)
    {
        if (c.label == picked)
        {
            uid = c.uid;
            display = c.display;
            break;
        }
    }
    if (uid == 0 || display.empty())
        return;

    // Set assignment slot + commander display
    aslot.unit_uid = uid;
    aslot.unit_display = display;
    aslot.label->SetLabel(display);
    aslot.label->GetParent()->Layout();

    cslot.assigned_unit_uid = uid;
    cslot.assigned_unit_display = display;
    UpdateCommanderHierarchyLabel(commanderId);
}


void StrategicLevelFrame::TryAssignCommanderToUnitSlot(const std::string& unitSlotId)
{
    auto it = m_hierarchySlotIndex.find(unitSlotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& us = m_hierarchySlots[it->second];
    if (us.type != "unit" || us.unit_uid == 0)
        return;

    const std::string commanderId = GetCommanderSlotForUnitSlot(unitSlotId);
    if (commanderId.empty())
        return;

    auto itc = m_hierarchySlotIndex.find(commanderId);
    if (itc == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& cs = m_hierarchySlots[itc->second];
    if (cs.type != "commander" || !cs.label)
        return;

    if (cs.commander_uid == 0)
        return;

    // Commander is assigned to ONE of its units (4/8/16 under them). This does NOT move/remove the unit anywhere.
    cs.assigned_unit_uid = us.unit_uid;
    cs.assigned_unit_display = us.unit_display;
    UpdateCommanderHierarchyLabel(commanderId);
}

void StrategicLevelFrame::UpdateCommanderHierarchyLabel(const std::string& commanderSlotId)
{
    auto it = m_hierarchySlotIndex.find(commanderSlotId);
    if (it == m_hierarchySlotIndex.end())
        return;

    HierarchySlot& cs = m_hierarchySlots[it->second];
    if (cs.type != "commander" || !cs.label)
        return;

    const std::string hostSlotId = cs.id.rfind("battalion_", 0) == 0
        ? cs.id + "_unit"
        : cs.id.substr(0, cs.id.size() - std::string("_commander").size()) + "_unit";
    const auto hostSlot = m_hierarchySlotIndex.find(hostSlotId);
    if (hostSlot != m_hierarchySlotIndex.end())
    {
        HierarchySlot& host = m_hierarchySlots[hostSlot->second];
        host.unit_uid = cs.assigned_unit_uid;
        host.unit_display = cs.assigned_unit_display;
        if (host.label)
            host.label->SetLabel(host.unit_uid != 0 ? host.unit_display : host.placeholder);
    }

    if (cs.commander_name.empty())
    {
        // Best effort fallback: try to parse label (may already include rank)
        cs.commander_name = cs.label->GetLabel().ToStdString();
    }

    wxString base = wxString::Format("%s %s", GetRankAbbrev(cs.rank), wxString::FromUTF8(cs.commander_name));
    // The host company already has its own slot below the commander.
    // Appending it to the commander's name makes higher-rank labels overrun
    // adjacent nodes and can visually join unrelated officers (#156).
    cs.label->SetLabel(base);
    cs.label->GetParent()->Layout();
}

void StrategicLevelFrame::OnHierarchyTogglePage(wxCommandEvent&)
{
    if (!m_hierarchyBook || !m_btnHierarchyPageToggle)
        return;

    size_t current = m_hierarchyBook->GetSelection();
    size_t next = current == 0 ? 1 : 0;
    m_hierarchyBook->SetSelection(next);
    m_btnHierarchyPageToggle->SetLabel(next == 0 ? "Part 2" : "Part 1");
}

void StrategicLevelFrame::OnRosterBeginDrag(wxListEvent& event)
{
    const long item = event.GetIndex();
    if (item < 0)
        return;
    wxString name = m_roster->GetItemText(item);
    if (name.empty())
        return;
    const uint32_t uid = static_cast<uint32_t>(m_roster->GetItemData(item));
    wxTextDataObject dataObject(wxString::Format("unit:%u:%s", (unsigned)uid, name));
    wxDropSource dropSource(dataObject, m_roster);
    dropSource.DoDragDrop(wxDrag_CopyOnly);
}

void StrategicLevelFrame::OnCommanderBeginDrag(wxListEvent& event)
{
    const long item = event.GetIndex();
    if (item < 0)
        return;

    wxString name = m_cmdRoster->GetItemText(item);
    if (name.empty())
        return;

    const uint32_t uid = (uint32_t)m_cmdRoster->GetItemData(item);
    int rank = 0;
    auto it = m_commanderRankByUid.find(uid);
    if (it != m_commanderRankByUid.end())
        rank = it->second;
    wxTextDataObject dataObject(wxString::Format("commander:%u:%d:%s", (unsigned)uid, rank, name));
    wxDropSource dropSource(dataObject, m_cmdRoster);
    dropSource.DoDragDrop(wxDrag_CopyOnly);
}

// ============================================================
// Mission unit selection
// ============================================================

std::vector<uint32_t> StrategicLevelFrame::GetUnitsUnderCommander(uint32_t commander_uid) const
{
    std::vector<uint32_t> result;
    if (commander_uid == 0)
        return result;

    // Find which hierarchy slot this commander is in
    std::string commanderSlotId;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type == "commander" && slot.commander_uid == commander_uid)
        {
            commanderSlotId = slot.id;
            break;
        }
    }
    if (commanderSlotId.empty())
        return result;

    // Determine the scope based on commander slot type (battalion/regiment/brigade)
    // battalion_X_commander -> 4 units (battalion_X_unit_1..4)
    // regiment_X_commander -> 8 units (2 battalions)
    // brigade_X_commander -> 16 units (4 battalions)

    std::vector<std::string> unitSlotIds;

    auto parseNumber = [](const std::string& s, const std::string& pre, const std::string& suf) -> int
        {
            if (s.rfind(pre, 0) != 0) return -1;
            size_t p = s.find(suf, pre.size());
            if (p == std::string::npos) return -1;
            std::string num = s.substr(pre.size(), p - pre.size());
            try { return std::stoi(num); }
            catch (...) { return -1; }
        };

    if (commanderSlotId.find("battalion_") == 0 && endsWith(commanderSlotId, "_commander"))
    {
        int bIndex = parseNumber(commanderSlotId, "battalion_", "_commander");
        if (bIndex > 0)
        {
            for (int u = 1; u <= 4; ++u)
                unitSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
        }
    }
    else if (commanderSlotId.find("regiment_") == 0 && endsWith(commanderSlotId, "_commander"))
    {
        int rIndex = parseNumber(commanderSlotId, "regiment_", "_commander");
        if (rIndex > 0)
        {
            int brigadeIndex = (rIndex - 1) / 2 + 1;
            int rLocal = (rIndex - 1) % 2;
            int battalionBase = (brigadeIndex - 1) * 4;
            int b0 = battalionBase + rLocal * 2 + 1;
            int b1 = battalionBase + rLocal * 2 + 2;
            for (int b : { b0, b1 })
            {
                for (int u = 1; u <= 4; ++u)
                    unitSlotIds.push_back("battalion_" + std::to_string(b) + "_unit_" + std::to_string(u));
            }
        }
    }
    else if (commanderSlotId.find("brigade_") == 0 && endsWith(commanderSlotId, "_commander"))
    {
        int brigIndex = parseNumber(commanderSlotId, "brigade_", "_commander");
        if (brigIndex > 0)
        {
            int battalionBase = (brigIndex - 1) * 4;
            for (int b = 1; b <= 4; ++b)
            {
                int bIndex = battalionBase + b;
                for (int u = 1; u <= 4; ++u)
                    unitSlotIds.push_back("battalion_" + std::to_string(bIndex) + "_unit_" + std::to_string(u));
            }
        }
    }

    // Collect unit UIDs from the slots
    for (const auto& slotId : unitSlotIds)
    {
        auto it = m_hierarchySlotIndex.find(slotId);
        if (it == m_hierarchySlotIndex.end())
            continue;
        const HierarchySlot& slot = m_hierarchySlots[it->second];
        if (slot.type == "unit" && slot.unit_uid != 0)
            result.push_back(slot.unit_uid);
    }

    return result;
}

StrategicLevelFrame::HierarchyBattleMeta StrategicLevelFrame::GetHierarchyBattleMeta(
    uint32_t unit_uid,
    const std::unordered_set<uint32_t>& participating_units) const
{
    HierarchyBattleMeta meta;
    if (unit_uid == 0 || participating_units.empty())
        return meta;

    auto parseNumberBetween = [](const std::string& s, const std::string& pre,
        const std::string& marker) -> int
    {
        if (s.rfind(pre, 0) != 0)
            return -1;
        const size_t p = s.find(marker, pre.size());
        if (p == std::string::npos)
            return -1;
        try { return std::stoi(s.substr(pre.size(), p - pre.size())); }
        catch (...) { return -1; }
    };

    int battalion = -1;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type != "unit" || slot.unit_uid != unit_uid)
            continue;
        if (slot.id.rfind("battalion_", 0) != 0 || slot.id.find("_unit_") == std::string::npos)
            continue;
        battalion = parseNumberBetween(slot.id, "battalion_", "_unit_");
        if (battalion > 0)
            break;
    }
    if (battalion <= 0)
        return meta;

    // Keep membership even when the formation is currently incomplete. The
    // tactical map needs this hidden identity so it can downgrade formations
    // dynamically after losses and restore them if an event unit returns.
    meta.formation_id = battalion;

    const int regiment = (battalion - 1) / 2 + 1;
    const int brigade = (battalion - 1) / 4 + 1;

    auto appendBattalionUnits = [&](int b, std::vector<uint32_t>& out)
    {
        for (int u = 1; u <= 4; ++u)
        {
            const std::string id = "battalion_" + std::to_string(b) + "_unit_" + std::to_string(u);
            auto it = m_hierarchySlotIndex.find(id);
            if (it == m_hierarchySlotIndex.end())
                continue;
            const HierarchySlot& s = m_hierarchySlots[it->second];
            if (s.unit_uid != 0)
                out.push_back(s.unit_uid);
        }
    };

    auto commanderHostParticipates = [&](const std::string& commanderId,
        const std::vector<uint32_t>& units,
        uint32_t& host_uid) -> bool
    {
        host_uid = 0;
        auto itc = m_hierarchySlotIndex.find(commanderId);
        if (itc == m_hierarchySlotIndex.end())
            return false;
        const HierarchySlot& commander = m_hierarchySlots[itc->second];
        if (commander.commander_uid == 0 || commander.assigned_unit_uid == 0)
            return false;

        host_uid = commander.assigned_unit_uid;
        bool hostInScope = false;
        for (uint32_t uid : units)
            if (uid != 0 && uid == host_uid) { hostInScope = true; break; }
        return hostInScope && participating_units.count(host_uid) != 0;
    };

    std::vector<uint32_t> battalionUnits;
    appendBattalionUnits(battalion, battalionUnits);
    std::vector<uint32_t> regimentUnits;
    {
        const int local = (regiment - 1) % 2;
        const int brigadeIndex = (regiment - 1) / 2 + 1;
        const int b0 = (brigadeIndex - 1) * 4 + local * 2 + 1;
        appendBattalionUnits(b0, regimentUnits);
        appendBattalionUnits(b0 + 1, regimentUnits);
    }
    std::vector<uint32_t> brigadeUnits;
    {
        const int base = (brigade - 1) * 4 + 1;
        for (int b = 0; b < 4; ++b)
            appendBattalionUnits(base + b, brigadeUnits);
    }

    uint32_t battalionHost = 0, regimentHost = 0, brigadeHost = 0;
    const bool battalionHostPresent = commanderHostParticipates(
        "battalion_" + std::to_string(battalion) + "_commander", battalionUnits, battalionHost);
    const bool regimentHostPresent = commanderHostParticipates(
        "regiment_" + std::to_string(regiment) + "_commander", regimentUnits, regimentHost);
    const bool brigadeHostPresent = commanderHostParticipates(
        "brigade_" + std::to_string(brigade) + "_commander", brigadeUnits, brigadeHost);

    if (battalionHostPresent && battalionHost == unit_uid)
        meta.commander_host_mask |= 0x01;
    if (regimentHostPresent && regimentHost == unit_uid)
        meta.commander_host_mask |= 0x02;
    if (brigadeHostPresent && brigadeHost == unit_uid)
        meta.commander_host_mask |= 0x04;

    auto battalionActive = [&](int b) -> bool
    {
        std::vector<uint32_t> units;
        appendBattalionUnits(b, units);
        uint32_t host = 0;
        if (!commanderHostParticipates("battalion_" + std::to_string(b) + "_commander", units, host))
            return false;
        std::unordered_set<uint32_t> present;
        for (uint32_t uid : units)
            if (uid != 0 && participating_units.count(uid) != 0)
                present.insert(uid);
        return present.size() >= 3;
    };

    auto regimentActive = [&](int r) -> bool
    {
        const int brigadeIndex = (r - 1) / 2 + 1;
        const int local = (r - 1) % 2;
        const int b0 = (brigadeIndex - 1) * 4 + local * 2 + 1;
        if (!battalionActive(b0) || !battalionActive(b0 + 1))
            return false;
        std::vector<uint32_t> units;
        appendBattalionUnits(b0, units);
        appendBattalionUnits(b0 + 1, units);
        uint32_t host = 0;
        return commanderHostParticipates("regiment_" + std::to_string(r) + "_commander", units, host);
    };

    auto brigadeActive = [&](int br) -> bool
    {
        const int r0 = (br - 1) * 2 + 1;
        if (!regimentActive(r0) || !regimentActive(r0 + 1))
            return false;
        std::vector<uint32_t> units;
        const int base = (br - 1) * 4 + 1;
        for (int b = 0; b < 4; ++b)
            appendBattalionUnits(base + b, units);
        uint32_t host = 0;
        return commanderHostParticipates("brigade_" + std::to_string(br) + "_commander", units, host);
    };

    // Highest *active* formation wins; levels do not stack. Keep this in
    // sync with tactical recalculation through the shared retail bonus table.
    if (battalionActive(battalion)) meta.formation_level = 1;
    if (regimentActive(regiment)) meta.formation_level = 2;
    if (brigadeActive(brigade)) meta.formation_level = 3;
    const auto bonus = spellcross_strategy::FormationBonusForLevel(meta.formation_level);
    meta.attack_bonus = bonus.attack;
    meta.defence_bonus = bonus.defence;

    meta.carries_commander = meta.commander_host_mask != 0;
    return meta;
}

bool StrategicLevelFrame::IsCommanderFormationActive(uint32_t commander_uid) const
{
    if (commander_uid == 0)
        return false;

    const HierarchySlot* commanderSlot = nullptr;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type == "commander" && slot.commander_uid == commander_uid)
        {
            commanderSlot = &slot;
            break;
        }
    }
    if (!commanderSlot || commanderSlot->assigned_unit_uid == 0)
        return false;

    std::unordered_set<uint32_t> participating;
    for (uint32_t uid : GetUnitsUnderCommander(commander_uid))
        if (uid != 0)
            participating.insert(uid);
    if (participating.empty())
        return false;

    const HierarchyBattleMeta meta = GetHierarchyBattleMeta(
        commanderSlot->assigned_unit_uid, participating);

    int requiredLevel = 1;
    if (commanderSlot->id.rfind("regiment_", 0) == 0)
        requiredLevel = 2;
    else if (commanderSlot->id.rfind("brigade_", 0) == 0)
        requiredLevel = 3;
    return meta.formation_level >= requiredLevel;
}

std::vector<uint32_t> StrategicLevelFrame::GetActiveFormationCommanderUids() const
{
    std::vector<uint32_t> result;
    result.reserve(m_playerCommanders.size());
    for (const auto& commander : m_playerCommanders)
    {
        if (commander.uid != 0 && IsCommanderFormationActive(commander.uid))
            result.push_back(commander.uid);
    }
    return result;
}

void StrategicLevelFrame::ToggleCommanderFormationForMission(uint32_t commander_uid)
{
    if (commander_uid == 0)
        return;

    const bool wasSelected = m_selectedCommandersForMission.count(commander_uid) > 0;
    const std::vector<uint32_t> units = GetUnitsUnderCommander(commander_uid);

    if (!wasSelected && !IsCommanderFormationActive(commander_uid))
    {
        spellcross_dialog_ui::ShowThemedMessage("This formation is not active yet.\n\n"
            "It needs the required subordinate units/formations and a living commander assigned to one of its units in Hierarchy.",
            "Select Formation", wxOK | wxICON_INFORMATION, this);
        return;
    }

    if (wasSelected)
    {
        m_selectedCommandersForMission.erase(commander_uid);
        for (uint32_t uid : units)
            m_selectedUnitsForMission.erase(uid);

        // A unit may still belong to another selected higher/lower formation.
        // Re-apply those selections so nested formation shortcuts do not fight.
        for (uint32_t otherCommander : m_selectedCommandersForMission)
        {
            for (uint32_t uid : GetUnitsUnderCommander(otherCommander))
                if (!IsRosterUidOnCooldown(uid))
                    m_selectedUnitsForMission.insert(uid);
        }
    }
    else
    {
        m_selectedCommandersForMission.insert(commander_uid);
        for (uint32_t uid : units)
            if (!IsRosterUidOnCooldown(uid))
                m_selectedUnitsForMission.insert(uid);
    }

    UpdateCommanderRosterSelectionVisuals();
    UpdateRosterSelectionVisuals();
    m_originalStrategicDirty = true;
    if (m_originalStrategicUi && m_originalStrategicPanel)
        m_originalStrategicPanel->Refresh(false);
}

std::vector<std::string> StrategicLevelFrame::GetHostedCommanderNames(uint32_t company_uid) const
{
    std::vector<std::string> names;
    if (!company_uid) return names;
    std::unordered_set<uint32_t> seen;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type != "commander" || !slot.commander_uid ||
            slot.assigned_unit_uid != company_uid || !seen.insert(slot.commander_uid).second)
            continue;
        for (const auto& commander : m_playerCommanders)
            if (commander.uid == slot.commander_uid)
            {
                names.push_back(wstring2stringCP895(wxString::FromUTF8(commander.name).ToStdWstring()));
                break;
            }
    }
    return names;
}

// The tactical Info screen uses the same live officer identities and
// retail HODNOSTI.CZ/ENG abbreviations as the strategic hierarchy. Keep
// the name-only accessor above for death messages; their retail template
// already supplies the prefix and must not unexpectedly gain a rank.
std::vector<std::string> StrategicLevelFrame::GetHostedCommanderLabels(uint32_t company_uid) const
{
    std::vector<std::string> labels;
    if (!company_uid) return labels;

    std::unordered_set<uint32_t> seen;
    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type != "commander" || !slot.commander_uid ||
            slot.assigned_unit_uid != company_uid ||
            !seen.insert(slot.commander_uid).second)
            continue;

        for (const auto& commander : m_playerCommanders)
        {
            if (commander.uid != slot.commander_uid) continue;
            const wxString label = GetRankAbbrev(commander.rank) + L" " +
                wxString::FromUTF8(commander.name);
            labels.push_back(wstring2stringCP895(label.ToStdWstring()));
            break;
        }
    }
    return labels;
}

void StrategicLevelFrame::RemoveCommandersHostedByDeadUnits(
    const std::unordered_set<uint32_t>& dead_uids)
{
    if (dead_uids.empty())
        return;

    std::unordered_set<uint32_t> deadCommanderUids;
    std::vector<std::string> commanderSlots;
    std::vector<std::string> unitSlots;

    for (const auto& slot : m_hierarchySlots)
    {
        if (slot.type == "commander")
        {
            if (slot.commander_uid != 0 && slot.assigned_unit_uid != 0 &&
                dead_uids.count(slot.assigned_unit_uid) != 0)
            {
                deadCommanderUids.insert(slot.commander_uid);
                commanderSlots.push_back(slot.id);
            }
        }
        else if (slot.type == "unit" && slot.unit_uid != 0 &&
            dead_uids.count(slot.unit_uid) != 0)
        {
            unitSlots.push_back(slot.id);
        }
    }

    // Clear commanders first. This also clears their paired '?' assignment slot.
    for (const auto& id : commanderSlots)
        ClearHierarchySlot(id);
    for (const auto& id : unitSlots)
        ClearHierarchySlot(id);

    if (!deadCommanderUids.empty())
    {
        m_playerCommanders.erase(
            std::remove_if(m_playerCommanders.begin(), m_playerCommanders.end(),
                [&](const CommanderRec& c) { return deadCommanderUids.count(c.uid) != 0; }),
            m_playerCommanders.end());

        for (uint32_t uid : deadCommanderUids)
        {
            m_selectedCommandersForMission.erase(uid);
            m_commanderRankByUid.erase(uid);
        }
    }
}
