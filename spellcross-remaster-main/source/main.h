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
// Top level functions, wxWidgets GUI.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================


#ifndef MAIN_H
#define MAIN_H

#include "simpleini.h"
#include "spellcross.h"
#include "map.h"
#include "tactical_zoom.h"
#include "tactical_edge_pan.h"
#include "spell_hud_buttons.h"
#include "spell_texts.h"
#include "forms/form_loader.h"
#include "forms/form_unit_options.h"
#include "forms/form_message_box.h"
#include "forms/form_map_options.h"
#include "forms/form_video_box.h"
#include "forms/form_midi.h"
#include "forms/form_minimap.h"
#include "forms/form_map_units_list.h"
#include "forms/form_about.h"
#include "forms/form_mmenu.h"
#include "level.h"
#include <filesystem>
#include <string>
#include <chrono>
#include <vector>



// app entry point class
class MyApp : public wxApp
{
private:
    CSimpleIniA ini;
    SpellMap* spell_map = nullptr;
    SpellData* spell_data = nullptr;
    std::wstring config_path;
    bool m_tactical_replay = false;
public:
    virtual bool OnInit();
    int OnRun() override;
    virtual int OnExit();
};



// Tactical Info is a modeless child overlay of the map canvas.
class TacticalUnitInfoDialog;

// Main application frame
class MainFrame : public wxFrame
{
public:
    MainFrame(SpellMap* map,SpellData* spelldata);
    ~MainFrame() override;      
    void StatusStringCallback(std::string info);
    void CreateHUDbuttons();
    bool LoadMapFromDefPath(const std::wstring& def_path, const std::vector<LevelData::PlayerUnitAdd>& player_units);
    bool LoadGeneratedStrategicBattleFromDtaPath(const std::wstring& dta_path,
        const std::vector<LevelData::PlayerUnitAdd>& player_units,
        const std::vector<int>& enemy_unit_ids, int enemy_level_min = 1, int enemy_level_max = 1);
    // Switch between editor/game mode (also updates UI + resets game state when entering).
    void StartTacticalGame();
    void StartTacticalGameAfterStrategicCutscenes();
    bool StartTutorialStage(int stage);
    // Access the current tactical map (used by strategic level for battle results)
    SpellMap* GetSpellMap() const { return spell_map; }
    SpellMap::GameDifficulty GetGameDifficulty() const { return spell_map ? spell_map->GetGameDifficulty() : SpellMap::GameDifficulty::NORMAL; }
    void SetGameDifficulty(SpellMap::GameDifficulty difficulty);
    void SetReactionFireMode(spellcross_tactical::ReactionFireMode mode);
    spellcross_tactical::ReactionFireMode GetReactionFireMode() const
    {
        return spell_map ? spell_map->GetReactionFireMode() :
            spellcross_tactical::ReactionFireMode::Enhanced;
    }

    bool m_mission_end_flow = false;
    SpellMap::MissionEndRequest m_mission_end_req;
    enum class MissionResultStage { None, Debrief, Statistics };
    MissionResultStage m_mission_result_stage = MissionResultStage::None;
    bool m_mission_result_visible = false;
    bool m_tacticalInfoVisible = false;
    // Optional, canvas-only quick selection; no saved-game fields.
    bool m_quickUnitPanelVisible = false;
    bool QuickUnitPanelAvailable();
    wxRect QuickUnitPanelRect();
    struct QuickActionTile
    {
        wxRect rect;
        int action;
        int ready;
        int total;
    };
    std::vector<QuickActionTile> QuickActionTiles();
    bool QuickUnitOverlayContains(const wxPoint& point);
    void RunQuickAction(int action);
    void HealQuickSelection();
    int QuickUnitCategory(MapUnit* unit);
    void ToggleQuickUnitPanel();
    void SelectQuickUnits(int cell, bool append = false);
    void DrawQuickUnitPanel(wxDC& dc);
    bool HandleQuickUnitPanelClick(wxMouseEvent& event);
    wxRect m_tacticalInfoHealRect;
    wxRect m_tacticalInfoScrollRect;
    int m_tacticalInfoScrollOffset = 0;
    int m_tacticalInfoScrollMax = 0;
    int m_tacticalInfoHealUnitId = -1;
    bool CanHealTacticalInfoUnit(MapUnit* unit);
    void ToggleTacticalInfoPanel();
    void DrawTacticalInfoPanel(wxDC& dc);
    // A mission can finish while a normal tactical message is still closing.
    // Defer showing the result overlay until the canvas is unobstructed.
    bool m_mission_result_pending_show = false;
    // Ignore the mouse/key event that actually completed the mission. Without
    // this guard a newly-created result page can consume the same click and
    // disappear before wxWidgets has painted a single frame.
    int m_mission_result_input_guard = 0;
    SpellMap::MissionLossStats m_mission_result_stats;
    // Word-wrapped once when a mission result appears, not on every paint.
    // Only the visible slice is drawn inside the bounded RAM2* frame (#178).
    std::vector<wxString> m_mission_debrief_lines;
    int m_mission_debrief_scroll_line = 0;
    bool m_mission_debrief_dragging = false;

