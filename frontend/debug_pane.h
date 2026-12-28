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
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "colors.h"
#include "debug_view.h"

namespace qnes {

/* What the pane shows, which the frame makes: everything it needs and nothing of the emulation. */
/* What the Graphics tab reads: a byte of the pattern tables ($0000-$1FFF as the board maps them
 * now) and an entry (0-31) of the palette RAM. Both stay valid until the next `show_state`. */
struct PpuState {
    std::uint8_t ctrl = 0;  // $2000: bit 4 is the background's pattern table
    std::uint16_t t = 0;    // the temporary VRAM address, which holds the scroll the game set
    std::uint8_t fine_x = 0;
    Mirroring mirroring = Mirroring::horizontal;
};

struct GraphicsPeek {
    std::function<std::uint8_t(std::uint16_t)> pattern;
    std::function<std::uint8_t(unsigned)> palette;
    std::function<std::uint8_t(std::uint16_t)> nametable;  // $2000-$2FFF as the board mirrors it
    std::function<std::uint8_t(unsigned)> oam;              // a byte of sprite memory, 0-255
    std::function<PpuState()> state;
};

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
    const SymbolTable* symbols = nullptr;  // names for addresses; kept by the caller, never null in use
    GraphicsPeek graphics;  // for the Graphics tab, with no side effect; empty without a game
};

/* A picture of 0x00RRGGBB pixels, shown a whole number of times larger with no smoothing. It can
 * mark a rectangle that wraps around its edges (the scroll window), draw lines between equal cells
 * (the nametables), and say which picture pixel the pointer is over. */
class PixelView : public wxPanel {
public:
    PixelView(wxWindow* parent, unsigned width, unsigned height, unsigned scale)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition,
                  wxSize(static_cast<int>(width * scale), static_cast<int>(height * scale))),
          width_(width),
          height_(height),
          scale_(scale) {
        SetMinSize(wxSize(static_cast<int>(width * scale), static_cast<int>(height * scale)));
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) { paint(); });
        Bind(wxEVT_MOTION, [this](wxMouseEvent& event) {
            if (hover_) {
                hover_(static_cast<int>(event.GetX() / static_cast<int>(scale_)),
                       static_cast<int>(event.GetY() / static_cast<int>(scale_)));
            }
        });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) {
            if (hover_) {
                hover_(-1, -1);
            }
        });
    }

    /* The picture is as wide as the view and as tall as the pixels make it, which resizes the view. */
    void set(const std::vector<std::uint32_t>& pixels) {
        const int w = static_cast<int>(width_);
        const int h = static_cast<int>(pixels.size() / width_);

        if (static_cast<unsigned>(h) != height_) {
            height_ = static_cast<unsigned>(h);
            SetMinSize(wxSize(w * static_cast<int>(scale_), h * static_cast<int>(scale_)));
            SetSize(GetMinSize());
        }
        wxImage image(w, h, false);
        unsigned char* data = image.GetData();

        for (std::size_t i = 0; i < pixels.size() && i < width_ * height_; ++i) {
            data[i * 3] = static_cast<unsigned char>(pixels[i] >> 16);
            data[i * 3 + 1] = static_cast<unsigned char>(pixels[i] >> 8);
            data[i * 3 + 2] = static_cast<unsigned char>(pixels[i]);
        }
        bitmap_ = wxBitmap(image.Scale(w * static_cast<int>(scale_), h * static_cast<int>(scale_),
                                       wxIMAGE_QUALITY_NEAREST));
        Refresh();
    }

    /* The rectangle at (x, y), size w by h in picture pixels; it wraps past the right and bottom. */
    void set_marker(unsigned x, unsigned y, unsigned w, unsigned h) {
        marker_ = {static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(h), true};
        Refresh();
    }
    void clear_marker() {
        marker_.on = false;
        Refresh();
    }
    /* Faint lines every cell_w and cell_h picture pixels. */
    void set_grid(unsigned cell_w, unsigned cell_h) {
        cell_w_ = static_cast<int>(cell_w);
        cell_h_ = static_cast<int>(cell_h);
    }
    /* Called with the picture pixel under the pointer, or (-1, -1) when it leaves. */
    void on_hover(std::function<void(int, int)> hover) { hover_ = std::move(hover); }

