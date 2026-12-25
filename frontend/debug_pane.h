#ifndef QNES_FRONTEND_DEBUG_PANE_H
#define QNES_FRONTEND_DEBUG_PANE_H

#include <wx/listctrl.h>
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

/* What the pane shows, which the frame makes: everything it needs and nothing of the emulation. */
struct DebugState {
    bool has_game = false;
    bool running = false;  // the game is running, so the first button pauses it
    wxString status;       // "Paused", "Stopped at the breakpoint $FEC3", ...
    std::string cpu;       // format_cpu
    std::string position;  // format_position
    std::vector<DisassembledLine> lines;  // the listing, from PC
    std::uint16_t pc = 0;
    std::vector<std::uint16_t> breakpoints;
    std::vector<Watchpoint> watchpoints;
    const TraceLog* trace = nullptr;
};

/*
 * The debugger's window. Top to bottom: a status line, Pause or Continue with Step and Step frame,
 * the CPU's registers, and three tabs: Code (the listing from PC; double-click a line to toggle a
 * breakpoint there), Breakpoints (one form to add a breakpoint or a watchpoint and one list of
 * both) and Trace. It holds no emulation state: the frame gives it a `DebugState` and hears of
 * what the user does through `Actions`. Closing it only hides it, and says so.
 */
class DebugPane : public wxFrame {
public:
    struct Actions {
        std::function<void()> pause;  // where the console is
        std::function<void()> resume;
        std::function<void()> step;
        std::function<void()> step_frame;
        std::function<void(std::uint16_t)> toggle_breakpoint;  // a double-click in the listing
        std::function<void(std::uint16_t)> add_breakpoint;
        std::function<void(std::uint16_t)> remove_breakpoint;
        std::function<void(const Watchpoint&)> add_watchpoint;
        std::function<void(const Watchpoint&)> remove_watchpoint;
        std::function<void(bool)> record_trace;
        std::function<void()> closed;
    };

    DebugPane(wxWindow* parent, Actions actions)
        : wxFrame(parent, wxID_ANY, "qnes - Debugger", wxDefaultPosition, wxSize(500, 560),
                  wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT),
          actions_(std::move(actions)) {
        const wxFont mono(wxFontInfo(12).Family(wxFONTFAMILY_TELETYPE));
        auto* root = new wxBoxSizer(wxVERTICAL);
        auto* panel = new wxPanel(this);  // so Tab moves between the controls
        auto* column = new wxBoxSizer(wxVERTICAL);

        status_ = new wxStaticText(panel, wxID_ANY, "");
        status_->SetFont(status_->GetFont().Bold());
        column->Add(status_, wxSizerFlags().Expand().Border(wxALL, 8));

        auto* controls = new wxBoxSizer(wxHORIZONTAL);

        run_ = new wxButton(panel, id_run, "Pause");
        step_ = new wxButton(panel, id_step, "Step");
        frame_ = new wxButton(panel, id_frame, "Step frame");
        run_->SetToolTip("Pause or continue the game (F8)");
        step_->SetToolTip("Run one instruction (F10)");
        frame_->SetToolTip("Run one frame (F11)");
        controls->Add(run_, wxSizerFlags().Border(wxRIGHT, 6));
        controls->Add(step_, wxSizerFlags().Border(wxRIGHT, 6));
        controls->Add(frame_);
        controls->AddStretchSpacer();
        controls->Add(new wxStaticText(panel, wxID_ANY, "F8  F10  F11"), wxSizerFlags().Center());
        column->Add(controls, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));

        auto* cpu_box = new wxStaticBoxSizer(wxVERTICAL, panel, "CPU");

        cpu_ = new wxStaticText(cpu_box->GetStaticBox(), wxID_ANY, "");
        position_ = new wxStaticText(cpu_box->GetStaticBox(), wxID_ANY, "");
        cpu_->SetFont(mono);
        position_->SetFont(mono);
        cpu_box->Add(cpu_, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxTOP, 6));
        cpu_box->Add(position_, wxSizerFlags().Border(wxALL, 6));
        column->Add(cpu_box, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));

        auto* pages = new wxNotebook(panel, wxID_ANY);

        pages->AddPage(make_code_page(pages, mono), "Code");
        pages->AddPage(make_breakpoint_page(pages, mono), "Breakpoints");
        pages->AddPage(make_trace_page(pages), "Trace");
        column->Add(pages, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        panel->SetSizer(column);
        root->Add(panel, wxSizerFlags(1).Expand());
        SetSizer(root);
        SetMinSize(wxSize(440, 420));

        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { toggle_run(); }, id_run);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { actions_.step(); }, id_step);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { actions_.step_frame(); }, id_frame);
        const wxAcceleratorEntry keys[] = {{wxACCEL_NORMAL, WXK_F8, id_run},
                                           {wxACCEL_NORMAL, WXK_F10, id_step},
                                           {wxACCEL_NORMAL, WXK_F11, id_frame}};

        SetAcceleratorTable(wxAcceleratorTable(3, keys));
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { toggle_run(); }, id_run);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { actions_.step(); }, id_step);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { actions_.step_frame(); }, id_frame);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) {
            Hide();
            actions_.closed();
        });
    }

    void show_state(const DebugState& state) {
        running_ = state.running;
        status_->SetLabel(state.status);
        run_->SetLabel(state.running ? "Pause" : "Continue");
        run_->Enable(state.has_game);
        step_->Enable(state.has_game);
        frame_->Enable(state.has_game);
        cpu_->SetLabel(state.cpu);
        position_->SetLabel(state.position);
        show_code(state);
        show_breakpoints(state);
        show_trace(state);
        Layout();
    }

