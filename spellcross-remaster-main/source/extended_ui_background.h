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
// Decorative margins only. Never change the native window rectangle or hit tests.
#include "display_settings.h"
#include "extended_ui_geometry.h"
#include <wx/dcmemory.h>
#include <wx/stdpaths.h>
#include <filesystem>
#include <vector>

namespace spellcross_extended_ui
{
    enum class Screen { MainMenu, StrategicMap };

    inline wxString AssetName(Screen screen, bool czech = false)
    {
        switch(screen)
        {
        case Screen::MainMenu: return czech ? "main_menu_cs.png" : "main_menu.png";
        case Screen::StrategicMap: return "strategic_map.png";
        }
        return {};
    }

    class Renderer
    {
        wxBitmap m_cache;
        wxImage m_art;
        wxSize m_anchorSize;
        std::uint64_t m_revision = 0;
        bool m_loaded = false;
        Screen m_screen = Screen::MainMenu;
        bool m_czech = false;
        bool m_matchNativeEdges = false;

        void Load(Screen screen, bool czech)
        {
            m_loaded = true;
            m_screen = screen;
            m_czech = czech;
            m_matchNativeEdges = false;
            m_art = wxImage();
            namespace fs = std::filesystem;
            std::error_code ec;
            const auto exe = fs::path(wxStandardPaths::Get().GetExecutablePath().ToStdWstring()).parent_path();
            const auto cwd = fs::current_path(ec);
            // The runtime root can be the build output rather than the checkout.
            // Look up its ancestors as well, so development builds can find
            // the authored asset even before a sidecar copy has been made.
            std::vector<fs::path> roots{exe, cwd, cwd / "spellcross-remaster-main"};
            for (auto dir = exe; !dir.empty(); )
            {
                const auto parent = dir.parent_path();
                if (parent.empty() || parent == dir) break;
                roots.push_back(parent);
                dir = parent;
            }
            // Prefer a separately authored Czech asset if installed. Otherwise
            // reuse the finished English master OUTSIDE the native rectangle
            // only, and register its inner seams to the actual Czech bitmap.
            const auto tryAsset = [&](bool localized) {
                for (const auto& root : roots)
                {
                    const auto path = root / "data" / "ui" / "extended_backgrounds" /
                        AssetName(screen, localized).ToStdWstring();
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
                        return true;
                    }
                }
                return false;
            };
            if (screen == Screen::MainMenu && czech && tryAsset(true)) return;
            if (tryAsset(false)) m_matchNativeEdges = screen == Screen::MainMenu && czech;
        }

        // Build a registered 16:9 master using only the actual retail menu
        // pixels. Overlapping texture patches avoid stretched edge stripes.
        // The two metal rails which leave the retail artwork continue into
        // the extension. The original 640x480 rectangle is copied exactly.
        static double Smooth(double t)
        {
            t=std::clamp(t,0.0,1.0);
            return t*t*(3.0-2.0*t);
        }

        static int Fold(int distance,int span)
        {
            const int period=2*(span-1);
            const int phase=std::max(0,distance-1)%period;
            return span-1-std::abs(phase-(span-1));
        }

        static std::uint32_t PatchHash(int x,int y)
        {
            std::uint32_t a=static_cast<std::uint32_t>(x)*0x9e3779b1u ^
                static_cast<std::uint32_t>(y)*0x85ebca77u ^ 0x17a5d19bu;
            a^=a>>16; a*=0x7feb352du; a^=a>>15;
            a*=0x846ca68bu; a^=a>>16;
            return a;
        }

        static wxImage BuildOriginalExtension(const wxBitmap& native)
        {
            if(!native.IsOk()) return {};
            const wxImage source=native.ConvertToImage();
            if(!source.IsOk()||source.GetWidth()!=640||source.GetHeight()!=480)
                return {};

            constexpr int sw=640,sh=480,w=1280,h=720,ox=320,oy=120,step=24;
            wxImage image(w,h,false);
            if(!image.IsOk()) return {};
            const auto* src=source.GetData();
            auto* dst=image.GetData();
            const auto pixel=[&](int x,int y) {
                return src+3*(static_cast<size_t>(y)*sw+x);
            };
            for(int y=-oy;y<h-oy;++y)
            for(int x=-ox;x<w-ox;++x)
            {
                auto* out=dst+3*(static_cast<size_t>(y+oy)*w+x+ox);
                const int dx=std::max({-x,x-sw+1,0});
                const int dy=std::max({-y,y-sh+1,0});
                if(!dx&&!dy)
                {
                    const auto* p=pixel(x,y);
                    std::copy_n(p,3,out);
                    continue;
                }

                const int gx=static_cast<int>(std::floor(x/double(step)));
                const int gy=static_cast<int>(std::floor(y/double(step)));
                const double fx=Smooth((x-gx*step)/double(step));
                const double fy=Smooth((y-gy*step)/double(step));
                double texture[3]={};
                for(int i=0;i<2;++i)
                for(int j=0;j<2;++j)
                {
                    const auto hash=PatchHash(gx+i,gy+j);
                    const int u=x-(gx+i)*step+step;
                    const int v=y-(gy+j)*step+step;
                    // Sample only the outer steel areas, never the logo,
                    // black viewport, interactive panel or its controls.
                    const int sx=((hash&1u)?0:576)+int((hash>>1)%17)+u;
                    const int sy=105+int((hash>>8)%148)+v;
                    const double weight=(i?fx:1-fx)*(j?fy:1-fy);
                    const auto* p=pixel(sx,sy);
                    for(int c=0;c<3;++c) texture[c]+=p[c]*weight;
                }
                const auto blend=[&](const unsigned char* p,double alpha) {
                    for(int c=0;c<3;++c)
                        texture[c]=texture[c]*(1-alpha)+p[c]*alpha;
                };
                if(x<0&&std::abs(y-391)<15)
                    blend(pixel(Fold(dx,64),y),
                        Smooth((15-std::abs(y-391))/5.0));
                if(y>=sh&&std::abs(x-560)<17)
                    blend(pixel(x,400+Fold(dy,64)),
                        Smooth((17-std::abs(x-560))/6.0));

                const int sx=x<0?Fold(dx,64):x>=sw?sw-1-Fold(dx,64):x;
                const int sy=y<0?Fold(dy,25):y>=sh?sh-1-Fold(dy,15):y;
                const double distance=std::hypot(double(dx),double(dy));
                // Exactly match the nearest original pixel at the seam.
                blend(pixel(sx,sy),1-Smooth((distance-1)/42.0));
                const double shade=1-0.30*Smooth((distance-1)/250.0);
                for(int c=0;c<3;++c)
                    out[c]=static_cast<unsigned char>(
                        std::clamp(std::lround(texture[c]*shade),0L,255L));
            }
            // Preserve the original pixel-art character in the 4K master.
            return image.Scale(3840,2160,wxIMAGE_QUALITY_NEAREST);
        }

