#pragma once
// The 16:9 artwork master has a 4:3 native anchor occupying 1/2 of its
// width and 2/3 of its height. Scale relative to that anchor, never the
// available window margins. The viewport simply crops the result.
namespace spellcross_extended_ui
{
    struct ArtworkAxis
    {
        int before, center, after;
        constexpr int Extent() const { return before+center+after; }
        constexpr int Origin(int anchorPosition) const { return anchorPosition-before; }
    };

    constexpr ArtworkAxis HorizontalArtworkAxis(int anchorWidth)
    {
        const int before=anchorWidth/2;
        return {before,anchorWidth,anchorWidth-before};
    }

    constexpr ArtworkAxis VerticalArtworkAxis(int anchorHeight)
    {
        const int before=(anchorHeight+2)/4;
        return {before,anchorHeight,(anchorHeight+1)/2-before};
    }
}
