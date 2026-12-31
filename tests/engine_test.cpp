// Checks the analysis engine on synthetic "music-like" signals with known answers.
#include "DelayEstimator.h"
#include "Fractional.h"
#include "Onset.h"
#include "PhaseFir.h"
#include "PhaseTurn.h"
#include "Clarity.h"
#include "PhaseSync.h"
#include "SumModel.h"
#include "Clap.h"
#include "MixLearner.h"
#include "PianoScene.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <random>
#include <vector>

using namespace arraylab;

static const int kFrame = 32768, kHop = kFrame / 2;
static const double kRate = 48000.0;

static std::vector<float> programme (int len, unsigned seed)
{
    // Coloured noise with slow amplitude swells: no clicks, no clean transients.
    std::mt19937 rng (seed);
    std::normal_distribution<float> g (0.0f, 1.0f);
    std::vector<float> v ((size_t) len);
    float lp = 0.0f;
    for (int i = 0; i < len; ++i)
    {
        lp += 0.15f * (g (rng) - lp);
        v[(size_t) i] = lp * (0.6f + 0.4f * std::sin (i * 0.00013f));
    }
    return v;
}

static float fractionalRead (const std::vector<float>& x, double pos)
{
    // Windowed-sinc read, good enough to synthesise sub-sample delays.
    const int c = (int) std::floor (pos);
    double acc = 0.0;
    for (int k = c - 32; k <= c + 32; ++k)
    {
        if (k < 0 || k >= (int) x.size()) continue;
        const double t = pos - k;
        const double s = std::abs (t) < 1e-9 ? 1.0 : std::sin (kPi * t) / (kPi * t);
        const double w = 0.5 + 0.5 * std::cos (kPi * t / 33.0);
        acc += x[(size_t) k] * s * w;
    }
    return (float) acc;
}

static std::vector<float> delayed (const std::vector<float>& x, double delay, float gain = 1.0f)
{
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i)
        y[i] = gain * fractionalRead (x, (double) i - delay);
    return y;
}

static void feed (DelayEstimator& est, const Fft& fft, const std::vector<float>& ref, const std::vector<float>& tgt)
{
    FrameSpectrum fx (kFrame), fy (kFrame);
    est.reset (kFrame);
    for (int p = 0; p + kFrame <= (int) ref.size(); p += kHop)
    {
        fx.compute (fft, ref.data() + p);
        fy.compute (fft, tgt.data() + p);
        est.accumulate (fx, fy);
    }
}

static bool report (const char* name, bool ok, const char* format, ...)
{
    char text[256];
    va_list args;
    va_start (args, format);
    std::vsnprintf (text, sizeof (text), format, args);
    va_end (args);
    std::printf ("%-36s %-78s %s\n", name, text, ok ? "ok" : "FAIL");
    return ok;
}

static bool delayCase (const Fft& fft, const char* name, double delay, int polarity, float noise, double tol)
{
    const int len = 48000 * 20;
    const auto ref = programme (len, 1);
    const auto spill = programme (len, 2);
    auto tgt = delayed (ref, delay, (float) polarity);
    for (int i = 0; i < len; ++i) tgt[(size_t) i] += noise * spill[(size_t) i];

    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    const auto r = est.estimate (fft, kRate, scratch);
    const double fine = est.refineDelay (kRate, r.delaySamples, r.polarity);
    return report (name, r.valid && r.reliable && std::abs (fine - delay) <= tol && r.polarity == polarity,
                   "want %9.3f  peak %9.3f  refined %9.3f  pol %+d  snr %5.0f", delay, r.delaySamples, fine, r.polarity, r.snr);
}

// Two arrivals of the same source: both must show up as candidates, strongest first.
static bool peaksCase (const Fft& fft)
{
    const int len = 48000 * 20;
    const auto ref = programme (len, 3);
    auto tgt = delayed (ref, -300.0);
    const auto echo = delayed (ref, -900.0, 0.6f);
    for (int i = 0; i < len; ++i) tgt[(size_t) i] += echo[(size_t) i];

    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    CorrelationCurve curve;
    const auto r = est.estimate (fft, kRate, scratch, { -4000.0, 200.0 }, &curve);
    const bool ok = r.numPeaks >= 2 && std::abs (r.peaks[0].lag + 300.0) < 0.5 && std::abs (r.peaks[1].lag + 900.0) < 0.5
                    && std::abs (r.peaks[0].value) > std::abs (r.peaks[1].value) && ! curve.points.empty();
    return report ("two arrivals, two candidates", ok, "peaks %.1f (%.2f) and %.1f (%.2f), %d found, curve of %d points",
                   r.peaks[0].lag, r.peaks[0].value, r.peaks[1].lag, r.peaks[1].value, r.numPeaks, (int) curve.points.size());
}

// A louder neighbour reaches the main mic first; without a range it wins, with the spot's range it cannot.
static bool rangeCase (const Fft& fft)
{
    const int len = 48000 * 20;
    const auto own = programme (len, 4), neighbour = programme (len, 5);
    std::vector<float> ref ((size_t) len), tgt ((size_t) len);
    const auto ownAtMain = delayed (own, 400.0), neighbourAtSpot = delayed (neighbour, 2000.0, 1.6f);
    for (int i = 0; i < len; ++i)
    {
        ref[(size_t) i] = ownAtMain[(size_t) i] + 2.0f * neighbour[(size_t) i]; // main hears both
        tgt[(size_t) i] = own[(size_t) i] + neighbourAtSpot[(size_t) i];        // spot hears its own first, the neighbour late and loud
    }
    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    const auto open = est.estimate (fft, kRate, scratch);
    const auto spot = est.estimate (fft, kRate, scratch, { -8400.0, 144.0 });
    return report ("loud neighbour kept out by the range", std::abs (open.delaySamples - 2000.0) < 0.5 && std::abs (spot.delaySamples + 400.0) < 0.5 && spot.reliable,
                   "unrestricted picks %.1f, a spot's range picks %.1f (want -400)", open.delaySamples, spot.delaySamples);
}

// Nothing in common: the engine must say so rather than hand back a delay.
static bool unrelatedCase (const Fft& fft)
{
    const int len = 48000 * 20;
    DelayEstimator est;
    feed (est, fft, programme (len, 6), programme (len, 7));
    std::vector<std::complex<float>> scratch;
    const auto r = est.estimate (fft, kRate, scratch, { -8400.0, 144.0 });
    return report ("unrelated signals are not trusted", ! r.reliable, "snr %.1f, reliable %d", r.snr, (int) r.reliable);
}

// The instrument plays for half the passage; the silent half (spill only) must be left out.
static bool gateCase (const Fft& fft)
{
    const int len = 48000 * 24;
    const auto own = programme (len, 8), spill = programme (len, 9);
    std::vector<float> ref ((size_t) len), tgt ((size_t) len);
    const auto ownAtMain = delayed (own, 500.0), spillAtSpot = delayed (spill, 1500.0, 0.05f);
    for (int i = 0; i < len; ++i)
    {
        const float playing = i < len / 2 ? 1.0f : 0.0f;
        ref[(size_t) i] = playing * ownAtMain[(size_t) i] + spill[(size_t) i];
        tgt[(size_t) i] = playing * own[(size_t) i] + spillAtSpot[(size_t) i];
    }
    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    const auto r = est.estimate (fft, kRate, scratch);
    return report ("listens only while the mic's source plays", est.skipped() > 20 && std::abs (r.delaySamples + 500.0) < 0.5 && r.reliable,
                   "%d frames used, %d left out, delay %.1f (want -500)", est.frames(), est.skipped(), r.delaySamples);
}

