#ifndef QNES_FRONTEND_DEBUG_PANE_H
#define QNES_FRONTEND_DEBUG_PANE_H

#include <wx/ffile.h>
#include <wx/listctrl.h>
#include <wx/notebook.h>
#include <wx/vlbox.h>
#include <wx/wx.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "colors.h"
#include "debug_view.h"

namespace qnes {

/* What the pane shows, which the frame makes: everything it needs and nothing of the emulation. */
struct DebugState {
    bool has_game = false;
    bool running = false;  // the game is running, so the first button pauses it
    wxString status;       // "Paused", "Stopped at the breakpoint $FEC3", ...
    CpuSnapshot cpu;
    std::vector<DisassembledLine> lines;  // the listing, from PC
    std::uint16_t pc = 0;
    std::vector<std::uint16_t> breakpoints;
    std::vector<Watchpoint> watchpoints;
    const TraceLog* trace = nullptr;
    /* A byte of a memory, with no side effect; empty without a game. The Memory tab calls it as
     * it scrolls, so it must stay valid until the next `show_state`. */
    std::function<std::uint8_t(MemorySpace, std::uint16_t)> peek;
};

/*
 * The Memory tab's list: a hex dump drawn row by row (`format_hex_row`), with the bytes that
 * changed since the last change of time in amber, in the hex and in the characters alike. It keeps
 * a copy of the memory it shows (`now_`) and one from before the cycle count last moved (`before_`),
 * so it never calls `peek` as it scrolls and a refresh at the same stop keeps its marks; a
 * refresh while the game runs marks what changed since the one before. Rows are drawn only when
 * seen, so the 4096 rows of the CPU's memory cost nothing until scrolled to.
 */
class MemoryList : public wxVListBox {
public:
    static constexpr unsigned row_bytes = 16;

    MemoryList(wxWindow* parent, const wxFont& font)
        : wxVListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_THEME),
          font_(font),
          layout_(hex_row_layout(row_bytes)) {
        SetFont(font);
        wxClientDC dc(this);

        dc.SetFont(font_);
        row_height_ = dc.GetCharHeight() + 4;
        char_width_ = dc.GetCharWidth();
    }

    /* Takes a copy of the memory (empty `peek`: nothing to show). A new `space` shows with no
     * marks; the same one, at a different cycle count, marks what differs from the copy it had. */
    void show(MemorySpace space, const std::function<std::uint8_t(MemorySpace, std::uint16_t)>& peek,
              std::uint64_t cycles) {
        const SpaceExtent extent = space_extent(space);
        std::vector<std::uint8_t> bytes;

        if (peek) {
            bytes.resize(extent.size);
            for (unsigned i = 0; i < extent.size; ++i) {
                bytes[i] = peek(space, static_cast<std::uint16_t>(extent.first + i));
            }
        }
        if (space != space_ || bytes.size() != now_.size() || cycles < cycles_) {
            before_ = bytes;  // another memory, a game or a reset: nothing to compare with
        } else if (cycles != cycles_) {
            before_ = now_;
        }
        space_ = space;
        cycles_ = cycles;
        now_ = std::move(bytes);
        const std::size_t rows = now_.size() / row_bytes;

        if (rows != GetItemCount()) {
            SetItemCount(rows);
        }
        Refresh();
    }

    MemorySpace space() const { return space_; }

    /* The row an address is on, or -1 if the memory does not have it. */
    static long row_of(MemorySpace space, std::uint16_t address) {
        const SpaceExtent extent = space_extent(space);

        if (address < extent.first || address - extent.first >= extent.size) {
            return -1;
        }
        return static_cast<long>((address - extent.first) / row_bytes);
    }

protected:
    wxCoord OnMeasureItem(std::size_t) const override { return row_height_; }

    void OnDrawItem(wxDC& dc, const wxRect& rect, std::size_t row) const override {
        const SpaceExtent extent = space_extent(space_);
        const std::size_t first = row * row_bytes;

        if (first + row_bytes > now_.size()) {
            return;
        }
        const wxColour plain = wxSystemSettings::GetColour(
            IsSelected(row) ? wxSYS_COLOUR_HIGHLIGHTTEXT : wxSYS_COLOUR_WINDOWTEXT);
        const wxColour dim =
            IsSelected(row) ? wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHTTEXT)
                            : secondary_text();
        const wxColour changed = changed_color();
        const int top = rect.y + 2;
        const auto at = [&](unsigned column) { return rect.x + 6 + static_cast<int>(column) * char_width_; };
        char text[8];

