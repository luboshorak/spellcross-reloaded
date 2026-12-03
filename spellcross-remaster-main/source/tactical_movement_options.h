#pragma once
#include "tactical_movement_presentation.h"
#include "game_dialogs.h"
#include <wx/choice.h>

namespace spellcross_movement_ui
{
inline void ShowDialog(wxWindow* owner)
{
    using namespace spellcross_tactical::movement;
    wxDialog dialog(owner, wxID_ANY, spellcross_ui_locale::Tr("movement.title", "Movement"));
    auto* layout = new wxBoxSizer(wxVERTICAL);
    wxArrayString choices;
    choices.Add(spellcross_ui_locale::Tr("movement.normal", "Normal"));
    choices.Add(spellcross_ui_locale::Tr("movement.fast", "Fast"));
    choices.Add(spellcross_ui_locale::Tr("movement.jump", "Jump"));
    auto makeChoice = [&](const wxString& title, bool enemy)
    {
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(new wxStaticText(&dialog, wxID_ANY, title), 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, dialog.FromDIP(12));
        auto* choice = new wxChoice(&dialog, wxID_ANY, wxDefaultPosition,
            wxSize(dialog.FromDIP(150), -1), choices);
        choice->SetSelection(static_cast<int>(Current(enemy)));
        row->Add(choice, 0, wxALIGN_CENTER_VERTICAL);
        layout->Add(row, 0, wxEXPAND | wxALL, dialog.FromDIP(12));
        return choice;
    };
    auto* alliance = makeChoice(spellcross_ui_locale::Tr("movement.alliance", "Alliance"), false);
    auto* other = makeChoice(spellcross_ui_locale::Tr("movement.other_side", "Other Side"), true);
    layout->Add(spellcross_dialog_ui::ActionRow(&dialog, wxID_OK,
        spellcross_ui_locale::Tr("dialog.ok", "OK"), wxID_CANCEL,
        spellcross_ui_locale::Tr("dialog.cancel", "Cancel")), 0, wxEXPAND | wxALL, dialog.FromDIP(12));
    dialog.SetSizerAndFit(layout);
    spellcross_strategic_ui::Apply(&dialog);
    dialog.CentreOnParent();
    if (dialog.ShowModal() == wxID_OK)
    {
        Set(false, FromConfig(alliance->GetSelection()));
        Set(true, FromConfig(other->GetSelection()));
    }
}
inline void AddMenu(wxMenu* options, wxWindow* owner)
{
    const int id = options->Append(wxID_ANY,
        spellcross_ui_locale::Tr("menu.movement", "&Movement..."))->GetId();
    owner->Bind(wxEVT_MENU, [owner](wxCommandEvent&) { ShowDialog(owner); }, id);
}
}