// A phase-shifted copy of the reference: the fine curve and its filter should bring it back in line.
static bool phaseCase (const Fft& fft)
{
    const int len = 48000 * 20, firLen = 2048;
    const auto ref = programme (len, 10);
    std::vector<float> tgt ((size_t) len, 0.0f);
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    for (int i = 0; i < len; ++i) // two all-pass stages: the phase turns a full circle across the spectrum
    {
        const float x = ref[(size_t) i];
        const float a = -0.6f * x + x1 + 0.6f * y1;   x1 = x; y1 = a;
        const float b = -0.6f * a + x2 + 0.6f * y2;   x2 = a; y2 = b;
        tgt[(size_t) i] = b;
    }

    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    const auto r = est.estimate (fft, kRate, scratch);
    const int d = (int) std::lround (r.delaySamples);
    const auto curve = est.phaseCurve (kRate, (double) d, r.polarity);

    float correction[kFineBands], half[kFineBands];
    correctionCurve (curve.phase, curve.trust, nullptr, 1.0, 20.0, 20000.0, correction);
    correctionCurve (curve.phase, curve.trust, nullptr, 1.0, 20.0, 500.0, half);
    std::vector<float> taps, lowOnly;
    designPhaseFir (correction, kRate, firLen, taps);
    designPhaseFir (half, kRate, firLen, lowOnly);

    const auto match = [&] (const std::vector<float>* fir)
    {
        double xy = 0, xx = 0, yy = 0;
        for (int i = 48000; i < 48000 * 4; ++i)
        {
            double y = 0.0;
            if (fir != nullptr) for (int k = 0; k < firLen; ++k) y += (*fir)[(size_t) k] * tgt[(size_t) (i + d + firLen / 2 - k)];
            else                y = tgt[(size_t) (i + d)];
            y *= r.polarity;
            xy += y * ref[(size_t) i]; xx += (double) ref[(size_t) i] * ref[(size_t) i]; yy += y * y;
        }
        return xy / std::sqrt (xx * yy);
    };
    int trusted = 0;
    for (float t : curve.trust) trusted += t > 0.9f ? 1 : 0;
    const double before = match (nullptr), after = match (&taps), partial = match (&lowOnly);
    return report ("phase per 1/12 octave", after > 0.97 && partial > before + 0.05 && partial < after - 0.05 && trusted > 90,
                   "match: delay only %.3f, range to 500 Hz %.3f, full %.3f; %d of %d bands trusted", before, partial, after, trusted, kFineBands);
}

// Convolution with a long response, for a room.
static std::vector<float> convolve (const std::vector<float>& x, const std::vector<float>& h)
{
    const int size = 131072, block = size / 2;
    Fft big (size);
    std::vector<std::complex<float>> hf ((size_t) size), buf ((size_t) size);
    for (size_t i = 0; i < h.size(); ++i) hf[i] = { h[i], 0.0f };
    big.forward (hf.data());
    std::vector<float> y (x.size() + h.size(), 0.0f);
    for (size_t start = 0; start < x.size(); start += (size_t) block)
    {
        std::fill (buf.begin(), buf.end(), std::complex<float> {});
        for (size_t i = 0; i < (size_t) block && start + i < x.size(); ++i) buf[i] = { x[start + i], 0.0f };
        big.forward (buf.data());
        for (size_t i = 0; i < (size_t) size; ++i) buf[i] *= hf[i];
        big.inverse (buf.data());
        for (size_t i = 0; i < (size_t) size && start + i < y.size(); ++i) y[start + i] += buf[i].real();
    }
    y.resize (x.size());
    return y;
}

// As in a real hall: the main pair hears the instrument's lows as the spot does, but its
// highs come off the instrument differently, with reverberation and another player on top.
// Only a small part of the spectrum is shared.
static bool hallCase (const Fft& fft)
{
    const int len = 48000 * 30;
    const auto own = programme (len, 20), highsAtMain = programme (len, 21), other = programme (len, 22);
    std::mt19937 rng (23);
    std::normal_distribution<float> g (0.0f, 1.0f);
    std::vector<float> tail (48000);
    for (int i = 0; i < 48000; ++i) tail[(size_t) i] = i < 900 ? 0.0f : g (rng) * std::exp (-i / 9000.0f) * 0.012f; // about 1.3 s of reverberation, a little under the direct sound
    const auto reverb = convolve (own, tail);

    std::vector<float> ref ((size_t) len, 0.0f), tgt = own;
    float lp1 = 0, lp2 = 0, hp1 = 0, hp2 = 0;
    const int delay = 640; // the main pair is 4.6 m further away
    for (int i = delay; i < len; ++i)
    {
        lp1 += 0.12f * (own[(size_t) (i - delay)] - lp1); lp2 += 0.12f * (lp1 - lp2);                 // shared: below about 900 Hz
        hp1 += 0.12f * (highsAtMain[(size_t) i] - hp1);   hp2 += 0.12f * (hp1 - hp2);
        ref[(size_t) i] = lp2 + (highsAtMain[(size_t) i] - hp2) + reverb[(size_t) i] + 0.8f * other[(size_t) i];
    }
    for (int i = 0; i < len; ++i) tgt[(size_t) i] += 0.3f * other[(size_t) std::max (0, i - 300)];

    DelayEstimator est;
    feed (est, fft, ref, tgt);
    std::vector<std::complex<float>> scratch;
    const SearchRange spot { -8400.0, 144.0 };
    const auto plain = est.estimate (fft, kRate, scratch, spot, nullptr, false);
    const auto weighted = est.estimate (fft, kRate, scratch, spot);
    const auto curve = est.phaseCurve (kRate, weighted.delaySamples, weighted.polarity);
    const double asRecorded = est.sumGain (kRate, 0.0, 1), linedUp = est.sumGain (kRate, weighted.delaySamples, weighted.polarity);
    double lowTrust = 0.0, highTrust = 0.0;
    int lows = 0, highs = 0;
    for (int b = 0; b < kFineBands; ++b)
    {
        const double f = bandFrequency (b);
        if (f > 100.0 && f < 500.0) { lowTrust += curve.trust[b]; ++lows; }
        if (f > 4000.0 && f < 16000.0) { highTrust += curve.trust[b]; ++highs; }
    }
    lowTrust /= lows; highTrust /= highs;
    // The low-pass that models the shared lows adds about 10 samples of its own delay.
    const bool ok = weighted.delaySamples < -(delay + 2.0) && weighted.delaySamples > -(delay + 16.0) && weighted.reliable
                    && weighted.snr > 1.5 * plain.snr && lowTrust > 0.5 && highTrust < 0.02 && linedUp > asRecorded + 0.3;
    return report ("hall: only the lows are shared", ok, "delay %.1f (want about -650)  snr plain %.0f weighted %.0f  trust lows %.2f highs %.3f  sum %+.2f -> %+.2f dB",
                   weighted.delaySamples, plain.snr, weighted.snr, lowTrust, highTrust, asRecorded, linedUp);
}