    // Snapshot of mission-created persistent Alliance companies captured at the
    // exact mission-end tick.  The tactical simulation must not be allowed to
    // change these units while the result/debrief/cutscene flow is on screen.
    // This is especially important for M01_01A: the rescued Commando is an
    // ArmyUnit and must survive into LEVEL_02 even though enemies may remain on
    // the map when Alexander reaches the escape square.
    std::vector<LevelData::PlayerUnitAdd> m_mission_earned_units;

    // Tactical gameplay and the standalone map editor are separate executables.

    // Strategic level reference for mission result callback
    class StrategicLevelFrame* m_strategicLevel = nullptr;

    void StartMissionEndFlow();
    void ShowMissionResultOverlay();
    void DismissMissionResultOverlay();
    void DrawMissionResultOverlay(wxDC& dc);
    void OnCutsceneClosed(wxCloseEvent& ev);
    void OpenStrategicAndLoadNext();

    // Play a cutscene video (called from Strategic Level)
    void PlayCutsceneFromStrategic(const std::string& video_entry_name);
    void PlayNextStrategicCutscene();
    void OnStrategicCutsceneClosed(wxCloseEvent& ev);
    bool HasPendingStrategicCutscenes() const;
    // The original final chapter has no LEVEL_11. Finish it only AFTER the
    // authored mission/chapter ending video queue has drained (#181).
    void CompleteCampaignAfterCutscenes();
    void FailCampaignAfterCutscenes();
    bool IsCampaignEnding() const { return m_campaignCompletionPending; }

    // Window-flow helpers: only one game layer is interactable at a time.
    void ShowMainMenuWindow();
    void ShowTacticalWindow();
    void UpdateTacticalMusic(bool restart = false);
    void HideTacticalWindow();

    // Shared game-save dialogs used by both the tactical/main window and the
    // strategic window. Load understands tactical .scsave, remake strategic
    // .json and original BIG_MAP.SAV; Save chooses the correct native format
    // for the currently visible game layer.
    bool ShowUnifiedLoadGameDialog(wxWindow* owner = nullptr);
    bool OpenStrategicSaveGame(const std::filesystem::path& path);
    bool ShowUnifiedSaveGameDialog(wxWindow* owner = nullptr);

    // One idempotent shutdown path for every UI layer.  Strategic/main-menu
    // frames are independent top-level windows, so closing only MainFrame can
    // otherwise leave the process alive with no visible window.
    void RequestApplicationExit(const char* source = "unknown");
    bool SaveContinueGame();
    bool LoadContinueGame();
    bool IsApplicationExitInProgress() const { return m_applicationExitInProgress; }

    // Message display (used by SpellMap and StrategicLevelFrame)
    void ShowMessage(SpellTextRec *message, bool is_yesno, std::function<void(bool)> exit_cb=NULL);
    bool CheckMessageState();

    SpellData* spell_data;

private:
    // Strategic transitions can request several videos in sequence (outro,
    // next chapter intro). Play them above the strategic window, one at a time.
    std::vector<std::string> m_strategicCutsceneQueue;
    bool m_strategicCutsceneScheduled = false;
    bool m_strategicCutscenePlaying = false;
    bool m_missionStartAfterCutscenes = false;
    bool m_campaignCompletionPending = false;
    bool m_campaignDefeatPending = false;

