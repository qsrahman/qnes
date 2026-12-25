#ifndef QNES_FRONTEND_COLORS_H
#define QNES_FRONTEND_COLORS_H

#include <wx/settings.h>
#include <wx/wx.h>

namespace qnes {

/* The colors the frontend's own drawing shares. They are read when used, so a window made after a
 * change of light or dark appearance follows it. */

/* A color a fraction `toward` of the way from `from` to `to`. */
inline wxColour blend(const wxColour& from, const wxColour& to, double toward) {
    const auto mix = [toward](unsigned char a, unsigned char b) {
        return static_cast<unsigned char>(a + (b - a) * toward + 0.5);
    };

    return wxColour(mix(from.Red(), to.Red()), mix(from.Green(), to.Green()),
                    mix(from.Blue(), to.Blue()));
}

/* For labels and units: the text color part of the way to the background. The system's own gray
 * for disabled text is too faint on a light window to read a number in. */
inline wxColour secondary_text() {
    return blend(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT),
                 wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW), 0.42);
}

/* What has changed since the last look: amber, darker on a light window, where the bright amber
 * of a dark one is pale. */
inline wxColour changed_color() {
    return wxSystemSettings::GetAppearance().IsDark() ? wxColour(255, 159, 10)
                                                      : wxColour(190, 92, 0);
}

}  // namespace qnes

#endif