// Nothing in common: no band of the phase curve may be trusted.
static bool noiseCurveCase (const Fft& fft)
{
    const int len = 48000 * 60; // a long passage: plenty of averages, still nothing to find
    DelayEstimator est;
    feed (est, fft, programme (len, 30), programme (len, 31));
    const auto curve = est.phaseCurve (kRate, -400.0, 1);
    float most = 0.0f;
    for (float t : curve.trust) most = std::max (most, t);
    return report ("unrelated signals: no phase is trusted", most < 0.01f, "highest trust over 111 bands: %.4f", most);
}

// The gain of the sum is the yardstick: +3 dB lined up, about 0 when unrelated, a loss when inverted.
static bool gainCase (const Fft& fft)
{
    const int len = 48000 * 20;
    const auto ref = programme (len, 40);
    DelayEstimator same, late, stranger;
    feed (same, fft, ref, ref);
    feed (late, fft, ref, delayed (ref, 480.0));
    feed (stranger, fft, ref, programme (len, 41));
    const double lined = same.sumGain (kRate, 0.0, 1), inverted = same.sumGain (kRate, 0.0, -1), quarter = same.sumGain (kRate, 0.0, 1, kPi / 2.0);
    const double offBy10ms = late.sumGain (kRate, 0.0, 1), fixed = late.sumGain (kRate, 480.0, 1), nothing = stranger.sumGain (kRate, 0.0, 1);
    const double quiet = same.sumGain (kRate, 0.0, 1, 0.0, false, 63.0, 4000.0, 0.25); // 12 dB down in the mix: less to gain
    const bool ok = std::abs (lined - 3.01) < 0.02 && inverted < -10.0 && std::abs (quarter) < 0.05
                    && std::abs (quiet - 1.675) < 0.02 && offBy10ms < 0.0 && offBy10ms > -3.5 && std::abs (fixed - 3.01) < 0.05 && std::abs (nothing) < 0.1; // off by 10 ms: a comb, thinner than nothing in common
    return report ("gain of the sum, the yardstick", ok, "lined up %+.2f dB, inverted %+.1f, turned 90 deg %+.2f, 10 ms off %+.2f, then fixed %+.2f, unrelated %+.2f",
                   lined, inverted, quarter, offBy10ms, fixed, nothing);
}

// Notes rather than noise: at any moment a real instrument sounds a handful of harmonics, not everything at once.
static std::vector<float> melody (int len, unsigned seed, double lowHz, double highHz, bool oddHarmonics, double noteSeconds, double decay)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> uni (0.0, 1.0);
    std::vector<float> v ((size_t) len, 0.0f);
    int start = 0;
    while (start < len)
    {
        const int dur = (int) (48000.0 * noteSeconds * (0.6 + 0.8 * uni (rng)));
        const double f0 = lowHz * std::pow (highHz / lowHz, uni (rng));
        const double level = 0.4 + 0.6 * uni (rng);
        for (int h = 1; h <= 12; ++h)
        {
            if (f0 * h > 9000.0) break;
            const double amp = level / h * (oddHarmonics && h % 2 == 0 ? 0.15 : 1.0), phase = 2.0 * kPi * uni (rng), w = 2.0 * kPi * f0 * h / 48000.0;
            for (int i = 0; i < dur && start + i < len; ++i)
            {
                const double env = std::min (1.0, i / 480.0) * std::min (1.0, (dur - i) / 960.0) * std::exp (-decay * i / 48000.0);
                v[(size_t) (start + i)] += (float) (amp * env * std::sin (w * i + phase));
            }
        }
        start += dur;
    }
    return v;
}

// A clarinet with its spot, next to a piano. The clarinet plays in phrases; the piano never stops.
// The piano's main pair hears the piano loud and the clarinet faintly; the clarinet's spot hears the
// clarinet loud and the piano as spill. The spot has to be lined up on the clarinet, not on the spill.
static bool ownSourceCase (const Fft& fft)
{
    const int len = 48000 * 60;
    const auto clarinet = melody (len, 50, 150.0, 900.0, true, 0.45, 0.3);
    auto piano = melody (len, 51, 60.0, 500.0, false, 0.5, 2.5);
    const auto pianoRight = melody (len, 52, 200.0, 1200.0, false, 0.3, 3.0);
    for (int i = 0; i < len; ++i) piano[(size_t) i] += 0.7f * pianoRight[(size_t) i];
    const auto clarinetAtMain = delayed (clarinet, 350.0), pianoAtSpot = delayed (piano, 90.0);
    std::vector<float> ref ((size_t) len), tgt ((size_t) len);
    for (int i = 0; i < len; ++i)
    {
        const float playing = (i / 192000) % 2 == 0 ? 1.0f : 0.0f; // four seconds on, four seconds off
        ref[(size_t) i] = piano[(size_t) i] + 0.25f * playing * clarinetAtMain[(size_t) i];
        tgt[(size_t) i] = playing * clarinet[(size_t) i] + 0.35f * pianoAtSpot[(size_t) i];
    }

    FrameSpectrum fx (kFrame), fy (kFrame);
    DelayEstimator everything, ownOnly;
    everything.reset (kFrame);
    ownOnly.reset (kFrame);
    for (int p = 0; p + kFrame <= len; p += kHop)
    {
        fx.compute (fft, ref.data() + p);
        fy.compute (fft, tgt.data() + p);
        everything.accumulate (fx, fy, false);
        ownOnly.accumulate (fx, fy, true);
    }
    const SearchRange spot { -8400.0, 144.0 };
    double gains[2][2];
    const auto pick = [&] (const DelayEstimator& est, double* gain)
    {
        // The delay the plugin would use: the candidate that makes the sum fullest.
        std::vector<std::complex<float>> scratch;
        Peak peaks[kMaxPeaks];
        const int count = est.gainCandidates (fft, kRate, scratch, spot, peaks, kMaxPeaks);
        double best = -1000.0, lag = 0.0;
        for (int p = 0; p < count; ++p)
            if (const double g = est.sumGain (kRate, peaks[p].lag, peaks[p].value < 0 ? -1 : 1); g > best) { best = g; lag = peaks[p].lag; }
        gain[0] = est.sumGain (kRate, -350.0, 1);
        gain[1] = est.sumGain (kRate, 90.0, 1);
        return lag;
    };
    const double naive = pick (everything, gains[0]), kept = pick (ownOnly, gains[1]);
    return report ("the spot's instrument, not the spill", std::abs (naive - 90.0) < 2.0 && std::abs (kept + 350.0) < 2.0,
                   "all shared: %.1f (clarinet %+.2f dB, spill %+.2f dB)   own source only: %.1f (clarinet %+.2f dB, spill %+.2f dB)",
                   naive, gains[0][0], gains[0][1], kept, gains[1][0], gains[1][1]);
}

// Lows arriving later than highs must show as such.
static bool zoneCase (const Fft& fft)
{
    const int len = 48000 * 20;
    const auto ref = programme (len, 11);
    // Split at about 700 Hz with a one-pole pair, delay the low part by 24 samples (0.5 ms).
    std::vector<float> low ((size_t) len), high ((size_t) len);
    float lp = 0.0f;
    for (int i = 0; i < len; ++i) { lp += 0.09f * (ref[(size_t) i] - lp); low[(size_t) i] = lp; high[(size_t) i] = ref[(size_t) i] - lp; }
    std::vector<float> tgt ((size_t) len, 0.0f);
    for (int i = 24; i < len; ++i) tgt[(size_t) i] = low[(size_t) (i - 24)] + high[(size_t) i];

    DelayEstimator est;
    feed (est, fft, ref, tgt);
    const auto z = zoneDelays (est.phaseCurve (kRate, 0.0, 1));
    return report ("lows later than highs is seen", z.valid && z.lowMs > 0.3 && z.lowMs < 0.7 && std::abs (z.highMs) < 0.05,
                   "lows %+.2f ms, mids %+.2f ms, highs %+.2f ms (lows were delayed 0.50 ms)", z.lowMs, z.midMs, z.highMs);
}

