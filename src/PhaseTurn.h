#pragma once
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace arraylab
{
/** A phase stage as analogue desks and phase-alignment boxes have them: one all-pass section, and
    the polarity switch. It turns the phase without touching the level, costs no latency and rings
    neither before nor after a note.

    `degrees` is read at `pivotHz`. A phase stage cannot turn every frequency alike (only a filter
    that answers before it is asked could), so the turn eases off on one side of the pivot and
    grows on the other:

      degrees > 0   the highs stay as they are, the lows are turned, up to a full inversion at the bottom;
      degrees < 0   the lows stay as they are, the highs are turned, up to a full inversion at the top;
      +/-180        the polarity switch and nothing else.

    After a delay has lined two microphones up their highs agree, and what is left to mend is
    usually in the lows: that is the positive side. */
struct PhaseTurn
{
    bool active = false;
    bool flat = false;     // the polarity switch alone
    double a = 0.0;        // y[n] = a x[n] + x[n-1] - a y[n-1]
    double sign = 1.0;

    bool operator== (const PhaseTurn& o) const noexcept { return active == o.active && flat == o.flat && std::abs (a - o.a) < 1.0e-9 && (sign < 0.0) == (o.sign < 0.0); }
};

inline PhaseTurn makePhaseTurn (double degrees, double pivotHz, double sampleRate) noexcept
{
    PhaseTurn t;
    degrees = std::clamp (degrees, -180.0, 180.0);
    if (std::abs (degrees) < 0.01 || sampleRate <= 0.0)
        return t;
    t.active = true;
    if (std::abs (degrees) > 179.95)
    {
        t.flat = true;
        t.sign = -1.0;
        return t;
    }
    t.sign = degrees > 0.0 ? -1.0 : 1.0;
    // The lag the all-pass itself must give at the pivot: all of it, or what the inversion leaves.
    const double lag = (degrees > 0.0 ? 180.0 - degrees : -degrees) * kPi / 180.0;
    const double pivot = std::tan (kPi * std::clamp (pivotHz, 10.0, 0.45 * sampleRate) / sampleRate);
    const double k = std::tan (std::min (0.5 * lag, 0.5 * kPi - 1.0e-6)) / pivot;
    t.a = std::clamp ((1.0 - k) / (1.0 + k), -0.999999, 0.999999);
    return t;
}

/** What the stage does to the phase at `hz` (radians, positive = advanced; the level is untouched). */
inline double phaseTurnAt (const PhaseTurn& t, double hz, double sampleRate) noexcept
{
    if (! t.active || sampleRate <= 0.0)
        return 0.0;
    if (t.flat)
        return kPi;
    const double w = std::tan (kPi * std::clamp (hz, 0.0, 0.499 * sampleRate) / sampleRate);
    const double lag = 2.0 * std::atan ((1.0 - t.a) / (1.0 + t.a) * w);
    return (t.sign < 0.0 ? kPi : 0.0) - lag;
}

inline std::complex<double> phaseTurnResponse (const PhaseTurn& t, double hz, double sampleRate) noexcept
{
    return std::polar (1.0, phaseTurnAt (t, hz, sampleRate));
}

/** The stage itself, one channel. */
struct PhaseTurnState
{
    double x1 = 0.0, y1 = 0.0;
    float process (const PhaseTurn& t, float in) noexcept
    {
        const double y = t.flat ? (double) in : t.a * in + x1 - t.a * y1;
        x1 = in;
        y1 = y;
        return (float) (t.sign * y);
    }
};
}
