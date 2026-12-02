#pragma once
#include "Fft.h"
#include "Scene.h"
#include <complex>
#include <vector>

namespace arraylab
{
/** One candidate delay: where the correlation peaks, and how high (negative = inverted polarity). */
struct Peak
{
    double lag = 0.0;
    float value = 0.0f;
    float gainDb = 0.0f; // how much fuller the sum with the main array gets if this delay is used
};

/** Result of comparing one microphone against a reference. */
struct DelayResult
{
    bool   valid = false;
    double delaySamples = 0.0; // > 0: this mic hears the source later than the reference
    int    polarity = 1;       // -1: inverted relative to the reference
    double confidence = 0.0;   // 0..1, share of the spectrum that agrees on this delay
    int    frames = 0;         // analysis frames that went into it
    bool   reliable = false;   // the peak stands clear of the floor: safe to apply
    bool   coarse = false;     // the delay is where the note attacks arrive; the waveform could not refine it
    bool   focused = false;    // it was looked for where the attacks arrive, not over the whole range
    double snr = 0.0;          // peak height over the correlation floor
    double clusterLag = 0.0;   // where the correlation gathers most, taken over a millisecond and a half...
    double clusterRatio = 0.0; // ...and how far that stands above what is usual elsewhere
    int    numPeaks = 0;       // candidates, strongest first; peaks[0] is the one chosen
    Peak   peaks[kMaxPeaks];
};

/** Delays outside this range are not considered (in samples). When the arrival is already known
    roughly, `focus` narrows where the delay itself is looked for; the rest of the range still
    serves to tell a real peak from the floor. */
struct SearchRange
{
    double minLag = -1.0e9, maxLag = 1.0e9;
    double focusMin = -1.0e9, focusMax = 1.0e9;
    bool focused() const noexcept { return focusMin > -1.0e8 || focusMax < 1.0e8; }
    SearchRange within (double centre, double halfWidth) const noexcept { return { minLag, maxLag, centre - halfWidth, centre + halfWidth }; }
};

/** The correlation over the search range, thinned for display. */
struct CorrelationCurve
{
    double minLag = 0.0, maxLag = 0.0;
    std::vector<float> points;
};

/** Phase of the microphone against its reference once delay and polarity are taken out,
    per 1/12 octave, and how far each value can be trusted (0..1). */
struct PhaseCurve
{
    bool valid = false;
    float phase[kFineBands] {};
    float trust[kFineBands] {};
};

/** Extra delay of the lows, mids and highs around the overall delay, in ms. */
struct ZoneDelays
{
    bool valid = false;
    double lowMs = 0.0, midMs = 0.0, highMs = 0.0;
};

ZoneDelays zoneDelays (const PhaseCurve&);

/** How two microphones add up, judged as the ear would. Fuller is better, but not at any price:
    a sum that piles up in one band and cancels in the next is coloured, and that is heard long
    before a fraction of a decibel of level is. `fullDb` is the gain of the sum over the two
    taken apart, averaged over the 1/12 octaves; `rippleDb` is how far that gain swings from one
    part of the spectrum to the next (the bumps and dips left once the broad trend is taken out,
    read a quarter of an octave at a time, as closely spaced teeth of a comb are not heard). */
struct SumQuality
{
    double fullDb = 0.0, rippleDb = 0.0;
    /** The yardstick: as full as can be, and as even. */
    double score() const noexcept { return fullDb - rippleDb; }
};

/** From the ratio, band by band, of the power of a sum to the power of its parts (below zero: no reading). */
SumQuality sumQuality (const double* ratio);

/** How far a phase value can be trusted (0..1), from the coherence it was read at
    and the number of independent averages behind it. */
double phaseTrust (double coherence, double averages);

/** Windowed spectrum of one analysis frame. */
class FrameSpectrum
{
public:
    explicit FrameSpectrum (int frameSize);
    /** `samples` must hold frameSize values. */
    void compute (const Fft& fft, const float* samples);
    /** Becomes the spectrum of the sum of several signals framed at the same position. */
    void setSum (const FrameSpectrum* const* parts, int numParts);
    const std::vector<std::complex<float>>& bins() const noexcept { return data; }
    double energy() const noexcept { return frameEnergy; }

private:
    std::vector<std::complex<float>> data;
    std::vector<float> window;
    double frameEnergy = 0.0;
};

/** Accumulates the cross-spectrum between a reference and a target over as
    many frames of programme material as you feed it. From it come the delay
    (coherence-weighted cross-correlation), the candidate peaks, and the phase
    left over in each 1/12 octave. Longer accumulation makes every figure
    steadier; it never needs a click or a test signal. */
class DelayEstimator
{
public:
    DelayEstimator() = default;
    void reset (int frameSize);

