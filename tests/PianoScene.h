// A piano in a hall, for the tests: its notes are spread along the soundboard, the music stays
// in one register for a few seconds at a time, and every microphone hears the direct sound, a
// few early reflections and a dense reverberation that is as loud everywhere in the room.
#pragma once
#include "../src/Fft.h"
#include "../src/Scene.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <random>
#include <vector>

namespace pianoscene
{
struct Note { double start, f0, x, level; };
struct Mic { double x, y; };

/** Passages of a few seconds, each around its own part of the keyboard. */
inline std::vector<Note> makeNotes (double seconds, unsigned seed = 21)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    std::vector<Note> notes;
    double t = 0.2 + 0.3 * u (rng);
    while (t < seconds - 2.0)
    {
        const double until = t + 3.5 + 3.5 * u (rng);
        const double centre = 42.0 + 44.0 * u (rng);
        for (; t < until && t < seconds - 2.0; t += 0.10 + 0.35 * u (rng))
        {
            const int chord = u (rng) < 0.3 ? 3 : 1;
            for (int k = 0; k < chord; ++k)
            {
                const int midi = std::clamp ((int) std::lround (centre + 16.0 * (u (rng) - 0.5)), 33, 96);
                notes.push_back ({ t + 0.004 * k, 440.0 * std::pow (2.0, (midi - 69) / 12.0), -0.6 + 1.2 * (midi - 33) / 63.0, 0.4 + 0.6 * u (rng) });
            }
        }
    }
    return notes;
}

/** One note heard at a distance: partials that decay, slightly sharp, behind a short hammer knock. */
inline void addNote (std::vector<float>& out, double sr, const Note& n, double distance, double c = 343.0)
{
    const double arrival = n.start + distance / c;
    const double gain = n.level * 0.5 / std::max (0.3, distance);
    const int first = (int) std::ceil (arrival * sr);
    const int length = std::min ((int) (sr * 1.6), (int) out.size() - first);
    const double t0 = first / sr - arrival;
    const int partials = std::clamp ((int) (9000.0 / n.f0), 1, 24);
    for (int k = 1; k <= partials; ++k)
    {
        const double f = n.f0 * k * std::sqrt (1.0 + 0.0004 * k * k);
        if (f > 0.45 * sr) break;
        const double amp = gain / std::pow ((double) k, 1.1), decay = 1.2 + 0.004 * f;
        // amp * (1 - e^(-700 t)) * e^(-decay t) * sin (2 pi f t), as two decaying phasors turned
        // step by step (written out: std::complex products are slow).
        const double w = 2.0 * arraylab::kPi * f;
        double sr1 = amp * std::exp (-decay * t0) * std::cos (w * t0), si1 = amp * std::exp (-decay * t0) * std::sin (w * t0);
        double sr2 = amp * std::exp (-(decay + 700.0) * t0) * std::cos (w * t0), si2 = amp * std::exp (-(decay + 700.0) * t0) * std::sin (w * t0);
        const double c1 = std::exp (-decay / sr) * std::cos (w / sr), s1 = std::exp (-decay / sr) * std::sin (w / sr);
        const double c2 = std::exp (-(decay + 700.0) / sr) * std::cos (w / sr), s2 = std::exp (-(decay + 700.0) / sr) * std::sin (w / sr);
        float* dest = out.data() + first;
        const int attack = std::min (length, (int) (sr * 0.03)); // after that the fast phasor has died out
        for (int i = 0; i < attack; ++i)
        {
            dest[i] += (float) (si1 - si2);
            const double r1 = sr1 * c1 - si1 * s1, r2 = sr2 * c2 - si2 * s2;
            si1 = sr1 * s1 + si1 * c1;  sr1 = r1;
            si2 = sr2 * s2 + si2 * c2;  sr2 = r2;
        }
        for (int i = attack; i < length; ++i)
        {
            dest[i] += (float) si1;
            const double r1 = sr1 * c1 - si1 * s1;
            si1 = sr1 * s1 + si1 * c1;  sr1 = r1;
        }
    }
    // The hammer: a few milliseconds of noise, the same for every microphone, placed to the
    // fraction of a sample.
    std::mt19937 knock ((unsigned) (n.start * 1000.0));
    std::normal_distribution<double> g (0.0, 1.0);
    const int knockLength = (int) (sr * 0.006);
    const double exact = arrival * sr;
    const int base = (int) std::floor (exact);
    const double frac = exact - base;
    double lp = 0.0;
    for (int i = 0; i < knockLength; ++i)
    {
        // Drawn at 48 kHz whatever the rate, so that the knock sounds the same.
        lp += 0.35 * (g (knock) - lp);
        const double v = 0.6 * gain * lp * std::exp (-i / (sr * 0.0015));
        if (base + i >= 0 && base + i + 1 < (int) out.size())
        {
            out[(size_t) (base + i)] += (float) (v * (1.0 - frac));
            out[(size_t) (base + i + 1)] += (float) (v * frac);
        }
    }
}