        // Adapt only the shared master's inner edge band. Its high-resolution
        // details outside the band are untouched. The Czech logo, native panel
        // and buttons are always drawn separately by FormMainMenu.
        static void MatchNativeEdges(wxImage& art, const wxBitmap& native)
        {
            if (!art.IsOk() || !native.IsOk()) return;
            const wxImage source = native.ConvertToImage();
            if (!source.IsOk() || source.GetWidth()!=640 || source.GetHeight()!=480)
                return;
            const int w=art.GetWidth(), h=art.GetHeight();
            const int ox=w/4, oy=h/6, aw=w/2, ah=2*h/3;
            const double scale=aw/640.0;
            auto* dst=art.GetData();
            const auto* src=source.GetData();
            for (int y=0;y<h;++y)
            for (int x=0;x<w;++x)
            {
                const int dx=std::max({ox-x,x-(ox+aw-1),0});
                const int dy=std::max({oy-y,y-(oy+ah-1),0});
                if (!dx&&!dy) continue;
                const double dist=std::hypot(double(dx),double(dy));
                const double alpha=1-Smooth((dist-1)/(48.0*scale));
                if (alpha<=0) continue;
                // Reflect a narrow native strip at each edge, rather than
                // copying the logo or stretching a single pixel into a ray.
                const int rx=std::min(23,static_cast<int>(std::max(0,dx-1)/scale));
                const int ry=std::min(23,static_cast<int>(std::max(0,dy-1)/scale));
                const int sx=x<ox?rx:x>=ox+aw?639-rx:
                    std::clamp(static_cast<int>((x-ox)*640LL/aw),0,639);
                const int sy=y<oy?ry:y>=oy+ah?479-ry:
                    std::clamp(static_cast<int>((y-oy)*480LL/ah),0,479);
                const auto* p=src+3*(static_cast<size_t>(sy)*640+sx);
                auto* q=dst+3*(static_cast<size_t>(y)*w+x);
                for (int c=0;c<3;++c)
                    q[c]=static_cast<unsigned char>(std::lround(q[c]*(1-alpha)+p[c]*alpha));
            }
        }

        void Rebuild(const wxSize& anchor, const wxBitmap& native)
        {
            m_cache = wxBitmap();
            if (m_matchNativeEdges && native.IsOk())
            {
                MatchNativeEdges(m_art, native);
                m_matchNativeEdges = false;
            }
            if (!m_art.IsOk() && m_screen == Screen::MainMenu)
                m_art=BuildOriginalExtension(native);
            if (!m_art.IsOk()) return;
            const auto horizontal=HorizontalArtworkAxis(anchor.x,m_screen == Screen::MainMenu);
            const auto vertical=VerticalArtworkAxis(anchor.y,m_screen == Screen::MainMenu);
            wxBitmap canvas(horizontal.Extent(),vertical.Extent());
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
            // Main menu: show the complete registered master, so normal
            // widescreen clients are covered even at integer native scales.
            // Strategic pages retain their compact, approved composition.
            // Neither depends on the available window margins.
            const int tx[]={0,horizontal.before,horizontal.before+horizontal.center,horizontal.Extent()};
            const int ty[]={0,vertical.before,vertical.before+vertical.center,vertical.Extent()};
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
            const bool czech = spellcross_ui_locale::GetLanguage() == "cs";
            if(!m_loaded||m_screen!=screen||m_czech!=czech)
            {
                Load(screen,czech);
                m_cache=wxBitmap();
            }
            // Strategic artwork is optional: missing PNG leaves a black margin.
            if (screen != Screen::MainMenu && !m_art.IsOk()) return;
            const auto revision=spellcross_display::Revision();
            const auto anchor=rect.GetSize();
            if(!m_cache.IsOk()||m_anchorSize!=anchor||m_revision!=revision)
            {
                Rebuild(anchor,native);
                m_anchorSize=anchor;
                m_revision=revision;
            }
            if(m_cache.IsOk())
            {
                // A smaller client area reveals less of the same artwork.
                // Negative origins are intentional: the paint DC clips to
                // the client area. Beyond the master the caller's black
                // background remains visible instead of stretching it.
                const auto horizontal=HorizontalArtworkAxis(anchor.x,m_screen == Screen::MainMenu);
                const auto vertical=VerticalArtworkAxis(anchor.y,m_screen == Screen::MainMenu);
                dc.DrawBitmap(m_cache,horizontal.Origin(rect.x),
                    vertical.Origin(rect.y),false);
            }
        }
    };
}
