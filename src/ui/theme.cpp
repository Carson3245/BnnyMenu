// theme.cpp - DPI scale and the six fonts. Consolas everywhere: the interface
// is a terminal, and a terminal has one face.
#include "theme.h"

namespace bnny
{
    static int g_dpi = 96;

    HFONT g_titleFont = nullptr;
    HFONT g_subFont = nullptr;
    HFONT g_labelFont = nullptr;
    HFONT g_valueFont = nullptr;
    HFONT g_buttonFont = nullptr;
    HFONT g_logFont = nullptr;

    void SetDpi(int dpi)
    {
        g_dpi = dpi > 0 ? dpi : 96;
    }

    int Dpi()
    {
        return g_dpi;
    }

    int S(int value)
    {
        return MulDiv(value, g_dpi, 96);
    }

    void DropFonts()
    {
        HFONT* fonts[] = {&g_titleFont, &g_subFont, &g_labelFont,
                          &g_valueFont, &g_buttonFont, &g_logFont};
        for (HFONT* font : fonts)
        {
            if (*font != nullptr)
            {
                DeleteObject(*font);
                *font = nullptr;
            }
        }
    }

    static HFONT Make(int points, int weight, const wchar_t* face)
    {
        return CreateFontW(-MulDiv(points, g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    }

    void RebuildFonts()
    {
        DropFonts();

        g_titleFont = Make(22, FW_BOLD, L"Consolas");
        g_subFont = Make(9, FW_NORMAL, L"Consolas");
        g_labelFont = Make(8, FW_BOLD, L"Consolas");
        g_valueFont = Make(12, FW_BOLD, L"Consolas");
        g_buttonFont = Make(9, FW_BOLD, L"Consolas");
        g_logFont = Make(9, FW_NORMAL, L"Consolas");
    }

    COLORREF Mix(COLORREF a, COLORREF b, int weightA)
    {
        const int weight = weightA < 0 ? 0 : (weightA > 100 ? 100 : weightA);
        const int back = 100 - weight;

        const int red = (GetRValue(a) * weight + GetRValue(b) * back + 50) / 100;
        const int green = (GetGValue(a) * weight + GetGValue(b) * back + 50) / 100;
        const int blue = (GetBValue(a) * weight + GetBValue(b) * back + 50) / 100;

        return RGB(red, green, blue);
    }
}