private:
    struct Marker {
        int x = 0, y = 0, w = 0, h = 0;
        bool on = false;
    };

    void paint() {
        wxPaintDC dc(this);
        const int scale = static_cast<int>(scale_);
        const int total_w = static_cast<int>(width_) * scale;
        const int total_h = static_cast<int>(height_) * scale;

        dc.SetBackground(*wxBLACK_BRUSH);
        dc.Clear();
        if (bitmap_.IsOk()) {
            dc.DrawBitmap(bitmap_, 0, 0);
        }
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        if (cell_w_ > 0 && cell_h_ > 0) {
            dc.SetPen(wxPen(wxColour(128, 128, 128, 160), 1, wxPENSTYLE_DOT));
            for (int x = cell_w_ * scale; x < total_w; x += cell_w_ * scale) {
                dc.DrawLine(x, 0, x, total_h);
            }
            for (int y = cell_h_ * scale; y < total_h; y += cell_h_ * scale) {
                dc.DrawLine(0, y, total_w, y);
            }
        }
        if (marker_.on) {
            dc.SetPen(wxPen(wxColour(255, 59, 48), 2));
            for (const int dx : {0, -total_w}) {
                for (const int dy : {0, -total_h}) {
                    dc.DrawRectangle(marker_.x * scale + dx, marker_.y * scale + dy, marker_.w * scale,
                                     marker_.h * scale);
                }
            }
        }
    }

    unsigned width_;
    unsigned height_;
    unsigned scale_;
    wxBitmap bitmap_;
    Marker marker_;
    int cell_w_ = 0;
    int cell_h_ = 0;
    std::function<void(int, int)> hover_;
};

/* The 32 entries of the palette RAM as swatches, the background's 16 above the sprites' 16, each
 * with its color number. */
class PaletteView : public wxPanel {
public:
    explicit PaletteView(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(16 * swatch, 2 * swatch)) {
        SetMinSize(wxSize(16 * swatch, 2 * swatch));
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
            wxPaintDC dc(this);

            dc.SetFont(GetFont().Smaller());
            for (unsigned i = 0; i < 32; ++i) {
                const std::uint32_t color = rgb(numbers_[i] & 0x3FU);
                const int x = static_cast<int>(i % 16) * swatch;
                const int y = static_cast<int>(i / 16) * swatch;
                const wxColour fill(static_cast<unsigned char>(color >> 16),
                                    static_cast<unsigned char>(color >> 8),
                                    static_cast<unsigned char>(color));
                const int luma = (299 * fill.Red() + 587 * fill.Green() + 114 * fill.Blue()) / 1000;
                char text[4];

                std::snprintf(text, sizeof text, "%02X", numbers_[i] & 0x3FU);
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(fill));
                dc.DrawRectangle(x, y, swatch, swatch);
                dc.SetTextForeground(luma > 128 ? *wxBLACK : *wxWHITE);
                dc.DrawText(text, x + 4, y + 7);
            }
        });
    }

    void set(const std::array<std::uint8_t, 32>& numbers) {
        numbers_ = numbers;
        Refresh();
    }

private:
    static constexpr int swatch = 32;
    std::array<std::uint8_t, 32> numbers_{};
};

/*
 * The Memory tab's list: a hex dump drawn row by row (`format_hex_row`), with the bytes that
 * changed since the last change of time in amber, in the hex and in the characters alike. It keeps
 * a copy of the memory it shows (`now_`) and one from before the cycle count last moved (`before_`),
 * so it never calls `peek` as it scrolls and a refresh at the same stop keeps its marks; a
 * refresh while the game runs marks what changed since the one before. Rows are drawn only when
 * seen, so the 4096 rows of the CPU's memory cost nothing until scrolled to.
 *
 * It is also a small hex editor: a click puts the cursor (an outline) on a byte, two hex digits
 * set it (the first is shown at the cursor, the second sets the byte, and the cursor moves on),
 * the arrows move the cursor, Esc drops a first digit. Only bytes `memory_editable` allows can be
 * set, and the setting is done by the function the pane gives (`set_editor`), which returns
 * whether it was.
 */
