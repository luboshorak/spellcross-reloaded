#=============================================================================
# Spellcross Reloaded
# https://github.com/luboshorak/spellcross-reloaded
# CPAL-1.0 applies only to designated project-owned contributions.
# Previously granted MIT and third-party rights remain in force.
#=============================================================================
# The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
# Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
# The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
# The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
# Contributor: see docs/legal/AUTHORS.md and the Git history.
# SPDX-License-Identifier: CPAL-1.0
# Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.

"""Regression checks for range-worker lifecycle and task-queue synchronization."""
from pathlib import Path
import re
import unittest
from source_scope import definition

ROOT = Path(__file__).resolve().parents[1] / "source"
HEADER = (ROOT / "map.h").read_text(encoding="utf-8")
CODE = (ROOT / "map.cpp").read_text(encoding="utf-8")
EVENTS = (ROOT / "spell_map_event.cpp").read_text(encoding="utf-8")
EVENT_HEADER = (ROOT / "spell_map_event.h").read_text(encoding="utf-8")


class WorkerSafetyContract(unittest.TestCase):
    def test_no_volatile_cross_thread_state(self):
        self.assertNotIn("volatile ThreadCtrl state", HEADER)
        self.assertEqual(HEADER.count("std::atomic<ThreadCtrl> state{ IDLE };"), 2)
        self.assertEqual(HEADER.count("std::atomic<bool> is_halted{ true };"), 2)

    def test_control_fields_initialized_before_threads_start(self):
        for klass in ("MoveRange", "ViewRange"):
            with self.subTest(klass=klass):
                ctor = definition(f"SpellMap::{klass}::{klass}(SpellMap* map)")
                self.assertRegex(ctor, re.compile(
                    rf"is_halted\s*=\s*true;\s*was_halted\s*=\s*1;\s*"
                    rf"thread\s*=\s*new std::thread\(&SpellMap::{klass}::Worker", re.S))

    def test_fresh_map_load_resumes_both_halted_range_workers(self):
        # Both constructors start paused until the complete map exists.
        # Create() already resumes them; the ordinary Load() path must too.
        # Without this, a fresh battle keeps MOVE previews empty for ALL
        # companies, while restoring a .scsave may appear to fix the problem.
        create = CODE.split("int SpellMap::Create(", 1)[1].split(
            "// Load MAP from file", 1
        )[0]
        load = CODE.split("int SpellMap::Load(wstring& path", 1)[1].split(
            "void SpellMap::RelinkUnit(", 1
        )[0]
        for name, body in (("Create", create), ("Load", load)):
            with self.subTest(name=name):
                self.assertIn("unit_view = new ViewRange(this);", body)
                self.assertIn("unit_range = new MoveRange(this);", body)
                self.assertIn("ResumeUnitRanging(true);", body)
                self.assertLess(body.index("unit_range = new MoveRange(this);"),
                                body.index("ResumeUnitRanging(true);"))
                self.assertLess(body.index("is_valid = true;"),
                                body.index("ResumeUnitRanging(true);"))

    def test_fresh_map_load_does_not_leave_paused_worker_after_deployment(self):
        # SetGameMode(1), SortUnits() and Saves::SaveInitial() use paired
        # Halt()/Resume(false). None of them can unpause an already halted
        # constructor; only Load()'s explicit Resume(true) can do that.
        load = CODE.split("int SpellMap::Load(wstring& path", 1)[1].split(
            "void SpellMap::RelinkUnit(", 1
        )[0]
        game = CODE.split("int SpellMap::SetGameMode(", 1)[1].split(
            "// game mode", 1
        )[0]
        save = CODE.split("int SpellMap::Saves::Save(", 1)[1].split(
            "// load save position", 1
        )[0]
        self.assertIn("ResumeUnitRanging(true);", load)
        self.assertIn("ResumeUnitRanging(false);", game)
        self.assertIn("map->ResumeUnitRanging(false);", save)

    def test_nested_halts_do_not_collapse_to_a_boolean(self):
        for klass, signature in (("MoveRange", "void"), ("ViewRange", "bool")):
            with self.subTest(klass=klass):
                halt = definition(f"{signature} SpellMap::{klass}::Halt(")
                resume = definition(f"void SpellMap::{klass}::Resume(")
                self.assertNotIn("was_halted = is_halted;", halt)
                self.assertNotIn("was_halted = is_halted;", resume)
                self.assertGreaterEqual(halt.count("is_halted = was_halted > 0;") +
                                        resume.count("is_halted = was_halted > 0;"), 1)

    def test_paused_worker_recovers_during_safe_player_preview(self):
        # A worker can also be left paused by an interrupted runtime path
        # after many turns; detect that rather than silently showing dark
        # MOVEMENT MODE for every company.
        self.assertIn("bool IsPaused() const;", HEADER)
        paused = definition("bool SpellMap::MoveRange::IsPaused() const")
        self.assertIn("is_halted.load(std::memory_order_acquire)", paused)
        preview = CODE.split("bool SpellMap::RefreshSelectedMovePreview()", 1)[1].split(
            "// check if unit can move", 1
        )[0]
        self.assertIn("unit_range->IsPaused()", preview)
        self.assertIn("unit_range->Resume(true);", preview)
        self.assertIn("!enemy_turn_running", preview)
        self.assertIn("!panic_turn_running", preview)
        self.assertIn("!reaction_fire_active", preview)
        self.assertLess(preview.index("unit_range->Resume(true);"),
                        preview.index("unit_range->FindRange(selected);"))
        options = CODE.split("int SpellMap::GetUnitOptions(", 1)[1].split(
            "// reset AP of all units", 1
        )[0]
        self.assertIn("if (unit_selection && unit_range && unit_range->IsPaused())", options)
        self.assertIn("RefreshSelectedMovePreview();", options)

    def test_queue_inspection_uses_control_lock(self):
        start = CODE.index("int SpellMap::ViewRange::isIdle()")
        end = CODE.index("int SpellMap::ViewRange::WaitIdle()", start)
        self.assertIn("std::lock_guard<std::mutex> guard(ctrl_lock)", CODE[start:end])

        self.assertIn("std::lock_guard<std::mutex> guard(ctrl_lock)",
                      definition("void SpellMap::MoveRange::WaitIdle()"))

    def test_deployment_unit_addition_uses_safe_range_worker_lock_order(self):
        # Deployment calls AddUnit() repeatedly on the UI thread while the
        # view and movement range workers may still be finishing old tasks.
        # Never hold map_lock while waiting for workers to halt or resuming
        # those workers; otherwise lock-order inversion / races are possible.
        add = CODE.split("int SpellMap::AddUnit(MapUnit* unit)", 1)[1].split(
            "// try to place new unit", 1
        )[0]
        stages = [
            "HaltUnitRanging(true);",
            "LockMap();",
            "units.push_back(unit);",
            "ReleaseMap();",
            "ResumeUnitRanging(false);",
        ]
        for previous, following in zip(stages, stages[1:]):
            with self.subTest(before=previous, after=following):
                self.assertLess(add.index(previous), add.index(following))

    def test_tactical_save_restoration_does_not_recursively_lock_map(self):
        restore = CODE.split("int SpellMap::Saves::Load(", 1)[1].split(
            "// save initial state", 1
        )[0]
        self.assertLess(restore.index("map->HaltUnitRanging(true);"),
                        restore.index("map->LockMap();"))
        self.assertNotIn("map->AddUnit(copy);", restore)
        self.assertIn("map->units.push_back(copy);", restore)
        self.assertLess(restore.index("map->ReleaseMap();"),
                        restore.index("map->ResumeUnitRanging(false);"))
        self.assertIn("map->RecalculateTacticalFormations();", restore)

    def test_initial_snapshot_does_not_reenter_map_lock_via_events(self):
        save = CODE.split("int SpellMap::Saves::Save(", 1)[1].split(
            "// load save position", 1
        )[0]
        self.assertLess(save.index("map->HaltUnitRanging(true);"),
                        save.index("map->LockMap();"))
        self.assertIn("save->events->AddEventAlreadyLocked(", save)
        self.assertNotIn("save->events->AddEvent(", save)
        self.assertLess(save.index("map->ReleaseMap();"),
                        save.index("map->ResumeUnitRanging(false);"))

    def test_restore_events_do_not_reenter_map_lock(self):
        restore = CODE.split("int SpellMap::Saves::Load(", 1)[1].split(
            "// save initial state", 1
        )[0]
        for safe, unsafe in (
            ("map->events->ClearEventsAlreadyLocked();",
             "map->events->ClearEvents();"),
            ("map->events->AddEventAlreadyLocked(",
             "map->events->AddEvent("),
            ("map->events->RelinkUnitsAlreadyLocked();",
             "map->events->RelinkUnits();"),
        ):
            self.assertIn(safe, restore)
            self.assertNotIn(unsafe, restore)

    def test_event_lock_free_primitives_and_wrapper_order(self):
        for name, invoked in (
            ("AddEvent", "AddEventAlreadyLocked("),
            ("ClearEvents", "ClearEventsAlreadyLocked("),
            ("RelinkUnits", "RelinkUnitsAlreadyLocked("),
        ):
            with self.subTest(name=name):
                start = EVENTS.index(f"SpellMapEvents::{name}(")
                body = EVENTS[start:EVENTS.index("\n}", start)]
                stages = ["HaltUnitRanging(true);", "LockMap();", invoked,
                          "ReleaseMap();", "ResumeUnitRanging(false);"]
                for prev, nxt in zip(stages, stages[1:]):
                    self.assertLess(body.index(prev), body.index(nxt))
                self.assertIn(f"{name}AlreadyLocked(", EVENT_HEADER)

    def test_reset_and_event_unit_linking_do_not_lock_twice(self):
        reset = EVENTS.split("void SpellMapEvents::ResetEvents()", 1)[1].split(
            "// build links to particular units", 1
        )[0]
        self.assertIn("RelinkUnitsAlreadyLocked();", reset)
        self.assertNotIn("\n\tRelinkUnits();", reset)
        unit_add = EVENTS.split("int SpellMapEventRec::AddUnit(", 1)[1].split(
            "// try extract unit", 1
        )[0]
        self.assertIn("map->events->RelinkUnitsAlreadyLocked();", unit_add)

    def test_tactical_load_logs_stage_boundaries(self):
        body = CODE.split("int SpellMap::LoadGameStateFromFile(", 1)[1].split(
            "SpellMap::~SpellMap()", 1
        )[0]
        for stage in (
            "Tactical load stage: reloading base map",
            "Tactical load stage: base map loaded",
            "Tactical load stage: restoring units=%llu",
            "Tactical load stage: restored state applied",
        ):
            self.assertIn(stage, body)


if __name__ == "__main__":
    unittest.main()
