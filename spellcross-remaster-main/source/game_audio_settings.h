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
#include "spellcross.h"
#include "spell_ui_locale.h"
#include <algorithm>
#include <cmath>
#include <wx/checkbox.h>

// One shared, themed audio settings dialog for the tactical and main-menu
// windows. The original volume preview and Cancel rollback are preserved.
namespace spellcross_audio_ui
{
    inline void ShowDialog(wxWindow* parent, SpellData* data)
    {
        if (!data || !data->sounds || !data->sounds->channels || !data->midi)
            return;

        const bool originalCdMode = data->midi->IsCdMode();
        const double originalMusic = data->midi->GetVolume();
        const double originalSfx = data->sounds->channels->GetVolume();
        wxDialog dialog(parent, wxID_ANY,
            spellcross_ui_locale::Tr("dialog.audio.title", "Audio"),
            wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
        auto* layout = new wxBoxSizer(wxVERTICAL);
        auto addLabel = [&](const char* key, const char* fallback) {
            layout->Add(new wxStaticText(&dialog, wxID_ANY,
                spellcross_ui_locale::Tr(key, fallback)), 0,
                wxLEFT | wxRIGHT | wxTOP, dialog.FromDIP(14));
        };

        addLabel("dialog.audio.music", "Music volume");
        auto* music = new spellcross_strategic_ui::Slider(&dialog, wxID_ANY,
            static_cast<int>(std::lround(originalMusic * 100.0)), 0, 100);
        layout->Add(music, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(14));

        auto* cdMusic = new wxCheckBox(&dialog, wxID_ANY,
            data->GetTextLanguage() == SpellLang::CZE ?
                wxString::FromUTF8("Původní CD soundtrack") : wxString("Original CD soundtrack"));
        cdMusic->SetValue(originalCdMode);
        layout->Add(cdMusic, 0, wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(14));

        addLabel("dialog.audio.sound", "Sound volume");
        auto* sound = new spellcross_strategic_ui::Slider(&dialog, wxID_ANY,
            static_cast<int>(std::lround(originalSfx * 100.0)), 0, 100);
        layout->Add(sound, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(14));

        auto* buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->AddStretchSpacer();
        auto* ok = new spellcross_strategic_ui::Button(&dialog, wxID_OK,
            spellcross_ui_locale::Tr("dialog.ok", "OK"));
        auto* cancel = new spellcross_strategic_ui::Button(&dialog, wxID_CANCEL,
            spellcross_ui_locale::Tr("dialog.cancel", "Cancel"));
        buttons->Add(ok, 0, wxRIGHT, dialog.FromDIP(8));
        buttons->Add(cancel, 0);
        layout->Add(buttons, 0, wxEXPAND | wxALL, dialog.FromDIP(14));

        dialog.SetSizerAndFit(layout);
        dialog.SetMinSize(wxSize(dialog.FromDIP(410), dialog.FromDIP(230)));
        spellcross_strategic_ui::Apply(&dialog);
        dialog.SetEscapeId(wxID_CANCEL);
        ok->SetDefault();
        dialog.CentreOnParent();

        const auto preview = [&]() {
            data->midi->SetVolume(music->GetValue() / 100.0);
            data->sounds->channels->SetVolume(sound->GetValue() / 100.0);
        };
        music->Bind(wxEVT_SLIDER, [&](wxCommandEvent&) { preview(); });
        sound->Bind(wxEVT_SLIDER, [&](wxCommandEvent&) { preview(); });
        cdMusic->Bind(wxEVT_CHECKBOX, [&](wxCommandEvent&) {
            preview();
            data->midi->SetCdMode(cdMusic->GetValue());
        });

        if (dialog.ShowModal() == wxID_OK) {
            preview();
            data->midi->SetCdMode(cdMusic->GetValue());
        }
        else
        {
            data->midi->SetVolume(originalMusic);
            data->midi->SetCdMode(originalCdMode);
            data->sounds->channels->SetVolume(originalSfx);
        }
    }
}