class MemoryList : public wxVListBox {
public:
    static constexpr unsigned row_bytes = 16;

    MemoryList(wxWindow* parent, const wxFont& font)
        : wxVListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_THEME),
          font_(font),
          layout_(hex_row_layout(row_bytes)) {
        SetFont(font);
        Bind(wxEVT_LEFT_DOWN, &MemoryList::on_click, this);
        Bind(wxEVT_KEY_DOWN, &MemoryList::on_key, this);
        Bind(wxEVT_CHAR, &MemoryList::on_char, this);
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
        if (space != space_) {
            cursor_ = -1;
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
    std::uint64_t cycles() const { return cycles_; }

    /* Sets what changes a byte: it gets the memory, the address and the value, and says whether it
     * was set. */
    void set_editor(std::function<bool(MemorySpace, std::uint16_t, std::uint8_t)> editor) {
        editor_ = std::move(editor);
    }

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
        if (cursor_ >= static_cast<long>(first) && cursor_ < static_cast<long>(first + row_bytes)) {
            const auto i = static_cast<unsigned>(cursor_ - static_cast<long>(first));
            const bool editable =
                memory_editable(space_, static_cast<std::uint16_t>(extent.first + cursor_));

            dc.SetPen(wxPen(wxSystemSettings::GetColour(editable ? wxSYS_COLOUR_HIGHLIGHT
                                                                  : wxSYS_COLOUR_GRAYTEXT),
                            1, editable ? wxPENSTYLE_SOLID : wxPENSTYLE_DOT));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRectangle(at(layout_.byte[i]) - 2, rect.y + 1, 2 * char_width_ + 4,
                             row_height_ - 2);
            if (pending_ >= 0) {  // the first digit, over the byte's own, with a blank for the second
                const wxColour edit = wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT);

                dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW)));
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.DrawRectangle(at(layout_.byte[i]), rect.y + 2, 2 * char_width_, row_height_ - 4);
                std::snprintf(text, sizeof text, "%X_", static_cast<unsigned>(pending_));
                dc.SetTextForeground(edit);
                dc.DrawText(text, at(layout_.byte[i]), top);
            }
        }
    }

