#ifndef QNES_FRONTEND_DEBUG_PANE_H
#define QNES_FRONTEND_DEBUG_PANE_H

#include <wx/notebook.h>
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
        std::function<void(const Watchpoint&)> add_watchpoint;
        std::function<void(const Watchpoint&)> remove_watchpoint;
        std::function<void(bool)> record_trace;
        std::function<void()> closed;
    };

    DebugPane(wxWindow* parent, Actions actions)
        : wxFrame(parent, wxID_ANY, "qnes - Debugger", wxDefaultPosition, wxSize(460, 580),
                  wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT),
          actions_(std::move(actions)) {
        auto* root = new wxBoxSizer(wxVERTICAL);
        const wxFont mono(wxFontInfo(12).Family(wxFONTFAMILY_TELETYPE));

        status_ = new wxStaticText(this, wxID_ANY, "");
        registers_ = new wxStaticText(this, wxID_ANY, "");
        registers_->SetFont(mono);
        auto* pages = new wxNotebook(this, wxID_ANY);
        const long view_style = wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP;

        listing_ = new wxTextCtrl(pages, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, view_style);
        listing_->SetFont(mono);
        trace_view_ = new wxTextCtrl(pages, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, view_style);
        trace_view_->SetFont(wxFont(wxFontInfo(10).Family(wxFONTFAMILY_TELETYPE)));
        pages->AddPage(listing_, "Code");
        pages->AddPage(trace_view_, "Trace");
        root->Add(status_, 0, wxALL, 6);
        root->Add(registers_, 0, wxLEFT | wxRIGHT, 6);
        root->Add(pages, wxSizerFlags(1).Expand().Border(wxALL, 6));

        auto* run = new wxBoxSizer(wxHORIZONTAL);

        run->Add(button("Stop", [this] { actions_.stop(); }), 0, wxRIGHT, 4);
        run->Add(button("Continue", [this] { actions_.resume(); }), 0, wxRIGHT, 4);
        run->Add(button("Step", [this] { actions_.step(); }), 0, wxRIGHT, 4);
        run->Add(button("Step frame", [this] { actions_.step_frame(); }), 0, wxRIGHT, 8);
        record_ = new wxCheckBox(this, wxID_ANY, "Record trace");
        record_->Bind(wxEVT_CHECKBOX,
                      [this](wxCommandEvent& event) { actions_.record_trace(event.IsChecked()); });
        run->Add(record_, 0, wxALIGN_CENTER_VERTICAL);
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

        auto* watches = new wxBoxSizer(wxHORIZONTAL);

        range_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(120, -1));
        range_->SetHint("$2000-$2007");
        kind_ = new wxChoice(this, wxID_ANY);
        kind_->Append("Write");
        kind_->Append("Read");
        kind_->Append("Either");
        kind_->SetSelection(0);
        watches->Add(range_, 0, wxRIGHT, 4);
        watches->Add(kind_, 0, wxRIGHT, 4);
        watches->Add(button("Watch", [this] { change_watchpoint(true); }), 0, wxRIGHT, 4);
        watches->Add(button("Unwatch", [this] { change_watchpoint(false); }), 0);
        root->Add(watches, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 6));
        watchpoints_ = new wxStaticText(this, wxID_ANY, "Watchpoints: none");
        root->Add(watchpoints_, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 6));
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
                    const std::vector<std::uint16_t>& breakpoints,
                    const std::vector<Watchpoint>& watchpoints, const TraceLog& trace) {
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
        wxString watching = "Watchpoints:";

        for (const Watchpoint& watch : watchpoints) {
            watching += " " + format_watchpoint(watch) + ";";
        }
        wxString trace_text;

        for (std::size_t i = 0; i < trace.size(); ++i) {
            trace_text += trace.line(i) + "\n";
        }
        trace_view_->ChangeValue(trace_text);
        trace_view_->ShowPosition(trace_view_->GetLastPosition());  // the newest, at the end
        watchpoints_->SetLabel(watchpoints.empty() ? wxString("Watchpoints: none") : watching);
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
        const auto address = parse_address(address_->GetValue().ToStdString());

        if (!address) {
            address_->SetFocus();
            return;
        }
        (add ? actions_.add_breakpoint : actions_.remove_breakpoint)(*address);
    }

    /* The range field is an address or two joined by a dash, and the choice is what is watched. */
    void change_watchpoint(bool add) {
        const auto range = parse_range(range_->GetValue().ToStdString());

        if (!range) {
            range_->SetFocus();
            return;
        }
        static constexpr WatchKind kinds[] = {WatchKind::write, WatchKind::read, WatchKind::access};
        const Watchpoint watch{range->first, range->second,
                               kinds[std::max(kind_->GetSelection(), 0)]};

        (add ? actions_.add_watchpoint : actions_.remove_watchpoint)(watch);
    }

    Actions actions_;
    wxStaticText* status_;
    wxStaticText* registers_;
    wxTextCtrl* listing_;
    wxTextCtrl* trace_view_;
    wxCheckBox* record_;
    wxTextCtrl* address_;
    wxStaticText* breakpoints_;
    wxTextCtrl* range_;
    wxChoice* kind_;
    wxStaticText* watchpoints_;
};

}  // namespace qnes

#endif