private:
    enum : int { id_run = wxID_HIGHEST + 100, id_step, id_frame, id_add, id_remove, id_clear };

    /* One row of the Breakpoints list: a breakpoint (`watch` unused) or a watchpoint. */
    struct Row {
        bool is_breakpoint;
        std::uint16_t address;
        Watchpoint watch;
    };

    void toggle_run() { (running_ ? actions_.pause : actions_.resume)(); }

    wxWindow* make_code_page(wxWindow* parent, const wxFont& mono) {
        code_ = new wxListCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                               wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_NO_HEADER);
        code_->SetFont(mono);
        code_->InsertColumn(0, "", wxLIST_FORMAT_LEFT, 28);
        code_->InsertColumn(1, "Address", wxLIST_FORMAT_LEFT, 70);
        code_->InsertColumn(2, "Instruction", wxLIST_FORMAT_LEFT, 300);
        code_->SetToolTip("Double-click a line to set or clear a breakpoint there");
        code_->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent& event) {
            const auto row = static_cast<std::size_t>(event.GetIndex());

            if (row < listing_.size()) {
                actions_.toggle_breakpoint(listing_[row].address);
            }
        });
        return code_;
    }

    wxWindow* make_breakpoint_page(wxWindow* parent, const wxFont& mono) {
        auto* page = new wxPanel(parent);
        auto* column = new wxBoxSizer(wxVERTICAL);
        auto* form = new wxBoxSizer(wxHORIZONTAL);

        kind_ = new wxChoice(page, wxID_ANY);
        kind_->Append("Execute");
        kind_->Append("Write");
        kind_->Append("Read");
        kind_->Append("Read or write");
        kind_->SetSelection(0);
        kind_->SetToolTip("Execute stops before the instruction at an address runs; the others stop "
                          "after a bus access to an address or a range");
        range_ = new wxTextCtrl(page, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                wxTE_PROCESS_ENTER);
        range_->SetHint("$C000   or   $2000-$2007");
        range_->SetFont(mono);
        auto* add = new wxButton(page, id_add, "Add");

        form->Add(kind_, wxSizerFlags().Center().Border(wxRIGHT, 6));
        form->Add(range_, wxSizerFlags(1).Center().Border(wxRIGHT, 6));
        form->Add(add, wxSizerFlags().Center());
        column->Add(form, wxSizerFlags().Expand().Border(wxALL, 8));

        list_ = new wxListCtrl(page, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                               wxLC_REPORT | wxLC_SINGLE_SEL);
        list_->SetFont(mono);
        list_->InsertColumn(0, "Stops on", wxLIST_FORMAT_LEFT, 150);
        list_->InsertColumn(1, "Where", wxLIST_FORMAT_LEFT, 200);
        column->Add(list_, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT, 8));

        auto* buttons = new wxBoxSizer(wxHORIZONTAL);

        buttons->Add(new wxButton(page, id_remove, "Remove selected"),
                     wxSizerFlags().Border(wxRIGHT, 6));
        buttons->Add(new wxButton(page, id_clear, "Remove all"));
        column->Add(buttons, wxSizerFlags().Border(wxALL, 8));
        page->SetSizer(column);

        page->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { add_from_form(); }, id_add);
        range_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { add_from_form(); });
        page->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { remove_selected(); }, id_remove);
        page->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { remove_all(); }, id_clear);
        list_->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event) {
            if (event.GetKeyCode() == WXK_DELETE || event.GetKeyCode() == WXK_BACK) {
                remove_selected();
            } else {
                event.Skip();
            }
        });
        return page;
    }

    wxWindow* make_trace_page(wxWindow* parent) {
        auto* page = new wxPanel(parent);
        auto* column = new wxBoxSizer(wxVERTICAL);
        auto* header = new wxBoxSizer(wxHORIZONTAL);

        record_ = new wxCheckBox(page, wxID_ANY, "Record trace");
        record_->SetToolTip("Keeps the last 2000 instructions while this window is open");
        record_->Bind(wxEVT_CHECKBOX,
                      [this](wxCommandEvent& event) { actions_.record_trace(event.IsChecked()); });
        trace_count_ = new wxStaticText(page, wxID_ANY, "");
        header->Add(record_, wxSizerFlags().Center());
        header->AddStretchSpacer();
        header->Add(trace_count_, wxSizerFlags().Center());
        column->Add(header, wxSizerFlags().Expand().Border(wxALL, 8));
        trace_view_ = new wxTextCtrl(page, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                     wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
        trace_view_->SetFont(wxFont(wxFontInfo(10).Family(wxFONTFAMILY_TELETYPE)));
        column->Add(trace_view_, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        page->SetSizer(column);
        return page;
    }

    void show_code(const DebugState& state) {
        listing_ = state.lines;
        code_->Freeze();
        code_->DeleteAllItems();
        for (std::size_t i = 0; i < state.lines.size(); ++i) {
            const DisassembledLine& line = state.lines[i];
            const bool here = line.address == state.pc;
            const bool broken = std::find(state.breakpoints.begin(), state.breakpoints.end(),
                                          line.address) != state.breakpoints.end();
            const long row = code_->InsertItem(static_cast<long>(i),
                                               wxString(here ? "\u25B6" : " ") +
                                                   (broken ? "\u25CF" : " "));

            code_->SetItem(row, 1, wxString::Format("%04X", line.address));
            code_->SetItem(row, 2, line.text);
            if (here) {
                code_->SetItemFont(row, code_->GetFont().Bold());
            }
            if (broken) {
                code_->SetItemTextColour(row, wxColour(200, 40, 40));
            }
        }
        code_->Thaw();
    }

    void show_breakpoints(const DebugState& state) {
        rows_.clear();
        list_->Freeze();
        list_->DeleteAllItems();
        for (const std::uint16_t address : state.breakpoints) {
            rows_.push_back({true, address, {}});
            const long row = list_->InsertItem(list_->GetItemCount(), "Execute");

            list_->SetItem(row, 1, wxString::Format("$%04X", address));
        }
        for (const Watchpoint& watch : state.watchpoints) {
            rows_.push_back({false, 0, watch});
            const char* kind = watch.kind == WatchKind::read    ? "Read"
                               : watch.kind == WatchKind::write ? "Write"
                                                                : "Read or write";
            const long row = list_->InsertItem(list_->GetItemCount(), kind);
            const std::string where = format_watchpoint(watch);

            list_->SetItem(row, 1, where.substr(where.find('$')));  // the range, without the R/W
        }
        list_->Thaw();
    }

    void show_trace(const DebugState& state) {
        if (state.trace == nullptr) {
            return;
        }
        wxString text;

        for (std::size_t i = 0; i < state.trace->size(); ++i) {
            text += state.trace->line(i) + "\n";
        }
        trace_view_->ChangeValue(text);
        trace_view_->ShowPosition(trace_view_->GetLastPosition());  // the newest, at the end
        trace_count_->SetLabel(wxString::Format("%zu instructions", state.trace->size()));
    }

    /* The form: Execute takes one address, the others an address or a range. A bad entry is left
     * in the field and the field takes the focus. */
    void add_from_form() {
        const auto range = parse_range(range_->GetValue().ToStdString());
        const int choice = kind_->GetSelection();

        if (!range || (choice == 0 && range->first != range->second)) {
            range_->SetFocus();
            range_->SelectAll();
            return;
        }
        if (choice == 0) {
            actions_.add_breakpoint(range->first);
        } else {
            static constexpr WatchKind kinds[] = {WatchKind::write, WatchKind::read,
                                                  WatchKind::access};

            actions_.add_watchpoint({range->first, range->second, kinds[choice - 1]});
        }
        range_->Clear();
    }

    void remove_row(const Row& row) {
        if (row.is_breakpoint) {
            actions_.remove_breakpoint(row.address);
        } else {
            actions_.remove_watchpoint(row.watch);
        }
    }

    void remove_selected() {
        const long selected = list_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);

        if (selected >= 0 && static_cast<std::size_t>(selected) < rows_.size()) {
            remove_row(rows_[static_cast<std::size_t>(selected)]);
        }
    }

    void remove_all() {
        const std::vector<Row> rows = rows_;  // the actions refresh the list under us

        for (const Row& row : rows) {
            remove_row(row);
        }
    }

    Actions actions_;
    bool running_ = false;
    wxStaticText* status_;
    wxButton* run_;
    wxButton* step_;
    wxButton* frame_;
    wxStaticText* cpu_;
    wxStaticText* position_;
    wxListCtrl* code_;
    std::vector<DisassembledLine> listing_;  // what `code_` shows, by row
    wxChoice* kind_;
    wxTextCtrl* range_;
    wxListCtrl* list_;
    std::vector<Row> rows_;  // what `list_` shows, by row
    wxCheckBox* record_;
    wxStaticText* trace_count_;
    wxTextCtrl* trace_view_;
};

}  // namespace qnes

#endif