private:
    /* The byte under the pointer: the cursor goes there, whether it hit the hex or the characters. */
    void on_click(wxMouseEvent& event) {
        /* The rows are all one height: HitTest gave another row on a scrolled or fresh list. */
        const long row = static_cast<long>(GetVisibleRowsBegin()) + event.GetY() / row_height_;

        SetFocus();
        if (row < static_cast<long>(GetItemCount())) {
            const int x = event.GetX() - 6;
            const int hex_left = static_cast<int>(layout_.byte[0] - 1) * char_width_;
            const int hex_right = static_cast<int>(layout_.byte[row_bytes - 1] + 3) * char_width_;
            const int ascii_left = static_cast<int>(layout_.ascii) * char_width_;
            const int ascii_right = static_cast<int>(layout_.ascii + row_bytes) * char_width_;
            long column = -1;

            if (x >= hex_left && x < hex_right) {
                int best = 1 << 30;

                for (unsigned i = 0; i < row_bytes; ++i) {  // the nearest byte, so a gap picks a side
                    const int centre = static_cast<int>(layout_.byte[i] + 1) * char_width_;

                    if (std::abs(x - centre) < best) {
                        best = std::abs(x - centre);
                        column = i;
                    }
                }
            } else if (x >= ascii_left && x < ascii_right) {
                column = (x - ascii_left) / char_width_;
            }
            if (column >= 0) {
                move_cursor_to(row * row_bytes + column);
            }
        }
        /* Not Skipped: the base class would select the whole row, which is for Go to and PC. */
    }

    void on_key(wxKeyEvent& event) {
        long delta = 0;

        switch (event.GetKeyCode()) {
        case WXK_LEFT: delta = -1; break;
        case WXK_RIGHT: delta = 1; break;
        case WXK_UP: delta = -static_cast<long>(row_bytes); break;
        case WXK_DOWN: delta = static_cast<long>(row_bytes); break;
        case WXK_ESCAPE:
            pending_ = -1;
            Refresh();
            return;
        default:
            event.Skip();
            return;
        }
        if (cursor_ >= 0) {
            move_cursor_to(cursor_ + delta);
        }
    }

    void on_char(wxKeyEvent& event) {
        const int key = event.GetUnicodeKey();
        const int digit = key >= '0' && key <= '9'   ? key - '0'
                          : key >= 'a' && key <= 'f' ? key - 'a' + 10
                          : key >= 'A' && key <= 'F' ? key - 'A' + 10
                                                     : -1;

        if (digit < 0 || event.ControlDown() || event.AltDown() || event.RawControlDown() ||
            cursor_ < 0) {
            event.Skip();
            return;
        }
        const SpaceExtent extent = space_extent(space_);
        const auto address = static_cast<std::uint16_t>(extent.first + cursor_);

        if (!editor_ || !memory_editable(space_, address)) {
            return;
        }
        if (pending_ < 0) {
            pending_ = digit;
            Refresh();
            return;
        }
        const auto value = static_cast<std::uint8_t>(pending_ << 4 | digit);

        pending_ = -1;
        if (editor_(space_, address, value)) {
            move_cursor_to(cursor_ + 1);
        }
    }

    /* Puts the cursor on a byte (a first digit not yet completed is dropped) and scrolls to it. */
    void move_cursor_to(long index) {
        if (index < 0 || index >= static_cast<long>(now_.size())) {
            return;
        }
        const auto row = static_cast<std::size_t>(index / row_bytes);

        cursor_ = index;
        pending_ = -1;
        if (row < GetVisibleRowsBegin()) {
            ScrollRows(-static_cast<int>(GetVisibleRowsBegin() - row));
        } else if (row + 2 > GetVisibleRowsEnd() && GetVisibleRowsEnd() < GetItemCount()) {
            ScrollRows(static_cast<int>(row + 2 - GetVisibleRowsEnd()));
        }
        Refresh();
    }

    wxFont font_;
    HexRowLayout layout_;
    int row_height_ = 16;
    int char_width_ = 7;
    MemorySpace space_ = MemorySpace::cpu;
    std::uint64_t cycles_ = 0;
    std::vector<std::uint8_t> now_;
    std::vector<std::uint8_t> before_;
    long cursor_ = -1;   // the byte (an index into the memory) a click or arrow chose, or -1
    int pending_ = -1;   // the first hex digit typed at the cursor, or -1
    std::function<bool(MemorySpace, std::uint16_t, std::uint8_t)> editor_;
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
        std::function<bool(MemorySpace, std::uint16_t, std::uint8_t)> poke;  // sets a byte
        std::function<void(const wxString&)> load_labels;  // a Mesen label file, by its path
        std::function<void()> closed;
    };

    DebugPane(wxWindow* parent, Actions actions)
        : wxFrame(parent, wxID_ANY, "qnes - Debugger", wxDefaultPosition, wxSize(600, 700),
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
        controls->Add(frame_, wxSizerFlags().Border(wxRIGHT, 6));
        labels_ = new wxButton(panel, id_labels, "Labels\u2026");
        labels_->SetToolTip("Load a Mesen label file (.mlb): names for addresses in the listing and the address fields");
        controls->Add(labels_);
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
        pages->AddPage(make_graphics_page(pages), "Graphics");
        column->Add(pages, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        panel->SetSizer(column);
        root->Add(panel, wxSizerFlags(1).Expand());
        SetSizer(root);
        SetMinSize(wxSize(480, 420));

        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { toggle_run(); }, id_run);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { actions_.step(); }, id_step);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { actions_.step_frame(); }, id_frame);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { choose_labels(); }, id_labels);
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

    /* The same for the Graphics tab, which shows the pattern tables as they are now. */
    void refresh_graphics(const GraphicsPeek& graphics) {
        if (IsShown() && pages_->GetSelection() == graphics_tab) {
            graphics_ = graphics;
            draw_graphics();
        }
    }

    void show_state(const DebugState& state) {
        running_ = state.running;
        symbols_ = state.symbols;
        graphics_ = state.graphics;
        draw_graphics();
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
    enum : int { id_run = wxID_HIGHEST + 100, id_step, id_frame, id_add, id_remove, id_clear, id_pc, id_labels };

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
        code_->InsertColumn(2, "Label", wxLIST_FORMAT_LEFT, 110);
        code_->InsertColumn(3, "Instruction", wxLIST_FORMAT_LEFT, 250);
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
        auto* hint = new wxStaticText(page, wxID_ANY,
                                      "Click a byte, then type two hex digits to change it. Only RAM, "
                                      "nametables and sprites can be changed.");
        hint->SetForegroundColour(secondary_text());
        hint->SetFont(hint->GetFont().Smaller());
        column->Add(hint, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));
        memory_->set_editor([this](MemorySpace space, std::uint16_t address, std::uint8_t value) {
            if (!actions_.poke || !actions_.poke(space, address, value)) {
                return false;
            }
            memory_->show(space, peek_, memory_->cycles());  // the byte, marked as changed
            return true;
        });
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
        const auto address = parse_address(go_->GetValue().ToStdString(), symbols_);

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

    /* The Graphics tab: a choice of view, over the pattern tables or the nametables, and under them
     * the palette. It scrolls, since the nametables' picture is as tall as the window. */
    wxWindow* make_graphics_page(wxWindow* parent) {
        auto* page = new wxScrolledWindow(parent);
        auto* column = new wxBoxSizer(wxVERTICAL);
        auto* header = new wxBoxSizer(wxHORIZONTAL);

        graphics_view_ = new wxChoice(page, wxID_ANY);
        graphics_view_->Append("Pattern tables");
        graphics_view_->Append("Nametables");
        graphics_view_->Append("Sprites");
        graphics_view_->SetSelection(0);
        graphics_view_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
            show_graphics_view();
            draw_graphics();
        });
        pattern_palette_ = new wxChoice(page, wxID_ANY);
        for (unsigned i = 0; i < 8; ++i) {
            pattern_palette_->Append(wxString::Format("%s palette %u", i < 4 ? "Background" : "Sprite", i % 4));
        }
        pattern_palette_->SetSelection(0);
        pattern_palette_->SetToolTip("The palette the pattern tables are drawn in");
        pattern_palette_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { draw_graphics(); });
        header->Add(new wxStaticText(page, wxID_ANY, "Show"), wxSizerFlags().Center().Border(wxRIGHT, 8));
        header->Add(graphics_view_, wxSizerFlags().Border(wxRIGHT, 16));
        pattern_palette_label_ = new wxStaticText(page, wxID_ANY, "Draw in");
        header->Add(pattern_palette_label_, wxSizerFlags().Center().Border(wxRIGHT, 8));
        header->Add(pattern_palette_);
        column->Add(header, wxSizerFlags().Border(wxALL, 8));

        pattern_box_ = new wxBoxSizer(wxHORIZONTAL);
        for (unsigned table = 0; table < 2; ++table) {
            auto* one = new wxBoxSizer(wxVERTICAL);

            pattern_views_[table] = new PixelView(page, pattern_table_pixels, pattern_table_pixels, 2);
            one->Add(new wxStaticText(page, wxID_ANY, table == 0 ? "Pattern table $0000" : "Pattern table $1000"),
                     wxSizerFlags().Border(wxBOTTOM, 4));
            one->Add(pattern_views_[table]);
            pattern_box_->Add(one, wxSizerFlags().Border(wxLEFT | wxRIGHT, 8));
        }
        column->Add(pattern_box_, wxSizerFlags().Border(wxBOTTOM, 8));

        nametable_box_ = new wxBoxSizer(wxVERTICAL);
        nametable_info_ = new wxStaticText(page, wxID_ANY, "");
        nametable_tile_ = new wxStaticText(page, wxID_ANY, " ");
        nametable_view_ = new PixelView(page, nametables_pixels_wide, nametables_pixels_high, 1);
        nametable_view_->set_grid(256, 240);
        nametable_view_->on_hover([this](int x, int y) {
            if (!graphics_.nametable) {
                return;
            }
            const std::string text = nametable_tile_text(graphics_.nametable, x, y);

            nametable_tile_->SetLabel(text.empty() ? wxString(" ") : wxString(text));
        });
        nametable_box_->Add(nametable_info_, wxSizerFlags().Border(wxBOTTOM, 4));
        nametable_box_->Add(nametable_view_);
        nametable_box_->Add(nametable_tile_, wxSizerFlags().Border(wxTOP, 4));
        column->Add(nametable_box_, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));

        sprite_box_ = new wxBoxSizer(wxVERTICAL);
        sprite_info_ = new wxStaticText(page, wxID_ANY, "");
        sprite_text_ = new wxStaticText(page, wxID_ANY, " ");
        sprite_view_ = new PixelView(page, sprite_sheet_columns * 8, sprite_sheet_rows * 16, sprite_scale);
        sprite_view_->on_hover([this](int x, int y) {
            if (!graphics_.oam || !graphics_.state || x < 0 || y < 0) {
                sprite_text_->SetLabel(" ");
                sprite_view_->clear_marker();
                return;
            }
            const unsigned height = sprite_height(graphics_.state().ctrl);
            const unsigned column = static_cast<unsigned>(x) / 8;
            const unsigned row = static_cast<unsigned>(y) / height;

            if (column >= sprite_sheet_columns || row >= sprite_sheet_rows) {
                sprite_text_->SetLabel(" ");
                sprite_view_->clear_marker();
                return;
            }
            sprite_text_->SetLabel(sprite_text(graphics_.oam, row * sprite_sheet_columns + column));
            sprite_view_->set_marker(column * 8, row * height, 8, height);
        });
        sprite_box_->Add(sprite_info_, wxSizerFlags().Border(wxBOTTOM, 4));
        sprite_box_->Add(sprite_view_);
        sprite_box_->Add(sprite_text_, wxSizerFlags().Border(wxTOP, 4));
        column->Add(sprite_box_, wxSizerFlags().Border(wxLEFT | wxRIGHT | wxBOTTOM, 8));

        palette_label_ = new wxStaticText(page, wxID_ANY, "Palette: background above, sprites below");
        column->Add(palette_label_, wxSizerFlags().Border(wxLEFT | wxBOTTOM, 8));
        palette_view_ = new PaletteView(page);
        column->Add(palette_view_, wxSizerFlags().Border(wxLEFT | wxBOTTOM, 8));
        page->SetSizer(column);
        page->SetScrollRate(0, 10);
        graphics_page_ = page;
        show_graphics_view();
        return page;
    }

    bool showing_nametables() const { return graphics_view_->GetSelection() == 1; }
    bool showing_sprites() const { return graphics_view_->GetSelection() == 2; }

    void show_graphics_view() {
        const bool patterns = !showing_nametables() && !showing_sprites();

        graphics_page_->GetSizer()->Show(pattern_box_, patterns);
        graphics_page_->GetSizer()->Show(nametable_box_, showing_nametables());
        graphics_page_->GetSizer()->Show(sprite_box_, showing_sprites());
        pattern_palette_->Show(patterns);
        pattern_palette_label_->Show(patterns);
        graphics_page_->GetSizer()->Layout();
        graphics_page_->FitInside();
    }

    void draw_graphics() {
        if (!graphics_.pattern || !graphics_.palette) {
            return;
        }
        std::array<std::uint8_t, 32> numbers{};

        for (unsigned i = 0; i < 32; ++i) {
            numbers[i] = graphics_.palette(i);
        }
        palette_view_->set(numbers);
        if (showing_sprites()) {
            if (!graphics_.oam || !graphics_.state) {
                return;
            }
            const std::uint8_t ctrl = graphics_.state().ctrl;
            const unsigned height = sprite_height(ctrl);

            sprite_view_->set_grid(8, height);
            sprite_view_->set(sprite_sheet_image(graphics_.oam, graphics_.pattern, graphics_.palette, ctrl));
            sprite_info_->SetLabel(wxString::Format("8 by %u sprites, patterns from %s; hidden sprites (Y of $EF or more) are dimmed",
                                                    height,
                                                    height == 16 ? "the tile's bit 0"
                                                                 : ((ctrl & 8U) != 0 ? "$1000" : "$0000")));
            graphics_page_->GetSizer()->Layout();
            graphics_page_->FitInside();
            return;
        }
        if (showing_nametables()) {
            if (!graphics_.nametable || !graphics_.state) {
                return;
            }
            const PpuState state = graphics_.state();
            const ScrollPosition scroll = scroll_position(state.t, state.fine_x);

            nametable_view_->set(nametables_image(graphics_.nametable, graphics_.pattern, graphics_.palette,
                                                  (state.ctrl >> 4) & 1U));
            nametable_view_->set_marker(scroll.x, scroll.y, 256, 240);
            nametable_info_->SetLabel(wxString::Format("Mirroring: %s    Scroll: x %u, y %u    Background patterns: $%04X",
                                                       mirroring_name(state.mirroring), scroll.x, scroll.y,
                                                       ((state.ctrl >> 4) & 1U) * 0x1000U));
            return;
        }
        const auto colors = palette_colors(graphics_.palette,
                                           static_cast<unsigned>(std::max(0, pattern_palette_->GetSelection())));

        for (unsigned table = 0; table < 2; ++table) {
            pattern_views_[table]->set(pattern_table_image(graphics_.pattern, table, colors));
        }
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
            if (symbols_ != nullptr) {
                if (const Symbol* label = symbols_->label_at(line.address)) {
                    code_->SetItem(row, 2, wxString::FromUTF8(label->name));
                }
            }
            code_->SetItem(row, 3, wxString::FromUTF8(symbols_ != nullptr ? name_addresses(line.text, *symbols_) : line.text));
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

            list_->SetItem(row, 1, with_name(wxString::Format("$%04X", address), address));
        }
        for (const Watchpoint& watch : state.watchpoints) {
            rows_.push_back({false, 0, watch});
            const char* kind = watch.kind == WatchKind::read    ? "Read"
                               : watch.kind == WatchKind::write ? "Write"
                                                                : "Read or write";
            const long row = list_->InsertItem(list_->GetItemCount(), kind);
            const std::string where = format_watchpoint(watch);

            list_->SetItem(row, 1, with_name(where.substr(where.find('$')), watch.first));  // the range, without the R/W
        }
        list_->Thaw();
    }

    /* "$FEC3" as "$FEC3 (Reset)" when the address has a name. */
    wxString with_name(const wxString& text, std::uint16_t address) const {
        const std::string name = symbols_ != nullptr ? symbols_->name_of(address) : std::string();

        return name.empty() ? text : text + " (" + wxString::FromUTF8(name) + ")";
    }

    void choose_labels() {
        wxFileDialog dialog(this, "Load labels", "", "", "Mesen labels (*.mlb)|*.mlb|All files|*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);

        if (dialog.ShowModal() == wxID_OK && actions_.load_labels) {
            actions_.load_labels(dialog.GetPath());
        }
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
        const auto range = parse_range(range_->GetValue().ToStdString(), symbols_);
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
    wxButton* labels_;
    const SymbolTable* symbols_ = nullptr;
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
    static constexpr int memory_tab = 1;  // Code, Memory, Breakpoints, Trace, Graphics
    static constexpr int graphics_tab = 4;
    GraphicsPeek graphics_;
    wxScrolledWindow* graphics_page_ = nullptr;
    wxChoice* graphics_view_ = nullptr;
    wxChoice* pattern_palette_ = nullptr;
    wxStaticText* pattern_palette_label_ = nullptr;
    wxStaticText* palette_label_ = nullptr;
    wxBoxSizer* pattern_box_ = nullptr;
    wxBoxSizer* nametable_box_ = nullptr;
    PixelView* pattern_views_[2] = {nullptr, nullptr};
    PixelView* nametable_view_ = nullptr;
    wxStaticText* nametable_info_ = nullptr;
    wxStaticText* nametable_tile_ = nullptr;
    wxBoxSizer* sprite_box_ = nullptr;
    PixelView* sprite_view_ = nullptr;
    wxStaticText* sprite_info_ = nullptr;
    wxStaticText* sprite_text_ = nullptr;
    static constexpr unsigned sprite_scale = 3;
    PaletteView* palette_view_ = nullptr;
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
