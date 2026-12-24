/*
 * The window frontend: File > Open a ROM (or drop one on the window) and the picture is drawn,
 * scaled by a whole number or fitted to the window, with the console run at the NTSC frame rate
 * from a timer, and its sound played through miniaudio (audio.h). The core knows nothing of
 * wxWidgets or miniaudio; this gives it a ROM and takes its frame buffer and samples.
 */
#include <console.h>
#include <controller.h>
#include <ines.h>
#include <mapper.h>
#include <qnes.h>

#include <wx/aboutdlg.h>
#include <wx/config.h>
#include <wx/dnd.h>
#include <wx/file.h>
#include <wx/filehistory.h>
#include <wx/dcgraph.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/wx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "audio.h"
#include "keypad.h"

namespace qnes {

namespace {

/* The NTSC frame rate, 1789773 * 3 dots over 89,341.5 dots a frame on average. */
constexpr double frames_per_second = 60.0988;
constexpr int timer_milliseconds = 8;  // finer than a frame, so the pacing follows the clock
constexpr int max_frames_per_tick = 4;  // when behind, drop frames rather than spiral
constexpr int initial_scale = 3;
constexpr int max_scale = 4;
constexpr int recent_roms = 8;
constexpr int state_slots = 10;
constexpr long message_milliseconds = 4000;
/* The NES's pixels are 8:7 wide on a television, which "correct pixel aspect" stretches by. */
constexpr double pixel_aspect = 8.0 / 7.0;

constexpr int width = static_cast<int>(qnes::Ppu::frame_width);
constexpr int height = static_cast<int>(qnes::Ppu::frame_height);

/* The volume steps of the Machine menu, in percent. */
constexpr int volumes[] = {100, 75, 50, 25};
constexpr int volume_count = static_cast<int>(sizeof volumes / sizeof volumes[0]);

/* The keyboard's controller bindings: the Keypad is built from this, and so is the help text. */
struct Control {
    int key;
    std::uint8_t button;
    const char* key_name;
    const char* button_name;
};

const Control controls[] = {
    {WXK_RIGHT, button::right, "Right arrow", "Right"},
    {WXK_LEFT, button::left, "Left arrow", "Left"},
    {WXK_DOWN, button::down, "Down arrow", "Down"},
    {WXK_UP, button::up, "Up arrow", "Up"},
    {WXK_RETURN, button::start, "Return", "Start"},
    {WXK_NUMPAD_ENTER, button::start, "Keypad Enter", "Start"},
    {WXK_BACK, button::select, "Backspace", "Select"},
    {'Z', button::b, "Z", "B"},
    {'X', button::a, "X", "A"}};

std::vector<Keypad::Binding> bindings() {
    std::vector<Keypad::Binding> result;

    for (const Control& control : controls) {
        result.push_back({control.key, control.button});
    }
    return result;
}

wxString help_text() {
    wxString text = "Controller 1 (keyboard)\n\n";

    for (const Control& control : controls) {
        text += wxString::Format("  %-14s %s\n", control.key_name, control.button_name);
    }
    text +=
        "\nShortcuts (Cmd on a Mac, Ctrl elsewhere)\n\n"
        "  Cmd+O          Open a ROM (or drop a .nes file on the window)\n"
        "  Cmd+W          Close the ROM\n"
        "  Cmd+P          Pause or resume\n"
        "  Cmd+R          Reset the console\n"
        "  F5 / F7        Save / load the game's state in the current slot\n"
        "  F12            Save a screenshot (PNG, in Pictures/qnes)\n"
        "  F6             Next state slot (Machine > State slot picks one)\n"
        "  Cmd+M          Mute or unmute\n"
        "  Cmd+1 .. 4     Window size, 1x to 4x\n"
#ifdef __WXOSX__
        "  Ctrl+Cmd+F     Full screen (Esc leaves it)\n"
#else
        "  F11            Full screen (Esc leaves it)\n"
#endif
        "  Cmd+Q          Quit\n"
        "  F1             This help\n"
        "\nNotes\n\n"
        "  A game with battery RAM keeps it in a .sav file beside the ROM,\n"
        "  saved when you open another ROM, quit, and every minute.\n"
        "  A saved state is a .stateN file beside the ROM, N the slot, 1 to 10.\n"
        "  Boards: mappers 0, 1, 2, 3, 4, 7 and 66.\n";
    return text;
}

/* What the board is called, for the status bar. */
const char* board_name(int mapper) {
    switch (mapper) {
    case 0:
        return "NROM";
    case 1:
        return "MMC1";
    case 2:
        return "UxROM";
    case 3:
        return "CNROM";
    case 4:
        return "MMC3";
    case 7:
        return "AxROM";
    case 66:
        return "GxROM";
    default:
        return "?";
    }
}

/* How the picture is laid out in the window. */
struct ViewOptions {
    bool fit = false;     // as large as the window allows, not just in whole multiples
    bool aspect = false;  // the width stretched to the television's 8:7 pixels
    bool smooth = false;  // filtered when scaled, not nearest-neighbor
};

/* Draws the RGB bytes it is given, centered, or a few lines of text while there is no game. */
class Screen : public wxPanel {
public:
    explicit Screen(wxWindow* parent) : wxPanel(parent), rgb_(width * height * 3, 0) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &Screen::on_paint, this);
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) { SetFocus(); });
        Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
            Refresh();
            event.Skip();
        });
    }

    /* Takes the frame as 0x00RRGGBB pixels. */
    void show(const std::vector<std::uint32_t>& pixels) {
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            rgb_[i * 3] = static_cast<unsigned char>(pixels[i] >> 16);
            rgb_[i * 3 + 1] = static_cast<unsigned char>(pixels[i] >> 8);
            rgb_[i * 3 + 2] = static_cast<unsigned char>(pixels[i]);
        }
        hint_.clear();
        Refresh(false);
    }

    /* Black with these lines of text, the first as a title; for when there is no game. */
    void show_hint(std::vector<wxString> lines) {
        std::fill(rgb_.begin(), rgb_.end(), 0);
        hint_ = std::move(lines);
        Refresh(false);
    }

    /* On-screen messages, drawn over the picture while the window is full screen, where the status
     * bar is not. */
    void set_overlay(bool overlay) {
        if (overlay != overlay_) {
            overlay_ = overlay;
            Refresh(false);
        }
    }

    void set_toast(const wxString& text) {
        toast_ = text;
        Refresh(false);
    }

    void set_paused_badge(bool paused) {
        paused_badge_ = paused;
        Refresh(false);
    }

    void set_options(const ViewOptions& options) {
        options_ = options;
        Refresh(false);
    }

    /* The picture as the console made it, whatever the window's scale. */
    wxImage snapshot() const {
        wxImage image(width, height);

        std::copy(rgb_.begin(), rgb_.end(), image.GetData());
        return image;
    }

    /* The client size that shows the picture at this whole multiple. */
    static wxSize size_for(int scale, const ViewOptions& options) {
        const double stretch = options.aspect ? pixel_aspect : 1.0;

        return wxSize(static_cast<int>(std::lround(width * scale * stretch)), height * scale);
    }

