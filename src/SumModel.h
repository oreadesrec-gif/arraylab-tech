#pragma once
#include "Clarity.h"
#include "DelayEstimator.h"
#include "PhaseTurn.h"
#include <algorithm>
#include <complex>
#include <vector>

// The sum of all the microphones, known before it is heard. Plain C++, no JUCE.
namespace arraylab
{
/** What every two channels that reach the mix have in common, frequency by frequency, averaged
    over the music analysed. With it the power of their sum can be worked out for any delay,
    polarity, phase and gain given to each of them: what a treatment does to the sum is known
    without playing a note of it again. Kept up to a few kilohertz, where microphones still
    share something. */
class SumModel
{
public:
    static constexpr int maxChannels = 32;
    static constexpr double topHz = 8000.0;

    void reset (int frameSize, double sampleRate)
    {
        size = frameSize;
        rate = sampleRate;
        numFrames = 0;
        numBins = frameSize > 0 && sampleRate > 0.0 ? std::min (frameSize / 2 + 1, (int) (topHz * frameSize / sampleRate) + 1) : 0;
        keys.clear(); own.clear(); seen.clear(); shared.clear(); together.clear();
    }
    bool matches (int frameSize, double sampleRate) const noexcept { return size == frameSize && rate == sampleRate; }

    /** A channel is known by a key of the caller's; `index` adds it if it is new (-1: no room left). */
    int find (int key) const noexcept
    {
        for (size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return (int) i;
        return -1;
    }
    int index (int key)
    {
        if (const int i = find (key); i >= 0) return i;
        if ((int) keys.size() >= maxChannels || numBins == 0) return -1;
        keys.push_back (key);
        own.emplace_back ((size_t) numBins, 0.0f);
        seen.push_back (0);
        shared.resize (keys.size() * (keys.size() - 1) / 2);
        together.resize (shared.size(), 0);
        return (int) keys.size() - 1;
    }

    /** One frame of music: the spectra of the channels present, all framed at the same moment. */
    void accumulate (const int* channel, const FrameSpectrum* const* spectra, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& x = spectra[i]->bins();
            auto& p = own[(size_t) channel[i]];
            for (int k = 0; k < numBins; ++k) p[(size_t) k] += std::norm (x[(size_t) k]);
            ++seen[(size_t) channel[i]];
        }
        for (int i = 0; i < count; ++i)
            for (int j = i + 1; j < count; ++j)
            {
                if (channel[i] == channel[j]) continue;
                const bool swap = channel[i] > channel[j];
                const int lo = swap ? channel[j] : channel[i], hi = swap ? channel[i] : channel[j];
                const auto& a = spectra[swap ? j : i]->bins();
                const auto& b = spectra[swap ? i : j]->bins();
                auto& s = shared[pair (lo, hi)];
                if (s.empty()) s.assign ((size_t) numBins, {});
                for (int k = 0; k < numBins; ++k) s[(size_t) k] += a[(size_t) k] * std::conj (b[(size_t) k]);
                ++together[pair (lo, hi)];
            }
        ++numFrames;
    }

    int frames() const noexcept   { return numFrames; }
    int channels() const noexcept { return (int) keys.size(); }
    int bins() const noexcept     { return numBins; }
    double hz (int bin) const noexcept { return size > 0 ? bin * rate / size : 0.0; }

    /** The mean of X_c conj(X_d) at one frequency: a channel's own power when c == d. */
    std::complex<double> between (int c, int d, int bin) const noexcept
    {
        if (c == d)
            return seen[(size_t) c] > 0 ? (double) own[(size_t) c][(size_t) bin] / seen[(size_t) c] : 0.0;
        const auto p = pair (std::min (c, d), std::max (c, d));
        if (shared[p].empty() || together[p] == 0) return {};
        const std::complex<double> v (shared[p][(size_t) bin]);
        return (c < d ? v : std::conj (v)) / (double) together[p];
    }

private:
    static size_t pair (int lo, int hi) noexcept { return (size_t) (hi * (hi - 1) / 2 + lo); }

