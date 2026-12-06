//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */

// Original provenance and historical license notice:
//=============================================================================
// Spellcross MAP related routines: Loading, saving, rendering, editting.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================


#include "../map.h"
#include "../tactical/map_range_invalidation.h"
#include "../tactical/map_visibility_internal.h"
#include "../tactical/map_unit_lookup_internal.h"

using spellcross_map_detail::_ptr_in_units_list;

using spellcross_map_detail::MarkObservedUnit;
#include "../night_palette.h"
#include "../pnm_frame_rules.h"
#include "../runtime_diagnostics.h"
#include "../unit_health_display.h"
#include "../destructible_health.h"
#include "../tactical_zoom.h"
#include "../tactical_range_input.h"
#include "../tactical_navigation_rules.h"
#include "../tactical_movement_presentation.h"
#include "../tactical_background_action_rules.h"
#include "../tactical_ai_group_rules.h"
#include "../tactical_ai_target_rules.h"
#include "../tactical_reaction_fire_rules.h"
#include "../tactical_rng.h"
#include "../predator_blast_rules.h"
#include "../strategic_formation_bonus_rules.h"
#include "../display_settings.h"
#include "../advanced_rendering.h"
#include "../render_perf.h"
#include "../render_rows.h"
#include "../legacy_rgb.h"
#include "../gpu_postprocess.h"
#include "../spellcross.h"
#include "../fs_archive.h"
#include "../fsu_archive.h"
#include "../spell_units.h"
#include "../sprites.h"
#include "../other.h"

#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <regex>
#include <tuple>
#include <array>
#include <algorithm>
#include <unordered_map>
#include <random>
#include <chrono>
#include <climits>
#include <filesystem>
#include <cwctype>

#include "wx/dcgraph.h"
#include "wx/dcbuffer.h"
#include <wx/rawbmp.h>

#include <wx/msgdlg.h>
#include <wx/log.h>

#include <type_traits>
#include <sstream>
#include <cstring>


// get total size (in pixels) of map
tuple<int, int> SpellMap::GetMapSurfaceSize()
{
	return tuple(pic_x_size, pic_y_size);
}

// call whenever scroll or screen changes
// it allocates render buffer and fixes scroller limits
int SpellMap::RenderPrepare(TScroll* scroll)
{
	if (!IsLoaded())
		return(1);
	// default scroller
	if (!scroll)
		scroll = &scroller;

	// get surface size
	tie(surf_x, surf_y) = scroll->GetSurface();
	/*surf_x = bmp.GetWidth();
	surf_y = bmp.GetHeight();*/

	// reinit of surface changed (this is only needed when map is smaller than screen)
	if (pic && (surf_x != last_surf_x || surf_y != last_surf_y))
	{
		delete[] pic;
		pic = NULL;
		pic_y_buffer.clear();
	}

	// remember last surface size
	last_surf_x = surf_x;
	last_surf_y = surf_y;

	// allocate maximum indexed image memory for entire map	
	if (!pic)
	{
		// new render buffer size
		pic_x_size = (std::max)((x_size) * 80 + 40, surf_x);
		pic_y_size = (std::max)(MSYOFS + 60 + 47 + (y_size) * 24 + MSYOFS, surf_y);
		// allocate it
		pic = new uint8_t[pic_x_size * pic_y_size];
		// buffer end for range checking
		pic_end = &pic[pic_x_size * pic_y_size];
		// surface modified flag (used mainly for rearranging HUD buttons)
		surf_modified = true;
		// make y buffer
		pic_y_buffer.assign(pic_x_size, -1);
	}
	if (!pic)
		return(1);

	// limit scroller to valid range
	// Both the player group mover and enemy pathfinder may legally use the
	// entire DTA tile grid. In tactical mode the old hard-coded camera inset
	// (left 120, top 250, right 240, bottom 400 pixels) made edge tiles
	// unreachable by scrolling, leaving live units able to walk and fight
	// beyond the visible viewport. Keep the normal viewport-to-map limits for
	// every mode instead of imposing a separate invisible battlefield border.
	const int scroll_x_max = (std::max)(0, pic_x_size - surf_x);
	const int scroll_y_max = (std::max)(0, pic_y_size - surf_y);
	scroll->CheckScroll(0, 0, scroll_x_max, scroll_y_max);

	// top-left visible portion of buffer (surface origin)	
	auto [x_pos, y_pos] = scroll->GetScroll();
	surf_x_origin = (x_pos >= 80 ? (80) : (0)) + (x_pos % 80);
	surf_y_origin = (y_pos / 48 <= MSYOFST ? (y_pos / 48) * 48 : MSYOFST * 48) + (y_pos % 48);

	// tiles to draw
	xs_size = surf_x / 80 + 3;
	ys_size = surf_y / 24 + 12;
	// scroll offset in tiles
	auto [dx, dy] = scroll->GetScroll();
	xs_ofs = dx / 80 - 1;
	ys_ofs = dy / 48 - MSYOFST;
	if (xs_ofs < 0)
		xs_ofs = 0;
	if (ys_ofs < 0)
		ys_ofs = 0;
	if (xs_ofs + xs_size > x_size)
		xs_size = x_size - xs_ofs;
	if (ys_ofs + ys_size > y_size)
		ys_size = y_size - ys_ofs;

	return(0);
}
// return true if surface was modified in last RenderPrepare()
int SpellMap::isRenderSurfModified()
{
	return(surf_modified);
}
// call to commit surface modified flag
int SpellMap::CommitRenderSurfModified()
{
	int temp = surf_modified;
	surf_modified = false;
	return(temp);
}

// returns currently visible tiles positions
vector<MapXY> SpellMap::GetVisibleTiles()
{
	vector<MapXY> list;
	list.reserve(x_size * y_size);
	for (int y = ys_ofs; y < ys_ofs + ys_size; y++)
		for (int x = xs_ofs; x < xs_ofs + xs_size; x++)
			list.emplace_back(x, y);
	list.shrink_to_fit();
	return(list);
}



// get rect portion of last rendered buffer (indexed map color)
int SpellMap::GetRender(uint8_t* buf, int x_size, int y_size, int x_pos, int y_pos)
{
	if (!buf || x_size <= 0 || y_size <= 0)
		return 1;
	std::memset(buf, 0, static_cast<size_t>(x_size) * y_size);
	if (screen_pixels.empty() || screen_surface_width <= 0)
		return 1;

	const int first_x = (std::max)(0, x_pos);
	const int last_x = (std::min)(screen_surface_width, x_pos + x_size);
	if (first_x >= last_x)
		return 0;
	for (int y = 0; y < y_size; ++y)
	{
		const int source_y = y + y_pos;
		if (source_y < 0 || source_y >= hud_surface_height)
			continue;
		std::memcpy(&buf[static_cast<size_t>(y) * x_size + first_x - x_pos],
			&screen_pixels[static_cast<size_t>(source_y) * screen_surface_width + first_x],
			last_x - first_x);
	}
	return 0;
}

// configure map elements visibility
void SpellMap::SetRender(bool wL1, bool wL2, bool wL3, bool wL4, bool wSTCI, bool wUnits, bool wSound, bool wSoundLoop, bool wEvents, bool highlight_obj)
{
	this->wL1 = wL1;
	this->wL2 = wL2;
	this->wL3 = wL3;
	this->wL4 = wL4;
	this->wSTCI = wSTCI;
	this->wUnits = wUnits;
	this->wSound = wSound;
	this->wSoundLoop = wSoundLoop;
	this->wEvents = wEvents;
	this->wHighlight_obj = highlight_obj;
}

// set gamma correction for rendering
void SpellMap::SetGamma(double value)
{
    gamma = std::clamp(value, 0.5, 2.0);
    spellcross_display::SetGamma(gamma);
    // Other in-game gamma controls share the same persisted display settings.
    last_gamma = 0.0;
}
double SpellMap::GetGamma()
{
    return spellcross_display::Current().gamma;
}

