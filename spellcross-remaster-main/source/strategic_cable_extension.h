#pragma once
// Sparse widescreen cable continuation for the original strategic map.
// The native 640x480 screen and all input coordinates remain untouched.
#include "display_settings.h"
#include <wx/bitmap.h>
#include <wx/dc.h>
#include <wx/image.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace spellcross_strategic_cables
{
    enum class Edge { Left, Right, Top, Bottom };
    struct Route
    {
        Edge edge;
        int anchor;       // exact native edge intersection, in DOS pixels
        int halfWidth;
        double tangent;   // initial direction away from native screen
        double sweep;     // gentle displacement over a long margin
        double wave;      // restrained cable sag
    };

    // Coordinates inspected on the original strategic map (640x480).
    // Only actual wire/pipe exits are extended, not the metal panel edges.
    inline constexpr Route MapRoutes[] = {
        {Edge::Left,   298, 2,  0.32,  15,  5},
        {Edge::Left,   403, 3, -0.65, -28, -8},
        {Edge::Left,   433, 2,  0.42,  19,  5},
        {Edge::Right,  182, 3, -0.42, -24, -6},
        {Edge::Right,  230, 2,  0.18,  18,  7},
        {Edge::Right,  397, 3,  0.30,  19, -5},
        {Edge::Top,    417, 3,  0.20, -14,  4},
        {Edge::Top,    579, 2, -0.15, -12, -3},
        {Edge::Top,    619, 2,  0.15,  10,  3},
        {Edge::Bottom,  19, 2,  0.50,  10,  3},
        {Edge::Bottom,  79, 3,  0.20,  17, -4},
        {Edge::Bottom, 365, 3, -0.12, -16,  4}
    };

    class Renderer
    {
        wxBitmap m_cache;
        wxSize m_size;
        wxRect m_rect;
        std::uint64_t m_revision = 0;

        static void DrawRoute(wxImage& output, const wxImage& native,
            const wxRect& rect, const Route& route)
        {
            const bool horizontal = route.edge == Edge::Left || route.edge == Edge::Right;
            const bool negative = route.edge == Edge::Left || route.edge == Edge::Top;
            const int w=output.GetWidth(), h=output.GetHeight();
            const int alongStart=horizontal?rect.x:rect.y;
            const int alongExtent=horizontal?rect.width:rect.height;
            const int acrossStart=horizontal?rect.y:rect.x;
            const int acrossExtent=horizontal?rect.height:rect.width;
            const int acrossNative=horizontal?480:640;
            const int alongNative=horizontal?640:480;
            const int margin=negative?alongStart:
                (horizontal?w:h)-alongStart-alongExtent;
            if(margin<=0) return;
            const double scale=static_cast<double>(acrossExtent)/acrossNative;
            if(scale<=0) return;
            const int radius=std::max(1,static_cast<int>(std::ceil((route.halfWidth+0.5)*scale)));
            const int edge=negative?0:alongNative-1;
            const auto* src=native.GetData();
            auto* dst=output.GetData();
            const auto pixel=[&](int a) {
                a=std::clamp(a,0,acrossNative-1);
                const int x=horizontal?edge:a;
                const int y=horizontal?a:edge;
                return src+3*(static_cast<size_t>(y)*640+x);
            };
            // A missing connection in a different retail edition must not
            // produce a synthetic bright line or copy an entire panel border.
            int peak=0;
            for(int j=-route.halfWidth;j<=route.halfWidth;++j)
            {
                const auto* p=pixel(route.anchor+j);
                peak=std::max({peak,int(p[0]),int(p[1]),int(p[2])});
            }
            if(peak<75) return;
            constexpr double pi=3.14159265358979323846;
            for(int i=0;i<margin;++i)
            {
                const double distance=i/scale;
                const double t=distance/(distance+70.0);
                // Preserve the original tangent at the join; then ease into
                // a restrained curve without surrounding the UI with a frame.
                const double bend=route.tangent*distance*std::exp(-distance/45.0)
                    +route.sweep*t*t+route.wave*std::sin(pi*t)*t;
                const double center=acrossStart+(route.anchor+0.5+bend)*scale;
                const int along=negative?alongStart-1-i:alongStart+alongExtent+i;
                const int lo=static_cast<int>(std::floor(center))-radius;
                const int hi=static_cast<int>(std::ceil(center))+radius;
                for(int across=lo;across<=hi;++across)
                {
                    if(across<0||across>=(horizontal?h:w)) continue;
                    const double local=(across+0.5-center)/scale;
                    const int j=static_cast<int>(std::lround(local));
                    if(std::abs(j)>route.halfWidth) continue;
                    const auto* p=pixel(route.anchor+j);
                    // Original pixel cross section at the joint. Very subtle
                    // surface variation farther out, with no glowing effects.
                    const double fade=1.0-std::exp(-distance/20.0);
                    const double rib=route.halfWidth>=3?
                        0.075*std::sin(2*pi*distance/5.0):0.0;
                    const double grain=0.025*std::sin(distance*2.7+j*3.1);
                    const double shade=1.0+fade*(-0.19+rib+grain);
                    const int x=horizontal?along:across;
                    const int y=horizontal?across:along;
                    auto* q=dst+3*(static_cast<size_t>(y)*w+x);
                    for(int c=0;c<3;++c)
                        q[c]=std::max(q[c],static_cast<unsigned char>(
                            std::clamp(std::lround(p[c]*shade),0L,255L)));
                }
            }
        }

    public:
        void Draw(wxDC& dc,const wxSize& size,const wxRect& rect,const wxBitmap& bitmap)
        {
            if(!spellcross_display::Current().extended_ui_backgrounds||
                !bitmap.IsOk()||size.x<=0||size.y<=0||
                rect.width<=0||rect.height<=0||rect.x<0||rect.y<0||
                rect.x+rect.width>size.x||rect.y+rect.height>size.y||
                (rect.x==0&&rect.y==0&&rect.width==size.x&&rect.height==size.y))
                return;
            const auto revision=spellcross_display::Revision();
            if(!m_cache.IsOk()||m_size!=size||m_rect!=rect||m_revision!=revision)
            {
                const auto native=bitmap.ConvertToImage();
                if(!native.IsOk()||native.GetWidth()!=640||native.GetHeight()!=480) return;
                wxImage output(size.x,size.y,true); // black everywhere except cables
                if(!output.IsOk()) return;
                for(const auto& route:MapRoutes) DrawRoute(output,native,rect,route);
                m_cache=spellcross_display::AdjustBitmap(wxBitmap(output));
                m_size=size;
                m_rect=rect;
                m_revision=revision;
            }
            if(m_cache.IsOk()) dc.DrawBitmap(m_cache,0,0,false);
        }
    };
}