    int size = 0, numBins = 0, numFrames = 0;
    double rate = 0.0;
    std::vector<int> keys, seen, together;
    std::vector<std::vector<float>> own;
    std::vector<std::vector<std::complex<float>>> shared;
};

/** One channel's way into the mix. */
struct SumPath
{
    int channel = -1;       // its index in the model
    int mic = -1;           // the microphone it belongs to (the caller's numbering); -1: not ours to touch (main array, a strip switched off)
    double before[2] {};    // what it sends to the left and right buses as recorded
    double after[2] {};     // ...and as treated: polarity, pan and level included
    double delay[2] {};     // its delay on each bus, in samples
    PhaseTurn stage;        // its phase stage, if it has one
};

/** The model read for one treatment, laid out by 1/12 octave: for every two paths, what they
    share once each is delayed, turned and panned as it is. What is still free is what each
    microphone may be given on top: a phase by frequency, and cuts. */
struct SumBands
{
    int paths = 0;
    std::vector<int> mic;                              // per path
    std::vector<std::complex<double>> treated[2];      // per bus: [band][path][path]
    double recorded[kFineBands] {};                    // power of the sum as recorded, the two buses together
    double parts[kFineBands] {};                       // power of the parts as treated, taken one by one: the sum of strangers
    bool has[kFineBands] {};

    void build (const SumModel& model, const std::vector<SumPath>& way, double sampleRate)
    {
        paths = (int) way.size();
        mic.resize (way.size());
        for (size_t i = 0; i < way.size(); ++i) mic[i] = way[i].mic;
        for (auto& t : treated) t.assign ((size_t) (kFineBands * paths * paths), {});
        std::fill (std::begin (recorded), std::end (recorded), 0.0);
        std::fill (std::begin (parts), std::end (parts), 0.0);
        std::fill (std::begin (has), std::end (has), false);

        std::vector<std::complex<double>> turned ((size_t) (2 * paths));
        for (int k = 1; k < model.bins(); ++k)
        {
            const double hz = model.hz (k);
            const int b = (int) std::lround (bandPosition (hz));
            if (hz < 28.0 || b < 0 || b >= kFineBands) continue;
            has[b] = true;
            for (int c = 0; c < paths; ++c)
            {
                const auto stage = way[(size_t) c].stage.active ? phaseTurnResponse (way[(size_t) c].stage, hz, sampleRate) : std::complex<double> (1.0, 0.0);
                for (int bus = 0; bus < 2; ++bus)
                    turned[(size_t) (2 * c + bus)] = way[(size_t) c].after[bus] * stage * std::polar (1.0, -2.0 * kPi * hz * way[(size_t) c].delay[bus] / sampleRate);
            }
            for (int c = 0; c < paths; ++c)
                for (int d = c; d < paths; ++d)
                {
                    const auto s = model.between (way[(size_t) c].channel, way[(size_t) d].channel, k);
                    for (int bus = 0; bus < 2; ++bus)
                    {
                        const auto v = turned[(size_t) (2 * c + bus)] * std::conj (turned[(size_t) (2 * d + bus)]) * s;
                        treated[bus][at (b, c, d)] += v;
                        if (d != c) treated[bus][at (b, d, c)] += std::conj (v);
                        else        parts[b] += v.real();
                        recorded[b] += (d != c ? 2.0 : 1.0) * way[(size_t) c].before[bus] * way[(size_t) d].before[bus] * s.real();
                    }
                }
        }
    }

    size_t at (int band, int c, int d) const noexcept { return (size_t) ((band * paths + c) * paths + d); }

