/*
 * The window frontend: File > Open a ROM (or drop one on the window) and the picture is drawn,
 * scaled by a whole number or fitted to the window, with the console run at its region's frame rate
 * from a timer, and its sound played through miniaudio (audio.h). The core knows nothing of
 * wxWidgets or miniaudio; this gives it a ROM and takes its frame buffer and samples.
 */
#include <console.h>
#include <controller.h>
#include <debugger.h>
#include <ines.h>
#include <mapper.h>
#include <qnes.h>

#include <wx/aboutdlg.h>
#include <wx/config.h>
#include <wx/dnd.h>
#include <wx/filehistory.h>
#include <wx/dcgraph.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/wx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

#include "audio.h"
#include "debug_pane.h"
#include "dialogs.h"
#include "keypad.h"
#include "save_files.h"
#include "status_strip.h"
#include "toolbar_icons.h"

namespace qnes {

namespace {

/* The NTSC frame rate, 1789773 * 3 dots over 89,341.5 dots a frame on average, and the PAL one, the
 * wiki's Cycle reference chart (1,662,607 CPU cycles a second over 33,247.5 a frame). */
constexpr double ntsc_frames_per_second = 60.0988;
constexpr double pal_frames_per_second = 50.0070;
constexpr int timer_milliseconds = 8;  // finer than a frame, so the pacing follows the clock
constexpr int max_frames_per_tick = 4;  // without sound: when behind, drop frames rather than spiral
/* With a sound device the emulation keeps this many samples (50 ms) queued, more than the 1600 the
 * device waits for before it starts, and runs a frame whenever fewer are. */
constexpr unsigned audio_lead_samples = 2400;
constexpr std::size_t trace_lines = 2000;  // the debugger's trace keeps this many instructions
constexpr int initial_scale = 3;
constexpr int max_scale = 4;
constexpr int recent_roms = 8;

/* How often the Memory tab is redrawn while the game runs. */
constexpr long memory_refresh_milliseconds = 200;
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
    {WXK_UP, button::up, "Up arrow", "Up"},
    {WXK_DOWN, button::down, "Down arrow", "Down"},
    {WXK_LEFT, button::left, "Left arrow", "Left"},
    {WXK_RIGHT, button::right, "Right arrow", "Right"},
    {'X', button::a, "X", "A"},
    {'Z', button::b, "Z", "B"},
    {WXK_BACK, button::select, "Backspace", "Select"},
    {WXK_RETURN, button::start, "Return", "Start"},
    {WXK_NUMPAD_ENTER, button::start, "Keypad Enter", "Start"}};

std::vector<Keypad::Binding> bindings() {
    std::vector<Keypad::Binding> result;

    for (const Control& control : controls) {
        result.push_back({control.key, control.button});
    }
    return result;
}

/* The controller for the Controls dialog: a row for each button, its keys joined. */
KeyGroup controller_group() {
    KeyGroup group{"Controller 1 (keyboard)", {}};

    for (const Control& control : controls) {
        if (!group.rows.empty() && group.rows.back().keys == control.button_name) {
            group.rows.back().what += wxString(" or ") + control.key_name;
        } else {
            group.rows.push_back({control.button_name, control.key_name});
        }
    }
    return group;
}

/* A shortcut with the platform's modifier: the command key on a Mac, Ctrl elsewhere. */
wxString with_modifier(const char* key) {
#ifdef __WXOSX__
    return wxString::FromUTF8("\xE2\x8C\x98") + key;
#else
    return wxString("Ctrl+") + key;
#endif
}

std::vector<KeyGroup> shortcut_groups() {
    return {
        {"Game",
         {{with_modifier("O"), "Open a ROM (or drop a .nes file on the window)"},
          {with_modifier("W"), "Close the ROM"},
          {with_modifier("P"), "Pause or resume"},
          {with_modifier("R"), "Reset the console"},
          {with_modifier("M"), "Mute or unmute"},
          {with_modifier("D"), "Debugger (F8 run or pause, F10 step, F11 step frame)"}}},
        {"State and pictures",
         {{"F5 / F7", "Save / load the state in the current slot"},
          {"F6", "Next state slot"},
          {"F12", "Save a screenshot (PNG, in Pictures/qnes)"}}},
        {"Window",
         {{with_modifier("1") + " .. " + with_modifier("4"), "Size, 1x to 4x"},
#ifdef __WXOSX__
          {wxString::FromUTF8("\xE2\x8C\x83\xE2\x8C\x98") + "F", "Full screen (Esc leaves it)"},
#else
          {"F11", "Full screen (Esc leaves it)"},
#endif
          {"F1", "This help"},
          {with_modifier("Q"), "Quit"}}}};
}

wxString notes_text() {
    return "A game with battery RAM keeps it in a .sav file beside the ROM, saved when you open "
           "another ROM, quit, and every minute. A saved state is a .stateN file beside the ROM, "
           "N the slot, 1 to 10.\n\nBoards: mappers " +
           qnes::supported_mappers() + ".";
}

/* Paths cross between wxWidgets' strings and std::filesystem's as UTF-8, so a name that is not
 * ASCII survives. */
std::filesystem::path to_path(const wxString& text) {
    return std::filesystem::u8path(text.utf8_str().data());
}

wxString to_wx(const std::filesystem::path& path) {
    const std::string text = path.u8string();

    return wxString::FromUTF8(text.data(), text.size());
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
          strip_(new StatusStrip(this)),
          timer_(this),
          keypad_(bindings()),
          history_(recent_roms) {
        load_settings();
        build_menus();
        build_toolbar();
        bind_events();
        auto* layout = new wxBoxSizer(wxVERTICAL);

        layout->Add(screen_, 1, wxEXPAND);
        layout->Add(strip_, 0, wxEXPAND);
        SetSizer(layout);
        screen_->set_options(options_);
        fit_picture(Screen::size_for(scale_, options_));
        SetMinClientSize(wxSize(width, height + StatusStrip::height));
        show_welcome();
        update_state_field();
        screen_->SetFocus();
        timer_.Start(timer_milliseconds);
    }

    /* Loads the ROM and starts it; false, with the reason shown, if it is not one this runs. */
    bool open(const wxString& path) {
        std::vector<std::uint8_t> image;

        if (!SaveFiles::read(to_path(path), image)) {
            return fail("Cannot read " + path);
        }
        qnes::Cartridge cart;
        const wxString name = wxFileName(path).GetFullName();

        switch (qnes::parse_ines(image, cart)) {
        case qnes::InesError::ok:
            break;
        case qnes::InesError::no_prg:
            return fail(name + " declares no program ROM.");
        case qnes::InesError::truncated:
            return fail(name + " is shorter than its header says; the file may be damaged.");
        default:
            return fail(name + " is not an iNES ROM (it has no NES header).");
        }
        /* Machine > Region: automatic is what the header says, which is nothing for iNES. */
        const std::optional<qnes::Region> region =
            region_choice_ == region_auto ? qnes::region_of(cart.timing)
                                          : std::optional<qnes::Region>(region_choice_ == region_pal
                                                                            ? qnes::Region::pal
                                                                            : qnes::Region::ntsc);

        if (!region) {
            return fail(name + " has Dendy timing, which qnes does not run.\n\n"
                               "Choose NTSC or PAL in Machine > Region to run it as one of those.");
        }
        const int mapper = cart.mapper;
        auto board = qnes::make_mapper(std::move(cart));

        if (!board) {
            return fail(wxString::Format(
                "%s uses mapper %d, or a size of one, that qnes does not run yet.\n\n"
                "It runs mappers %s.",
                name, mapper, qnes::supported_mappers()));
        }
        save_resume();  // of the game being left
        save_battery();
        detach_debugger();  // it must go before the console it is attached to
        trace_.clear();
        console_ = std::make_unique<qnes::Console>(std::move(board), *region);
        frames_per_second_ =
            *region == qnes::Region::pal ? pal_frames_per_second : ntsc_frames_per_second;
        console_->bus().apu().set_sample_rate(AudioOutput::sample_rate);
        saves_.set_rom(std::filesystem::absolute(to_path(path)).lexically_normal());
        symbols_.clear();
        {
            auto labels = saves_.rom();

            labels.replace_extension(".mlb");  // as Mesen finds it: the ROM's name, beside it
            if (std::filesystem::exists(labels)) {
                load_labels(to_wx(labels), false);
            }
        }
        load_battery();
        frames_done_ = 0;
        clock_.Start(0);
        if (paused_) {
            clock_.Pause();
        }
        update_slot_labels();
        strip_->set_game(name, wxString::Format("%s (mapper %d) \u00B7 %s",
                                                qnes::board_name(static_cast<unsigned>(mapper)),
                                                mapper,
                                                *region == qnes::Region::pal ? "PAL" : "NTSC"));
        SetTitle("qnes - " + name);
        history_.AddFileToHistory(to_wx(saves_.rom()));
        rom_dir_ = wxFileName(to_wx(saves_.rom())).GetPath();
        rebuild_recent();
        restart_measurements();
        attach_debugger();
        refresh_debugger();  // the pane shows this game, not the last
        screen_->show(blank());
        update_state_field();
        say(resume() ? "Resumed where you left off (Machine > Reset starts over)"
                     : "Loaded " + name);
        return true;
    }

private:
    /* What the last run left in the configuration: the view, the sound, the Machine menu's options
     * and the state slot. */
    void load_settings() {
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
        show_toolbar_ = config->ReadBool("/View/Toolbar", true);
        rom_dir_ = config->Read("/Rom/Dir", "");
        resume_ = config->ReadBool("/Machine/Resume", true);
        slot_ = std::clamp(static_cast<int>(config->ReadLong("/State/Slot", 0)), 0,
                           state_slots - 1);
        region_choice_ = std::clamp(static_cast<int>(config->ReadLong("/Machine/Region", region_auto)),
                                    static_cast<int>(region_auto), static_cast<int>(region_pal));
    }

    void build_menus() {
        auto* file = new wxMenu;
        recent_menu_ = new wxMenu;

        file->Append(wxID_OPEN, "&Open ROM...\tCtrl+O");
        file->AppendSubMenu(recent_menu_, "Open &Recent");
        file->Append(id_close, "&Close ROM\tCtrl+W");
        file->Append(id_screenshot, "Save &Screenshot\tF12");
        file->AppendSeparator();
        file->Append(wxID_EXIT);
        wxConfigBase* config = wxConfigBase::Get();

        config->SetPath("/Recent");
        history_.Load(*config);
        config->SetPath("/");
        rebuild_recent();

        auto* machine = new wxMenu;

        pause_item_ = machine->AppendCheckItem(id_pause, "&Pause\tCtrl+P");
        machine->Append(id_reset, "&Reset\tCtrl+R");
        background_item_ = machine->AppendCheckItem(id_background, "Pause in the &background");
        background_item_->Check(pause_in_background_);
        auto* region = new wxMenu;

        region->AppendRadioItem(id_region_1 + region_auto, "&Automatic (the ROM's header)");
        region->AppendRadioItem(id_region_1 + region_ntsc, "&NTSC");
        region->AppendRadioItem(id_region_1 + region_pal, "&PAL");
        region->Check(id_region_1 + region_choice_, true);
        machine->AppendSeparator();
        machine->AppendSubMenu(region, "R&egion");
        machine->AppendSeparator();
        machine->Append(id_debugger, "&Debugger\tCtrl+D");

        auto* state = new wxMenu;

        save_item_ = state->Append(id_save_state, "&Save state\tF5");
        load_item_ = state->Append(id_load_state, "&Load state\tF7");
        state->AppendSeparator();
        slot_menu_ = new wxMenu;
        for (int i = 0; i < state_slots; ++i) {
            slot_menu_->AppendRadioItem(id_slot_1 + i, slot_label(i));
        }
        slot_menu_->Check(id_slot_1 + slot_, true);
        slot_menu_->AppendSeparator();
        slot_menu_->Append(id_next_slot, "&Next slot\tF6");
        state->AppendSubMenu(slot_menu_, "State s&lot");
        state->AppendSeparator();
        resume_item_ = state->AppendCheckItem(id_resume, "Resume where you left &off");
        resume_item_->Check(resume_);

        auto* sound = new wxMenu;

        mute_item_ = sound->AppendCheckItem(id_mute, "&Mute\tCtrl+M");
        mute_item_->Check(muted_);
        sound->AppendSeparator();
        for (int i = 0; i < volume_count; ++i) {  // the volumes are in the menu, not a submenu
            sound->AppendRadioItem(id_volume_1 + i, wxString::Format("Volume %d%%", volumes[i]));
        }
        sound->Check(id_volume_1 + volume_, true);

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
        toolbar_item_ = view->AppendCheckItem(id_toolbar, "&Toolbar");
        toolbar_item_->Check(show_toolbar_);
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
        bar->Append(state, "S&tate");
        bar->Append(sound, "&Sound");
        bar->Append(view, "&View");
        bar->Append(help, "&Help");
        SetMenuBar(bar);

    }

    /* Icon-only buttons for what is done most, in the order of the menus; the tooltips say what each
     * is and its key. They send the menus' own ids, so the menus' handlers serve them. */
    void build_toolbar() {
        wxToolBar* bar = CreateToolBar(wxTB_HORIZONTAL | wxTB_FLAT);

        bar->SetToolBitmapSize(wxSize(24, 24));
        auto add = [this, bar](int id, Icon icon, const char* tip) {
            bar->AddTool(id, "", icon_for(icon), tip);
        };

        add(wxID_OPEN, Icon::open, "Open a ROM (Ctrl+O)");
        bar->AddSeparator();
        add(id_pause, Icon::pause, "Pause (Ctrl+P)");
        add(id_reset, Icon::reset, "Reset (Ctrl+R)");
        bar->AddSeparator();
        add(id_save_state, Icon::save, "Save state (F5)");
        add(id_load_state, Icon::load, "Load state (F7)");
        bar->AddSeparator();
        add(id_mute, Icon::sound, "Mute (Ctrl+M)");
        add(id_screenshot, Icon::screenshot, "Save a screenshot (F12)");
        add(id_debugger, Icon::debugger, "Debugger (Ctrl+D)");
        bar->Realize();
        bar->Show(show_toolbar_);
        update_toolbar();
    }

    wxBitmap icon_for(Icon icon) const {
        return qnes::make_icon(icon, GetContentScaleFactor(),
                               wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
    }

    /* The buttons that follow the game's state: Pause shows Play while paused and Mute shows a
     * crossed speaker while muted, and those that need a game are dimmed without one. */
    void update_toolbar() {
        wxToolBar* bar = GetToolBar();

        if (bar == nullptr) {
            return;
        }
        const bool game = console_ != nullptr;

        bar->SetToolNormalBitmap(id_pause, icon_for(paused_ ? Icon::play : Icon::pause));
        bar->SetToolShortHelp(id_pause, paused_ ? "Resume (Ctrl+P)" : "Pause (Ctrl+P)");
        bar->SetToolNormalBitmap(id_mute, icon_for(muted_ ? Icon::muted : Icon::sound));
        bar->SetToolShortHelp(id_mute, muted_ ? "Unmute (Ctrl+M)" : "Mute (Ctrl+M)");
        for (const int id : {id_pause, id_reset, id_save_state, id_load_state, id_screenshot}) {
            bar->EnableTool(id, game);
        }
    }

    void show_toolbar(bool show) {
        show_toolbar_ = show;
        GetToolBar()->Show(show);
        SendSizeEvent();
        screen_->SetFocus();
    }

    void bind_events() {
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_toolbar(toolbar_item_->IsChecked()); },
             id_toolbar);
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
                 set_paused(!paused_);  // the toolbar's button does not toggle the menu's item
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
        /* A region is a different console, so the open game starts over in it. */
        Bind(wxEVT_MENU,
             [this](wxCommandEvent& event) {
                 region_choice_ = event.GetId() - id_region_1;
                 if (console_) {
                     (void)open(to_wx(saves_.rom()));
                 }
             },
             id_region_1, id_region_1 + region_pal);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { toggle_debugger(); }, id_debugger);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { reset(); }, id_reset);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { save_state(); }, id_save_state);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { load_state(); }, id_load_state);
        Bind(wxEVT_MENU, [this](wxCommandEvent& event) { set_slot(event.GetId() - id_slot_1); },
             id_slot_1, id_slot_1 + state_slots - 1);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { set_slot((slot_ + 1) % state_slots); },
             id_next_slot);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { clear_recent(); }, id_clear_recent);
        Bind(wxEVT_MENU_OPEN, [this](wxMenuEvent& event) {
            update_slot_labels();
            if (event.GetMenu() != nullptr && event.GetMenu()->FindItem(wxID_OPEN) != nullptr) {
                rebuild_recent();  // the File menu: a file may have gone since it was last shown
            }
            event.Skip();
        });
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { set_muted(!muted_); }, id_mute);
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
    }

    /* The Open dialog starts where the last ROM was (or, with none yet, where the newest in the
     * recent list is), and offers .nes in either case. */
    void choose_rom() {
        wxString start = rom_dir_;

        if ((start.empty() || !wxDirExists(start)) && history_.GetCount() > 0) {
            start = wxFileName(history_.GetHistoryFile(0)).GetPath();
        }
        wxFileDialog dialog(this, "Open a ROM", wxDirExists(start) ? start : wxString(), "",
                            "NES ROMs (*.nes;*.NES)|*.nes;*.NES|All files|*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);

        if (dialog.ShowModal() == wxID_OK) {
            (void)open(dialog.GetPath());
        }
    }

    void open_recent(int index) {
        const wxString path = history_.GetHistoryFile(static_cast<std::size_t>(index));

        if (!SaveFiles::exists(to_path(path))) {  // it went between the menu's showing and the click
            history_.RemoveFileFromHistory(static_cast<std::size_t>(index));
            rebuild_recent();
            (void)fail(path + " is not there any more.");
        } else {
            (void)open(path);
        }
    }

    /* The Open Recent menu: the newest first, each by its file name (with its folder when another
     * entry has the same name), a file that has gone dimmed and not clickable, and Clear Menu. The
     * ids are wxID_FILE1 on, which `open_recent` takes the history index from. */
    void rebuild_recent() {
        while (recent_menu_->GetMenuItemCount() > 0) {
            recent_menu_->Destroy(recent_menu_->FindItemByPosition(0));
        }
        const std::size_t count = history_.GetCount();

        for (std::size_t i = 0; i < count; ++i) {
            const wxString path = history_.GetHistoryFile(i);
            const wxFileName file(path);
            bool shared = false;

            for (std::size_t j = 0; j < count; ++j) {
                shared = shared || (j != i && wxFileName(history_.GetHistoryFile(j)).GetFullName() ==
                                                  file.GetFullName());
            }
            wxString label = wxControl::EscapeMnemonics(file.GetFullName());

            if (shared) {
                const wxArrayString& dirs = file.GetDirs();

                label += "  \u2014  " +
                         wxControl::EscapeMnemonics(dirs.empty() ? file.GetPath() : dirs.Last());
            }
            const bool there = SaveFiles::exists(to_path(path));

            recent_menu_->Append(wxID_FILE1 + static_cast<int>(i), there ? label : label + " (missing)")
                ->Enable(there);
        }
        if (count == 0) {
            recent_menu_->Append(wxID_ANY, "No recent ROMs")->Enable(false);
        }
        recent_menu_->AppendSeparator();
        recent_menu_->Append(id_clear_recent, "Clear Menu")->Enable(count > 0);
    }

    void clear_recent() {
        while (history_.GetCount() > 0) {
            history_.RemoveFileFromHistory(0);
        }
        rebuild_recent();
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
        detach_debugger();
        console_.reset();
        refresh_debugger();
        saves_.clear();
        update_slot_labels();
        strip_->set_game("", "");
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
        path.SetFullName(to_wx(saves_.rom_stem()) + wxDateTime::Now().Format("-%Y%m%d-%H%M%S") +
                         ".png");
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
    void load_battery() {
        std::vector<std::uint8_t> bytes;

        if (SaveFiles::read(saves_.battery(), bytes)) {
            (void)console_->load_ram(bytes);
        }
    }

    void save_battery() {
        const std::vector<std::uint8_t> bytes = console_ ? console_->save_ram()
                                                         : std::vector<std::uint8_t>();

        if (!bytes.empty()) {
            (void)SaveFiles::write_atomically(saves_.battery(), bytes);
        }
    }

    /* "Slot 3 - 24 Dec 14:02", or "Slot 3 - empty", for the menu. */
    wxString slot_label(int slot) const {
        wxString label = wxString::Format("Slot %d", slot + 1);

        if (!saves_.has_rom() || !SaveFiles::exists(saves_.state(slot))) {
            return label + " - empty";
        }
        const wxDateTime saved = wxFileName(to_wx(saves_.state(slot))).GetModificationTime();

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
            (console_ && SaveFiles::exists(saves_.state(slot)) ? "in use" : "empty"));
        screen_->SetFocus();
    }

    /* Where the game was left, game.resume beside the ROM: written when the game is left (quit,
     * Close ROM, another ROM) and read when the ROM is opened again. */
    void save_resume() {
        if (console_ && resume_) {
            (void)SaveFiles::write_atomically(saves_.resume(), console_->save_state());
        }
    }

    /* True if the game was put back where it was left; a state that does not fit (the ROM was
     * replaced, the file damaged) leaves the game at power-on. */
    bool resume() {
        std::vector<std::uint8_t> bytes;

        if (!resume_ || !SaveFiles::read(saves_.resume(), bytes) || !console_->load_state(bytes)) {
            return false;
        }
        show_frame();
        return true;
    }

    void save_state() {
        if (!console_) {
            say("No ROM to save a state of");
        } else if (SaveFiles::write_atomically(saves_.state(slot_), console_->save_state())) {
            say(wxString::Format("State saved to slot %d", slot_ + 1));
        } else {
            say("Could not write " + to_wx(saves_.state(slot_).filename()));
        }
    }

    void load_state() {
        if (!console_) {
            say("No ROM to load a state into");
            return;
        }
        const std::filesystem::path path = saves_.state(slot_);

        if (!SaveFiles::exists(path)) {
            say(wxString::Format("Slot %d is empty (F5 saves to it)", slot_ + 1));
            return;
        }
        std::vector<std::uint8_t> bytes;

        if (!SaveFiles::read(path, bytes)) {
            say("Could not read " + to_wx(path.filename()));
        } else if (console_->load_state(bytes)) {
            show_frame();
            say(wxString::Format("State loaded from slot %d", slot_ + 1));
        } else {
            say("The state file is damaged or belongs to another game or version");
        }
    }

    void show_about() {
        const std::string_view version_view = qnes::version();
        const wxString version = wxString::FromUTF8(version_view.data(), version_view.size());
        const std::vector<std::pair<wxString, wxString>> facts = {
            {"CPU", "NMOS 6502 as the Ricoh 2A03 (the mos65xx library, in C)"},
            {"Video", "NTSC and PAL, 256x240, cycle by cycle"},
            {"Boards", "Mappers " + qnes::supported_mappers()},
            {"Sound", "miniaudio"},
            {"Window", wxVERSION_STRING}};
        wxString text = "qnes " + version + "\n";

        for (const auto& fact : facts) {
            text += fact.first + ": " + fact.second + "\n";
        }
        qnes::show_about(this, version, text, facts, "MIT License");
        screen_->SetFocus();
    }

    void show_help() {
        qnes::show_controls(this, controller_group(), shortcut_groups(), notes_text());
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
            if (debugger_) {
                debugger_->resume();  // a stop that is still standing would end every frame
            }
            clock_.Resume();
            restart_measurements();
        }
        pause_item_->Check(paused);
        screen_->set_paused_badge(paused);
        update_state_field();
        refresh_debugger();  // so that the pane's status and Pause button follow, whoever paused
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
        update_toolbar();
        say(muted ? "Sound off" : "Sound on");
    }

    void set_volume(int index) {
        volume_ = index;
        say(wxString::Format("Volume %d%%", volumes[index]));
    }

    void set_scale(int scale) {
        if (!IsFullScreen()) {
            scale_ = scale;
            fit_picture(Screen::size_for(scale, options_));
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
            fit_picture(Screen::size_for(scale_, options_));
        }
        screen_->SetFocus();
    }

    /* The client size that leaves the picture this size above the status strip. */
    void fit_picture(const wxSize& picture) {
        SetClientSize(picture.x, picture.y + (strip_->IsShown() ? StatusStrip::height : 0));
    }

    void toggle_fullscreen() {
        const bool entering = !IsFullScreen();

        strip_->Show(!entering);  // the on-screen messages take its place
        ShowFullScreen(entering);
        Layout();
        fullscreen_item_->Check(IsFullScreen());
        screen_->set_overlay(IsFullScreen());
        screen_->SetFocus();
    }

    /* A line in the status strip, in place of the game's name, for a few seconds. */
    void say(const wxString& message) {
        strip_->set_message(message);
        screen_->set_toast(message);
        message_until_ = ui_clock_.Time() + message_milliseconds;
    }

    /* What the game is doing, for the strip: red when the debugger stopped it. */
    void update_state_field() {
        const bool stopped =
            debugger_ && debugger_->stop().reason != qnes::StopInfo::Reason::none;

        strip_->set_state(!console_ ? StatusStrip::State::none
                          : !paused_ ? StatusStrip::State::running
                          : stopped  ? StatusStrip::State::stopped
                                     : StatusStrip::State::paused);
        if (!console_ || paused_) {
            strip_->set_fps(-1);
        }
        update_sound();
        update_toolbar();
    }

    /* Once a timer tick: lets a message go, and every second shows the frame rate. */
    void update_status() {
        const long now = ui_clock_.Time();

        if (message_until_ != 0 && now >= message_until_) {
            message_until_ = 0;
            screen_->set_toast("");
            strip_->set_message("");
        }
        if (console_ && !paused_ && pane_ && now >= memory_refresh_at_) {
            memory_refresh_at_ = now + memory_refresh_milliseconds;  // the Memory tab, while it runs
            pane_->refresh_memory(debug_peek(), console_->cpu_cycles());
            pane_->refresh_graphics(debug_graphics());
        }
        fullscreen_item_->Check(IsFullScreen());  // the system's own button can change it too
        screen_->set_overlay(IsFullScreen());
        if (console_ && !paused_ && fps_clock_.Time() >= 1000) {
            strip_->set_fps(fps_frames_ * 1000.0 / static_cast<double>(fps_clock_.Time()));
            update_sound();
            fps_frames_ = 0;
            fps_clock_.Start(0);
        }
    }

    /* The frame rate and the audio's counts are taken from here on: at a ROM's start and when the
     * game goes on after a pause, which would otherwise show as a gap in the sound. */
    void restart_measurements() {
        fps_frames_ = 0;
        fps_clock_.Start(0);
        audio_underruns_base_ = audio_.underruns();
        audio_dropped_base_ = audio_.dropped_samples();
    }

    /* How the sound has run since then: the times the device ran dry (a gap) and the samples that
     * did not fit (lost), which the emulation running behind or ahead of the device makes. */
    void update_sound() {
        if (!audio_.ok()) {
            strip_->set_sound(StatusStrip::Sound::none, "");
            return;
        }
        const unsigned gaps = audio_.underruns() - audio_underruns_base_;
        const unsigned lost = audio_.dropped_samples() - audio_dropped_base_;

        if (gaps == 0 && lost == 0) {
            strip_->set_sound(StatusStrip::Sound::ok, "");
        } else {
            strip_->set_sound(StatusStrip::Sound::trouble,
                              wxString::Format("Sound: %u %s, %u lost", gaps, gaps == 1 ? "gap" : "gaps", lost));
        }
    }

    void show_frame() {
        std::vector<std::uint32_t> pixels(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

        console_->ppu().copy_rgb(pixels.data());
        screen_->show(pixels);
    }

    /* Runs the frames that are due, and draws the last. With a sound device a frame is due while
     * fewer than `audio_lead_samples` are queued (at most one a tick), so the device's clock sets the
     * speed and the two cannot drift apart; without one, the stopwatch says (`frames_per_second_`). The keys held
     * now are the controller's buttons for them. */
    void run() {
        if (!console_ || paused_) {
            return;
        }
        console_->controller(0).set_buttons(keypad_.sample());
        const double due = static_cast<double>(clock_.Time()) * frames_per_second_ / 1000.0;
        const float gain = muted_ ? 0.0F : static_cast<float>(volumes[volume_]) / 100.0F;
        /* One frame a tick with sound, so each emulated frame is drawn: a tick the timer made late
         * would otherwise run two and draw the second, and the ring's three frames of lead carry the
         * next tick's catching up. */
        const int frames_per_tick = audio_.ok() ? 1 : max_frames_per_tick;
        int count = 0;
        bool stopped = false;  // by the debugger

        while (audio_.ok() ? audio_.queued() < audio_lead_samples
                           : static_cast<double>(frames_done_) + 1 <= due) {
            console_->run_frame();
            ++frames_done_;
            std::vector<float> samples = console_->bus().apu().take_samples();

            for (float& sample : samples) {
                sample *= gain;
            }
            audio_.push(samples);
            if (debugger_ && debugger_->stop().reason != qnes::StopInfo::Reason::none) {
                ++count;
                stopped = true;
                break;
            }
            if (++count == frames_per_tick) {
                if (!audio_.ok()) {
                    frames_done_ = static_cast<std::uint64_t>(due);  // give up the frames not run
                }
                break;
            }
        }
        fps_frames_ += count;
        frames_since_save_ += static_cast<unsigned>(count);
        if (frames_since_save_ >= save_every_frames) {
            frames_since_save_ = 0;
            save_battery();
        }
        if (count != 0) {
            show_frame();
        }
        if (stopped) {
            set_paused(true);
            refresh_debugger();  // its status says why; set_paused's message is overwritten
            say(stop_text());
        }
    }

    /* The debugger: the window is made when first asked for, and a `qnes::Debugger` is attached to
     * the console only while it is showing, so a game pays for it only then. The breakpoints are
     * kept here, so they outlast a console and a closed window. */
    void toggle_debugger() {
        if (pane_ && pane_->IsShown()) {
            pane_->Close();
            return;
        }
        if (!pane_) {
            pane_ = new DebugPane(this, debug_actions());
        }
        pane_->Show();
        attach_debugger();
        refresh_debugger();
    }

    DebugPane::Actions debug_actions() {
        DebugPane::Actions actions;

        actions.pause = [this] {
            if (console_ && !paused_) {
                set_paused(true);
            }
            refresh_debugger();
        };
        actions.resume = [this] {
            if (console_ && paused_) {
                set_paused(false);  // which lets go of a stop
            }
            refresh_debugger();
        };
        actions.step = [this] { debug_step(false); };
        actions.step_frame = [this] { debug_step(true); };
        actions.add_breakpoint = [this](std::uint16_t address) {
            if (std::find(breakpoints_.begin(), breakpoints_.end(), address) == breakpoints_.end()) {
                breakpoints_.push_back(address);
            }
            if (debugger_) {
                debugger_->add_breakpoint(address);
            }
            refresh_debugger();
        };
        actions.remove_breakpoint = [this](std::uint16_t address) {
            breakpoints_.erase(std::remove(breakpoints_.begin(), breakpoints_.end(), address),
                               breakpoints_.end());
            if (debugger_) {
                debugger_->remove_breakpoint(address);
            }
            refresh_debugger();
        };
        actions.toggle_breakpoint = [this, add = actions.add_breakpoint,
                                     remove = actions.remove_breakpoint](std::uint16_t address) {
            const bool set =
                std::find(breakpoints_.begin(), breakpoints_.end(), address) != breakpoints_.end();

            (set ? remove : add)(address);
        };
        actions.add_watchpoint = [this](const qnes::Watchpoint& watch) {
            if (!same_watch_in(watch)) {
                watchpoints_.push_back(watch);
                if (debugger_) {
                    debugger_->add_watchpoint(watch);
                }
            }
            refresh_debugger();
        };
        actions.remove_watchpoint = [this](const qnes::Watchpoint& watch) {
            const auto found = std::find_if(
                watchpoints_.begin(), watchpoints_.end(), [&watch](const qnes::Watchpoint& other) {
                    return other.first == watch.first && other.last == watch.last &&
                           other.kind == watch.kind;
                });

            if (found != watchpoints_.end()) {
                watchpoints_.erase(found);
            }
            if (debugger_) {
                debugger_->remove_watchpoint(watch);
            }
            refresh_debugger();
        };
        actions.poke = [this](qnes::MemorySpace space, std::uint16_t address, std::uint8_t value) {
            if (!console_ || !qnes::memory_editable(space, address)) {
                return false;
            }
            switch (space) {
            case qnes::MemorySpace::cpu:
                return console_->bus().poke(address, value);
            case qnes::MemorySpace::nametables:
                console_->ppu().poke_nametable(address, value);
                return true;
            case qnes::MemorySpace::oam:
                break;
            }
            console_->ppu().poke_oam(static_cast<std::uint8_t>(address), value);
            return true;
        };
        actions.record_trace = [this](bool on) {
            tracing_ = on;
            trace_.clear();
            install_trace();
            refresh_debugger();
        };
        actions.load_labels = [this](const wxString& path) { load_labels(path, true); };
        actions.closed = [this] { detach_debugger(); };
        return actions;
    }

    /* The trace is recorded from the debugger's per-cycle hook while the box is ticked and the pane
     * shows; it is kept in the frame, so closing the pane does not lose it. */
    void install_trace() {
        if (!debugger_) {
            return;
        }
        debugger_->set_trace(tracing_ ? qnes::Debugger::Trace([this](const qnes::CycleEvent& event) {
                                 trace_.record(*console_, event);
                             })
                                      : qnes::Debugger::Trace());
    }

    bool same_watch_in(const qnes::Watchpoint& watch) const {
        return std::any_of(watchpoints_.begin(), watchpoints_.end(),
                           [&watch](const qnes::Watchpoint& other) {
                               return other.first == watch.first && other.last == watch.last &&
                                      other.kind == watch.kind;
                           });
    }

    void attach_debugger() {
        detach_debugger();
        if (console_ && pane_ && pane_->IsShown()) {
            debugger_ = std::make_unique<qnes::Debugger>(*console_);
            for (const std::uint16_t address : breakpoints_) {
                debugger_->add_breakpoint(address);
            }
            for (const qnes::Watchpoint& watch : watchpoints_) {
                debugger_->add_watchpoint(watch);
            }
            install_trace();
        }
    }

    /* The console keeps a stop request after its debugger goes, and would run no frame. */
    void detach_debugger() {
        debugger_.reset();
        if (console_) {
            console_->clear_stop();
        }
    }

    /* Why the debugger stopped the console, for the status bar and the window. */
    wxString stop_text() const {
        if (!debugger_ || !console_) {
            return "Paused";
        }
        const qnes::StopInfo& stop = debugger_->stop();

        switch (stop.reason) {
        case qnes::StopInfo::Reason::breakpoint:
            return wxString::Format("Stopped at the breakpoint $%04X", stop.address);
        case qnes::StopInfo::Reason::watchpoint:
            return wxString::Format(stop.access.write ? "Stopped: wrote $%02X to $%04X (Step finishes the instruction)"
                                                      : "Stopped: read $%02X from $%04X (Step finishes the instruction)",
                                    stop.access.value, stop.address);
        default:
            break;
        }
        if (!paused_) {
            return "Running";
        }
        return qnes::between_instructions(*console_)
                   ? wxString("Paused")
                   : wxString("Paused mid-instruction (PC is not an instruction start; Step finishes it)");
    }

    /* A byte of the CPU's memory, the nametables or sprite memory with no side effect, for the
     * Memory tab; it reads nothing once the console has gone. */
    std::function<std::uint8_t(qnes::MemorySpace, std::uint16_t)> debug_peek() {
        return [this](qnes::MemorySpace space, std::uint16_t address) -> std::uint8_t {
            if (!console_) {
                return 0;
            }
            switch (space) {
            case qnes::MemorySpace::cpu:
                return console_->bus().peek(address);
            case qnes::MemorySpace::nametables:
                return console_->ppu().peek_nametable(address);
            case qnes::MemorySpace::oam:
                break;
            }
            return console_->ppu().oam()[address & 0xFF];
        };
    }

    /* The pattern tables and the palette for the Graphics tab, with no side effect. */
    qnes::GraphicsPeek debug_graphics() {
        return {[this](std::uint16_t address) -> std::uint8_t {
                    return console_ ? console_->ppu().peek_pattern(address) : 0;
                },
                [this](unsigned index) -> std::uint8_t {
                    return console_ ? console_->ppu().peek_palette(index) : 0;
                },
                [this](std::uint16_t address) -> std::uint8_t {
                    return console_ ? console_->ppu().peek_nametable(address) : 0;
                },
                [this](unsigned index) -> std::uint8_t {
                    return console_ ? console_->ppu().oam()[index & 0xFF] : 0;
                },
                [this]() {
                    qnes::PpuState state;

                    if (console_) {
                        state.ctrl = console_->ppu().ctrl();
                        state.t = console_->ppu().t();
                        state.fine_x = console_->ppu().fine_x();
                        state.mirroring = console_->mirroring();
                    }
                    return state;
                }};
    }

    /* Adds the labels of a Mesen label file to `symbols_`, which a game's loading empties. A file that
     * cannot be read is said, not dropped. `say_result` is off for the quiet load beside a ROM, which
     * speaks only if it found labels and leaves the pane to the load that is running. */
    void load_labels(const wxString& path, bool say_result) {
        std::ifstream file(to_path(path), std::ios::binary);

        if (!file) {
            say("Could not read " + path);
            return;
        }
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const qnes::SymbolsLoaded loaded = symbols_.load_mlb(text);

        if (say_result || loaded.kept != 0) {
            say(wxString::Format("Labels: %zu loaded, %zu left out (ROM, save and work RAM offsets, or not a label)",
                                 loaded.kept, loaded.skipped));
        }
        if (say_result) {
            refresh_debugger();
        }
    }

    void refresh_debugger() {
        update_state_field();  // a stop by the debugger shows in the strip
        if (!pane_ || !pane_->IsShown()) {
            return;
        }
        qnes::DebugState state;

        state.breakpoints = breakpoints_;
        state.watchpoints = watchpoints_;
        state.trace = &trace_;
        if (!console_) {
            state.status = "No ROM";
        } else {
            state.has_game = true;
            state.running = !paused_;
            state.status = paused_ ? stop_text() : wxString("Running: Pause to look at it");
            state.cpu = qnes::cpu_snapshot(*console_);
            state.pc = console_->cpu().registers().pc;
            state.lines = qnes::disassemble(console_->bus(), state.pc, 24);
            state.peek = debug_peek();
            state.graphics = debug_graphics();
        }
        state.symbols = &symbols_;
        pane_->show_state(state);
    }

    /* One instruction or one frame, with the game paused (this pauses it): the samples it makes
     * are dropped, and a stop is cleared first so the step runs. */
    void debug_step(bool whole_frame) {
        if (!console_ || !debugger_) {
            return;
        }
        if (console_->cpu().jammed()) {
            say("The CPU is jammed: only Reset helps");
            return;
        }
        if (!paused_) {
            set_paused(true);
        }
        debugger_->resume();
        console_->controller(0).set_buttons(keypad_.sample());
        if (whole_frame) {
            console_->run_frame();
        } else {
            (void)console_->step_instruction();
        }
        (void)console_->bus().apu().take_samples();
        show_frame();
        refresh_debugger();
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
        config->Write("/View/Toolbar", show_toolbar_);
        config->Write("/Rom/Dir", rom_dir_);
        config->Write("/Machine/Resume", resume_);
        config->Write("/State/Slot", static_cast<long>(slot_));
        config->Write("/Machine/Region", static_cast<long>(region_choice_));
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
        id_next_slot = id_slot_1 + state_slots,
        id_debugger,
        id_toolbar,
        id_clear_recent,
        id_region_1
    };

    /* The Machine > Region choices: the ids above are id_region_1 plus these. */
    enum : int { region_auto, region_ntsc, region_pal };

    Screen* screen_;
    StatusStrip* strip_;
    wxTimer timer_;
    Keypad keypad_;
    wxFileHistory history_;
    wxMenu* recent_menu_ = nullptr;
    wxString rom_dir_;  // where the Open dialog starts: the folder of the last ROM opened
    wxMenuItem* pause_item_ = nullptr;
    wxMenuItem* resume_item_ = nullptr;
    wxMenuItem* background_item_ = nullptr;
    wxMenuItem* save_item_ = nullptr;
    wxMenuItem* load_item_ = nullptr;
    wxMenu* slot_menu_ = nullptr;
    int slot_ = 0;  // 0 to state_slots - 1; shown as 1 to 10
    wxMenuItem* mute_item_ = nullptr;
    wxMenuItem* toolbar_item_ = nullptr;
    bool show_toolbar_ = true;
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
    long memory_refresh_at_ = 0;  // ui_clock_ time of the next live refresh of the Memory tab
    long message_until_ = 0;  // ui_clock_ time at which the message goes, or 0 for none
    int fps_frames_ = 0;
    unsigned audio_underruns_base_ = 0;  // the counters as restart_measurements found them
    unsigned audio_dropped_base_ = 0;
    AudioOutput audio_;
    std::unique_ptr<qnes::Console> console_;
    std::unique_ptr<qnes::Debugger> debugger_;  // after console_: it goes first
    DebugPane* pane_ = nullptr;                // a child of this window
    std::vector<std::uint16_t> breakpoints_;
    qnes::SymbolTable symbols_;  // names for addresses, from the label files of this game
    std::vector<qnes::Watchpoint> watchpoints_;
    qnes::TraceLog trace_{trace_lines};
    bool tracing_ = false;  // the pane's "Record trace" box
    std::uint64_t frames_done_ = 0;
    int region_choice_ = region_auto;  // Machine > Region; kept between runs
    double frames_per_second_ = ntsc_frames_per_second;  // of the open console's region
    SaveFiles saves_;  // the files beside the open ROM, which it names; none without a ROM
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
