# Experimental extended UI artwork

The main-menu renderer now generates a registered 3840 × 2160 master in memory from the actual original 640 × 480 MAINMENU bitmap at first use. The original image occupies x=960, y=360, width=1920, height=1440 in that master. Only the eight exterior regions are drawn; the game always draws its original menu and interactive controls above them. The generator samples overlapping patches from the original outer metal surfaces, continues the left horizontal and right vertical rails, and matches the adjacent original edge pixels. The generated master is a pixel-art texture-synthesis prototype, not a finished AI-authored illustration.

An optional authored RGB PNG named main_menu.png in this directory (or the corresponding data directory alongside the executable) overrides the generated master. Use the same centered 4:3 anchor and maintain the original edge colors. Other 16:9 dimensions divisible by 8 and 6 (at least 1920 × 1080) are accepted. Restart the menu/application after replacing the artwork. If neither artwork nor the native menu bitmap is available, the background remains black.

Enable under Screen / Enhanced UI Backgrounds (Czech: Doplňková grafika). The setting defaults to off.

## Czech retail edition
The original Czech MAINMENU bitmap (including the original Spellcross – Poslední bitva logo) remains the native center. The renderer selects the edition from the game's UI language, prefers an optional main_menu_cs.png with the same registration as the English master, or adapts the inner edge band of main_menu.png to the actual Czech retail bitmap at runtime. All outer high-resolution details are retained outside that band. No separate Czech retail image is distributed. English rendering is unchanged. The existing build and release copy rules include both filenames automatically.

## Strategic map cable prototype
The original strategic map now uses the same optional Enhanced UI Backgrounds switch. A separate renderer extends the original wire cross-sections at hand-inspected native edge coordinates over a completely black exterior, with restrained curves and surface variation. The result is cached by viewport geometry and display revision and the native UI is drawn over it unchanged. No PNG is needed. This prototype is intentionally limited to the Map page; other strategic pages are unchanged until their own native connection points have been inspected.
