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

#include "form_map_units_list.h"
#include "other.h"

#include <wx/rawbmp.h>
#include <wx/msgdlg.h>
#include <filesystem>
#include <stdexcept>
#include <algorithm>


FormMapUnits::FormMapUnits(wxPanel* parent,wxWindowID win_id,SpellData* spell_data,SpellMap* spell_map)
{
    canvas = parent;
    m_win_id = win_id;
    m_spelldata = spell_data;
    m_spellmap = spell_map;
    
    // no unit selected yet
    m_unit = NULL;

    // make centered grid of panels
    grid = new wxGridSizer(1,1,PANEL_SPACING,PANEL_SPACING);
    sizer = new wxBoxSizer(wxVERTICAL);    
    //sizer->AddStretchSpacer(1);
    sizer->AddSpacer(TOP_Y_GAP);
    sizer->Add(grid, 0,wxALL|wxALIGN_CENTER);
    sizer->AddStretchSpacer(1);
    sizer->AddSpacer(HUD_Y_GAP);
    canvas->SetSizer(sizer);
    canvas->Layout();
    canvas->Bind(wxEVT_SIZE, &FormMapUnits::OnResizeCanvas, this);
    canvas->Bind(wxEVT_KEY_UP,&FormMapUnits::OnCanvasKey,this);
    //canvas->SetFocus();
    
    // initialize grid
    wxSizeEvent szrev;
    OnResizeCanvas(szrev);

    // darken map
    m_spellmap->SetRenderFilter(m_spellmap->terrain->filter.darker);
}

// cleanup
FormMapUnits::~FormMapUnits()
{               
    canvas->Unbind(wxEVT_SIZE,&FormMapUnits::OnResizeCanvas,this);
    canvas->Unbind(wxEVT_KEY_UP,&FormMapUnits::OnCanvasKey,this);

    grid->Clear(true);
    sizer->Clear(true);    
    canvas->SetSizer(NULL,true);    
    canvas->SetFocus();
}

// on key press
void FormMapUnits::OnCanvasKey(wxKeyEvent &ev)
{
    // map filte to idle
    m_spellmap->SetRenderFilter(NULL);

    // close list
    wxQueueEvent(canvas->GetParent(),new wxCloseEvent(wxEVT_CLOSE_WINDOW,m_win_id));
}

// on canvas resize
void FormMapUnits::OnResizeCanvas(wxSizeEvent& ev)
{
    // loose old grid stuff
    grid->Clear(true);

    // panel backgroud
    auto back = m_spelldata->gres.wm_map_units_list;

    // get canvas max size
    auto parent_rect = canvas->GetClientRect();
    int surf_x = parent_rect.width;
    int surf_y = parent_rect.height - HUD_Y_GAP;     

    // list of current map units
    std::vector<MapUnit*> units_list = m_spellmap->units;    
    if(!m_spellmap->isGameMode())
    {
        // in edit mode, include event units
        for(auto & evt : m_spellmap->events->GetEvents())
            for(auto & unit : evt->units)
                units_list.push_back(unit.unit);
    }
    int count = units_list.size();

    // max number of elements
    int cnt_x = floor(surf_x/(back->x_size + PANEL_SPACING));
    int cnt_y = floor((surf_y)/(back->y_size + PANEL_SPACING));
    grid->SetCols(cnt_x);
    grid->SetRows((std::min)((int)ceil((double)count/cnt_x),cnt_y));

    // generate panels
    // make list of desired units
    count = 0;
    for(auto & unit : units_list)
    {
        if(m_spellmap->isGameMode() && unit->is_enemy)
            continue;
        count++;
        if(count > cnt_x*cnt_y)
            break;        

        wxPanel* panel = new wxPanel(canvas,wxID_PANEL0+unit->id,wxDefaultPosition,wxSize(back->x_size,back->y_size),wxBORDER_NONE|wxFRAME_FLOAT_ON_PARENT|wxBG_STYLE_PAINT);
        panel->SetDoubleBuffered(true);
        panel->SetMaxSize(wxSize(back->x_size,back->y_size));
        panel->SetMaxClientSize(wxSize(back->x_size,back->y_size));
        panel->SetClientData((void*)unit);
        grid->Add(panel,0,wxALL|wxALIGN_CENTER);

        panel->Bind(wxEVT_PAINT,&FormMapUnits::OnPaintUnit,this,wxID_PANEL0 + unit->id);
        panel->Bind(wxEVT_LEFT_DOWN,&FormMapUnits::OnUnitClick,this,wxID_PANEL0 + unit->id);
        panel->Bind(wxEVT_ENTER_WINDOW,&FormMapUnits::OnUnitHover,this,wxID_PANEL0 + unit->id);
    }
    grid->Layout();

    canvas->Layout();
}

// paint unit panel
void FormMapUnits::OnPaintUnit(wxPaintEvent& event)
{              
    auto *panel = (wxPanel*)event.GetEventObject();    
    int surf_x = panel->GetClientRect().GetWidth();
    int surf_y = panel->GetClientRect().GetHeight();

    // this unit
    MapUnit* unit = (MapUnit*)panel->GetClientData();
    if(!unit)
        return;

    // make render buffer
    std::vector<uint8_t> buffer(surf_x*surf_y,0x00);
    uint8_t* buf = &buffer[0];
    uint8_t* buf_end =  &buf[buffer.size()];

    // render
    unit->RenderPreview(buf, buf_end, surf_x);

    // render 24bit RGB data to raw bmp buffer
    wxBitmap bmp(surf_x,surf_y,24);
    uint8_t (*pal)[3] = m_spellmap->pal;
    wxNativePixelData data(bmp);
    wxNativePixelData::Iterator p(data);
    for(int y = 0; y < surf_y; ++y)
    {
        uint8_t* scan = p.m_ptr;        
        for(int x = 0; x < surf_x; x++)
        {
            *scan++ = pal[*buf][2];
            *scan++ = pal[*buf][1];
            *scan++ = pal[*buf][0];
            buf++;
        }
        p.OffsetY(data,1);
    }

    // render map
    wxPaintDC pdc(panel);    
    pdc.DrawBitmap(bmp,wxPoint(0,0));
}

// on click unit panel
void FormMapUnits::OnUnitClick(wxMouseEvent& event)
{    
    // select unit
    auto *panel = (wxPanel*)event.GetEventObject();    
    m_unit = (MapUnit*)panel->GetClientData();

    // map filte to idle
    m_spellmap->SetRenderFilter(NULL);

    // close list
    wxQueueEvent(canvas->GetParent(),new wxCloseEvent(wxEVT_CLOSE_WINDOW,m_win_id));
}

// one mouse hover
void FormMapUnits::OnUnitHover(wxMouseEvent& event)
{
    //canvas->SetFocus();
}

// get selected unit (to be called by parent after close)
MapUnit* FormMapUnits::GetSelectedUnit()
{
    return(m_unit);
}

