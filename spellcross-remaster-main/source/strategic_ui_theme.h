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

#include "game_menu_bar.h"
#include <wx/listctrl.h>
#include <wx/textctrl.h>
#include <cmath>
#ifdef __WXMSW__
#include <commctrl.h>
#endif

// Presentation shared by the wx strategic pages. Native button identity,
// notifications, keyboard activation and enabled state remain intact.
namespace spellcross_strategic_ui
{
    inline wxColour Heading() { return wxColour(227, 233, 24); }
    inline wxColour Inactive() { return wxColour(115, 120, 124); }
    inline wxColour Border() { return wxColour(121, 128, 115); }

    inline void PaintGrid(wxDC& dc, wxWindow* window, bool highlighted = false)
    {
        dc.SetBackground(wxBrush(highlighted ? spellcross_menu::Highlight() : spellcross_menu::Background()));
        dc.Clear();
        dc.SetPen(wxPen(wxColour(19, 43, 14)));
        const int step = window->FromDIP(12);
        const auto size = window->GetClientSize();
        for (int x = window->FromDIP(8); x < size.x; x += step)
            dc.DrawLine(x, 1, x, size.y - 1);
        for (int y = window->FromDIP(8); y < size.y; y += step)
            dc.DrawLine(1, y, size.x - 1, y);
    }

    class Panel : public wxPanel
    {
    public:
        Panel(wxWindow* parent, wxWindowID id = wxID_ANY,
              const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxDefaultSize,
              long style = wxTAB_TRAVERSAL)
            : wxPanel(parent, id, pos, size, style)
        {
            SetBackgroundColour(spellcross_menu::Background());
            SetForegroundColour(spellcross_menu::Text());
            SetBackgroundStyle(wxBG_STYLE_PAINT);
            Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
                wxAutoBufferedPaintDC dc(this);
                PaintGrid(dc, this);
            });
        }
    };

    class Button final : public wxButton
    {
        void Paint(wxDC& dc, bool pressed, bool focused)
        {
            const bool hover = GetClientRect().Contains(ScreenToClient(wxGetMousePosition()));
            const bool active = IsEnabled() && (hover || pressed || GetFont().GetWeight() == wxFONTWEIGHT_BOLD);
            PaintGrid(dc, this, active);
            dc.SetPen(wxPen(IsEnabled() ? spellcross_menu::Accent() : Inactive()));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRectangle(GetClientRect());
            if (focused)
            {
                dc.SetPen(wxPen(Heading(), 1, wxPENSTYLE_DOT));
                dc.DrawRectangle(GetClientRect().Deflate(FromDIP(3)));
            }
            dc.SetFont(GetFont());
            dc.SetTextForeground(!IsEnabled() ? Inactive() : active ? Heading() : spellcross_menu::Text());
            wxRect text = GetClientRect().Deflate(FromDIP(7), FromDIP(3));
            if (pressed) text.Offset(1, 1);
            dc.SetClippingRegion(text);
            dc.DrawLabel(wxControl::GetLabelText(GetLabel()), text, wxALIGN_CENTER);
            dc.DestroyClippingRegion();
        }

    public:
        Button(wxWindow* parent, wxWindowID id, const wxString& label,
               const wxPoint& pos = wxDefaultPosition, const wxSize& size = wxDefaultSize,
               long style = 0)
            : wxButton(parent, id, label, pos, size, style)
        {
            SetFont(spellcross_menu::MenuFont());
            SetBackgroundColour(spellcross_menu::Background());
            SetForegroundColour(spellcross_menu::Text());
#ifdef __WXMSW__
            MakeOwnerDrawn();
#else
            Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
                wxPaintDC dc(this);
                Paint(dc, HasCapture() && wxGetMouseState().LeftIsDown(), HasFocus());
            });
#endif
            Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent& event) { Refresh(); event.Skip(); });
            Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& event) { Refresh(); event.Skip(); });
            Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) { Refresh(); event.Skip(); });
            Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) { Refresh(); event.Skip(); });
        }

#ifdef __WXMSW__
        bool MSWOnDraw(WXDRAWITEMSTRUCT* item) override
        {
            const auto* draw = reinterpret_cast<DRAWITEMSTRUCT*>(item);
            const auto size = GetClientSize();
            if (size.x <= 0 || size.y <= 0) return true;
            wxBitmap image(size.x, size.y);
            wxMemoryDC dc(image);
            Paint(dc, (draw->itemState & ODS_SELECTED) != 0, (draw->itemState & ODS_FOCUS) != 0);
            BitBlt(draw->hDC, 0, 0, size.x, size.y,
                reinterpret_cast<HDC>(dc.GetHDC()), 0, 0, SRCCOPY);
            return true;
        }