// render frame
int SpellMap::Render(wxBitmap& bmp, TScroll* scroll, SpellTool* tool, std::function<void(void)> hud_buttons_cb, int zoom_percent, int display_scale_percent)
{
    auto& perf=spellcross_perf::Current();
    const bool profiling=perf.enabled && !scroll;
    const auto perfStart=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
	if (!bmp.IsOk() || bmp.GetWidth() <= 0 || bmp.GetHeight() <= 0)
		return 1;
	int i;
	int m, n;

	// default scroller
	if (!scroll)
		scroll = &scroller;

	// rescale scroller surface if needed
	zoom_percent = std::clamp(zoom_percent, 50, 300);
    // Render terrain + HUD to a logical (unscaled) indexed surface. Expand
    // final RGB pixels by nearest-neighbour when writing the physical bitmap:
    // no bilinear filtering and no change in authored tile/HUD coordinates.
    display_scale_percent = display_scale_percent == 125 ? 125 : 100;
    const int physical_width = bmp.GetWidth();
    const int physical_height = bmp.GetHeight();
    const int screen_width = (physical_width * 100 + display_scale_percent - 1) / display_scale_percent;
    const int screen_height = (physical_height * 100 + display_scale_percent - 1) / display_scale_percent;
	scroll->SetSurface(spellcross_tactical::MapExtent(screen_width, zoom_percent),
		spellcross_tactical::MapExtent(screen_height, zoom_percent));

	// skip if invalid pointer
	if (!IsLoaded())
		return(1);

	// prepare scroll & buffer
	if (RenderPrepare(scroll))
		return(1);

	// Tactical MOVE overlays share one async cache with enemy/panic/reaction
	// movement. A background task can evict the selected unit's range without
	// changing the selection or firing another mouse event. Heal that stale
	// preview when it is actually visible, BEFORE LockMap()/ResultLock() below:
	// FindRange() can wait for the worker and must never run under those locks.
	if (viewingUnitMoveRange() && unit_selection && !unit_selection->isMoving() &&
		!enemy_turn_running && !panic_turn_running &&
		!reaction_fire_active && reaction_fire_queue.empty())
		RefreshSelectedMovePreview();

	// find selection tiles
	auto msel = GetSelections(scroll);
	MapXY cursor;
	if (msel.size() && msel[0].IsSelected())
		cursor = msel[0];

	// clear used surface range
	for (int y = 0; y < (std::min)(surf_y, pic_y_size - surf_y_origin); y++)
	{
		uint8_t* src = &pic[surf_x_origin + (surf_y_origin + y) * pic_x_size];
		std::memset((void*)src, MAP_BACK_COLOR, (std::min)(surf_x, pic_x_size - surf_x_origin));
	}


	// check unit on cursor
	MapUnit* cursor_unit = GetCursorUnit(scroll);

	// lock stuff while rendering	
	LockMap();
	unit_range->ResultLock(true);
	unit_view->ResultLock(true);
	// The shared worker can last have published an AI or reaction unit. Only
	// colour MOVE tiles when the completed range still matches this unit's AP
	// and position. Both results are protected by the range result lock here.
	m_render_move_range_current = unit_range->HasCachedMoveRangeLocked(unit_selection);

    // Tactical rendering does not edit the map. Avoid copying entire terrain,
    // object and marker layers on every camera frame. Only the map editor
    // needs copies for its mutable clipboard preview, under the same lock.
    const bool editorPreview = !isGameMode();
    std::vector<MapSprite> previewTiles;
    std::vector<MapLayer3> previewL3;
    std::vector<MapLayer4> previewL4;
    std::vector<MapXY> previewStart;
    std::vector<MapXY> previewEscape;
    std::vector<MapXY> previewTargets;
    if (editorPreview)
    {
        previewTiles = this->tiles;
        previewL3 = this->L3;
        previewL4 = this->L4;
        previewStart = this->start;
        previewEscape = this->escape;
        previewTargets = this->target;
    }
    auto& tiles = editorPreview ? previewTiles : this->tiles;
    auto& L3 = editorPreview ? previewL3 : this->L3;
    auto& L4 = editorPreview ? previewL4 : this->L4;
    auto& start = editorPreview ? previewStart : this->start;
    auto& escape = editorPreview ? previewEscape : this->escape;
    auto& targets = editorPreview ? previewTargets : this->target;

	// edit tool pre-processing:	// edit tool pre-processing:
	/*if(msel.size() && tool && tool->isObject())
	{
		// object tool selected (house, etc.)
		auto obj = tool->GetObject();
		// place object's tiles to L1
		obj->PlaceMapTiles(tiles,x_size,y_size,msel[0]);
	}*/
	/*if(msel.size() && tool && tool->isTool())
	{
		// tool selected (trees, etc.)
		auto tool_sprites = terrain->GetToolSprites(*tool);
		PasteRandSprites(tiles, msel, tool_sprites);
	}*/

	// clipboard layers override:
	if (editorPreview && msel.size())
	{
		// Apply paste previews only to editor-owned copies, never live game data.
		PasteBuffer(tiles, L3, L4, start, escape, targets, msel[0]);
	}

	// Before battle reveal ONLY the valid START tiles where a company can
	// actually be placed. All other terrain, objects, effects and units stay
	// black. Do not mutate the real fog-of-war view: the battle will calculate
	// it normally once the player finishes deploying.
	std::vector<uint8_t> deployment_allowed;
	if (deployment_mode)
	{
		deployment_allowed.assign(static_cast<size_t>(x_size) * y_size, 0);
		for (const MapXY& pos : start)
			if (pos.x >= 0 && pos.x < x_size && pos.y >= 0 && pos.y < y_size)
				deployment_allowed[static_cast<size_t>(ConvXY(pos.x, pos.y))] = 1;
	}
	const auto deployment_tile_hidden = [&](int index) -> bool {
		return deployment_mode &&
			(index < 0 || static_cast<size_t>(index) >= deployment_allowed.size() ||
			 !deployment_allowed[static_cast<size_t>(index)]);
	};

	int use_view_mask = !deployment_mode && !show_map_cheat && (game_mode || units_view_debug_mode);

	// FIX: v game mode se renderuje jen to, co je ve view masce.
	// U nkterch map je view mask po startu przdn (vude 0) => ern obrazovka + HUD.
	// Pokud je maska przdn, doasn vypneme maskovn a mapu normln vykreslme.
	if (use_view_mask && unit_view)
	{
		bool any_visible = false;
		for (size_t k = 0; k < unit_view->view.size(); k++)
		{
			if (unit_view->view[k] != 0)
			{
				any_visible = true;
				break;
			}
		}
		if (!any_visible)
			use_view_mask = 0;
	}

	MapUnit* unit = GetSelectedUnit();

    // Experimental lighting is strictly presentation-only. Never inspect a
    // hidden neighbour or company for visual lighting. Deployment, editor,
    // range filters and dialog dimming keep the original rendering.
    const auto& renderSettings = spellcross_display::Current();
    const bool normalTactical = !editorPreview && wL1 && !render_filter && !default_filter &&
        !viewingUnitMoveRange() && !viewingUnitAttackRange() &&
        (use_view_mask || show_map_cheat || deployment_mode);
    const bool baseLighting = normalTactical && renderSettings.advanced_rendering && renderSettings.lighting_intensity>0;
    const bool directionalShadows = normalTactical && !params.is_night &&
        renderSettings.directional_shadows && renderSettings.shadow_strength>0;
    const int lightingGrade=baseLighting?renderSettings.lighting_intensity:0;
    const int ambientStrength=normalTactical&&renderSettings.ambient_occlusion?renderSettings.ambient_intensity:0;
    const bool rgbLighting = baseLighting || directionalShadows || ambientStrength;
    const int materialStrength=spellcross_enhanced::TextureStrength(zoom_percent,display_scale_percent)*
        renderSettings.material_intensity/100;
    const bool materialDetail = normalTactical && renderSettings.procedural_materials && materialStrength>0;
    const bool animatedWater=normalTactical&&renderSettings.animated_water&&renderSettings.water_intensity>0;
    const int waterStrength=animatedWater?renderSettings.water_intensity:0;
    const bool stockWaterPalette=spellcross_enhanced::StockWaterPalette(terrain->pal);
    const int waterPhase=animatedWater?static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            spellcross_perf::Clock::now().time_since_epoch()).count()/35%128):0;
    const int atmosphere=normalTactical&&renderSettings.atmosphere_intensity>0?renderSettings.atmosphere:0;
    const int atmosphereIntensity=atmosphere?renderSettings.atmosphere_intensity:0;
    const bool weatherV2=atmosphere&&renderSettings.atmosphere_v2;
    const bool postprocess=normalTactical&&(renderSettings.post_bloom||renderSettings.post_contrast||renderSettings.post_vignette||renderSettings.post_grain);
    const bool foregroundMask=weatherV2||postprocess;
    const bool visibleCasters=directionalShadows||ambientStrength||foregroundMask;
    const int atmospherePhase=atmosphere?static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            spellcross_perf::Clock::now().time_since_epoch()).count()/35%65536):0;
    const bool enhancedGround = rgbLighting || materialDetail || animatedWater || atmosphere || postprocess;
    const bool explicitFilter = normalTactical && renderSettings.tactical_filter!=spellcross_filters::Legacy;
    const bool newFilters = normalTactical && (explicitFilter ||
        renderSettings.tactical_dedither || renderSettings.tactical_sharpen>0);
    // The selected scaling kernel replaces (rather than stacks with) the
    // old procedural edge reconstruction. Legacy mode keeps that option.
    const bool spriteUpscale = normalTactical && !explicitFilter &&
        renderSettings.procedural_upscaling && zoom_percent * display_scale_percent > 10000;
    bool gpuCandidate=false;
#ifdef _WIN32
    gpuCandidate=renderSettings.gpu_acceleration && normalTactical &&
        (enhancedGround||spriteUpscale||newFilters) && spellcross_gpu::Supports(renderSettings.tactical_filter);