private:
    void on_paint(wxPaintEvent&) {
        wxPaintDC dc(this);
        const wxSize area = GetClientSize();

        dc.SetBackground(*wxBLACK_BRUSH);
        dc.Clear();
        if (!hint_.empty()) {
            draw_hint(dc, area);
            return;
        }
        const double stretch = options_.aspect ? pixel_aspect : 1.0;
        const double natural_width = width * stretch;
        wxSize size;

        if (options_.fit) {
            const double scale = std::min(area.x / natural_width, area.y / double(height));

            size = wxSize(std::max(1, static_cast<int>(std::lround(natural_width * scale))),
                          std::max(1, static_cast<int>(std::lround(height * scale))));
        } else {
            const int scale =
                std::max(1, std::min(static_cast<int>(area.x / natural_width), area.y / height));

            size = size_for(scale, options_);
        }
        wxImage image(width, height, rgb_.data(), true);  // static: it points into rgb_

        dc.DrawBitmap(wxBitmap(image.Scale(size.x, size.y,
                                           options_.smooth ? wxIMAGE_QUALITY_BILINEAR
                                                           : wxIMAGE_QUALITY_NEAREST)),
                      (area.x - size.x) / 2, (area.y - size.y) / 2);
        if (overlay_) {
            wxGCDC overlay(dc);  // for the translucent boxes

            overlay.SetFont(GetFont().Scaled(1.5F));
            if (!toast_.empty()) {
                draw_label(overlay, toast_, area, false);
            }
            if (paused_badge_) {
                draw_label(overlay, "Paused", area, true);
            }
        }
    }

    /* Text in a dark translucent box, at the window's bottom left or, as the badge, top right. */
    static void draw_label(wxDC& dc, const wxString& text, const wxSize& area, bool badge) {
        constexpr int margin = 24;
        constexpr int pad_x = 14;
        constexpr int pad_y = 8;
        const wxSize extent = dc.GetTextExtent(text);
        const wxSize box(extent.x + 2 * pad_x, extent.y + 2 * pad_y);
        const wxPoint at(badge ? area.x - box.x - margin : margin,
                         badge ? margin : area.y - box.y - margin);

        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(wxColour(0, 0, 0, 170)));
        dc.DrawRoundedRectangle(at, box, 8);
        dc.SetTextForeground(*wxWHITE);
        dc.DrawText(text, at.x + pad_x, at.y + pad_y);
    }

    void draw_hint(wxDC& dc, const wxSize& area) {
        const wxFont body = GetFont();
        const wxFont title = body.Scaled(2.2F).Bold();
        int total = 0;
        std::vector<int> heights;

        for (std::size_t i = 0; i < hint_.size(); ++i) {
            dc.SetFont(i == 0 ? title : body);
            const wxSize extent = dc.GetTextExtent(hint_[i].empty() ? wxString("M") : hint_[i]);

            heights.push_back(extent.y + (i == 0 ? 12 : 4));
            total += heights.back();
        }
        int y = (area.y - total) / 2;

        for (std::size_t i = 0; i < hint_.size(); ++i) {
            dc.SetFont(i == 0 ? title : body);
            dc.SetTextForeground(i == 0 ? wxColour(240, 240, 240) : wxColour(170, 170, 170));
            const wxSize extent = dc.GetTextExtent(hint_[i]);

            dc.DrawText(hint_[i], (area.x - extent.x) / 2, y);
            y += heights[i];
        }
    }

    std::vector<unsigned char> rgb_;
    std::vector<wxString> hint_;
    wxString toast_;
    bool overlay_ = false;
    bool paused_badge_ = false;
    ViewOptions options_;
};

