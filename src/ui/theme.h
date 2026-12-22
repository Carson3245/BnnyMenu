// theme.h - palette, scale and type for BnnyUI.
//
// One place owns every colour and every font. Screens read tokens from here;
// nothing else invents a colour.
#pragma once

#include <windows.h>

namespace bnny
{
    // ------------------------------------------------------------------ palette --
    // Phosphor terminal. One accent (green) carries every "good" state and the
    // primary action; amber and red exist only as warning and error states.
    constexpr COLORREF kBg       = RGB(4, 7, 5);
    constexpr COLORREF kPanel    = RGB(9, 14, 10);
    constexpr COLORREF kPanelHi  = RGB(15, 24, 17);
    constexpr COLORREF kBorder   = RGB(26, 44, 31);
    constexpr COLORREF kBorderHi = RGB(54, 96, 64);
    constexpr COLORREF kText     = RGB(206, 246, 214);
    constexpr COLORREF kMuted    = RGB(122, 160, 132);
    constexpr COLORREF kDim      = RGB(100, 135, 112);
    constexpr COLORREF kAccent   = RGB(58, 232, 110);
    constexpr COLORREF kAccentHi = RGB(122, 255, 162);
    constexpr COLORREF kOnAccent = RGB(3, 12, 6);
    constexpr COLORREF kGreen    = RGB(58, 232, 110);
    constexpr COLORREF kAmber    = RGB(224, 176, 66);
    constexpr COLORREF kRed      = RGB(255, 92, 92);
    constexpr COLORREF kLogBg    = RGB(6, 10, 7);
    constexpr COLORREF kScanline = RGB(6, 12, 8);
    constexpr COLORREF kLogText  = RGB(178, 226, 190);

    // State steps. A control moves between these and never invents a colour:
    // sunken surface, unlit track, and the accent one step down for a press.
    constexpr COLORREF kPanelLo  = RGB(6, 10, 7);
    constexpr COLORREF kTrack    = RGB(18, 30, 21);
    constexpr COLORREF kAccentLo = RGB(34, 150, 71);
    constexpr COLORREF kEdgeDim  = RGB(22, 38, 28);

    // Rain ramp, darkest to head. The trail never reaches text brightness.
    constexpr COLORREF kRain[6] = {
        RGB(9, 22, 12), RGB(13, 32, 17), RGB(18, 46, 24),
        RGB(26, 66, 34), RGB(40, 104, 52), RGB(74, 176, 88)};

    // ------------------------------------------------------------------- scale --
    void SetDpi(int dpi);
    int  Dpi();
    int  S(int value); // DPI-scaled pixel value

    // -------------------------------------------------------------------- type --
    extern HFONT g_titleFont;
    extern HFONT g_subFont;
    extern HFONT g_labelFont;
    extern HFONT g_valueFont;
    extern HFONT g_buttonFont;
    extern HFONT g_logFont;

    // Drops the six fonts and builds them for the current DPI.
    void RebuildFonts();
    void DropFonts();

    // ------------------------------------------------------------------ colour --
    // Flat blend of two tokens: weightA is the percentage of a in the result.
    // Used to step a surface one notch, never to build a gradient.
    COLORREF Mix(COLORREF a, COLORREF b, int weightA);
}