    // Pre-battle placement belongs to gameplay, not the removed map editor.
    bool m_deployment_requested = false;
    bool m_deployment_active = false;
    bool m_autoDeploymentCameraPending = false;
    std::vector<MapXY> m_autoDeploymentFocusTiles;
    // Ordered deployment roster. The map owns only entries marked placed;
    // MainFrame owns remaining queued companies until placement/cancel.
    std::vector<MapUnit*> m_deployment_units;
    std::vector<bool> m_deployment_placed;
    int m_deployment_selection = 0;
    int m_deployment_blink_ticks = 0;
    void ResetDeploymentUI();
    void SelectDeploymentUnit(size_t index);
    void PlaceDeploymentUnit(MapXY tile, bool swap = false);
    void FinishDeployment();
    bool AutoDeployUnits();
    void CenterDeploymentOnStartSquares();
    bool m_deployment_camera_pending = false;
    bool IsDeploymentSquare(const MapXY& tile) const;

    bool m_applicationExitInProgress = false;
    bool m_exitDialogOpen = false; // guard against re-entrant native close events
    int m_tutorial_stage = 0; // 0 = normal campaign, 1..4 = original tutorial missions
    // Retail TUT01.TUT lesson sequence (text and gated actions).
    int m_tutorial_command = 0;
    int m_tutorial_command_shown = 0;
    bool m_tutorial_pressed_m = false;
    bool m_tutorial_pressed_rmb = false;
    bool m_tutorial_clicked_square = false;
    void UpdateTutorialGuide();

    bool m_rangeMoveKeyDown = false;
    bool m_rangeAttackKeyDown = false;
	bool m_boxSelectPending = false;
	bool m_boxSelecting = false;
    // Distinguish right-click group cancellation from an actual map drag.
    // TScroll::Move sets its generic 'moved' flag even for tiny cursor jitter.
    bool m_rightPressActive = false;
    bool m_rightRangeActive = false; // retail hold-RMB movement preview
    bool m_rightDragged = false;
    // A few timer ticks of grace avoid cancelling a real release while
    // Windows is still delivering the corresponding mouse-up event.
    unsigned int m_orphanedPointerTicks = 0;
    // Edge-pan is independent from RMB drag, selection and hover hit-testing.
    spellcross_tactical::EdgePanAccumulator m_edgePan;
    std::chrono::steady_clock::time_point m_lastEdgePanTick{};
    std::chrono::steady_clock::time_point m_nextTacticalCursorRefresh{};
    bool m_confineTacticalCursor = true;
    bool m_tacticalCursorClipped = false;
    bool m_savedCursorClipValid = false;
    bool m_nativeMenuOpen = false;
    wxRect m_savedCursorClip;
    wxRect m_currentCursorClip;
    wxPoint m_rightPressStart;
	wxPoint m_boxSelectStart;
	wxPoint m_boxSelectCurrent;

    void OnMapConsoleCommand();
    void OnViewLayer(wxCommandEvent& event);
    void OnLoadCustomMap(wxCommandEvent& ev);
    void OnOpenMainMenu(wxCommandEvent& event);
    void OnMainMenuAction(FormMainMenuAction action);
    bool LaunchStandaloneMapEditor(const std::filesystem::path& sourceMission = {});
    void OnOpenMapEditorFromBattle(wxCommandEvent& event);
    bool LoadGameStateFromDialog();
    bool SaveTacticalGameWithCampaignContext(const std::wstring& path);
    bool LoadTacticalGameWithCampaignContext(const std::wstring& path);
    void SyncUiAfterTacticalLoad();

    void OnExit(wxCommandEvent& event);
    void OnAbout(wxCommandEvent& event);
    void OnClose(wxCloseEvent& ev);     

    void OnSaveGameState(wxCommandEvent& event);
    void OnLoadGameState(wxCommandEvent& event);
    void OnOptionsAudio(wxCommandEvent& event);
    void OnOptionsScreen(wxCommandEvent& event);
    void OnOptionsDifficulty(wxCommandEvent& event);
    void OnOptionsReactionFire(wxCommandEvent& event);
    void SyncReactionFireModeMenu();
	void OnOptionsBoxSelection(wxCommandEvent& event);
    void SyncDifficultyMenu();

    void OnResetUnitView(wxCommandEvent& event);
    void OnSelectUnitView(wxCommandEvent& event);