    /** Power of the sum in one band, each path given a factor of its own on top of the treatment. */
    double power (int band, const std::complex<double>* factor) const noexcept
    {
        double total = 0.0;
        for (int bus = 0; bus < 2; ++bus)
            for (int c = 0; c < paths; ++c)
            {
                std::complex<double> row {};
                for (int d = 0; d < paths; ++d) row += std::conj (factor[d]) * treated[bus][at (band, c, d)];
                total += (factor[c] * row).real();
            }
        return total;
    }
};

/** The phase to take out of one microphone in each 1/12 octave (radians). */
struct SumTurn { float takeOut[kFineBands] {}; };

/** Phase by frequency, for the sum as a whole.

    Each microphone is turned, band by band, towards everything else that reaches the mix: the
    main array and the other microphones as they stand. Two rules keep it honest. The phase is
    read a third of an octave at a time, so that it moves gently with frequency: a correction
    that leaps from one band to the next is a filter that rings, and a click through it comes
    out smeared. And it is applied only where the microphone is like something else in the mix
    (the main array, or another microphone): where it shares next to nothing with any of them,
    turning it gains nothing, and nothing is done. Nor is anything done where the phase does not
    agree with itself across that third of an octave: through a room two microphones can be
    alike and yet stand at a different angle every few hertz, and following that is ringing. */
inline void solveSumPhase (const SumBands& sb, int numMics, const std::vector<bool>& corrected, std::vector<SumTurn>& out)
{
    constexpr int reach = 12;
    constexpr double sigma = 4.0, alike = 0.15, wholly = 0.45; // a third of an octave; how alike before anything is done, and before everything is
    constexpr double torn = 0.3, agreed = 0.7;                 // how far the phase must agree with itself across that third of an octave
    out.assign ((size_t) numMics, {});

    // Who each microphone can be like: every other microphone, and what is not ours to touch
    // (the main array) taken as one. Their own power does not depend on how they are turned.
    const int kin = numMics + 1;
    const auto who = [&] (int path) { return sb.mic[(size_t) path] + 1; };
    std::vector<double> own ((size_t) (kin * kFineBands), 0.0);
    for (int b = 0; b < kFineBands; ++b)
        if (sb.has[b])
            for (int bus = 0; bus < 2; ++bus)
                for (int c = 0; c < sb.paths; ++c)
                    for (int d = 0; d < sb.paths; ++d)
                        if (who (c) == who (d))
                            own[(size_t) (who (c) * kFineBands + b)] += sb.treated[bus][sb.at (b, c, d)].real();

    std::vector<std::complex<double>> factor ((size_t) sb.paths, { 1.0, 0.0 });
    std::vector<std::complex<double>> pull ((size_t) (kin * kFineBands));
    double window[2 * reach + 1];
    for (int i = -reach; i <= reach; ++i) window[i + reach] = std::exp (-0.5 * (i / sigma) * (i / sigma));

    // The same window leaning along a slope: for a leftover delay of so many milliseconds, what
    // each neighbouring band must be turned back by to be read with the band in the middle.
    constexpr int slopes = 31;
    constexpr double mostMs = 0.3;
    std::vector<std::complex<double>> lean ((size_t) (slopes * kFineBands * (2 * reach + 1)));
    for (int t = 0; t < slopes; ++t)
        for (int b = 0; b < kFineBands; ++b)
            for (int i = -reach; i <= reach; ++i)
            {
                const double seconds = 0.001 * mostMs * (t - slopes / 2) / (slopes / 2);
                lean[(size_t) ((t * kFineBands + b) * (2 * reach + 1) + i + reach)]
                    = window[i + reach] * std::polar (1.0, 2.0 * kPi * (bandFrequency (b + i) - bandFrequency (b)) * seconds);
            }
    std::vector<std::complex<double>> total ((size_t) kFineBands);
    std::vector<float> next ((size_t) kFineBands);

    for (int sweep = 0; sweep < 4; ++sweep)
        for (int m = 0; m < numMics; ++m)
        {
            if (! corrected[(size_t) m]) continue;
            std::fill (pull.begin(), pull.end(), std::complex<double>());
            for (int b = 0; b < kFineBands; ++b)
            {
                if (! sb.has[b]) continue;
                for (int c = 0; c < sb.paths; ++c)
                    factor[(size_t) c] = sb.mic[(size_t) c] >= 0 ? std::polar (1.0, -(double) out[(size_t) sb.mic[(size_t) c]].takeOut[b]) : std::complex<double> (1.0, 0.0);
                for (int bus = 0; bus < 2; ++bus)
                    for (int c = 0; c < sb.paths; ++c)
                        if (sb.mic[(size_t) c] == m)
                            for (int d = 0; d < sb.paths; ++d)
                                if (sb.mic[(size_t) d] != m)
                                    pull[(size_t) (who (d) * kFineBands + b)] += std::conj (factor[(size_t) d]) * sb.treated[bus][sb.at (b, c, d)];
            }
            // What is left of a delay (two microphones on one instrument a few samples apart, a
            // wide source) is a phase that climbs steadily with frequency: read flat across a
            // third of an octave it would cancel itself and be taken for disagreement. So each
            // band is read along the slope that suits it best, a touch of delay either way.
            for (int b = 0; b < kFineBands; ++b)
            {
                total[(size_t) b] = {};
                for (int e = 0; e < kin; ++e)
                    if (e != m + 1) total[(size_t) b] += pull[(size_t) (e * kFineBands + b)];
            }
            for (int b = 0; b < kFineBands; ++b)
            {
                double mine = 0.0, weights = 0.0, likeness = 0.0, lengths = 0.0;
                for (int i = -reach; i <= reach; ++i)
                    if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                    {
                        mine += window[i + reach] * own[(size_t) ((m + 1) * kFineBands + nb)];
                        weights += window[i + reach];
                        lengths += window[i + reach] * std::abs (total[(size_t) nb]);
                    }
                const auto read = [&] (int t)
                {
                    std::complex<double> z {};
                    for (int i = -reach; i <= reach; ++i)
                        if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                            z += lean[(size_t) ((t * kFineBands + b) * (2 * reach + 1) + i + reach)] * total[(size_t) nb];
                    return z;
                };
                // Read flat first: that has the benefit of the doubt, a slope must do clearly better.
                int slope = slopes / 2;
                auto whole = read (slope);
                const double level = std::abs (whole);
                for (int t = 0; t < slopes; ++t)
                    if (const auto z = read (t); t != slopes / 2 && std::abs (z) > 1.1 * level && std::abs (z) > std::abs (whole))
                    {
                        whole = z;
                        slope = t;
                    }
                if (weights > 0.5 && mine > 0.0)
                    for (int e = 0; e < kin; ++e)
                    {
                        if (e == m + 1) continue;
                        std::complex<double> p {};
                        double theirs = 0.0;
                        for (int i = -reach; i <= reach; ++i)
                            if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                            {
                                p += lean[(size_t) ((slope * kFineBands + b) * (2 * reach + 1) + i + reach)] * pull[(size_t) (e * kFineBands + nb)];
                                theirs += window[i + reach] * own[(size_t) (e * kFineBands + nb)];
                            }
                        if (theirs > 0.0) likeness = std::max (likeness, std::abs (p) / std::sqrt (mine * theirs));
                    }
                double amount = std::clamp ((likeness - alike) / (wholly - alike), 0.0, 1.0);
                amount = amount * amount * (3.0 - 2.0 * amount);
                double steady = lengths > 0.0 ? std::clamp ((std::abs (whole) / lengths - torn) / (agreed - torn), 0.0, 1.0) : 0.0;
                amount *= steady * steady * (3.0 - 2.0 * steady);
                // Turning the microphone by -arg(whole) makes what it shares with the rest add in full.
                next[(size_t) b] = (float) (std::arg (whole) * amount);
            }
            std::copy (next.begin(), next.end(), out[(size_t) m].takeOut);
        }
}

/** Cuts, register by register, in the manner of Clarity. */
struct SumCuts { float db[Clarity::numBands] {}; };

/** Keeping the balance.

    Lined up, microphones that share their lows add them in phase: the sum gains several
    decibels at the bottom that no microphone has on its own, and sounds thick. Here that excess
    is taken back off, register by register, from the microphones that bring it, each in
    proportion to its part in it: a microphone that shares nothing with the others is left alone.

    The yardstick is how the microphones add up: the power of the sum against the power of its
    parts taken one by one, the sum of strangers. No register may add up more than the top of
    the spectrum does (above the last of the cuts). Microphones that are alike all the way up
    add up louder everywhere, and that is the fader's business: what is kept is the balance,
    not the level. And it is kept against the microphones themselves, not against the accidents
    of the recording: lows that cancelled as recorded and add up once lined up are lows regained.

    `given` holds what each microphone already carries (the user's Clarity); `carried`, for each
    microphone and band (numMics x kFineBands), what its phase by frequency really does to it,
    filter and all; `amount` (0..1) how much of the excess is wanted off: coherence comes first,
    the compensation is the user's to dose. `excessBefore` and `excessAfter` receive, per register,
    how far the sum piles up beyond the top of the spectrum without and with the cuts, in dB. */
inline void solveBalance (const SumBands& sb, int numMics, const std::vector<bool>& adjustable, const std::vector<std::complex<double>>& carried,
                          const std::vector<SumCuts>& given, double sampleRate, double amount, std::vector<SumCuts>& out,
                          double* excessBefore = nullptr, double* excessAfter = nullptr)
{
    constexpr int registers = Clarity::numBands;
    out.assign ((size_t) numMics, {});
    const auto inRegister = [] (int c, int b)
    {
        const double hz = bandFrequency (b), lo = c == 0 ? 40.0 : Clarity::centre[c] / std::sqrt (2.0), hi = Clarity::centre[c] * std::sqrt (2.0);
        return hz >= lo && hz < hi;
    };

    // The sum band by band, microphone by microphone rather than path by path (the two capsules
    // of a pair carry the same cuts): entity 0 is everything that is not ours to touch.
    const int kin = numMics + 1;
    std::vector<std::complex<double>> shared ((size_t) (kFineBands * kin * kin));
    for (int b = 0; b < kFineBands; ++b)
        if (sb.has[b])
            for (int bus = 0; bus < 2; ++bus)
                for (int p = 0; p < sb.paths; ++p)
                    for (int d = 0; d < sb.paths; ++d)
                        shared[(size_t) ((b * kin + sb.mic[(size_t) p] + 1) * kin + sb.mic[(size_t) d] + 1)] += sb.treated[bus][sb.at (b, p, d)];

    // What each microphone carries in each band: its phase by frequency, and its cuts, five small
    // filters whose effect is worked out afresh at every trial.
    std::vector<std::complex<double>> z ((size_t) kFineBands), factor ((size_t) (kin * kFineBands), { 1.0, 0.0 });
    for (int b = 0; b < kFineBands; ++b)
        z[(size_t) b] = std::polar (1.0, -2.0 * kPi * bandFrequency (b) / sampleRate);
    double depth[registers] {};                              // how far each register is cut, 0..1, for the microphone most involved
    std::vector<double> part ((size_t) (numMics * registers), 0.0); // each microphone's share of that, 0..1
    const auto shape = [&]
    {
        for (int m = 0; m < numMics; ++m)
        {
            Clarity::Section section[registers];
            bool active[registers];
            for (int c = 0; c < registers; ++c)
            {
                const double total = (double) given[(size_t) m].db[c] - depth[c] * Clarity::mostDb * part[(size_t) (m * registers + c)];
                active[c] = std::abs (total) >= 0.01;
                if (active[c]) section[c] = Clarity::section (c, total, sampleRate);
            }
            for (int b = 0; b < kFineBands; ++b)
            {
                if (! sb.has[b]) continue;
                auto h = carried[(size_t) (m * kFineBands + b)];
                for (int c = 0; c < registers; ++c)
                    if (active[c])
                    {
                        const auto& q = section[c];
                        const auto w = z[(size_t) b];
                        h *= (q.b0 + q.b1 * w + q.b2 * w * w) / (1.0 + q.a1 * w + q.a2 * w * w);
                    }
                factor[(size_t) ((m + 1) * kFineBands + b)] = h;
            }
        }
    };
    const auto powerAt = [&] (int b)
    {
        double total = 0.0;
        for (int m = 0; m < kin; ++m)
        {
            std::complex<double> row {};
            for (int n = 0; n < kin; ++n) row += std::conj (factor[(size_t) (n * kFineBands + b)]) * shared[(size_t) ((b * kin + m) * kin + n)];
            total += (factor[(size_t) (m * kFineBands + b)] * row).real();
        }
        return total;
    };

    // The mark: what the top of the spectrum adds up to, above the last of the cuts.
    shape();
    double target[registers] {};
    {
        double now = 0.0, then = 0.0;
        for (int b = 0; b < kFineBands; ++b)
            if (sb.has[b] && bandFrequency (b) >= Clarity::centre[registers - 1] * std::sqrt (2.0)) { now += powerAt (b); then += sb.parts[b]; }
        const double above = then > 0.0 && now > 0.0 ? std::clamp (now / then, 0.8, 4.0) : 1.0;
        for (int c = 0; c < registers; ++c)
            for (int b = 0; b < kFineBands; ++b)
                if (sb.has[b] && inRegister (c, b)) target[c] += above * sb.parts[b];
    }
    const auto excess = [&] (int c)
    {
        double total = 0.0;
        for (int b = 0; b < kFineBands; ++b)
            if (sb.has[b] && inRegister (c, b)) total += powerAt (b);
        return target[c] > 0.0 && total > 0.0 ? 10.0 * std::log10 (total / target[c]) : 0.0;
    };
    double before[registers];
    for (int c = 0; c < registers; ++c) before[c] = excess (c);
    if (excessBefore != nullptr) std::copy (before, before + registers, excessBefore);

    // Each microphone's part in what piles up in a register: what its being there adds to the sum
    // beyond its own power, through what it shares with everything else. The one most involved is
    // cut by the full depth, the others in proportion; a part many times smaller than the largest
    // is as likely chance as kinship, and is left alone.
    for (int c = 0; c < registers; ++c)
    {
        double most = 0.0;
        std::vector<double> here ((size_t) numMics, 0.0);
        for (int m = 0; m < numMics; ++m)
        {
            if (! adjustable[(size_t) m]) continue;
            for (int b = 0; b < kFineBands; ++b)
                if (sb.has[b] && inRegister (c, b))
                    for (int n = 0; n < kin; ++n)
                        if (n != m + 1)
                            here[(size_t) m] += 2.0 * (factor[(size_t) ((m + 1) * kFineBands + b)] * std::conj (factor[(size_t) (n * kFineBands + b)])
                                                       * shared[(size_t) ((b * kin + m + 1) * kin + n)]).real();
            most = std::max (most, here[(size_t) m]);
        }
        for (int m = 0; m < numMics; ++m)
            part[(size_t) (m * registers + c)] = most > 0.0 && here[(size_t) m] >= 0.12 * most ? here[(size_t) m] / most : 0.0;
    }
    // A microphone's part does not leap from one register to the next: read with its neighbours,
    // so that what is cut from it is a gentle slope and not one band dug out on its own.
    for (int m = 0; m < numMics; ++m)
    {
        double raw[registers];
        for (int c = 0; c < registers; ++c) raw[c] = part[(size_t) (m * registers + c)];
        for (int c = 0; c < registers; ++c)
            part[(size_t) (m * registers + c)] = 0.25 * raw[std::max (c - 1, 0)] + 0.5 * raw[c] + 0.25 * raw[std::min (c + 1, registers - 1)];
    }

    // The depths, all registers at once. Neighbouring filters overlap, so many sets of cuts give
    // the same sum: of those, the gentlest is wanted, one that moves little from a register to
    // the next and cuts no more than it must. Every register is brought to the mark (neither
    // above nor below), each depth in turn, until nothing moves.
    const auto cost = [&]
    {
        shape();
        double total = 0.0;
        for (int c = 0; c < registers; ++c)
        {
            const double e = excess (c);
            total += (before[c] > 0.1 || e < 0.0 ? e * e : 0.0)                              // a register that never piled up is not chased
                     + 0.02 * depth[c] * depth[c] * Clarity::mostDb * Clarity::mostDb / 16.0  // no more than it must
                     + (c + 1 < registers ? 1.5 * (depth[c] - depth[c + 1]) * (depth[c] - depth[c + 1]) : 0.0); // gently from one to the next
        }
        return total;
    };
    for (int sweep = 0; sweep < 8; ++sweep)
        for (int c = registers - 1; c >= 0; --c)
        {
            bool any = false;
            for (int m = 0; m < numMics; ++m) any |= part[(size_t) (m * registers + c)] > 0.0;
            if (! any) { depth[c] = 0.0; continue; }
            double lo = 0.0, hi = 1.0;
            const double golden = 0.6180339887;
            double a = hi - golden * (hi - lo), b2 = lo + golden * (hi - lo);
            depth[c] = a;  double fa = cost();
            depth[c] = b2; double fb = cost();
            for (int step = 0; step < 12; ++step)
            {
                if (fa < fb) { hi = b2; b2 = a; fb = fa; a = hi - golden * (hi - lo); depth[c] = a; fa = cost(); }
                else         { lo = a; a = b2; fa = fb; b2 = lo + golden * (hi - lo); depth[c] = b2; fb = cost(); }
            }
            depth[c] = 0.5 * (lo + hi);
            if (depth[c] < 0.01) depth[c] = 0.0;
        }

    for (auto& d : depth) d *= std::clamp (amount, 0.0, 1.0);
    shape();
    for (int m = 0; m < numMics; ++m)
        for (int c = 0; c < registers; ++c)
            out[(size_t) m].db[c] = (float) (-depth[c] * Clarity::mostDb * part[(size_t) (m * registers + c)]);
    for (int c = 0; c < registers && excessAfter != nullptr; ++c)
        excessAfter[c] = excess (c);
}
}
