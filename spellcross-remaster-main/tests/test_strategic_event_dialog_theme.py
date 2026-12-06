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

"""Themed strategic message dialogs preserve the original gameplay decisions."""
from pathlib import Path
import unittest
from source_scope import definition, strategic_sources

ROOT = Path(__file__).resolve().parents[1]
STRATEGIC = (ROOT / "source/forms/form_level.cpp").read_text(encoding="utf-8")
DIALOGS = (ROOT / "source/game_dialogs.h").read_text(encoding="utf-8")


class StrategicDialogThemeRegression(unittest.TestCase):
    def test_all_strategic_message_boxes_are_themed(self):
        self.assertIn('#include "../game_dialogs.h"', STRATEGIC)
        for path in strategic_sources():
            self.assertNotIn("wxMessageBox(", path.read_text(encoding="utf-8-sig"))
        self.assertIn("spellcross_dialog_ui::ShowThemedMessage(", STRATEGIC)
        self.assertIn('spellcross_dialog_ui::ShowThemedMessage(text, "Event"', definition("void StrategicLevelFrame::ShowPendingStrategicEventMessages()", strategic_sources()))

    def test_confirmations_keep_yes_no_and_safe_defaults(self):
        self.assertIn("const bool yesNo = (style & wxYES_NO) == wxYES_NO", DIALOGS)
        self.assertIn("(style & wxNO_DEFAULT) != 0", DIALOGS)
        self.assertIn("result == wxID_YES ? wxYES : wxNO", DIALOGS)
        self.assertIn("return yesNo ?", DIALOGS)
        self.assertIn("dialog.SetEscapeId(wxID_OK)", DIALOGS)
        self.assertIn("dialog->SetEscapeId(negativeId)", DIALOGS)
        self.assertIn("wxYES_NO | wxNO_DEFAULT | wxICON_WARNING", definition("void StrategicLevelFrame::OnEndTurn(", strategic_sources()))

    def test_theme_is_shared_with_about_and_console(self):
        for expected in (
            "spellcross_strategic_ui::Button",
            "spellcross_strategic_ui::Apply(&dialog)",
            'spellcross_ui_locale::Tr("dialog.ok"',
            'spellcross_ui_locale::Tr("dialog.yes"',
            'spellcross_ui_locale::Tr("dialog.no"',
        ):
            self.assertIn(expected, DIALOGS)

    def test_yes_no_buttons_are_translated(self):
        cs = (ROOT / "locales/cs.lang").read_text(encoding="utf-8")
        en = (ROOT / "locales/en.lang").read_text(encoding="utf-8")
        self.assertIn("dialog.yes=Ano", cs)
        self.assertIn("dialog.no=Ne", cs)
        self.assertIn("dialog.yes=Yes", en)
        self.assertIn("dialog.no=No", en)

    def test_original_campaign_event_queue_unmodified(self):
        show = definition("void StrategicLevelFrame::ShowPendingStrategicEventMessages()", strategic_sources())
        self.assertIn("m_pendingStrategicEventTexts.erase(", show)
        self.assertIn("m_strategicEventMessageActive = true;", show)
        self.assertIn("m_strategicEventMessageActive = false;", show)
        self.assertIn("spellcross_dialog_ui::ShowThemedMessage(text,", show)


if __name__ == "__main__":
    unittest.main()