// The fractional-delay kernel: right delay, flat response.
static bool fractionCase()
{
    float h[kSincTaps];
    makeSincKernel (0.37, h);
    const auto response = [&] (double hz)
    {
        std::complex<double> sum {};
        for (int k = 0; k < kSincTaps; ++k) sum += (double) h[k] * std::polar (1.0, -2.0 * kPi * hz / kRate * k);
        return sum;
    };
    const double db1k = 20.0 * std::log10 (std::abs (response (1000.0))), db18k = 20.0 * std::log10 (std::abs (response (18000.0)));
    const double delay = -std::arg (response (1000.0)) / (2.0 * kPi * 1000.0 / kRate);
    return report ("sub-sample delay kernel", std::abs (delay - (kSincCentre + 0.37)) < 0.002 && std::abs (db1k) < 0.05 && std::abs (db18k) < 0.5,
                   "delay %.4f samples (want %.2f), %+.3f dB at 1 kHz, %+.3f dB at 18 kHz", delay, kSincCentre + 0.37, db1k, db18k);
}

// Geometry and panning.
static bool geometryCase()
{
    ArraySettings arr;
    applyPreset (arr, ArrayType::ortf);
    const auto geo = arrayGeometry (arr);
    const Vec2 src { -2.0, 5.0 };
    const double rL = distance (src, geo.pos[0]), rR = distance (src, geo.pos[2]);
    const auto p = locate (geo, rL, rR);
    const double pan = naturalPan (geo, src);
    float l = 0, r = 0, cl = 0, cr = 0;
    panLawGains (pan, 0, l, r);
    panLawGains (0.0, 0, cl, cr);
    const bool ok = std::abs (p.x - src.x) < 1e-6 && std::abs (p.y - src.y) < 1e-6 && pan < -0.1 && l > r
                    && std::abs (l * l + r * r - 1.0f) < 1e-4f && std::abs (cl - 0.7071f) < 1e-3f;
    return report ("plan geometry and pan", ok, "located (%.2f, %.2f)  natural pan %+.2f  gains L %.2f R %.2f", p.x, p.y, pan, l, r);
}

// A piano in a hall 9 dB louder than its direct sound at the main microphone: a wide instrument
// in a room, where no single peak of the waveform stands clear. The note attacks still tell
// when the sound arrives, and the waveform, asked there and nowhere else, gives the delay.
static bool attacksCase (const Fft& fft)
{
    const std::vector<pianoscene::Mic> mics { { -0.35, 0.45 }, { -0.25, 3.0 } };
    const double seconds = 28.0;
    const auto scene = pianoscene::make (kRate, seconds + 1.0, mics, 9.0);
    const auto elsewhere = pianoscene::make (kRate, seconds + 1.0, mics, 9.0, 1.8, 77);

    OnsetSpectrum ref, tgt, stranger;
    ref.prepare (kRate, kFrame); tgt.prepare (kRate, kFrame); stranger.prepare (kRate, kFrame);
    const Fft small (ref.size());
    OnsetEstimator own, other;
    own.reset (ref.size(), ref.decimation(), 60.0 / 343.0 * kRate);
    other.reset (ref.size(), ref.decimation(), 60.0 / 343.0 * kRate);
    DelayEstimator wave;
    wave.reset (kFrame);
    FrameSpectrum fx (kFrame), fy (kFrame);
    std::vector<std::complex<float>> scratch;
    for (size_t p = 0; p + (size_t) kFrame <= (size_t) (seconds * kRate); p += (size_t) kHop)
    {
        ref.compute (small, scene.signal[1].data() + p);
        tgt.compute (small, scene.signal[0].data() + p);
        stranger.compute (small, elsewhere.signal[0].data() + p);
        own.accumulate (small, scratch, ref, tgt, kRate);
        other.accumulate (small, scratch, ref, stranger, kRate);
        fx.compute (fft, scene.signal[1].data() + p);
        fy.compute (fft, scene.signal[0].data() + p);
        wave.accumulate (fx, fy);
    }
    const SearchRange range { -60.0 / 343.0 * kRate, 0.003 * kRate };
    const auto a = own.estimate (kRate, range), b = other.estimate (kRate, range);
    const auto alone = wave.estimate (fft, kRate, scratch, range);
    const auto guided = wave.estimate (fft, kRate, scratch, range.within (a.found[0].lag, 0.0015 * kRate));
    // By the geometry the close microphone hears each note 5.7 to 7.6 ms before the far one.
    const auto ms = [] (double lag) { return -1000.0 * lag / kRate; };
    const bool placed = a.likely() && ms (a.found[0].lag) > 5.4 && ms (a.found[0].lag) < 7.9;
    return report ("attacks tell the arrival in a loud hall", placed && ! b.sure() && guided.valid && ms (guided.delaySamples) > 5.4 && ms (guided.delaySamples) < 7.9,
                   "attacks at %.2f ms (steadiness %.1f, height %.0f); a stranger scores %.1f; waveform alone %.2f ms (%.1f x floor), asked there %.2f ms (%.1f x)",
                   ms (a.found[0].lag), a.found[0].score, a.found[0].height, b.count > 0 ? b.found[0].score : 0.0, ms (alone.delaySamples), alone.snr, ms (guided.delaySamples), guided.snr);
}

// Full is not all: a sum that piles up here and cancels there is coloured. Two microphones on the
// same sound, lined up, add evenly; a millisecond apart they comb; many milliseconds apart the
// teeth are too fine to hear above the lows; with nothing in common there is nothing to judge.
static bool evenCase (const Fft& fft)
{
    const auto x = programme (kFrame * 24, 51);
    const auto other = programme (kFrame * 24, 52);
    DelayEstimator same, strangers;
    feed (same, fft, x, delayed (x, 300.0));
    feed (strangers, fft, x, other);
    const auto lined = same.quality (kRate, 300.0, 1), comb = same.quality (kRate, 300.0 - 48.0, 1), far = same.quality (kRate, 0.0, 1),
               flipped = same.quality (kRate, 300.0, -1), none = strangers.quality (kRate, 0.0, 1);
    const bool ok = lined.fullDb > 2.9 && lined.rippleDb < 0.1 && comb.rippleDb > 2.0 && comb.score() < lined.score() - 2.0
                    && far.rippleDb < comb.rippleDb && flipped.fullDb < -8.0 && std::abs (none.fullDb) < 0.2 && none.rippleDb < 0.3
                    && std::abs (lined.fullDb - same.sumGain (kRate, 300.0, 1)) < 1.0e-9;
    return report ("full and even, the yardstick", ok, "lined up %+.2f dB, bumps and dips %.2f; 1 ms apart %+.2f, %.2f; 6 ms apart %+.2f, %.2f; inverted %+.1f; unrelated %+.2f, %.2f",
                   lined.fullDb, lined.rippleDb, comb.fullDb, comb.rippleDb, far.fullDb, far.rippleDb, flipped.fullDb, none.fullDb, none.rippleDb);
}

