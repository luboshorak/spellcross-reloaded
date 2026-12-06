#pragma once
// Storage registration and presentation geometry are deliberately separate.
// The PNG master stores the native anchor in the central half of the width
// and two thirds of the height. Those storage margins were expanded during
// asset preparation; using their raw aspect ratio exaggerates the top/bottom
// strips. Restore the approved 1920x1080 composition with a 1280x960 anchor.
// That compact presentation is for strategic pages. The main menu uses
// the complete, wider 16:9 master. Both scale with the native UI and crop.
namespace spellcross_extended_ui
{
    struct ArtworkAxis
    {
        int before, center, after;
        constexpr int Extent() const { return before+center+after; }
        constexpr int Origin(int anchorPosition) const { return anchorPosition-before; }
    };

    constexpr ArtworkAxis HorizontalArtworkAxis(int anchorWidth, bool mainMenu = false)
    {
        if (mainMenu)
        {
            const int before=anchorWidth/2;
            return {before,anchorWidth,anchorWidth-before};
        }
        const int before=(anchorWidth+2)/4;
        return {before,anchorWidth,(anchorWidth+1)/2-before};
    }

    constexpr ArtworkAxis VerticalArtworkAxis(int anchorHeight, bool mainMenu = false)
    {
        if (mainMenu)
        {
            const int before=(anchorHeight+2)/4;
            return {before,anchorHeight,(anchorHeight+1)/2-before};
        }
        const int before=(anchorHeight+8)/16;
        return {before,anchorHeight,(anchorHeight+4)/8-before};
    }
}