#endif
    if(profiling)
    {
        perf.pendingProfile={physical_width,physical_height,zoom_percent,display_scale_percent,
            int(renderSettings.smooth_scaling),renderSettings.tactical_filter,
            int(renderSettings.tactical_dedither),renderSettings.tactical_sharpen,
            int(renderSettings.advanced_rendering),int(renderSettings.procedural_materials),
            int(renderSettings.procedural_upscaling),int(rgbLighting),int(materialDetail),
            int(spriteUpscale),int(newFilters),int(normalTactical),int(params.is_night),
            int(renderSettings.gpu_acceleration),0,renderSettings.lighting_intensity,
            int(renderSettings.directional_shadows),renderSettings.shadow_strength,int(directionalShadows),
            int(renderSettings.original_shadows),int(renderSettings.material_v2),renderSettings.material_intensity,
            int(renderSettings.animated_water),renderSettings.water_intensity,
            renderSettings.shadow_direction,renderSettings.shadow_length,renderSettings.shadow_softness,
            int(renderSettings.contact_shadows),renderSettings.atmosphere,renderSettings.atmosphere_intensity,
            int(renderSettings.ambient_occlusion),renderSettings.ambient_intensity,renderSettings.ambient_radius,
            int(renderSettings.atmosphere_v2),renderSettings.post_bloom,renderSettings.post_contrast,
            renderSettings.post_vignette,renderSettings.post_grain};
        perf.pendingReadback=0;
    }
    static thread_local spellcross_enhanced::GroundSurface groundLight;
    static thread_local spellcross_enhanced::SurfaceCache surfaceCache;
    // The projected world origin, not the scratch-buffer origin, anchors HD detail.
    const auto [textureWorldX, textureWorldY] = scroll->GetScroll();
    if (enhancedGround)
        groundLight.Reset(surf_x, surf_y, surf_x_origin, surf_y_origin,foregroundMask);
    const auto litTile = [&](int index) {
        if (deployment_mode) return !deployment_tile_hidden(index);
        return !use_view_mask || unit_view->view[index] >= 2;
    };
    const auto visibleElevation = [&](int x, int y, int fallback) {
        if (x < 0 || x >= x_size || y < 0 || y >= y_size) return fallback;
        const int index = ConvXY(x, y);
        return litTile(index) ? static_cast<int>(tiles[index].elev) : fallback;
    };

	// --- Render Layer 1 - ground sprites ---
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			int mxy = ConvXY(n + xs_ofs, m + ys_ofs * 2);

			// select view area
			uint8_t* fil = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);

			// game mode view range
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;

			// apply optional filter mask
			if (filter[mxy])
				fil = filter[mxy];

			// get sprite parameters			
			Sprite* sid = tiles[mxy].L1;
			char sn = sid->name[2];
			int sof = tiles[mxy].elev;

			// override sprite by plain one?
			if (!wL1)
			{
				// try get class glyph
				sid = terrain->GetTileGlyph(sid);
				// use blank one of not found
				if (!sid)
					sid = &spelldata->special.grid[sn - 'A'];
			}

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
            // Always retain the exact original indexed ground for compositing.
            sid->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
            if (enhancedGround && !fil && litTile(mxy))
            {
                const int tx = n + xs_ofs, ty = m + ys_ofs * 2;
                spellcross_enhanced::GroundLight light;
                if(baseLighting)
                {
                light.relief = spellcross_enhanced::Relief(
                    visibleElevation(tx - 1, ty, sof), visibleElevation(tx + 1, ty, sof),
                    visibleElevation(tx, ty - 2, sof), visibleElevation(tx, ty + 2, sof), sof);
                light.worldX = tx * 80 + ((ty & 1) ? 0 : 40);
                light.worldY = ty * 24 - sof * 18;
                light.object = renderSettings.contact_shadows && wL2 && tiles[mxy].L2 != nullptr;
                if (renderSettings.contact_shadows && wUnits)
                    for (MapUnit* visible = Lunit[mxy]; visible; visible = visible->next)
                    {
                        if ((deployment_mode && visible->is_enemy) ||
                            (use_view_mask && visible->is_visible < 2) ||
                            visible->hide || visible->isMoving() || !visible->unit)
                            continue;
                        if (visible->unit->isAir()) light.air = true;
                        else light.company = true;
                    }
                }
                const auto flags = sid->GetFlags();
                const bool flaggedWater=(flags&(Sprite::IS_WATER|Sprite::IS_FORD))!=0;
                // Retail game assets do not necessarily include editor context
                // flags. Actual T11/DEVAST water art is in MT/RK families;
                // require cycling pixels to distinguish dry variants.
                const bool stockWater=(animatedWater||foregroundMask)&&stockWaterPalette&&sid->land_type==1&&
                    spellcross_enhanced::StockWaterFamily(sid->name)&&
                    spellcross_enhanced::ContainsWaterCycle(sid->data,sid->y_size);
                const bool waterTile=flaggedWater||stockWater;
                using Material = spellcross_enhanced::Material;
                Material material = Material::Earth;
                if (flags & Sprite::IS_WOOD_BRIDGE) material = Material::Wood;
                else if (flags & (Sprite::IS_ROAD | Sprite::IS_BRIDGE)) material = Material::Road;
                else if (flags & (Sprite::IS_WATER | Sprite::IS_FORD | Sprite::IS_SWAPM | Sprite::IS_MUD))
                    material = Material::Wet;
                else if (flags & (Sprite::IS_CLIFF | Sprite::IS_RIDGE | Sprite::IS_HIGHLAND | Sprite::IS_BROKEN))
                    material = Material::Stone;
                else if (flags & Sprite::IS_SAND) material = Material::Sand;
                else if (flags & (Sprite::IS_GRASS | Sprite::IS_DGRASS)) material = Material::Grass;
                // Retain V2's original lighting even when the new materials
                // are switched off (or on): separate options are independent.
                const bool smoothMaterial = (flags &
                    (Sprite::IS_WATER | Sprite::IS_ROAD | Sprite::IS_BRIDGE |
                     Sprite::IS_WOOD_BRIDGE | Sprite::IS_FORD)) != 0;
                groundLight.Mark(sid->data, sid->y_size, sid->y_ofs,
                    mxx, myy, &light, smoothMaterial, material,baseLighting,&surfaceCache,lightingGrade,
                    (animatedWater||foregroundMask) && waterTile,
                    animatedWater&&renderSettings.water_v2&&stockWater);
            }
            else if (enhancedGround)
                groundLight.Mark(sid->data, sid->y_size, sid->y_ofs,
                    mxx, myy, nullptr, false);
		}
	}

	// render 3D terrain mesh overlay (for debug only)
	/*for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			// get sprite parameters
			Sprite* sid = L1[(m + ys_ofs * 2) * x_size + n + xs_ofs];
			int sof = elev[(m + ys_ofs * 2) * x_size + n + xs_ofs];

			// render sprite
			int mxx = n * 80 + ((m & 1 != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			sid->RenderTileWires(pic, pic_end, mxx, myy, pic_x_size, 252);
		}
	}*/


    // All subsequent opaque indexed writes remove ground ownership at the
    // original rasterizer, even for an identical palette index. Keep the
    // existing depth order, fog checks and original bitmap unchanged.
    // Collect projected silhouettes during the same visible foreground draws.
    const spellcross_enhanced::GroundOcclusionScope groundCoverage(
        enhancedGround ? &groundLight : nullptr, pic, pic_x_size,
        editorPreview || renderSettings.original_shadows,
        directionalShadows?renderSettings.shadow_strength:0,
        renderSettings.shadow_direction,renderSettings.shadow_length,renderSettings.shadow_softness,
        ambientStrength,renderSettings.ambient_radius,foregroundMask);

	// --- Render Layer 3 - ANM animations ---
	if (wL3)
	{
		for (i = 0; i < L3.size(); i++)
		{
			MapLayer3* anm = &L3[i];

			// skip if not in visible area
			if (anm->x_pos < xs_ofs || anm->x_pos >= (xs_ofs + xs_size) || anm->y_pos < ys_ofs * 2 || anm->y_pos >= (ys_ofs * 2 + ys_size))
				continue;
			MapXY pos = MapXY(anm->x_pos, anm->y_pos);
			int mxy = ConvXY(pos);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(anm->x_pos, anm->y_pos);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;
			else if (!use_view_mask && !anm->Compare(anm_selection) && cursor == pos && wHighlight_obj)
				fil = terrain->filter.goldpal; // highlight animation
			else if (!use_view_mask && anm->Compare(anm_selection) && sel_blink_state)
				fil = terrain->filter.goldpal; // highlight animation

			// L1 elevation
			int sof = tiles[mxy].elev;

			// get sprite
			Sprite* frame = anm->anim->frames[anm->frame_ofs];

			// render sprite
			int mxx = (anm->x_pos - xs_ofs) * 80 + ((((anm->y_pos - ys_ofs * 2) & 1) != 0) ? 0 : 40);
			int myy = (anm->y_pos - ys_ofs * 2) * 24 - sof * 18 + MSYOFS + 50;
			frame->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}

	// --- Render special tiles - START/ESCAPE/TARGET---
	if (wSTCI)
	{
		// for each special sprite type
		vector<MapXY>* spec[] = { &start, &escape, &targets };
		Sprite* spec_sprite[] = { start_sprite, escape_sprite, target_sprite };
		// During placement only the START crosses are meaningful;
		// ESCAPE/TARGET markers belong to the battle that starts afterwards.
		for (int sid = 0; sid < (deployment_mode ? 1 : 3); sid++)
		{
			if (!spec_sprite[sid])
				continue;

			for (i = 0; i < spec[sid]->size(); i++)
			{
				MapXY* pos = &(*spec[sid])[i];

				// skip if not in visible area
				if (pos->x < xs_ofs || pos->x >= (xs_ofs + xs_size) || pos->y < ys_ofs * 2 || pos->y >= (ys_ofs * 2 + ys_size))
					continue;
				int mxy = ConvXY(pos->x, pos->y);

                // Retail goal squares are objectives, NOT fog-of-war
                // discoveries: display the red cross even before terrain is
                // explored. This also feeds the full-map minimap renderer.
                // START markers and all terrain/unit fog rules stay intact.
                uint8_t* fil = GetUnitRangeFilter(pos->x, pos->y);
                if (deployment_tile_hidden(mxy))
                    continue;
                if (use_view_mask && sid == 0 && unit_view->view[mxy] == 0)
                    continue;
                if (use_view_mask && sid != 0)
                    fil = default_filter;
                else if (use_view_mask && unit_view->view[mxy] == 1)
                    fil = terrain->filter.darkpal;

				// L1 elevation
				int y_elev = tiles[mxy].elev;

				// render sprite
				int mxx = (pos->x - xs_ofs) * 80 + ((((pos->y - ys_ofs * 2) & 1) != 0) ? 0 : 40);
				int myy = (pos->y - ys_ofs * 2) * 24 - y_elev * 18 + MSYOFS + 50;
				const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			spec_sprite[sid]->Render(pic, pic_end, mxx, myy, pic_x_size, fil);

			}
		}
	}


	// --- Render selection tiles (persistent ones) ---
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs * 2;
			int mxy = ConvXY(x_pos, y_pos);

			// Suppress selection overlays on non-deployment terrain too.
			if (deployment_tile_hidden(mxy))
				continue;
			// skip if not selected
			if (!select[mxy])
				continue;

			// remap tile colors
			uint8_t fil[256];
			fil[193] = 230;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			// override by selector
			spr = &spelldata->special.select[spr->GetSlope() - 'A'];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
			const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			spr->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}

	// --- Render cursor selection tiles ---
	if (msel.size() && msel[0].IsSelected())
	{
		for (i = 0; i < msel.size(); i++)
		{
			n = msel[i].x - xs_ofs;
			m = msel[i].y - ys_ofs * 2;

			if (n < 0 || m < 0 || (m + ys_ofs * 2) >= y_size || (n + xs_ofs) >= x_size)
				continue;
			int mxy = ConvXY(n + xs_ofs, m + ys_ofs * 2);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;

			// get map tile
			Sprite* sid = tiles[mxy].L1;
			int sof = tiles[mxy].elev;

			// get sprite
			char sn = sid->name[2];

			// override sprite by selector
			sid = &spelldata->special.select[sn - 'A'];

			// draw selection sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;
			const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
			sid->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}



	// --- Render Layer 4 - PNM animations ---
	if (wL4)
	{
		for (i = 0; i < L4.size(); i++)
		{
			MapLayer4* pnm = &L4[i];

			// skip if not in visible area
			if (pnm->x_pos < xs_ofs || pnm->x_pos >= (xs_ofs + xs_size) || pnm->y_pos < ys_ofs * 2 || pnm->y_pos >= (ys_ofs * 2 + ys_size))
				continue;
			MapXY pos = MapXY(pnm->x_pos, pnm->y_pos);
			int mxy = ConvXY(pos);

			// game mode view range
			uint8_t* fil = GetUnitRangeFilter(pnm->x_pos, pnm->y_pos);
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (use_view_mask && unit_view->view[mxy] == 1)
				fil = terrain->filter.darkpal;
			else if (!use_view_mask && pos == cursor && wHighlight_obj)
				fil = terrain->filter.goldpal; // highlight animation
			else if (!use_view_mask && pnm->Compare(pnm_selection) && sel_blink_state)
				fil = terrain->filter.goldpal; // highlight selected animation



			// L1 elevation
			int y_elev = tiles[mxy].elev;

			// get sprite
			Sprite* frame = pnm->anim ? pnm_frame_rules::get(pnm->anim->frames, pnm->frame_ofs) : nullptr;
			if (!frame)
				continue;

			// render sprite
			int mxx = (pnm->x_pos - xs_ofs) * 80 + pnm->x_ofs + ((((pnm->y_pos - ys_ofs * 2) & 1) != 0) ? 0 : 40);
			int myy = (pnm->y_pos - ys_ofs * 2) * 24 + pnm->y_ofs - y_elev * 18 + MSYOFS + 50;
			frame->Render(pic, pic_end, mxx, myy, pic_x_size, fil);
		}
	}



	// --- Render Layer 2 - Objects ---
	// --- Redner Units ---
	MapXY attack_pos;
	MapXY target_pos;
	MapUnit* attacker = NULL;
	SpellUnitRec* target = NULL;
	for (m = 0; m < ys_size; m++)
	{
		if (m + ys_ofs * 2 >= y_size)
			break;
		for (n = 0; n < xs_size; n++)
		{
			if (n + xs_ofs >= x_size)
				break;
			MapXY pos = MapXY(n + xs_ofs, m + ys_ofs * 2);
			int mxy = ConvXY(pos);

			// select view area
			uint8_t* filter = GetUnitRangeFilter(n + xs_ofs, m + ys_ofs * 2);

			// tile selected
			int is_selected = (msel.size() && msel[0].IsSelected() && msel[0].x - xs_ofs == n && msel[0].y - ys_ofs * 2 == m);

			// first unit to render
			MapUnit* unit = Lunit[mxy];
			// L1 tile
			MapSprite* tile = &tiles[mxy];
			Sprite* sid = tile->L1;
			int sof = tile->elev;
			char slope = sid->name[2];
			// L2 tile
			Sprite* sid2 = tile->L2;

			// game mode view range
			int hide_units = use_view_mask && unit_view->view[mxy] < 1;
			if (deployment_tile_hidden(mxy))
				continue;
			if (use_view_mask && unit_view->view[mxy] == 0)
				continue;
			else if (hide_units)
				filter = terrain->filter.darkpal;

			// render origin
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50/* + sid->y_ofs*/;

			// 3 pass render: 1) air units, 2) objects, 3) rest of units
			for (int pass = 0; pass < 3; pass++)
			{
				// units render:
				while (wUnits && unit && !hide_units)
				{
					// Pre-battle placement does not reveal enemy/scenario troops
					// hidden behind the normal tactical fog of war.
					if (deployment_mode && unit->is_enemy)
					{
						unit = unit->next;
						continue;
					}
					if ((pass == 0 && unit->unit->isAir()) || pass == 2)
					{
						if (unit->is_visible < 2 && use_view_mask)
						{
							unit = unit->next;
							continue;
						}

						// render unit
						uint8_t* filter_unit = render_filter;
						if (cursor_unit == unit && !use_view_mask)
							filter_unit = terrain->filter.goldpal;
                        int unit_x = mxx, unit_y = myy;
                        // The sprite alone moves between tiles. Coordinates, hit tests,
                        // AP, terrain occupancy and LOS remain at the committed tile.
                        if (unit->move_state == MapUnit::MOVE_STATE::MOVE &&
                            unit->move_presentation_phase > 0 &&
                            unit->move_step < unit->move_nodes.size())
                        {
                            const auto next = unit->move_nodes[unit->move_step].pos;
                            const int dst = ConvXY(next.x, next.y);
                            if (dst >= 0 && dst < static_cast<int>(tiles.size()) && tiles[dst].L1)
                            {
                                const auto [sx, sy] = GetPosOrigin(unit->coor);
                                const auto [dx, dy] = GetPosOrigin(next);
                                unit_x += spellcross_tactical::movement::Offset(dx-sx, unit->move_presentation_phase);
                                unit_y += spellcross_tactical::movement::Offset(dy-sy, unit->move_presentation_phase);
                            }
                        }
                        int top_y_ofs;
                        {
                            const spellcross_enhanced::ShadowCasterScope caster(
                                unit_y+sid->y_ofs+sid->y_size/2,
                                visibleCasters&&litTile(mxy)&&!filter&&!filter_unit,!unit->unit->isAir());
                            top_y_ofs = unit->Render(terrain, pic, pic_end, unit_x, unit_y, pic_x_size, filter_unit, filter, sid, w_unit_hud);
                        }

						// store attack-target positions in buffer (for projectile trajectory calculation)
						if (unit->isAttacker())
						{
							attacker = unit;
							attack_pos = MapXY(mxx + unit->attack_fire_x_org, myy + unit->attack_fire_y_org + sid->y_ofs - attacker->unit->isAir() * SpellUnitRec::AIR_UNIT_FLY_HEIGHT);
						}
						if (unit->isTarget())
						{
							target = unit->unit;
							target_pos = MapXY(mxx + 40, myy + sid->y_ofs + sid->y_size / 2 - target->isAir() * SpellUnitRec::AIR_UNIT_FLY_HEIGHT);
						}

						// render fire PNM animation
						if (unit->attack_state == MapUnit::ATTACK_STATE::FLIGHT && unit->attack_fire_pnm)
						{
							auto* pnm = unit->attack_fire_pnm;
							auto* frame = pnm->frames[unit->attack_fire_frame];
							int org_x = mxx + unit->attack_fire_x_org - (pnm->x_max + pnm->x_min) / 2;
							int org_y = myy + unit->attack_fire_y_org - (pnm->y_max + pnm->y_min) / 2;
							frame->Render(pic, pic_end, org_x, org_y, pic_x_size, filter);
						}

						// render hit PNM animation
						if (unit->attack_state == MapUnit::ATTACK_STATE::HIT && unit->attack_hit_pnm)
						{
							auto* frame = unit->attack_hit_pnm->frames[unit->attack_hit_frame];
							frame->Render(pic, pic_end, mxx, myy, pic_x_size, filter);
						}

						// render selection pointer for selected unit
						if (unit_selection && unit_selection == unit)
						{
							Sprite* frame = pnm_sipka.anim ? pnm_frame_rules::get(pnm_sipka.anim->frames, pnm_sipka.frame_ofs) : nullptr;
							if (frame)
                            {
                                const spellcross_enhanced::ForegroundLayerScope overlay(spellcross_enhanced::PixelLayer::Overlay);
								frame->Render(pic, pic_end, unit_x, unit_y + top_y_ofs - pnm_sipka.anim->y_max - 8, pic_x_size, filter);
                            }
						}
					}
					else
						break;
					// go to next unit at this position
					unit = unit->next;
				}

				// object render:
				if (wL2 && pass == 1 && sid2)
				{
					auto filt = filter;
					if (!use_view_mask && cursor == pos && wHighlight_obj)
						filt = terrain->filter.goldpal;
					const spellcross_enhanced::ForegroundLayerScope scenery(spellcross_enhanced::PixelLayer::Scenery);
                    const spellcross_enhanced::ShadowCasterScope caster(
                        myy+sid->y_ofs+sid->y_size/2,
                        visibleCasters&&litTile(mxy)&&!filt);
					sid2->Render(pic, pic_end, mxx, myy + sid->y_ofs, pic_x_size, filt);
				}

				// render tile/object hit PNM animation
				if (wL2 && pass == 2 && tile->hit_pnm)
				{
					auto* frame = tile->hit_pnm->frames[tile->hit_pnm_frame];
					frame->Render(pic, pic_end, mxx, myy, pic_x_size, filter);
				}

				// mark target tile position
				if (tile->is_target)
					target_pos = MapXY(mxx + 40, myy + sid->y_ofs + sid->y_size / 2);
			}
		}
	}

	// render projectile
	if (attacker && attacker->attack_state == MapUnit::ATTACK_STATE::FLIGHT && attack_pos.IsSelected() && target_pos.IsSelected() && attacker->unit && attacker->unit->hasProjectile(target))
	{
		// NOTE: do not use 'unit' here (it is the tile-loop iterator and may be NULL).
		double angle = attacker->unit_angle;
		if (attacker->unit->projectile)
		{
			auto* glyph = attacker->unit->projectile->GetGlyph(angle);
			if (glyph)
			{
				int dx = target_pos.x - attack_pos.x;
				int dy = target_pos.y - attack_pos.y;
				int denom = (attacker->attack_proj_delay > 0) ? attacker->attack_proj_delay : 1;
				int mxx = attack_pos.x + dx * attacker->attack_proj_step / denom - glyph->x_size / 2;
				int myy = attack_pos.y + dy * attacker->attack_proj_step / denom - glyph->y_size / 2;
				glyph->Render(pic, pic_end, pic_x_size, mxx, myy);
			}
		}
	}



	// show debug order lines
	/*for(int k = 0; k < (int)dbg_ord.size()-1; k++)
	{
		MapXY mxy = dbg_ord[k];
		MapXY nxy = dbg_ord[k+1];

		// skip if not in visible area
		if(mxy.x < xs_ofs || mxy.x >= (xs_ofs + xs_size) || mxy.y < ys_ofs * 2 || mxy.y >= (ys_ofs * 2 + ys_size))
			continue;
		if(nxy.x < xs_ofs || nxy.x >= (xs_ofs + xs_size) || nxy.y < ys_ofs * 2 || nxy.y >= (ys_ofs * 2 + ys_size))
			continue;

		// L1 elevation
		Sprite* mspr = tiles[ConvXY(mxy)].L1;
		int m_y_elev = tiles[ConvXY(mxy)].elev;
		Sprite* nspr = tiles[ConvXY(nxy)].L1;
		int n_y_elev = tiles[ConvXY(nxy)].elev;

		// line ends
		int mxx = (mxy.x - xs_ofs)*80 + ((((mxy.y - ys_ofs*2) & 1) != 0) ? 0 : 40) + mspr->x_size/2;
		int myy = (mxy.y - ys_ofs * 2) * 24 - m_y_elev*18 + MSYOFS + 50 + mspr->y_ofs + mspr->y_size/2;
		int nxx = (nxy.x - xs_ofs)*80 + ((((nxy.y - ys_ofs*2) & 1) != 0) ? 0 : 40) + nspr->x_size/2;
		int nyy = (nxy.y - ys_ofs * 2) * 24 - n_y_elev*18 + MSYOFS + 50 + nspr->y_ofs + nspr->y_size/2;

		plot_line(pic, pic_end, 0, 0, pic_x_size, 252, mxx,myy, nxx,nyy);
	}*/


	// --- Redner Layer 7+8 sound marks ---
	terrain->font->SetFilter(terrain->filter.darker);
	for (auto& sound : sounds->sounds)
	{
		if (!(sound.GetType() == MapSound::SoundType::LOOP && wSoundLoop || sound.GetType() == MapSound::SoundType::RANDOM && wSound))
			continue;
		auto pos = sound.GetPosition();

		// skip if not in visible area
		if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
			continue;
		int mxy = ConvXY(pos);

		// get tile
		Sprite* spr = tiles[mxy].L1;
		int sof = tiles[mxy].elev;

		// render sprite
		n = pos.x - xs_ofs;
		m = pos.y - ys_ofs * 2;
		int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
		int myy = m * 24 - sof * 18 + MSYOFS + 50;

		bool blink = (&sound == sound_selection) & sel_blink_state;

		int color = (blink) ? 214 : 252;
		string glyph = "\x1F";
		if (sound.GetType() == MapSound::SoundType::LOOP)
		{
			glyph += " \x1E";
			color = (!blink) ? 214 : 252;//217;
		}

		terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs - 7, 80, spr->y_size, glyph, color, 254, SpellFont::SOLID);
		string hstr = string(sound.GetName());
		terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs + 7, 80, spr->y_size, hstr, color, 254, SpellFont::SOLID);
	}




	// --- Events:
	if (wEvents)
	{
		terrain->font->SetFilter(terrain->filter.darker);
		terrain->font7->SetFilter(terrain->filter.darker);

		// render event-unit connection lines:
		for (auto& evt : events->GetEvents())
		{
			if (!evt->hasPosition())
				continue;
			auto ev_pos = evt->GetPosition();

			// event position in surface
			Sprite* spr = tiles[ConvXY(ev_pos)].L1;
			auto [mxx, myy] = GetSurfPos(ev_pos);
			mxx += 40;
			myy += spr->y_ofs + spr->y_size / 2;

			for (auto& unit : evt->units)
			{
				// unit position in surface
				Sprite* spr = tiles[ConvXY(unit.unit->coor)].L1;
				auto [mxx2, myy2] = GetSurfPos(unit.unit->coor);
				mxx2 += 40;
				myy2 += spr->y_ofs + spr->y_size / 2;
				if (unit.unit->unit->isAir())
					myy2 -= SpellUnitRec::AIR_UNIT_FLY_HEIGHT;

				int is_selected = (cursor_unit == unit.unit || evt == GetSelectEvent());

				const struct { int x; int y; int color; } ofs[] = { {0,0,252},{0,1,253},{0,-1,253},{1,0,253},{-1,0,253} };
				for (int k = (is_selected * 4); k >= 0; k--)
					plot_line(pic, pic_end, 0, 0, pic_x_size, ofs[k].color, mxx + ofs[k].x, myy + ofs[k].y, mxx2 + ofs[k].x, myy2 + ofs[k].y);
			}
		}

		auto start_evts = events->GetMissionStartEvent();

		// render event marks:
		events->ListerClear();
		while (true)
		{
			// get some events at the same position
			auto list = events->ListerGet();
			if (list.empty())
				break;

			// skip if not in visible area
			MapXY pos = list[0]->GetPosition();
			int mxy = ConvXY(pos);
			if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
				continue;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			n = pos.x - xs_ofs;
			m = pos.y - ys_ofs * 2;
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

			std::vector<string> labels;
			std::vector<int> colors;
			for (auto& evt : list)
			{
				std::string label = "\x1C";
				if (evt->is_objective)
					label += "\x17";
				label += evt->type_name;
				if (evt->probability != 100)
					label += string_format("(%d%%)", evt->probability);
				if (!evt->units.empty())
					label += "\x1A";
				if (!evt->texts.empty())
					label += "\x1B";
				if (!evt->video.empty())
					label += "\x16";
				labels.push_back(label);
				bool is_selected = (GetSelectEvent() == evt && !evt->in_placement);
				int color = (is_selected && sel_blink_state) ? 214 : 252;
				colors.push_back(color);
			}

			terrain->font->Render(pic, pic_end, pic_x_size, mxx, myy, 80, spr->y_size, labels, colors, 254, SpellFont::SOLID);
			int myy2 = myy;
			if (labels.size())
				myy2 = terrain->font->GetNextY();

			// append MissionStarts
			auto ms_list = events->ListerGetMissionStart(pos);
			for (auto& unit : ms_list)
			{
				// make label on top of unit
				auto evt = unit->unit->creator_event;
				if (!evt)
					continue;
				string label = "?" + evt->type_name;
				if (evt->probability != 100)
					label += string_format("(%d%%)", evt->probability);
				int y_ofs = (unit->unit->unit->isAir()) ? (myy - SpellUnitRec::AIR_UNIT_FLY_HEIGHT) : myy2;
				terrain->font7->Render(pic, pic_end, pic_x_size, mxx, y_ofs, 80, 10, label, 252, 254, SpellFont::SOLID);
			}

		}

		// render rest of MissionStarts
		auto ms_list = events->ListerGetMissionStart();
		for (auto& unit : ms_list)
		{
			// make label on top of unit
			auto evt = unit->unit->creator_event;
			if (!evt)
				continue;

			// skip if not in visible area
			MapXY pos = unit->unit->coor;
			int mxy = ConvXY(pos);
			if (pos.x < xs_ofs || pos.x >= (xs_ofs + xs_size) || pos.y < ys_ofs * 2 || pos.y >= (ys_ofs * 2 + ys_size))
				continue;

			// get tile
			Sprite* spr = tiles[mxy].L1;
			int sof = tiles[mxy].elev;
			n = pos.x - xs_ofs;
			m = pos.y - ys_ofs * 2;
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

			string label = "?" + evt->type_name;
			if (evt->probability != 100)
				label += string_format("(%d%%)", evt->probability);
			int y_ofs = (unit->unit->unit->isAir()) ? (-SpellUnitRec::AIR_UNIT_FLY_HEIGHT) : 0;
			terrain->font7->Render(pic, pic_end, pic_x_size, mxx, myy + y_ofs, 80, spr->y_size, label, 252, 254, SpellFont::SOLID);
		}




		/*for(m = 0; m < ys_size; m++)
		{
			if(m + ys_ofs * 2 >= y_size)
				break;
			for(n = 0; n < xs_size; n++)
			{
				if(n + xs_ofs >= x_size)
					break;
				int x_pos = n + xs_ofs;
				int y_pos = m + ys_ofs*2;
				int mxy = ConvXY(x_pos,y_pos);

				// get tile
				Sprite* spr = tiles[mxy].L1;
				int sof = tiles[mxy].elev;
				int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
				int myy = m * 24 - sof * 18 + MSYOFS + 50 + spr->y_ofs;

				if(events->CheckEvent(mxy))
				{
					vector<string> labels;
					auto list = events->GetEvents(mxy);
					int is_selected = false;
					for(auto & evt : list)
					{
						labels.push_back("\x1C" + evt->type_name);
						if(evt->probability != 100)
							labels.back() += string_format("(%d%%)",evt->probability);
						if(!evt->units.empty())
							labels.back() += "\x1A";
						if(!evt->texts.empty())
							labels.back() += "\x1B";
						is_selected |= (GetSelectEvent() == evt && !evt->in_placement);
					}

					int color = (is_selected && sel_blink_state)?214:252;
					terrain->font->Render(pic,pic_end,pic_x_size,mxx,myy,80,spr->y_size,labels,color,254,SpellFont::SOLID);
				}
				else
				{
					// show events associated to units (MissionStart and SeeUnit):

					auto unit = Lunit[mxy];
					while(unit)
					{
						if(unit->map_event && unit->map_event->isMissionStart())
						{
							// found matching MissionStart() event:
							auto evt = unit->map_event;
							int is_selected = (evt == GetSelectEvent());

							// make label on top of unit
							string label = "?" + evt->type_name;
							if(evt->probability != 100)
								label += string_format("(%d%%)",evt->probability);
							//label += "\x1A";

							// plot it
							int y_ofs = (unit->unit->isAir())?(-SpellUnitRec::AIR_UNIT_FLY_HEIGHT):0;
							int color = (is_selected && sel_blink_state)?214:252;
							terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + y_ofs,80,spr->y_size,label,color,254,SpellFont::SOLID);
						}
						else if(unit->trig_event && unit->trig_event->isSeeUnit())
						{
							// SeeUnit() event:
							auto evt = unit->trig_event;
							int is_selected = (evt == GetSelectEvent());

							// make label on top of unit
							string label = "\x1C" + evt->type_name;
							if(evt->probability != 100)
								label += string_format("(%d%%)",evt->probability);
							if(!evt->units.empty())
								label += "\x1A";
							if(!evt->texts.empty())
								label += "\x1B";

							// plot it
							int y_ofs = (unit->unit->isAir())?(-SpellUnitRec::AIR_UNIT_FLY_HEIGHT):0;
							int color = (is_selected && sel_blink_state)?214:252;
							terrain->font->Render(pic,pic_end,pic_x_size,mxx,myy + y_ofs,80,spr->y_size,label,color,254,SpellFont::SOLID);
						}

						unit = unit->next;
					}
				}



			}
		}*/
	}






	// DEBUG: render mean elevations (for units view range)
	/*for(m = 0; m < ys_size; m++)
	{
		if(m + ys_ofs * 2 >= y_size)
			break;
		for(n = 0; n < xs_size; n++)
		{
			if(n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs*2;
			int mxy = ConvXY(x_pos,y_pos);

			// get view height map elevation
			auto [vx, vy, vz] = GetUnitsViewTileCenter(x_pos, y_pos);
			auto [tile_id, vh] = GetUnitsViewMask(vx, vy);
			string hstr = string_format("%d",vh);

			// get tile
			Sprite* spr = L1[mxy];
			int sof = elev[mxy];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			terrain->font7->Render(pic, pic_end, pic_x_size, mxx, myy + spr->y_ofs, 80, spr->y_size, hstr, 252, 254, SpellFont::DIAG);
		}
	}*/

	// Debug: render remaining ap/fire	
	/*for(m = 0; m < ys_size; m++)
	{
		if(m + ys_ofs * 2 >= y_size)
			break;
		for(n = 0; n < xs_size; n++)
		{
			if(n + xs_ofs >= x_size)
				break;
			int x_pos = n + xs_ofs;
			int y_pos = m + ys_ofs*2;
			int mxy = ConvXY(x_pos,y_pos);

			if(!GetUnitRangeFilter(mxy))
				continue;

			// get view height map elevation
			int ap_left = unit_ap_left[mxy];
			int fire_left = unit_fire_left[mxy];
			if(fire_left < 1)
				continue;
			string hstr = string_format("%c %d",29,fire_left);

			// get tile
			Sprite* spr = L1[mxy];
			int sof = elev[mxy];

			// render sprite
			int mxx = n * 80 + (((m & 1) != 0) ? 0 : 40);
			int myy = m * 24 - sof * 18 + MSYOFS + 50;

			//terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + spr->y_ofs,80,spr->y_size,hstr,252,254,SpellFont::DIAG);
			terrain->font7->Render(pic,pic_end,pic_x_size,mxx,myy + spr->y_ofs,80,spr->y_size,hstr,252,254,SpellFont::RIGHT_DOWN);
		}
	}*/

	// put unit range view mode string (game mode)
	string unit_view_string;
	if (viewingUnitMoveRange())
		unit_view_string = "MOVEMENT MODE";
	else if (viewingUnitAttackRange())
		unit_view_string = "ATTACK MODE";
	if (!unit_view_string.empty())
		terrain->font->Render(pic, pic_end, pic_x_size, surf_x_origin + surf_x - 150, surf_y_origin + 0, 150, 50, unit_view_string, 255, 254, SpellFont::RIGHT_DOWN);




	// Sample the battlefield into screen pixels first. The HUD is then drawn
	// at native screen size, so its controls and text keep their hit boxes.
	if (hud_surface_height != screen_height || pic_y_buffer.size() != static_cast<size_t>(screen_width))
		surf_modified = true;
	const int hud_buffer_height = (std::max)(screen_height, 480);
	screen_pixels.resize(static_cast<size_t>(screen_width) * hud_buffer_height);
    // Snapshot the composited native battlefield before the HUD and before
    // releasing the map lock. Upscale original sprites, not zoom-repeated pixels.
    static thread_local std::vector<uint8_t> nativeArtStorage;
    auto& nativeArt=nativeArtStorage;
    nativeArt.clear();
    if (spriteUpscale || newFilters || gpuCandidate)
    {
        nativeArt.resize(static_cast<size_t>(surf_x)*surf_y);
        for (int y=0;y<surf_y;++y)
            std::memcpy(nativeArt.data()+static_cast<size_t>(y)*surf_x,
                pic+static_cast<size_t>(surf_y_origin+y)*pic_x_size+surf_x_origin,surf_x);
    }
    const int nativeWidth=surf_x, nativeHeight=surf_y;
    static thread_local std::vector<spellcross_enhanced::Tag> screenLightStorage;
    auto& screenLight=screenLightStorage;
    screenLight.clear();
    // Only the final visible ground receives the projected shade. Foreground
    // sprites, overlays, fog and protected palette indices have no tags.
    if(directionalShadows||ambientStrength) groundLight.ApplyShadows();
    const bool validateNative=enhancedGround && zoom_percent>=100;
    if (enhancedGround)
    {
        screenLight.resize(static_cast<size_t>(screen_width) * screen_height);
        if(validateNative) groundLight.Validate(pic,static_cast<size_t>(pic_end-pic),pic_x_size);
    }
    int previousLightRow=-1;
	std::vector<int> columns(screen_width);
	for (int x = 0; x < screen_width; ++x)
		columns[x] = spellcross_tactical::MapPixel(x, zoom_percent);
	for (int y = 0; y < screen_height; ++y)
	{
		const auto* source = &pic[(surf_y_origin +
			spellcross_tactical::MapPixel(y, zoom_percent)) * pic_x_size + surf_x_origin];
		auto* target = &screen_pixels[static_cast<size_t>(y) * screen_width];
		if (zoom_percent == 100)
			std::memcpy(target, source, screen_width);
		else
			for (int x = 0; x < screen_width; ++x)
				target[x] = source[columns[x]];
        if (enhancedGround)
        {
            const int sy=spellcross_tactical::MapPixel(y,zoom_percent);
            auto* dst=screenLight.data()+static_cast<size_t>(y)*screen_width;
            if(y>0 && sy==previousLightRow)
                std::copy_n(dst-screen_width,screen_width,dst);
            else if(validateNative)
            {
                const auto* src=groundLight.MatchedRow(sy);
                if(!src) std::fill_n(dst,screen_width,0);
                else if(zoom_percent==100) std::copy_n(src,screen_width,dst);
                else for(int x=0;x<screen_width;++x) dst[x]=src[columns[x]];
            }
            else
                for(int x=0;x<screen_width;++x)
                    dst[x]=groundLight.Match(pic,static_cast<size_t>(pic_end-pic),pic_x_size,
                        surf_x_origin+columns[x],surf_y_origin+sy);
            if(foregroundMask)
                for(int x=0;x<screen_width;++x)
                    if(groundLight.WeatherAt(surf_x_origin+columns[x],surf_y_origin+sy,target[x]))
                        dst[x]|=spellcross_enhanced::WeatherBit;
            previousLightRow=sy;
        }
	}
	hud_surface_height = screen_height;
	screen_surface_width = screen_width;
	RenderHUD(screen_pixels.data(), screen_pixels.data() + screen_pixels.size(),
		screen_width, &cursor, cursor_unit, screen_width, screen_height, hud_buttons_cb);


	// Snapshot the mission flag while the map is still locked.
	const bool is_night = params.is_night;
	// unlock stuff while rendering
	unit_view->ResultLock(false);
	unit_range->ResultLock(false);
	ReleaseMap();


	// --- translate indexed image buffer to RGB bitmap scanline by scanline:

    const auto perfRGB=profiling?spellcross_perf::Clock::now():spellcross_perf::Stamp{};
    // Rebuild the palette when gamma, brightness or color temperature changes.
    // This modifies only presentation RGB, never the original indexed assets.
    const auto& settings = spellcross_display::Current();
    if (last_gamma != settings.gamma || last_display_revision != spellcross_display::Revision())
    {
        last_gamma = settings.gamma;
        last_display_revision = spellcross_display::Revision();
        std::memcpy(pal, terrain->pal, sizeof(pal));
        const auto& lookup = spellcross_display::Tables().tactical;
        for (int k = 0; k < 256; ++k)
            for (int c = 0; c < 3; ++c)
                pal[k][c] = lookup[c][pal[k][c]];
    }

    // Keep the live palette intact (including water cycling and display settings).
    // NightMission affects the final indexed tactical surface, not shared assets.
    spellcross_night::Palette night_palette;
    const auto* output_pal = spellcross_night::SelectPalette(pal, night_palette, is_night);

