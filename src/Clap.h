#pragma once
#include "Fft.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

// Hand claps, measured apart from the music. Plain C++, no JUCE.
namespace arraylab
{
/** What a set of claps says of one microphone against a reference.

    A clap is what the analysis of the music never has: one click, from one known place. Its
    arrival is read to a fraction of a sample, clap by clap. What it tells is the path from that
    place and no other: a piano is two metres wide, and its notes do not all leave from where
    the hands were. Set beside what the music gave, it is a second opinion, not a verdict. */
struct ClapMeasure
{
    int count = 0;          // claps found in both
    double lag = 0.0;       // the microphone against the reference, in samples (> 0: it hears the clap later): the middle one of the claps
    double spread = 0.0;    // how far the claps stand either side of it, in samples
    int polarity = 1;
    double quality = 0.0;   // how alike the clap is in the two, 0..1
    bool valid() const noexcept { return count > 0; }
};

/** Finds the claps in a stretch of audio: a click that stands twenty decibels clear of what came
    just before it, and is the loudest thing for 60 ms either side. `at` receives where each one
    starts (its leading edge), for those that start in [from, to). */
inline void findClaps (const float* x, int n, double sampleRate, int from, int to, std::vector<int>& at)
{
    at.clear();
    const int block = std::max (1, (int) std::lround (0.0005 * sampleRate)); // half a millisecond
    const int blocks = n / block, before = 200, clear = 4, around = 120;
    if (blocks < before + clear + 2) return;
    std::vector<float> level ((size_t) blocks, 0.0f);
    // A click lives in the highs: the level is read on the difference from one sample to the next.
    for (int k = 0; k < blocks; ++k)
        for (int i = std::max (1, k * block); i < (k + 1) * block; ++i)
            level[(size_t) k] = std::max (level[(size_t) k], std::abs (x[i] - x[i - 1]));

    double sum = 0.0;
    for (int j = 0; j < before; ++j) sum += level[(size_t) j];
    for (int k = before + clear; k < blocks; ++k)
    {
        // The hundred milliseconds that came before, leaving out the last two.
        const double usual = sum / before;
        sum += level[(size_t) (k - clear)] - level[(size_t) (k - clear - before)];
        const float here = level[(size_t) k];
        if (here < 1.0e-4f || here < 10.0 * usual) continue;
        bool loudest = true;
        for (int j = std::max (0, k - around); j < std::min (blocks, k + around + 1) && loudest; ++j)
            loudest = level[(size_t) j] < here || j == k || (j > k && level[(size_t) j] <= here);
        if (! loudest) continue;
        // Where it starts: the first step, in the few milliseconds up to its loudest, a quarter as large.
        for (int i = std::max (1, (k - 6) * block); i < (k + 1) * block; ++i)
            if (std::abs (x[i] - x[i - 1]) >= 0.25f * here)
            {
                if (i >= from && i < to) at.push_back (i);
                break;
            }
    }
}

/** One clap of the reference, looked for in a microphone. The clap as the reference heard it
    (a millisecond before its start to five after) is slid along the microphone's signal; where
    the two are most alike is where the clap reached it. Of several places nearly as alike, the
    first counts: the sound that came straight, not its reflections. */
class ClapMatcher
{
public:
    explicit ClapMatcher (int frameSize)
        : fft (frameSize), n (frameSize), shape ((size_t) frameSize), heard ((size_t) frameSize), together ((size_t) frameSize), energy ((size_t) frameSize + 1) {}

    int size() const noexcept { return n; }

    /** `reference` holds frameSize samples, the clap starting at `clapAt`. */
    void setReference (const float* reference, int clapAt, double sampleRate)
    {
        rate = sampleRate;
        lo = std::max (0, clapAt - (int) std::lround (0.001 * sampleRate));
        hi = std::min (n - 1, clapAt + (int) std::lround (0.005 * sampleRate));
        const int fade = std::max (1, (int) std::lround (0.0005 * sampleRate));
        std::fill (shape.begin(), shape.end(), std::complex<float>());
        for (int i = lo; i <= hi; ++i)
        {
            const double in = std::min (1.0, (i - lo + 1) / (double) fade), out = std::min (1.0, (hi - i + 1) / (double) fade);
            shape[(size_t) i] = (float) (reference[i] * (0.5 - 0.5 * std::cos (kPi * in)) * (0.5 - 0.5 * std::cos (kPi * out)));
        }
        fft.forward (shape.data());
        double total = 0.0;
        for (int k = 0; k < n; ++k)
        {
            shape[(size_t) k] *= (float) band (k);
            total += std::norm (shape[(size_t) k]);
        }
        shapeEnergy = total / n;
    }

