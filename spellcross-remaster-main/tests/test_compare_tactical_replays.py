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

"""Dependency-free checks for the replay comparison acceptance guards."""
import unittest
from compare_tactical_replays import validate_trace, reaction_delta


class ReplayComparisonTests(unittest.TestCase):
    def trace(self, before=0, after=1):
        return [
            "format=1 seed=197 mode=enhanced",
            "before", f"round=1 reaction_started={before}", "unit 1 ap=20",
            "tick=4", f"round=2 reaction_started={after}", "unit 1 ap=10",
            "result=round_complete ticks=4",
        ]

    def test_completed_nonvacuous_trace(self):
        self.assertEqual(validate_trace(self.trace(), require_reaction=True), 1)

    def test_reaction_must_occur_in_this_replay(self):
        self.assertEqual(validate_trace(self.trace(3, 3)), 0)
        with self.assertRaises(ValueError):
            validate_trace(self.trace(3, 3), require_reaction=True)

    def test_reject_incomplete_or_error_trace(self):
        for trace in ([], self.trace()[:-1], ["error=missing save or resource directory"],
                      self.trace()[:1] + ["result=mission_end ticks=1"]):
            with self.subTest(trace=trace), self.assertRaises(ValueError):
                validate_trace(trace)

    def test_reject_counter_reset_or_missing_counter(self):
        for trace in (self.trace(3, 2), ["round=1"]):
            with self.subTest(trace=trace), self.assertRaises(ValueError):
                reaction_delta(trace)


if __name__ == "__main__":
    unittest.main()
