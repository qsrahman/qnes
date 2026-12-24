/*
 * The window frontend: File > Open a ROM and the picture is drawn, scaled by a whole number with
 * nearest-neighbor, with the console run at the NTSC frame rate from a timer, and its sound played
 * through miniaudio (audio.h). The core knows nothing of wxWidgets or miniaudio; this gives it a
 * ROM and takes its frame buffer and samples.
 */
#include <console.h>
#include <controller.h>
#include <ines.h>
#include <mapper.h>
#include <qnes.h>

#include <wx/aboutdlg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/wx.h>

#include <algorithm>
#include <cstdint>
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

constexpr int width = static_cast<int>(qnes::Ppu::frame_width);
constexpr int height = static_cast<int>(qnes::Ppu::frame_height);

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
        "  Cmd+O          Open a ROM\n"
        "  Cmd+P          Pause or resume\n"
        "  Cmd+R          Reset the console\n"
        "  Cmd+1 .. 4     Window size, 1x to 4x\n"
        "  Cmd+Q          Quit\n"
        "  F1             This help\n"
        "\nNotes\n\n"
        "  A game with battery RAM keeps it in a .sav file beside the ROM,\n"
        "  saved when you open another ROM, quit, and every minute.\n"
        "  Boards: mappers 0, 1, 2, 3, 4 and 7. There is no sound yet.\n";
    return text;
}

/* Draws the RGB bytes it is given, as large as fits in whole multiples, centered. */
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
        Refresh(false);
    }

private:
    void on_paint(wxPaintEvent&) {
        wxPaintDC dc(this);
        const wxSize area = GetClientSize();
        const int scale = std::max(1, std::min(area.x / width, area.y / height));
        wxImage image(width, height, rgb_.data(), true);  // static: it points into rgb_

        dc.SetBackground(*wxBLACK_BRUSH);
        dc.Clear();
        dc.DrawBitmap(wxBitmap(image.Scale(width * scale, height * scale, wxIMAGE_QUALITY_NEAREST)),
                      (area.x - width * scale) / 2, (area.y - height * scale) / 2);
    }

    std::vector<unsigned char> rgb_;
};

}  // namespace

class Frame : public wxFrame {
public:
    Frame()
        : wxFrame(nullptr, wxID_ANY, "qnes"),
          screen_(new Screen(this)),
          timer_(this),
          keypad_(bindings()) {
        auto* file = new wxMenu;

        file->Append(wxID_OPEN, "&Open ROM...\tCtrl+O");
        file->AppendSeparator();
        file->Append(wxID_EXIT);
        auto* machine = new wxMenu;

        pause_item_ = machine->AppendCheckItem(id_pause, "&Pause\tCtrl+P");
        machine->Append(id_reset, "&Reset\tCtrl+R");
        auto* view = new wxMenu;

        for (int scale = 1; scale <= max_scale; ++scale) {
            view->AppendRadioItem(id_scale_1 + scale - 1,
                                  wxString::Format("%dx\tCtrl+%d", scale, scale));
        }
        view->Check(id_scale_1 + initial_scale - 1, true);
        auto* help = new wxMenu;

        help->Append(id_controls, "&Controls\tF1");
        help->Append(wxID_ABOUT, "&About qnes");  // a Mac moves it to the application menu
        auto* bar = new wxMenuBar;

        bar->Append(file, "&File");
        bar->Append(machine, "&Machine");
        bar->Append(view, "&Size");
        bar->Append(help, "&Help");
        SetMenuBar(bar);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { choose_rom(); }, wxID_OPEN);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_help(); }, id_controls);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_about(); }, wxID_ABOUT);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event) {
            save_battery();
            event.Skip();
        });
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { set_paused(pause_item_->IsChecked()); },
             id_pause);
        Bind(wxEVT_MENU,
             [this](wxCommandEvent&) {
                 if (console_) {
                     console_->reset();
                 }
             },
             id_reset);
        Bind(wxEVT_MENU, [this](wxCommandEvent& event) {
            set_scale(event.GetId() - id_scale_1 + 1);
        }, id_scale_1, id_scale_1 + max_scale - 1);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { run(); });
        screen_->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event) {
            if (!keypad_.key_down(event.GetKeyCode())) {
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
        SetClientSize(width * initial_scale, height * initial_scale);
        SetMinClientSize(wxSize(width, height));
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

        if (qnes::parse_ines(image, cart) != qnes::InesError::ok) {
            return fail(path + " is not an iNES image");
        }
        auto board = qnes::make_mapper(std::move(cart));
        if (!board) {
            return fail(path + " needs a board this does not have yet");
        }
        save_battery();  // of the game being left
        console_ = std::make_unique<qnes::Console>(std::move(board));
        console_->bus().apu().set_sample_rate(AudioOutput::sample_rate);
        load_battery(wxFileName(path));
        frames_done_ = 0;
        clock_.Start(0);
        if (paused_) {
            clock_.Pause();
        }
        SetTitle("qnes - " + wxFileName(path).GetFullName());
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
    void save_battery() {
        const std::vector<std::uint8_t> bytes = console_ ? console_->save_ram()
                                                         : std::vector<std::uint8_t>();

        if (bytes.empty()) {
            return;
        }
        const wxString temporary = save_path_ + ".tmp";
        wxFile file(temporary, wxFile::write);

        if (file.IsOpened() && file.Write(bytes.data(), bytes.size()) == bytes.size() &&
            file.Close()) {
            wxRenameFile(temporary, save_path_, true);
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
                                    wxSize(520, 400), wxTE_MULTILINE | wxTE_READONLY);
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

    void set_paused(bool paused) {
        paused_ = paused;
        if (paused) {
            clock_.Pause();
        } else {
            clock_.Resume();
        }
    }

    void set_scale(int scale) {
        SetClientSize(width * scale, height * scale);
        screen_->SetFocus();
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
        audio_.push(console_->bus().apu().take_samples());
        frames_since_save_ += static_cast<unsigned>(count);
        if (frames_since_save_ >= save_every_frames) {
            frames_since_save_ = 0;
            save_battery();
        }
        if (count != 0) {
            std::vector<std::uint32_t> pixels(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

            console_->ppu().copy_rgb(pixels.data());
            screen_->show(pixels);
        }
    }

    enum : int { id_pause = wxID_HIGHEST + 1, id_reset, id_controls, id_scale_1 };

    Screen* screen_;
    wxTimer timer_;
    Keypad keypad_;
    wxMenuItem* pause_item_ = nullptr;
    bool paused_ = false;
    wxStopWatch clock_;
    AudioOutput audio_;
    std::unique_ptr<qnes::Console> console_;
    std::uint64_t frames_done_ = 0;
    wxString save_path_;
    unsigned frames_since_save_ = 0;
    static constexpr unsigned save_every_frames = 3600;  // a minute
};

class App : public wxApp {
public:
    bool OnInit() override {
        SetAppName("qnes");  // not the capitalized executable name the menus would show
        SetAppDisplayName("qnes");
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
