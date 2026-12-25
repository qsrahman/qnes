#ifndef QNES_FRONTEND_STATUS_STRIP_H
#define QNES_FRONTEND_STATUS_STRIP_H

#include <wx/dcbuffer.h>
#include <wx/settings.h>
#include <wx/stattext.h>
#include <wx/wx.h>

#include <algorithm>
#include <vector>

namespace qnes {

/*
 * The window's status bar, drawn by hand so that it can group what it says. On the left, the game
 * (its name, and the board and region dimmed beside it) or, for a few seconds, a message in its
 * place. On the right, three items with a colored dot where it helps: what the game is doing
 * (green running, amber paused, red stopped by the debugger, grey no game), the frame rate, and how
 * the sound is doing (green ok, amber with the gaps and lost samples counted, grey no device). It
 * takes the system's colors when it paints, so it follows light and dark mode, and holds no state
 * of the emulation: the frame tells it what to show.
 */
class StatusStrip : public wxPanel {
public:
    enum class State { none, running, paused, stopped };
    enum class Sound { none, ok, trouble };

    static constexpr int height = 26;

    explicit StatusStrip(wxWindow* parent) : wxPanel(parent) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(wxSize(-1, height));
        Bind(wxEVT_PAINT, &StatusStrip::on_paint, this);
    }

    /* The game's name and, dimmed, what it runs on ("MMC3 · NTSC"); empty for no game. */
    void set_game(const wxString& name, const wxString& detail) {
        if (name != name_ || detail != detail_) {
            name_ = name;
            detail_ = detail;
            Refresh(false);
        }
    }

    /* Shown in place of the game until it is cleared with an empty string. */
    void set_message(const wxString& message) {
        if (message != message_) {
            message_ = message;
            Refresh(false);
        }
    }

    void set_state(State state) {
        if (state != state_) {
            state_ = state;
            Refresh(false);
        }
    }

    /* Frames a second; negative to show none (no game, or paused). */
    void set_fps(double fps) {
        if (fps != fps_) {
            fps_ = fps;
            Refresh(false);
        }
    }

    void set_sound(Sound sound, const wxString& detail) {
        if (sound != sound_ || detail != sound_detail_) {
            sound_ = sound;
            sound_detail_ = detail;
            Refresh(false);
        }
    }

private:
    /* One of the right-hand items: a dot (or none) and a text of at least `min_width` pixels. */
    struct Item {
        bool dot;
        wxColour color;
        wxString text;
        bool dim;
        int min_width;
    };

    static constexpr int pad = 12;
    static constexpr int gap = 6;       // between a dot and its text
    static constexpr int spacing = 22;  // between items, around a separator
    static constexpr int dot_size = 8;

    void on_paint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        const wxSize size = GetClientSize();
        const wxColour text = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
        const wxColour dim = wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT);
        const wxColour line = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNSHADOW);

        dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
        dc.Clear();
        dc.SetPen(wxPen(line));
        dc.DrawLine(0, 0, size.x, 0);
        dc.SetFont(GetFont());

        const int row = (size.y - dc.GetCharHeight()) / 2 + 1;  // +1: the top line takes a pixel
        const int middle = size.y / 2 + 1;
        const std::vector<Item> items = right_items();
        int x = size.x - pad;

        /* From the right, so that the items stay put when the left side changes. */
        for (std::size_t i = items.size(); i-- > 0;) {
            const Item& item = items[i];
            const int text_width = std::max(dc.GetTextExtent(item.text).x, item.min_width);

            x -= text_width;
            dc.SetTextForeground(item.dim ? dim : text);
            dc.DrawText(item.text, x, row);
            if (item.dot) {
                x -= gap + dot_size;
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(item.color));
                dc.DrawCircle(x + dot_size / 2, middle, dot_size / 2);
            }
            if (i > 0) {
                x -= spacing / 2;
                dc.SetPen(wxPen(line));
                dc.DrawLine(x, 6, x, size.y - 5);
                x -= spacing / 2;
            }
        }
        const int room = std::max(0, x - 2 * pad);

        if (!message_.empty()) {
            dc.SetTextForeground(text);
            dc.DrawText(wxControl::Ellipsize(message_, dc, wxELLIPSIZE_END, room), pad, row);
        } else if (!name_.empty()) {
            const wxString shown = wxControl::Ellipsize(name_, dc, wxELLIPSIZE_MIDDLE, room);
            const int used = dc.GetTextExtent(shown).x;

            dc.SetTextForeground(text);
            dc.DrawText(shown, pad, row);
            if (!detail_.empty() && room - used > 2 * gap) {
                dc.SetTextForeground(dim);
                dc.DrawText(wxControl::Ellipsize(detail_, dc, wxELLIPSIZE_END,
                                                 room - used - 2 * gap),
                            pad + used + 2 * gap, row);
            }
        } else {
            dc.SetTextForeground(dim);
            dc.DrawText(wxControl::Ellipsize("No game: open a ROM from the File menu, or drop one "
                                             "here",
                                             dc, wxELLIPSIZE_END, room),
                        pad, row);
        }
    }

    std::vector<Item> right_items() const {
        const wxColour green(52, 199, 89);
        const wxColour amber(255, 159, 10);
        const wxColour red(255, 69, 58);
        const wxColour grey(142, 142, 147);
        std::vector<Item> items;

        switch (state_) {
        case State::none:
            items.push_back({true, grey, "No game", true, 0});
            break;
        case State::running:
            items.push_back({true, green, "Running", false, 0});
            break;
        case State::paused:
            items.push_back({true, amber, "Paused", false, 0});
            break;
        case State::stopped:
            items.push_back({true, red, "Stopped", false, 0});
            break;
        }
        /* A fixed width, so the rest does not shift as the digits change. */
        items.push_back({false, wxColour(), fps_ < 0 ? wxString("-- fps")
                                                     : wxString::Format("%.1f fps", fps_),
                         true, GetTextExtent("000.0 fps").x});
        switch (sound_) {
        case Sound::none:
            items.push_back({true, grey, "No sound", true, 0});
            break;
        case Sound::ok:
            items.push_back({true, green, "Sound", true, 0});
            break;
        case Sound::trouble:
            items.push_back({true, amber, sound_detail_, false, 0});
            break;
        }
        return items;
    }

    wxString name_;
    wxString detail_;
    wxString message_;
    State state_ = State::none;
    double fps_ = -1;
    Sound sound_ = Sound::none;
    wxString sound_detail_;
};

}  // namespace qnes

#endif
