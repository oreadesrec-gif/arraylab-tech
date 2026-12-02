#pragma once
#include "Scene.h"
#include <cmath>
#include <complex>

namespace arraylab
{
/** Clarity: a microphone is lightened only where it repeats what the main array already gives.
    Six gentle bands an octave apart, minimum phase, no latency. The cuts (dB, zero or below)
    come from the analysis: how much of the microphone, register by register, is the same sound
    as the main array's, and how far it piles up on the others once they are lined up. */
struct Clarity
{
    static constexpr int numBands = 6;
    static constexpr double centre[numBands] = { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0 };
    static constexpr double mostDb = 12.0; // the cut where the microphone only repeats the main array, at full strength

    struct Section { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };

    /** The lowest band is a shelf that takes in its whole octave and everything under it (its
        turning point is at the top of that octave, 90 Hz); the others are bells an octave wide. */
    static Section section (int band, double gainDb, double sampleRate) noexcept
    {
        Section s;
        if (std::abs (gainDb) < 0.01 || sampleRate <= 0.0)
            return s;
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * (band == 0 ? centre[0] * 1.41421356 : centre[band]) / sampleRate, cs = std::cos (w), sn = std::sin (w);
        if (band == 0)
        {
            const double alpha = sn / 2.0 * std::sqrt (2.0), beta = 2.0 * std::sqrt (A) * alpha;
            const double a0 = (A + 1.0) + (A - 1.0) * cs + beta;
            s.b0 = A * ((A + 1.0) - (A - 1.0) * cs + beta) / a0;
            s.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cs) / a0;
            s.b2 = A * ((A + 1.0) - (A - 1.0) * cs - beta) / a0;
            s.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cs) / a0;
            s.a2 = ((A + 1.0) + (A - 1.0) * cs - beta) / a0;
        }
        else
        {
            const double alpha = sn / (2.0 * 1.41);
            const double a0 = 1.0 + alpha / A;
            s.b0 = (1.0 + alpha * A) / a0;
            s.b1 = -2.0 * cs / a0;
            s.b2 = (1.0 - alpha * A) / a0;
            s.a1 = -2.0 * cs / a0;
            s.a2 = (1.0 - alpha / A) / a0;
        }
        return s;
    }

    static std::complex<double> response (const Section& s, double hz, double sampleRate) noexcept
    {
        const auto z = std::polar (1.0, -2.0 * kPi * hz / sampleRate);
        return (s.b0 + s.b1 * z + s.b2 * z * z) / (1.0 + s.a1 * z + s.a2 * z * z);
    }

    static std::complex<double> response (const Section* sections, double hz, double sampleRate) noexcept
    {
        std::complex<double> h (1.0, 0.0);
        for (int b = 0; b < numBands; ++b) h *= response (sections[b], hz, sampleRate);
        return h;
    }

    /** All the bands at once. */
    static std::complex<double> response (const float* cutsDb, double hz, double sampleRate) noexcept
    {
        std::complex<double> h (1.0, 0.0);
        for (int b = 0; b < numBands; ++b)
            if (std::abs (cutsDb[b]) >= 0.01f)
                h *= response (section (b, cutsDb[b], sampleRate), hz, sampleRate);
        return h;
    }
};

/** One band of it in the signal path, one channel. */
struct ClarityState
{
    double z1 = 0.0, z2 = 0.0;
    float process (const Clarity::Section& s, float in) noexcept
    {
        const double out = s.b0 * in + z1;
        z1 = s.b1 * in - s.a1 * out + z2;
        z2 = s.b2 * in - s.a2 * out;
        return (float) out;
    }
};
}