#ifdef _WIN32
    // Compute the existing visual effects on hardware, retaining the wx bitmap
    // presentation path. If creation, shader compilation, or readback fails,
    // execute the unmodified CPU renderer with the same options.
    if(gpuCandidate && !nativeArt.empty())
    {
        static thread_local spellcross_gpu::Backend gpu;
        static thread_local std::vector<int> gpuHud;
        static thread_local bool reported=false,reportedFailure=false;
        gpuHud.resize(screen_width);
        for(int x=0;x<screen_width;++x) gpuHud[x]=GetHUDtop(x);
        const spellcross_gpu::Frame frame{
            physical_width,physical_height,screen_width,screen_height,nativeWidth,nativeHeight,
            zoom_percent,display_scale_percent,int(settings.smooth_scaling),settings.tactical_filter,
            int(settings.tactical_dedither),settings.tactical_sharpen,int(rgbLighting),int(materialDetail),
            int(spriteUpscale),int(is_night),textureWorldX,textureWorldY,
            materialStrength,lightingGrade,int(settings.material_v2),waterStrength,waterPhase,
            settings.water_v2?1:0,
            atmosphere,atmosphereIntensity,atmospherePhase,int(weatherV2),
            postprocess?settings.post_bloom:0,postprocess?settings.post_contrast:0,
            postprocess?settings.post_vignette:0,postprocess?settings.post_grain:0};
        bool completed=false;
        {
            wxNativePixelData pixels(bmp);
            if(pixels)
            {
                wxNativePixelData::Iterator row(pixels);
                completed=gpu.Run(frame,nativeArt.data(),screen_pixels.data(),output_pal,
                    screenLight.empty()?nullptr:screenLight.data(),gpuHud.data(),
                    [&](int,const uint32_t* source) {
                        auto* dest=row.m_ptr;
                        for(int x=0;x<physical_width;++x)
                        {
                            const auto c=source[x];
                            *dest++=static_cast<uint8_t>(c>>16);
                            *dest++=static_cast<uint8_t>(c>>8);
                            *dest++=static_cast<uint8_t>(c);
                        }
                        row.OffsetY(pixels,1);
                    });
            }
        }
        if(completed)
        {
            if(!reported)
            {
                const auto adapter=wxString(gpu.Adapter()).utf8_str();
                spellcross_diag::Log(spellcross_diag::Level::Info,"RENDER_GPU","D3D11 hardware compute active adapter=%s",adapter.data());
                reported=true;
            }
            if(profiling)
            {
                perf.pendingProfile.gpuActive=1;
                perf.pendingReadback=gpu.readbackMs;
                perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
                perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
            }
            CommitRenderSurfModified();
            return 0;
        }
        if(!reportedFailure)
        {
            spellcross_diag::Log(spellcross_diag::Level::Warning,"RENDER_GPU","CPU fallback: %s",gpu.Error().c_str());
            reportedFailure=true;
        }
    }
