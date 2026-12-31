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

    /** Adds what another stretch of the same music holds. */
    void add (const SumModel& other)
    {
        if (other.numFrames == 0) return;
        if (! matches (other.size, other.rate)) { if (numFrames > 0) return; reset (other.size, other.rate); }
        std::vector<int> here;
        for (int key : other.keys) here.push_back (index (key));
        for (size_t c = 0; c < here.size(); ++c)
        {
            if (here[c] < 0) continue;
            for (int k = 0; k < numBins; ++k) own[(size_t) here[c]][(size_t) k] += other.own[c][(size_t) k];
            seen[(size_t) here[c]] += other.seen[c];
            for (size_t d = 0; d < c; ++d)
            {
                const auto& from = other.shared[pair ((int) d, (int) c)];
                if (here[d] < 0 || from.empty()) continue;
                const bool swap = here[d] > here[c];
                auto& to = shared[pair (std::min (here[c], here[d]), std::max (here[c], here[d]))];
                if (to.empty()) to.assign ((size_t) numBins, {});
                for (int k = 0; k < numBins; ++k) to[(size_t) k] += swap ? std::conj (from[(size_t) k]) : from[(size_t) k];
                together[pair (std::min (here[c], here[d]), std::max (here[c], here[d]))] += other.together[pair ((int) d, (int) c)];
            }
        }
        numFrames += other.numFrames;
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

/** The music in stretches, each a sum model of its own: what holds for every one of them can be
    told from what belongs to one passage. A handful at most: once there are too many, neighbours
    are joined two by two and the stretches grow twice as long. */
class SumStretches
{
public:
    void reset() { parts.clear(); length = 4; }
    void accumulate (int frameSize, double sampleRate, const int* keys, const FrameSpectrum* const* spectra, int count)
    {
        if (! parts.empty() && ! parts.front().matches (frameSize, sampleRate)) reset();
        if (parts.empty() || parts.back().frames() >= length)
        {
            if ((int) parts.size() >= (count <= 16 ? 10 : 6))
            {
                std::vector<SumModel> joined;
                for (size_t i = 0; i < parts.size(); i += 2)
                {
                    joined.push_back (std::move (parts[i]));
                    if (i + 1 < parts.size()) joined.back().add (parts[i + 1]);
                }
                parts = std::move (joined);
                length *= 2;
            }
            if (parts.empty() || parts.back().frames() >= length)
            {
                parts.emplace_back();
                parts.back().reset (frameSize, sampleRate);
            }
        }
        int channel[SumModel::maxChannels], present = 0;
        const FrameSpectrum* there[SumModel::maxChannels];
        for (int i = 0; i < count && present < SumModel::maxChannels; ++i)
            if (const int c = parts.back().index (keys[i]); c >= 0) { channel[present] = c; there[present++] = spectra[i]; }
        parts.back().accumulate (channel, there, present);
    }
    int frames() const noexcept { int n = 0; for (auto& p : parts) n += p.frames(); return n; }
    /** All of it together. */
    SumModel whole() const { SumModel m; for (auto& p : parts) m.add (p); return m; }
    /** The stretches long enough to be asked on their own. */
    std::vector<const SumModel*> list() const
    {
        std::vector<const SumModel*> out;
        for (auto& p : parts) if (p.frames() >= std::max (3, length / 2)) out.push_back (&p);
        return out;
    }

private:
    std::vector<SumModel> parts;
    int length = 4;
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
    double averages[kFineBands] {};                    // how many separate readings stand behind each band (0: exact)

    void build (const SumModel& model, const std::vector<SumPath>& way, double sampleRate)
    {
        paths = (int) way.size();
        mic.resize (way.size());
        for (size_t i = 0; i < way.size(); ++i) mic[i] = way[i].mic;
        for (auto& t : treated) t.assign ((size_t) (kFineBands * paths * paths), {});
        std::fill (std::begin (recorded), std::end (recorded), 0.0);
        std::fill (std::begin (parts), std::end (parts), 0.0);
        std::fill (std::begin (has), std::end (has), false);
        std::fill (std::begin (averages), std::end (averages), 0.0);

        std::vector<std::complex<double>> turned ((size_t) (2 * paths));
        for (int k = 1; k < model.bins(); ++k)
        {
            const double hz = model.hz (k);
            const int b = (int) std::lround (bandPosition (hz));
            if (hz < 28.0 || b < 0 || b >= kFineBands) continue;
            has[b] = true;
            averages[b] += 0.33 * model.frames(); // frames overlap by half, and neighbouring bins of a window repeat each other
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
    main array, which counts double, and the other microphones as they stand. A correction that
    leaps from one band to the next is a filter that rings, and a click through it comes out
    smeared. So the phase is read a third of an octave at a time, and then the whole curve is
    chosen at once: of all the curves there are, from the bottom of the spectrum to the top, the
    one that adds most to the sum for the least haste in getting from one angle to the next. Where
    the microphone shares much with the rest, the curve follows what was read; where it shares
    little, or the reading contradicts itself, it takes the smoothest way from one sure place to
    the next. It is never turned by half: a third of the angle is not a third of the gain.

    (Until version 1.7 the angle was scaled down wherever the likeness was not strong. On a real
    piano it seldom is above a few hundred hertz, although it reads alike from one half of the take
    to the other: hardly anything was ever turned, and most of what there was to gain was left.) */
inline void solveSumPhase (const SumBands& sb, int numMics, const std::vector<bool>& corrected, std::vector<SumTurn>& out)
{
    constexpr int reach = 12;
    constexpr double sigma = 4.0;            // a third of an octave
    constexpr double haste = 0.08;           // what a leap from one band to the next costs (per radian squared, against a share of the sum's power)
    constexpr double still = 0.001;          // between two turns as good as each other, the lesser
    constexpr double leastDb = 0.05;         // a microphone whose turn brings less than this to the sum is left as it is
    constexpr double mainCounts = 2.0, topHz = 8000.0; // the user's own range is applied to the result
    constexpr int angles = 48;               // the curve is looked for in steps of 7.5 degrees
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
    constexpr int slopes = 17;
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
    std::vector<std::complex<double>> total ((size_t) kFineBands), share ((size_t) kFineBands);
    std::vector<double> whole ((size_t) kFineBands, 0.0), worth ((size_t) angles), carried ((size_t) angles);
    std::vector<int> back ((size_t) (kFineBands * angles));
    double leap[angles];
    std::complex<double> unit[angles];
    for (int a = 0; a < angles; ++a)
    {
        const double turn = 2.0 * kPi * std::min (a, angles - a) / angles;
        leap[a] = haste * turn * turn;
        unit[a] = std::polar (1.0, -2.0 * kPi * a / angles);
    }
    for (int b = 0; b < kFineBands; ++b)
        for (int i = -reach; i <= reach; ++i)
            if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                for (int e = 0; e < kin; ++e) whole[(size_t) b] += window[i + reach] * own[(size_t) (e * kFineBands + nb)];

    for (int sweep = 0; sweep < 4; ++sweep)
    {
        double moved = 0.0;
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
                    if (e != m + 1) total[(size_t) b] += (e == 0 ? mainCounts : 1.0) * pull[(size_t) (e * kFineBands + b)];
            }
            for (int b = 0; b < kFineBands; ++b)
            {
                share[(size_t) b] = {};
                if (whole[(size_t) b] <= 0.0 || bandFrequency (b) > topHz) continue;
                const auto read = [&] (int t)
                {
                    std::complex<double> z {};
                    for (int i = -reach; i <= reach; ++i)
                        if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                            z += lean[(size_t) ((t * kFineBands + b) * (2 * reach + 1) + i + reach)] * total[(size_t) nb];
                    return z;
                };
                // Read flat first: that has the benefit of the doubt, a slope must do clearly better.
                auto best = read (slopes / 2);
                const double level = std::abs (best);
                for (int t = 0; t < slopes; ++t)
                    if (const auto z = read (t); t != slopes / 2 && std::abs (z) > 1.1 * level && std::abs (z) > std::abs (best)) best = z;
                // Two sounds with nothing in common still seem to have a little: what chance alone
                // would show, from as many readings as there are, is not a likeness.
                double mine = 0.0, readings = 0.0;
                for (int i = -reach; i <= reach; ++i)
                    if (const int nb = b + i; nb >= 0 && nb < kFineBands && sb.has[nb])
                    {
                        mine += window[i + reach] * own[(size_t) ((m + 1) * kFineBands + nb)];
                        readings += window[i + reach] * sb.averages[nb];
                    }
                if (readings > 0.0)
                {
                    const double chance = 3.0 * mainCounts * std::sqrt (mine * std::max (0.0, whole[(size_t) b] - mine) / readings), found = std::abs (best);
                    best *= found > chance ? 1.0 - (chance / found) * (chance / found) : 0.0;
                }
                share[(size_t) b] = best / whole[(size_t) b]; // how much of the sum's power this microphone's angle decides
            }
            // The best curve from the bottom to the top (the shortest way through a grid of bands
            // and angles): turning the microphone by -angle makes what it shares with the rest add.
            const auto gives = [&] (int b, int a) { return (share[(size_t) b] * unit[a]).real() - still * (1.0 - unit[a].real()); };
            for (int a = 0; a < angles; ++a) worth[(size_t) a] = gives (0, a);
            for (int b = 1; b < kFineBands; ++b)
            {
                for (int a = 0; a < angles; ++a)
                {
                    double most = -1.0e30;
                    int from = a;
                    for (int c = 0; c < angles; ++c)
                        if (const double v = worth[(size_t) c] - leap[std::abs (a - c)]; v > most) { most = v; from = c; }
                    carried[(size_t) a] = most + gives (b, a);
                    back[(size_t) (b * angles + a)] = from;
                }
                std::swap (worth, carried);
            }
            int at = (int) (std::max_element (worth.begin(), worth.end()) - worth.begin());
            double curve[kFineBands];
            for (int b = kFineBands - 1; b >= 0; --b)
            {
                curve[b] = 2.0 * kPi * at / angles;
                if (b > 0) at = back[(size_t) (b * angles + at)];
            }
            // Between the steps of that grid: the same curve, eased to where it does best.
            for (int b = 1; b < kFineBands; ++b) curve[b] = curve[b - 1] + std::remainder (curve[b] - curve[b - 1], 2.0 * kPi);
            for (int pass = 0; pass < 40; ++pass)
                for (int b = 0; b < kFineBands; ++b)
                {
                    const double strength = std::abs (share[(size_t) b]), angle = std::arg (share[(size_t) b]);
                    double slope = strength * std::sin (angle - curve[b]) - still * std::sin (curve[b]), bend = strength + still;
                    for (int nb : { b - 1, b + 1 })
                        if (nb >= 0 && nb < kFineBands) { slope += 2.0 * haste * (curve[nb] - curve[b]); bend += 2.0 * haste; }
                    curve[b] += slope / bend;
                }
            // Whole or not at all: a turn that is not worth making is not made by half either.
            double brings = 0.0;
            int counted = 0;
            for (int b = 0; b < kFineBands; ++b)
                if (whole[(size_t) b] > 0.0 && bandFrequency (b) >= 63.0 && bandFrequency (b) <= 4000.0)
                {
                    brings += (share[(size_t) b] * (std::polar (1.0, -curve[b]) - 1.0)).real();
                    ++counted;
                }
            const bool worthIt = counted > 0 && 2.0 * 4.343 * brings / counted >= leastDb;
            for (int b = 0; b < kFineBands; ++b)
            {
                const float turned = worthIt ? (float) std::remainder (curve[b], 2.0 * kPi) : 0.0f;
                moved = std::max (moved, std::abs (std::polar (1.0, (double) turned) - std::polar (1.0, (double) out[(size_t) m].takeOut[b])));
                out[(size_t) m].takeOut[b] = turned;
            }
        }
        if (moved < 0.01) break;
    }
}

/** What a microphone's phase by frequency brings to the sum: decibels, every twelfth of an octave
    from 63 Hz to 4 kHz counting the same, with everything else turned as it is. */
inline double phaseGainDb (const SumBands& sb, const std::vector<SumTurn>& turns, int mic)
{
    std::vector<std::complex<double>> with ((size_t) sb.paths), without ((size_t) sb.paths);
    double total = 0.0;
    int count = 0;
    for (int b = 0; b < kFineBands; ++b)
    {
        if (! sb.has[b] || bandFrequency (b) < 63.0 || bandFrequency (b) > 4000.0) continue;
        for (int c = 0; c < sb.paths; ++c)
        {
            const int m = sb.mic[(size_t) c];
            with[(size_t) c] = m >= 0 ? std::polar (1.0, -(double) turns[(size_t) m].takeOut[b]) : std::complex<double> (1.0, 0.0);
            without[(size_t) c] = m == mic ? std::complex<double> (1.0, 0.0) : with[(size_t) c];
        }
        const double a = sb.power (b, with.data()), z = sb.power (b, without.data());
        if (a > 0.0 && z > 0.0) { total += 10.0 * std::log10 (a / z); ++count; }
    }
    return count > 0 ? total / count : 0.0;
}

/** Cuts, register by register, in the manner of Clarity. */
struct SumCuts { float db[Clarity::numBands] {}; };

/** What was decided to keep the balance, and how sure it is. Per register, in dB: how far the
    sum piles up beyond the top of the spectrum without and with the cuts, and give or take how
    much from one stretch of the music to the next. */
struct SumBalance
{
    std::vector<SumCuts> cuts;                                          // per microphone, at full strength and for a full share
    double before[Clarity::numBands] {}, after[Clarity::numBands] {}, doubt[Clarity::numBands] {};
    int stretches = 0;
};

/** The sum read by register for any set of cuts: the arithmetic behind keeping the balance. */
class SumRegisters
{
public:
    static constexpr int registers = Clarity::numBands;

    SumRegisters (const SumBands& sb, int mics, const std::vector<std::complex<double>>& carriedBy, double sampleRate)
        : numMics (mics), kin (mics + 1), rate (sampleRate), carried (carriedBy), shared ((size_t) (kFineBands * kin * kin)), factor ((size_t) (kin * kFineBands), { 1.0, 0.0 })
    {
        // Microphone by microphone rather than path by path (the two capsules of a pair carry the
        // same cuts): entity 0 is everything that is not ours to touch.
        for (int b = 0; b < kFineBands; ++b)
        {
            has[b] = sb.has[b];
            parts[b] = sb.parts[b];
            z[b] = std::polar (1.0, -2.0 * kPi * bandFrequency (b) / sampleRate);
            if (has[b])
                for (int bus = 0; bus < 2; ++bus)
                    for (int p = 0; p < sb.paths; ++p)
                        for (int d = 0; d < sb.paths; ++d)
                            shared[(size_t) ((b * kin + sb.mic[(size_t) p] + 1) * kin + sb.mic[(size_t) d] + 1)] += sb.treated[bus][sb.at (b, p, d)];
        }
    }

    static bool inRegister (int c, int b) noexcept
    {
        const double hz = bandFrequency (b), lo = c == 0 ? 40.0 : Clarity::centre[c] / std::sqrt (2.0), hi = Clarity::centre[c] * std::sqrt (2.0);
        return hz >= lo && hz < hi;
    }

    /** Gives every microphone its cuts (all registers, in dB). */
    void setCuts (const std::vector<SumCuts>& cuts)
    {
        for (int m = 0; m < numMics; ++m)
        {
            Clarity::Section section[registers];
            bool active[registers];
            for (int c = 0; c < registers; ++c)
            {
                active[c] = std::abs (cuts[(size_t) m].db[c]) >= 0.01f;
                if (active[c]) section[c] = Clarity::section (c, cuts[(size_t) m].db[c], rate);
            }
            for (int b = 0; b < kFineBands; ++b)
            {
                if (! has[b]) continue;
                auto h = carried[(size_t) (m * kFineBands + b)];
                for (int c = 0; c < registers; ++c)
                    if (active[c])
                    {
                        const auto& q = section[c];
                        h *= (q.b0 + q.b1 * z[b] + q.b2 * z[b] * z[b]) / (1.0 + q.a1 * z[b] + q.a2 * z[b] * z[b]);
                    }
                factor[(size_t) ((m + 1) * kFineBands + b)] = h;
            }
        }
    }
    /** The same cuts as another reading of the same microphones. */
    void copyCuts (const SumRegisters& other) { factor = other.factor; }

    double powerAt (int b) const
    {
        // Twice the upper half, and the diagonal: the matrix is its own mirror.
        double total = 0.0;
        for (int m = 0; m < kin; ++m)
        {
            const auto fm = factor[(size_t) (m * kFineBands + b)];
            total += std::norm (fm) * shared[(size_t) ((b * kin + m) * kin + m)].real();
            std::complex<double> row {};
            for (int n = m + 1; n < kin; ++n) row += std::conj (factor[(size_t) (n * kFineBands + b)]) * shared[(size_t) ((b * kin + m) * kin + n)];
            total += 2.0 * (fm * row).real();
        }
        return total;
    }

    /** The mark: what the top of the spectrum adds up to, above the last of the cuts. */
    void setMark()
    {
        double now = 0.0, then = 0.0;
        for (int b = 0; b < kFineBands; ++b)
            if (has[b] && bandFrequency (b) >= Clarity::centre[registers - 1] * std::sqrt (2.0)) { now += powerAt (b); then += parts[b]; }
        const double above = then > 0.0 && now > 0.0 ? std::clamp (now / then, 0.8, 4.0) : 1.0;
        for (int c = 0; c < registers; ++c)
        {
            target[c] = 0.0;
            for (int b = 0; b < kFineBands; ++b)
                if (has[b] && inRegister (c, b)) target[c] += above * parts[b];
        }
    }
    /** How far register c stands above the mark, in dB. */
    double excess (int c) const
    {
        double total = 0.0;
        for (int b = 0; b < kFineBands; ++b)
            if (has[b] && inRegister (c, b)) total += powerAt (b);
        return target[c] > 0.0 && total > 0.0 ? 10.0 * std::log10 (total / target[c]) : 0.0;
    }
    /** What microphone m, by being there, adds to register c beyond its own power. */
    double brings (int m, int c) const
    {
        double total = 0.0;
        for (int b = 0; b < kFineBands; ++b)
            if (has[b] && inRegister (c, b))
                for (int n = 0; n < kin; ++n)
                    if (n != m + 1)
                        total += 2.0 * (factor[(size_t) ((m + 1) * kFineBands + b)] * std::conj (factor[(size_t) (n * kFineBands + b)])
                                        * shared[(size_t) ((b * kin + m + 1) * kin + n)]).real();
        return target[c] > 0.0 ? total / target[c] : 0.0;
    }

private:
    int numMics, kin;
    double rate, target[registers] {}, parts[kFineBands] {};
    bool has[kFineBands] {};
    std::complex<double> z[kFineBands];
    const std::vector<std::complex<double>>& carried;
    std::vector<std::complex<double>> shared, factor;
};

/** Keeping the balance.

    Lined up, microphones that share their lows add them in phase: the sum gains several
    decibels at the bottom that no microphone has on its own, and sounds thick. Here that excess
    is taken back off, register by register, from the microphones that bring it, each in
    proportion to its part in it: a microphone that shares nothing with the others is left alone.

    The yardstick is how the microphones add up: the power of the sum against the power of its
    parts taken one by one, the sum of strangers. No register may add up more than the top of
    the spectrum does (above the last of the cuts). Microphones that are alike all the way up
    add up louder everywhere, and that is the fader's business: what is kept is the balance,
    not the level.

    One set of cuts has to serve the whole piece, so it is judged on every stretch of the music at
    once (`stretches`, or the whole if there are too few): what helps one passage and hurts the
    next is not worth much. A deep cut has to earn its depth: the last decibel of excess often
    asks for five more off a microphone, which hollows it out for next to nothing. And where the
    excess itself comes and goes from one stretch to the next, less is taken off.

    `given` holds what each microphone already carries (the user's Clarity); `carried`, for each
    microphone and band (numMics x kFineBands), what its phase by frequency really does to it. */
inline SumBalance solveBalance (const SumBands& whole, const std::vector<SumBands>& stretches, int numMics, const std::vector<bool>& adjustable,
                                const std::vector<std::complex<double>>& carried, const std::vector<SumCuts>& given, double sampleRate)
{
    constexpr int registers = Clarity::numBands;
    SumBalance out;
    out.cuts.assign ((size_t) numMics, {});

    std::vector<SumRegisters> views;
    if (stretches.size() >= 3)
        for (auto& s : stretches) views.emplace_back (s, numMics, carried, sampleRate);
    else
        views.emplace_back (whole, numMics, carried, sampleRate);
    out.stretches = (int) stretches.size();
    const double each = 1.0 / (double) views.size();

    auto cuts = given;
    for (auto& v : views) { v.setCuts (cuts); v.setMark(); }
    std::vector<double> found ((size_t) views.size());
    double trust[registers];
    for (int c = 0; c < registers; ++c)
    {
        double mean = 0.0, squares = 0.0;
        for (size_t v = 0; v < views.size(); ++v) { found[v] = views[v].excess (c); mean += each * found[v]; }
        for (double f : found) squares += (f - mean) * (f - mean);
        out.before[c] = mean;
        // The spread of the mean; with one stretch only there is nothing to tell it by, and a
        // decibel is taken for granted.
        out.doubt[c] = views.size() > 1 ? std::sqrt (squares / (double) ((views.size() - 1) * views.size())) : 1.0;
        trust[c] = mean > 0.0 ? mean * mean / (mean * mean + out.doubt[c] * out.doubt[c]) : 0.0;
    }

    // Each microphone's part in what piles up in a register. The one most involved is cut by the
    // full depth, the others in proportion; a part many times smaller than the largest is as
    // likely chance as kinship, and is left alone. And a part does not leap from one register to
    // the next: read with its neighbours, it makes a gentle slope and not one band dug out alone.
    std::vector<double> part ((size_t) (numMics * registers), 0.0);
    for (int c = 0; c < registers; ++c)
    {
        double most = 0.0;
        std::vector<double> here ((size_t) numMics, 0.0);
        for (int m = 0; m < numMics; ++m)
        {
            if (! adjustable[(size_t) m]) continue;
            for (auto& v : views) here[(size_t) m] += each * v.brings (m, c);
            most = std::max (most, here[(size_t) m]);
        }
        for (int m = 0; m < numMics; ++m)
            part[(size_t) (m * registers + c)] = most > 0.0 && here[(size_t) m] >= 0.12 * most ? here[(size_t) m] / most : 0.0;
    }
    for (int m = 0; m < numMics; ++m)
    {
        double raw[registers];
        for (int c = 0; c < registers; ++c) raw[c] = part[(size_t) (m * registers + c)];
        for (int c = 0; c < registers; ++c)
            part[(size_t) (m * registers + c)] = 0.25 * raw[std::max (c - 1, 0)] + 0.5 * raw[c] + 0.25 * raw[std::min (c + 1, registers - 1)];
    }

    // The depths, all registers at once, each in turn until nothing moves.
    double depth[registers] {};
    const auto apply = [&]
    {
        for (int m = 0; m < numMics; ++m)
            for (int c = 0; c < registers; ++c)
                cuts[(size_t) m].db[c] = (float) (given[(size_t) m].db[c] - depth[c] * Clarity::mostDb * part[(size_t) (m * registers + c)]);
        views[0].setCuts (cuts);
        for (size_t v = 1; v < views.size(); ++v) views[v].copyCuts (views[0]);
    };
    const auto cost = [&]
    {
        apply();
        double total = 0.0;
        for (int c = 0; c < registers; ++c)
        {
            for (auto& v : views)
                if (const double e = v.excess (c); out.before[c] > 0.1 || e < 0.0) total += each * e * e;            // brought to the mark, neither above nor below
            const double db = depth[c] * Clarity::mostDb;
            total += 0.025 * db * db;                                                                                // a deep cut must earn its depth
            if (c + 1 < registers) total += 1.5 * (depth[c] - depth[c + 1]) * (depth[c] - depth[c + 1]);             // gently from one register to the next
        }
        return total;
    };
    for (int sweep = 0; sweep < 4; ++sweep)
    {
        double moved = 0.0;
        for (int c = registers - 1; c >= 0; --c)
        {
            const double was = depth[c];
            bool any = false;
            for (int m = 0; m < numMics; ++m) any |= part[(size_t) (m * registers + c)] > 0.0;
            if (! any) { depth[c] = 0.0; continue; }
            constexpr double golden = 0.6180339887;
            double lo = sweep == 0 ? 0.0 : std::max (0.0, was - 0.2), hi = sweep == 0 ? 1.0 : std::min (1.0, was + 0.2);
            double a = hi - golden * (hi - lo), b = lo + golden * (hi - lo);
            depth[c] = a; double fa = cost();
            depth[c] = b; double fb = cost();
            while (hi - lo > 0.012)
            {
                if (fa < fb) { hi = b; b = a; fb = fa; a = hi - golden * (hi - lo); depth[c] = a; fa = cost(); }
                else         { lo = a; a = b; fa = fb; b = lo + golden * (hi - lo); depth[c] = b; fb = cost(); }
            }
            depth[c] = 0.5 * (lo + hi);
            if (depth[c] < 0.012) depth[c] = 0.0;
            moved = std::max (moved, std::abs (depth[c] - was));
        }
        if (moved < 0.01) break;
    }

    for (int m = 0; m < numMics; ++m)
        for (int c = 0; c < registers; ++c)
            out.cuts[(size_t) m].db[c] = (float) (-depth[c] * trust[c] * Clarity::mostDb * part[(size_t) (m * registers + c)]);
    return out;
}

/** What is left of the excess with the cuts really in use (`carriedCuts`: all of them, Clarity included). */
inline void balanceLeft (const SumBands& whole, const std::vector<SumBands>& stretches, int numMics, const std::vector<std::complex<double>>& carried,
                         const std::vector<SumCuts>& given, const std::vector<SumCuts>& carriedCuts, double sampleRate, double* after)
{
    std::fill (after, after + Clarity::numBands, 0.0);
    const bool many = stretches.size() >= 3;
    const size_t count = many ? stretches.size() : 1;
    for (size_t i = 0; i < count; ++i)
    {
        SumRegisters v (many ? stretches[i] : whole, numMics, carried, sampleRate);
        v.setCuts (given);
        v.setMark();
        v.setCuts (carriedCuts);
        for (int c = 0; c < Clarity::numBands; ++c) after[c] += v.excess (c) / (double) count;
    }
}
}
