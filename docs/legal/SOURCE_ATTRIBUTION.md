# Source attribution audit

Audit base: `02fa6b1076962007aaf5a8cda4d2019045ddd86a`. The game source tree was enumerated directly on GitHub and compared against the corresponding paths in [the original Spellcross Map Editor](https://github.com/smaslan/spellcross-map-edit). Where an existing source file matched identifiable implementation from the editor, its inherited MIT attribution was preserved under the Reloaded notice. Matching normalized source lines are evidence of continuity, not an estimate of ownership or proof that all remaining code is original. Prior MIT grants are not withdrawn.

## Inherited game source with a secondary original notice

- `spellcross-remaster-main/source/LZ_spell.cpp`
- `spellcross-remaster-main/source/LZ_spell.h`
- `spellcross-remaster-main/source/forms/form_loader.cpp`
- `spellcross-remaster-main/source/forms/form_map_options.cpp`
- `spellcross-remaster-main/source/forms/form_map_options.h`
- `spellcross-remaster-main/source/forms/form_map_units_list.cpp`
- `spellcross-remaster-main/source/forms/form_map_units_list.h`
- `spellcross-remaster-main/source/forms/form_message_box.cpp`
- `spellcross-remaster-main/source/forms/form_message_box.h`
- `spellcross-remaster-main/source/forms/form_minimap.cpp`
- `spellcross-remaster-main/source/forms/form_minimap.h`
- `spellcross-remaster-main/source/forms/form_unit_options.cpp`
- `spellcross-remaster-main/source/forms/form_unit_options.h`
- `spellcross-remaster-main/source/forms/form_video_box.cpp`
- `spellcross-remaster-main/source/forms/form_video_box.h`
- `spellcross-remaster-main/source/forms/fs_archive.cpp`
- `spellcross-remaster-main/source/fs_archive.cpp`
- `spellcross-remaster-main/source/fs_archive.h`
- `spellcross-remaster-main/source/fsu_archive.cpp`
- `spellcross-remaster-main/source/fsu_archive.h`
- `spellcross-remaster-main/source/main.cpp`
- `spellcross-remaster-main/source/main.h`
- `spellcross-remaster-main/source/map.cpp`
- `spellcross-remaster-main/source/map.h`
- `spellcross-remaster-main/source/map_types.h`
- `spellcross-remaster-main/source/other.cpp`
- `spellcross-remaster-main/source/other.h`
- `spellcross-remaster-main/source/riff_loader.cpp`
- `spellcross-remaster-main/source/spell_filter.cpp`
- `spellcross-remaster-main/source/spell_filter.h`
- `spellcross-remaster-main/source/spell_font.cpp`
- `spellcross-remaster-main/source/spell_font.h`
- `spellcross-remaster-main/source/spell_graphics.cpp`
- `spellcross-remaster-main/source/spell_graphics.h`
- `spellcross-remaster-main/source/spell_hud_buttons.cpp`
- `spellcross-remaster-main/source/spell_hud_buttons.h`
- `spellcross-remaster-main/source/spell_map_event.cpp`
- `spellcross-remaster-main/source/spell_map_event.h`
- `spellcross-remaster-main/source/spell_midi.cpp`
- `spellcross-remaster-main/source/spell_midi.h`
- `spellcross-remaster-main/source/spell_sound.cpp`
- `spellcross-remaster-main/source/spell_sound.h`
- `spellcross-remaster-main/source/spell_texts.cpp`
- `spellcross-remaster-main/source/spell_texts.h`
- `spellcross-remaster-main/source/spell_units.cpp`
- `spellcross-remaster-main/source/spell_units.h`
- `spellcross-remaster-main/source/spell_video.cpp`
- `spellcross-remaster-main/source/spell_video.h`
- `spellcross-remaster-main/source/spellcross.cpp`
- `spellcross-remaster-main/source/spellcross.h`
- `spellcross-remaster-main/source/sprites.cpp`
- `spellcross-remaster-main/source/sprites.h`
- `spellcross-remaster-main/source/wx_other.h`

## Exceptions and scope

- Original third-party libraries (RtAudio, SimpleIni, cxxmidi, libsmacker, stb), generated resource and wxFormBuilder files, and unchanged original `riff_loader.h` retain their existing notices. The central MIT license remains in the distribution.
- Archived research tools in `spellcross-legacy-tools/` are separate from the game. Existing credits and original notices are preserved; their missing per-file copyright notices have not been attributed to Reloaded without separate provenance review (the reference utilities include external sources).
- The independent editor and asset-converter repositories are outside this audit. Data, binary and image assets are not assigned source copyright headers.
- Project-owned source, tests and tooling carry Reloaded notices without automatic attribution to the editor author. Existing CPAL headers and historic license grants are preserved.
- The regression test in `spellcross-remaster-main/tests/test_project_attribution.py` checks the game source/test/tool scope and the secondary notices above.

See [LICENSING.md](LICENSING.md) and [AUTHORS.md](AUTHORS.md) for the applicable terms and credits.
