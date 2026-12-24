/*
 * The window frontend: File > Open a ROM and the picture is drawn, scaled by a whole number with
 * nearest-neighbor, with the console run at the NTSC frame rate from a timer. The core knows
 * nothing of wxWidgets; this gives it a ROM and takes its frame buffer.
 */
#include <console.h>
#include <ines.h>
#include <nrom.h>

#include <wx/file.h>
#include <wx/filename.h>
#include <wx/wx.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace qnes {

namespace {

/* The NTSC frame rate, 1789773 * 3 dots over 89,341.5 dots a frame on average. */
constexpr double frames_per_second = 60.0988;
constexpr int timer_milliseconds = 8;  // finer than a frame, so the pacing follows the clock
constexpr int max_frames_per_tick = 4;  // when behind, drop frames rather than spiral
constexpr int initial_scale = 3;

constexpr int width = static_cast<int>(qnes::Ppu::frame_width);
constexpr int height = static_cast<int>(qnes::Ppu::frame_height);

/* Draws the RGB bytes it is given, as large as fits in whole multiples, centered. */
class Screen : public wxPanel {
public:
    explicit Screen(wxWindow* parent) : wxPanel(parent), rgb_(width * height * 3, 0) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &Screen::on_paint, this);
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
    Frame() : wxFrame(nullptr, wxID_ANY, "qnes"), screen_(new Screen(this)), timer_(this) {
        auto* file = new wxMenu;

        file->Append(wxID_OPEN, "&Open ROM...\tCtrl+O");
        file->AppendSeparator();
        file->Append(wxID_EXIT);
        auto* bar = new wxMenuBar;

        bar->Append(file, "&File");
        SetMenuBar(bar);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { choose_rom(); }, wxID_OPEN);
        Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { run(); });
        SetClientSize(width * initial_scale, height * initial_scale);
        SetMinClientSize(wxSize(width, height));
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
        auto nrom = qnes::Nrom::create(std::move(cart));
        if (!nrom) {
            return fail(path + " needs a board this does not have yet (only NROM runs)");
        }
        console_ = std::make_unique<qnes::Console>(std::move(nrom));
        frames_done_ = 0;
        clock_.Start(0);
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

    bool fail(const wxString& message) {
        wxMessageBox(message, "qnes", wxOK | wxICON_ERROR, this);
        return false;
    }

    /* Runs the frames the clock says are due, and draws the last. */
    void run() {
        if (!console_) {
            return;
        }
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
        if (count != 0) {
            std::vector<std::uint32_t> pixels(qnes::Ppu::frame_width * qnes::Ppu::frame_height);

            console_->ppu().copy_rgb(pixels.data());
            screen_->show(pixels);
        }
    }

    Screen* screen_;
    wxTimer timer_;
    wxStopWatch clock_;
    std::unique_ptr<qnes::Console> console_;
    std::uint64_t frames_done_ = 0;
};

class App : public wxApp {
public:
    bool OnInit() override {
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