/** out += in convolved with ir (overlap-add). */
inline void convolve (std::vector<float>& out, const std::vector<float>& in, const std::vector<float>& ir)
{
    int n = 1;
    while (n < 4 * (int) ir.size()) n *= 2;
    const int hop = n - (int) ir.size() + 1;
    arraylab::Fft fft (n);
    std::vector<std::complex<float>> h ((size_t) n), x ((size_t) n);
    for (size_t i = 0; i < ir.size(); ++i) h[i] = ir[i];
    fft.forward (h.data());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) hop)
    {
        std::fill (x.begin(), x.end(), std::complex<float> {});
        for (int i = 0; i < hop && pos + (size_t) i < in.size(); ++i) x[(size_t) i] = in[pos + (size_t) i];
        fft.forward (x.data());
        for (int i = 0; i < n; ++i) x[(size_t) i] *= h[(size_t) i];
        fft.inverse (x.data());
        for (int i = 0; i < n && pos + (size_t) i < out.size(); ++i) out[pos + (size_t) i] += x[(size_t) i].real();
    }
}

struct Scene
{
    std::vector<Note> notes;
    std::vector<std::vector<float>> signal;   // one per microphone
    double directToRoomDb = 0.0;              // at the last microphone
};

/** `roomDb`: level of the reverberation against the direct sound at the last microphone given
    (the far one). The room is the same everywhere; the direct sound falls with distance. */
inline Scene make (double sr, double seconds, const std::vector<Mic>& mics, double roomDb, double rt60 = 1.8, unsigned seed = 21)
{
    Scene s;
    s.notes = makeNotes (seconds, seed);
    const size_t total = (size_t) (sr * seconds);
    std::vector<float> dry (total, 0.0f);
    for (auto& n : s.notes) addNote (dry, sr, n, 1.0);

    std::vector<std::vector<float>> direct, room;
    for (size_t m = 0; m < mics.size(); ++m)
    {
        std::vector<float> d (total, 0.0f);
        for (auto& n : s.notes) addNote (d, sr, n, std::hypot (mics[m].x - n.x, mics[m].y));

        // Early reflections off the lid, the floor and a wall, of the direct sound itself.
        std::vector<float> early (d);
        const double gaps[3] = { 0.0019 + 0.0003 * (double) m, 0.0061 + 0.0007 * (double) m, 0.0133 + 0.0011 * (double) m };
        const float gains[3] = { 0.45f, -0.35f, 0.3f };
        for (int e = 0; e < 3; ++e)
        {
            const size_t gap = (size_t) (gaps[e] * sr);
            for (size_t i = gap; i < total; ++i) early[i] += gains[e] * d[i - gap];
        }

        // The reverberation: noise dying away, its own for every microphone.
        std::mt19937 rng (seed * 977u + (unsigned) m);
        std::normal_distribution<float> g (0.0f, 1.0f);
        std::vector<float> ir ((size_t) (sr * rt60 * 0.9), 0.0f);
        const size_t begins = (size_t) (sr * 0.018);
        for (size_t i = begins; i < ir.size(); ++i)
            ir[i] = g (rng) * (float) std::exp (-6.9 * (double) i / (sr * rt60)) * (float) std::min (1.0, (double) (i - begins) / (sr * 0.01));
        std::vector<float> r (total, 0.0f);
        convolve (r, dry, ir);
        direct.push_back (std::move (early));
        room.push_back (std::move (r));
    }

    const auto power = [] (const std::vector<float>& v) { double p = 0.0; for (float x : v) p += (double) x * x; return p / (double) v.size(); };
    const double scale = std::sqrt (power (direct.back()) / power (room.back()) * std::pow (10.0, roomDb / 10.0));
    std::mt19937 rng (seed + 5u);
    std::normal_distribution<float> hiss (0.0f, 1.0f);
    const float hissLevel = (float) (std::sqrt (power (direct.back())) * 0.003);
    for (size_t m = 0; m < mics.size(); ++m)
    {
        auto v = std::move (direct[m]);
        for (size_t i = 0; i < total; ++i) v[i] += (float) scale * room[m][i] + hissLevel * hiss (rng);
        s.signal.push_back (std::move (v));
    }
    s.directToRoomDb = -roomDb;
    return s;
}
}
