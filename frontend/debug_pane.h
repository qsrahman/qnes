#ifndef QNES_FRONTEND_DEBUG_PANE_H
#define QNES_FRONTEND_DEBUG_PANE_H

#include <wx/wx.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "debug_view.h"

namespace qnes {

/*
 * The debugger's window: the registers, a listing from PC and the breakpoints, with buttons for
 * what the window does about them. It holds no emulation state; the frame hands it text through
 * `show_state` and hears of the buttons through `Actions`. Closing it only hides it, and says so.
 */
class DebugPane : public wxFrame {
public:
    struct Actions {
        std::function<void()> stop;  // pause where the console is
        std::function<void()> resume;
        std::function<void()> step;
        std::function<void()> step_frame;
        std::function<void(std::uint16_t)> add_breakpoint;
        std::function<void(std::uint16_t)> remove_breakpoint;
        std::function<void()> closed;
    };

    DebugPane(wxWindow* parent, Actions actions)
        : wxFrame(parent, wxID_ANY, "qnes - Debugger", wxDefaultPosition, wxSize(460, 520),
                  wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT),
          actions_(std::move(actions)) {
        auto* root = new wxBoxSizer(wxVERTICAL);
        const wxFont mono(wxFontInfo(12).Family(wxFONTFAMILY_TELETYPE));

        status_ = new wxStaticText(this, wxID_ANY, "");
        registers_ = new wxStaticText(this, wxID_ANY, "");
        registers_->SetFont(mono);
        listing_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                  wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
        listing_->SetFont(mono);
        root->Add(status_, 0, wxALL, 6);
        root->Add(registers_, 0, wxLEFT | wxRIGHT, 6);
        root->Add(listing_, wxSizerFlags(1).Expand().Border(wxALL, 6));

        auto* run = new wxBoxSizer(wxHORIZONTAL);

        run->Add(button("Stop", [this] { actions_.stop(); }), 0, wxRIGHT, 4);
        run->Add(button("Continue", [this] { actions_.resume(); }), 0, wxRIGHT, 4);
        run->Add(button("Step", [this] { actions_.step(); }), 0, wxRIGHT, 4);
        run->Add(button("Step frame", [this] { actions_.step_frame(); }), 0);
        root->Add(run, 0, wxLEFT | wxRIGHT | wxBOTTOM, 6);

        auto* breaks = new wxBoxSizer(wxHORIZONTAL);

        address_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(80, -1));
        address_->SetHint("hex address");
        breaks->Add(address_, 0, wxRIGHT, 4);
        breaks->Add(button("Add", [this] { change_breakpoint(true); }), 0, wxRIGHT, 4);
        breaks->Add(button("Remove", [this] { change_breakpoint(false); }), 0, wxRIGHT, 4);
        breakpoints_ = new wxStaticText(this, wxID_ANY, "Breakpoints: none");
        breaks->Add(breakpoints_, 1, wxALIGN_CENTER_VERTICAL);
        root->Add(breaks, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 6));
        SetSizer(root);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) {
            Hide();
            actions_.closed();
        });
    }

    /* What the window shows: the frame's words for where the game is, the registers line, the
     * listing from `pc` (marked `>`, and `*` for a breakpoint) and the breakpoints. */
    void show_state(const wxString& status, const std::string& registers,
                    const std::vector<DisassembledLine>& lines, std::uint16_t pc,
                    const std::vector<std::uint16_t>& breakpoints) {
        wxString text;

        for (const DisassembledLine& line : lines) {
            const bool broken = std::find(breakpoints.begin(), breakpoints.end(), line.address) !=
                                breakpoints.end();

            text += wxString::Format("%c%c %04X  %s\n", line.address == pc ? '>' : ' ',
                                     broken ? '*' : ' ', line.address, line.text);
        }
        wxString list = "Breakpoints:";

        for (const std::uint16_t address : breakpoints) {
            list += wxString::Format(" $%04X", address);
        }
        status_->SetLabel(status);
        registers_->SetLabel(registers);
        listing_->ChangeValue(text);
        breakpoints_->SetLabel(breakpoints.empty() ? wxString("Breakpoints: none") : list);
        Layout();
    }

private:
    wxButton* button(const wxString& label, std::function<void()> action) {
        auto* b = new wxButton(this, wxID_ANY, label);

        b->Bind(wxEVT_BUTTON, [action = std::move(action)](wxCommandEvent&) { action(); });
        return b;
    }

    /* The address field is hex, with or without a `$` or `0x`; a bad one is ignored. */
    void change_breakpoint(bool add) {
        wxString text = address_->GetValue().Strip(wxString::both);
        unsigned long value = 0;

        if (text.StartsWith("$")) {
            text = text.Mid(1);
        } else if (text.Lower().StartsWith("0x")) {
            text = text.Mid(2);
        }
        if (!text.ToULong(&value, 16) || value > 0xFFFF) {
            address_->SetFocus();
            return;
        }
        const auto address = static_cast<std::uint16_t>(value);

        (add ? actions_.add_breakpoint : actions_.remove_breakpoint)(address);
    }

    Actions actions_;
    wxStaticText* status_;
    wxStaticText* registers_;
    wxTextCtrl* listing_;
    wxTextCtrl* address_;
    wxStaticText* breakpoints_;
};

}  // namespace qnes

#endif