    void OnPaint(wxPaintEvent& event);
    void OnResize(wxSizeEvent& event);

    void OnTimer(wxTimerEvent& event);
    void UpdateTacticalEdgePan(std::chrono::steady_clock::time_point now);
    void UpdateTacticalCursorClip();
    bool IsTacticalCursorWaiting();
    void UpdateTacticalMapCursor(const wxPoint& position, bool shift_down);
    void RefreshStationaryTacticalCursor(std::chrono::steady_clock::time_point now);
    void ReleaseTacticalCursorClip();

    void OnViewMiniMap(wxCommandEvent& event);


    // canvas stuff:
    void OnThreadCanvas(wxThreadEvent& event);
    void OnPaintCanvas(wxPaintEvent& event);
    void OnCanvasRMouse(wxMouseEvent& event);
    void OnCanvasMouseMove(wxMouseEvent& event);
    void OnCanvasMouseLeave(wxMouseEvent& event);
    void OnCanvasMouseEnter(wxMouseEvent& event);
	void OnCanvasMouseCaptureLost(wxMouseCaptureLostEvent& event);
    void OnCanvasMouseWheel(wxMouseEvent& event);
    void OnCanvasKeyDown(wxKeyEvent& event);
    void OnCanvasKeyUp(wxKeyEvent& event);
    void OnCanvasLMouseDown(wxMouseEvent& event);
	void OnCanvasLMouseUp(wxMouseEvent& event);
	void HandleCanvasLeftClick(wxMouseEvent& event);
    void OpenTacticalUnitInfo(MapUnit* unit);
    void CloseTacticalUnitInfo();
	void ResetBoxSelectionGesture();
    void ResetTransientTacticalPointerState(const char* reason);
    void SyncTemporaryRangeViewMode();
    bool CanCycleTacticalRangeView();
    void CycleTacticalRangeView();
    void ResetTemporaryRangeKeys();
	wxRect CurrentBoxSelectionRect() const;
    void OnUnitClick_cb(int action);
    
    // map render buffer
    wxBitmap m_buffer;
    spellcross_tactical::Zoom m_tacticalZoom;
    int TacticalZoomPercent() const;
    wxPoint TacticalMousePoint(const wxPoint& point) const;
    wxSize TacticalMapSize(const wxSize& size) const;
    
    wxPanel* canvas;
    wxBoxSizer* sizer;
    
    // spellcross data object
    // SpellData* spell_data;
    // spellcross map object
    SpellMap* spell_map;
    // last selected tile pos
    // selected edit tool

    // last target selection
    MapXY select_pos;
    MapUnit* cur_unit;
    MapUnit* sel_unit;
    int inUnitOptions() {return(form_unit_opts != NULL || form_message != NULL);};
    int inSubForm() {return(
        form_unit_opts != NULL ||
        form_message != NULL ||
        form_video_box != NULL ||
        form_map_options != NULL ||
        form_midi != NULL ||
        form_minimap != NULL ||
        form_units_list != NULL ||
        m_unitInfoDialogOpen ||
        form_mmenu != NULL); };

    // (ShowMessage / CheckMessageState moved to public section)

    // tick timer
    wxTimer m_timer;

    // sub-forms
    FormUnitOpts *form_unit_opts = NULL;
    FormMsgBox *form_message = NULL;
    FormVideoBox* form_video_box = NULL;
    FormMapOptions *form_map_options = NULL;
    FormMIDI *form_midi = NULL;
    FormMiniMap *form_minimap = NULL;
    FormMapUnits *form_units_list = NULL;
    FormMainMenu *form_mmenu = NULL;
    bool m_reopen_mmenu_after_video = false;
    bool m_mainMenuReturnToTactical = false;
    bool m_inspectUnit = false;
    bool m_unitInfoDialogOpen = false;
    TacticalUnitInfoDialog* m_unitInfoDialog = nullptr;
    
    // spellcross HUD interface stuff
    void OnPaintHUDbutton(wxPaintEvent& event);
    void OnHUDbuttonsMouseEnter(wxMouseEvent& event);
    void OnHUDbuttonsLeave(wxMouseEvent& event);
    void OnHUDbuttonsClick(wxMouseEvent& event);
    void OnTacticalRetreat();
    vector<wxPanel*> hud_buttons;    