    /** Returns false when the frame was left out: silence, or the target far
        below its recent level (its instrument is not playing, only spill).

        With `ownSourceOnly`, only the moments and frequencies where the target is
        louder than usual against the reference are kept. A spot is close to its
        instrument, so that is where its instrument is what it hears; spill from the
        other players, which the reference hears better, is left out. Without it the
        loudest thing the two microphones share wins, whoever is playing. */
    bool accumulate (const FrameSpectrum& reference, const FrameSpectrum& target, bool ownSourceOnly = true);

    /** `weighted` = false keeps to the plain first pass, for comparison. */
    DelayResult estimate (const Fft& fft, double sampleRate, std::vector<std::complex<float>>& scratch,
                          SearchRange range = {}, CorrelationCurve* curve = nullptr, bool weighted = true) const;

    /** A sound common to two microphones seldom shows as one sharp peak: a wide instrument, or a
        room, spreads it over a millisecond or so. This much above the usual, the gathering is real. */
    static constexpr double clusterSure = 8.0;

    struct Correlation
    {
        int lo = 0, hi = 0;         // range of lags worth reading
        int focusLo = 0, focusHi = 0; // where the delay itself is to be looked for
        int numBins = 0;            // frequencies behind it
        int clusterLag = 0;
        double clusterRatio = 0.0;
    };

    /** The cross-correlation itself, left in `c` (lag i at index (i + size) % size). */
    bool correlation (const Fft& fft, double sampleRate, std::vector<std::complex<float>>& c, SearchRange range,
                      bool weighted, Correlation& info) const;

    /** Sharpens a delay to a fraction of a sample from the slope of the phase. */
    double refineDelay (double sampleRate, double delaySamples, int polarity) const;

    PhaseCurve phaseCurve (double sampleRate, double delaySamples, int polarity) const;

    /** What lining up is for. If this microphone is moved by -lag, given this polarity and
        turned by `rotation` radians, how much fuller does its sum with the reference get?
        In dB, averaged over the 1/12 octaves between lowHz and highHz so that no register
        outweighs another. +3 dB: the two add up perfectly. 0 dB: they have nothing in common.
        Below 0: they cancel. `limit` = true answers for a perfect phase correction in every band.
        `level` is the microphone's gain in the mix against the reference (1 = as recorded). */
    double sumGain (double sampleRate, double lag, int polarity, double rotation = 0.0, bool limit = false,
                    double lowHz = 63.0, double highHz = 4000.0, double level = 1.0) const;

    /** The same sum, judged for fullness and for evenness. `turn`, if given, holds for each 1/12
        octave what a phase stage does to this microphone (unit vectors). */
    SumQuality quality (double sampleRate, double lag, int polarity, double level = 1.0,
                        double lowHz = 63.0, double highHz = 4000.0, const std::complex<double>* turn = nullptr) const;

    /** The delays most likely to make that sum fullest: peaks of the correlation weighted exactly as
        sumGain weighs the spectrum. The sign of their `value` is the polarity, its size how many times
        the peak stands above the floor of that correlation (1 when the range is too narrow to tell);
        score them with sumGain. */
    int gainCandidates (const Fft& fft, double sampleRate, std::vector<std::complex<float>>& scratch, SearchRange range,
                        Peak* found, int maxFound, double lowHz = 63.0, double highHz = 4000.0, double level = 1.0) const;

    /** What sumGain adds up, laid out band by band: the powers of each 1/12 octave and what the two
        microphones share there, turned back by `lag`. For trying many phase settings at once. */
    struct Bands
    {
        std::complex<double> cross[kFineBands];
        double xx[kFineBands] {}, yy[kFineBands] {};
        bool valid[kFineBands] {};
    };
    void bands (double sampleRate, double lag, Bands&) const;

    /** Direction of the leftover phase, weighted the same way: minus its angle is the best single rotation. */
    std::complex<double> sumVector (double sampleRate, double lag, int polarity, double lowHz = 63.0, double highHz = 4000.0, double level = 1.0) const;

    /** What the two microphones share in each 1/12 octave once this one is moved by -lag and given
        this polarity: a vector whose angle is the phase left over and whose length is how alike
        they are there (0..1); and how many independent readings stand behind it. */
    void coherence (double sampleRate, double lag, int polarity, std::complex<double>* gamma, double* averages) const { transfer (sampleRate, lag, polarity, gamma, averages); }

    int frames() const noexcept { return numFrames; }
    int skipped() const noexcept { return numSkipped; }

private:
    void transfer (double sampleRate, double delaySamples, int polarity, std::complex<double>* gamma, double* averages) const;
    bool band (int b, double sampleRate, double delaySamples, std::complex<double>& cross, double& xx, double& yy, int& bins) const;

    int n = 0, numFrames = 0, numSkipped = 0;
    double recentPeak = 0.0;
    std::vector<std::complex<float>> sxy;
    std::vector<float> sxx, syy;
    std::vector<float> allXx, allYy; // everything heard so far, per group of bins: the usual balance
    double kept = 0.0, offered = 0.0; // share of the material that passed the own-source test
};
}
