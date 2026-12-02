#pragma once
// CPU-authored UI layers, independent of any window or graphics API.
// Pixels are straight-alpha RGBA8, with red in the low byte.
#include <cstdint>
#include <cstddef>
#include <functional>
#include <vector>

namespace spellcross_present
{
    constexpr std::uint32_t PackRGBA(std::uint8_t r,std::uint8_t g,std::uint8_t b,std::uint8_t a)
    {
        return std::uint32_t(r)|(std::uint32_t(g)<<8)|(std::uint32_t(b)<<16)|(std::uint32_t(a)<<24);
    }
    struct Layer
    {
        int x=0,y=0,width=0,height=0;
        std::vector<std::uint32_t> pixels;
        bool Fits(int w,int h) const
        {
            return x>=0&&y>=0&&width>0&&height>0&&x<=w&&y<=h&&
                width<=w-x&&height<=h-y&&pixels.size()==std::size_t(width)*std::size_t(height);
        }
    };
    using Layers=std::vector<Layer>;
    using BuildLayers=std::function<bool(Layers&)>;
}
