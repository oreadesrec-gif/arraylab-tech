#pragma once
#include "DelayEstimator.h"
#include <complex>
#include <vector>

namespace arraylab
{
/** The note attacks of one analysis frame: where the level jumps, in three registers, read at a
    reduced rate. A room blurs the waveform of a distant microphone far more than it blurs the
    moment a note starts, so attacks tell when a sound arrives where the waveform no longer can. */
class OnsetSpectrum
{
public:
    /** `frameSize` samples at `sampleRate` come in; the attacks are kept at about 8 kHz. */
    void prepare (double sampleRate, int frameSize);
    void compute (const Fft& fft, const float* samples);
    /** Becomes the attacks of two channels taken together (the capsules of a stereo spot). */
    void add (const OnsetSpectrum& other);

    /** Size of the transform this needs. */
    int size() const noexcept            { return (int) data.size(); }
    int decimation() const noexcept      { return step; }
    const std::vector<std::complex<float>>& bins() const noexcept { return data; }

private:
    double rate = 0.0;
    int step = 1, length = 0, frame = 0;
    std::vector<std::complex<float>> data;
    std::vector<float> level, rises;
    std::vector<int> queue;
};

/** One arrival: how much later this microphone hears the sound than the reference (samples at
    the full rate, negative when it hears it first), and how well it is supported. */
struct Arrival
{
    double lag = 0.0;
    double score = 0.0;     // how steadily the music confirms it: about the square root of the
                            // number of stretches of music that each show it on their own
    double height = 0.0;    // how far it stands above the rest of the correlation (in spreads)
};

struct ArrivalResult
{
    static constexpr int maxFound = 3;
    int frames = 0, count = 0;
    Arrival found[maxFound];          // tallest first
    bool anchor = false;              // set by whoever weighs the evidence: the delay is to stay by this arrival

    /** One or two notes that happen to coincide score under 2, and between unrelated microphones
        the best of a passage stays near 3. Beyond that the same arrival was seen again and again:
        it stands on its own. */
    bool sure (int k = 0) const noexcept   { return count > k && found[k].score >= 3.6 && found[k].height >= 6.0; }
    /** Worth asking the waveform about: believed if it shows a peak there too. */
    bool likely (int k = 0) const noexcept { return count > k && found[k].score >= 2.5 && found[k].height >= 5.0; }
};

/** Accumulates, frame after frame, how the attacks of a microphone line up with those of a
    reference. Coarse (a fraction of a millisecond) but hard to fool: the waveform then refines it.

    Musicians play together, so the attacks of any two microphones on the same piece coincide
    within a few hundredths of a second whether or not they hear the same instrument. That
    shows as a broad swell; an acoustic arrival is a sharp peak, a millisecond wide. Only what
    is sharp is kept. */
class OnsetEstimator
{
public:
    /** `maxLag`: the furthest arrival worth keeping, in samples at the full rate. */
    void reset (int size, int decimation = 1, double maxLag = 0.0);
    void accumulate (const Fft& fft, std::vector<std::complex<float>>& scratch, const OnsetSpectrum& reference, const OnsetSpectrum& target, double sampleRate);
    ArrivalResult estimate (double sampleRate, SearchRange range) const;
    int frames() const noexcept { return numFrames; }

private:
    int n = 0, step = 1, reachLags = 0, numFrames = 0;
    std::vector<double> sum, sumSq;   // per lag, over the frames: the correlation, and its square
};
}