// The phase stage: exact to the degree at its pivot, level untouched, lows or highs left alone.
static bool turnCase()
{
    const auto measure = [] (const PhaseTurn& stage, double hz, double& gainDb)
    {
        // A sine through the stage itself, compared with the sine that went in.
        PhaseTurnState state;
        double si = 0.0, co = 0.0, power = 0.0;
        const int length = 96000, settle = 24000;
        for (int i = 0; i < length; ++i)
        {
            const double w = 2.0 * kPi * hz * i / kRate;
            const float out = state.process (stage, (float) std::sin (w));
            if (i < settle) continue;
            si += out * std::sin (w); co += out * std::cos (w); power += (double) out * out;
        }
        gainDb = 10.0 * std::log10 (2.0 * power / (length - settle));
        return std::atan2 (co, si) * 180.0 / kPi;
    };
    double g1, g2, g3, g4;
    const auto lead = makePhaseTurn (37.0, 250.0, kRate), lag = makePhaseTurn (-90.0, 1000.0, kRate);
    const double atPivot = measure (lead, 250.0, g1), top = measure (lead, 12000.0, g2), bottom = measure (lead, 20.0, g3), lagging = measure (lag, 1000.0, g4);
    const bool ok = std::abs (atPivot - 37.0) < 0.05 && std::abs (top) < 3.0 && bottom > 145.0 && bottom <= 180.0 && std::abs (lagging + 90.0) < 0.05
                    && std::abs (g1) < 0.01 && std::abs (g2) < 0.01 && std::abs (g4) < 0.01
                    && std::abs (phaseTurnAt (lead, 250.0, kRate) * 180.0 / kPi - 37.0) < 1.0e-6 && ! makePhaseTurn (0.0, 250.0, kRate).active;
    return report ("phase stage, to the degree", ok, "+37 deg at 250 Hz: %.2f deg there, %.1f at 12 kHz, %.0f at 20 Hz, level %+.3f dB; -90 at 1 kHz: %.2f deg",
                   atPivot, top, bottom, g1, lagging);
}

// Several microphones put in phase together, one band of them. What two spots share with each
// other counts as much as what each shares with the reference.
static bool togetherCase()
{
    const auto deg = [] (double d) { return d * kPi / 180.0; };
    double turn[3], held[3];
    // Mic 1 stands 30 degrees ahead of the reference. Mic 2 is barely heard by the reference
    // (and what little is read there is wrong by 60 degrees), but stands 50 degrees ahead of mic 1.
    const PhaseEdge chain[3] = { { 1, 0, std::polar (0.9, deg (30.0)), 1.0 }, { 2, 1, std::polar (0.9, deg (50.0)), 1.0 }, { 2, 0, std::polar (0.03, deg (140.0)), 0.2 } };
    synchronisePhase (3, chain, 3, turn, held);
    const double one = turn[1] / deg (1.0), two = turn[2] / deg (1.0);
    // Two microphones tied to each other only: each goes half of the way.
    const PhaseEdge loose[1] = { { 1, 2, std::polar (1.0, deg (40.0)), 1.0 } };
    double free[3], freeHeld[3];
    synchronisePhase (3, loose, 1, free, freeHeld);
    // Three readings that cannot all be true (round the triangle they do not add up to nothing):
    // the microphones are held less firmly.
    const PhaseEdge torn[3] = { { 1, 0, std::polar (0.5, deg (90.0)), 1.0 }, { 2, 0, std::polar (0.5, 0.0), 1.0 }, { 1, 2, std::polar (0.5, deg (-90.0)), 1.0 } };
    double pulled[3], pulledHeld[3];
    synchronisePhase (3, torn, 3, pulled, pulledHeld);
    const bool ok = std::abs (one + 30.0) < 3.0 && std::abs (two + 80.0) < 4.0 && held[1] > 0.95 && held[2] > 0.9
                    && std::abs (free[1] / deg (1.0) + 20.0) < 1.0 && std::abs (free[2] / deg (1.0) - 20.0) < 1.0 && pulledHeld[1] < 0.8;
    return report ("several microphones in phase together", ok, "turned by %.1f and %.1f deg (want -30 and -80), held %.2f and %.2f; tied to each other only: %.1f and %.1f; torn: held %.2f",
                   one, two, held[1], held[2], free[1] / deg (1.0), free[2] / deg (1.0), pulledHeld[1]);
}

// Clarity's bands: the cut asked for where it is asked, nothing far from it.
static bool clarityCase()
{
    const float cuts[Clarity::numBands] = { -6.0f, 0.0f, 0.0f, 0.0f, -4.0f, 0.0f };
    const auto db = [&] (double hz) { return 20.0 * std::log10 (std::abs (Clarity::response (cuts, hz, kRate))); };
    // Through the filter itself, as the audio goes.
    const auto section = Clarity::section (0, -6.0, kRate);
    ClarityState state;
    double in = 0.0, out = 0.0;
    for (int i = 0; i < 96000; ++i) { const float x = (float) std::sin (2.0 * kPi * 40.0 * i / kRate), y = state.process (section, x); if (i > 48000) { in += x * x; out += y * y; } }
    const double heard = 10.0 * std::log10 (out / in);
    const bool ok = std::abs (db (40.0) + 6.0) < 0.5 && std::abs (db (1000.0) + 4.0) < 0.6 && std::abs (db (8000.0)) < 0.3 && std::abs (db (350.0)) < 1.6 && std::abs (heard + 6.0) < 0.5;
    return report ("clarity bands", ok, "%.1f dB at 40 Hz (%.1f through the filter), %.1f at 350 Hz, %.1f at 1 kHz, %.1f at 8 kHz", db (40.0), heard, db (350.0), db (1000.0), db (8000.0));
}


