#pragma once
// All original strategic screens share authored exterior artwork, not procedural wires.
// The shared renderer draws only the margins around the unchanged native UI.
#include "extended_ui_background.h"

namespace spellcross_strategic_cables
{
    class Renderer
    {
        spellcross_extended_ui::Renderer m_background;
    public:
        void Draw(wxDC& dc,const wxSize& size,const wxRect& rect,const wxBitmap& bitmap)
        {
            m_background.Draw(dc,size,rect,bitmap,
                spellcross_extended_ui::Screen::StrategicMap);
        }
    };
}
