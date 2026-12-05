#pragma once
// Industrial cable and hose continuation for the original strategic map.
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
        double wave;      // cable sag
        double bodyWidth; // radius of reinforced conduit away from the seam
        int companion;    // -1 / +1: optional branch to either side
        bool metal;       // metal conduit rather than rubber-insulated hose
    };

    // Coordinates inspected on the original strategic map (640x480).
    // Only actual wire/pipe exits are extended, not the metal panel edges.
    inline constexpr Route MapRoutes[] = {
        {Edge::Left,   298, 2,  0.32,  24,  14, 3.7,  1, false},
        {Edge::Left,   403, 3, -0.65, -46, -16, 8.0, -1, true},
        {Edge::Left,   433, 2,  0.42,  27,   9, 4.8,  0, false},
        {Edge::Right,  182, 3, -0.42, -38, -13, 7.5,  1, false},
        {Edge::Right,  230, 2,  0.18,  26,  12, 4.3,  0, false},
        {Edge::Right,  397, 3,  0.30,  34,  -9, 8.0, -1, true},
        {Edge::Top,    417, 3,  0.20, -23,   8, 5.2,  0, true},
        {Edge::Top,    579, 2, -0.15, -20,  -7, 3.6,  0, false},
        {Edge::Top,    619, 2,  0.15,  16,   5, 4.0,  0, false},
        {Edge::Bottom,  19, 2,  0.50,  16,   5, 3.8,  0, false},
        {Edge::Bottom,  79, 3,  0.20,  28,  -8, 6.5,  1, false},
        {Edge::Bottom, 365, 3, -0.12, -24,   8, 5.8,  0, true}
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
            const unsigned char* brightest=pixel(route.anchor);
            for(int j=-route.halfWidth;j<=route.halfWidth;++j)
            {
                const auto* p=pixel(route.anchor+j);
                const int strength=std::max({int(p[0]),int(p[1]),int(p[2])});
                if(strength>peak) { peak=strength; brightest=p; }
            }
            if(peak<75) return;
            constexpr double pi=3.14159265358979323846;
            const auto smooth=[](double t) {
                t=std::clamp(t,0.0,1.0); return t*t*(3-2*t);
            };
            const auto mix=[](double a,double b,double t) { return a+(b-a)*t; };
            for(int i=0;i<margin;++i)
            {
                const double distance=i/scale;
                const double t=distance/(distance+65.0);
                const double bend=route.tangent*distance*std::exp(-distance/40.0)
                    +route.sweep*t*t+route.wave*std::sin(pi*t)*t;
                const double center=acrossStart+(route.anchor+0.5+bend)*scale;
                const int along=negative?alongStart-1-i:alongStart+alongExtent+i;
                const double transition=smooth(distance/24.0);
                const double body=mix(route.halfWidth+0.5,route.bodyWidth,transition);
                // Small ferrules on the heavier hoses; no enclosing frame.
                const bool heavy=route.bodyWidth>=5.2;
                const double collarDistance=std::min(std::abs(distance-27.0),
                    std::abs(distance-(route.metal?92.0:106.0)));
                const double collar=heavy?1.0-smooth((collarDistance-2.0)/2.0):0.0;
                const double bodyRadius=body+collar*1.6;
                const auto drawStrand=[&](double axis,double radius,double opacity,bool secondary) {
                    const int reach=static_cast<int>(std::ceil(radius*scale+1));
                    for(int across=static_cast<int>(std::floor(axis))-reach;
                        across<=static_cast<int>(std::ceil(axis))+reach;++across)
                    {
                        if(across<0||across>=(horizontal?h:w)) continue;
                        const double local=(across+0.5-axis)/scale;
                        const double u=local/radius;
                        const double coverage=std::clamp((radius-std::abs(local))*scale+0.5,0.0,1.0)*opacity;
                        if(coverage<=0.0) continue;
                        const int j=std::clamp(static_cast<int>(std::lround(u*(route.halfWidth+0.5))),
                            -route.halfWidth,route.halfWidth);
                        const auto* p=pixel(route.anchor+j);
                        // Cylindrical shading with off-centre specular highlights,
                        // aged metal, and a restrained corrugation on rubber hoses.
                        const double cylinder=std::sqrt(std::max(0.0,1.0-u*u));
                        const double highlight=std::exp(-std::pow((u+0.28)/0.28,2.0));
                        const double rib=(!route.metal&&heavy&&!secondary)?
                            0.72+0.28*std::pow(0.5+0.5*std::cos(2*pi*distance/4.5),2.0):1.0;
                        const double grain=std::sin(distance*2.7+j*3.1)*0.035+
                            std::sin(distance*0.83+u*13.0)*0.022;
                        const double spec=(route.metal?0.34:0.19)*highlight;
                        const double shade=(0.12+0.46*cylinder+spec+grain)*rib;
                        const double material=std::clamp(double(peak),100.0,185.0);
                        const int px=horizontal?along:across;
                        const int py=horizontal?across:along;
                        auto* q=dst+3*(static_cast<size_t>(py)*w+px);
                        for(int c=0;c<3;++c)
                        {
                            // Pick up the native red/brown/grey tint without
                            // reproducing black gaps as stripes in the new pipe.
                            const double tint=0.55+0.45*brightest[c]/double(peak);
                            double surface=material*shade*tint;
                            if(secondary) surface*=c==0?0.95:0.64;
                            else if(collar>0)
                            {
                                const double lip=std::exp(-std::pow((collarDistance-2.2)/0.65,2.0));
                                surface=mix(surface,(45+66*cylinder+40*highlight+30*lip)*tint,collar);
                            }
                            const double value=secondary?surface:mix(p[c],surface,transition);
                            const auto channel=static_cast<unsigned char>(
                                std::clamp(std::lround(value*coverage),0L,255L));
                            q[c]=std::max(q[c],channel);
                        }
                    }
                };
                if(route.companion!=0)
                {
                    const double split=smooth((distance-12.0)/55.0);
                    const double offset=route.companion*(body+3.0+12.0*t)*split;
                    drawStrand(center+offset*scale,2.0+0.7*split,split*0.95,true);
                }
                drawStrand(center,bodyRadius,1.0,false);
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