// The sum as a whole: a main microphone, a microphone that hears the same instrument 300 samples
// earlier and is like it in the lows only, and a stranger. What the model says of their sum is
// checked against the sum itself; then the cuts that keep its balance, and the phase by frequency.
static bool sumCase (const Fft& fft)
{
    bool ok2 = true;
    const int len = (int) (kRate * 30.0);
    const auto source = programme (len, 211), room = programme (len, 212), other = programme (len, 213), own = programme (len, 214);
    const auto lows = [] (const std::vector<float>& x)
    {
        auto y = x;
        const float k = (float) (1.0 - std::exp (-2.0 * kPi * 400.0 / kRate));
        for (int pass = 0; pass < 2; ++pass) { float lp = 0.0f; for (auto& v : y) { lp += k * (v - lp); v = lp; } }
        return y;
    };
    const auto early = delayed (source, -300.0);
    const auto earlyLows = lows (early), ownLows = lows (own);
    std::vector<float> mainMic ((size_t) len), close ((size_t) len);
    for (int i = 0; i < len; ++i)
    {
        mainMic[(size_t) i] = source[(size_t) i] + 0.7f * room[(size_t) i];
        close[(size_t) i] = earlyLows[(size_t) i] + (own[(size_t) i] - ownLows[(size_t) i]); // the instrument's lows, highs of its own
    }
    const std::vector<float>* signal[3] = { &mainMic, &close, &other };

    SumModel model;
    model.reset (kFrame, kRate);
    FrameSpectrum spectrum[3] { FrameSpectrum (kFrame), FrameSpectrum (kFrame), FrameSpectrum (kFrame) };
    const FrameSpectrum* spectra[3] = { &spectrum[0], &spectrum[1], &spectrum[2] };
    int channel[3];
    for (int c = 0; c < 3; ++c) channel[c] = model.index (c * 2);
    for (int p = 0; p + kFrame <= len; p += kHop)
    {
        for (int c = 0; c < 3; ++c) spectrum[c].compute (fft, signal[c]->data() + p);
        model.accumulate (channel, spectra, 3);
    }

    // The main microphone untouched, the close one delayed to it, the stranger where it is.
    std::vector<SumPath> way (3);
    for (int c = 0; c < 3; ++c)
    {
        way[(size_t) c].channel = channel[c];
        way[(size_t) c].mic = c - 1;
        way[(size_t) c].before[0] = way[(size_t) c].after[0] = 1.0;
    }
    way[1].delay[0] = 300.0;
    SumBands bands;
    bands.build (model, way, kRate);

    // 1. The sum as the model has it, against the sum itself.
    std::vector<float> lined ((size_t) len), recorded ((size_t) len);
    const auto closeLined = delayed (close, 300.0);
    for (int i = 0; i < len; ++i)
    {
        lined[(size_t) i] = mainMic[(size_t) i] + closeLined[(size_t) i] + other[(size_t) i];
        recorded[(size_t) i] = mainMic[(size_t) i] + close[(size_t) i] + other[(size_t) i];
    }
    double heard[2][kFineBands] {};
    for (int which = 0; which < 2; ++which)
        for (int p = 0; p + kFrame <= len; p += kHop)
        {
            spectrum[0].compute (fft, (which == 0 ? lined : recorded).data() + p);
            for (int k = 1; k < model.bins(); ++k)
                if (const int b = (int) std::lround (bandPosition (model.hz (k))); model.hz (k) >= 28.0 && b >= 0 && b < kFineBands)
                    heard[which][b] += std::norm (spectrum[0].bins()[(size_t) k]);
        }
    const std::complex<double> ones[3] = { 1.0, 1.0, 1.0 };
    double worst = 0.0;
    for (double centre : { 125.0, 500.0, 2000.0 })
    {
        double said[2] {}, was[2] {};
        for (int b = 0; b < kFineBands; ++b)
            if (bands.has[b] && bandFrequency (b) >= centre / std::sqrt (2.0) && bandFrequency (b) < centre * std::sqrt (2.0))
            {
                said[0] += bands.power (b, ones); said[1] += bands.recorded[b];
                was[0] += heard[0][b]; was[1] += heard[1][b];
            }
        // Same frames, same window: only the ratio of lined up to recorded is compared, register by register.
        worst = std::max (worst, std::abs (10.0 * std::log10 ((said[0] / said[1]) / (was[0] / was[1]))));
    }

    // 2. Lined up, the lows pile up; the cuts take that back off the microphone that brings it, and leave the stranger alone.
    const std::vector<bool> adjustable { true, true };
    const std::vector<std::complex<double>> untouched ((size_t) (2 * kFineBands), { 1.0, 0.0 });
    const std::vector<SumCuts> none (2);
    // Judged on the music in stretches, as the plugin does: one model per five seconds.
    SumStretches pieces;
    const int keys[3] = { 0, 2, 4 };
    for (int p = 0; p + kFrame <= len; p += kHop)
    {
        for (int c = 0; c < 3; ++c) spectrum[c].compute (fft, signal[c]->data() + p);
        pieces.accumulate (kFrame, kRate, keys, spectra, 3);
    }
    const auto together = pieces.whole();
    double furthest = 0.0;
    for (int k = 1; k < model.bins(); k += 7)
        furthest = std::max (furthest, std::abs (together.between (together.find (0), together.find (2), k) - model.between (0, 1, k)) / (std::abs (model.between (0, 1, k)) + 1.0e-9));
    std::vector<SumBands> stretches;
    for (auto* m : pieces.list()) { stretches.emplace_back(); stretches.back().build (*m, way, kRate); }
    const auto solved = solveBalance (bands, stretches, 2, adjustable, untouched, none, kRate);
    const auto& cuts = solved.cuts;
    const auto* before = solved.before;
    auto half = cuts;
    for (auto& c : half) for (auto& db : c.db) db *= 0.5f;
    double after[Clarity::numBands], halfAfter[Clarity::numBands];
    balanceLeft (bands, stretches, 2, untouched, none, cuts, kRate, after);
    balanceLeft (bands, stretches, 2, untouched, none, half, kRate, halfAfter);
    double strangerMost = 0.0, left = 0.0;
    for (int c = 0; c < Clarity::numBands; ++c) { strangerMost = std::max (strangerMost, (double) std::abs (cuts[1].db[c])); if (c <= 2) left = std::max (left, std::abs (after[c])); }
    const bool sameModel = furthest < 1.0e-3 && stretches.size() >= 3;

    // 3. A microphone that hears the instrument through a stage turning its phase (90 degrees
    //    behind at 300 Hz): the phase to take out is that stage's, and nothing is taken out of the stranger.
    const auto stage = makePhaseTurn (-90.0, 300.0, kRate);
    std::vector<float> turned ((size_t) len);
    { PhaseTurnState state; for (int i = 0; i < len; ++i) turned[(size_t) i] = state.process (stage, early[(size_t) i]); }
    SumModel second;
    second.reset (kFrame, kRate);
    const std::vector<float>* others[3] = { &mainMic, &turned, &other };
    int chan[3];
    for (int c = 0; c < 3; ++c) chan[c] = second.index (c);
    for (int p = 0; p + kFrame <= len; p += kHop)
    {
        for (int c = 0; c < 3; ++c) spectrum[c].compute (fft, others[c]->data() + p);
        second.accumulate (chan, spectra, 3);
    }
    std::vector<SumPath> again (3);
    for (int c = 0; c < 3; ++c) { again[(size_t) c].channel = chan[c]; again[(size_t) c].mic = c - 1; again[(size_t) c].before[0] = again[(size_t) c].after[0] = 1.0; }
    again[1].delay[0] = 300.0;
    SumBands turnedBands;
    turnedBands.build (second, again, kRate);
    std::vector<SumTurn> turns;
    solveSumPhase (turnedBands, 2, { true, true }, turns);
    const int at300 = (int) std::lround (bandPosition (300.0));
    const double found = turns[0].takeOut[at300] * 180.0 / kPi, wanted = phaseTurnAt (stage, 300.0, kRate) * 180.0 / kPi;
    double strangerTurn = 0.0;
    for (int b = 0; b < kFineBands; ++b) strangerTurn = std::max (strangerTurn, (double) std::abs (turns[1].takeOut[b]) * 180.0 / kPi);

    // Two microphones as alike as can be, whose phase leaps from one twelfth of an octave to the
    // next (80 degrees one way, then the other), as through a room: following that would be a
    // filter that rings, and nothing is done. A phase that moves gently is followed.
    const auto crafted = [] (bool leaping, double likeness = 0.9, double steady = 0.0)
    {
        SumBands made;
        made.paths = 2;
        made.mic = { -1, 0 };
        for (auto& t : made.treated) t.assign ((size_t) (kFineBands * 4), {});
        for (int b = 12; b <= 96; ++b)
        {
            const double angle = (leaping ? (b % 2 == 0 ? 80.0 : -80.0) : (steady != 0.0 ? steady : 20.0 * (b - 54) / 12.0)) * kPi / 180.0;
            made.has[b] = true;
            made.parts[b] = made.recorded[b] = 2.0;
            made.treated[0][made.at (b, 0, 0)] = made.treated[0][made.at (b, 1, 1)] = 1.0;
            made.treated[0][made.at (b, 1, 0)] = std::polar (likeness, angle);
            made.treated[0][made.at (b, 0, 1)] = std::polar (likeness, -angle);
        }
        std::vector<SumTurn> found;
        solveSumPhase (made, 1, { true }, found);
        return found[0];
    };
    const auto leaping = crafted (true), gentle = crafted (false);
    double leapMost = 0.0, gentleOff = 0.0;
    for (int b = 24; b <= 84; ++b)
    {
        leapMost = std::max (leapMost, (double) std::abs (leaping.takeOut[b]) * 180.0 / kPi);
        gentleOff = std::max (gentleOff, std::abs ((double) gentle.takeOut[b] * 180.0 / kPi - 20.0 * (b - 54) / 12.0));
    }
    // A likeness of a fifth, as a spot and a distant pair often have in the mids of a real room, is
    // still a likeness: a phase that stands at 100 degrees is taken out whole, not in part.
    const auto faint = crafted (false, 0.2, 100.0);
    double faintOff = 0.0;
    for (int b = 24; b <= 84; ++b) faintOff = std::max (faintOff, std::abs ((double) faint.takeOut[b] * 180.0 / kPi - 100.0));
    ok2 = report ("the sum, a faint likeness", faintOff < 6.0, "alike by 0.20 and 100 deg apart: taken out within %.1f deg", faintOff);
    // And a click through the filter of the gentle one stays a click: how long 90 % of it lasts
    // between 400 Hz and 1.6 kHz, against the same click untouched.
    const auto lasts = [&] (const float* correction)
    {
        std::vector<float> taps;
        designPhaseFir (correction, kRate, 1024, taps);
        Fft wide (8192);
        std::vector<std::complex<float>> x (8192);
        for (int i = 0; i < 1024; ++i) x[(size_t) (i + 2048)] = taps[(size_t) i];
        wide.forward (x.data());
        for (int k = 0; k < 8192; ++k)
        {
            const double hz = std::min (k, 8192 - k) * kRate / 8192.0;
            x[(size_t) k] *= (float) (std::clamp ((hz - 360.0) / 40.0, 0.0, 1.0) * std::clamp ((1760.0 - hz) / 160.0, 0.0, 1.0));
        }
        wide.inverse (x.data());
        double total = 0.0, run = 0.0;
        for (auto& v : x) total += std::norm (v);
        int from = 0, to = 0;
        for (int i = 0; i < 8192; ++i)
        {
            run += std::norm (x[(size_t) i]);
            if (run < 0.05 * total) from = i;
            if (run < 0.95 * total) to = i;
        }
        return 1000.0 * (to - from) / kRate;
    };
    const float flat[kFineBands] {};
    const double click = lasts (flat), through = lasts (gentle.takeOut);

    const bool ok = worst < 0.25 && before[1] > 1.0 && cuts[0].db[1] < -2.0f && strangerMost < 0.3 && left < 0.5 * before[1] && sameModel
                    && std::abs (half[0].db[1] - 0.5f * cuts[0].db[1]) < 0.01f && halfAfter[1] > left && halfAfter[1] < before[1]
                    && std::abs (found - wanted) < 12.0 && strangerTurn < 3.0 && leapMost < 3.0 && gentleOff < 6.0 && through < 1.15 * click;
    report ("the sum, foretold", worst < 0.25, "what lining up does to the sum, by register: the model is within %.2f dB of the sum itself", worst);
    report ("the sum, its balance kept", before[1] > 1.0 && cuts[0].db[1] < -2.0f && strangerMost < 0.3 && left < 0.5 * before[1] && sameModel,
            "lows pile up by %.1f +/-%.1f dB (%d stretches): %.1f dB off the microphone that brings them, %.1f off the stranger, %.2f left", before[1], solved.doubt[1], solved.stretches, cuts[0].db[1], -strangerMost, left);
    report ("the sum, half compensated", std::abs (half[0].db[1] - 0.5f * cuts[0].db[1]) < 0.01f && halfAfter[1] > left && halfAfter[1] < before[1],
            "at 50 %%: %.1f dB off, %.1f dB of the %.1f left", half[0].db[1], halfAfter[1], before[1]);
    report ("the sum, in phase", std::abs (found - wanted) < 12.0 && strangerTurn < 3.0, "a stage of %.0f deg at 300 Hz in a microphone's path: %.0f deg taken out of it; out of the stranger, %.1f",
            wanted, found, strangerTurn);
    return report ("the sum, unsmeared", leapMost < 3.0 && gentleOff < 6.0 && through < 1.15 * click,
                   "a phase that leaps from band to band: %.1f deg followed; a gentle one: within %.1f deg, and a click lasts %.2f ms against %.2f", leapMost, gentleOff, through, click) && ok && ok2;
}

