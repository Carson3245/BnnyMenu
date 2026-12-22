// rainfx.cpp - two-layer digital rain.
#include "rainfx.h"

#include <algorithm>
#include <string>

#include "theme.h"
#include "widgets.h"

namespace bnny::rain
{
    namespace
    {
        constexpr int kMaxColumns = 260;

        // Vertical position is fixed-point: one cell is kUnit. Rate is in the
        // same unit per Step, so a column's speed is a pure cells/tick value
        // and does not scale with the DPI.
        constexpr int kUnit = 1000;

        struct Column
        {
            int x;
            int pos;      // top of the head, kUnit thousandths of a pixel
            int rate;     // kUnit thousandths of a pixel per Step
            int trail;    // cells of tail behind the head
            int glyph;    // glyph table index
            int layer;    // 0 = back, 1 = front
            int mutate;   // Steps until the head glyph swaps
            int flick;    // 1 = this head renders one ramp step dimmer
            int glitch;   // Steps left in a glitch burst
            int jitter;   // horizontal shake during a glitch, in pixels
        };

        Column g_columns[kMaxColumns];
        int g_count = 0;
        int g_width = 0;
        int g_height = 0;
        bool g_enabled = true;

        int NextSeed()
        {
            static unsigned state = 0x2F6E2B1u;
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return static_cast<int>(state & 0x7FFFFFFF);
        }

        // Inclusive range. Never divides by zero or runs past the span.
        int Rand(int lo, int hi)
        {
            const int span = hi - lo + 1;
            if (span <= 0)
                return lo;
            return lo + (NextSeed() % span);
        }

        int Cell()
        {
            return std::max(S(11), 9);
        }

        // Floor division: a negative head position stays above the top edge.
        int HeadY(int pos)
        {
            if (pos >= 0)
                return pos / kUnit;
            return -((kUnit - 1 - pos) / kUnit);
        }

        // Head glyphs: digits and symbols only, so no CJK fallback is ever asked
        // for by a font that does not carry it.
        constexpr wchar_t kGlyphs[] = L"0123456789ABCDEF<>+=*#/";
        constexpr int kGlyphCount = static_cast<int>(sizeof(kGlyphs) / sizeof(kGlyphs[0])) - 1;

        // Glitch glyphs: punctuation only, swapped in for the duration of a burst.
        constexpr wchar_t kGlitchGlyphs[] = L"!?:;~^|\\";
        constexpr int kGlitchCount =
            static_cast<int>(sizeof(kGlitchGlyphs) / sizeof(kGlitchGlyphs[0])) - 1;

        void Reseed(Column& column, bool spawnAbove)
        {
            const int cell = Cell();

            // Back columns drift slow under a long tail; front columns run fast
            // with a short one. Speed is cells/tick in thousandths.
            if (column.layer == 0)
            {
                column.rate = Rand(800, 2000);
                column.trail = Rand(8, 29);
            }
            else
            {
                column.rate = Rand(1800, 3400);
                column.trail = Rand(5, 19);
            }

            column.glyph = NextSeed();
            column.mutate = Rand(4, 11);
            column.flick = 0;
            column.glitch = 0;
            column.jitter = 0;

            // Stagger the entry: Reset spreads columns over one screen height,
            // a respawn pauses above the top for up to ~18 cells.
            const int lead = spawnAbove ? Rand(0, std::max(1, g_height)) : Rand(0, cell * 18);
            column.pos = -(lead + cell) * kUnit;
        }
    }

    void SetEnabled(bool on)
    {
        g_enabled = on;
    }

    bool Enabled()
    {
        return g_enabled;
    }

    void Reset(int width, int height)
    {
        g_width = width;
        g_height = height;

        const int cell = Cell();
        const int count = std::min(kMaxColumns, std::max(1, width / cell));
        g_count = count;

        for (int i = 0; i < count; i++)
        {
            Column& column = g_columns[i];
            column.layer = (i % 3 == 0) ? 1 : 0;
            column.x = i * cell + (NextSeed() % cell);
            Reseed(column, true);
        }
    }