    // sub-forms IDs
    enum
    {
        ID_MAIN_WIN = 2000,
        ID_GAMMA_WIN,
        ID_TARRAIN_WIN,
        ID_OBJECTS_WIN,
        ID_SPRITES_WIN,
        ID_ANM_WIN,
        ID_SOUNDS_WIN,
        ID_TOOLS_WIN,
        ID_PAL_WIN,
        ID_GRES_WIN,
        ID_UNITS_WIN,
        ID_EVENT_WIN,
        ID_MINIMAP_WIN,
        ID_UNIT_MODE_WIN,
        ID_MSG_WIN,
        ID_VIDEO_BOX_WIN,
        ID_MAP_OPT_WIN,
        ID_VIDEO_WIN,
        ID_MIDI_WIN,
        ID_MAP_UNITS_WIN,
        ID_MMENU_WIN
    };
    static constexpr int ID_HUD_BASE = 3000;
    static constexpr int ID_TOOL_BASE = 10000;
    static constexpr int ID_TOOL_CLASS_STEP = 100;


    // maximum size of minimap panel
    static constexpr int MAX_MINIMAP_X = 1000;
    static constexpr int MAX_MINIMAP_Y = 400;

};


// GUI elements
enum
{
    ID_OpenMap = 100,
    ID_OpenLevelDef,
    ID_LoadCustomMap,
    ID_SaveMap,
    ID_SaveMapAs,
    ID_SaveDTA,
    ID_SaveDEF,
    ID_NewMap,
    ID_MainMenu,
    ID_mmGameMode,
    ID_mmSaveGameState,
	ID_mmLoadGameState,
    ID_mmResetViewMap,
    ID_mmUnitViewMode,
    ID_Canvas,
    ID_ViewTer,
    ID_ViewObj,
    ID_ViewAnm,
    ID_ViewPnm,
    ID_ViewUnt,
    ID_ViewStTa,
    ID_ViewHUD,
    ID_ViewSounds,
    ID_ViewSoundLoops,
    ID_ViewEvents,
    ID_HighlighObj,
    ID_ViewVoxZ,
    ID_ViewMiniMap,
    ID_ExportVoxZ,
    ID_SetGamma,
    ID_ViewSprites,
    ID_ViewAnms,
    ID_ViewPnms,
    ID_SoundsViewer,
    ID_ViewPal,
    ID_ViewGRes,
    ID_UnitViewDbg,
    ID_EditMissionParams,
    ID_EditUnit,
    ID_EditEvent,
    ID_UpdateSprContext,
    ID_SaveSprContext,
    ID_ViewObjects,
    ID_ViewTools,
    ID_SelectLay1,
    ID_SelectLay2,
    ID_SelectLayANM,
    ID_SelectLayPNM,
    ID_SelectAll,
    ID_DeselectAll,
    ID_SelectDeselect,
    ID_InvalidateSel,
    ID_DeleteSel,
    ID_ElevUp,
    ID_ElevDown,
    ID_CopyBuf,
    ID_CutBuf,
    ID_PasteBuf,
    ID_ClearBuf,
    ID_PlaceStart,
    ID_PlaceExit,
    ID_CreateNewObject,
    ID_AddUnit,
    ID_UpdateSprContextMaps,
    ID_GenDMAobjects,
    ID_GenDMAobjectsMaps,
    ID_ViewVideo,
    ID_ViewMIDI,
    ID_EditTileFlags,
    ID_OptionsAudio,
    ID_OptionsScreen,
    ID_OptionsDifficultyEasy,
    ID_OptionsDifficultyNormal,
    ID_OptionsDifficultyHard,
    ID_OptionsReactionOriginal,
    ID_OptionsReactionEnhanced,
	ID_OptionsBoxSelection,
    ID_OptionsConfineCursor,
    ID_mmOpenMapEditor,
    ID_OptionsAutoDeploy,
    ID_TacticalInfoPanel,
    ID_QuickUnitPanel,
    ID_QuickSelectFirst,
    ID_QuickSelectLast = ID_QuickSelectFirst + 10,
    ID_QuickActionFirst,
    ID_QuickActionLast = ID_QuickActionFirst + 7,
    ID_QuickHeal
};


#endif
