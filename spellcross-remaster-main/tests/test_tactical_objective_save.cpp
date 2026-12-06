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

// Integration regression: use retail resources to exercise the actual save/load
// path. Arguments: DATA directory, auxiliary data directory, extracted COMMON
// directory, and a writable temporary save filename. No source data is modified.
#include "map.h"
#include <wx/init.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

struct ObjectiveSnapshot
{
    std::wstring label;
    std::string type_name;
    int type;
    MapXY position;
    int done;
};

int main(int argc, char** argv)
{
    std::cout.setf(std::ios::unitbuf);
    if (argc != 5) return 2;
    wxInitializer wx;
    if (!wx) return 2;
    namespace fs = std::filesystem;
    try
    {
        std::wstring root = fs::path(argv[1]).wstring();
        std::wstring aux = fs::path(argv[2]).wstring();
        SpellData data(root, root, aux);
        SpellMap map;
        const fs::path save(argv[4]);
        const char* missions[] = {
            "M01_01A.DEF", "M02_04A.DEF", "M03_09A.DEF",
            "M03_13A.DEF", "M04_10A.DEF"
        };
        for (const char* mission : missions)
        {
            auto path = (fs::path(argv[3]) / mission).wstring();
            if (map.Load(path, &data)) throw std::runtime_error(map.GetLastError());
            std::vector<ObjectiveSnapshot> expected;
            for (auto* event : map.events->GetEvents())
            {
                if (!event->is_objective) continue;
                if (event->label.empty()) throw std::runtime_error("Missing DEF label");
                event->is_done = (expected.size() % 2 == 0);
                expected.push_back({event->label, event->type_name,
                    (int)event->evt_type, event->position, event->is_done});
            }
            if (expected.empty()) throw std::runtime_error("No DEF objectives");
            // The existing binary format intentionally omits objective labels.
            // Thus this exercises compatibility with already affected saves too.
            for (int cycle = 0; cycle < 2; ++cycle)
            {
                if (cycle == 1)
                {
                    // Event cleanup after combat can shift serialized indices.
                    // Spatial objectives must also survive a missing sibling.
                    for (auto* event : map.events->GetEvents())
                        if (!event->is_objective && event->units.empty())
                        {
                            map.events->EraseEvent(event);
                            break;
                        }
                    for (auto* event : map.events->GetEvents())
                        if (event->is_objective && event->evt_type == SpellMapEventRec::EVT_SEE_PLACE)
                        {
                            for (auto it = expected.begin(); it != expected.end(); ++it)
                                if (it->type == (int)event->evt_type && it->position == event->position)
                                {
                                    expected.erase(it);
                                    break;
                                }
                            map.events->EraseEvent(event);
                            break;
                        }
                }
                if (map.SaveGameStateToFile(save.wstring()))
                    throw std::runtime_error("Save failed");
                auto other = (fs::path(argv[3]) / "M02_02A.DEF").wstring();
                if (map.Load(other, &data)) throw std::runtime_error("Other map load failed");
                if (map.LoadGameStateFromFile(save.wstring()))
                    throw std::runtime_error("Save load failed: " + map.GetLastError());
                size_t index = 0;
                for (auto* event : map.events->GetEvents())
                {
                    if (!event->is_objective) continue;
                    if (index >= expected.size()) throw std::runtime_error("Extra objective");
                    const auto& want = expected[index++];
                    if (event->label != want.label || event->type_name != want.type_name ||
                        (int)event->evt_type != want.type || event->position != want.position ||
                        event->is_done != want.done || event->objective_notified != (want.done != 0))
                        throw std::runtime_error(std::string(mission) + ": objective metadata/state lost");
                }
                if (index != expected.size()) throw std::runtime_error("Missing objective");
            }
            std::cout << "PASS " << mission << " (" << expected.size() << " objectives, two round trips)\n";
        }
        fs::remove(save);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