#endif

    // The normal renderer must not run through the experimental RGB path.
    // In particular, do not prepare HUD guards, row workers, filter objects,
    // texture maps or per-pixel feature checks when no effect is active.
    if(!enhancedGround && !spriteUpscale && !newFilters)
    {
        {
            wxNativePixelData data(bmp);
            if(!data) return 1;
            wxNativePixelData::Iterator pixel(data);
            static thread_local spellcross_legacy_rgb::Scaler legacy;
            legacy.Prepare(screen_pixels.data(),output_pal,screen_width,screen_height,
                physical_width,physical_height,display_scale_percent,
                display_scale_percent==125 && settings.smooth_scaling);
            for(int y=0;y<physical_height;++y)
            {
                legacy.Write(y,pixel.m_ptr);
                pixel.OffsetY(data,1);
            }
        }
        if(profiling)
        {
            perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
            perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
        }
        CommitRenderSurfModified();
        return 0;
    }

    // Use the full 24-bit RGB output for terrain material variation. The
    // original palette remains authoritative for all untagged pixels.
    static thread_local std::vector<spellcross_enhanced::RGB> enhancedRGBStorage;
    auto& enhancedRGB=enhancedRGBStorage;
    enhancedRGB.clear();
    static thread_local std::vector<int> hudTopsStorage;
    auto& hudTops=hudTopsStorage;
    hudTops.resize(screen_width);
    for(int x=0;x<screen_width;++x) hudTops[x]=GetHUDtop(x);
    if (enhancedGround)
    {
        static thread_local spellcross_enhanced::RGBTable rgbTableStorage;
        auto& rgbTable=rgbTableStorage;
        if(rgbLighting)
        {
            rgbTable.Prepare(output_pal, is_night,lightingGrade);
            enhancedRGB.resize(screenLight.size());
        }
        spellcross_render_rows::Run(screen_height,static_cast<size_t>(screen_width)*screen_height>=262144,
            [&](int first,int last) {
        for (int y=first;y<last;++y)
            for(int x=0;x<screen_width;++x)
            {
                const auto i=static_cast<size_t>(y)*screen_width+x;
                const auto packed=screenLight[i];
                const auto tag=packed&spellcross_enhanced::TerrainTagMask;
                const auto index=screen_pixels[i];
                // HUD is never enhanced, even if an indexed colour coincides.
                const bool valid=tag && spellcross_enhanced::TagIndex(tag)==index &&
                    y<hudTops[x];
                const auto* color=valid && rgbLighting ? rgbTable.Color(tag) : output_pal[index];
                screenLight[i]=(valid?tag:0)|((foregroundMask&&y<hudTops[x])?(packed&spellcross_enhanced::WeatherBit):0);
                if(rgbLighting) std::copy_n(color,3,enhancedRGB[i].begin());
            }
        });
    }
    const auto rgbAt = [&](int x,int y) -> const uint8_t* {
        const auto i=static_cast<size_t>(y)*screen_width+x;
        return enhancedRGB.empty() ? output_pal[screen_pixels[i]] : enhancedRGB[i].data();
    };

    // Generate each required texture only once. The cache is immutable
    // after creation and independent of original game data or camera motion.
    using namespace spellcross_enhanced;
    static TextureBank textureBank;
    constexpr auto materialCount=static_cast<size_t>(Material::Count);
    std::array<const std::vector<MicroDetail>*,materialCount> textureMaps{};
    const int microStrength=materialDetail ? materialStrength : 0;
    const bool surfaceEffects=microStrength||waterStrength||atmosphere;
    std::vector<int> textureX,textureY;
    if(surfaceEffects)
    {
        size_t remainingMaterials=materialCount;
        for(const auto packed:screenLight)
        {
            const auto tag=packed&TerrainTagMask;
            if(!tag||!microStrength||TagMaterial(tag)==Material::Water) continue;
            const auto material=TagMaterial(tag);
            const auto index=static_cast<size_t>(material);
            if(!textureMaps[index])
            {
                textureMaps[index]=&textureBank.Get(material);
                if(--remainingMaterials==0) break;
            }
        }
        textureX.resize(physical_width);
        textureY.resize(physical_height);
        for(int x=0;x<physical_width;++x)
            textureX[x]=TextureCoordinate(textureWorldX,x,zoom_percent,display_scale_percent);
        for(int y=0;y<physical_height;++y)
            textureY[y]=TextureCoordinate(textureWorldY,y,zoom_percent,display_scale_percent);
    }
    const auto tagAt=[&](int x,int y)->Tag {
        return screenLight.empty()?0:(screenLight[static_cast<size_t>(y)*screen_width+x]&TerrainTagMask);
    };
    const auto detailAt=[&](RGB color,Tag tag,int x,int y)->RGB {
        if(!tag) return color;
        const auto material=TagMaterial(tag);
        const int u=textureX[x],v=textureY[y];
        if(material==Material::Water)
        {
            if(settings.water_v2&&waterStrength)
                color=ApplyWaterV2(color,u,v,waterPhase,waterStrength,
                    WaterIndex(TagIndex(tag)),is_night);
            else color=ApplyWater(color,u,v,waterPhase,waterStrength,is_night);
        }
        else if(const auto* texture=textureMaps[static_cast<size_t>(material)];texture&&microStrength)
        {
            auto detail=TextureBank::Sample(*texture,u,v);
            if(settings.material_v2)
                detail=BlendMaterialDetail(detail,TextureBank::Sample(*texture,u/3+v/7+173,v/5-u/11+89),material);
            color=ApplyMicroDetail(color,detail,material,microStrength,is_night);
        }
        return weatherV2?color:ApplyAtmosphere(color,atmosphere,atmosphereIntensity,u,v,atmospherePhase,is_night);
    };

    const auto weatherAt=[&](RGB color,int x,int y,int lx,int ly)->RGB {
        if(!weatherV2||ly>=hudTops[lx]) return color;
        const auto i=static_cast<size_t>(ly)*screen_width+lx;
        if(!screenLight[i]) return color;
        // Ground tags or explicitly visible foreground writes only.
        return ApplyAtmosphereV2(color,atmosphere,atmosphereIntensity,textureX[x],textureY[y],atmospherePhase,is_night);
    };

    // Share the conservative ownership mask with the weather layer. Bloom
    // samples only visible, eligible neighbours in the logical framebuffer.
    const auto postAt=[&](RGB color,int x,int y,int lx,int ly)->RGB {
        if(!postprocess||ly>=hudTops[lx]) return color;
        const auto eligible=[&](int sx,int sy) {
            return sx>=0&&sy>=0&&sx<screen_width&&sy<screen_height&&sy<hudTops[sx]&&
                screenLight[static_cast<size_t>(sy)*screen_width+sx]!=0;
        };
        if(!eligible(lx,ly)) return color;
        std::array<int,3> glow{};
        if(settings.post_bloom)
        {
            constexpr int dx[]={-2,2,0,0},dy[]={0,0,-2,2};
            for(int i=0;i<4;++i)
            {
                const int sx=lx+dx[i],sy=ly+dy[i];
                if(!eligible(sx,sy)) continue;
                const auto* rgb=rgbAt(sx,sy);
                const auto bright=BloomSource({rgb[0],rgb[1],rgb[2]});
                for(int c=0;c<3;++c) glow[c]+=bright[c];
            }
            // Sum of four taps is consumed by ApplyPostprocess directly.
            for(auto& c:glow) c/=4;
        }
        return ApplyPostprocess(color,glow,x,y,physical_width,physical_height,
            settings.post_bloom,settings.post_contrast,settings.post_vignette,settings.post_grain,is_night);
    };

    // Original artwork reconstruction is independent of both terrain effects.
    static thread_local EdgePalette edgePaletteStorage;
    auto& edgePalette=edgePaletteStorage;
    std::vector<Subpixel> nativeX,nativeY;
    if(spriteUpscale && nativeWidth>0 && nativeHeight>0)
    {
        edgePalette.Prepare(output_pal);
        nativeX.resize(physical_width);
        nativeY.resize(physical_height);
        for(int x=0;x<physical_width;++x)
            nativeX[x]=NativeSample(x,zoom_percent,display_scale_percent,nativeWidth);
        for(int y=0;y<physical_height;++y)
            nativeY[y]=NativeSample(y,zoom_percent,display_scale_percent,nativeHeight);
    }
    const auto rawAt=[&](int x,int y)->const uint8_t* {
        return output_pal[screen_pixels[static_cast<size_t>(y)*screen_width+x]];
    };
    const auto upscaleAt=[&](RGB color,RGB original,int x,int y,int lx,int ly)->RGB {
        if(nativeX.empty() || nativeY.empty()) return color;
        // A conservative HUD guard also covers its interpolated edge.
        if(ly+2>=hudTops[lx] || ly+2>=hudTops[(std::max)(0,lx-1)] ||
           ly+2>=hudTops[(std::min)(screen_width-1,lx+1)]) return color;
        const auto sx=nativeX[x],sy=nativeY[y];
        const auto index=nativeArt[static_cast<size_t>(sy.index)*nativeWidth+sx.index];
        const auto logicalIndex=screen_pixels[static_cast<size_t>(ly)*screen_width+lx];
        // Coordinate changes may not shift hard markers or black borders.
        if(Reserved(index)||Reserved(logicalIndex)) return color;
        const auto rebuilt=Reconstruct(nativeArt.data(),nativeWidth,nativeHeight,
            sx,sy,output_pal,edgePalette);
        return PreserveLighting(rebuilt,color,original);
    };

    // Shader-style CPU filters operate on the native indexed battlefield
    // converted to RGB, not on the already enlarged HUD/bitmap. The
    // existing lighting contribution is preserved as an independent delta.
    static thread_local spellcross_filters::Image filteredArtStorage;
    auto& filteredArt=filteredArtStorage;
    static thread_local spellcross_filters::AxisCache axes;
    static thread_local spellcross_filters::Scanline filteredRowsStorage;
    auto& filteredRows=filteredRowsStorage;
    const auto& filterX=axes.x;
    const auto& filterY=axes.y;
    std::vector<int> hudGuard;
    const bool filtersReady=newFilters && nativeWidth>0 && nativeHeight>0 && !nativeArt.empty();
    if(filtersReady)
    {
        filteredArt.Prepare(nativeArt.data(),nativeWidth,nativeHeight,output_pal,
            settings.tactical_dedither,settings.tactical_sharpen);
        axes.Prepare(physical_width,physical_height,nativeWidth,nativeHeight,
            zoom_percent,display_scale_percent,settings.tactical_filter);
        if(spellcross_filters::FourTap(settings.tactical_filter))
            filteredRows.Reset(filteredArt,filterX);
        hudGuard.resize(screen_width);
        // Keep the entire HUD and its interpolation fringe unfiltered.
        for(int x=0;x<screen_width;++x)
        {
            int top=GetHUDtop(x);
            for(int dx=-2;dx<=2;++dx)
                top=(std::min)(top,GetHUDtop(std::clamp(x+dx,0,screen_width-1)));
            hudGuard[x]=top-2;
        }
    }
    const bool useRowCache=filtersReady && spellcross_filters::FourTap(settings.tactical_filter);
    const auto filterAt=[&](RGB color,RGB original,int x,int y,int lx,int ly)->RGB {
        if(!filtersReady || ly>=hudGuard[lx]) return color;
        const auto i=static_cast<size_t>(ly)*screen_width+lx;
        if(spellcross_filters::Protected(screen_pixels[i])) return color;
        const auto& ax=filterX[x]; const auto& ay=filterY[y];
        if(!filteredArt.Filterable(ax.nearest,ay.nearest)) return color;
        const bool enlarged=zoom_percent*display_scale_percent>10000;
        const auto result=useRowCache ? filteredRows.Sample(x,ay) :
            settings.tactical_filter==spellcross_filters::Scale2x && enlarged ? filteredArt.SampleScale2x(ax,ay) :
            settings.tactical_filter==spellcross_filters::SoftEPX && enlarged ? filteredArt.SampleSoftEPX(ax,ay) :
            settings.tactical_filter==spellcross_filters::Triangular ? filteredArt.SampleTriangle(ax,ay) :
            settings.tactical_filter==spellcross_filters::CRTScanline ?
                filteredArt.SampleCRT(ax,ay,zoom_percent*display_scale_percent>=20000) :
            settings.tactical_filter==spellcross_filters::EdgeAdaptive ? filteredArt.SampleEdgeAdaptive(ax,ay) :
            filteredArt.Sample(ax,ay);
        if(explicitFilter)
            return PreserveLighting(result,color,original);
        // With the legacy scaling kernel selected, add only the native
        // dedither/sharpen correction. Keep the existing zoom/edge rendering.
        const auto index=nativeArt[static_cast<size_t>(ay.nearest)*nativeWidth+ax.nearest];
        const auto raw=spellcross_filters::PaletteRGB(output_pal,index);
        return PreserveLighting(color,result,raw);
    };

    wxNativePixelData data(bmp);
    if (!data)
        return 1;
    wxNativePixelData::Iterator p(data);
    // Acquire all row addresses on the GUI thread. Workers only write
    // disjoint raw bitmap rows while the bitmap lock remains held.
    std::vector<uint8_t*> outputRows(physical_height);
    for(int y=0;y<physical_height;++y)
    {
        outputRows[y]=p.m_ptr;
        p.OffsetY(data,1);
    }
    const bool parallelRGB=(enhancedGround||spriteUpscale||filtersReady) && !useRowCache &&
        static_cast<size_t>(physical_width)*physical_height>=262144;
    if (display_scale_percent == 125 && spellcross_display::UseSmoothScaling())
    {
        // Interpolate palette-corrected RGB, not indexed palette IDs. Keep
        // exactly the same logical canvas and HUD geometry as the sharp mode.
        // Sampling is centered so no extra blur is introduced at 100%.
        std::vector<spellcross_display::LinearSample> horizontal;
        horizontal.reserve(physical_width);
        for (int x = 0; x < physical_width; ++x)
            horizontal.push_back(spellcross_display::BilinearSample(x, 125, screen_width));

        spellcross_render_rows::Run(physical_height,parallelRGB,[&](int first,int last) {
        for (int y = first; y < last; ++y)
        {
            uint8_t* scan = outputRows[y];
            const auto vertical = spellcross_display::BilinearSample(y, 125, screen_height);
            if(useRowCache) filteredRows.Begin(filterY[y]);
            for (int x = 0; x < physical_width; ++x)
            {
                const auto& sample = horizontal[x];
                const auto* p00 = rgbAt(sample.first,vertical.first);
                const auto* p10 = rgbAt(sample.second,vertical.first);
                const auto* p01 = rgbAt(sample.first,vertical.second);
                const auto* p11 = rgbAt(sample.second,vertical.second);
                if (!surfaceEffects && !spriteUpscale && !filtersReady && !postprocess)
                {
                    for (int channel = 2; channel >= 0; --channel)
                        *scan++ = spellcross_display::BlendBilinear(
                            p00[channel], p10[channel], p01[channel], p11[channel],
                            sample.weight, vertical.weight);
                }
                else
                {
                    RGB color{};
                    for (int channel=0;channel<3;++channel)
                        color[channel]=spellcross_display::BlendBilinear(
                            p00[channel],p10[channel],p01[channel],p11[channel],
                            sample.weight,vertical.weight);
                    if(spriteUpscale || filtersReady)
                    {
                        RGB raw=color;
                        // Without lighting, the base already is the raw RGB.
                        if(rgbLighting)
                        {
                            const auto* r00=rawAt(sample.first,vertical.first);
                            const auto* r10=rawAt(sample.second,vertical.first);
                            const auto* r01=rawAt(sample.first,vertical.second);
                            const auto* r11=rawAt(sample.second,vertical.second);
                            for(int c=0;c<3;++c)
                                raw[c]=spellcross_display::BlendBilinear(r00[c],r10[c],r01[c],r11[c],
                                    sample.weight,vertical.weight);
                        }
                        if(spriteUpscale)
                            color=upscaleAt(color,raw,x,y,(x*100)/display_scale_percent,
                                (y*100)/display_scale_percent);
                        color=filterAt(color,raw,x,y,(x*100)/display_scale_percent,
                            (y*100)/display_scale_percent);
                    }
                    const auto tag=tagAt(sample.first,vertical.first);
                    // Never cross a material, sprite or HUD edge when
                    // synthesising detail after interpolation.
                    const bool detailEligible=surfaceEffects && SameMaterial(tag,tagAt(sample.second,vertical.first)) &&
                        SameMaterial(tag,tagAt(sample.first,vertical.second)) &&
                        SameMaterial(tag,tagAt(sample.second,vertical.second));
                    if(detailEligible) color=detailAt(color,tag,x,y);
                    if(weatherV2) color=weatherAt(color,x,y,(x*100)/display_scale_percent,(y*100)/display_scale_percent);
                    if(postprocess) color=postAt(color,x,y,(x*100)/display_scale_percent,(y*100)/display_scale_percent);
                    *scan++=color[2]; *scan++=color[1]; *scan++=color[0];
                }
            }
        }
        });
    }
    else
    {
        // Original 100% and sharp 125% output stay byte-for-byte unchanged.
        spellcross_render_rows::Run(physical_height,parallelRGB,[&](int first,int last) {
        for (int y = first; y < last; ++y)
        {
            uint8_t* scan = outputRows[y];
            const int sourceY = (y * 100) / display_scale_percent;
            if(useRowCache) filteredRows.Begin(filterY[y]);
            for (int x = 0; x < physical_width; ++x)
            {
                const int sourceX=(x * 100) / display_scale_percent;
                const auto* rgb = rgbAt(sourceX,sourceY);
                if(surfaceEffects || spriteUpscale || filtersReady || postprocess)
                {
                    RGB color={rgb[0],rgb[1],rgb[2]};
                    if(spriteUpscale || filtersReady)
                    {
                        const auto* raw=rawAt(sourceX,sourceY);
                        if(spriteUpscale)
                            color=upscaleAt(color,{raw[0],raw[1],raw[2]},x,y,sourceX,sourceY);
                        color=filterAt(color,{raw[0],raw[1],raw[2]},x,y,sourceX,sourceY);
                    }
                    if(surfaceEffects) color=detailAt(color,tagAt(sourceX,sourceY),x,y);
                    if(weatherV2) color=weatherAt(color,x,y,sourceX,sourceY);
                    if(postprocess) color=postAt(color,x,y,sourceX,sourceY);
                    *scan++=color[2]; *scan++=color[1]; *scan++=color[0];
                }
                else
                {
                    *scan++ = rgb[2];
                    *scan++ = rgb[1];
                    *scan++ = rgb[0];
                }
            }
        }
        });
    }


    if(profiling)
    {
        perf.pendingMap=spellcross_perf::Millis(perfStart,perfRGB);
        perf.pendingRGB=spellcross_perf::Millis(perfRGB,spellcross_perf::Clock::now());
    }

	// render surface changes processed
	CommitRenderSurfModified();

	return(0);
}

