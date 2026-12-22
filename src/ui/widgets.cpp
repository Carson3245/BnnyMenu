// widgets.cpp - paint primitives.
#include "widgets.h"

#include "theme.h"

namespace bnny
{
    void Fill(HDC dc, const RECT& rect, COLORREF color)
    {
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    }

    void Panel(HDC dc, const RECT& rect, COLORREF fill, COLORREF border)
    {
        HBRUSH brush = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, border);
        const HGDIOBJ oldBrush = SelectObject(dc, brush);
        const HGDIOBJ oldPen = SelectObject(dc, pen);
        Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);
        DeleteObject(brush);
    }

    void Hair(HDC dc, int left, int right, int y, COLORREF color)
    {
        RECT line = {left, y, right, y + 1};
        Fill(dc, line, color);
    }

    void Text(HDC dc, const std::wstring& value, const RECT& rect, HFONT font,
              COLORREF color, UINT flags)
    {
        const HGDIOBJ old = SelectObject(dc, font);
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        RECT target = rect;
        DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &target, flags);
        SelectObject(dc, old);
    }

    void TextTracked(HDC dc, const std::wstring& value, const RECT& rect, HFONT font,
                     COLORREF color, UINT flags, int tracking)
    {
        const HGDIOBJ old = SelectObject(dc, font);
        const int previous = SetTextCharacterExtra(dc, tracking);
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        RECT target = rect;
        DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &target, flags);
        SetTextCharacterExtra(dc, previous);
        SelectObject(dc, old);
    }

    void PaintScanlines(HDC dc, const RECT& rect)
    {
        for (int y = rect.top; y < rect.bottom; y += S(4))
            Hair(dc, rect.left, rect.right, y, kScanline);
    }

    void PaintCornerTicks(HDC dc, const RECT& rect, int arm, COLORREF color)
    {
        const int width = static_cast<int>(rect.right - rect.left);
        const int height = static_cast<int>(rect.bottom - rect.top);
        if (arm <= 0 || width < 4 || height < 4)
            return;

        int length = S(arm);
        const int limit = ((width < height ? width : height) - 2) / 2;
        if (length > limit)
            length = limit;
        const int thick = S(1) > 1 ? S(1) : 1;
        if (length < thick)
            return;

        const int left = rect.left;
        const int top = rect.top;
        const int right = rect.right;
        const int bottom = rect.bottom;

        // Top-left
        Fill(dc, {left, top, left + length, top + thick}, color);
        Fill(dc, {left, top, left + thick, top + length}, color);
        // Top-right
        Fill(dc, {right - length, top, right, top + thick}, color);
        Fill(dc, {right - thick, top, right, top + length}, color);
        // Bottom-left
        Fill(dc, {left, bottom - thick, left + length, bottom}, color);
        Fill(dc, {left, bottom - length, left + thick, bottom}, color);
        // Bottom-right
        Fill(dc, {right - length, bottom - thick, right, bottom}, color);
        Fill(dc, {right - thick, bottom - length, right, bottom}, color);
    }

    void PaintStateBar(HDC dc, const RECT& rect, int segments, int lit, COLORREF litColor,
                       COLORREF emptyColor, bool vertical)
    {
        if (segments <= 0)
            return;

        const int width = static_cast<int>(rect.right - rect.left);
        const int height = static_cast<int>(rect.bottom - rect.top);
        if (width <= 0 || height <= 0)
            return;

        const int litCount = lit < 0 ? 0 : (lit > segments ? segments : lit);
        const int span = vertical ? height : width;
        const int gap = S(2);

        for (int i = 0; i < segments; i++)
        {
            const int start = (span * i) / segments;
            const int end = (span * (i + 1)) / segments;
            int cellEnd = end;
            if (i + 1 < segments)
                cellEnd = end - gap > start ? end - gap : end;

            const COLORREF color = i < litCount ? litColor : emptyColor;
            if (vertical)
            {
                RECT cell = {rect.left, rect.top + start, rect.right, rect.top + cellEnd};
                Fill(dc, cell, color);
            }
            else
            {
                RECT cell = {rect.left + start, rect.top, rect.left + cellEnd, rect.bottom};
                Fill(dc, cell, color);
            }
        }
    }

    void PaintButton(HDC dc, const RECT& rect, const std::wstring& label, bool primary,
                     bool hovered, bool focused, bool enabled)
    {
        PaintButtonEx(dc, rect, label, primary, hovered, focused, enabled, false);
    }

    void PaintButtonEx(HDC dc, const RECT& rect, const std::wstring& label, bool primary,
                       bool hovered, bool focused, bool enabled, bool pressed)
    {
        COLORREF fill = primary ? kAccent : kPanel;
        COLORREF border = primary ? kAccent : kBorder;
        COLORREF text = primary ? kOnAccent : kText;

        if (!enabled)
        {
            fill = primary ? Mix(kAccentLo, kPanel, 30) : kPanelLo;
            border = kEdgeDim;
            text = kDim;
        }
        else
        {
            if (hovered)
            {
                fill = primary ? kAccentHi : kPanelHi;
                border = primary ? kAccentHi : kBorderHi;
            }
            if (focused)
                border = primary ? kAccentHi : kBorderHi;
            if (pressed)
            {
                fill = primary ? kAccentLo : kPanelLo;
                border = primary ? kAccentLo : kBorderHi;
            }
        }

        Panel(dc, rect, fill, border);

        if (focused && enabled)
        {
            const COLORREF ring = primary ? kOnAccent : kAccent;
            const COLORREF tick = primary ? kOnAccent : kAccentHi;
            const int left = rect.left + 1;
            const int top = rect.top + 1;
            const int right = rect.right - 1;
            const int bottom = rect.bottom - 1;

            if (right - left >= 4 && bottom - top >= 4)
            {
                Fill(dc, {left, top, right, top + 1}, ring);
                Fill(dc, {left, bottom - 1, right, bottom}, ring);
                Fill(dc, {left, top, left + 1, bottom}, ring);
                Fill(dc, {right - 1, top, right, bottom}, ring);
            }
            PaintCornerTicks(dc, rect, 6, tick);
        }

        RECT target = rect;
        if (pressed && enabled)
            OffsetRect(&target, 0, S(1));

        TextTracked(dc, label, target, g_buttonFont, text,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(1));
    }
}
