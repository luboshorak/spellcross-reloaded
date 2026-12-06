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

#pragma once

#include "strategic_ui_theme.h"
#include "spell_ui_locale.h"
#include <wx/textctrl.h>

// Small native wx modal helpers shared by the tactical and main-menu layers.
// File pickers remain OS-native, but game-owned confirmations and the console
// use the same dark-green/bright-green design as the strategic pages.
namespace spellcross_dialog_ui
{
    inline wxBoxSizer* ActionRow(wxDialog* dialog,
        int positiveId, const wxString& positive,
        int negativeId, const wxString& negative,
        bool defaultNegative = false)
    {
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->AddStretchSpacer();
        auto* yes = new spellcross_strategic_ui::Button(dialog, positiveId, positive);
        auto* no = new spellcross_strategic_ui::Button(dialog, negativeId, negative);
        row->Add(yes, 0, wxRIGHT, dialog->FromDIP(8));
        row->Add(no, 0);
        auto finish = [dialog](int id) { dialog->EndModal(id); };
        yes->Bind(wxEVT_BUTTON, [finish, positiveId](wxCommandEvent&) { finish(positiveId); });
        no->Bind(wxEVT_BUTTON, [finish, negativeId](wxCommandEvent&) { finish(negativeId); });
        (defaultNegative ? no : yes)->SetDefault();
        dialog->SetEscapeId(negativeId);
        return row;
    }

    inline int Confirm(wxWindow* parent, const wxString& title,
        const wxString& message, const wxString& yes, const wxString& no)
    {
        wxDialog dialog(parent, wxID_ANY, title, wxDefaultPosition,
            wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        auto* layout = new wxBoxSizer(wxVERTICAL);
        auto* label = new wxStaticText(&dialog, wxID_ANY, message);
        label->Wrap(dialog.FromDIP(540));
        layout->Add(label, 0, wxEXPAND | wxALL, dialog.FromDIP(16));
        layout->Add(ActionRow(&dialog, wxID_YES, yes, wxID_NO, no, true),
            0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(16));
        dialog.SetSizerAndFit(layout);
        spellcross_strategic_ui::Apply(&dialog);
        dialog.SetMinSize(wxSize(dialog.FromDIP(450), dialog.FromDIP(170)));
        dialog.CentreOnParent();
        return dialog.ShowModal();
    }

    // Styled replacement for the strategic game's standard wxMessageBox calls.
    // Preserve wxMessageBox's wxYES / wxNO / wxOK result contract so changing
    // the presentation cannot alter counter-attacks or end-turn decisions.
    inline int ShowThemedMessage(const wxString& message, const wxString& title,
        long style, wxWindow* parent)
    {
        wxDialog dialog(parent, wxID_ANY, title, wxDefaultPosition,
            wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
        auto* layout = new wxBoxSizer(wxVERTICAL);
        auto* label = new wxStaticText(&dialog, wxID_ANY, message);
        label->Wrap(dialog.FromDIP(540));
        layout->Add(label, 0, wxEXPAND | wxALL, dialog.FromDIP(16));

        const bool yesNo = (style & wxYES_NO) == wxYES_NO;
        if (yesNo)
        {
            layout->Add(ActionRow(&dialog, wxID_YES,
                spellcross_ui_locale::Tr("dialog.yes", "Yes"), wxID_NO,
                spellcross_ui_locale::Tr("dialog.no", "No"),
                (style & wxNO_DEFAULT) != 0),
                0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(16));
        }
        else
        {
            auto* row = new wxBoxSizer(wxHORIZONTAL);
            row->AddStretchSpacer();
            auto* ok = new spellcross_strategic_ui::Button(&dialog, wxID_OK,
                spellcross_ui_locale::Tr("dialog.ok", "OK"));
            row->Add(ok);
            layout->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM,
                dialog.FromDIP(16));
            ok->Bind(wxEVT_BUTTON, [&dialog](wxCommandEvent&) {
                dialog.EndModal(wxID_OK);
            });
            ok->SetDefault();
            dialog.SetEscapeId(wxID_OK);
        }

        dialog.SetSizerAndFit(layout);
        spellcross_strategic_ui::Apply(&dialog);
        dialog.SetMinSize(wxSize(dialog.FromDIP(420), dialog.FromDIP(150)));
        dialog.GetSizer()->Fit(&dialog);
        dialog.CentreOnParent();
        const int result = dialog.ShowModal();
        return yesNo ? (result == wxID_YES ? wxYES : wxNO) : wxOK;
    }

    inline bool PromptText(wxWindow* parent, const wxString& title,
        const wxString& question, wxString& value)
    {
        wxDialog dialog(parent, wxID_ANY, title, wxDefaultPosition,
            wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
        auto* layout = new wxBoxSizer(wxVERTICAL);
        auto* label = new wxStaticText(&dialog, wxID_ANY, question);
        layout->Add(label, 0, wxALL, dialog.FromDIP(14));
        auto* input = new wxTextCtrl(&dialog, wxID_ANY, value,
            wxDefaultPosition, wxSize(dialog.FromDIP(410), -1), wxTE_PROCESS_ENTER);
        input->SetBackgroundColour(spellcross_menu::Highlight());
        input->SetForegroundColour(spellcross_menu::Text());
        layout->Add(input, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM,
            dialog.FromDIP(14));
        layout->Add(ActionRow(&dialog, wxID_OK,
            spellcross_ui_locale::Tr("dialog.ok", "OK"), wxID_CANCEL,
            spellcross_ui_locale::Tr("dialog.cancel", "Cancel")),
            0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(14));
        input->Bind(wxEVT_TEXT_ENTER, [&dialog](wxCommandEvent&) {
            dialog.EndModal(wxID_OK);
        });
        dialog.SetSizerAndFit(layout);
        spellcross_strategic_ui::Apply(&dialog);
        input->SetBackgroundColour(spellcross_menu::Highlight());
        input->SetForegroundColour(spellcross_menu::Text());
        dialog.CentreOnParent();
        input->SetFocus();
        if (dialog.ShowModal() != wxID_OK)
            return false;
        value = input->GetValue();
        return true;
    }
}