// get offset of visible map part
tuple<int, int> SpellMap::GetSurfPos(MapXY& pos)
{
	// relative pos in visible part of surface
	int x_pos = pos.x - xs_ofs;
	int y_pos = pos.y - ys_ofs * 2;
	auto mxy = ConvXY(pos);
	int sof = tiles[mxy].elev;
	int mxx = x_pos * 80 + (((y_pos & 1) != 0) ? 0 : 40);
	int myy = y_pos * 24 - sof * 18 + MSYOFS + 50;
	return tuple(mxx, myy);
}


// scroll map so tile is in center
int SpellMap::ScrollToTile(MapXY& tile, TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	if (!tile.IsSelected())
		return(1);

	// schmutzig position correction
	auto [x0, y0] = scroll->GetScroll();
	auto [tx, ty] = GetSurfPos(tile);
	scroll->SetPos(x0 + (tx - (surf_x_origin + surf_x / 2)), y0 + (ty - (surf_y_origin + surf_y / 2)));

	return(0);
}

// scroll map so unit is visible
int SpellMap::ScrollToUnit(MapUnit* unit, TScroll* scroll)
{
	// default scroller
	if (!scroll)
		scroll = &scroller;

	if (!unit)
		unit = GetSelectedUnit();
	if (!unit)
		return(1);
	ScrollToTile(unit->coor, scroll);
	return(0);
}









// set default (idle) filter for map render (used to darken map when GUI window shown)
void SpellMap::SetDefaultRenderFilter(uint8_t* filter)
{
	default_filter = filter;
}
// set priority render filter (overrides all others)
void SpellMap::SetRenderFilter(uint8_t* filter)
{
	render_filter = filter;
}

// get filter pointer or NULL based for the tile
uint8_t* SpellMap::GetUnitRangeFilter(int x, int y)
{
	int mxy = ConvXY(x, y);
	if (render_filter)
		return(render_filter);
	if (viewingUnitMoveRange() && m_render_move_range_current && unit_range->fire_left[mxy] > 0)
		return(terrain->filter.bluepal);
	if (viewingUnitMoveRange() && m_render_move_range_current && unit_range->ap_left[mxy] >= 0)
		return(terrain->filter.dbluepal);
	if (viewingUnitAttackRange() && unit_view->attack_map[mxy] > 0)
		return(terrain->filter.redpal);
	if (viewingUnitMoveRange() || viewingUnitAttackRange())
		return(terrain->filter.darkpal);
	if (!TileIsVisible(x, y))
		return(terrain->filter.darkpal);
	return(default_filter);
}