#endif
    };

    // A fully painted slider avoids the gray Win32 trackbar background which
    // ignores SetBackgroundColour on Windows. Mouse, keyboard, focus and the
    // usual wxEVT_SLIDER event remain available to audio/screen settings.
    class Slider final : public wxControl
    {
        int m_min = 0;
        int m_max = 100;
        int m_value = 0;
        bool m_dragging = false;

        int TrackLeft() const { return FromDIP(14); }
        int TrackRight() const { return (std::max)(TrackLeft() + 1, GetClientSize().x - FromDIP(58)); }
        void SetFromPointer(int x)
        {
            const int left = TrackLeft();
            const int right = TrackRight();
            const double fraction = static_cast<double>((std::clamp)(x, left, right) - left) /
                (std::max)(1, right - left);
            SetFromInput(m_min + static_cast<int>(std::lround(fraction * (m_max - m_min))));
        }
        void SetFromInput(int value)
        {
            value = (std::clamp)(value, m_min, m_max);
            if (value == m_value) return;
            m_value = value;
            Refresh(false);
            wxCommandEvent change(wxEVT_SLIDER, GetId());
            change.SetEventObject(this);
            change.SetInt(m_value);
            GetEventHandler()->ProcessEvent(change);
        }
        void OnPaint(wxPaintEvent&)
        {
            wxAutoBufferedPaintDC dc(this);
            PaintGrid(dc, this);
            const int left = TrackLeft();
            const int right = TrackRight();
            const int middle = GetClientSize().y / 2;
            const int span = (std::max)(1, m_max - m_min);
            const int thumb = left + static_cast<int>(
                static_cast<double>(m_value - m_min) * (right - left) / span);

            dc.SetPen(wxPen(Border(), FromDIP(3)));
            dc.DrawLine(left, middle, right, middle);
            dc.SetPen(wxPen(spellcross_menu::Accent(), FromDIP(3)));
            dc.DrawLine(left, middle, thumb, middle);
            dc.SetBrush(wxBrush(HasFocus() ? Heading() : spellcross_menu::Accent()));
            dc.SetPen(wxPen(spellcross_menu::Background()));
            dc.DrawRectangle(thumb - FromDIP(6), middle - FromDIP(10),
                FromDIP(12), FromDIP(20));
            if (HasFocus())
            {
                dc.SetPen(wxPen(Heading(), 1, wxPENSTYLE_DOT));
                dc.SetBrush(*wxTRANSPARENT_BRUSH);
                dc.DrawRectangle(GetClientRect().Deflate(FromDIP(2)));
            }
            dc.SetFont(GetFont());
            dc.SetTextForeground(spellcross_menu::Text());
            const wxRect valueRect(right + FromDIP(8), 0,
                (std::max)(FromDIP(28), GetClientSize().x - right - FromDIP(10)),
                GetClientSize().y);
            dc.DrawLabel(wxString::Format("%d", m_value), valueRect,
                wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
        }

    public:
        Slider(wxWindow* parent, wxWindowID id, int value, int min_value,
            int max_value, const wxSize& size = wxDefaultSize)
            : wxControl(parent, id, wxDefaultPosition,
                size == wxDefaultSize ? wxSize(340, 38) : size,
                wxBORDER_NONE)
        {
            m_min = min_value;
            m_max = (std::max)(min_value + 1, max_value);
            m_value = (std::clamp)(value, m_min, m_max);
            SetMinSize(wxSize(FromDIP(180), FromDIP(36)));
            SetFont(spellcross_menu::MenuFont());
            SetBackgroundColour(spellcross_menu::Background());
            SetForegroundColour(spellcross_menu::Text());
            SetBackgroundStyle(wxBG_STYLE_PAINT);
            Bind(wxEVT_PAINT, &Slider::OnPaint, this);
            Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
                SetFocus();
                m_dragging = true;
                if (!HasCapture()) CaptureMouse();
                SetFromPointer(e.GetX());
            });
            Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
                if (m_dragging && e.LeftIsDown()) SetFromPointer(e.GetX());
            });
            Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
                if (m_dragging) SetFromPointer(e.GetX());
                m_dragging = false;
                if (HasCapture()) ReleaseMouse();
            });
            Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) {
                m_dragging = false;
            });
            Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
                int next = m_value;
                switch (e.GetKeyCode())
                {
                case WXK_LEFT: case WXK_DOWN: --next; break;
                case WXK_RIGHT: case WXK_UP: ++next; break;
                case WXK_PAGEUP: next += (std::max)(1, (m_max - m_min) / 10); break;
                case WXK_PAGEDOWN: next -= (std::max)(1, (m_max - m_min) / 10); break;
                case WXK_HOME: next = m_min; break;
                case WXK_END: next = m_max; break;
                default: e.Skip(); return;
                }
                SetFromInput(next);
            });
            Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& e) { Refresh(false); e.Skip(); });
            Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& e) { Refresh(false); e.Skip(); });
        }
        int GetValue() const { return m_value; }
        void SetValue(int value)
        {
            m_value = (std::clamp)(value, m_min, m_max);
            Refresh(false);
        }
    };

    // The native Windows header accepts text attributes but still paints a
    // white themed background. Draw its cells without changing list behaviour.
    class List final : public wxListCtrl
    {
    public:
        using wxListCtrl::wxListCtrl;

#ifdef __WXMSW__
    protected:
        bool MSWOnNotify(int id, WXLPARAM param, WXLPARAM* result) override
        {
            const auto* notification = reinterpret_cast<NMHDR*>(param);
            const auto header = ListView_GetHeader(reinterpret_cast<HWND>(GetHandle()));
            if (notification->hwndFrom == header && notification->code == NM_CUSTOMDRAW)
            {
                const auto* draw = reinterpret_cast<NMCUSTOMDRAW*>(param);
                if (draw->dwDrawStage == CDDS_PREPAINT)
                {
                    *result = CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
                    return true;
                }
                if (draw->dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    const int width = draw->rc.right - draw->rc.left;
                    const int height = draw->rc.bottom - draw->rc.top;
                    if (width > 0 && height > 0)
                    {
                        wxBitmap image(width, height);
                        wxMemoryDC dc(image);
                        dc.SetBackground(wxBrush(spellcross_menu::Highlight()));
                        dc.Clear();
                        dc.SetPen(wxPen(Border()));
                        dc.DrawLine(width - 1, 0, width - 1, height);
                        dc.DrawLine(0, height - 1, width, height - 1);
                        wxListItem column;
                        column.SetMask(wxLIST_MASK_TEXT | wxLIST_MASK_FORMAT);
                        GetColumn(static_cast<int>(draw->dwItemSpec), column);
                        dc.SetFont(GetFont());
                        dc.SetTextForeground(spellcross_menu::Accent());
                        const wxRect text(FromDIP(7), 0, std::max(1, width - FromDIP(14)), height);
                        dc.SetClippingRegion(text);
                        const int align = column.GetAlign() == wxLIST_FORMAT_RIGHT ? wxALIGN_RIGHT
                            : column.GetAlign() == wxLIST_FORMAT_CENTER ? wxALIGN_CENTER_HORIZONTAL : wxALIGN_LEFT;
                        dc.DrawLabel(column.GetText(), text, align | wxALIGN_CENTER_VERTICAL);
                        BitBlt(draw->hdc, draw->rc.left, draw->rc.top, width, height,
                            reinterpret_cast<HDC>(dc.GetHDC()), 0, 0, SRCCOPY);
                    }
                    *result = CDRF_SKIPDEFAULT;
                    return true;
                }
                if (draw->dwDrawStage == CDDS_POSTPAINT)
                {
                    RECT empty;
                    ::GetClientRect(header, &empty);
                    int last = 0;
                    for (int column = 0; column < GetColumnCount(); ++column)
                    {
                        RECT cell;
                        if (Header_GetItemRect(header, column, &cell)) last = std::max(last, static_cast<int>(cell.right));
                    }
                    empty.left = last;
                    const auto colour = spellcross_menu::Background();
                    HBRUSH brush = CreateSolidBrush(RGB(colour.Red(), colour.Green(), colour.Blue()));
                    FillRect(draw->hdc, &empty, brush);
                    DeleteObject(brush);
                    *result = CDRF_DODEFAULT;
                    return true;
                }
            }
            return wxListCtrl::MSWOnNotify(id, param, result);
        }
#endif
    };

    inline void Apply(wxWindow* window)
    {
        wxFont font = spellcross_menu::MenuFont();
        font.SetWeight(window->GetFont().GetWeight());
        window->SetFont(font);
        window->SetBackgroundColour(spellcross_menu::Background());
        window->SetForegroundColour(window->GetFont().GetWeight() == wxFONTWEIGHT_BOLD
            ? Heading() : spellcross_menu::Text());
        if (auto* list = dynamic_cast<wxListCtrl*>(window))
        {
            list->SetTextColour(spellcross_menu::Text());
            list->SetHeaderAttr(wxItemAttr(spellcross_menu::Accent(),
                spellcross_menu::Background(), spellcross_menu::MenuFont()));
        }
        if (auto* text = dynamic_cast<wxTextCtrl*>(window))
            text->SetDefaultStyle(wxTextAttr(spellcross_menu::Text(), spellcross_menu::Background()));
        for (auto* child : window->GetChildren())
            Apply(child);
        if (auto* dialog = dynamic_cast<wxDialog*>(window))
            if (dialog->GetSizer()) dialog->GetSizer()->Fit(dialog);
        window->Refresh();
    }
}