// Claps, measured apart from the music: five of them in a room (each with a reflection and a
// tail), heard by a microphone 4.3 ms before the reference, upside down, duller, with a
// reflection of its own. And a microphone in another room, which never heard them.
static bool clapCase()
{
    const int len = (int) (kRate * 6.5);
    std::mt19937 rng (77);
    std::normal_distribution<float> g (0.0f, 1.0f);
    std::vector<float> claps ((size_t) len, 0.0f), reference ((size_t) len), stranger ((size_t) len);
    for (double at : { 1.0, 2.1, 3.0, 4.2, 5.1 })
    {
        const int start = (int) (at * kRate);
        for (int i = 0; i < (int) (0.3 * kRate) && start + i < len; ++i)
        {
            const float click = std::exp (-(float) i / 48.0f), tail = 0.08f * std::exp (-(float) i / 3800.0f);
            claps[(size_t) (start + i)] += g (rng) * (click + (i > 20 ? tail : 0.0f));
        }
    }
    for (int i = 0; i < len; ++i)
    {
        reference[(size_t) i] = claps[(size_t) i] + (i >= 432 ? 0.5f * claps[(size_t) i - 432] : 0.0f) + 0.0003f * g (rng); // a reflection 9 ms on
        stranger[(size_t) i] = 0.05f * g (rng);
    }
    const double trueLag = -206.4; // 4.3 ms earlier
    auto close = delayed (claps, trueLag);
    {
        float lp = 0.0f;
        const float k = (float) (1.0 - std::exp (-2.0 * kPi * 7000.0 / kRate));
        std::vector<float> dull (close.size());
        for (size_t i = 0; i < close.size(); ++i) { lp += k * (close[i] - lp); dull[i] = lp; }
        for (size_t i = 0; i < close.size(); ++i) close[i] = -(dull[i] + (i >= 144 ? 0.6f * dull[i - 144] : 0.0f)) + 0.0003f * g (rng); // its own reflection 3 ms on
    }

    ClapMatcher matcher (kFrame);
    ClapCollector heard, elsewhere;
    std::vector<int> found;
    std::vector<float> frame ((size_t) kFrame);
    int clapsFound = 0;
    for (int p = 0; p + kFrame <= len; p += kHop)
    {
        findClaps (reference.data() + p, kFrame, kRate, kFrame / 4, 3 * kFrame / 4, found);
        for (int at : found)
        {
            const int from = p + at - kFrame / 2;
            if (from < 0 || from + kFrame > len) continue;
            ++clapsFound;
            matcher.setReference (reference.data() + from, kFrame / 2, kRate);
            double lag = 0.0, quality = 0.0;
            int polarity = 1;
            if (matcher.match (close.data() + from, -0.175 * kRate, 0.003 * kRate, lag, quality, polarity)) heard.add (lag, quality, polarity);
            if (matcher.match (stranger.data() + from, -0.175 * kRate, 0.175 * kRate, lag, quality, polarity)) elsewhere.add (lag, quality, polarity);
        }
    }
    const auto m = heard.measure(), none = elsewhere.measure();
    // (The duller microphone is also a touch later: its low-pass holds the clap back by about half a sample.)
    const bool ok = clapsFound == 5 && m.count == 5 && std::abs (m.lag - trueLag) < 0.6 && m.spread < 0.2 && m.polarity == -1 && m.quality > 0.4 && none.count == 0;
    return report ("claps", ok, "%d claps found, %d matched: %.2f samples (want %.1f), within %.2f, polarity %+d, alike %.2f; stranger: %d",
                   clapsFound, m.count, m.lag, trueLag, m.spread, m.polarity, m.quality, none.count);
}