    /** `target` holds frameSize samples framed at the same moment as the reference. `lag` is
        where the clap shows in it, against where it shows in the reference, in samples. */
    bool match (const float* target, double minLag, double maxLag, double& lag, double& quality, int& polarity)
    {
        if (shapeEnergy <= 0.0) return false;
        for (int i = 0; i < n; ++i) heard[(size_t) i] = target[i];
        fft.forward (heard.data());
        for (int k = 0; k < n; ++k)
        {
            heard[(size_t) k] *= (float) band (k);
            together[(size_t) k] = std::conj (shape[(size_t) k]) * heard[(size_t) k];
        }
        fft.inverse (heard.data());     // the microphone as the clap is listened for: its highs and mids
        fft.inverse (together.data());  // how far the clap and the microphone agree, at every lag
        energy[0] = 0.0;
        for (int i = 0; i < n; ++i) energy[(size_t) i + 1] = energy[(size_t) i] + (double) heard[(size_t) i].real() * heard[(size_t) i].real();

        const int first = std::max ((int) std::ceil (minLag), -lo), last = std::min ((int) std::floor (maxLag), n - 1 - hi);
        if (last - first < 2) return false;
        const auto alike = [&] (int l)
        {
            const double there = energy[(size_t) (hi + l + 1)] - energy[(size_t) (lo + l)];
            return there > 0.0 ? (double) together[(size_t) ((l + n) % n)].real() / std::sqrt (shapeEnergy * there) : 0.0;
        };
        int best = first;
        double most = 0.0, squares = 0.0;
        for (int l = first; l <= last; ++l)
        {
            const double v = std::abs (alike (l));
            squares += v * v;
            if (v > most) { most = v; best = l; }
        }
        // Over thousands of lags chance alone finds some likeness somewhere: the clap is there
        // only if that place stands well clear of what the rest of the search shows.
        if (most < 0.25 || most < 5.5 * std::sqrt (squares / (last - first + 1))) return false;
        // The first place nearly as alike, in the 20 ms before the best: the sound that came straight.
        const double sign = alike (best) < 0.0 ? -1.0 : 1.0;
        for (int l = std::max (first + 1, best - (int) (0.02 * rate)); l < best; ++l)
            if (const double v = sign * alike (l); v >= 0.85 * most && v >= sign * alike (l - 1) && v >= sign * alike (l + 1))
            {
                best = l;
                break;
            }
        // Between two samples, by the curve through the three values around the top.
        double fraction = 0.0;
        if (best > first && best < last)
        {
            const double a = sign * alike (best - 1), b = sign * alike (best), c = sign * alike (best + 1), bend = a - 2.0 * b + c;
            if (bend < 0.0) fraction = std::clamp (0.5 * (a - c) / bend, -0.5, 0.5);
        }
        lag = best + fraction;
        quality = sign * alike (best);
        polarity = sign < 0.0 ? -1 : 1;
        return true;
    }

private:
    /** What is listened to: 400 Hz to 10 kHz, where a clap is a click and a room is not yet a blur. */
    double band (int k) const noexcept
    {
        const double hz = std::min (k, n - k) * rate / n;
        return std::clamp ((hz - 200.0) / 200.0, 0.0, 1.0) * std::clamp ((12000.0 - hz) / 2000.0, 0.0, 1.0);
    }

    Fft fft;
    int n, lo = 0, hi = 0;
    double rate = 48000.0, shapeEnergy = 0.0;
    std::vector<std::complex<float>> shape, heard, together;
    std::vector<double> energy;
};

/** The claps of one microphone against one reference, as they come in. */
class ClapCollector
{
public:
    void clear() { lags.clear(); likeness.clear(); signs = 0; }
    void add (double lag, double quality, int polarity)
    {
        if (lags.size() >= 256) return;
        lags.push_back (lag);
        likeness.push_back (quality);
        signs += polarity;
    }
    ClapMeasure measure() const
    {
        ClapMeasure m;
        if (lags.empty()) return m;
        auto sorted = lags;
        std::sort (sorted.begin(), sorted.end());
        m.count = (int) sorted.size();
        m.lag = sorted.size() % 2 == 1 ? sorted[sorted.size() / 2] : 0.5 * (sorted[sorted.size() / 2 - 1] + sorted[sorted.size() / 2]);
        m.spread = 0.5 * (sorted.back() - sorted.front());
        m.polarity = signs < 0 ? -1 : 1;
        for (double q : likeness) m.quality += q / (double) likeness.size();
        return m;
    }

private:
    std::vector<double> lags, likeness;
    int signs = 0;
};
}
