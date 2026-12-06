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

"""RMB must pan the camera; only Escape cancels a tactical group."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "source" / "main.cpp"


class TacticalRightMouseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = MAIN.read_text(encoding="utf-8")
        cls.rmb = source.split("void MainFrame::OnCanvasRMouse(wxMouseEvent& event)", 1)[1].split(
            "// select all tiles", 1)[0]
        cls.keyboard = source.split("void MainFrame::OnCanvasKeyDown(wxKeyEvent& event)", 1)[1].split(
            "// on canvas key up", 1)[0]
        cls.source = source

    def test_rmb_starts_and_stops_camera_drag(self):
        self.assertIn("scroller.SetRef(point.x, point.y)", self.rmb)
        self.assertIn("scroller.Idle()", self.rmb)
        self.assertIn("event.RightDown()", self.rmb)
        self.assertIn("event.RightUp()", self.rmb)

    def test_rmb_cannot_deselect_or_force_movement_mode(self):
        self.assertNotIn("SetActiveGroup(0)", self.rmb)
        self.assertNotIn("IsGroupCancelRightClick", self.rmb)
        self.assertNotIn("SetUnitRangeViewMode", self.rmb)

    def test_escape_cancels_active_group(self):
        escape = self.keyboard.split("if(key == WXK_ESCAPE)", 1)[1]
        escape = escape.split("wxCommandEvent evt;", 1)[0]
        self.assertIn("IsGroupMode()", escape)
        self.assertIn("SetActiveGroup(0)", escape)

    def test_selection_and_lost_release_watchdog_remain(self):
        self.assertIn("m_boxSelectPending", self.source)
        self.assertIn("ResetTransientTacticalPointerState(", self.source)
        self.assertIn("HasOrphanedPointerGesture(", self.source)
        self.assertNotIn("TickTacticalEdgeScroll", self.source)


if __name__ == "__main__":
    unittest.main()
