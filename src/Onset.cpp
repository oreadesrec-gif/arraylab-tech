#include "Onset.h"
#include <algorithm>
#include <cmath>

namespace arraylab
{
void OnsetSpectrum::prepare (double sampleRate, int frameSize)
{
    step = std::max (1, (int) std::lround (sampleRate / 8000.0));
    rate = sampleRate / step;
    frame = frameSize;
    length = frameSize / step;
    int size = 1;
    while (size < length) size *= 2;
    data.assign ((size_t) size, {});
    level.assign ((size_t) length, 0.0f);
    rises.assign ((size_t) length, 0.0f);
    queue.assign ((size_t) length, 0);
}

void OnsetSpectrum::compute (const Fft& fft, const float* samples)
{
    if (length == 0 || fft.size() != (int) data.size())
        return;
    std::fill (rises.begin(), rises.end(), 0.0f);

    // A rise is read against the loudest the register has been in the 2 to 12 ms before.
    const int near = std::max (1, (int) (0.002 * rate)), far = std::max (near + 1, (int) (0.012 * rate));
    const double smooth = 1.0 - std::exp (-1.0 / (0.0004 * rate));
    const double sampleRate = rate * step;

    for (const double cut : { 300.0, 1200.0, 4000.0 }) // everything above each
    {
        const double a = std::exp (-2.0 * kPi * cut / sampleRate);
        double low = 0.0, mean = 0.0;
        for (int i = 0; i < length; ++i)
        {
            double e = 0.0;
            const float* in = samples + (size_t) i * (size_t) step;
            for (int j = 0; j < step; ++j) { low = a * low + (1.0 - a) * in[j]; const double h = in[j] - low; e += h * h; }
            level[(size_t) i] = (float) (e / step);
            mean += e / step;
        }
        mean /= length;
        if (mean <= 0.0)
            continue;

        double s = 0.0;
        for (int i = 0; i < length; ++i)
        {
            s += smooth * (level[(size_t) i] - s);
            level[(size_t) i] = (float) std::log (s + 1.0e-4 * mean);
        }

        // Sliding maximum of level over [i - far, i - near], with a queue of falling values.
        int head = 0, tail = 0;
        for (int i = far; i < length; ++i)
        {
            const int entering = i - near;
            for (int j = (i == far ? i - far : entering); j <= entering; ++j)
            {
                while (tail > head && level[(size_t) queue[(size_t) (tail - 1)]] <= level[(size_t) j]) --tail;
                queue[(size_t) tail++] = j;
            }
            while (queue[(size_t) head] < i - far) ++head;
            // Above half a decibel, and no single attack outweighs the others: 6 dB at most.
            const float rise = level[(size_t) i] - level[(size_t) queue[(size_t) head]];
            rises[(size_t) i] += std::clamp (rise - 0.115f, 0.0f, 0.7f);
        }
    }

    // The filters start from nothing at the head of the frame: leave it out, and window the rest.
    // Attacks are all positive: taken as they are, every frame would share the same slow swell
    // with every other. Only their departures from the frame's own average are kept.
    const int skip = (int) (0.025 * rate);
    double total = 0.0, weights = 0.0;
    for (int i = skip; i < length; ++i)
    {
        level[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / length));
        total += rises[(size_t) i] * level[(size_t) i];
        weights += level[(size_t) i];
    }
    const float average = weights > 0.0 ? (float) (total / weights) : 0.0f;
    std::fill (data.begin(), data.end(), std::complex<float> {});
    for (int i = skip; i < length; ++i)
        data[(size_t) i] = (rises[(size_t) i] - average) * level[(size_t) i];
    fft.forward (data.data());
}

void OnsetSpectrum::add (const OnsetSpectrum& other)
{
    if (other.data.size() == data.size())
        for (size_t i = 0; i < data.size(); ++i)
            data[i] += other.data[i];
}

//==============================================================================
void OnsetEstimator::reset (int size, int decimation, double maxLag)
{
    n = size;
    step = std::max (1, decimation);
    reachLags = std::clamp ((int) std::ceil (maxLag / step) + 2, 0, std::max (0, size / 2 - 2));
    numFrames = 0;
    sum.clear(); sumSq.clear(); // reallocated on first use
}

