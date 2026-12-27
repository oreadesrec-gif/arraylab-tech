#pragma once
#include "DelayEstimator.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

// The levels of the mix, read from the mix itself. Plain C++, no JUCE.
namespace arraylab
{
/** Finds how loud, and how far left or right, each track is in the mix, by comparing the mix with
    the tracks that go into it.

    What leaves every instance is known exactly; what comes out of the mixer is heard by one more
    instance on the mix bus. The bus is then taken apart: which gain, given to each of those
    outputs on each side, adds up to it best (least squares, over all frequencies at once)? Two
    microphones that hear the same music are still told apart, because they do not hear it alike.
    Reverberation, equalisers and tracks without the plugin are what is left over; they blur the
    answer a little and are not mistaken for a fader. How sure each reading is comes with it. */
class MixLearner
{
public:
    static constexpr double lowHz = 100.0, highHz = 10000.0;
    static constexpr double memory = 8.0; // seconds of music behind a reading, more or less: a fader that moves is followed

    struct Reading
    {
        bool valid = false;     // heard long enough, and surely enough
        double gain[2] {};      // what this output contributes to the left and right of the bus
        double doubt[2] {};     // give or take
    };

    void reset() { keys.clear(); frames = 0; offsetKnown = false; tried = 0; clear(); }
    int numFrames() const noexcept { return frames; }
    /** How much of the bus the tracks account for, 0..1. */
    double explained() const noexcept { return share; }
    /** How much later than the tracks the bus runs, in samples. */
    int offset() const noexcept { return lag; }

    /** One frame: the spectra of the outputs present (each known by a key) and of the two sides of
        the bus, all framed at the same place on the timeline. */
    void accumulate (const Fft& fft, double sampleRate, const std::vector<int>& outputKeys, const std::vector<const FrameSpectrum*>& outputs,
                     const FrameSpectrum& busLeft, const FrameSpectrum& busRight)
    {
        const int size = fft.size();
        if (outputKeys != keys || size != frameSize || rate != sampleRate)
        {
            keys = outputKeys;
            frameSize = size;
            rate = sampleRate;
            frames = 0;
            offsetKnown = false;
            tried = 0;
            clear();
        }
        const int n = (int) keys.size();
        const std::vector<std::complex<float>>* bus[2] = { &busLeft.bins(), &busRight.bins() };
        const int first = std::max (1, (int) (lowHz * size / rate)), last = std::min (size / 2 - 1, (int) (highHz * size / rate));

        // 1. The bus may run a little later than the tracks (the mixer's own processing, or a host
        //    that places its buses differently on the timeline): found on the sum of the tracks.
        if (! offsetKnown)
        {
            if (search.size() != (size_t) size) search.assign ((size_t) size, {});
            for (int k = first; k <= last; ++k)
            {
                std::complex<float> sum {};
                for (auto* o : outputs) sum += o->bins()[(size_t) k];
                const auto c = ((*bus[0])[(size_t) k] + (*bus[1])[(size_t) k]) * std::conj (sum);
                const float a = std::abs (c);
                if (a > 0.0f) search[(size_t) k] += c / a;
            }
            if (++tried < 6) return;
            auto found = search;
            fft.inverse (found.data());
            const int reach = size / 4;
            int at = 0;
            double most = 0.0, squares = 0.0;
            for (int l = -reach; l <= reach; ++l)
            {
                const double v = std::abs (found[(size_t) ((l + size) % size)].real());
                squares += v * v;
                if (v > most) { most = v; at = l; }
            }
            std::fill (search.begin(), search.end(), std::complex<float>());
            tried = 0;
            if (most < 8.0 * std::sqrt (squares / (2 * reach + 1))) { share = 0.0; return; } // these tracks are not in this bus
            lag = at;
            offsetKnown = true;
        }

        // 2. The bus against every output, and every output against every other, each part of the
        //    spectrum weighing the same.
        const double keep = std::exp (-(double) size / rate / memory);
        for (auto& v : among) v *= keep;
        for (auto& b : with) for (auto& v : b) v *= keep;
        for (auto& v : power) v *= keep;
        weight *= keep;
        aligned.resize ((size_t) (last - first + 1) * 2);
        const auto step = std::polar (1.0, 2.0 * kPi * lag / size);
        auto turn = std::polar (1.0, 2.0 * kPi * lag * first / size);
        for (int k = first; k <= last; ++k, turn *= step)
            for (int b = 0; b < 2; ++b)
                aligned[(size_t) ((k - first) * 2 + b)] = std::complex<float> (std::complex<double> ((*bus[b])[(size_t) k]) * turn);

        for (int lo = first; lo <= last;)
        {
            const int hi = std::min (last + 1, std::max (lo + 1, (int) (lo * 1.26))); // a third of an octave
            double loud = 0.0;
            for (int k = lo; k < hi; ++k)
                loud += std::norm (aligned[(size_t) ((k - first) * 2)]) + std::norm (aligned[(size_t) ((k - first) * 2 + 1)]);
            if (loud > 1.0e-12)
            {
                const double w = 1.0 / loud;
                for (int i = 0; i < n; ++i)
                {
                    const auto* x = outputs[(size_t) i]->bins().data();
                    for (int j = i; j < n; ++j)
                    {
                        const auto* y = outputs[(size_t) j]->bins().data();
                        double sum = 0.0;
                        for (int k = lo; k < hi; ++k) sum += (double) (x[k].real() * y[k].real() + x[k].imag() * y[k].imag());
                        among[(size_t) (i * n + j)] += w * sum;
                    }
                    for (int b = 0; b < 2; ++b)
                    {
                        double sum = 0.0;
                        for (int k = lo; k < hi; ++k)
                        {
                            const auto& z = aligned[(size_t) ((k - first) * 2 + b)];
                            sum += (double) (x[k].real() * z.real() + x[k].imag() * z.imag());
                        }
                        with[b][(size_t) i] += w * sum;
                    }
                }
                for (int b = 0; b < 2; ++b)
                    for (int k = lo; k < hi; ++k) power[b] += w * std::norm (aligned[(size_t) ((k - first) * 2 + b)]);
                weight += 1.0;
            }
            lo = hi;
        }
        ++frames;
        // An offset that no longer fits (a loop, another plugin on the bus): looked for again.
        if (frames % 16 == 0) { solve(); if (share < 0.05) { offsetKnown = false; frames = 0; clear(); } }
    }

