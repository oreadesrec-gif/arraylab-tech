#pragma once
#include "Scene.h"
#include <cmath>
#include <complex>

namespace arraylab
{
/** What two microphones share in one band. `value` points where `a` stands against `b` (its
    angle is the phase of a less that of b) and is as long as they have in common; `sure` says
    how far that angle can be trusted (0..1). Microphone 0 is the reference: it is never turned. */
struct PhaseEdge
{
    int a = 0, b = 0;
    std::complex<double> value;
    double sure = 0.0;
};

/** One band of several microphones, put in phase all together. Lining each microphone up with the
    reference alone is not the same thing: two spots on one instrument may share far more with
    each other than either does with a distant pair, and then it is between them that the sum is
    won or lost. Here every pair has its say, by what it shares: the rotations returned (radians,
    to be applied to each microphone) make the whole add up as fully as it can. `held` tells, for
    each, how firmly its rotation is fixed (0..1): by how much the pairs it belongs to agree, and
    how far the surest of them can be trusted. */
inline void synchronisePhase (int numMics, const PhaseEdge* edges, int numEdges, double* rotation, double* held)
{
    for (int i = 0; i < numMics; ++i) { rotation[i] = 0.0; held[i] = 0.0; }
    for (int sweep = 0; sweep < 40; ++sweep)
    {
        double moved = 0.0;
        for (int i = 1; i < numMics; ++i)
        {
            // Everything this microphone is tied to, seen from where the others now stand.
            std::complex<double> pull {};
            for (int e = 0; e < numEdges; ++e)
            {
                if (edges[e].a == i)      pull += edges[e].value * std::polar (1.0, -rotation[edges[e].b]);
                else if (edges[e].b == i) pull += std::conj (edges[e].value * std::polar (1.0, rotation[edges[e].a]));
            }
            if (std::abs (pull) <= 1.0e-12) continue;
            const double wanted = -std::arg (pull);
            moved = std::max (moved, std::abs (std::remainder (wanted - rotation[i], 2.0 * kPi)));
            rotation[i] = wanted;
        }

        // Then all of them at once against the reference. Microphones tied firmly to each other
        // and only loosely to the reference would otherwise creep towards it a little per sweep,
        // and stop somewhere different in every band.
        std::complex<double> common {};
        for (int e = 0; e < numEdges; ++e)
        {
            if (edges[e].b == 0 && edges[e].a != 0)      common += edges[e].value * std::polar (1.0, rotation[edges[e].a]);
            else if (edges[e].a == 0 && edges[e].b != 0) common += std::conj (edges[e].value) * std::polar (1.0, rotation[edges[e].b]);
        }
        if (std::abs (common) > 1.0e-12)
        {
            const double turn = -std::arg (common);
            moved = std::max (moved, std::abs (turn));
            for (int i = 1; i < numMics; ++i) rotation[i] = std::remainder (rotation[i] + turn, 2.0 * kPi);
        }
        if (moved < 1.0e-4) break;
    }

    // With nothing tying them to the reference the microphones are only held to each other: of
    // all the ways to satisfy that, the one that turns them least on the whole is kept.
    double anchor = 0.0;
    for (int e = 0; e < numEdges; ++e)
        if (edges[e].a == 0 || edges[e].b == 0) anchor += std::abs (edges[e].value);
    if (anchor <= 1.0e-12)
    {
        std::complex<double> mean {};
        for (int i = 1; i < numMics; ++i) mean += std::polar (1.0, rotation[i]);
        if (std::abs (mean) > 1.0e-9)
            for (int i = 1; i < numMics; ++i) rotation[i] = std::remainder (rotation[i] - std::arg (mean), 2.0 * kPi);
    }

    for (int i = 1; i < numMics; ++i)
    {
        std::complex<double> pull {};
        double most = 0.0, sure = 0.0;
        for (int e = 0; e < numEdges; ++e)
        {
            if (edges[e].a != i && edges[e].b != i) continue;
            pull += edges[e].a == i ? edges[e].value * std::polar (1.0, rotation[i] - rotation[edges[e].b])
                                    : edges[e].value * std::polar (1.0, rotation[edges[e].a] - rotation[i]);
            most += std::abs (edges[e].value);
            sure = std::max (sure, edges[e].sure);
        }
        held[i] = most > 0.0 ? std::max (0.0, pull.real()) / most * sure : 0.0;
    }
}
}