// The mix read back from the mix bus: a main pair, a spot that hears the same instrument (at -8 dB,
// leaning left), a mono track panned right, a muted one; a room and a singer without the plugin
// on top, and the whole of it 240 samples late.
static bool mixCase (const Fft& fft)
{
    const int len = (int) (kRate * 24.0);
    const auto source = programme (len, 301), hallL = programme (len, 302), hallR = programme (len, 303), other = programme (len, 304), singer = programme (len, 305), own = programme (len, 306);
    std::vector<std::vector<float>> out (6, std::vector<float> ((size_t) len));
    const auto at = [&] (const std::vector<float>& v, int i) { return i >= 0 ? v[(size_t) i] : 0.0f; };
    for (int i = 0; i < len; ++i)
    {
        out[0][(size_t) i] = source[(size_t) i] + 0.6f * hallL[(size_t) i];                     // main L
        out[1][(size_t) i] = at (source, i - 9) + 0.6f * hallR[(size_t) i];                     // main R
        out[2][(size_t) i] = 1.2f * at (source, i - 1) + 0.3f * own[(size_t) i];                // spot L, lined up
        out[3][(size_t) i] = 1.1f * at (source, i - 4) + 0.3f * at (own, i - 7);                // spot R
        out[4][(size_t) i] = other[(size_t) i];                                                  // mono
        out[5][(size_t) i] = 0.8f * at (other, i - 30) + 0.2f * source[(size_t) i];              // muted
    }
    const double fader = 0.7, want[6][2] = { { fader, 0.0 }, { 0.0, fader }, { 0.398 * fader, 0.0 }, { 0.0, 0.25 * fader }, { 0.2 * fader, 0.6 * fader }, { 0.0, 0.0 } };
    std::vector<float> bus[2] { std::vector<float> ((size_t) len), std::vector<float> ((size_t) len) };
    for (int b = 0; b < 2; ++b)
        for (int i = 0; i < len; ++i)
        {
            double v = 0.15 * singer[(size_t) i];
            for (int o = 0; o < 6; ++o) v += want[o][b] * at (out[(size_t) o], i - 240);
            for (int echo = 1; echo <= 6; ++echo) v += 0.06 * at (source, i - 240 - echo * (1500 + 131 * b)); // the room of a reverberation unit
            bus[b][(size_t) i] = (float) v;
        }

    MixLearner learner;
    std::vector<FrameSpectrum> spectra (8, FrameSpectrum (kFrame));
    std::vector<const FrameSpectrum*> outputs;
    std::vector<int> keys;
    for (int o = 0; o < 6; ++o) { outputs.push_back (&spectra[(size_t) o]); keys.push_back (o); }
    for (int p = 0; p + kFrame <= len; p += kFrame)
    {
        for (int o = 0; o < 6; ++o) spectra[(size_t) o].compute (fft, out[(size_t) o].data() + p);
        for (int b = 0; b < 2; ++b) spectra[(size_t) (6 + b)].compute (fft, bus[b].data() + p);
        learner.accumulate (fft, kRate, keys, outputs, spectra[6], spectra[7]);
    }
    const auto readings = learner.solve();
    double worst = 0.0;
    bool all = readings.size() == 6;
    for (size_t o = 0; o < readings.size(); ++o)
        for (int b = 0; b < 2; ++b)
        {
            all &= readings[o].valid || std::abs (readings[o].gain[b]) < 0.05;
            worst = std::max (worst, std::abs (readings[o].gain[b] - want[o][b]) / fader);
        }
    // And a bus these tracks never reached.
    MixLearner lost;
    for (int p = 0; p + kFrame <= len; p += kFrame)
    {
        for (int o = 0; o < 4; ++o) spectra[(size_t) o].compute (fft, out[(size_t) o].data() + p);
        for (int b = 0; b < 2; ++b) spectra[(size_t) (6 + b)].compute (fft, (b == 0 ? singer : hallR).data() + p);
        spectra[7].compute (fft, singer.data() + p);
        lost.accumulate (fft, kRate, { 0, 1, 2, 3 }, { outputs[0], outputs[1], outputs[2], outputs[3] }, spectra[6], spectra[7]);
    }
    bool none = true;
    for (auto& r : lost.solve()) none &= ! r.valid;
    const bool ok = all && worst < 0.04 && learner.offset() == 240 && learner.explained() > 0.7 && none;
    return report ("the mix, read from the bus", ok, "every gain within %.3f of its own (main at 1), bus %d samples late, %.0f %% accounted for; spot %.1f dB (want -8.0)%s",
                   worst, learner.offset(), 100.0 * learner.explained(), readings.size() == 6 && readings[0].gain[0] > 0.0 ? 20.0 * std::log10 (std::abs (readings[2].gain[0]) / readings[0].gain[0]) : 0.0, none ? "" : "; heard in a bus it never reached");
}

int main()
{
    Fft fft (kFrame);
    bool ok = true;
    ok &= delayCase (fft, "identical", 0.0, 1, 0.0f, 0.01);
    ok &= delayCase (fft, "spot 3 m ahead of main", -420.0, 1, 0.0f, 0.01);
    ok &= delayCase (fft, "sub-sample", 137.37, 1, 0.0f, 0.01);
    ok &= delayCase (fft, "inverted polarity", 512.25, -1, 0.0f, 0.01);
    ok &= delayCase (fft, "far ambience (30 m)", 4198.6, 1, 0.0f, 0.02);
    ok &= delayCase (fft, "spill as loud as the source", 250.5, 1, 1.0f, 0.03);
    ok &= delayCase (fft, "spill 12 dB above the source", -88.8, -1, 4.0f, 0.1);
    ok &= peaksCase (fft);
    ok &= rangeCase (fft);
    ok &= unrelatedCase (fft);
    ok &= gateCase (fft);
    ok &= phaseCase (fft);
    ok &= hallCase (fft);
    ok &= noiseCurveCase (fft);
    ok &= gainCase (fft);
    ok &= ownSourceCase (fft);
    ok &= zoneCase (fft);
    ok &= fractionCase();
    ok &= geometryCase();
    ok &= evenCase (fft);
    ok &= attacksCase (fft);
    ok &= turnCase();
    ok &= clarityCase();
    ok &= togetherCase();
    ok &= sumCase (fft);
    ok &= clapCase();
    ok &= mixCase (fft);
    return ok ? 0 : 1;
}
