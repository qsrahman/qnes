#ifndef QNES_FRONTEND_DIALOGS_H
#define QNES_FRONTEND_DIALOGS_H

#include <wx/clipbrd.h>
#include <wx/settings.h>
#include <wx/statline.h>
#include <wx/wx.h>

#include <string>
#include <utility>
#include <vector>

namespace qnes {

/* A line of the Controls dialog: what to press (or the button it is) and what it does. */
struct KeyRow {
    wxString keys;
    wxString what;
};

struct KeyGroup {
    wxString title;
    std::vector<KeyRow> rows;
};

namespace detail {

inline wxFont mono_font(const wxFont& base) {
    wxFont font = base;

    font.SetFamily(wxFONTFAMILY_TELETYPE);
    return font;
}

inline wxStaticText* dim_text(wxWindow* parent, const wxString& text) {
    auto* label = new wxStaticText(parent, wxID_ANY, text);

    label->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
    return label;
}

/* A titled box of rows: the keys in a fixed-pitch font on the left, the meaning on the right. */
inline wxSizer* key_box(wxWindow* parent, const KeyGroup& group, bool keys_first) {
    auto* box = new wxStaticBoxSizer(wxVERTICAL, parent, group.title);
    auto* grid = new wxFlexGridSizer(2, 5, 18);
    wxWindow* in = box->GetStaticBox();

    for (const KeyRow& row : group.rows) {
        auto* keys = new wxStaticText(in, wxID_ANY, row.keys);
        auto* what = new wxStaticText(in, wxID_ANY, row.what);

        keys->SetFont(mono_font(keys->GetFont()));
        if (!keys_first) {  // the controller: the button in bold, the keys in the fixed-pitch font
            keys->SetFont(keys->GetFont().Bold());
            what->SetFont(mono_font(what->GetFont()));
        }
        grid->Add(keys, wxSizerFlags().CenterVertical());
        grid->Add(what, wxSizerFlags().CenterVertical());
    }
    box->Add(grid, wxSizerFlags().Border(wxALL, 8));
    return box;
}

inline wxSizer* close_row(wxDialog& dialog, wxSizer* extra = nullptr) {
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* close = new wxButton(&dialog, wxID_OK, "Close");

    if (extra != nullptr) {
        row->Add(extra, wxSizerFlags().Center());
    }
    row->AddStretchSpacer();
    row->Add(close);
    close->SetDefault();
    dialog.SetAffirmativeId(wxID_OK);
    dialog.SetEscapeId(wxID_OK);
    return row;
}

}  // namespace detail

/*
 * The Controls dialog: the controller's buttons on the left, the shortcuts in groups on the right,
 * and the notes about files underneath in a dimmer type. Everything it says it is given, so that
 * the tables the frontend binds its keys from are the ones it shows.
 */
inline void show_controls(wxWindow* parent, const KeyGroup& controller,
                          const std::vector<KeyGroup>& shortcuts, const wxString& notes) {
    wxDialog dialog(parent, wxID_ANY, "qnes - Controls");
    auto* root = new wxBoxSizer(wxVERTICAL);
    auto* columns = new wxBoxSizer(wxHORIZONTAL);
    auto* left = new wxBoxSizer(wxVERTICAL);
    auto* right = new wxBoxSizer(wxVERTICAL);

    left->Add(detail::key_box(&dialog, controller, false), wxSizerFlags().Expand());
    for (const KeyGroup& group : shortcuts) {
        right->Add(detail::key_box(&dialog, group, true),
                   wxSizerFlags().Expand().Border(wxBOTTOM, 8));
    }
    columns->Add(left, wxSizerFlags().Border(wxRIGHT, 14));
    columns->Add(right, wxSizerFlags(1).Expand());
    root->Add(columns, wxSizerFlags().Expand().Border(wxALL, 16));

    auto* note = detail::dim_text(&dialog, notes);

    note->Wrap(620);
    root->Add(note, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, 18));
    root->Add(detail::close_row(dialog), wxSizerFlags().Expand().Border(wxALL, 16));
    dialog.SetSizerAndFit(root);
    dialog.CentreOnParent();
    dialog.ShowModal();
}

/*
 * The About dialog: name and version, what it is, a short table of what it is made of, and the
 * license. Copy details puts the same facts on the clipboard, for a bug report.
 */
inline void show_about(wxWindow* parent, const wxString& version, const wxString& facts_text,
                       const std::vector<std::pair<wxString, wxString>>& facts,
                       const wxString& license) {
    wxDialog dialog(parent, wxID_ANY, "About qnes");
    auto* root = new wxBoxSizer(wxVERTICAL);
    auto* name = new wxStaticText(&dialog, wxID_ANY, "qnes");
    auto* tagline = new wxStaticText(&dialog, wxID_ANY, "A NES emulator that steps every cycle");

    name->SetFont(name->GetFont().Scaled(2.4f).Bold());
    root->Add(name, wxSizerFlags().CenterHorizontal().Border(wxTOP, 22));
    root->Add(detail::dim_text(&dialog, "Version " + version),
              wxSizerFlags().CenterHorizontal().Border(wxTOP, 2));
    root->Add(tagline, wxSizerFlags().CenterHorizontal().Border(wxTOP, 12));
    root->Add(new wxStaticLine(&dialog), wxSizerFlags().Expand().Border(wxALL, 16));

    auto* grid = new wxFlexGridSizer(2, 6, 16);

    grid->AddGrowableCol(1);
    for (const auto& fact : facts) {
        auto* value = new wxStaticText(&dialog, wxID_ANY, fact.second);

        value->Wrap(380);
        grid->Add(detail::dim_text(&dialog, fact.first), wxSizerFlags().Right().Top());
        grid->Add(value, wxSizerFlags().Top());
    }
    root->Add(grid, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, 24));
    root->Add(new wxStaticLine(&dialog), wxSizerFlags().Expand().Border(wxALL, 16));
    root->Add(detail::dim_text(&dialog, license),
              wxSizerFlags().CenterHorizontal().Border(wxBOTTOM, 8));

    auto* copy = new wxBoxSizer(wxHORIZONTAL);
    auto* button = new wxButton(&dialog, wxID_ANY, "Copy details");

    copy->Add(button);
    root->Add(detail::close_row(dialog, copy), wxSizerFlags().Expand().Border(wxALL, 16));
    button->Bind(wxEVT_BUTTON, [&facts_text, button](wxCommandEvent&) {
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(facts_text));
            wxTheClipboard->Close();
            button->SetLabel("Copied");
        }
    });
    dialog.SetSizerAndFit(root);
    dialog.SetMinSize(wxSize(460, -1));
    dialog.Fit();
    dialog.CentreOnParent();
    dialog.ShowModal();
}

}  // namespace qnes

#endif