void OnsetEstimator::accumulate (const Fft& fft, std::vector<std::complex<float>>& c, const OnsetSpectrum& ref, const OnsetSpectrum& tgt, double sampleRate)
{
    if (n == 0 || reachLags == 0 || ref.size() != n || tgt.size() != n || fft.size() != n)
        return;
    if (sum.empty())
    {
        sum.assign ((size_t) (2 * reachLags + 1), 0.0);
        sumSq.assign ((size_t) (2 * reachLags + 1), 0.0);
    }

    // This frame's own correlation, with the slow swell of people playing together taken out:
    // nothing slower than about a hundredth of a second is kept.
    const auto& x = ref.bins();
    const auto& y = tgt.bins();
    const double hzPerBin = sampleRate / step / n;
    c.assign ((size_t) n, {});
    for (int k = 1; k < n / 2; ++k)
    {
        const double t = std::clamp ((k * hzPerBin - 30.0) / 90.0, 0.0, 1.0);
        if (t <= 0.0) continue;
        c[(size_t) k] = y[(size_t) k] * std::conj (x[(size_t) k]) * (float) (t * t * (3.0 - 2.0 * t));
        c[(size_t) (n - k)] = std::conj (c[(size_t) k]);
    }
    fft.inverse (c.data());
    for (int lag = -reachLags; lag <= reachLags; ++lag)
    {
        const double v = c[(size_t) ((lag + n) % n)].real();
        sum[(size_t) (lag + reachLags)] += v;
        sumSq[(size_t) (lag + reachLags)] += v * v;
    }
    ++numFrames;
}

ArrivalResult OnsetEstimator::estimate (double sampleRate, SearchRange range) const
{
    ArrivalResult r;
    r.frames = numFrames;
    if (numFrames < 4 || sum.empty())
        return r;

    const int lo = (int) std::ceil (std::max (range.minLag / step, -(double) reachLags));
    const int hi = (int) std::floor (std::min (range.maxLag / step, (double) reachLags));
    if (hi - lo < 64)
        return r;
    const auto at = [&] (int lag) { return sum[(size_t) (lag + reachLags)]; };

    // How high does the correlation get by chance? Its median, and the spread around it.
    std::vector<double> sorted ((size_t) (hi - lo + 1));
    for (int i = lo; i <= hi; ++i) sorted[(size_t) (i - lo)] = at (i);
    std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
    const double median = sorted[sorted.size() / 2];
    for (auto& v : sorted) v = std::abs (v - median);
    std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
    const double sigma = 1.4826 * sorted[sorted.size() / 2];
    if (sigma <= 0.0)
        return r;

    const double rate = sampleRate / step;
    const int apart = std::max (2, (int) (0.003 * rate)), around = std::max (1, (int) (0.00075 * rate));
    int picked[ArrivalResult::maxFound];
    for (int found = 0; found < ArrivalResult::maxFound; ++found)
    {
        int best = 0;
        bool any = false;
        for (int i = lo; i <= hi; ++i) // lags are mostly negative: no sentinel value will do
        {
            bool taken = false;
            for (int p = 0; p < found; ++p) taken |= std::abs (picked[p] - i) < apart;
            if (! taken && (! any || at (i) > at (best))) { best = i; any = true; }
        }
        if (! any)
            break;
        picked[found] = best;
        const double height = (at (best) - median) / sigma;
        if (height < 3.0)
            break;

        // Is it the whole passage speaking, or two notes that happened to coincide? The total
        // against how much it varied from frame to frame: one lucky frame scores about 1, the
        // same arrival seen in every frame scores the square root of their number.
        double score = 0.0;
        for (int i = std::max (lo, best - 1); i <= std::min (hi, best + 1); ++i)
        {
            const double total = at (i), squares = sumSq[(size_t) (i + reachLags)];
            const double varied = squares - total * total / numFrames;
            if (total > 0.0 && varied > 0.0)
                score = std::max (score, total / std::sqrt (varied));
        }

        // The middle of what stands out around the top: a wide instrument is a few arrivals side by side.
        double weight = 0.0, moment = 0.0;
        for (int i = std::max (lo, best - around); i <= std::min (hi, best + around); ++i)
        {
            const double w = std::max (0.0, at (i) - median - 0.5 * (at (best) - median));
            weight += w;
            moment += w * (i - best);
        }
        r.found[r.count++] = { (best + (weight > 0.0 ? moment / weight : 0.0)) * step, score, height };
    }
    return r;
}
}
