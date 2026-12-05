#pragma once
// Decorative margins only. Never change the native window rectangle or hit tests.
#include "display_settings.h"
#include <wx/dcmemory.h>
#include <wx/stdpaths.h>
#include <filesystem>

namespace spellcross_extended_ui
{
    enum class Screen { MainMenu };

    inline wxString AssetName(Screen screen)
    {
        switch(screen) { case Screen::MainMenu: return "main_menu.png"; }
        return {};
    }

    class Renderer
    {
        wxBitmap m_cache;
        wxImage m_art;
        wxSize m_size;
        wxRect m_rect;
        std::uint64_t m_revision = 0;
        bool m_loaded = false;
        Screen m_screen = Screen::MainMenu;

        void Load(Screen screen)
        {
            m_loaded = true;
            m_screen = screen;
            m_art = wxImage();
            namespace fs = std::filesystem;
            std::error_code ec;
            const auto exe = fs::path(wxStandardPaths::Get().GetExecutablePath().ToStdWstring()).parent_path();
            const auto cwd = fs::current_path(ec);
            const fs::path roots[] = {exe, cwd, cwd / "spellcross-remaster-main"};
            for (const auto& root : roots)
            {
                const auto path = root / "data" / "ui" / "extended_backgrounds" / AssetName(screen).ToStdWstring();
                ec.clear();
                if (!fs::is_regular_file(path, ec)) continue;
                wxImage candidate;
                if (candidate.LoadFile(wxString(path.wstring()), wxBITMAP_TYPE_PNG) &&
                    candidate.GetWidth() >= 1920 && candidate.GetHeight() >= 1080 &&
                    candidate.GetWidth() % 8 == 0 && candidate.GetHeight() % 6 == 0 &&
                    static_cast<long long>(candidate.GetWidth())*9 ==
                    static_cast<long long>(candidate.GetHeight())*16)
                {
                    m_art = candidate;
                    break;
                }
            }
        }

        // Provisional original-derived preview: sample a narrow band of the
        // actual retail artwork and fade outwards. No UI elements are copied.
        // Replaced automatically by an authored high-resolution PNG.
        static wxImage Preview(const wxBitmap& native, const wxSize& size, const wxRect& rect)
        {
            if (!native.IsOk()) return {};
            const wxImage source = native.ConvertToImage();
            if (!source.IsOk()) return {};
            wxImage image(size.x, size.y, true);
            if (!image.IsOk()) return {};
            const int sw=source.GetWidth(), sh=source.GetHeight();
            const auto* src=source.GetData();
            auto* dst=image.GetData();
            for(int y=0;y<size.y;++y)
            for(int x=0;x<size.x;++x)
            {
                const int dx=x<rect.x?rect.x-x:x>=rect.x+rect.width?x-(rect.x+rect.width-1):0;
                const int dy=y<rect.y?rect.y-y:y>=rect.y+rect.height?y-(rect.y+rect.height-1):0;
                if(!dx&&!dy) continue;
                const int sx=std::clamp(static_cast<int>((static_cast<long long>(x)-rect.x)*sw/rect.width),0,sw-1);
                const int sy=std::clamp(static_cast<int>((static_cast<long long>(y)-rect.y)*sh/rect.height),0,sh-1);
                const double distance=std::hypot(dx/static_cast<double>(rect.width),dy/static_cast<double>(rect.height));
                const double factor=std::exp(-8.0*distance);
                const auto offset=3*(static_cast<size_t>(sy)*sw+sx);
                const auto target=3*(static_cast<size_t>(y)*size.x+x);
                for(int c=0;c<3;++c)
                    dst[target+c]=static_cast<unsigned char>(std::lround(src[offset+c]*factor));
            }
            return image;
        }

        void Rebuild(const wxSize& size, const wxRect& rect, const wxBitmap& native)
        {
            m_cache = wxBitmap();
            if (!m_art.IsOk())
            {
                const auto preview=Preview(native,size,rect);
                if(preview.IsOk()) m_cache=spellcross_display::AdjustBitmap(wxBitmap(preview));
                return;
            }
            wxBitmap canvas(size.x,size.y);
            if(!canvas.IsOk()) return;
            wxMemoryDC layer;
            layer.SelectObject(canvas);
            layer.SetBackground(*wxBLACK_BRUSH);
            layer.Clear();
            const int w=m_art.GetWidth(), h=m_art.GetHeight();
            // The master artwork uses a centered 4:3 anchor occupying half
            // its width and two thirds of its height. At 4K: 1920x1440.
            const int sx[]={0,w/4,3*w/4,w};
            const int sy[]={0,h/6,5*h/6,h};
            const int tx[]={0,rect.x,rect.x+rect.width,size.x};
            const int ty[]={0,rect.y,rect.y+rect.height,size.y};
            for(int row=0;row<3;++row)
            for(int col=0;col<3;++col)
            {
                if(row==1&&col==1) continue;
                const int tw=tx[col+1]-tx[col], th=ty[row+1]-ty[row];
                if(tw<=0||th<=0) continue;
                auto tile=m_art.GetSubImage(wxRect(sx[col],sy[row],sx[col+1]-sx[col],sy[row+1]-sy[row]));
                tile.Rescale(tw,th,wxIMAGE_QUALITY_HIGH);
                if(tile.IsOk()) layer.DrawBitmap(wxBitmap(tile),tx[col],ty[row],false);
            }
            layer.SelectObject(wxNullBitmap);
            m_cache=spellcross_display::AdjustBitmap(canvas);
        }

    public:
        void Draw(wxDC& dc,const wxSize& size,const wxRect& rect,const wxBitmap& native,Screen screen)
        {
            if(!spellcross_display::Current().extended_ui_backgrounds ||
                size.x<=0||size.y<=0||rect.width<=0||rect.height<=0||
                rect.x<0||rect.y<0||rect.x+rect.width>size.x||rect.y+rect.height>size.y||
                (rect.x==0&&rect.y==0&&rect.width==size.x&&rect.height==size.y)) return;
            if(!m_loaded||m_screen!=screen)
            {
                Load(screen);
                m_cache=wxBitmap();
            }
            const auto revision=spellcross_display::Revision();
            if(!m_cache.IsOk()||m_size!=size||m_rect!=rect||m_revision!=revision)
            {
                Rebuild(size,rect,native);
                m_size=size; m_rect=rect; m_revision=revision;
            }
            if(m_cache.IsOk()) dc.DrawBitmap(m_cache,0,0,false);
        }
    };
}
