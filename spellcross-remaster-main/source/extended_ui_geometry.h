#pragma once
// Storage registration and presentation geometry are deliberately separate.
// The PNG master stores the native anchor in the central half of the width
// and two thirds of the height. Those storage margins were expanded during
// asset preparation; using their raw aspect ratio exaggerates the top/bottom
// strips. Restore the approved 1920x1080 composition with a 1280x960 anchor.
// Scale that fixed composition with the native UI, then clip to the window.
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
        const int before=(anchorWidth+2)/4;
        return {before,anchorWidth,(anchorWidth+1)/2-before};
    }

    constexpr ArtworkAxis VerticalArtworkAxis(int anchorHeight)
    {
        const int before=(anchorHeight+8)/16;
        return {before,anchorHeight,(anchorHeight+4)/8-before};
    }
}
