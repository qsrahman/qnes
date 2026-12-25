#ifndef QNES_FRONTEND_TOOLBAR_ICONS_H
#define QNES_FRONTEND_TOOLBAR_ICONS_H

#include <wx/dcmemory.h>
#include <wx/graphics.h>
#include <wx/wx.h>

#include <algorithm>
#include <initializer_list>
#include <memory>

namespace qnes {

enum class Icon { open, pause, play, reset, save, load, sound, muted, debugger, screenshot };

/*
 * The toolbar's pictures, drawn as vectors on a 24x24 grid so that they are sharp at any scale and
 * need no image files. They take the color they are given (the frame passes the system's text
 * color when it builds the toolbar, so a change of light or dark mode shows after a restart).
 */
inline wxBitmap make_icon(Icon icon, double scale, const wxColour& color) {
    constexpr double size = 24;
    const int pixels = static_cast<int>(size * scale);
    wxImage blank(pixels, pixels);  // all transparent: the toolbar's own color shows around the glyph

    blank.InitAlpha();
    std::fill_n(blank.GetAlpha(), pixels * pixels, 0);
    wxBitmap bitmap(blank, 32, scale);
    wxMemoryDC dc(bitmap);
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));

    if (!gc) {
        return bitmap;
    }
    const wxPen pen(color, 2, wxPENSTYLE_SOLID);
    const wxBrush fill(color);

    gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
    gc->SetPen(pen);
    gc->SetBrush(*wxTRANSPARENT_BRUSH);
    auto line = [&](double x0, double y0, double x1, double y1) {
        wxGraphicsPath path = gc->CreatePath();

        path.MoveToPoint(x0, y0);
        path.AddLineToPoint(x1, y1);
        gc->StrokePath(path);
    };
    auto polygon = [&](std::initializer_list<wxPoint2DDouble> points, bool filled) {
        wxGraphicsPath path = gc->CreatePath();
        bool first = true;

        for (const wxPoint2DDouble& point : points) {
            if (first) {
                path.MoveToPoint(point);
                first = false;
            } else {
                path.AddLineToPoint(point);
            }
        }
        path.CloseSubpath();
        if (filled) {
            gc->SetBrush(fill);
            gc->FillPath(path);
            gc->SetBrush(*wxTRANSPARENT_BRUSH);
        } else {
            gc->StrokePath(path);
        }
    };
    auto tray = [&] {  // the open box under the save and load arrows
        wxGraphicsPath path = gc->CreatePath();

        path.MoveToPoint(5, 15);
        path.AddLineToPoint(5, 20);
        path.AddLineToPoint(19, 20);
        path.AddLineToPoint(19, 15);
        gc->StrokePath(path);
    };
    auto speaker = [&] {
        polygon({{4, 9.5}, {8, 9.5}, {13, 5}, {13, 19}, {8, 14.5}, {4, 14.5}}, true);
    };

    switch (icon) {
    case Icon::open:
        polygon({{3, 19}, {3, 6}, {9, 6}, {11, 8.5}, {20, 8.5}, {20, 19}}, false);
        break;
    case Icon::pause:
        gc->SetBrush(fill);
        gc->DrawRoundedRectangle(6, 5, 4, 14, 1);
        gc->DrawRoundedRectangle(14, 5, 4, 14, 1);
        break;
    case Icon::play:
        polygon({{7, 4.5}, {19, 12}, {7, 19.5}}, true);
        break;
    case Icon::reset: {
        wxGraphicsPath arc = gc->CreatePath();
        const double pi = 3.14159265358979;

        arc.AddArc(12, 12, 7.5, -pi / 3, 4 * pi / 3, true);  // open at the upper right
        gc->StrokePath(arc);
        polygon({{14, 1.5}, {19.5, 5.5}, {13, 8.5}}, true);
        break;
    }
    case Icon::save:
        line(12, 3, 12, 13);
        line(7.5, 9, 12, 13.5);
        line(16.5, 9, 12, 13.5);
        tray();
        break;
    case Icon::load:
        line(12, 14, 12, 4);
        line(7.5, 8, 12, 3.5);
        line(16.5, 8, 12, 3.5);
        tray();
        break;
    case Icon::sound:
    case Icon::muted:
        speaker();
        if (icon == Icon::sound) {
            wxGraphicsPath wave = gc->CreatePath();

            wave.AddArc(13, 12, 5, -0.9, 0.9, true);
            gc->StrokePath(wave);
            wxGraphicsPath wide = gc->CreatePath();

            wide.AddArc(13, 12, 9, -0.9, 0.9, true);
            gc->StrokePath(wide);
        } else {
            line(16, 9, 21, 15);
            line(21, 9, 16, 15);
        }
        break;
    case Icon::debugger:  // a bug: body, head and legs
        gc->SetBrush(fill);
        gc->DrawEllipse(8, 8, 8, 11);
        gc->DrawEllipse(9.5, 4, 5, 5);
        line(8, 11, 4, 9);
        line(8, 14, 4, 14);
        line(8, 17, 4, 19);
        line(16, 11, 20, 9);
        line(16, 14, 20, 14);
        line(16, 17, 20, 19);
        break;
    case Icon::screenshot:  // a camera
        polygon({{3, 8}, {8, 8}, {9.5, 5.5}, {14.5, 5.5}, {16, 8}, {21, 8}, {21, 19}, {3, 19}},
                false);
        gc->DrawEllipse(8.5, 9.5, 7, 7);
        break;
    }
    gc.reset();
    dc.SelectObject(wxNullBitmap);  // so that the bitmap is whole when it is used
    return bitmap;
}

}  // namespace qnes

#endif
