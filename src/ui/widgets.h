// widgets.h - paint primitives for BnnyUI.
//
// Everything here is a pure draw call: it takes a device context, a rect and
// tokens from theme.h. No screen state, no layout, no status.
#pragma once

#include <windows.h>

#include <string>

namespace bnny
{
    void Fill(HDC dc, const RECT& rect, COLORREF color);
    void Panel(HDC dc, const RECT& rect, COLORREF fill, COLORREF border);

    // One-pixel rule, for separating bands and panels.
    void Hair(HDC dc, int left, int right, int y, COLORREF color);

    void Text(HDC dc, const std::wstring& value, const RECT& rect, HFONT font,
              COLORREF color, UINT flags);

    // Same, with letter tracking. Terminal labels use it; body text does not.
    void TextTracked(HDC dc, const std::wstring& value, const RECT& rect, HFONT font,
                     COLORREF color, UINT flags, int tracking);

    // CRT scanlines across one band, one shadowed pixel every four.
    void PaintScanlines(HDC dc, const RECT& rect);

    // Four L-brackets on the panel corners. `arm` is the leg length in
    // unscaled pixels, clamped so the ticks never meet on a small panel.
    void PaintCornerTicks(HDC dc, const RECT& rect, int arm, COLORREF color);

    // Segmented state bar: `segments` cells across the rect, the first `lit`
    // filled litColor and the rest emptyColor. Vertical runs top down.
    void PaintStateBar(HDC dc, const RECT& rect, int segments, int lit, COLORREF litColor,
                       COLORREF emptyColor, bool vertical = false);

    // A button in all four states. The focus ring draws inside the border so the
    // control never changes size.
    void PaintButton(HDC dc, const RECT& rect, const std::wstring& label, bool primary,
                     bool hovered, bool focused, bool enabled);

    // PaintButton with the pressed frame: sunken fill and the label dropped one
    // pixel. PaintButton forwards pressed = false.
    void PaintButtonEx(HDC dc, const RECT& rect, const std::wstring& label, bool primary,
                       bool hovered, bool focused, bool enabled, bool pressed);
}
