# Experimental extended UI artwork

The main-menu renderer now generates a registered 3840 × 2160 master in memory from the actual original 640 × 480 MAINMENU bitmap at first use. The original image occupies x=960, y=360, width=1920, height=1440 in that master. Only the eight exterior regions are drawn; the game always draws its original menu and interactive controls above them. The generator samples overlapping patches from the original outer metal surfaces, continues the left horizontal and right vertical rails, and matches the adjacent original edge pixels. The generated master is a pixel-art texture-synthesis prototype, not a finished AI-authored illustration.

An optional authored RGB PNG named main_menu.png in this directory (or the corresponding data directory alongside the executable) overrides the generated master. Use the same centered 4:3 anchor and maintain the original edge colors. Other 16:9 dimensions divisible by 8 and 6 (at least 1920 × 1080) are accepted. Restart the menu/application after replacing the artwork. If neither artwork nor the native menu bitmap is available, the background remains black.

Enable under Screen / Enhanced UI Backgrounds (Czech: Doplňková grafika). The setting defaults to off.

## Czech retail edition
The original Czech MAINMENU bitmap (including the original Spellcross – Poslední bitva logo) remains the native center. The renderer selects the edition from the game's UI language, prefers an optional main_menu_cs.png with the same registration as the English master, or adapts the inner edge band of main_menu.png to the actual Czech retail bitmap at runtime. All outer high-resolution details are retained outside that band. No separate Czech retail image is distributed. English rendering is unchanged. The existing build and release copy rules include both filenames automatically.

## Shared strategic artwork

All nine original strategic pages (map, hierarchy, units, buy, research,
info, resources, statistics and options) use the shared artwork renderer
and the optional PNG
`strategic_map.png` (3840 × 2160 master). Only the eight exterior regions
are drawn; the central x=960, y=360, width=1920, height=1440 rectangle is
reserved for the live original UI. Do not put a rendered map, labels,
buttons or other game content in the margins. The same artwork is used
for Czech and English. If the PNG is missing, the margins stay black.
The previous procedural cable prototype is no longer used.
One shared asset and cache are used across page transitions; the original
page contents are still rendered independently. Existing build and release
copy rules include the PNG automatically. Restart the game after replacing it.

## Window resizing
The main menu uses the full 16:9 registered master: at a native anchor of 1280 × 960 its composition is 2560 × 1440, with 640-pixel side margins and 240-pixel top/bottom margins. This covers ordinary widescreen clients without squashing the artwork. Strategic pages retain the compact approved 1920 × 1080 composition with the same 1280 × 960 anchor (320-pixel side margins, 60-pixel top/bottom margins), preventing exaggerated top/bottom strips. Both compositions scale with the native UI, not the window dimensions; smaller windows crop the artwork and areas beyond the master remain black. Cache reuse depends on native scale and display revision. No artwork file changes are required.