        dc.SetFont(font_);
        dc.SetBackgroundMode(wxPENSTYLE_TRANSPARENT);
        std::snprintf(text, sizeof text, "%04X",
                      static_cast<unsigned>(extent.first + first) & 0xFFFFU);
        dc.SetTextForeground(dim);
        dc.DrawText(text, at(0), top);
        dc.DrawText("|", at(layout_.ascii - 1), top);
        dc.DrawText("|", at(layout_.ascii + row_bytes), top);
        for (unsigned i = 0; i < row_bytes; ++i) {
            const std::size_t index = first + i;
            const bool differs = index < before_.size() && before_[index] != now_[index];
            const std::uint8_t byte = now_[index];

            dc.SetTextForeground(differs ? changed : plain);
            std::snprintf(text, sizeof text, "%02X", byte);
            dc.DrawText(text, at(layout_.byte[i]), top);
            text[0] = byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : '.';
            text[1] = '\0';
            dc.DrawText(text, at(layout_.ascii + i), top);
        }
    }

private:
    wxFont font_;
    HexRowLayout layout_;
    int row_height_ = 16;
    int char_width_ = 7;
    MemorySpace space_ = MemorySpace::cpu;
    std::uint64_t cycles_ = 0;
    std::vector<std::uint8_t> now_;
    std::vector<std::uint8_t> before_;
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
        : wxFrame(parent, wxID_ANY, "qnes - Debugger", wxDefaultPosition, wxSize(600, 580),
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

        make_cpu_box(cpu_box, mono);
        column->Add(cpu_box, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));

        auto* pages = new wxNotebook(panel, wxID_ANY);

        pages_ = pages;
        pages->AddPage(make_code_page(pages, mono), "Code");
        pages->AddPage(make_memory_page(pages, wxFont(wxFontInfo(10).Family(wxFONTFAMILY_TELETYPE))),
                       "Memory");
        pages->AddPage(make_breakpoint_page(pages, mono), "Breakpoints");
        pages->AddPage(make_trace_page(pages), "Trace");
        column->Add(pages, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        panel->SetSizer(column);
        root->Add(panel, wxSizerFlags(1).Expand());
        SetSizer(root);
        SetMinSize(wxSize(480, 420));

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

    /* While the game runs the frame calls this a few times a second: it refreshes the Memory tab
     * and nothing else (the listing and registers are of a stop), and only if the tab is showing. */
    void refresh_memory(const std::function<std::uint8_t(MemorySpace, std::uint16_t)>& peek,
                        std::uint64_t cycles) {
        if (IsShown() && pages_->GetSelection() == memory_tab) {
            peek_ = peek;
            memory_->show(chosen_space(), peek_, cycles);
        }
    }

    void show_state(const DebugState& state) {
        running_ = state.running;
        status_->SetLabel(state.status);
        run_->SetLabel(state.running ? "Pause" : "Continue");
        run_->Enable(state.has_game);
        step_->Enable(state.has_game);
        frame_->Enable(state.has_game);
        show_cpu(state);
        show_code(state);
        show_memory(state);
        show_breakpoints(state);
        show_trace(state);
        Layout();
    }

private:
    enum : int { id_run = wxID_HIGHEST + 100, id_step, id_frame, id_add, id_remove, id_clear, id_pc };

    /* One row of the Breakpoints list: a breakpoint (`watch` unused) or a watchpoint. */
    struct Row {
        bool is_breakpoint;
        std::uint16_t address;
        Watchpoint watch;
    };

    void toggle_run() { (running_ ? actions_.pause : actions_.resume)(); }

    /* The registers as cells (a small label over a value), the flags as letters that are bold when set
     * and dim when clear, and the position in time under them. */
    void make_cpu_box(wxStaticBoxSizer* box, const wxFont& mono) {
        wxWindow* in = box->GetStaticBox();
        const wxFont value_font = wxFont(wxFontInfo(15).Family(wxFONTFAMILY_TELETYPE).Bold());
        auto* cells = new wxBoxSizer(wxHORIZONTAL);
        static constexpr const char* names[] = {"PC", "A", "X", "Y", "SP"};

        for (std::size_t i = 0; i < register_count; ++i) {
            auto* cell = new wxBoxSizer(wxVERTICAL);
            auto* label = new wxStaticText(in, wxID_ANY, names[i]);
            auto* value = new wxStaticText(in, wxID_ANY, "--");

            label->SetForegroundColour(secondary_text());
            value->SetFont(value_font);
            cell->Add(label, wxSizerFlags().CenterHorizontal());
            cell->Add(value, wxSizerFlags().CenterHorizontal());
            cells->Add(cell, wxSizerFlags(i == 0 ? 2 : 1).Expand());
            values_[i] = value;
        }
        box->Add(cells, wxSizerFlags().Expand().Border(wxALL, 8));

        auto* flags = new wxBoxSizer(wxHORIZONTAL);

        for (std::size_t i = 0; i < flag_count; ++i) {
            auto* flag = new wxStaticText(in, wxID_ANY, std::string(1, cpu_flags[i].letter));

            flag->SetFont(value_font);
            flag->SetToolTip(cpu_flags[i].name);
            flags->Add(flag, wxSizerFlags(1).CenterVertical());
            flags_[i] = flag;
        }
        flags_value_ = new wxStaticText(in, wxID_ANY, "");
        flags_value_->SetFont(mono);
        flags->Add(flags_value_, wxSizerFlags(2).CenterVertical());
        box->Add(flags, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT, 8));
        time_ = new wxStaticText(in, wxID_ANY, "");
        time_->SetForegroundColour(secondary_text());
        box->Add(time_, wxSizerFlags().Border(wxALL, 8));
    }

    /* What is shown is compared with the state before the last change of time, so the registers a
     * Step changed stay marked however often the pane is refreshed at that stop. */
    void show_cpu(const DebugState& state) {
        const CpuSnapshot& now = state.cpu;

        if (!state.has_game || !have_shown_ || now.cycles < shown_.cycles) {
            before_ = now;  // nothing before it to compare with: no game, the first look, a reset
        } else if (now.cycles != shown_.cycles) {
            before_ = shown_;
        }
        shown_ = now;
        have_shown_ = state.has_game;
        const wxColour changed = changed_color();
        const wxColour plain = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
        const wxColour dim = secondary_text();
        const std::array<unsigned, register_count> now_values = {now.pc, now.a, now.x, now.y, now.sp};
        const std::array<unsigned, register_count> was = {before_.pc, before_.a, before_.x,
                                                          before_.y, before_.sp};

        for (std::size_t i = 0; i < register_count; ++i) {
            values_[i]->SetLabel(state.has_game ? wxString::Format(i == 0 ? "%04X" : "%02X",
                                                                   now_values[i])
                                                : wxString("--"));
            values_[i]->SetForegroundColour(state.has_game && now_values[i] != was[i] ? changed
                                                                                        : plain);
        }
        for (std::size_t i = 0; i < flag_count; ++i) {
            const unsigned bit = cpu_flags[i].bit;
            const bool set = state.has_game && ((now.p >> bit) & 1U) != 0;
            const bool flipped = state.has_game && set != (((before_.p >> bit) & 1U) != 0);

            flags_[i]->SetForegroundColour(flipped ? changed : set ? plain : dim);
            flags_[i]->SetFont(set ? flags_[i]->GetFont().Bold() : flags_[i]->GetFont().GetBaseFont());
        }
        flags_value_->SetLabel(state.has_game ? wxString::Format("P %02X", now.p) : wxString());
        time_->SetLabel(state.has_game
                            ? wxString::Format("Cycle %llu   Scanline %u   Dot %u",
                                               static_cast<unsigned long long>(now.cycles),
                                               now.scanline, now.dot)
                            : wxString());
        for (wxStaticText* text : values_) {
            text->Refresh();
        }
        for (wxStaticText* text : flags_) {
            text->Refresh();
        }
    }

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

    /* A choice of memory and a Go to field over the dump; PC jumps the CPU's memory to where the
     * game is. */
    wxWindow* make_memory_page(wxWindow* parent, const wxFont& mono) {
        auto* page = new wxPanel(parent);
        auto* column = new wxBoxSizer(wxVERTICAL);
        auto* form = new wxBoxSizer(wxHORIZONTAL);

        space_ = new wxChoice(page, wxID_ANY);
        space_->Append("CPU memory");
        space_->Append("Nametables");
        space_->Append("Sprites (OAM)");
        space_->SetSelection(0);
        go_ = new wxTextCtrl(page, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                             wxTE_PROCESS_ENTER);
        go_->SetHint("Go to $2000");
        go_->SetFont(mono);
        pc_button_ = new wxButton(page, id_pc, "PC");
        pc_button_->SetToolTip("Show the memory at the program counter");
        form->Add(space_, wxSizerFlags().Center().Border(wxRIGHT, 6));
        form->Add(go_, wxSizerFlags(1).Center().Border(wxRIGHT, 6));
        form->Add(pc_button_, wxSizerFlags().Center());
        column->Add(form, wxSizerFlags().Expand().Border(wxALL, 8));
        memory_ = new MemoryList(page, wxFont(wxFontInfo(10).Family(wxFONTFAMILY_TELETYPE)));
        column->Add(memory_, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        page->SetSizer(column);
        space_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
            memory_->show(chosen_space(), peek_, shown_.cycles);
            memory_->ScrollToRow(0);  // a new memory starts at its top
            pc_button_->Enable(chosen_space() == MemorySpace::cpu);
        });
        go_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { go_to_field(); });
        page->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { go_to(pc_); }, id_pc);
        return page;
    }

    MemorySpace chosen_space() const {
        static constexpr MemorySpace spaces[] = {MemorySpace::cpu, MemorySpace::nametables,
                                                 MemorySpace::oam};

        return spaces[std::clamp(space_->GetSelection(), 0, 2)];
    }

    /* Scrolls the dump to the row of an address and selects it. */
    bool go_to(std::uint16_t address) {
        const long row = MemoryList::row_of(chosen_space(), address);

        if (row < 0) {
            return false;
        }
        memory_->SetSelection(static_cast<int>(row));
        memory_->ScrollToRow(static_cast<std::size_t>(row));  // which makes it the first row shown
        return true;
    }

    /* A bad or out-of-range entry stays in the field, selected, as in the breakpoint form. */
    void go_to_field() {
        const auto address = parse_address(go_->GetValue().ToStdString());

        if (address && go_to(*address)) {
            return;
        }
        go_->SetFocus();
        go_->SelectAll();
    }

    void show_memory(const DebugState& state) {
        peek_ = state.peek;
        pc_ = state.pc;
        memory_->show(chosen_space(), peek_, state.cpu.cycles);  // the scroll position stays
        pc_button_->Enable(state.has_game && chosen_space() == MemorySpace::cpu);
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
        save_trace_ = new wxButton(page, wxID_ANY, "Save...");
        save_trace_->SetToolTip("Writes the kept instructions to a text file");
        save_trace_->Enable(false);
        save_trace_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { save_trace(); });
        header->Add(record_, wxSizerFlags().Center());
        header->AddStretchSpacer();
        header->Add(trace_count_, wxSizerFlags().Center().Border(wxRIGHT, 8));
        header->Add(save_trace_, wxSizerFlags().Center());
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

    /* The kept instructions as they are shown, in the form of a nestest log, to a file the user
     * picks; a failed write is said, not dropped. */
    void save_trace() {
        /* The suggested name has no extension and there is no type filter: the macOS panel adds an
         * extension of its own to a name that already has one (qnes-trace.log became .log.log). */
        wxFileDialog dialog(this, "Save trace", "", "qnes-trace", wxFileSelectorDefaultWildcardStr,
                            wxFD_SAVE | wxFD_OVERWRITE_PROMPT);

        if (dialog.ShowModal() != wxID_OK) {
            return;
        }
        wxFFile file(dialog.GetPath(), "wb");

        if (!file.IsOpened() || !file.Write(trace_text_.data(), trace_text_.size())) {
            wxMessageBox("The trace could not be written to " + dialog.GetPath() + ".", "Save trace",
                         wxOK | wxICON_ERROR, this);
        }
    }

    void show_trace(const DebugState& state) {
        if (state.trace == nullptr) {
            return;
        }
        trace_text_ = state.trace->text();
        save_trace_->Enable(!trace_text_.empty());
        trace_view_->ChangeValue(wxString::FromUTF8(trace_text_));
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
    static constexpr std::size_t register_count = 5;
    static constexpr std::size_t flag_count = sizeof cpu_flags / sizeof cpu_flags[0];
    std::array<wxStaticText*, register_count> values_{};
    std::array<wxStaticText*, flag_count> flags_{};
    wxStaticText* flags_value_;
    wxStaticText* time_;
    CpuSnapshot shown_;   // what the CPU box says now
    bool have_shown_ = false;
    CpuSnapshot before_;  // the state before the last change of time, which it is compared with
    wxListCtrl* code_;
    wxChoice* space_;
    wxTextCtrl* go_;
    wxButton* pc_button_;
    MemoryList* memory_;
    wxNotebook* pages_ = nullptr;
    static constexpr int memory_tab = 1;  // Code, Memory, Breakpoints, Trace
    std::function<std::uint8_t(MemorySpace, std::uint16_t)> peek_;
    std::uint16_t pc_ = 0;
    std::vector<DisassembledLine> listing_;  // what `code_` shows, by row
    wxChoice* kind_;
    wxTextCtrl* range_;
    wxListCtrl* list_;
    std::vector<Row> rows_;  // what `list_` shows, by row
    wxCheckBox* record_;
    wxStaticText* trace_count_;
    wxTextCtrl* trace_view_;
    wxButton* save_trace_;
    std::string trace_text_;  // what the Trace tab shows, which Save... writes
};

}  // namespace qnes

#endif
