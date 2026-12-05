# Experimental extended UI artwork

The main-menu renderer now generates a registered 3840 × 2160 master in memory from the actual original 640 × 480 MAINMENU bitmap at first use. The original image occupies x=960, y=360, width=1920, height=1440 in that master. Only the eight exterior regions are drawn; the game always draws its original menu and interactive controls above them. The generator samples overlapping patches from the original outer metal surfaces, continues the left horizontal and right vertical rails, and matches the adjacent original edge pixels. The generated master is a pixel-art texture-synthesis prototype, not a finished AI-authored illustration.

An optional authored RGB PNG named main_menu.png in this directory (or the corresponding data directory alongside the executable) overrides the generated master. Use the same centered 4:3 anchor and maintain the original edge colors. Other 16:9 dimensions divisible by 8 and 6 (at least 1920 × 1080) are accepted. Restart the menu/application after replacing the artwork. If neither artwork nor the native menu bitmap is available, the background remains black.

Enable under Screen / Enhanced UI Backgrounds (Czech: Doplňková grafika). The setting defaults to off.