    void Step()
    {
        if (g_count == 0 || g_height == 0)
            return;

        const int cell = Cell();

        for (int i = 0; i < g_count; i++)
        {
            Column& column = g_columns[i];
            column.pos += column.rate;

            // Head mutation: swap the glyph every few Steps; one swap in four
            // also dips the head one ramp step for that tick only.
            column.flick = 0;
            if (--column.mutate <= 0)
            {
                column.mutate = Rand(4, 11);
                column.glyph = NextSeed();
                if (column.layer == 1 && (NextSeed() % 4) == 0)
                    column.flick = 1;
            }

            // Glitch burst: a rare trigger starts a few Steps of horizontal
            // shake with the glyph re-rolled every tick and punctuation swapped in.
            if (column.glitch > 0)
            {
                column.glitch--;
                column.glyph = NextSeed();
                if (column.glitch == 0)
                {
                    column.jitter = 0;
                }
                else
                {
                    const int mag = std::max(1, cell / 2);
                    column.jitter = ((NextSeed() & 1) != 0) ? mag : -mag;
                }
            }
            else if ((NextSeed() % 16384) == 0)
            {
                column.glitch = Rand(3, 8);
                column.glyph = NextSeed();
                const int mag = std::max(1, cell / 2);
                column.jitter = ((NextSeed() & 1) != 0) ? mag : -mag;
            }

            // Recycle once the whole tail has left the bottom.
            const int tailTop = HeadY(column.pos) - column.trail * cell;
            if (tailTop > g_height)
                Reseed(column, false);
        }
    }

    void Paint(HDC dc, const RECT& client)
    {
        if (!g_enabled || g_count == 0)
            return;

        const int cell = Cell();
        const int gap = std::max(1, S(2));
        const int body = std::max(1, cell - gap); // square inner cell
        const int streak = std::max(1, cell / 4);

        // Back layer first, front layer over it.
        for (int pass = 0; pass < 2; pass++)
        {
            for (int i = 0; i < g_count; i++)
            {
                const Column& column = g_columns[i];
                if (column.layer != pass)
                    continue;

                const int jx = column.glitch > 0 ? column.jitter : 0;
                const int x = column.x + jx;

                if (x + cell <= client.left || x >= client.right)
                    continue;

                const int headY = HeadY(column.pos);
                const int topRamp = pass == 0 ? 2 : 4; // head (5) stays brighter than any trail cell

                for (int s = 1; s <= column.trail; s++)
                {
                    const int y = headY - s * cell;
                    if (y + cell <= client.top)
                        break;
                    if (y >= client.bottom)
                        continue;

                    // Fade across the tail: 0 at the head end, topRamp at the tip.
                    const int depth = (s * 100) / column.trail;
                    const int idx = topRamp - (depth * topRamp) / 100;
                    const int ramp = std::clamp(idx, 0, topRamp);

                    RECT tail = {x, y, x + body, y + body};
                    Fill(dc, tail, kRain[ramp]);
                }

                if (headY + cell <= client.top || headY >= client.bottom)
                    continue;

                // Glitch burst: two short horizontal streaks flanking the head row.
                if (column.glitch > 0)
                {
                    RECT rightStreak = {x + cell, headY + cell / 3,
                                        x + cell * 3, headY + cell / 3 + streak};
                    if (rightStreak.left < client.right && rightStreak.right > client.left)
                        Fill(dc, rightStreak, kRain[4]);

                    RECT leftStreak = {x - cell * 3, headY + (cell * 2) / 3,
                                       x - cell, headY + (cell * 2) / 3 + streak};
                    if (leftStreak.left < client.right && leftStreak.right > client.left)
                        Fill(dc, leftStreak, kRain[4]);
                }

                RECT head = {x, headY, x + cell, headY + cell};
                const wchar_t* table = column.glitch > 0 ? kGlitchGlyphs : kGlyphs;
                const int count = column.glitch > 0 ? kGlitchCount : kGlyphCount;
                const wchar_t glyph = table[column.glyph % count];
                const int headRamp = column.flick != 0 ? 4 : 5;
                Text(dc, std::wstring(1, glyph), head, g_logFont, kRain[headRamp],
                     DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    }
}