    /** The gains, one reading per output in the order of the keys. */
    std::vector<Reading> solve()
    {
        const int n = (int) keys.size();
        std::vector<Reading> out ((size_t) n);
        if (n == 0 || frames < 8 || weight <= 0.0 || power[0] + power[1] <= 0.0) return out;

        // Outputs that are silent (muted, soloed away) have no say, and get none.
        std::vector<int> used;
        double loudest = 0.0;
        for (int i = 0; i < n; ++i) loudest = std::max (loudest, among[(size_t) (i * n + i)]);
        for (int i = 0; i < n; ++i) if (among[(size_t) (i * n + i)] > 1.0e-7 * loudest) used.push_back (i);
        const int m = (int) used.size();
        if (m == 0) return out;

        // Two outputs of one track can carry the very same thing (a mono microphone in the middle of
        // a stereo track): which of them made the left of the mix cannot be told from the sound.
        // The mixer says it: left goes left and right goes right unless there is reason to think
        // otherwise, so a crossed gain has to earn its place where a straight one does not.
        // (The keys of a track's two outputs are an even number and the next one.)
        const auto crossed = [&] (int i, int b)
        {
            const int key = keys[(size_t) i];
            return std::find (keys.begin(), keys.end(), key ^ 1) != keys.end() && key % 2 != b;
        };
        std::vector<double> scale ((size_t) m), a ((size_t) (m * m)), inverse ((size_t) (m * m), 0.0);
        for (int i = 0; i < m; ++i) scale[(size_t) i] = 1.0 / std::sqrt (among[(size_t) (used[(size_t) i] * n + used[(size_t) i])]);
        const auto raw = [&] (int i, int j) { const int p = std::min (i, j), q = std::max (i, j); return among[(size_t) (p * n + q)]; };
        // Cholesky, on the matrix scaled to ones along its diagonal.
        const auto invert = [&] (int b)
        {
            for (int i = 0; i < m; ++i)
                for (int j = 0; j < m; ++j)
                    a[(size_t) (i * m + j)] = raw (used[(size_t) i], used[(size_t) j]) * scale[(size_t) i] * scale[(size_t) j] + (i != j ? 0.0 : crossed (used[(size_t) i], b) ? 3.0e-3 : 1.0e-5);
            for (int i = 0; i < m; ++i)
                for (int j = 0; j <= i; ++j)
                {
                    double sum = a[(size_t) (i * m + j)];
                    for (int k = 0; k < j; ++k) sum -= a[(size_t) (i * m + k)] * a[(size_t) (j * m + k)];
                    a[(size_t) (i * m + j)] = i == j ? std::sqrt (std::max (sum, 1.0e-12)) : sum / a[(size_t) (j * m + j)];
                }
            for (int c = 0; c < m; ++c)
            {
                std::vector<double> v ((size_t) m, 0.0);
                v[(size_t) c] = 1.0;
                for (int i = 0; i < m; ++i) { for (int k = 0; k < i; ++k) v[(size_t) i] -= a[(size_t) (i * m + k)] * v[(size_t) k]; v[(size_t) i] /= a[(size_t) (i * m + i)]; }
                for (int i = m - 1; i >= 0; --i) { for (int k = i + 1; k < m; ++k) v[(size_t) i] -= a[(size_t) (k * m + i)] * v[(size_t) k]; v[(size_t) i] /= a[(size_t) (i * m + i)]; }
                for (int i = 0; i < m; ++i) inverse[(size_t) (i * m + c)] = v[(size_t) i];
            }
        };

        double left = 0.0;
        // How many separate observations stand behind it: music fills only part of the spectrum,
        // and neighbouring frequencies of a windowed frame repeat each other.
        const double observations = std::max (50.0, 0.1 * std::min ((double) frames, memory * rate / frameSize) * (highHz - lowHz) * frameSize / rate);
        for (int b = 0; b < 2; ++b)
        {
            invert (b);
            std::vector<double> g ((size_t) m, 0.0);
            double taken = 0.0;
            for (int i = 0; i < m; ++i)
            {
                for (int j = 0; j < m; ++j) g[(size_t) i] += inverse[(size_t) (i * m + j)] * with[b][(size_t) used[(size_t) j]] * scale[(size_t) j];
                taken += g[(size_t) i] * with[b][(size_t) used[(size_t) i]] * scale[(size_t) i];
            }
            const double rest = std::max (0.0, power[b] - taken);
            left += rest;
            for (int i = 0; i < m; ++i)
            {
                auto& r = out[(size_t) used[(size_t) i]];
                r.gain[b] = g[(size_t) i] * scale[(size_t) i];
                r.doubt[b] = std::sqrt (rest / observations * inverse[(size_t) (i * m + i)]) * scale[(size_t) i];
            }
        }
        share = std::clamp (1.0 - left / (power[0] + power[1]), 0.0, 1.0);
        for (int i : used)
        {
            auto& r = out[(size_t) i];
            const double size2 = std::hypot (r.gain[0], r.gain[1]), doubt = std::hypot (r.doubt[0], r.doubt[1]);
            r.valid = share >= 0.2 && doubt < std::max (0.25 * size2, 0.03);
        }
        return out;
    }

private:
    void clear()
    {
        const size_t n = keys.size();
        among.assign (n * n, 0.0);
        for (auto& b : with) b.assign (n, 0.0);
        power[0] = power[1] = weight = share = 0.0;
        search.clear();
    }

    std::vector<int> keys;
    int frameSize = 0, frames = 0, tried = 0, lag = 0;
    double rate = 0.0, weight = 0.0, share = 0.0;
    bool offsetKnown = false;
    std::vector<std::complex<float>> search, aligned;
    std::vector<double> among, with[2];
    double power[2] {};
};
}
