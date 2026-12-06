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

"""Static wiring guards for retail random Other Side counterattacks (#154)."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1] / "source"
CPP = (ROOT / "forms" / "strategic" / "level_campaign.cpp").read_text(encoding="utf-8")
SAVE = (ROOT / "forms" / "strategic" / "level_save.cpp").read_text(encoding="utf-8")
HEADER = (ROOT / "forms" / "form_level.h").read_text(encoding="utf-8")


class TestRandomCounterattackIntegration(unittest.TestCase):
    def test_scripts_take_priority_over_random_attacks(self):
        sequence = CPP[CPP.index("void StrategicLevelFrame::OnEndTurn("):]
        self.assertRegex(
            sequence,
            r"ProcessLevelEvents\(\);[\s\S]*?ProcessRandomCounterAttack\(\);"
            r"[\s\S]*?CheckCounterAttacks\(\);",
        )
        scheduler = CPP[CPP.index("void StrategicLevelFrame::ProcessRandomCounterAttack()"):
                        CPP.index("void StrategicLevelFrame::CheckCounterAttacks()")]
        self.assertIn("m_lastEnemyAttackTurn >= m_turn", scheduler)
        self.assertIn("m_counterAttacks.push_back(std::move(attack))", scheduler)
        self.assertIn("RandomCounterAttackRoll(", scheduler)
        self.assertIn("FindCounterAttackFrontier(", scheduler)

    def test_old_saves_migrate_and_cooldown_round_trips(self):
        self.assertIn('"last_enemy_attack_turn"', SAVE)
        self.assertIn("lastEnemyAttackTurn = turn;", SAVE)
        self.assertEqual(SAVE.count("mfsv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;"), 2)
        self.assertEqual(SAVE.count("mflv.lastEnemyAttackTurn = &m_lastEnemyAttackTurn;"), 2)
        self.assertIn("m_lastEnemyAttackTurn = m_turn;", CPP)
        self.assertIn("int m_lastEnemyAttackTurn = 1;", HEADER)

    def test_random_army_reuses_generated_battle_lifecycle(self):
        scheduler = CPP[CPP.index("void StrategicLevelFrame::ProcessRandomCounterAttack()"):
                        CPP.index("void StrategicLevelFrame::CheckCounterAttacks()")]
        self.assertIn("BuildRandomCounterAttackForce(", scheduler)
        self.assertIn("ResolveMapDtaPathForMissionToken(mission)", scheduler)
        self.assertIn("attack.enemy_units = std::move(enemyForce)", scheduler)
        self.assertIn("attack.trigger_turn = m_turn;", scheduler)
        self.assertIn("ca.triggered = true;", CPP)
        self.assertIn("SurrenderCounterAttack(ca);", CPP)
        self.assertIn("m_lastEnemyAttackTurn = m_turn;", CPP)


if __name__ == "__main__":
    unittest.main()