/* Hands the files dropped on a window to a function; true if it took one. */
class FileDrop : public wxFileDropTarget {
public:
    explicit FileDrop(std::function<bool(const wxArrayString&)> take) : take_(std::move(take)) {}

    bool OnDropFiles(wxCoord, wxCoord, const wxArrayString& names) override { return take_(names); }

private:
    std::function<bool(const wxArrayString&)> take_;
};

}  // namespace

class Frame : public wxFrame {
public:
    Frame()
        : wxFrame(nullptr, wxID_ANY, "qnes"),
          screen_(new Screen(this)),
          timer_(this),
          keypad_(bindings()),
          history_(recent_roms) {
        wxConfigBase* config = wxConfigBase::Get();

        options_.fit = config->ReadBool("/View/Fit", false);
        options_.aspect = config->ReadBool("/View/Aspect", false);
        options_.smooth = config->ReadBool("/View/Smooth", false);
        scale_ = std::clamp(static_cast<int>(config->ReadLong("/View/Scale", initial_scale)), 1,
                            max_scale);
        volume_ = std::clamp(static_cast<int>(config->ReadLong("/Sound/Volume", 0)), 0,
                             volume_count - 1);
        muted_ = config->ReadBool("/Sound/Muted", false);
        pause_in_background_ = config->ReadBool("/Machine/PauseInBackground", false);
        resume_ = config->ReadBool("/Machine/Resume", true);
        slot_ = std::clamp(static_cast<int>(config->ReadLong("/State/Slot", 0)), 0,
                           state_slots - 1);

        auto* file = new wxMenu;
        auto* recent = new wxMenu;

        file->Append(wxID_OPEN, "&Open ROM...\tCtrl+O");
        file->AppendSubMenu(recent, "Open &Recent");
        file->Append(id_close, "&Close ROM\tCtrl+W");
        file->Append(id_screenshot, "Save &Screenshot\tF12");
        file->AppendSeparator();
        file->Append(wxID_EXIT);
        config->SetPath("/Recent");
        history_.Load(*config);
        config->SetPath("/");
        history_.UseMenu(recent);
        history_.AddFilesToMenu();

        auto* machine = new wxMenu;

        pause_item_ = machine->AppendCheckItem(id_pause, "&Pause\tCtrl+P");
        machine->Append(id_reset, "&Reset\tCtrl+R");
        resume_item_ = machine->AppendCheckItem(id_resume, "Resume where you left &off");
        resume_item_->Check(resume_);
        background_item_ = machine->AppendCheckItem(id_background, "Pause in the &background");
        background_item_->Check(pause_in_background_);
        machine->AppendSeparator();
        save_item_ = machine->Append(id_save_state, "&Save state\tF5");
        load_item_ = machine->Append(id_load_state, "&Load state\tF7");
        slot_menu_ = new wxMenu;
        for (int i = 0; i < state_slots; ++i) {
            slot_menu_->AppendRadioItem(id_slot_1 + i, slot_label(i));
        }
        slot_menu_->Check(id_slot_1 + slot_, true);
        slot_menu_->AppendSeparator();
        slot_menu_->Append(id_next_slot, "&Next slot\tF6");
        machine->AppendSubMenu(slot_menu_, "State s&lot");
        machine->AppendSeparator();
        mute_item_ = machine->AppendCheckItem(id_mute, "&Mute\tCtrl+M");
        mute_item_->Check(muted_);
        auto* volume = new wxMenu;

        for (int i = 0; i < volume_count; ++i) {
            volume->AppendRadioItem(id_volume_1 + i, wxString::Format("%d%%", volumes[i]));
        }
        volume->Check(id_volume_1 + volume_, true);
        machine->AppendSubMenu(volume, "&Volume");

        auto* view = new wxMenu;

        for (int scale = 1; scale <= max_scale; ++scale) {
            view->AppendRadioItem(id_scale_1 + scale - 1,
                                  wxString::Format("%dx\tCtrl+%d", scale, scale));
        }
        view->Check(id_scale_1 + scale_ - 1, true);
        view->AppendSeparator();
        fit_item_ = view->AppendCheckItem(id_fit, "&Fit to window");
        aspect_item_ = view->AppendCheckItem(id_aspect, "Correct pixel &aspect (8:7)");
        smooth_item_ = view->AppendCheckItem(id_smooth, "S&mooth scaling");
        fit_item_->Check(options_.fit);
        aspect_item_->Check(options_.aspect);
        smooth_item_->Check(options_.smooth);
        view->AppendSeparator();
#ifdef __WXOSX__
        fullscreen_item_ = view->AppendCheckItem(id_fullscreen, "&Full screen\tRawCtrl+Ctrl+F");
#else
        fullscreen_item_ = view->AppendCheckItem(id_fullscreen, "&Full screen\tF11");
#endif
        auto* help = new wxMenu;

        help->Append(id_controls, "&Controls\tF1");
        help->Append(wxID_ABOUT, "&About qnes");  // a Mac moves it to the application menu
        auto* bar = new wxMenuBar;

        bar->Append(file, "&File");
        bar->Append(machine, "&Machine");
        bar->Append(view, "&View");
        bar->Append(help, "&Help");
        SetMenuBar(bar);

        CreateStatusBar(3);
        const int widths[] = {-1, 80, 90};

        SetStatusWidths(3, widths);

        Bind(wxEVT_MENU, [this](wxCommandEvent&) { choose_rom(); }, wxID_OPEN);
        Bind(wxEVT_MENU,
             [this](wxCommandEvent& event) { open_recent(event.GetId() - wxID_FILE1); }, wxID_FILE1,
             wxID_FILE9);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { close_rom(); }, id_close);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { screenshot(); }, id_screenshot);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_help(); }, id_controls);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_about(); }, wxID_ABOUT);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event) {
            save_resume();
            save_battery();
            save_settings();
            event.Skip();
        });
        Bind(wxEVT_MENU,
             [this](wxCommandEvent&) {
                 auto_paused_ = false;  // the user has taken over
                 set_paused(pause_item_->IsChecked());
             },
             id_pause);
        Bind(wxEVT_MENU,
             [this](wxCommandEvent&) { pause_in_background_ = background_item_->IsChecked(); },
             id_background);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { resume_ = resume_item_->IsChecked(); },
             id_resume);
        Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& event) {
            follow_activation(event.GetActive());
            event.Skip();
        });
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { reset(); }, id_reset);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { save_state(); }, id_save_state);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { load_state(); }, id_load_state);
        Bind(wxEVT_MENU, [this](wxCommandEvent& event) { set_slot(event.GetId() - id_slot_1); },
             id_slot_1, id_slot_1 + state_slots - 1);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { set_slot((slot_ + 1) % state_slots); },
             id_next_slot);
        Bind(wxEVT_MENU_OPEN, [this](wxMenuEvent& event) {
            update_slot_labels();
            event.Skip();
        });
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { set_muted(mute_item_->IsChecked()); }, id_mute);
        Bind(wxEVT_MENU,
             [this](wxCommandEvent& event) { set_volume(event.GetId() - id_volume_1); },
             id_volume_1, id_volume_1 + volume_count - 1);
        Bind(wxEVT_MENU,
             [this](wxCommandEvent& event) { set_scale(event.GetId() - id_scale_1 + 1); },
             id_scale_1, id_scale_1 + max_scale - 1);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { change_view(); }, id_fit, id_smooth);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { toggle_fullscreen(); }, id_fullscreen);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
            run();
            update_status();
        });
        screen_->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event) {
            if (event.GetKeyCode() == WXK_ESCAPE && IsFullScreen()) {
                toggle_fullscreen();
            } else if (!keypad_.key_down(event.GetKeyCode())) {
                event.Skip();  // not ours: menu shortcuts and the system get it
            }
        });
        screen_->Bind(wxEVT_KEY_UP, [this](wxKeyEvent& event) {
            if (!keypad_.key_up(event.GetKeyCode())) {
                event.Skip();
            }
        });
        /* A key released while the window is not looking never reports it: let go of everything. */
        screen_->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
            keypad_.release_all();
            event.Skip();
        });
        SetDropTarget(new FileDrop([this](const wxArrayString& names) { return drop(names); }));
        screen_->set_options(options_);
        SetClientSize(Screen::size_for(scale_, options_));
        SetMinClientSize(wxSize(width, height));
        show_welcome();
        update_state_field();
        screen_->SetFocus();
        timer_.Start(timer_milliseconds);
    }

    /* Loads the ROM and starts it; false, with the reason shown, if it is not one this runs. */
    bool open(const wxString& path) {
        wxFile file(path);

        if (!file.IsOpened()) {
            return fail("Cannot read " + path);
        }
        std::vector<std::uint8_t> image(static_cast<std::size_t>(file.Length()));

        if (file.Read(image.data(), image.size()) != static_cast<ssize_t>(image.size())) {
            return fail("Cannot read " + path);
        }
        qnes::Cartridge cart;
        const wxString name = wxFileName(path).GetFullName();

        switch (qnes::parse_ines(image, cart)) {
        case qnes::InesError::ok:
            break;
        case qnes::InesError::nes2:
            return fail(name + " has an NES 2.0 header, which qnes does not read yet.");
        case qnes::InesError::no_prg:
            return fail(name + " declares no program ROM.");
        case qnes::InesError::truncated:
            return fail(name + " is shorter than its header says; the file may be damaged.");
        default:
            return fail(name + " is not an iNES ROM (it has no NES header).");
        }
        const int mapper = cart.mapper;
        auto board = qnes::make_mapper(std::move(cart));

        if (!board) {
            return fail(wxString::Format(
                "%s uses mapper %d, or a size of one, that qnes does not run yet.\n\n"
                "It runs mappers 0, 1, 2, 3, 4, 7 and 66.",
                name, mapper));
        }
        save_resume();  // of the game being left
        save_battery();
        console_ = std::make_unique<qnes::Console>(std::move(board));
        console_->bus().apu().set_sample_rate(AudioOutput::sample_rate);
        load_battery(wxFileName(path));
        frames_done_ = 0;
        clock_.Start(0);
        if (paused_) {
            clock_.Pause();
        }
        rom_ = wxFileName(path);
        rom_.MakeAbsolute();
        update_slot_labels();
        idle_text_ = wxString::Format("%s - %s (mapper %d)", name, board_name(mapper), mapper);
        SetTitle("qnes - " + name);
        wxFileName absolute(path);

        absolute.MakeAbsolute();
        history_.AddFileToHistory(absolute.GetFullPath());
        fps_frames_ = 0;
        fps_clock_.Start(0);
        screen_->show(blank());
        update_state_field();
        say(resume() ? "Resumed where you left off (Machine > Reset starts over)"
                     : "Loaded " + name);
        return true;
    }

