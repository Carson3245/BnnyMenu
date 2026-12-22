// rainfx.h - the digital rain behind the panels.
//
// Two layers: a slow dim field and a faster bright one. Each column runs at
// its own rate in fixed-point, so speed never depends on the DPI; the trail
// fades along its length, the head glyph mutates and occasionally dips, and a
// column breaks into a short glitch burst with jitter and two streaks. The
// head stays one ramp step under text brightness and the cell is square.
#pragma once

#include <windows.h>

namespace bnny
{
    namespace rain
    {
        void Reset(int width, int height);
        void Step();
        void Paint(HDC dc, const RECT& client);

        void SetEnabled(bool on);
        bool Enabled();
    }
}
