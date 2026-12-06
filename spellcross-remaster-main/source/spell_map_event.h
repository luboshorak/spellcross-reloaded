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

// -----------------------------------------------------------------------------
// Original code from the Spellcross Map Editor project:
// (c) 2022 - 2026, Stanislav Maslan, s.maslan@seznam.cz
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#pragma once

#include "map_types.h"
#include "spellcross.h"
#include "other.h"
#include "spell_units.h"

// forward refs
class SpellMap;

class SpellMapEventUnitRec
{
public:
    MapUnit* unit;
    int is_placed;
    bool was_listed;
    // Pøidán výchozí konstruktor pro podporu default-inicializace
    SpellMapEventUnitRec() : unit(nullptr), is_placed(0), was_listed(false) {}
    SpellMapEventUnitRec(MapUnit* unit) : unit(unit), is_placed(0), was_listed(false) {}
};
class SpellMapEventMessageRec
{
public:
    SpellTextRec* text;
    int is_done;
    SpellMapEventMessageRec(SpellTextRec *text) {this->text = text; is_done = false;};
};


class SpellMapEventRec
{
private:

    // back ref to parent map
    SpellMap* map;

public:

    enum EvtTypes
    {
        EVT_VOID = 0,
        EVT_MISSION_START,
        EVT_SEE_PLACE,
        EVT_SEE_UNIT,
        EVT_DESTROY_UNIT,
        EVT_DESTROY_OBJ,
        EVT_DESTROY_ALL,
        EVT_TRANSPORT_UNIT,
        EVT_SAVE_UNIT
    };
    string EvtNames[9] = 
    {
        "Void",
        "MissionStart",
        "SeePlace",
        "SeeUnit",
        "DestroyUnit",
        "DestroyObject",
        "DestroyAllUnits",
        "TransportUnit",
        "SaveUnit"
    };       

    // event is being placed in edit mode?
    bool in_placement;    
    // temp flag used for event listing eg. during rendering in edit mode
    bool was_listed;

    // event trigger parameters
    int evt_type;
    MapXY position;
    int probability;
    int trig_unit_id;
    MapUnit *trig_unit;
    string type_name;
    int is_objective;
    wstring label;

    // event is below probability (will not be excuted)
    int hide;
    // event executed?
    int is_done;
    // objective completion was already notified to player?
    bool objective_notified;

    // next event at the same position (used for chaining in events map)
    SpellMapEventRec *next;

    // event spawn units list
    vector<SpellMapEventUnitRec> units;

    // event invoked text message(s) (there should be just one, but you never know...)
    vector<SpellMapEventMessageRec> texts;

    // video resource name to play
    std::string video;
    
    int SetType(int type_id);
    int AddUnit(MapUnit *unit);
    MapUnit *ExtractUnit(MapUnit* unit);
    void ClearUnits();
    void ClearTexts();
    SpellMapEventRec(SpellMap *parent_map);
    SpellMapEventRec(SpellMapEventRec* rec);
    ~SpellMapEventRec();
    std::tuple<std::string,std::string> FormatDEFrecord(int *initial_id);
    MapXY GetPosition();

    int CheckUnitInPos(bool clear=false);
        
    int isMissionStart();
    int isSeePlace();
    int isSeeUnit();
    int isDone();
    bool HasPendingActions() const;
    int isDestroyObject();
    int isTransportSave();
    int isTransportSaveDestroy();
    int hasTargetUnit();
    int hasPosition();
    int isObjectiveType();
    int isEventType();


    vector<string> GetEventTypes();
};

typedef vector<SpellMapEventRec*> SpellMapEventsList;

class SpellMapEvents
{
private:
    
    std::string last_error;

    // back ref to parent map
    SpellMap *map;
    
    // unit index (only for loading)
    int next_index;
    // list of events
    vector<SpellMapEventRec*> events;
    // events map
    vector<SpellMapEventRec*> events_map;
    
    MapXY ConvXY(int mxy);
    int ConvXY(MapXY pos);
    int GetNextID();
    SpellMapEventRec *FindEvent(int type, int probab, MapXY pos={-1,-1});
    SpellMapEventRec *FindEvent(int type,int probab,int trig_unit);
    SpellMapEventRec **EventMap(MapXY pos);

public:

    SpellMapEvents(SpellMap *parent);
    ~SpellMapEvents();
    std::string GetLastError();
    int AddSpecialEvent(SpellData* data, SpellDEF* def, SpellDefCmd* cmd);
    int AddMissionObjective(SpellData* data,SpellDEF* def,SpellDefCmd* cmd);
    SpellMapEventRec* AddEvent(SpellMapEventRec *event);
    // Caller-held map lock / halted range workers only. These operations do
    // not lock or resume workers; use them during atomic save/load restore.
    SpellMapEventRec* AddEventAlreadyLocked(SpellMapEventRec *event);
    void ClearEventsAlreadyLocked();
    int RelinkUnitsAlreadyLocked(vector<MapUnit*>* map_units=NULL);
    SpellMapEventRec* ExtractEvent(SpellMapEventRec* event);
    int EraseEvent(SpellMapEventRec* event);

    void ClearEvents();
    void CleanupEvents();
    int RelinkUnits(vector<MapUnit*>* map_units=NULL);
    void ResetEvents();
    SpellMapEventRec* GetEvent(int index);
    SpellMapEventRec* GetEvent(MapXY pos); 
    SpellMapEventRec* GetAnotherEvent(SpellMapEventRec* evt);
    int GetEventsCount(MapXY pos);
    SpellMapEventRec* CheckEvent(SpellMapEventRec::EvtTypes type,MapXY* pos=NULL);
    int CheckEventMap(MapXY pos);
    int CheckEventMap(int pos);
    SpellMapEventsList GetEvents(MapXY pos,bool clear=false);
    SpellMapEventsList GetEvents(int pos,bool clear=false);
    SpellMapEventsList GetDestroyObjectEvents(MapXY pos,bool clear=false);
    vector<SpellMapEventRec*> &GetEvents();
    SpellMapEventsList GetMissionStartEvent(bool clear=false);
    int AddMissionStartUnit(MapUnit *unit, int probab=100);
    SpellMapEventRec* AddSeeUnitEvent(MapUnit* unit,int probab=100);
    SpellMapEventRec* AddUnitObjective(MapUnit* unit,SpellMapEventRec::EvtTypes type);
    SpellMapEventRec* AddSeePlaceEvent(MapXY pos,int probab=100);
    int ObjectivesDone();
    int GetEventID(SpellMapEventRec * target);
    //SpellMapEventRec::EvtTypes Check

    void ListerClear();
    SpellMapEventsList ListerGet();
    std::vector<SpellMapEventUnitRec*> ListerGetMissionStart(MapXY pos={-1,-1});
};