private:
    void choose_rom() {
        wxFileDialog dialog(this, "Open a ROM", "", "", "NES ROMs (*.nes)|*.nes|All files|*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);

        if (dialog.ShowModal() == wxID_OK) {
            (void)open(dialog.GetPath());
        }
    }

    void open_recent(int index) {
        const wxString path = history_.GetHistoryFile(static_cast<std::size_t>(index));

        if (!wxFile::Exists(path)) {
            history_.RemoveFileFromHistory(static_cast<std::size_t>(index));
            (void)fail(path + " is not there any more.");
        } else {
            (void)open(path);
        }
    }

    /* The first .nes file of those dropped, or any file if none is named so. */
    bool drop(const wxArrayString& names) {
        for (const wxString& name : names) {
            if (name.Lower().EndsWith(".nes")) {
                return open(name);
            }
        }
        return !names.empty() && open(names[0]);
    }

    void close_rom() {
        if (!console_) {
            return;
        }
        save_resume();
        save_battery();
        console_.reset();
        save_path_.clear();
        rom_.Clear();
        update_slot_labels();
        idle_text_.clear();
        SetTitle("qnes");
        show_welcome();
        update_state_field();
        say("ROM closed");
    }

    /* The picture at its own 256 x 240, as a PNG named for the game and the time, in the
     * Pictures folder's qnes folder. */
    void screenshot() {
        if (!console_) {
            say("No game to take a screenshot of");
            return;
        }
        wxFileName path(wxStandardPaths::Get().GetUserDir(wxStandardPaths::Dir_Pictures), "");

        path.AppendDir("qnes");
        path.SetFullName(rom_.GetName() + wxDateTime::Now().Format("-%Y%m%d-%H%M%S") + ".png");
        if (path.Mkdir(wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL) &&
            screen_->snapshot().SaveFile(path.GetFullPath(), wxBITMAP_TYPE_PNG)) {
            say("Screenshot saved: " + path.GetFullName());
        } else {
            say("Could not save a screenshot in " + path.GetPath());
        }
    }

    void reset() {
        if (console_) {
            console_->reset();
            say("Reset");
        }
    }

    /* The battery RAM lives beside the ROM, as game.sav. A file of the wrong size is left alone
     * and the game starts with empty RAM. */
    void load_battery(wxFileName rom) {
        rom.SetExt("sav");
        save_path_ = rom.GetFullPath();
        if (!wxFile::Exists(save_path_)) {  // opening a missing file would pop up an error
            return;
        }
        wxFile file(save_path_);

        if (!file.IsOpened()) {
            return;
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file.Length()));

        if (file.Read(bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size())) {
            (void)console_->load_ram(bytes);
        }
    }

    /* Written to a temporary file and renamed, so that a crash leaves the old save whole. */
    bool write_atomically(const wxString& path, const std::vector<std::uint8_t>& bytes) {
        const wxString temporary = path + ".tmp";
        wxFile file(temporary, wxFile::write);

        return file.IsOpened() && file.Write(bytes.data(), bytes.size()) == bytes.size() &&
               file.Close() && wxRenameFile(temporary, path, true);
    }

    void save_battery() {
        const std::vector<std::uint8_t> bytes = console_ ? console_->save_ram()
                                                         : std::vector<std::uint8_t>();

        if (!bytes.empty()) {
            (void)write_atomically(save_path_, bytes);
        }
    }

    /* The file of a slot beside the ROM: game.state1 to game.state10. */
    wxString state_path(int slot) const {
        wxFileName path = rom_;

        path.SetExt(wxString::Format("state%d", slot + 1));
        return path.GetFullPath();
    }

    /* "Slot 3 - 24 Dec 14:02", or "Slot 3 - empty", for the menu. */
    wxString slot_label(int slot) const {
        wxString label = wxString::Format("Slot %d", slot + 1);

        if (!rom_.IsOk() || !wxFile::Exists(state_path(slot))) {
            return label + " - empty";
        }
        const wxDateTime saved = wxFileName(state_path(slot)).GetModificationTime();

        return label + " - " + saved.Format("%d %b %H:%M");
    }

    void update_slot_labels() {
        for (int i = 0; i < state_slots; ++i) {
            slot_menu_->SetLabel(id_slot_1 + i, slot_label(i));
        }
        save_item_->SetItemLabel(wxString::Format("&Save state (slot %d)\tF5", slot_ + 1));
        load_item_->SetItemLabel(wxString::Format("&Load state (slot %d)\tF7", slot_ + 1));
    }

    void set_slot(int slot) {
        slot_ = slot;
        slot_menu_->Check(id_slot_1 + slot, true);
        update_slot_labels();
        say(wxString::Format("State slot %d: ", slot + 1) +
            (console_ && wxFile::Exists(state_path(slot)) ? "in use" : "empty"));
        screen_->SetFocus();
    }

    static bool read_all(const wxString& path, std::vector<std::uint8_t>& bytes) {
        wxFile file(path);

        if (!file.IsOpened()) {
            return false;
        }
        bytes.resize(static_cast<std::size_t>(file.Length()));
        return file.Read(bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size());
    }

    /* Where the game was left, game.resume beside the ROM: written when the game is left (quit,
     * Close ROM, another ROM) and read when the ROM is opened again. */
    wxString resume_path() const {
        wxFileName path = rom_;

        path.SetExt("resume");
        return path.GetFullPath();
    }

    void save_resume() {
        if (console_ && resume_) {
            (void)write_atomically(resume_path(), console_->save_state());
        }
    }

    /* True if the game was put back where it was left; a state that does not fit (the ROM was
     * replaced, the file damaged) leaves the game at power-on. */
    bool resume() {
        std::vector<std::uint8_t> bytes;

        if (!resume_ || !wxFile::Exists(resume_path()) || !read_all(resume_path(), bytes) ||
            !console_->load_state(bytes)) {
            return false;
        }
        show_frame();
        return true;
    }

    void save_state() {
        if (!console_) {
            say("No ROM to save a state of");
        } else if (write_atomically(state_path(slot_), console_->save_state())) {
            say(wxString::Format("State saved to slot %d", slot_ + 1));
        } else {
            say("Could not write " + wxFileName(state_path(slot_)).GetFullName());
        }
    }

    void load_state() {
        if (!console_) {
            say("No ROM to load a state into");
            return;
        }
        const wxString path = state_path(slot_);

        if (!wxFile::Exists(path)) {
            say(wxString::Format("Slot %d is empty (F5 saves to it)", slot_ + 1));
            return;
        }
        std::vector<std::uint8_t> bytes;

        if (!read_all(path, bytes)) {
            say("Could not read " + wxFileName(path).GetFullName());
        } else if (console_->load_state(bytes)) {
            show_frame();
            say(wxString::Format("State loaded from slot %d", slot_ + 1));
        } else {
            say("The state file is damaged or belongs to another game or version");
        }
    }

    /* wxAboutBox is the system's own About panel on a Mac. */
    void show_about() {
        wxAboutDialogInfo info;
        const std::string_view version = qnes::version();

        info.SetName("qnes");
        info.SetVersion(wxString::FromUTF8(version.data(), version.size()));
        info.SetDescription("A NES emulator, with an NMOS 6502 core written in C.");
        wxAboutBox(info, this);
    }

    void show_help() {
        wxDialog dialog(this, wxID_ANY, "qnes - Controls");
        auto* text = new wxTextCtrl(&dialog, wxID_ANY, help_text(), wxDefaultPosition,
                                    wxSize(560, 480), wxTE_MULTILINE | wxTE_READONLY);
        auto* sizer = new wxBoxSizer(wxVERTICAL);

        text->SetFont(wxFont(wxFontInfo(13).Family(wxFONTFAMILY_TELETYPE)));
        sizer->Add(text, wxSizerFlags(1).Expand().Border(wxALL, 10));
        sizer->Add(dialog.CreateStdDialogButtonSizer(wxOK),
                   wxSizerFlags().Expand().Border(wxALL, 10));
        dialog.SetSizerAndFit(sizer);
        dialog.ShowModal();
        screen_->SetFocus();
    }

    bool fail(const wxString& message) {
        wxMessageBox(message, "qnes", wxOK | wxICON_ERROR, this);
        return false;
    }

    void show_welcome() {
        screen_->show_hint({"qnes", "", "Open a ROM from the File menu,",
                            "or drop a .nes file on this window.", "",
                            "F1 lists the controls and shortcuts."});
    }

    static std::vector<std::uint32_t> blank() {
        return std::vector<std::uint32_t>(qnes::Ppu::frame_width * qnes::Ppu::frame_height, 0);
    }

    void set_paused(bool paused) {
        paused_ = paused;
        if (paused) {
            clock_.Pause();
        } else {
            clock_.Resume();
            fps_frames_ = 0;
            fps_clock_.Start(0);
        }
        pause_item_->Check(paused);
        screen_->set_paused_badge(paused);
        update_state_field();
        say(paused ? "Paused" : "Resumed");
    }

    /* With "Pause in the background" on, leaving the window pauses a running game and coming back
     * resumes it, but never undoes a pause the user made. */
    void follow_activation(bool active) {
        if (!active && pause_in_background_ && console_ && !paused_) {
            auto_paused_ = true;
            set_paused(true);
        } else if (active && auto_paused_) {
            auto_paused_ = false;
            set_paused(false);
        }
    }

    void set_muted(bool muted) {
        muted_ = muted;
        mute_item_->Check(muted);
        say(muted ? "Sound off" : "Sound on");
    }

    void set_volume(int index) {
        volume_ = index;
        say(wxString::Format("Volume %d%%", volumes[index]));
    }

    void set_scale(int scale) {
        if (!IsFullScreen()) {
            scale_ = scale;
            SetClientSize(Screen::size_for(scale, options_));
        }
        screen_->SetFocus();
    }

    /* The Fit, aspect and smooth items say what they are now; the window follows the aspect. */
    void change_view() {
        options_.fit = fit_item_->IsChecked();
        options_.aspect = aspect_item_->IsChecked();
        options_.smooth = smooth_item_->IsChecked();
        screen_->set_options(options_);
        if (!IsFullScreen() && !options_.fit) {
            SetClientSize(Screen::size_for(scale_, options_));
        }
        screen_->SetFocus();
    }

    void toggle_fullscreen() {
        ShowFullScreen(!IsFullScreen());
        fullscreen_item_->Check(IsFullScreen());
        screen_->set_overlay(IsFullScreen());
        screen_->SetFocus();
    }

    /* A line in the status bar's first field, for a few seconds. */
    void say(const wxString& message) {
        SetStatusText(message, 0);
        screen_->set_toast(message);
        message_until_ = ui_clock_.Time() + message_milliseconds;
    }

    void update_state_field() {
        SetStatusText(!console_ ? "No ROM" : paused_ ? "Paused" : "Running", 1);
        if (!console_ || paused_) {
            SetStatusText("", 2);
        }
        if (message_until_ == 0) {
            SetStatusText(console_ ? idle_text_ : wxString("No ROM loaded"), 0);
        }
    }

    /* Once a timer tick: lets a message go, and every second shows the frame rate. */
    void update_status() {
        const long now = ui_clock_.Time();

        if (message_until_ != 0 && now >= message_until_) {
            message_until_ = 0;
            screen_->set_toast("");
            update_state_field();
        }
        fullscreen_item_->Check(IsFullScreen());  // the system's own button can change it too
        screen_->set_overlay(IsFullScreen());
        if (console_ && !paused_ && fps_clock_.Time() >= 1000) {
            SetStatusText(wxString::Format("%.1f fps", fps_frames_ * 1000.0 /
                                                           static_cast<double>(fps_clock_.Time())),
                          2);
            fps_frames_ = 0;
            fps_clock_.Start(0);
        }
    }

    void show_frame() {
        std::vector<std::uint32_t> pixels(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

        console_->ppu().copy_rgb(pixels.data());
        screen_->show(pixels);
    }

    /* Runs the frames the clock says are due, and draws the last. The keys held now are the
     * controller's buttons for them. */
    void run() {
        if (!console_ || paused_) {
            return;
        }
        console_->controller(0).set_buttons(keypad_.sample());
        const double due = static_cast<double>(clock_.Time()) * frames_per_second / 1000.0;
        int count = 0;

        while (static_cast<double>(frames_done_) + 1 <= due) {
            console_->run_frame();
            ++frames_done_;
            if (++count == max_frames_per_tick) {
                frames_done_ = static_cast<std::uint64_t>(due);  // give up the frames not run
                break;
            }
        }
        std::vector<float> samples = console_->bus().apu().take_samples();
        const float gain = muted_ ? 0.0F : static_cast<float>(volumes[volume_]) / 100.0F;

        for (float& sample : samples) {
            sample *= gain;
        }
        audio_.push(samples);
        fps_frames_ += count;
        frames_since_save_ += static_cast<unsigned>(count);
        if (frames_since_save_ >= save_every_frames) {
            frames_since_save_ = 0;
            save_battery();
        }
        if (count != 0) {
            show_frame();
        }
    }

    void save_settings() {
        wxConfigBase* config = wxConfigBase::Get();

        config->Write("/View/Fit", options_.fit);
        config->Write("/View/Aspect", options_.aspect);
        config->Write("/View/Smooth", options_.smooth);
        config->Write("/View/Scale", static_cast<long>(scale_));
        config->Write("/Sound/Volume", static_cast<long>(volume_));
        config->Write("/Sound/Muted", muted_);
        config->Write("/Machine/PauseInBackground", pause_in_background_);
        config->Write("/Machine/Resume", resume_);
        config->Write("/State/Slot", static_cast<long>(slot_));
        config->SetPath("/Recent");
        history_.Save(*config);
        config->SetPath("/");
        config->Flush();
    }

    enum : int {
        id_pause = wxID_HIGHEST + 1,
        id_reset,
        id_resume,
        id_background,
        id_controls,
        id_close,
        id_screenshot,
        id_save_state,
        id_load_state,
        id_mute,
        id_fit,
        id_aspect,
        id_smooth,
        id_fullscreen,
        id_volume_1,
        id_scale_1 = id_volume_1 + volume_count,
        id_slot_1 = id_scale_1 + max_scale,
        id_next_slot = id_slot_1 + state_slots
    };

    Screen* screen_;
    wxTimer timer_;
    Keypad keypad_;
    wxFileHistory history_;
    wxMenuItem* pause_item_ = nullptr;
    wxMenuItem* resume_item_ = nullptr;
    wxMenuItem* background_item_ = nullptr;
    wxMenuItem* save_item_ = nullptr;
    wxMenuItem* load_item_ = nullptr;
    wxMenu* slot_menu_ = nullptr;
    int slot_ = 0;  // 0 to state_slots - 1; shown as 1 to 10
    wxMenuItem* mute_item_ = nullptr;
    wxMenuItem* fit_item_ = nullptr;
    wxMenuItem* aspect_item_ = nullptr;
    wxMenuItem* smooth_item_ = nullptr;
    wxMenuItem* fullscreen_item_ = nullptr;
    ViewOptions options_;
    int scale_ = initial_scale;
    int volume_ = 0;  // an index into volumes
    bool muted_ = false;
    bool paused_ = false;
    bool resume_ = true;  // game.resume is written when a game is left and read when it is opened
    bool pause_in_background_ = false;
    bool auto_paused_ = false;  // paused by leaving the window, so coming back resumes
    wxStopWatch clock_;
    wxStopWatch ui_clock_;  // for how long a status message stays
    wxStopWatch fps_clock_;
    long message_until_ = 0;  // ui_clock_ time at which the message goes, or 0 for none
    int fps_frames_ = 0;
    AudioOutput audio_;
    std::unique_ptr<qnes::Console> console_;
    std::uint64_t frames_done_ = 0;
    wxString save_path_;
    wxFileName rom_;  // the open ROM, absolute; not ok when there is none
    wxString idle_text_;  // what the status bar says when it has no message
    unsigned frames_since_save_ = 0;
    static constexpr unsigned save_every_frames = 3600;  // a minute
};

class App : public wxApp {
public:
    bool OnInit() override {
        SetAppName("qnes");  // not the capitalized executable name the menus would show
        SetAppDisplayName("qnes");
        wxInitAllImageHandlers();  // for the PNG of a screenshot
        auto* frame = new Frame;

        frame->Show();
        if (argc > 1) {
            (void)frame->open(argv[1]);  // a ROM on the command line
        }
        return true;
    }
};

}  // namespace qnes

wxIMPLEMENT_APP(qnes::App);
