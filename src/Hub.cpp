#include "Hub.h"
#include "PhaseFir.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace arraylab
{
namespace
{
double wrapPhase (double p) { return p - 2.0 * kPi * std::round (p / (2.0 * kPi)); }

/** The settings a snapshot (A, B, C) holds: how a microphone is lined up and panned. */
void copyAlignment (const MicState& from, MicState& to)
{
    to.enabled = from.enabled; to.flip = from.flip; to.alignTo = from.alignTo; to.strategy = from.strategy;
    to.delayOn = from.delayOn; to.polarityOn = from.polarityOn; to.phaseOn = from.phaseOn;
    to.offsetMs = from.offsetMs; to.phaseAmount = from.phaseAmount;
    to.manualDelay = from.manualDelay; to.manualDelayMs = from.manualDelayMs; to.manualDelayRMs = from.manualDelayRMs;
    to.balanceShare = from.balanceShare; to.clarityShare = from.clarityShare;
    to.phaseLowHz = from.phaseLowHz; to.phaseHighHz = from.phaseHighHz; to.phaseRotationDeg = from.phaseRotationDeg;
    to.phasePivotHz = from.phasePivotHz; to.phaseTrimMs = from.phaseTrimMs;
    to.rotationOn = from.rotationOn;
    for (int r = 0; r < kNumRefs; ++r) { to.peakLocked[r] = from.peakLocked[r]; to.peakLag[r] = from.peakLag[r]; }
    to.panOn = from.panOn; to.panFollowsPlan = from.panFollowsPlan; to.pan = from.pan;
    to.timeDifference = from.timeDifference; to.pairPanOn = from.pairPanOn; to.pairWidth = from.pairWidth;
}

void writeAlignment (juce::ValueTree& t, const MicState& m)
{
    t.setProperty ("enabled", m.enabled, nullptr);    t.setProperty ("flip", m.flip, nullptr);
    t.setProperty ("alignTo", (int) m.alignTo, nullptr); t.setProperty ("strategy", (int) m.strategy, nullptr);
    t.setProperty ("delayOn", m.delayOn, nullptr);    t.setProperty ("polarityOn", m.polarityOn, nullptr);
    t.setProperty ("phaseOn", m.phaseOn, nullptr);    t.setProperty ("offsetMs", m.offsetMs, nullptr);
    t.setProperty ("phaseAmount", m.phaseAmount, nullptr); t.setProperty ("phaseRotation", m.phaseRotationDeg, nullptr);
    t.setProperty ("rotationOn", m.rotationOn, nullptr);
    t.setProperty ("manualDelay", m.manualDelay, nullptr); t.setProperty ("manualDelayMs", m.manualDelayMs, nullptr);
    t.setProperty ("manualDelayRMs", m.manualDelayRMs, nullptr);
    t.setProperty ("balanceShare", m.balanceShare, nullptr); t.setProperty ("clarityShare", m.clarityShare, nullptr);
    t.setProperty ("phasePivot", m.phasePivotHz, nullptr); t.setProperty ("phaseTrim", m.phaseTrimMs, nullptr);
    t.setProperty ("phaseLow", m.phaseLowHz, nullptr); t.setProperty ("phaseHigh", m.phaseHighHz, nullptr);
    for (int r = 0; r < kNumRefs; ++r)
    {
        t.setProperty ("peakLocked" + juce::String (r), m.peakLocked[r], nullptr);
        t.setProperty ("peakLag" + juce::String (r), m.peakLag[r], nullptr);
    }
    t.setProperty ("panOn", m.panOn, nullptr);        t.setProperty ("panFollowsPlan", m.panFollowsPlan, nullptr);
    t.setProperty ("pan", m.pan, nullptr);            t.setProperty ("timeDifference", m.timeDifference, nullptr);
    t.setProperty ("pairPanOn", m.pairPanOn, nullptr); t.setProperty ("pairWidth", m.pairWidth, nullptr);
}

void readAlignment (const juce::ValueTree& t, MicState& m)
{
    m.enabled = t.getProperty ("enabled", m.enabled);  m.flip = t.getProperty ("flip", m.flip);
    m.alignTo = (AlignTo) juce::jlimit (0, 7, (int) t.getProperty ("alignTo", (int) m.alignTo));
    m.strategy = (Strategy) juce::jlimit (0, 3, (int) t.getProperty ("strategy", (int) m.strategy));
    m.delayOn = t.getProperty ("delayOn", m.delayOn);  m.polarityOn = t.getProperty ("polarityOn", m.polarityOn);
    m.phaseOn = t.getProperty ("phaseOn", m.phaseOn);  m.offsetMs = t.getProperty ("offsetMs", m.offsetMs);
    m.phaseAmount = t.getProperty ("phaseAmount", m.phaseAmount); m.phaseRotationDeg = t.getProperty ("phaseRotation", m.phaseRotationDeg);
    m.rotationOn = t.getProperty ("rotationOn", m.rotationOn);
    m.manualDelay = t.getProperty ("manualDelay", m.manualDelay); m.manualDelayMs = t.getProperty ("manualDelayMs", m.manualDelayMs);
    m.manualDelayRMs = t.getProperty ("manualDelayRMs", m.manualDelayMs);
    m.balanceShare = t.getProperty ("balanceShare", 1.0); m.clarityShare = t.getProperty ("clarityShare", 1.0);
    m.phasePivotHz = t.getProperty ("phasePivot", m.phasePivotHz); m.phaseTrimMs = t.getProperty ("phaseTrim", m.phaseTrimMs);
    m.phaseLowHz = t.getProperty ("phaseLow", m.phaseLowHz); m.phaseHighHz = t.getProperty ("phaseHigh", m.phaseHighHz);
    for (int r = 0; r < kNumRefs; ++r)
    {
        m.peakLocked[r] = t.getProperty ("peakLocked" + juce::String (r), m.peakLocked[r]);
        m.peakLag[r] = t.getProperty ("peakLag" + juce::String (r), m.peakLag[r]);
    }
    m.panOn = t.getProperty ("panOn", m.panOn);        m.panFollowsPlan = t.getProperty ("panFollowsPlan", m.panFollowsPlan);
    m.pan = t.getProperty ("pan", m.pan);              m.timeDifference = t.getProperty ("timeDifference", m.timeDifference);
    m.pairPanOn = t.getProperty ("pairPanOn", m.pairPanOn); m.pairWidth = t.getProperty ("pairWidth", m.pairWidth);
}
}

//==============================================================================
Effective effectiveResult (const MicResults& res, const MicState& m, int r, bool stereoPair)
{
    Effective e;
    const auto& v = res.vs[r];
    if (! v.valid)
        return e;

    e.valid = true;
    e.reliable = v.reliable;
    e.delaySamples = v.delaySamples;
    e.polarity = v.polarity;
    e.confidence = v.confidence;

    if (m.peakLocked[r])
    {
        // Follow the picked peak if the analysis still sees one there, else hold the picked delay.
        double lag = m.peakLag[r], nearest = 24.0;
        int polarity = v.polarity;
        for (int p = 0; p < v.numPeaks; ++p)
            if (const double d = std::abs (v.peaks[p].lag - m.peakLag[r]); d < nearest)
            {
                nearest = d;
                lag = v.peaks[p].lag;
                polarity = v.peaks[p].value < 0.0f ? -1 : 1;
            }
        e.shift = lag - v.delaySamples;
        e.delaySamples = lag;
        e.polarity = polarity;
        e.locked = e.reliable = true;
    }

    const auto& right = res.vsRight[r];
    if (stereoPair && right.valid)
    {
        e.delaySamples += 0.5 * (right.delaySamples - v.delaySamples);
        e.confidence = juce::jmin (e.confidence, right.confidence);
        if (! e.locked) e.reliable = e.reliable && right.reliable;
    }
    return e;
}

int alignmentRef (const Effective* e, AlignTo a)
{
    const int wanted = a == AlignTo::left ? 0 : a == AlignTo::centre ? 1 : a == AlignTo::right ? 2 : a == AlignTo::sum ? 3 : -1;
    if (wanted >= 0 && e[wanted].valid)
        return wanted;

    // Nearest: the main microphone the sound reaches first, which is the one needing the least delay.
    // A reference whose peak the user picked by hand comes first, then the sure ones, then any.
    int best = -1;
    for (int pass = 0; pass < 3 && best < 0; ++pass)
        for (int r = 0; r < 3; ++r)
            if (e[r].valid && (pass == 2 || (pass == 1 && e[r].reliable) || e[r].locked)
                && (best < 0 || e[r].delaySamples > e[best].delaySamples))
                best = r;
    return best;
}

int Hub::latencyFor (int precision, double sampleRate)
{
    return precision == 1 && sampleRate > 0.0 ? juce::nextPowerOfTwo (juce::roundToInt (4096.0 * sampleRate / 48000.0)) : 0;
}

//==============================================================================
Hub::Hub() : juce::Thread ("ArrayLab analysis")
{
    scene.groupNames[0] = "Main";
    for (int g = 1; g < kMaxGroups; ++g)
        scene.groupNames[g] = "Group " + juce::String (g + 1);
    startThread (juce::Thread::Priority::low);
}

Hub::~Hub()
{
    stopThread (4000);
}

int Hub::registerInstance()
{
    const juce::ScopedLock sl (registerLock);
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (! s.active.load())
        {
            {
                const juce::ScopedLock l (stateLock);
                s.state = {};
                s.state.name = "Mic " + juce::String (i + 1);
                s.state.uid = juce::Random::getSystemRandom().nextInt64() | 1;
                s.state.x = ((i % 10) - 4.5) * 0.8; // parked in a row until analysed or placed
                s.state.y = 2.0 + (i / 10);
                s.results = {};
                s.applied = {};
                s.sink = nullptr;
                for (auto& h : s.hasShot) h = false;
                s.firLength = 0;
                s.firSignature = 0;
                s.mix = s.heardMix = {};
            }
            s.outEnd = 0; s.outRun = 0;
            s.outExpected = -1;
            s.writeEnd = 0; s.runStart = 0;
            s.playing = false; s.hasPlayhead = false;
            s.expected = -1;
            s.active = true;
            ++changes;
            return i;
        }
    }
    return -1;
}

void Hub::unregisterInstance (int slot)
{
    if (slot < 0) return;
    const juce::ScopedLock sl (registerLock);
    {
        const juce::ScopedLock l (stateLock);
        slots[(size_t) slot].sink = nullptr;
        slots[(size_t) slot].active = false;
        recomputeAll();
    }
    ++changes;
}

void Hub::setFirSink (int slot, FirSink sink)
{
    if (slot < 0) return;
    const juce::ScopedLock l (stateLock);
    slots[(size_t) slot].sink = std::move (sink);
    slots[(size_t) slot].firSignature = 0;
    recompute (slot);
}

void Hub::prepare (int slot, double sampleRate, int blockSize, int numIn, int numOut)
{
    if (slot < 0) return;
    auto& s = slots[(size_t) slot];

    // Frame of about 0.7 s, ring of eight frames.
    const int size = juce::nextPowerOfTwo ((int) (sampleRate * 0.5)) * 8;
    {
        const juce::ScopedLock l (s.ringLock);
        if (size != s.ringSize)
        {
            s.ring[0].calloc ((size_t) size);
            s.ring[1].calloc ((size_t) size);
            s.ringSize = size;
            s.outSize = 0; // of the old size: made afresh by the analysis thread, if a mix bus is listened to
        }
        s.expected = -1;
        s.playing = false;
    }
    s.sampleRate = sampleRate;
    s.blockSize = blockSize;
    s.numIn = numIn;
    s.numOut = numOut;

    const juce::ScopedLock l (stateLock);
    s.firSignature = 0;
    recompute (slot);
    ++changes;
}

void Hub::push (int slot, const float* ch0, const float* ch1, int numSamples,
                bool hasPlayhead, bool playing, juce::int64 pos) noexcept
{
    if (slot < 0) return;
    auto& s = slots[(size_t) slot];
    s.hasPlayhead = hasPlayhead;

    if (! hasPlayhead || ! playing || pos < 0 || s.ringSize == 0 || ch0 == nullptr)
    {
        s.playing = false;
        s.expected = -1;
        return;
    }

    if (pos != s.expected) // transport start, locate or loop
        s.runStart = pos;

    const int mask = s.ringSize - 1;
    auto* r0 = s.ring[0].get();
    auto* r1 = s.ring[1].get();
    if (ch1 == nullptr) ch1 = ch0;
    for (int i = 0; i < numSamples; ++i)
    {
        const auto at = (size_t) ((pos + i) & mask);
        r0[at] = ch0[i];
        r1[at] = ch1[i];
    }

    s.expected = pos + numSamples;
    s.writeEnd = pos + numSamples;
    s.playing = true;
}

void Hub::pushOutput (int slot, const float* ch0, const float* ch1, int numSamples, juce::int64 pos) noexcept
{
    if (slot < 0) return;
    auto& s = slots[(size_t) slot];
    const int size = s.outSize.load();
    if (size == 0 || ! s.playing.load()) { s.outExpected = -1; return; }
    if (pos != s.outExpected) s.outRun = pos;
    const int mask = size - 1;
    auto* r0 = s.out[0].get();
    auto* r1 = s.out[1].get();
    if (ch1 == nullptr) ch1 = ch0;
    for (int i = 0; i < numSamples; ++i)
    {
        const auto at = (size_t) ((pos + i) & mask);
        r0[at] = ch0[i];
        r1[at] = ch1[i];
    }
    s.outExpected = pos + numSamples;
    s.outEnd = pos + numSamples;
}

//==============================================================================
MicState Hub::getMic (int slot) const
{
    const juce::ScopedLock l (stateLock);
    return slot >= 0 ? slots[(size_t) slot].state : MicState {};
}

void Hub::setMic (int slot, const MicState& m)
{
    if (slot < 0) return;
    const juce::ScopedLock l (stateLock);
    auto& s = slots[(size_t) slot];
    const bool refsChanged = s.state.role != m.role || s.state.group != m.group;
    const auto uid = s.state.uid, partner = s.state.partner;
    if (! juce::approximatelyEqual (s.state.mixLevelDb, m.mixLevelDb))
        s.rereadRequested = true; // the gain of the sum depends on the level: read it again
    // How a microphone is treated matters to its neighbours: the group decides again around it.
    if (s.state.strategy != m.strategy || s.state.manualDelay != m.manualDelay || s.state.delayOn != m.delayOn || s.state.enabled != m.enabled)
        s.rereadRequested = true;
    s.state = m;
    s.state.uid = uid;         // identity and link are not edited through here
    s.state.partner = partner;
    s.state.group = juce::jlimit (0, kMaxGroups - 1, m.group);
    shareWithPartner (slot);
    if (refsChanged || partnerOf (slot) >= 0) recomputeAll(); else recompute (slot);
    ++changes;
}

void Hub::setHostName (int slot, const juce::String& name)
{
    if (slot < 0) return;
    const juce::ScopedLock l (stateLock);
    auto& st = slots[(size_t) slot].state;
    if (st.hostNamed || st.name.startsWith ("Mic "))
    {
        st.name = name;
        st.hostNamed = true;
        ++changes;
    }
}

int Hub::partnerOf (int slot) const
{
    const auto& m = slots[(size_t) slot].state;
    if (m.partner == 0 || ! isMic (m.role))
        return -1;
    for (int i = 0; i < maxSlots; ++i)
        if (i != slot && slots[(size_t) i].active.load() && slots[(size_t) i].state.uid == m.partner
            && slots[(size_t) i].state.partner == m.uid && isMic (slots[(size_t) i].state.role))
            return i;
    return -1;
}

/** The two microphones of a linked pair always carry the same alignment settings. */
void Hub::shareWithPartner (int slot)
{
    const int other = partnerOf (slot);
    if (other < 0) return;
    const auto& a = slots[(size_t) slot].state;
    auto& b = slots[(size_t) other].state;
    b.alignTo = a.alignTo;
    b.strategy = a.strategy;
    b.delayOn = a.delayOn; b.polarityOn = a.polarityOn; b.phaseOn = a.phaseOn;
    b.offsetMs = a.offsetMs;
    b.manualDelay = a.manualDelay; b.manualDelayMs = a.manualDelayMs; b.manualDelayRMs = a.manualDelayRMs;
    b.timeDifference = a.timeDifference;
    b.balanceShare = a.balanceShare; b.clarityShare = a.clarityShare;
    b.phaseAmount = a.phaseAmount; b.phaseLowHz = a.phaseLowHz; b.phaseHighHz = a.phaseHighHz;
    b.phaseRotationDeg = a.phaseRotationDeg; b.phasePivotHz = a.phasePivotHz; b.phaseTrimMs = a.phaseTrimMs;
    b.rotationOn = a.rotationOn;
    b.measureLocked = a.measureLocked;
}

void Hub::linkMics (int slot, int other)
{
    if (slot < 0) return;
    const juce::ScopedLock l (stateLock);
    const auto unlink = [this] (int i)
    {
        const int old = partnerOf (i);
        if (old >= 0) slots[(size_t) old].state.partner = 0;
        slots[(size_t) i].state.partner = 0;
    };
    unlink (slot);
    if (other >= 0 && other != slot && slots[(size_t) other].active.load())
    {
        unlink (other);
        slots[(size_t) slot].state.partner = slots[(size_t) other].state.uid;
        slots[(size_t) other].state.partner = slots[(size_t) slot].state.uid;
        shareWithPartner (slot);
    }
    recomputeAll();
    ++changes;
}

void Hub::setAllLocked (bool locked)
{
    const juce::ScopedLock l (stateLock);
    for (auto& s : slots)
        if (s.active.load() && isMic (s.state.role))
            s.state.measureLocked = locked;
    ++changes;
}

Scene Hub::getScene() const
{
    const juce::ScopedLock l (stateLock);
    return scene;
}

void Hub::setScene (const Scene& sc)
{
    const juce::ScopedLock l (stateLock);
    scene = sc;
    scene.numGroups = juce::jlimit (1, kMaxGroups, sc.numGroups);
    scene.precision = juce::jlimit (0, 1, sc.precision);
    scene.snapshot = activeSnapshot.load();
    scene.stamp = juce::Time::currentTimeMillis();
    precisionMode = scene.precision;
    recomputeAll();
    ++changes;
}

juce::Array<MicInfo> Hub::snapshot() const
{
    juce::Array<MicInfo> out;
    const juce::ScopedLock l (stateLock);
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (! s.active.load())
            continue;
        MicInfo info;
        info.index = i;
        info.partnerIndex = partnerOf (i);
        info.state = s.state;
        info.results = s.results;
        info.applied = s.applied;
        info.sampleRate = s.sampleRate.load();
        info.blockSize = s.blockSize.load();
        info.numIn = s.numIn.load();
        info.numOut = s.numOut.load();
        info.hasPlayhead = s.hasPlayhead.load();
        info.playing = s.playing.load();
        info.levelFromBus = s.mix.valid && s.state.mixFollowsBus;
        info.levelDb = levelInUseDb (i);
        info.levelHeardNow = s.heardMix.valid;
        info.levelNowDb = s.heardMix.valid ? levelDbOf (s, s.heardMix) : 0.0;
        if (const auto& g = s.heardMix.valid ? s.heardMix : s.mix; g.valid)
        {
            const double l = std::hypot (g.g[0][0], g.g[1][0]), r = std::hypot (g.g[0][1], g.g[1][1]);
            info.panInMix = l + r > 0.0 ? 4.0 / kPi * std::atan2 (r, l) - 1.0 : 0.0;
        }
        out.add (info);
    }
    return out;
}

//==============================================================================
Hub::RefSet Hub::refsForGroup (int group, int* arrayGroup) const
{
    RefSet r;
    bool any = false;
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (! s.active.load() || s.state.group != group)
            continue;
        switch (s.state.role)
        {
            case Role::mainPair: r.slot[0] = i; r.channel[0] = 0; r.slot[2] = i; r.channel[2] = 1; any = true; break;
            case Role::mainL:    r.slot[0] = i; r.channel[0] = 0; any = true; break;
            case Role::mainC:    r.slot[1] = i; r.channel[1] = 0; any = true; break;
            case Role::mainR:    r.slot[2] = i; r.channel[2] = 0; any = true; break;
            case Role::spot: case Role::outrigger: case Role::ambience: case Role::mixBus: break;
        }
    }
    if (! any && group != 0) // a group without its own main microphones follows the Main group
        return refsForGroup (0, arrayGroup);
    r.group = group;
    r.slot[3] = any ? -2 : -1; // -2: built from the others
    if (arrayGroup != nullptr)
        *arrayGroup = group;
    return r;
}

void Hub::recomputeAll()
{
    // Once for the delays, and once more if the sum as a whole then asks for another phase or
    // other cuts: those are worked out for the delays really in use.
    for (int round = 0; round < 2; ++round)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < maxSlots; ++i)
                if (slots[(size_t) i].active.load())
                    recomputeOne (i);
            if (! updateShift())
                break;
        }
        if (round > 0 || ! solveSum())
            break;
    }
}

void Hub::recompute (int slot)
{
    recomputeOne (slot);
    if (updateShift() || solveSum())
        recomputeAll();
}

/** What one channel of a track sends to the left and right buses, as recorded and as treated.
    A mono track is taken as panned to the centre by the mixer; the left and right microphones
    of a main array, each to its own side. */
static void busSends (bool monoOut, bool stereo, Role role, int ch, double bL, double bR, double gL, double gR, double xLR, double xRL,
                      double* before, double* after)
{
    if (monoOut && (role == Role::mainL || role == Role::mainR))
    {
        const int side = role == Role::mainL ? 0 : 1;
        before[side] = bL; after[side] = gL;
        before[1 - side] = after[1 - side] = 0.0;
    }
    else if (monoOut)  { before[0] = before[1] = 0.70710678 * bL; after[0] = after[1] = 0.70710678 * gL; }
    else if (stereo)   { before[0] = ch == 0 ? bL : 0.0; before[1] = ch == 1 ? bR : 0.0;
                         after[0] = ch == 0 ? gL : xRL; after[1] = ch == 1 ? gR : xLR; }
    else               { before[0] = bL; before[1] = bR; after[0] = gL; after[1] = gR; }
}

/** Every track's level in the mix, against the main array: 0 dB is as loud as it would be with
    its fader level with the main array's. */
double Hub::levelDbOf (const Slot& s, const Slot::MixGain& g) const
{
    const int outs = s.numOut.load() == 1 ? 1 : 2;
    double power = 0.0;
    for (int o = 0; o < outs; ++o) power += (g.g[o][0] * g.g[o][0] + g.g[o][1] * g.g[o][1]) / outs;
    return 10.0 * std::log10 (juce::jmax (1.0e-6, power));
}

double Hub::levelInUseDb (int slot) const
{
    const auto& s = slots[(size_t) slot];
    return s.mix.valid && s.state.mixFollowsBus && isMic (s.state.role) ? levelDbOf (s, s.mix) : s.state.mixLevelDb;
}

std::vector<SumPath> Hub::waysOf (int slot, int ch) const
{
    const auto& s = slots[(size_t) slot];
    const bool monoOut = s.numOut.load() == 1, fromMono = s.live.fromMono.load(), stereo = s.numIn.load() == 2 && ! fromMono;
    const bool main = isMain (s.state.role);

    // What this channel sends to each output of the plugin, then what the mixer makes of those.
    double before[2], after[2];
    busSends (monoOut, stereo, s.state.role, ch, s.live.bypassGainL.load(), s.live.bypassGainR.load(), s.live.gainL.load(), s.live.gainR.load(),
              s.live.crossLR.load(), s.live.crossRL.load(), before, after);
    double mixer[2][2] = { { 1.0, 0.0 }, { 0.0, 1.0 } };
    const bool heard = s.mix.valid && (main || s.state.mixFollowsBus);
    if (heard)
    {
        for (int o = 0; o < 2; ++o) for (int b = 0; b < 2; ++b) mixer[o][b] = s.mix.g[o][b];
        if (monoOut) { before[0] = s.live.bypassGainL.load(); after[0] = s.live.gainL.load(); before[1] = after[1] = 0.0; } // one output, placed by the mixer
    }
    else if (! main)
        for (auto& row : mixer) for (auto& v : row) v *= juce::Decibels::decibelsToGain (s.state.mixLevelDb);

    SumPath p;
    p.stage = makePhaseTurn (s.live.turnDeg.load(), s.live.turnPivotHz.load(), s.sampleRate.load());
    // A mono microphone on a stereo output has a delay per side; if the mixer then mixes the two
    // sides, they are two ways in. Otherwise a channel has one delay, wherever it goes.
    const bool crossed = std::abs (mixer[0][1]) + std::abs (mixer[1][0]) > 1.0e-6;
    if (fromMono && ! monoOut && crossed && std::abs (s.alignL - s.alignR) > 1.0e-6)
    {
        std::vector<SumPath> two (2, p);
        for (int o = 0; o < 2; ++o)
            for (int b = 0; b < 2; ++b)
            {
                two[(size_t) o].before[b] = before[o] * mixer[o][b];
                two[(size_t) o].after[b] = after[o] * mixer[o][b];
                two[(size_t) o].delay[b] = o == 0 ? s.alignL : s.alignR;
            }
        return two;
    }
    for (int b = 0; b < 2; ++b)
    {
        p.before[b] = before[0] * mixer[0][b] + before[1] * mixer[1][b];
        p.after[b] = after[0] * mixer[0][b] + after[1] * mixer[1][b];
        p.delay[b] = monoOut ? s.alignL : fromMono ? (b == 0 ? s.alignL : s.alignR) : (ch == 0 ? s.alignL : s.alignR);
    }
    return { p };
}

/** The sum of everything that reaches the mix, as the analysis heard it: from it, the phase by
    frequency of every microphone that asks for one, and the cuts that keep the balance of the
    recording. Returns true when what it decides has changed. */
bool Hub::solveSum()
{
    const juce::ScopedLock ml (modelLock);
    if (analysing.load() || sumStretches.frames() < 8)
        return false;
    if (sumModel.frames() != sumStretches.frames())
        sumModel = sumStretches.whole();
    if (sumModel.channels() < 2)
        return false;

    // Every channel's way into the mix, exactly as the sum check adds them up.
    struct Way { int key; SumPath path; };
    std::vector<Way> ways;
    std::vector<int> micSlots;                       // the first slot of each microphone
    int slotMic[maxSlots];
    std::fill (std::begin (slotMic), std::end (slotMic), -1);
    double sr = 0.0;
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (! s.active.load() || s.numIn.load() > 2 || s.numOut.load() > 2 || s.state.role == Role::mixBus) continue;
        if (sr <= 0.0) sr = s.sampleRate.load();
        if (isMic (s.state.role) && s.state.enabled && ! s.state.measureLocked)
        {
            // The two microphones of a linked pair are one: the same phase, the same cuts.
            const int partner = partnerOf (i);
            slotMic[i] = partner >= 0 && partner < i && slotMic[partner] >= 0 ? slotMic[partner] : (int) micSlots.size();
            if (slotMic[i] == (int) micSlots.size()) micSlots.push_back (i);
        }
        const bool stereo = s.numIn.load() == 2 && ! s.live.fromMono.load();
        for (int ch = 0; ch < (stereo ? 2 : 1); ++ch)
            if (sumModel.find (i * 2 + ch) >= 0)
                for (auto p : waysOf (i, ch))
                {
                    p.mic = slotMic[i];
                    ways.push_back ({ i * 2 + ch, p });
                }
    }
    const int numMics = (int) micSlots.size();
    if (numMics == 0 || ways.size() < 2 || sr <= 0.0)
        return false;
    const auto wayInto = [&] (const SumModel& m)
    {
        std::vector<SumPath> out;
        for (auto& w : ways)
            if (const int c = m.find (w.key); c >= 0) { out.push_back (w.path); out.back().channel = c; }
        return out;
    };

    juce::int64 signature = sumModel.frames();
    const auto mix = [&] (double v) { signature = signature * 1000003 + (juce::int64) std::llround (v * 1.0e4); };
    for (auto& w : ways)
    {
        const auto& p = w.path;
        mix (w.key); mix (p.mic); mix (p.stage.active ? 1.0 : 0.0); mix (p.stage.a); mix (p.stage.sign);
        for (int bus = 0; bus < 2; ++bus) { mix (p.before[bus]); mix (p.after[bus]); mix (p.delay[bus]); }
    }
    if (signature != sumSignature)
    {
        sumBands.build (sumModel, wayInto (sumModel), sr);
        stretchBands.clear();
        const auto list = sumStretches.list();
        if (list.size() >= 3)
            for (auto* m : list) { stretchBands.emplace_back(); stretchBands.back().build (*m, wayInto (*m), sr); }
        sumSignature = signature;
    }

    // Phase by frequency, for those that ask for it; then as each will really carry it: over the
    // range and by the amount asked, through a filter of the length it has room for. A short
    // filter cannot follow the curve at the very bottom, and the cuts must reckon with what is
    // really done, not with what was wished for.
    std::vector<bool> corrected ((size_t) numMics), adjustable ((size_t) numMics, true);
    std::vector<SumCuts> given ((size_t) numMics);
    juce::int64 turning = signature;
    const auto fold = [] (juce::int64& into, double v) { into = into * 1000003 + (juce::int64) std::llround (v * 1.0e4); };
    const auto lengthFor = [&] (const Slot& slot)
    {
        return slot.firLength > 0 ? slot.firLength : juce::nextPowerOfTwo ((int) (1024.0 * sr / 48000.0));
    };
    for (int m = 0; m < numMics; ++m)
    {
        const auto& slot = slots[(size_t) micSlots[(size_t) m]];
        corrected[(size_t) m] = slot.state.phaseOn;
        for (int c = 0; c < Clarity::numBands; ++c)
            given[(size_t) m].db[c] = (float) (-scene.clarity * slot.state.clarityShare * Clarity::mostDb * slot.results.best.repeats[c]);
        fold (turning, slot.state.phaseOn ? 1.0 : 0.0);
        if (slot.state.phaseOn)
            for (double v : { slot.state.phaseAmount, slot.state.phaseLowHz, slot.state.phaseHighHz, (double) lengthFor (slot) }) fold (turning, v);
    }
    if (turning != turnSignature || (int) sumTurns.size() != numMics)
    {
        solveSumPhase (sumBands, numMics, corrected, sumTurns);
        sumCarried.assign ((size_t) (numMics * kFineBands), { 1.0, 0.0 });
        std::vector<float> taps;
        for (int m = 0; m < numMics; ++m)
        {
            if (! corrected[(size_t) m]) continue;
            const auto& slot = slots[(size_t) micSlots[(size_t) m]];
            float correction[kFineBands];
            shapeCorrection (sumTurns[(size_t) m].takeOut, nullptr, slot.state.phaseAmount, slot.state.phaseLowHz, slot.state.phaseHighHz, correction);
            const int length = lengthFor (slot);
            designPhaseFir (correction, sr, length, taps);
            for (int b = 0; b < kFineBands; ++b)
            {
                if (! sumBands.has[b]) continue;
                const double w = 2.0 * kPi * bandFrequency (b) / sr;
                std::complex<double> h {};
                for (int i = 0; i < length; ++i) h += (double) taps[(size_t) i] * std::polar (1.0, -w * (i - length / 2)); // its own delay is taken out of the track's
                sumCarried[(size_t) (m * kFineBands + b)] = h;
            }
        }
        turnSignature = turning;
    }

    // The same with every microphone taking part: what it would do is shown before it is asked for.
    if (signature != offeredSignature || (int) sumOffered.size() != numMics)
    {
        solveSumPhase (sumBands, numMics, adjustable, sumOffered);
        offeredSignature = signature;
    }

    // The cuts that keep the balance, at full strength: worked out again only when something they
    // rest on has changed. How much of them is wanted is the user's to say, and costs nothing.
    auto wanted = turning;
    for (auto& g : given) for (float db : g.db) fold (wanted, db);
    if (wanted != balanceSignature || (int) solvedBalance.cuts.size() != numMics)
    {
        solvedBalance = solveBalance (sumBands, stretchBands, numMics, adjustable, sumCarried, given, sr);
        balanceSignature = wanted;
    }
    auto all = given;
    for (int m = 0; m < numMics; ++m)
        for (int c = 0; c < Clarity::numBands; ++c)
            all[(size_t) m].db[c] = (float) juce::jmax (-18.0, all[(size_t) m].db[c] + scene.balance * slots[(size_t) micSlots[(size_t) m]].state.balanceShare * solvedBalance.cuts[(size_t) m].db[c]);

    Balance balance;
    balance.valid = true;
    balance.stretches = solvedBalance.stretches;
    std::copy (std::begin (solvedBalance.before), std::end (solvedBalance.before), balance.before);
    std::copy (std::begin (solvedBalance.doubt), std::end (solvedBalance.doubt), balance.doubt);
    balanceLeft (sumBands, stretchBands, numMics, sumCarried, given, all, sr, balance.after);
    balanceData = balance;

    // How loud all this comes out against the recording, as the ear weighs it (the usual loudness
    // curve: little below 60 Hz, a little more above 1.5 kHz): what an honest comparison takes off.
    {
        SumRegisters treated (sumBands, numMics, sumCarried, sr);
        treated.setCuts (all);
        double now = 0.0, then = 0.0;
        for (int b = 0; b < kFineBands; ++b)
        {
            if (! sumBands.has[b]) continue;
            const double hz = bandFrequency (b), low = hz * hz / (hz * hz + 38.0 * 38.0), top = hz * hz / (1500.0 * 1500.0);
            const double weight = low * low * (1.0 + 2.51 * top) / (1.0 + top);
            now += weight * treated.powerAt (b);
            then += weight * sumBands.recorded[b];
        }
        modelMatch = now > 0.0 && then > 0.0 ? (float) juce::jlimit (0.25, 2.0, std::sqrt (then / now)) : 0.0f;
    }

    bool changed = false;
    for (int i = 0; i < maxSlots; ++i)
    {
        if (slotMic[i] < 0) continue;
        auto& s = slots[(size_t) i];
        auto& r = s.results;
        const auto& turn = sumTurns[(size_t) slotMic[i]];
        const auto& cut = solvedBalance.cuts[(size_t) slotMic[i]];
        changed |= ! r.sumValid || std::abs (r.sumLag - s.alignL) > 1.0e-6 || std::abs (r.sumLagR - s.alignR) > 1.0e-6;
        for (int b = 0; b < kFineBands; ++b) changed |= std::abs (r.sumTakeOut[b] - turn.takeOut[b]) > 1.0e-4f;
        for (int c = 0; c < Clarity::numBands; ++c) changed |= std::abs (r.balanceDb[c] - cut.db[c]) > 1.0e-3f;
        r.sumValid = true;
        r.sumLag = s.alignL;
        r.sumLagR = s.alignR;
        std::copy (std::begin (turn.takeOut), std::end (turn.takeOut), r.sumTakeOut);
        std::copy (std::begin (cut.db), std::end (cut.db), r.balanceDb);
    }

    // For the window: each microphone's turn, over its own range, and what it is worth.
    for (int which = 0; which < 2; ++which)
    {
        auto shown = which == 0 ? sumOffered : sumTurns;
        for (int m = 0; m < numMics; ++m)
        {
            const auto& st = slots[(size_t) micSlots[(size_t) m]].state;
            const auto raw = shown[(size_t) m];
            shapeCorrection (raw.takeOut, nullptr, st.phaseAmount, st.phaseLowHz, st.phaseHighHz, shown[(size_t) m].takeOut);
        }
        for (int m = 0; m < numMics; ++m)
            if (corrected[(size_t) m] == (which == 1))
            {
                const double gain = phaseGainDb (sumBands, shown, m);
                for (int i = 0; i < maxSlots; ++i)
                    if (slotMic[i] == m)
                    {
                        auto& r = slots[(size_t) i].results;
                        r.phaseKnown = true;
                        r.phaseGainDb = gain;
                        std::copy (std::begin (shown[(size_t) m].takeOut), std::end (shown[(size_t) m].takeOut), r.phaseTurns);
                    }
            }
    }
    return changed;
}

Hub::Balance Hub::getBalance() const
{
    const juce::ScopedLock l (stateLock);
    return balanceData;
}

/** A microphone that arrives after the main array cannot be moved earlier, but every other track
    can be moved later by the same amount. This finds how much the latest one needs (20 ms at most). */
bool Hub::updateShift()
{
    double need = 0.0;
    if (scene.allowAdvance)
        for (auto& s : slots)
            if (s.active.load())
                need = juce::jmax (need, s.advanceMs);
    need = juce::jmin (need, 20.0);
    if (std::abs (need - sessionShift.load()) < 1.0e-9)
        return false;
    sessionShift = need;
    return true;
}

/** Turns measurements, stage position and switches into what the audio thread applies. */
void Hub::recomputeOne (int slot)
{
    auto& s = slots[(size_t) slot];
    const auto& m = s.state;
    const auto& res = s.results;
    const double sr = s.sampleRate.load();
    const int numIn = s.numIn.load(), numOut = s.numOut.load();
    const int latency = latencyFor (scene.precision, sr);
    const double shift = std::ceil (sessionShift.load() * 0.001 * sr - 1.0e-6); // whole samples, so the main array is never interpolated
    double advance = 0.0;

    MicApplied a;
    double dL = 0.0, dR = 0.0; // alignment delays, samples
    float gL = 1.0f, gR = 1.0f, crossLR = 0.0f, crossRL = 0.0f;
    bool phase = false;
    int firLength = 0;
    const bool fromMono = numOut == 2 && (numIn == 1 || (numIn == 2 && m.monoSource));
    const bool pair = numIn == 2 && ! m.monoSource;
    float bypassL = fromMono ? 0.70710678f : 1.0f, bypassR = bypassL;

    if (m.role == Role::mixBus)
        a.note = "Listens to the mix and tells the levels: nothing passes through it changed.";
    else if (isMain (m.role))
    {
        a.isReference = true;
        a.note = "Reference: left untouched";
        if (fromMono) // a mono main mic on a stereo output goes to its own side
        {
            gL = m.role == Role::mainL ? 1.0f : m.role == Role::mainR ? 0.0f : 0.70710678f;
            gR = m.role == Role::mainR ? 1.0f : m.role == Role::mainL ? 0.0f : 0.70710678f;
            bypassL = gL;
            bypassR = gR;
        }
    }
    else if (sr > 0.0)
    {
        int arrayGroup = 0;
        refsForGroup (m.group, &arrayGroup);
        const auto& arr = scene.arrays[arrayGroup];
        const auto geo = arrayGeometry (arr);
        const double c = speedOfSound (scene.tempC);
        const double dz = arr.height - m.z;
        const Vec2 p { m.x, m.y };
        const double rL = std::hypot (distance (p, geo.pos[0]), dz);
        const double rR = std::hypot (distance (p, geo.pos[2]), dz);

        // This microphone's own measurements, and those of the microphone it is paired with, if any.
        const int partner = partnerOf (slot);
        const bool leads = partner < 0 || slot < partner; // the lower track speaks for the pair
        Effective own[kNumRefs], other[kNumRefs], e[kNumRefs];
        bool polarityDiffers = false;
        for (int r = 0; r < kNumRefs; ++r)
        {
            e[r] = own[r] = effectiveResult (res, m, r, pair);
            if (partner < 0) continue;

            // A linked pair moves as one block: the mean of its two delays, one polarity, and only
            // where both microphones were measured.
            const auto& ps = slots[(size_t) partner];
            other[r] = effectiveResult (ps.results, ps.state, r, ps.numIn.load() == 2 && ! ps.state.monoSource);
            e[r].valid = own[r].valid && other[r].valid;
            e[r].reliable = own[r].reliable && other[r].reliable;
            e[r].delaySamples = 0.5 * (own[r].delaySamples + other[r].delaySamples);
            e[r].confidence = juce::jmin (own[r].confidence, other[r].confidence);
            e[r].polarity = leads ? own[r].polarity : other[r].polarity;
            polarityDiffers |= e[r].valid && own[r].polarity != other[r].polarity;
        }
        int ref = alignmentRef (e, m.alignTo);

        // The delay. By default, the one the analysis found to make the sum with the main array
        // fullest among those the arrival allows: a microphone whose arrival is measured is always
        // lined up. A peak picked by hand, or a reference chosen by hand, takes over; and a delay
        // set by hand overrides them all.
        double base = 0.0;
        bool known = false, picked = false;
        for (auto& o : own) picked |= o.locked;
        Benefit best = res.best;
        if (partner >= 0) // a linked pair moves as one block here too
        {
            const auto& pb = slots[(size_t) partner].results.best;
            best.valid = best.valid && pb.valid;
            best.lag = 0.5 * (best.lag + pb.lag);
            best.polarity = leads ? best.polarity : pb.polarity;
            best.gainDb = juce::jmin (best.gainDb, pb.gainDb);
            best.asRecordedDb = juce::jmax (best.asRecordedDb, pb.asRecordedDb);
        }

        // A linked pair follows the microphone that speaks for it.
        const Benefit& lead = partner >= 0 && ! leads ? slots[(size_t) partner].results.best : res.best;
        Strategy use = Strategy::align;
        bool byAnalysis = false;
        if ((m.alignTo == AlignTo::best || m.alignTo == AlignTo::first) && ! picked && best.valid)
        {
            // How it is treated: the user's choice, or, left to itself, the analysis's. It lines a
            // microphone up unless the sum is clearly the poorer for it.
            byAnalysis = true;
            use = m.strategy == Strategy::automatic ? (lead.adviseStay ? Strategy::phaseOnly : Strategy::align) : m.strategy;
            if ((use == Strategy::behind && ! lead.behind.valid) || (use == Strategy::phaseOnly && ! lead.stay.valid))
                use = Strategy::align; // analysed before there was a choice

            // Lined up: on request, the first arrival at the main array rather than the strongest.
            double chosen = m.alignTo == AlignTo::first && res.best.firstValid && partner < 0 ? res.best.firstLag : best.lag;
            int polarity = best.polarity;
            a.useDb = best.gainDb;
            a.useRippleDb = lead.rippleDb;
            known = best.measured;
            if (use == Strategy::behind)
            {
                chosen = lead.behind.lag; polarity = lead.behind.polarity;
                a.useDb = lead.behind.fullDb; a.useRippleDb = lead.behind.rippleDb;
                known = true;
            }
            else if (use == Strategy::phaseOnly)
            {
                chosen = 0.0; polarity = lead.stay.polarity;
                a.useDb = lead.stay.fullDb; a.useRippleDb = lead.stay.rippleDb;
                known = true;
            }
            a.inUse = use;
            a.advised = m.strategy == Strategy::automatic;

            // For the phase curve, lean on the main microphone whose own measurement sits closest.
            ref = -1;
            for (int r = 0; r < 3; ++r)
                if (res.vs[r].valid && (ref < 0 || std::abs (res.vs[r].delaySamples - chosen) < std::abs (res.vs[ref].delaySamples - chosen)))
                    ref = r;
            if (ref >= 0)
            {
                own[ref].shift = chosen - res.vs[ref].delaySamples;
                e[ref].polarity = polarity;
            }
            base = -chosen;
            const auto told = [] (double fullDb, double rippleDb)
            {
                return juce::String (fullDb >= 0.0 ? "+" : "") + juce::String (fullDb, 1) + " dB with bumps and dips of " + juce::String (rippleDb, 1) + " dB";
            };
            const double driftMs = sr > 0.0 ? 1000.0 * res.stabilitySpread / sr : 0.0;
            if (use == Strategy::phaseOnly && a.advised)
                a.note = "Left where it was recorded: lined up, its sum with the others would be the poorer (" + told (best.gainDb, lead.rippleDb) + ", against "
                         + told (lead.stay.fullDb, lead.stay.rippleDb) + " as it is). Choose Align on its strip to line it up all the same.";
            else if (use == Strategy::phaseOnly)
                a.note = juce::String ("Not delayed: only its polarity and phase are set") + (polarity < 0 ? ". Its polarity is turned over: the lows add better that way." : ".");
            else if (use == Strategy::behind)
                a.note = "Placed " + juce::String (1000.0 * (best.lag - lead.behind.lag) / sr, 1) + " ms behind its arrival at the main array: the main array leads, and the two no longer comb in the mids and highs.";
            else if (! best.measured)
                a.note = "No clear arrival against the main array yet. Analyse a longer passage while this microphone's instrument plays, or set its delay by hand.";
            else if (best.onAttacks)
            {
                // The delay is when its notes arrive. If the lows then sit against the main array's, say so.
                if (best.flippedDb > best.gainDb + 0.3)
                    a.note = "Lined up on its note attacks. At that delay its lows sit against the main array's: the sum is "
                             + juce::String (best.flippedDb - best.gainDb, 1) + " dB fuller with the polarity turned over. Try the polarity switch, or the measured phase turn.";
            }
            else if (! best.attacksHeard)
                a.note = "Its note attacks could not be matched with the main array's, so the delay is where the two waveforms agree best"
                         + (res.stabilityWindows >= 3 && driftMs > Benefit::steadyMs ? juce::String::fromUTF8 (" (it moves by \xc2\xb1 ") + juce::String (driftMs, 2) + " ms through the passage)" : juce::String())
                         + ". Check it by ear, or set it by hand.";
            else if (res.stabilityWindows >= 3 && driftMs > Benefit::steadyMs)
                a.note = juce::String::fromUTF8 ("Its delay moves by \xc2\xb1 ") + juce::String (driftMs, 2)
                         + " ms through the passage, as a wide instrument's does from one register to the next: this is the delay that suits the whole best.";
            else if (! best.worthwhile())
                a.note = "Lined up. The sum with the main array barely changes (" + juce::String (best.improvementDb(), 2) + " dB): these microphones share little.";
        }
        else if (ref >= 0)
        {
            const bool mean = m.alignTo == AlignTo::average && e[0].valid && e[2].valid;
            base = mean ? -0.5 * (e[0].delaySamples + e[2].delaySamples) : -e[ref].delaySamples;
            known = mean ? e[0].reliable && e[2].reliable : e[ref].reliable;
            if (! known)
                a.note = "Measured, but not sure enough to apply. Analyse a longer passage, or pick a peak in Detail.";
        }
        else if (m.manualPosition)
        {
            base = (0.5 * (rL + rR) - m.sourceDistance) / c * sr;
            known = true;
            a.note = "Delay from the plan (not analysed)";
        }
        else
            a.note = "Not analysed yet";

        // What the analysis offers, whether or not it is what is used.
        a.hasAuto = known;
        a.autoDelayMs = known ? 1000.0 * base / sr + m.offsetMs + scene.leadMs : 0.0;
        // ...and for each side on its own: the same treatment, each side by what sets it apart.
        const bool monoOut = numOut == 1, canSplit = numOut == 2 || partner >= 0;
        a.autoSideMs[0] = a.autoSideMs[1] = a.autoDelayMs;
        a.split = canSplit && m.timeDifference;
        if (known && byAnalysis && use != Strategy::phaseOnly && res.sides.valid)
            for (int side = 0; side < 2; ++side)
            {
                const auto& sided = partner >= 0 && (side == 0) != leads ? slots[(size_t) partner].results.sides : res.sides;
                a.autoSideMs[side] += 1000.0 * (best.lag - (sided.valid ? sided.lag[side] : res.sides.lag[side])) / sr;
            }
        else if (known && ! byAnalysis && m.timeDifference && fromMono && e[0].valid && e[0].reliable && e[2].valid && e[2].reliable)
            for (int side = 0; side < 2; ++side)
                a.autoSideMs[side] = -1000.0 * e[2 * side].delaySamples / sr + m.offsetMs + scene.leadMs;

        // By hand: this many milliseconds, whatever was measured. Polarity and phase still follow
        // the analysis where there is one, read against the delay really in use.
        if (m.manualDelay)
        {
            const double chosen = -(m.timeDifference ? 0.5 * (m.manualDelayMs + m.manualDelayRMs) : m.manualDelayMs) * 0.001 * sr;
            if (ref < 0)
                for (int r = 0; r < 3 && ref < 0; ++r)
                    if (res.vs[r].valid) ref = r;
            if (ref >= 0)
                own[ref].shift = chosen - res.vs[ref].delaySamples;
            base = -chosen;
            known = true;
            a.manual = true;
            a.note = a.hasAuto ? "Delay set by hand (the analysis reads " + juce::String (a.autoDelayMs, 2) + " ms): Auto returns to it."
                               : "Delay set by hand.";
        }
        a.ref = ref;
        if (! m.delayOn && ref >= 0)
        {
            own[ref].shift = -res.vs[ref].delaySamples; // not delayed: the phase is read where it really is
            // ...and so is the polarity: the one that suits where the microphone sits, not the one
            // of an arrival it is not moved to.
            if (byAnalysis && ! a.manual && lead.stay.valid)
                e[ref].polarity = lead.stay.polarity;
        }
        if (! m.delayOn && a.hasAuto && ! a.manual)
            a.note = "Its delay is switched off: it stays where it was recorded. Its sound reaches it " + juce::String (std::abs (a.autoDelayMs), 2)
                     + (a.autoDelayMs >= 0.0 ? " ms before" : " ms after") + " it reaches the main array.";

        if (m.delayOn && known)
        {
            // The session's "main leads by" applies to every mic lined up by the analysis; a delay set by hand is taken as it is.
            // The touch of delay a measured phase turn was found with goes in and out with that turn.
            const bool turning = m.rotationOn && std::abs (m.phaseRotationDeg) > 0.01;
            const bool still = ! a.manual && byAnalysis && use == Strategy::phaseOnly; // where it was recorded: no lead, no offset
            const double offset = a.manual || still ? 0.0 : (m.offsetMs + scene.leadMs + (turning ? m.phaseTrimMs : 0.0)) * 0.001 * sr;
            dL = dR = base + offset;
            // Each side on its own main microphone: the left arrives with main L, the right with
            // main R. A stereo spot has a capsule for each; a mono one goes to both sides by two
            // delays; the two tracks of a linked pair take a side each, the first the left.
            if (canSplit && m.timeDifference && ! still)
            {
                double side[2] = { dL, dR };
                if (a.manual) { side[0] = m.manualDelayMs * 0.001 * sr; side[1] = m.manualDelayRMs * 0.001 * sr; }
                else if (a.split)
                    for (int c2 = 0; c2 < 2; ++c2) side[c2] = a.autoSideMs[c2] * 0.001 * sr + (turning ? m.phaseTrimMs : 0.0) * 0.001 * sr;
                if (monoOut) dL = dR = side[leads ? 0 : 1];
                else         { dL = side[0]; dR = side[1]; }
            }
            // A negative delay means this microphone hears the source after the main array does.
            advance = juce::jmax (0.0, -juce::jmin (dL, dR));
            if (advance > shift + 0.5)
                a.note = scene.allowAdvance ? "Arrives too long after the main array to be lined up (20 ms at most)"
                                            : "Arrives after the main array: allow advancing in Session to line it up";
            else if (advance > 0.5)
                a.note = "Arrives after the main array: every other track is delayed by " + juce::String (1000.0 * shift / sr, 2) + " ms so it can be lined up";
            dL = juce::jmax (-shift, dL);
            dR = juce::jmax (-shift, dR);
            a.linedUp = ! still;
        }

        const bool measuredPolarity = ! a.manual || a.hasAuto; // by hand with nothing measured: no polarity to speak of
        if (m.polarityOn && known && measuredPolarity && ref >= 0 && e[ref].polarity < 0)
            a.polarity = -1;
        if (m.polarityOn && m.flip) // the polarity switch bypasses the whole function, the flip by hand included
            a.polarity = -a.polarity;

        a.suggestedPan = naturalPan (geo, p);
        a.pan = m.panFollowsPlan ? a.suggestedPan : juce::jlimit (-1.0, 1.0, m.pan);
        if (fromMono)
        {
            a.panActive = m.panOn;
            if (m.panOn) panLawGains (a.pan, scene.panLaw, gL, gR);
            else         gL = gR = 0.70710678f;
        }
        else if (pair && numOut == 2 && m.pairPanOn)
        {
            // Two pan pots: the left capsule sits at pan - width, the right one at pan + width.
            // Centre at full width is exactly the untouched pair.
            a.panActive = true;
            panLawGains (juce::jlimit (-1.0, 1.0, a.pan - m.pairWidth), scene.panLaw, gL, crossLR);
            panLawGains (juce::jlimit (-1.0, 1.0, a.pan + m.pairWidth), scene.panLaw, crossRL, gR);
        }

        // The phase left once the delay is set, as it stands against the delay actually in use.
        // Worked out for the group as a whole; with a reference chosen by hand, against that reference alone.
        const bool together = byAnalysis && known && measuredPolarity && ref >= 0 && res.jointValid;
        const bool haveCurve = known && measuredPolarity && ref >= 0 && (res.curve[ref].valid || together);
        float seen[kFineBands] {}, seenTrust[kFineBands] {}, trim[kFineBands] {};
        for (int b = 0; b < kFineBands; ++b) // a linked pair shares its refinement too
            trim[b] = partner >= 0 ? 0.5f * (res.phaseTrim[b] + slots[(size_t) partner].results.phaseTrim[b]) : res.phaseTrim[b];
        if (partner >= 0 && polarityDiffers)
            a.note = "The two microphones of this pair measure opposite polarities: check the cabling";
        if (haveCurve)
        {
            // Each microphone's curve stands against its own delay; a linked pair keeps only what
            // its two microphones have in common, so both get exactly the same correction.
            const auto standing = [&] (const MicResults& mr, const Effective& mine, int b)
            {
                const double flip = e[ref].polarity != mr.vs[ref].polarity ? kPi : 0.0;
                return std::polar ((double) mr.curve[ref].trust[b],
                                   wrapPhase (mr.curve[ref].phase[b] + flip + 2.0 * kPi * bandFrequency (b) * mine.shift / sr));
            };
            // The group's own answer, where there is one: what is to be taken out is the opposite of
            // the turn it asks for, read against the delay and polarity really in use.
            const auto standingTogether = [&] (const MicResults& mr, const Effective& mine, int b)
            {
                const double lagInUse = mine.shift + mr.vs[ref].delaySamples;
                const double flip = e[ref].polarity != mr.jointPolarity ? kPi : 0.0;
                return std::polar ((double) mr.jointHeld[b], wrapPhase (-mr.jointPhase[b] + flip + 2.0 * kPi * bandFrequency (b) * (lagInUse - mr.jointLag) / sr));
            };
            const bool shared = partner >= 0 && (together ? slots[(size_t) partner].results.jointValid : slots[(size_t) partner].results.curve[ref].valid);
            for (int b = 0; b < kFineBands; ++b)
            {
                auto v = together ? standingTogether (res, own[ref], b) : standing (res, own[ref], b);
                if (shared) v = 0.5 * (v + (together ? standingTogether (slots[(size_t) partner].results, other[ref], b) : standing (slots[(size_t) partner].results, other[ref], b)));
                seen[b] = (float) std::arg (v);
                seenTrust[b] = (float) std::abs (v);
            }
        }
        // The phase turn the analysis found to add most to the sum, for whoever wants it.
        if (best.valid && ! a.manual && (byAnalysis ? known : best.measured))
        {
            // ...for the way the microphone is treated: found with a touch of delay when it is
            // lined up, without when its delay is not the analysis's to move.
            a.hasSuggestedRotation = true;
            const auto* alt = use == Strategy::phaseOnly ? &lead.stay : use == Strategy::behind ? &lead.behind : nullptr;
            a.suggestedRotationDeg = alt != nullptr ? alt->turnDeg : lead.turnDeg;
            a.suggestedPivotHz = alt != nullptr ? alt->turnPivotHz : lead.turnPivotHz;
            a.suggestedTrimMs = alt != nullptr ? 0.0 : -1000.0 * lead.turnShift / sr;
        }

        // The phase turn: an all-pass stage in the signal path, with no latency of its own.
        a.turnActive = m.rotationOn && std::abs (m.phaseRotationDeg) > 0.01;

        // Phase by frequency from the analysis. That filter's latency comes out of the alignment
        // delay (plus the session latency in full-resolution mode), so alignment is unchanged.
        // It needs no delay of the microphone's own: where there is none to work in (a second main
        // pair, an ambience left where it was recorded), every other track is moved later by what
        // the filter needs, as for a microphone that arrives after the main array.
        // Worked out for the sum as a whole when the analysis has heard it (and for the delay
        // really in use); from this microphone's own curve otherwise, as sessions of earlier versions do.
        const bool sumReady = res.sumValid && m.enabled && std::abs (res.sumLag - dL) < 0.5 && std::abs (res.sumLagR - dR) < 0.5;
        const bool byFrequency = m.phaseOn && (haveCurve || sumReady);
        if (byFrequency)
        {
            const int most = latency > 0 ? latency : juce::nextPowerOfTwo ((int) (1024.0 * sr / 48000.0));
            if (scene.allowAdvance)
                advance = juce::jmax (advance, (double) (most / 2 - latency) - juce::jmin (dL, dR));
            const int room = latency + (int) std::floor (shift + juce::jmin (dL, dR));
            int length = 64;
            while (length < 2 * most && length <= room) length *= 2; // the filter's own latency is half its length
            if (room >= 32)
            {
                firLength = length;
                phase = true;
                if (sumReady) shapeCorrection (res.sumTakeOut, trim, m.phaseAmount, m.phaseLowHz, m.phaseHighHz, a.correction);
                else          correctionCurve (seen, seenTrust, trim, m.phaseAmount, m.phaseLowHz, m.phaseHighHz, a.correction);
            }
            else
                a.note = "No room to correct the phase by frequency: allow \"Line up mics that arrive after the main array\" (Detail, Session), or use Full resolution.";
        }
    }

    if (isMic (m.role) && ! m.enabled) // switched off on its strip: as recorded, pan apart
    {
        dL = dR = 0.0;
        advance = 0.0;
        a.linedUp = false;
        a.polarity = 1;
        a.turnActive = false;
        phase = false;
        firLength = 0;
        std::fill (std::begin (a.correction), std::end (a.correction), 0.0f);
        a.note = "Switched off on its strip: as recorded";
    }

    a.phaseTaps = firLength;
    if (phase && s.sink != nullptr)
    {
        juce::int64 signature = firLength + (juce::int64) sr * 131;
        for (float v : a.correction)
            signature = signature * 31 + (juce::int64) std::lround (v * 20000.0f);
        if (signature != s.firSignature)
        {
            std::vector<float> taps;
            designPhaseFir (a.correction, sr, firLength, taps);
            s.sink (taps);
            s.firSignature = signature;
            s.firLength = firLength;
        }
    }

    a.delayLms = sr > 0.0 ? 1000.0 * dL / sr : 0.0;
    a.delayRms = sr > 0.0 ? 1000.0 * dR / sr : 0.0;
    a.gainL = gL;
    a.gainR = gR;
    a.crossLR = crossLR;
    a.crossRL = crossRL;
    s.applied = a;
    s.alignL = dL;
    s.alignR = dR;
    s.advanceMs = sr > 0.0 ? 1000.0 * advance / sr : 0.0;

    s.live.delayL = (float) juce::jmax (0.0, latency + shift + dL - firLength / 2);
    s.live.delayR = (float) juce::jmax (0.0, latency + shift + dR - firLength / 2);
    s.live.bypassDelay = latency + (int) shift; // bypassed, every track keeps the same common delay
    s.live.gainL = gL * (float) a.polarity;
    s.live.gainR = gR * (float) a.polarity;
    s.live.crossLR = crossLR * (float) a.polarity;
    s.live.crossRL = crossRL * (float) a.polarity;
    s.live.bypassGainL = bypassL;
    s.live.bypassGainR = bypassR;
    s.live.fromMono = fromMono;
    s.live.phaseOn = phase;
    s.live.turnDeg = a.turnActive ? (float) m.phaseRotationDeg : 0.0f;
    s.live.turnPivotHz = (float) m.phasePivotHz;
    // Clarity: lightened where it repeats the main array, as far as the session asks.
    for (int c = 0; c < Clarity::numBands; ++c)
    {
        // ...and where, lined up, it piles up on the others: the balance of the recording is kept.
        a.clarityDb[c] = isMic (m.role) && m.enabled ? (float) juce::jmax (-18.0, -scene.clarity * m.clarityShare * Clarity::mostDb * res.best.repeats[c]
                                                                                       + scene.balance * m.balanceShare * (double) res.balanceDb[c]) : 0.0f;
        s.live.clarityDb[c] = a.clarityDb[c];
        s.applied.clarityDb[c] = a.clarityDb[c];
    }
    s.live.isMain = isMain (m.role);
    s.live.isBus = m.role == Role::mixBus;
}

/** Puts a microphone on the plan where the measured delays say its source is. */
void Hub::place (int slot)
{
    auto& s = slots[(size_t) slot];
    auto& m = s.state;
    const double sr = s.sampleRate.load();
    if (! isMic (m.role) || sr <= 0.0)
        return;

    int arrayGroup = 0;
    refsForGroup (m.group, &arrayGroup);
    const auto& arr = scene.arrays[arrayGroup];
    const auto geo = arrayGeometry (arr);
    const double c = speedOfSound (scene.tempC);
    const double dz = arr.height - m.z;
    const auto horizontal = [&] (const Effective& r)
    {
        const double d = juce::jmax (0.1, c * -r.delaySamples / sr + m.sourceDistance);
        return std::sqrt (juce::jmax (0.01, d * d - dz * dz));
    };

    const bool pair = s.numIn.load() == 2 && ! m.monoSource;
    Effective v[3];
    for (int r = 0; r < 3; ++r)
    {
        v[r] = effectiveResult (s.results, m, r, pair);
        v[r].valid = v[r].valid && v[r].reliable;
    }
    Vec2 p { m.x, m.y };
    if (v[0].valid && v[2].valid)   p = locate (geo, horizontal (v[0]), horizontal (v[2]));
    else if (v[1].valid)          { const double r = horizontal (v[1]); p = { geo.pos[1].x + geo.forward.x * r, geo.pos[1].y + geo.forward.y * r }; }
    else if (v[0].valid)          { const double r = horizontal (v[0]); p = { geo.pos[0].x + geo.forward.x * r, geo.pos[0].y + geo.forward.y * r }; }
    else if (v[2].valid)          { const double r = horizontal (v[2]); p = { geo.pos[2].x + geo.forward.x * r, geo.pos[2].y + geo.forward.y * r }; }
    else return;

    m.x = p.x;
    m.y = p.y;
    m.manualPosition = false;
}

void Hub::placeFromAnalysis (int slot)
{
    if (slot < 0) return;
    const juce::ScopedLock l (stateLock);
    place (slot);
    recompute (slot);
    ++changes;
}

//==============================================================================
void Hub::startClaps()
{
    stopAnalysis();
    const juce::ScopedLock al (analysisLock);
    const juce::ScopedLock l (stateLock);
    for (auto& s : slots)
    {
        if (s.state.measureLocked) continue;
        for (auto& c : s.results.clap) c = {};
        for (auto& ref : s.claps) for (auto& c : ref) c.clear();
    }
    heardClaps.clear();
    clapPos = -1;
    clapCount = 0;
    clapping = true;
    ++changes;
}

void Hub::stopClaps()
{
    clapping = false;
    ++changes;
}

/** Every clap the main array hears is looked for in every microphone: where the clap as the
    reference heard it shows in the microphone's own signal, to a fraction of a sample. */
void Hub::analyseClaps()
{
    const juce::ScopedLock al (analysisLock);
    if (! clapping.load())
        return;

    int clock = -1;
    std::vector<Target> list;
    {
        const juce::ScopedLock l (stateLock);
        for (int i = 0; i < maxSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            if (! s.active.load()) continue;
            if (s.state.role == Role::mixBus) continue;
            if (clock < 0 && s.playing.load() && s.sampleRate.load() > 0.0) clock = i;
            if (isMic (s.state.role) && ! s.state.measureLocked)
                list.push_back (targetFor (i));
        }
    }
    if (clock < 0 || list.empty())
        return;

    auto& ck = slots[(size_t) clock];
    const double sr = ck.sampleRate.load();
    prepareFrame (sr);
    lastRate = sr;
    const int n = frameSize;
    if (clapMatcher == nullptr || clapMatcher->size() != n)
    {
        clapMatcher = std::make_unique<ClapMatcher> (n);
        clapReference.assign ((size_t) n, 0.0f);
        clapTarget.assign ((size_t) n, 0.0f);
    }
    const auto end = ck.writeEnd.load() - (juce::int64) (sr * 0.1), start = ck.runStart.load();
    if (clapPos < start || clapPos > end || end - clapPos > ck.ringSize - 3 * n)
    {
        clapPos = juce::jmax (start, end - n);
        heardClaps.clear();
    }

    // The main microphones that serve as references: each hears the clap in its own time.
    std::vector<int> keys;
    for (auto& t : list)
        for (int r = 0; r < 3; ++r)
            if (t.refs.slot[r] >= 0 && t.refs.slot[r] != t.slot && std::find (keys.begin(), keys.end(), t.refs.key (r)) == keys.end())
                keys.push_back (t.refs.key (r));
    if (keys.empty())
        return;

    // Claps are looked for in the middle half of each frame; frames overlap by half, so every
    // moment is the middle of one of them.
    std::vector<int> found;
    for (int pass = 0; pass < 4 && clapPos + n <= end; ++pass, clapPos += n / 2)
        for (int key : keys)
            if (readFrame (slots[(size_t) (key / 2)], key % 2, clapPos, n, clapReference.data()))
            {
                findClaps (clapReference.data(), n, sr, n / 4, 3 * n / 4, found);
                for (int at : found) heardClaps.push_back ({ key, clapPos + at });
            }

    bool any = false;
    for (size_t i = 0; i < heardClaps.size();)
    {
        const auto clap = heardClaps[i];
        const auto from = clap.at - n / 2;
        if (from + n > end) { ++i; continue; } // what follows it has not all been played yet
        heardClaps.erase (heardClaps.begin() + (std::ptrdiff_t) i);
        if (from < start || ! readFrame (slots[(size_t) (clap.key / 2)], clap.key % 2, from, n, clapReference.data()))
            continue;
        clapMatcher->setReference (clapReference.data(), n / 2, sr);
        for (auto& t : list)
            for (int r = 0; r < 3; ++r)
            {
                if (t.refs.slot[r] < 0 || t.refs.slot[r] == t.slot || t.refs.key (r) != clap.key) continue;
                const auto range = rangeFor (t.role, sr);
                for (int ch = 0; ch < (t.pair ? 2 : 1); ++ch)
                    if (readFrame (slots[(size_t) t.slot], ch, from, n, clapTarget.data()))
                    {
                        double lag = 0.0, quality = 0.0;
                        int polarity = 1;
                        if (clapMatcher->match (clapTarget.data(), range.minLag, range.maxLag, lag, quality, polarity))
                        {
                            slots[(size_t) t.slot].claps[r][ch].add (lag, quality, polarity);
                            any = true;
                        }
                    }
            }
        if (clap.key == keys.front()) ++clapCount;
        ++changes;
    }
    if (! any)
        return;

    const juce::ScopedLock l (stateLock);
    for (auto& t : list)
    {
        auto& s = slots[(size_t) t.slot];
        for (int r = 0; r < 3; ++r)
        {
            auto m = s.claps[r][0].measure();
            // A stereo spot is one block: the middle of its two capsules, as for its delay.
            if (const auto right = s.claps[r][1].measure(); t.pair && m.valid() && right.valid())
            {
                m.lag = 0.5 * (m.lag + right.lag);
                m.spread = juce::jmax (m.spread, right.spread);
                m.count = juce::jmin (m.count, right.count);
                m.quality = juce::jmin (m.quality, right.quality);
            }
            s.results.clap[r] = m;
        }
    }
    ++changes;
}

//==============================================================================
void Hub::startAnalysis()
{
    clapping = false; // one analysis at a time
    analysing = true;
    ++changes;
}

void Hub::stopAnalysis()
{
    if (! analysing.exchange (false))
        return;

    const juce::ScopedLock al (analysisLock); // let a running pass finish
    {
        // From here on the levels are those the mix bus hears, if there is one.
        const juce::ScopedLock l (stateLock);
        if (mixState.heard) takeMixLevels();
        for (auto& t : targets) t.level = targetFor (t.slot).level;
    }
    for (auto& t : targets)                   // then read every microphone one last time
        if (slots[(size_t) t.slot].active.load())
            readout (t, lastRate);
    jointSolve (lastRate, true);

    const juce::ScopedLock l (stateLock);
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (s.active.load() && ! s.state.manualPosition && ! s.state.measureLocked)
            place (i);
    }
    recomputeAll();
    ++changes;
}

void Hub::resetAnalysis()
{
    analysing = false;
    refinePassesLeft = 0;
    resetRequested = true;
    const juce::ScopedLock al (analysisLock);
    const juce::ScopedLock l (stateLock);
    for (auto& s : slots)
        if (! s.state.measureLocked) // locked measurements survive a reset
        {
            // ...and so do the claps: they are an analysis of their own, redone when claps are analysed again.
            ClapMeasure claps[3];
            std::copy (std::begin (s.results.clap), std::end (s.results.clap), claps);
            s.results = {};
            std::copy (std::begin (claps), std::end (claps), s.results.clap);
        }
    detailData = {};
    {
        const juce::ScopedLock ml (modelLock);
        sumStretches.reset();
        sumModel.reset (0, 0.0);
        sumSignature = turnSignature = balanceSignature = offeredSignature = 0;
        balanceData = {};
        modelMatch = 0.0f;
    }
    analysedTime = 0.0;
    recomputeAll();
    ++changes;
}

SearchRange Hub::rangeFor (Role role, double sr) const
{
    // Nothing further than 60 m; a spot hears its own instrument before the main array does.
    const double far = 60.0 / 343.0 * sr;
    return { -far, role == Role::spot ? 0.003 * sr : far };
}

bool Hub::readFrame (Slot& s, int channel, juce::int64 start, int length, float* dest)
{
    const juce::ScopedLock l (s.ringLock);
    if (s.ringSize == 0 || ! s.playing.load())
        return false;

    const auto end = s.writeEnd.load();
    if (s.runStart.load() > start || end < start + length || end - start > s.ringSize - s.blockSize.load())
        return false;

    const int mask = s.ringSize - 1;
    const auto* ring = s.ring[channel].get();
    for (int i = 0; i < length; ++i)
        dest[i] = ring[(size_t) ((start + i) & mask)];

    // The audio thread may have lapped us while copying.
    return s.runStart.load() <= start && s.writeEnd.load() - start <= s.ringSize;
}

void Hub::run()
{
    while (! threadShouldExit())
    {
        analyse();
        analyseClaps();
        learnMix();
        reread();
        detail();
        check();
        wait (100);
    }
}

bool Hub::prepareFrame (double sr)
{
    const int wanted = juce::nextPowerOfTwo ((int) (sr * 0.5));
    if (wanted == frameSize && juce::exactlyEqual (sr, preparedRate))
        return false;
    frameSize = wanted;
    preparedRate = sr;
    fft = std::make_unique<Fft> (frameSize);
    tgtSpectrum = std::make_unique<FrameSpectrum> (frameSize);
    OnsetSpectrum probe;
    probe.prepare (sr, frameSize);
    onsetFft = std::make_unique<Fft> (probe.size());
    refSpectra.clear();
    frame.assign ((size_t) frameSize, 0.0f);
    for (auto& s : slots)
    {
        s.onsets.reset();
        s.onsetsRight.reset();
        s.resetEstimators (frameSize, onsetFft->size());
        s.spectrum[0].reset();
        s.spectrum[1].reset();
    }
    links.clear();
    framePos = -1;
    checkPos = -1;
    return true;
}

void Hub::analyse()
{
    const juce::ScopedLock al (analysisLock);

    if (resetRequested.exchange (false))
    {
        for (auto& s : slots)
            s.resetEstimators (frameSize, onsetFft != nullptr ? onsetFft->size() : 0);
        links.clear();
        framePos = -1;
    }

    if (! analysing.load())
        return;

    // The plan: who is measured against whom.
    int clock = -1;
    {
        const juce::ScopedLock l (stateLock);
        targets.clear();
        for (int i = 0; i < maxSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            if (! s.active.load()) continue;
            if (s.state.role == Role::mixBus) continue;
            if (clock < 0 && s.playing.load() && s.sampleRate.load() > 0.0) clock = i;
            if (isMic (s.state.role) && ! s.state.measureLocked)
                targets.push_back (targetFor (i));
        }
    }
    if (clock < 0)
        return;

    auto& ck = slots[(size_t) clock];
    const double sr = ck.sampleRate.load();
    prepareFrame (sr);
    lastRate = sr;
    buildLinks();

    // Spectrum of a reference at the current frame, computed once and shared by every target.
    std::function<const FrameSpectrum* (const RefSet&, int)> refSpectrum = [&] (const RefSet& refs, int r) -> const FrameSpectrum*
    {
        const int key = refs.key (r);
        for (auto& rs : refSpectra)
            if (rs.key == key) return rs.ok ? rs.spectrum.get() : nullptr;

        const FrameSpectrum* parts[3];
        int numParts = 0;
        bool ok = true;
        if (r == 3) // the sum of the main array: add up its members
            for (int q = 0; q < 3 && ok; ++q)
                if (refs.slot[q] >= 0)
                {
                    parts[numParts] = refSpectrum (refs, q);
                    ok = parts[numParts++] != nullptr;
                }

        RefSpectrum* entry = nullptr;
        for (auto& rs : refSpectra)
            if (rs.key < 0) { entry = &rs; break; }
        if (entry == nullptr)
        {
            refSpectra.emplace_back();
            entry = &refSpectra.back();
            entry->spectrum = std::make_unique<FrameSpectrum> (frameSize);
        }
        entry->key = key;
        if (r == 3)
        {
            entry->ok = ok && numParts > 0;
            if (entry->ok) entry->spectrum->setSum (parts, numParts);
        }
        else
        {
            entry->ok = readFrame (slots[(size_t) refs.slot[r]], refs.channel[r], framePos, frameSize, frame.data());
            if (entry->ok)
            {
                entry->spectrum->compute (*fft, frame.data());
                if (entry->onsets == nullptr)
                {
                    entry->onsets = std::make_unique<OnsetSpectrum>();
                    entry->onsets->prepare (sr, frameSize);
                }
                entry->onsets->compute (*onsetFft, frame.data()); // its note attacks, from the same frame
            }
        }
        return entry->ok ? entry->spectrum.get() : nullptr;
    };
    const auto refOnsets = [&] (const RefSet& refs, int r) -> const OnsetSpectrum*
    {
        const int key = refs.key (r);
        for (auto& rs : refSpectra)
            if (rs.key == key) return rs.ok && rs.onsets != nullptr ? rs.onsets.get() : nullptr;
        return nullptr;
    };
    const auto ownOnsets = [&] (std::unique_ptr<OnsetSpectrum>& o) -> OnsetSpectrum&
    {
        if (o == nullptr)
        {
            o = std::make_unique<OnsetSpectrum>();
            o->prepare (sr, frameSize);
        }
        return *o;
    };

    // Leave a little room so instances processed later in the host cycle have caught up.
    const auto guard = (juce::int64) (sr * 0.1);
    const auto began = juce::Time::getMillisecondCounterHiRes();
    bool changed = false;

    for (int n = 0; n < 4 && ! threadShouldExit() && analysing.load(); ++n)
    {
        const auto end = ck.writeEnd.load() - guard;
        const auto start = ck.runStart.load();
        if (framePos < start || framePos > end || end - framePos > ck.ringSize - frameSize * 2)
            framePos = juce::jmax (start, end - frameSize);
        if (framePos + frameSize > end)
            break;

        for (auto& rs : refSpectra) rs.key = -1;

        for (auto& t : targets)
        {
            auto& s = slots[(size_t) t.slot];
            const auto has = [&] (int r) { return r == 3 ? t.refs.slot[3] == -2 : t.refs.slot[r] >= 0 && t.refs.slot[r] != t.slot; };
            s.heard[0] = s.heard[1] = false;
            // A microphone compared with its neighbours keeps its own spectra for the frame.
            auto* spectrum0 = s.spectrum[0] != nullptr ? s.spectrum[0].get() : tgtSpectrum.get();
            auto* spectrum1 = s.spectrum[1] != nullptr ? s.spectrum[1].get() : tgtSpectrum.get();

            bool haveTarget = false, accepted[kNumRefs] {};
            for (int r = 0; r < kNumRefs; ++r)
            {
                if (! has (r)) continue;
                const int key = t.refs.key (r);
                if (s.estimatorRef[r] != key) { s.estimator[r].reset (frameSize); s.estimatorRight[r].reset (frameSize); s.estimatorRef[r] = key; }
                auto* ref = refSpectrum (t.refs, r);
                if (ref == nullptr) continue;
                if (! haveTarget)
                {
                    if (! readFrame (s, 0, framePos, frameSize, frame.data())) break;
                    spectrum0->compute (*fft, frame.data());
                    ownOnsets (s.onsets).compute (*onsetFft, frame.data());
                    haveTarget = s.heard[0] = true;
                }
                accepted[r] = s.estimator[r].accumulate (*ref, *spectrum0);
                changed |= accepted[r];
            }

            // The same measurement restarted every few seconds, against the first main microphone:
            // if the delay it finds wanders, one fixed delay cannot be right for the whole piece.
            if (haveTarget)
                for (int r = 0; r < 3; ++r)
                {
                    if (! has (r)) continue;
                    if (auto* ref = refSpectrum (t.refs, r))
                    {
                        if (s.shortTermRef != t.refs.key (r)) { s.shortTerm.reset (frameSize); s.history.clear(); s.shortTermRef = t.refs.key (r); }
                        s.shortTerm.accumulate (*ref, *spectrum0);
                        if (s.shortTerm.frames() >= 12)
                        {
                            const auto d = s.shortTerm.estimate (*fft, sr, scratch, rangeFor (t.role, sr));
                            if (d.valid && d.reliable && s.history.size() < 256) s.history.push_back ((float) d.delaySamples);
                            s.shortTerm.reset (frameSize);
                        }
                    }
                    break;
                }

            // Second channel of a stereo spot, against the same references.
            if (t.pair && haveTarget && readFrame (s, 1, framePos, frameSize, frame.data()))
            {
                spectrum1->compute (*fft, frame.data());
                ownOnsets (s.onsetsRight).compute (*onsetFft, frame.data());
                s.onsets->add (*s.onsetsRight); // the attacks of the pair as a whole
                s.heard[1] = true;
                for (int r = 0; r < kNumRefs; ++r)
                    if (has (r))
                        if (auto* ref = refSpectrum (t.refs, r))
                            s.estimatorRight[r].accumulate (*ref, *spectrum1);
            }

            // Its note attacks against those of each main microphone: where the sound arrives,
            // which the waveform then refines.
            if (haveTarget)
                for (int r = 0; r < 3; ++r)
                    if (accepted[r])
                        if (auto* ref = refOnsets (t.refs, r))
                        {
                            if (s.onsetRef[r] != t.refs.key (r))
                            {
                                s.onset[r].reset (onsetFft->size(), s.onsets->decimation(), 60.0 / 343.0 * sr);
                                s.onsetRef[r] = t.refs.key (r);
                            }
                            s.onset[r].accumulate (*onsetFft, scratch, *ref, *s.onsets, sr);
                        }
        }

        // The microphones of a group against each other, everything they share and not only
        // what each hears best: this is what tells whether their delays agree.
        for (auto& link : links)
        {
            auto& a = slots[(size_t) link->a];
            auto& b = slots[(size_t) link->b];
            if (a.heard[link->channel] && b.heard[link->channel] && a.spectrum[link->channel] != nullptr && b.spectrum[link->channel] != nullptr)
                link->est.accumulate (*b.spectrum[link->channel], *a.spectrum[link->channel], false);
        }

        // And everything that reaches the mix against everything else: the sum as a whole.
        {
            const juce::ScopedLock ml (modelLock);
            int keys[SumModel::maxChannels], present = 0;
            const FrameSpectrum* spectra[SumModel::maxChannels];
            const auto add = [&] (int key, const FrameSpectrum* spectrum)
            {
                if (present < SumModel::maxChannels) { keys[present] = key; spectra[present++] = spectrum; }
            };
            for (auto& rs : refSpectra)
                if (rs.ok && rs.key >= 0 && rs.key < 2 * maxSlots)
                    add (rs.key, rs.spectrum.get());
            for (auto& t : targets)
                for (int ch = 0; ch < 2; ++ch)
                    if (auto& s = slots[(size_t) t.slot]; s.heard[ch] && s.spectrum[ch] != nullptr)
                        add (t.slot * 2 + ch, s.spectrum[ch].get());
            if (present >= 2)
                sumStretches.accumulate (frameSize, sr, keys, spectra, present);
        }
        framePos += frameSize / 2;
        if (juce::Time::getMillisecondCounterHiRes() - began > 150.0)
            break;
    }

    if (! changed || targets.empty())
        return;

    // Bring the figures up to date, a few microphones at a time so the thread stays responsive.
    const auto readBegan = juce::Time::getMillisecondCounterHiRes();
    int mostFrames = 0;
    for (size_t i = 0; i < targets.size(); ++i)
    {
        readCursor = (readCursor + 1) % (int) targets.size();
        readout (targets[(size_t) readCursor], sr);
        if (juce::Time::getMillisecondCounterHiRes() - readBegan > 80.0)
            break;
    }
    jointSolve (sr, false);
    for (auto& t : targets)
        for (auto& e : slots[(size_t) t.slot].estimator)
            mostFrames = juce::jmax (mostFrames, e.frames());
    analysedTime = mostFrames * (frameSize / 2) / sr;
    ++changes;
}

/** What the analysis needs to know of a microphone: what it is measured against, and how the
    user wants it treated. */
Hub::Target Hub::targetFor (int slot) const
{
    const auto& s = slots[(size_t) slot];
    const auto& m = s.state;
    Target t { slot, refsForGroup (m.group), s.numIn.load() == 2 && ! m.monoSource, m.role, juce::Decibels::decibelsToGain (juce::jmax (-40.0, levelInUseDb (slot))), m.group };
    t.strategy = m.strategy;
    const double sr = s.sampleRate.load();
    if (! m.enabled || ! m.delayOn)      { t.fixed = t.fixedPolarity = true; t.fixedLag = 0.0; }           // as recorded, whatever is measured
    else if (m.manualDelay)              { t.fixed = true; t.fixedLag = -(m.timeDifference ? 0.5 * (m.manualDelayMs + m.manualDelayRMs) : m.manualDelayMs) * 0.001 * sr; }
    return t;
}

/** Turns one microphone's accumulated spectra into delays, candidates and phase curves. */
void Hub::readout (const Target& t, double sr)
{
    auto& s = slots[(size_t) t.slot];
    if (fft == nullptr || sr <= 0.0)
        return;

    int total = 0;
    for (int r = 0; r < kNumRefs; ++r)
        total += s.estimator[r].frames() + s.estimatorRight[r].frames();
    if (total == s.readFrames)
        return;
    s.readFrames = total;

    const auto range = rangeFor (t.role, sr);
    bool fresh[kNumRefs] {};
    DelayResult left[kNumRefs], right[kNumRefs];
    PhaseCurve curve[kNumRefs];

    // 0. Where the note attacks arrive at each main microphone. A room blurs a distant
    //    microphone's waveform long before it blurs the moment a note starts.
    ArrivalResult attacks[3];
    for (int r = 0; r < 3; ++r)
        if (s.onsetRef[r] >= 0 && s.onset[r].frames() >= 8)
            attacks[r] = s.onset[r].estimate (sr, range);

    // 1. The delay against every reference: looked for where the attacks arrive when they are
    //    heard, over the whole range when they are not.
    const double reach = 0.0015 * sr;
    bool confirmed[3] {};
    const auto measure = [&] (const DelayEstimator& est, int r)
    {
        SearchRange focus = range;
        double centre = 0.0;
        int heard = 0;
        bool sure = false;
        for (int q = (r < 3 ? r : 0); q <= (r < 3 ? r : 2); ++q) // the sum of the array: wherever its members hear them
            if (attacks[q].likely())
            {
                const double lag = attacks[q].found[0].lag;
                focus.focusMin = heard == 0 ? lag - reach : juce::jmin (focus.focusMin, lag - reach);
                focus.focusMax = heard == 0 ? lag + reach : juce::jmax (focus.focusMax, lag + reach);
                centre += lag;
                sure |= attacks[q].sure();
                ++heard;
            }
        if (heard > 0)
        {
            // Told where to look, a peak needs less height to be believed; and a peak there is
            // what turns a likely arrival into a known one. Where the attacks are sure and the
            // waveform shows nothing, their own answer stands: coarser, and silent about polarity.
            auto d = est.estimate (*fft, sr, scratch, focus);
            const bool seen = d.valid && d.frames >= 3 && d.snr >= 5.0;
            if (d.valid && (sure || seen))
            {
                d.focused = true;
                d.reliable = d.frames >= 3;
                if (! seen && d.snr < 4.5)
                {
                    d.coarse = true;
                    d.delaySamples = centre / heard;
                    d.polarity = 1;
                    d.peaks[0] = { d.delaySamples, std::abs (d.peaks[0].value) };
                }
                // Seen in the waveform, against this microphone or against the sum of the array:
                // every arrival of the attacks that sits there is confirmed by it.
                if (seen)
                    for (int q = (r < 3 ? r : 0); q <= (r < 3 ? r : 2); ++q)
                        confirmed[q] |= attacks[q].likely() && std::abs (attacks[q].found[0].lag - d.delaySamples) <= reach;
                return d;
            }
        }
        return est.estimate (*fft, sr, scratch, range);
    };
    for (int r = 0; r < kNumRefs; ++r)
    {
        if (s.estimatorRef[r] < 0 || s.estimator[r].frames() == 0)
            continue;
        left[r] = measure (s.estimator[r], r);
        if (t.pair && s.estimatorRight[r].frames() > 0)
            right[r] = measure (s.estimatorRight[r], r);
        fresh[r] = true;
    }

    // 2. Polarity belongs to the microphone, not to the reference it is compared with.
    //    Where a weaker measurement disagrees with the clearest one, prefer a candidate
    //    of the agreeing polarity if there is one nearly as strong.
    const auto agree = [reach] (DelayResult* results)
    {
        int clearest = -1;
        for (int r = 0; r < kNumRefs; ++r)
            if (results[r].valid && results[r].reliable && (clearest < 0 || results[r].snr > results[clearest].snr))
                clearest = r;
        if (clearest < 0) return;
        for (int r = 0; r < kNumRefs; ++r)
        {
            auto& d = results[r];
            if (! d.valid || d.polarity == results[clearest].polarity) continue;
            for (int p = 1; p < d.numPeaks; ++p)
                if ((d.peaks[p].value < 0.0f ? -1 : 1) == results[clearest].polarity && std::abs (d.peaks[p].value) >= 0.7f * std::abs (d.peaks[0].value)
                    && std::abs (d.peaks[p].lag - d.peaks[0].lag) <= reach) // a ripple of the same arrival, not a peak elsewhere
                {
                    std::swap (d.peaks[0], d.peaks[p]);
                    d.delaySamples = d.peaks[0].lag;
                    d.polarity = results[clearest].polarity;
                    break;
                }
        }
    };
    agree (left);
    agree (right);

    // 3. Sharpen the chosen delay and read the phase left over.
    for (int r = 0; r < kNumRefs; ++r)
    {
        if (! fresh[r]) continue;
        auto& d = left[r];
        if (d.valid)
        {
            if (! d.coarse) d.delaySamples = s.estimator[r].refineDelay (sr, d.delaySamples, d.polarity);
            d.peaks[0].lag = d.delaySamples;
            curve[r] = s.estimator[r].phaseCurve (sr, d.delaySamples, d.polarity);
        }
        auto& dr = right[r];
        if (dr.valid)
        {
            if (! dr.coarse) dr.delaySamples = s.estimatorRight[r].refineDelay (sr, dr.delaySamples, dr.polarity);
            dr.peaks[0].lag = dr.delaySamples;

            // A stereo spot gets one filter for both capsules, so its own image is untouched:
            // keep only the phase the two capsules have in common, each against its own delay.
            if (curve[r].valid)
            {
                const auto other = s.estimatorRight[r].phaseCurve (sr, dr.delaySamples, dr.polarity);
                for (int b = 0; b < kFineBands; ++b)
                {
                    const auto both = 0.5 * (std::polar ((double) curve[r].trust[b], (double) curve[r].phase[b])
                                             + std::polar ((double) other.trust[b], (double) other.phase[b]));
                    curve[r].phase[b] = (float) std::arg (both);
                    curve[r].trust[b] = (float) std::abs (both);
                }
            }
        }
    }

    // 4. Which delay, among those the arrival allows, makes the sum with the main array fullest?
    //    An arrival counts if the attacks are sure of it, or if the waveform confirmed it.
    Benefit best;
    ArrivalResult believed[3];
    for (int r = 0; r < 3; ++r)
    {
        believed[r] = attacks[r];
        if (! attacks[r].sure() && ! (attacks[r].likely() && confirmed[r]))
            believed[r].count = 0;
        // The delay is anchored where the attacks are sure of the arrival; or likely, and at one
        // with a sure arrival at another microphone of the array. An arrival that is merely
        // likely, and only borne out by a waveform peak nearby, leaves the place to that peak.
        believed[r].anchor = attacks[r].sure();
        for (int q = 0; q < 3 && ! believed[r].anchor; ++q)
            believed[r].anchor = q != r && attacks[r].likely() && attacks[q].sure() && std::abs (attacks[q].found[0].lag - attacks[r].found[0].lag) <= reach;
        // Or likely, and the waveform gathers at that very place: two readings that owe nothing to each other.
        for (auto* results : { left, right })
            for (int q = 0; q < kNumRefs && ! believed[r].anchor; ++q)
                believed[r].anchor = attacks[r].likely() && results[q].valid && results[q].clusterRatio >= DelayEstimator::clusterSure
                                     && std::abs (results[q].clusterLag - attacks[r].found[0].lag) <= 0.0004 * sr;
        if (believed[r].anchor && believed[r].count == 0)
            believed[r] = attacks[r], believed[r].anchor = true;
        // A spot hears its own instrument before the main array does. An arrival of the attacks
        // that says otherwise would have every other track delayed to make room for it: it is
        // only believed where the waveform, against that same microphone, shows a peak at that
        // very place. On a wide source the attacks can match a moment that is not an arrival.
        if (t.role == Role::spot && attacks[r].count > 0 && attacks[r].found[0].lag > 0.0)
        {
            bool shown = false;
            for (auto* results : { left, right })
                if (const auto& d = results[r]; d.valid && ! d.coarse && d.frames >= 3 && d.snr >= 5.0)
                    for (int k = 0; k < juce::jmin (2, d.numPeaks); ++k)
                        shown |= std::abs (d.peaks[k].lag - attacks[r].found[0].lag) <= 0.0004 * sr;
            if (! shown)
                believed[r].count = 0, believed[r].anchor = false;
        }
        if (attacks[r].count > 0 && attacks[r].found[0].height > best.attacksScore) { best.attacksScore = attacks[r].found[0].height; best.attacksLag = attacks[r].found[0].lag; }
    }
    findBest (t, sr, left, right, believed, best);

    // 5. Does the delay hold through the passage? Spread of the short-term measurements (robust).
    int windows = (int) s.history.size();
    double spread = 0.0;
    if (windows >= 2)
    {
        auto sorted = s.history;
        std::sort (sorted.begin(), sorted.end());
        const float median = sorted[sorted.size() / 2];
        for (auto& v : sorted) v = std::abs (v - median);
        std::sort (sorted.begin(), sorted.end());
        spread = 1.4826 * sorted[sorted.size() / 2];
    }

    s.individual = best; // the group has its say in jointSolve

    const juce::ScopedLock l (stateLock);
    s.results.stabilityWindows = windows;
    s.results.stabilitySpread = spread;
    for (int r = 0; r < 3; ++r)
        s.results.attacks[r] = attacks[r];
    for (int r = 0; r < kNumRefs; ++r)
        if (fresh[r])
        {
            s.results.vs[r] = left[r];
            s.results.vsRight[r] = right[r];
            s.results.curve[r] = curve[r];
            s.results.zones[r] = zoneDelays (curve[r]);
        }
}

/** The estimators a microphone is judged with. A mono microphone, against each main microphone it
    will be mixed with; a stereo spot, capsule by capsule: left against main L, right against main R. */
std::vector<const DelayEstimator*> Hub::judgesFor (const Target& t) const
{
    auto& s = slots[(size_t) t.slot];
    std::vector<const DelayEstimator*> judges;
    const auto use = [&] (const DelayEstimator& e) { if (e.frames() > 0) judges.push_back (&e); };
    if (t.pair)
    {
        use (s.estimator[0]);       // left capsule with main L
        use (s.estimatorRight[2]);  // right capsule with main R
        use (s.estimator[1]);       // both with main C
        use (s.estimatorRight[1]);
    }
    if (judges.empty())
        for (int r = 0; r < 3; ++r)
            use (s.estimator[r]);
    return judges;
}

namespace
{
double scoreWith (const std::vector<const DelayEstimator*>& judges, double sr, double level, double lag, int polarity,
                  double rotation = 0.0, bool limit = false)
{
    if (judges.empty()) return 0.0;
    double total = 0.0;
    for (auto* j : judges) total += j->sumGain (sr, lag, polarity, rotation, limit, 63.0, 4000.0, level);
    return total / (double) judges.size();
}

SumQuality qualityWith (const std::vector<const DelayEstimator*>& judges, double sr, double level, double lag, int polarity)
{
    SumQuality q;
    if (judges.empty()) return q;
    for (auto* j : judges)
    {
        const auto one = j->quality (sr, lag, polarity, level);
        q.fullDb += one.fullDb;
        q.rippleDb += one.rippleDb;
    }
    q.fullDb /= (double) judges.size();
    q.rippleDb /= (double) judges.size();
    return q;
}

/** A microphone on its own: among the delays its arrival allows, the one with the most gain. A
    real polarity fault shows as a large difference; a small one is two neighbouring ripples of
    the same correlation, and flipping on that would do more harm than good. */
void chooseAlone (const std::vector<Candidate>& candidates, Benefit& best)
{
    const Candidate* normal = nullptr;
    const Candidate* inverted = nullptr;
    for (auto& c : candidates)
    {
        auto*& into = c.polarity < 0 ? inverted : normal;
        if (into == nullptr || c.score() > into->score()) into = &c;
    }
    const auto* chosen = normal;
    if (inverted != nullptr && (normal == nullptr || inverted->score() >= normal->score() + Benefit::polarityMarginDb))
        chosen = inverted;
    if (chosen == nullptr)
        return;
    best.lag = chosen->lag;
    best.polarity = chosen->polarity;
    best.gainDb = chosen->gainDb;
    best.coarse = chosen->coarse;
    best.onAttacks = chosen->pinned;
    best.rippleDb = chosen->rippleDb;
}
}

/** Finds where the sound is known to arrive, then, among the delays that fit, the one that makes
    the sum of this microphone and the main array fullest. */
void Hub::findBest (const Target& t, double sr, DelayResult* left, DelayResult* right, const ArrivalResult* attacks, Benefit& best)
{
    auto& s = slots[(size_t) t.slot];
    s.candidates.clear();
    s.windows.clear();
    const auto judges = judgesFor (t);
    if (judges.empty())
        return;

    // Where does the sound arrive? Where the note attacks say, and where a waveform match stands
    // clear on its own account. Delays are looked for there and nowhere else: far from any
    // arrival, a gain of a fraction of a decibel is chance, not alignment.
    //
    // The attacks are when the note arrives: that is what a clap would show, and what the ear
    // goes by to tell which microphone it hears first. The delay stays within a few tenths of a
    // millisecond of it. What the waveforms share best is often the lows, which a soundboard and
    // a room carry otherwise than the hammers carry the attack: a waveform peak a millisecond
    // away is a ripple of the same arrival, to be mended with polarity or a phase turn, not with
    // a delay that leaves the attacks apart.
    //
    // What two microphones share best is often the lows, and a correlation that leans on the lows
    // ripples for several milliseconds either side of an arrival: no waveform peak that close to
    // where the attacks arrive is taken for another arrival.
    const double reach = 0.0015 * sr, tight = 0.0004 * sr, ripples = 0.006 * sr;
    const auto addWindow = [&] (double lag, double evidence, bool fine, bool clear, bool pinned = false)
    {
        for (auto& w : s.windows)
        {
            const double apart = std::abs (w.lag - lag);
            if (apart <= w.reach)
            {
                if (evidence > w.evidence) { if (! w.pinned) w.lag = lag; w.evidence = evidence; }
                w.fine |= fine;
                w.clear |= clear;
                return;
            }
            if (w.pinned && ! pinned && apart <= ripples)
                return;
        }
        s.windows.push_back ({ lag, pinned ? tight : reach, evidence, fine, clear, pinned });
    };
    for (int pass = 0; pass < 2; ++pass) // the anchored arrivals first: the others give way to them
        for (int r = 0; r < 3; ++r)
        {
            const auto& a = attacks[r]; // only those believed are passed in
            if (a.count == 0 || a.anchor != (pass == 0)) continue;
            best.attacksHeard = true;
            for (int k = 0; k < a.count; ++k)
                if (k == 0 || (a.sure (k) && a.found[k].height >= 0.5 * a.found[0].height))
                    addWindow (a.found[k].lag, a.found[k].height / 6.0, false, false, a.anchor);
        }
    for (auto* results : { left, right })
        for (int r = 0; r < kNumRefs; ++r)
        {
            const auto& d = results[r];
            if (! d.valid || ! d.reliable) continue;
            for (int p = 0; p < juce::jmin (4, d.numPeaks); ++p)
            {
                // The tallest peak of a match that stands clear is an arrival. So is a lesser
                // one, if it too stands clear of the floor by itself: the instrument under a
                // louder spill, the direct sound before a louder reflection. Beside a match that
                // was only found where the attacks pointed, a lesser peak has to be plain.
                const double share = std::abs (d.peaks[p].value) / juce::jmax (1.0e-9f, std::abs (d.peaks[0].value));
                const double height = d.snr * share;
                if (d.coarse || (p > 0 && height < (d.focused ? 8.0 : 4.5))) continue;
                addWindow (d.peaks[p].lag, juce::jmax (1.0, d.snr / 8.0) * share, true, height >= 8.0 || (p == 0 && d.clusterRatio >= DelayEstimator::clusterSure));
            }
        }

    // A clear match in the correlation that weighs the spectrum as the sum does is an arrival
    // too, even where the plain one shows no peak of its own.
    const auto range = rangeFor (t.role, sr);
    for (auto* j : judges)
    {
        Peak found[kMaxPeaks];
        const int count = j->gainCandidates (*fft, sr, scratch, range, found, kMaxPeaks, 63.0, 4000.0, t.level);
        for (int p = 0; p < count; ++p)
            if (std::abs (found[p].value) >= 8.0f)
                addWindow (found[p].lag, std::abs (found[p].value) / 8.0, true, true);
    }
    double mostEvidence = 1.0e-9;
    for (auto& w : s.windows)
    {
        mostEvidence = juce::jmax (mostEvidence, w.evidence);
        for (auto* results : { left, right }) // has the waveform anything exact to say there, and how clearly?
            for (int r = 0; r < kNumRefs; ++r)
                if (const auto& d = results[r]; d.valid && d.reliable && ! d.coarse && std::abs (d.delaySamples - w.lag) <= w.reach)
                {
                    w.fine = true;
                    w.clear |= d.snr >= 8.0 || d.clusterRatio >= DelayEstimator::clusterSure;
                }
    }
    const auto windowOf = [&] (double lag)
    {
        const Slot::Window* found = nullptr;
        for (auto& w : s.windows)
            if (std::abs (lag - w.lag) <= w.reach && (found == nullptr || w.evidence > found->evidence)) found = &w;
        return found;
    };

    const auto add = [&] (double lag, int polarity, bool coarse = false, bool lesser = false, bool arrival = false)
    {
        const auto quality = qualityWith (judges, sr, t.level, lag, polarity);
        const double gain = quality.fullDb;
        const auto* w = windowOf (lag);
        if (w == nullptr || (! w->fine && ! coarse) || (lesser && ! w->clear))
            return gain; // scored for the display, not offered
        // A little in favour of the arrival the evidence points to most; and of a delay at which
        // the sound really reaches a main microphone, over one that merely scores as well.
        const double bonus = 0.5 * w->evidence / mostEvidence + (arrival ? 0.15 : 0.0);
        for (auto& c : s.candidates)
            if (c.polarity == polarity && std::abs (c.lag - lag) < 2.0)
            {
                if (quality.score() > c.gainDb - c.rippleDb) { c.lag = lag; c.gainDb = gain; c.rippleDb = quality.rippleDb; c.coarse = coarse; }
                c.bonusDb = juce::jmax (c.bonusDb, bonus);
                return gain;
            }
        s.candidates.push_back ({ lag, polarity, gain, coarse, w->pinned, bonus, quality.rippleDb, 0 });
        return gain;
    };

    // The peaks of the plain correlations...
    for (auto* results : { left, right })
        for (int r = 0; r < kNumRefs; ++r)
            for (int p = 0; p < juce::jmin (4, results[r].numPeaks); ++p)
            {
                // Of a faint match only the tallest peak is offered: between its lesser ones, a
                // tenth of a decibel either way is noise.
                auto& peak = results[r].peaks[p];
                peak.gainDb = (float) add (peak.lag, peak.value < 0.0f ? -1 : 1, false, p > 0, true);
            }

    // ...those of the correlation that follows the same yardstick, within each arrival; and, where
    // the room leaves the waveform nothing exact to say, the arrival of the attacks itself.
    for (const auto& w : std::vector<Slot::Window> (s.windows))
    {
        if (w.pinned) // the arrival of the attacks itself, whatever the waveform shows around it
        {
            add (w.lag, 1, true, false, true);
            add (w.lag, -1, true, false, true);
        }
        else if (! w.fine)
            add (w.lag, 1, true);
        if (! w.clear) // a faint match: its own peaks are all it can be asked for
            continue;
        for (auto* j : judges)
        {
            Peak found[kMaxPeaks];
            const SearchRange within { juce::jmax (range.minLag, w.lag - w.reach), juce::jmin (range.maxLag, w.lag + w.reach) };
            const int count = j->gainCandidates (*fft, sr, scratch, within, found, 3, 63.0, 4000.0, t.level);
            for (int p = 0; p < count; ++p)
                add (found[p].lag, found[p].value < 0.0f ? -1 : 1);
        }
    }
    std::sort (s.candidates.begin(), s.candidates.end(), [] (const Candidate& a, const Candidate& b) { return a.score() > b.score(); });
    if (s.candidates.size() > 10) s.candidates.resize (10);

    best.valid = true;
    const auto asRecorded = qualityWith (judges, sr, t.level, 0.0, 1);
    best.asRecordedDb = best.gainDb = asRecorded.fullDb;
    best.asRecordedRippleDb = best.rippleDb = asRecorded.rippleDb;
    best.measured = ! s.candidates.empty();
    chooseAlone (s.candidates, best);
    for (auto& c : s.candidates)
        if (c.polarity == best.polarity && std::abs (c.lag - best.lag) < 1.0e-9) best.rippleDb = c.rippleDb;

    // Behind the main array: 4 to 12 ms after its arrival there. Up in the mids and highs the two
    // then no longer comb; in the lows, which they still share, some places suit better than others.
    best.behind = {};
    if (best.measured)
    {
        double most = -1.0e9;
        for (double ms = 4.0; ms <= 12.0; ms += 0.25)
        {
            const double lag = best.lag - ms * 0.001 * sr;
            if (lag < range.minLag) break;
            for (int polarity : { 1, -1 })
            {
                const auto q = qualityWith (judges, sr, t.level, lag, polarity);
                const double value = q.score() - (polarity < 0 ? Benefit::fixedPolarityMarginDb : 0.0);
                if (value > most) { most = value; best.behind = { true, lag, polarity, q.fullDb, q.rippleDb }; }
            }
        }
    }
    finishBenefit (t, sr, best, false);
}

/** For the delay retained: the one rotation that would add most, the ceiling a perfect phase
    correction would reach, and the first arrival if a later one was preferred. */
void Hub::finishBenefit (const Target& t, double sr, Benefit& best, bool final) const
{
    const auto judges = judgesFor (t);
    if (judges.empty())
        return;
    std::complex<double> direction {};
    for (auto* j : judges) direction += j->sumVector (sr, best.lag, best.polarity, 63.0, 4000.0, t.level);
    const double rotation = std::abs (direction) > 0.0 ? -std::arg (direction) : 0.0;
    best.rotationDeg = std::round (rotation * 180.0 / kPi);
    best.withRotationDb = scoreWith (judges, sr, t.level, best.lag, best.polarity, best.rotationDeg * kPi / 180.0);
    best.limitDb = scoreWith (judges, sr, t.level, best.lag, best.polarity, 0.0, true);
    best.flippedDb = scoreWith (judges, sr, t.level, best.lag, -best.polarity);

    // How much of this microphone is the main array's own sound over again, register by register:
    // the share of its power that goes hand in hand with the main array's, read an octave at a
    // time around each of Clarity's bands. Near 1 in the lows of most rooms, near 0 in the highs.
    {
        static thread_local std::vector<DelayEstimator::Bands> shared;
        shared.resize (judges.size());
        for (size_t j = 0; j < judges.size(); ++j) judges[j]->bands (sr, best.lag, shared[j]);
        for (int c = 0; c < Clarity::numBands; ++c)
        {
            const int middle = (int) std::lround (bandPosition (Clarity::centre[c]));
            double cross = 0.0, xx = 0.0, yy = 0.0;
            for (int b = juce::jmax (0, c == 0 ? middle - 12 : middle - 6); b <= juce::jmin (kFineBands - 1, middle + 6); ++b)
                for (auto& v : shared)
                    if (v.valid[b]) { cross += std::abs (v.cross[b]); xx += v.xx[b]; yy += v.yy[b]; }
            best.repeats[c] = xx > 0.0 && yy > 0.0 ? (float) juce::jlimit (0.0, 1.0, cross * cross / (xx * yy)) : 0.0f;
        }
    }

    // The phase stage that would add most, for each way of treating the microphone. Lined up, it
    // is looked for together with the touch of delay that goes with it: a delay alone has already
    // taken what a delay can. Only once the analysis is stopped: it is a long search.
    best.turnDeg = 0.0;
    best.turnPivotHz = 250.0;
    best.turnShift = 0.0;
    best.withTurnDb = best.gainDb;
    for (auto* alt : { &best.stay, &best.behind })
    {
        alt->turnDeg = 0.0;
        alt->turnPivotHz = 250.0;
        alt->withTurnDb = alt->fullDb;
    }
    if (final)
    {
        if (best.measured)
        {
            const auto fit = fitTurn (t, sr, best.lag, best.polarity, best.gainDb, true);
            best.turnDeg = fit.degrees; best.turnPivotHz = fit.pivotHz; best.turnShift = fit.shift; best.withTurnDb = fit.gainDb;
        }
        for (auto* alt : { &best.stay, &best.behind })
            if (alt->valid)
            {
                const auto fit = fitTurn (t, sr, alt->lag, alt->polarity, alt->fullDb, false);
                alt->turnDeg = fit.degrees; alt->turnPivotHz = fit.pivotHz; alt->withTurnDb = fit.gainDb;
            }
    }

    // The sound that reaches the main array first has the largest lag. It counts if it is not
    // a mere ripple: the same polarity, and at least 40 % of what the retained delay gains.
    best.firstValid = false;
    best.firstLag = best.lag;
    best.firstGainDb = best.gainDb;
    if (best.gainDb > 0.1)
        for (auto& c : slots[(size_t) t.slot].candidates)
            if (c.polarity == best.polarity && c.gainDb >= 0.4 * best.gainDb && c.lag > best.firstLag + 4.0)
            {
                best.firstValid = true;
                best.firstLag = c.lag;
                best.firstGainDb = c.gainDb;
            }
    if (! best.firstValid) { best.firstValid = true; best.firstLag = best.lag; best.firstGainDb = best.gainDb; }
}

/** The phase stage (so many degrees at such a frequency) that adds most to the sum of a microphone
    and the main array, the microphone being moved by -lag. With `moveDelay`, the delay may move up
    to half a millisecond either way with it. Nothing is returned that is not worth a filter. */
Hub::TurnFit Hub::fitTurn (const Target& t, double sr, double lag, int polarity, double gainThere, bool moveDelay) const
{
    TurnFit fit { 0.0, 250.0, 0.0, gainThere };
    const auto judges = judgesFor (t);
    if (judges.empty())
        return fit;

    struct Setting { double degrees, pivot; std::complex<double> turn[kFineBands]; };
    static thread_local std::vector<Setting> settings;
    static thread_local double settingsRate = 0.0;
    const auto fill = [&] (Setting& st)
    {
        const auto stage = makePhaseTurn (st.degrees, st.pivot, sr);
        for (int b = 0; b < kFineBands; ++b)
            st.turn[b] = phaseTurnResponse (stage, bandFrequency (b), sr);
    };
    if (! juce::exactlyEqual (settingsRate, sr))
    {
        settings.clear();
        for (const double pivot : { 90.0, 125.0, 180.0, 250.0, 355.0, 500.0, 710.0, 1000.0, 1400.0, 2000.0 })
            for (double degrees = -170.0; degrees <= 170.0; degrees += 10.0)
                if (std::abs (degrees) > 1.0)
                {
                    settings.push_back ({ degrees, pivot, {} });
                    fill (settings.back());
                }
        settingsRate = sr;
    }

    // What the sum gains, band by band, as one number per band to turn: a quick stand-in for
    // the decibels, good enough to rank the settings by.
    static thread_local std::vector<DelayEstimator::Bands> views;
    views.resize (judges.size());
    const auto weigh = [&] (double lag, std::complex<double>* shared)
    {
        for (size_t j = 0; j < judges.size(); ++j) judges[j]->bands (sr, lag, views[j]);
        for (int b = 0; b < kFineBands; ++b)
        {
            shared[b] = {};
            const double f = bandFrequency (b);
            if (f < 63.0 || f > 4000.0) continue;
            for (auto& v : views)
                if (v.valid[b])
                    shared[b] += v.cross[b] * (2.0 * t.level * polarity / (v.xx[b] + t.level * t.level * v.yy[b]));
        }
    };
    const auto rank = [] (const std::complex<double>* shared, const std::complex<double>* turn)
    {
        double total = 0.0;
        for (int b = 0; b < kFineBands; ++b) total += (shared[b] * turn[b]).real();
        return total;
    };
    // The decibels themselves, for the setting retained (`views` must hold that lag).
    const auto gainOf = [&] (const std::complex<double>* turn)
    {
        double total = 0.0;
        int count = 0;
        for (int b = 0; b < kFineBands; ++b)
        {
            const double f = bandFrequency (b);
            if (f < 63.0 || f > 4000.0) continue;
            for (auto& v : views)
                if (v.valid[b])
                {
                    total += 10.0 * std::log10 (juce::jmax (0.05, 1.0 + 2.0 * t.level * (v.cross[b] * turn[b]).real() * polarity / (v.xx[b] + t.level * t.level * v.yy[b])));
                    ++count;
                }
        }
        return count > 0 ? total / count : 0.0;
    };

    std::complex<double> shared[kFineBands];
    const int step = juce::jmax (1, juce::roundToInt (sr / 24000.0)), reach = moveDelay ? juce::roundToInt (0.0005 * sr / step) : 0;
    double top = -1.0e30;
    int topShift = 0;
    const Setting* topSetting = nullptr;
    for (int i = -reach; i <= reach; ++i)
    {
        weigh (lag + i * step, shared);
        for (auto& st : settings)
            if (const double score = rank (shared, st.turn); score > top) { top = score; topShift = i * step; topSetting = &st; }
    }
    if (topSetting != nullptr)
    {
        // To the degree and to the sample around the best found.
        Setting fine { topSetting->degrees, topSetting->pivot, {} }, tried = fine;
        fill (fine);
        int fineShift = topShift;
        for (int shift = moveDelay ? topShift - step + 1 : 0; shift <= (moveDelay ? topShift + step - 1 : 0); ++shift)
        {
            weigh (lag + shift, shared);
            for (double degrees = topSetting->degrees - 9.0; degrees <= topSetting->degrees + 9.0; degrees += 1.0)
            {
                if (std::abs (degrees) < 0.5 || std::abs (degrees) > 180.0) continue;
                tried.degrees = degrees;
                fill (tried);
                if (const double score = rank (shared, tried.turn); score > top) { top = score; fine = tried; fineShift = shift; }
            }
        }
        weigh (lag + fineShift, shared); // leaves `views` at that delay
        const double gain = gainOf (fine.turn);
        if (gain >= gainThere + 0.15) // less than that is not worth a filter
            fit = { fine.degrees, fine.pivot, (double) fineShift, gain };
    }
    return fit;
}

/** Which microphones are measured against each other: those of a same group, two to twelve of them. */
void Hub::buildLinks()
{
    std::vector<std::unique_ptr<PairLink>> wanted;
    for (size_t i = 0; i < targets.size(); ++i)
    {
        int inGroup = 0;
        for (auto& o : targets) inGroup += o.group == targets[i].group ? 1 : 0;
        if (inGroup < 2 || inGroup > 12) continue;
        for (size_t j = i + 1; j < targets.size(); ++j)
        {
            if (targets[j].group != targets[i].group) continue;
            for (int ch = 0; ch < (targets[i].pair && targets[j].pair ? 2 : 1); ++ch)
            {
                std::unique_ptr<PairLink> link;
                for (auto& old : links)
                    if (old != nullptr && old->a == targets[i].slot && old->b == targets[j].slot && old->channel == ch)
                        link = std::move (old);
                if (link == nullptr)
                {
                    link = std::make_unique<PairLink>();
                    link->a = targets[i].slot; link->b = targets[j].slot; link->channel = ch;
                    link->est.reset (frameSize);
                }
                wanted.push_back (std::move (link));
            }
        }
    }
    links = std::move (wanted);
    for (auto& link : links)
        for (int slot : { link->a, link->b })
            if (auto& spectrum = slots[(size_t) slot].spectrum[link->channel]; spectrum == nullptr)
                spectrum = std::make_unique<FrameSpectrum> (frameSize);
    // Every microphone keeps its spectra for the frame: the sum as a whole is read from them.
    for (auto& t : targets)
        for (int ch = 0; ch < (t.pair ? 2 : 1); ++ch)
            if (auto& spectrum = slots[(size_t) t.slot].spectrum[ch]; spectrum == nullptr)
                spectrum = std::make_unique<FrameSpectrum> (frameSize);
}

/** The delays are chosen for the group as a whole. Each microphone has its candidates; a choice
    is judged by how full its sum is with the main array and, on average, with each of the other
    microphones once they too are delayed. Two microphones on the same instrument, which resemble
    each other closely, thus cannot settle on delays that contradict each other. */
void Hub::jointSolve (double sr, bool final)
{
    if (fft == nullptr || sr <= 0.0)
        return;

    struct Member { const Target* target; Candidate pick; std::vector<Candidate> options; Benefit benefit; std::vector<const DelayEstimator*> judges; };
    const auto placed = [&] (const Member& m, double lag, int polarity, int kind, double handicap)
    {
        const auto q = qualityWith (m.judges, sr, m.target->level, lag, polarity);
        return Candidate { lag, polarity, q.fullDb, false, false, -handicap, q.rippleDb, kind };
    };
    std::vector<Member> members;
    for (auto& t : targets)
    {
        auto& s = slots[(size_t) t.slot];
        if (! s.active.load() || ! s.individual.valid) continue;
        Member m { &t, {}, {}, s.individual, judgesFor (t) };
        const bool measured = ! s.candidates.empty();

        // What can be done with it depends on how the user wants it treated.
        if (t.fixed) // set by hand, or switched off: the others reckon with where it is
        {
            m.options.push_back (placed (m, t.fixedLag, 1, 3, 0.0));
            if (! t.fixedPolarity) m.options.push_back (placed (m, t.fixedLag, -1, 3, 0.0));
        }
        else if (t.strategy == Strategy::phaseOnly)
            m.options = { placed (m, 0.0, 1, 1, 0.0), placed (m, 0.0, -1, 1, 0.0) };
        else if (t.strategy == Strategy::behind && s.individual.behind.valid)
            m.options = { placed (m, s.individual.behind.lag, s.individual.behind.polarity, 2, 0.0) };
        else
        {
            m.options = s.candidates;
            if (t.strategy == Strategy::automatic || ! measured)
            {
                // Where it was recorded is an option too. But lining up is what the arrival calls
                // for: staying has to be clearly the better of the two.
                const double handicap = measured ? Benefit::stayMarginDb : 0.0;
                m.options.push_back (placed (m, 0.0, 1, 1, handicap));
                if (measured) m.options.push_back (placed (m, 0.0, -1, 1, handicap));
            }
        }
        m.pick = m.options.front();
        members.push_back (std::move (m));
    }

    // Sum of two microphones of the group, a moved by -lagA and b by -lagB: how full, how even.
    const auto together = [&] (const Member& a, const Member& b, double relativeLag, int relativePolarity, double& total, int& count)
    {
        for (auto& link : links)
        {
            if (link->est.frames() == 0) continue;
            if (link->a == a.target->slot && link->b == b.target->slot)
                { total += link->est.quality (sr, relativeLag, relativePolarity, a.target->level / b.target->level).score(); ++count; }
            else if (link->a == b.target->slot && link->b == a.target->slot)
                { total += link->est.quality (sr, -relativeLag, relativePolarity, b.target->level / a.target->level).score(); ++count; }
        }
    };
    const auto withOthers = [&] (size_t i, const Candidate& c, int* counted = nullptr)
    {
        double total = 0.0;
        int count = 0;
        for (size_t j = 0; j < members.size(); ++j)
            if (j != i && members[j].target->group == members[i].target->group)
                together (members[i], members[j], c.lag - members[j].pick.lag, c.polarity * members[j].pick.polarity, total, count);
        if (counted != nullptr) *counted = count;
        return count > 0 ? total / count : 0.0;
    };
    // Turning a polarity over needs clear evidence where the delay is still to be chosen (a
    // ripple of the correlation looks just like it); less where the delay is settled.
    const auto worth = [&] (size_t i, const Candidate& c)
    {
        return c.score() + withOthers (i, c) - (c.polarity < 0 ? (c.kind == 0 ? Benefit::polarityMarginDb : Benefit::fixedPolarityMarginDb) : 0.0);
    };

    for (int pass = 0; pass < 3; ++pass)
        for (size_t i = 0; i < members.size(); ++i)
        {
            double bestTotal = -1.0e9;
            for (auto& c : members[i].options)
                if (const double total = worth (i, c); total > bestTotal) { bestTotal = total; members[i].pick = c; }
        }

    for (size_t i = 0; i < members.size(); ++i)
    {
        auto& m = members[i];
        auto& b = m.benefit;
        auto& s = slots[(size_t) m.target->slot];

        // Lined up: the choice itself if it is one, else the best of the delays its arrival
        // allows with the others where they are. Kept whatever is in use, so that the user can
        // ask for it.
        Candidate aligned = m.pick;
        bool haveAligned = m.pick.kind == 0 && ! s.candidates.empty();
        if (! haveAligned)
        {
            double bestTotal = -1.0e9;
            for (auto& c : s.candidates)
                if (const double total = worth (i, c); total > bestTotal) { bestTotal = total; aligned = c; haveAligned = true; }
        }
        if (haveAligned)
        {
            b.lag = aligned.lag;
            b.polarity = aligned.polarity;
            b.gainDb = aligned.gainDb;
            b.rippleDb = aligned.rippleDb;
            b.coarse = aligned.coarse;
            b.onAttacks = aligned.pinned;
        }
        b.adviseStay = b.measured && m.target->strategy == Strategy::automatic && ! m.target->fixed && m.pick.kind == 1;

        // Where it was recorded, with the polarity that suits.
        {
            const auto plus = placed (m, 0.0, 1, 1, 0.0), minus = placed (m, 0.0, -1, 1, 0.0);
            const auto& c = worth (i, minus) > worth (i, plus) ? minus : plus;
            b.stay = { true, 0.0, m.target->fixedPolarity ? 1 : c.polarity, c.gainDb, c.rippleDb };
            if (m.pick.kind == 1) b.stay.polarity = m.pick.polarity; // what the group settled on
        }

        b.othersDb = withOthers (i, haveAligned ? aligned : m.pick, &b.others);
        // As recorded: nobody in the group moved.
        double total = 0.0;
        int count = 0;
        for (size_t j = 0; j < members.size(); ++j)
            if (j != i && members[j].target->group == m.target->group)
                together (m, members[j], 0.0, 1, total, count);
        b.othersAsRecordedDb = count > 0 ? total / count : 0.0;
        finishBenefit (*m.target, sr, b, final);
    }

    // The phase by frequency, for each group as a whole. Every pair has its say in every band: a
    // microphone and the main array, and two microphones between them, which on one instrument
    // often share far more than either does with a distant pair.
    struct Joint { bool valid = false; float phase[kFineBands] {}, held[kFineBands] {}; };
    std::vector<Joint> joint (members.size());
    if (final)
    {
        struct Reading { std::complex<double> gamma[kFineBands]; double averages[kFineBands]; };
        static thread_local std::vector<Reading> readings;
        for (int group = 0; group < kMaxGroups; ++group)
        {
            std::vector<size_t> in;
            for (size_t i = 0; i < members.size(); ++i)
                if (members[i].target->group == group && ! members[i].judges.empty()) in.push_back (i);
            if (in.empty()) continue;

            // Each pair's reading, at the delays and polarities retained.
            struct Tie { int a, b; size_t first, count; };
            std::vector<Tie> ties;
            readings.clear();
            for (size_t x = 0; x < in.size(); ++x)
            {
                const auto& m = members[in[x]];
                ties.push_back ({ (int) x + 1, 0, readings.size(), m.judges.size() });
                for (auto* j : m.judges)
                {
                    readings.emplace_back();
                    j->coherence (sr, m.pick.lag, m.pick.polarity, readings.back().gamma, readings.back().averages);
                }
                for (size_t y = x + 1; y < in.size(); ++y)
                {
                    const auto& o = members[in[y]];
                    Tie tie { (int) x + 1, (int) y + 1, readings.size(), 0 };
                    for (auto& link : links)
                    {
                        if (link->est.frames() == 0) continue;
                        const bool forward = link->a == m.target->slot && link->b == o.target->slot, backward = link->a == o.target->slot && link->b == m.target->slot;
                        if (! forward && ! backward) continue;
                        readings.emplace_back();
                        link->est.coherence (sr, forward ? m.pick.lag - o.pick.lag : o.pick.lag - m.pick.lag, m.pick.polarity * o.pick.polarity,
                                             readings.back().gamma, readings.back().averages);
                        if (backward) // read the other way round: turn it about
                            for (auto& g : readings.back().gamma) g = std::conj (g);
                        ++tie.count;
                    }
                    if (tie.count > 0) ties.push_back (tie);
                }
            }

            std::vector<PhaseEdge> edges (ties.size());
            std::vector<double> rotation (in.size() + 1), held (in.size() + 1);
            for (int b = 0; b < kFineBands; ++b)
            {
                if (bandFrequency (b) < 40.0 || bandFrequency (b) > 16000.0) continue;
                for (size_t e = 0; e < ties.size(); ++e)
                {
                    std::complex<double> value {};
                    double sure = 0.0;
                    for (size_t r = ties[e].first; r < ties[e].first + ties[e].count; ++r)
                    {
                        const double trust = phaseTrust (std::abs (readings[r].gamma[b]), readings[r].averages[b]);
                        value += readings[r].gamma[b] * trust;
                        sure += trust;
                    }
                    edges[e] = { ties[e].a, ties[e].b, value / (double) ties[e].count, sure / (double) ties[e].count };
                }
                synchronisePhase ((int) in.size() + 1, edges.data(), (int) edges.size(), rotation.data(), held.data());
                for (size_t x = 0; x < in.size(); ++x)
                {
                    joint[in[x]].valid = true;
                    joint[in[x]].phase[b] = (float) rotation[x + 1];
                    joint[in[x]].held[b] = (float) held[x + 1];
                }
            }
        }
    }

    // Each side on its own main microphone, for whoever wants it.
    std::vector<MicResults::Sides> sides (members.size());
    if (final)
        for (size_t i = 0; i < members.size(); ++i)
        {
            ArrivalResult attacks[3];
            {
                const juce::ScopedLock l (stateLock);
                const auto& kept = slots[(size_t) members[i].target->slot].results.attacks;
                std::copy (std::begin (kept), std::end (kept), attacks);
            }
            findSides (*members[i].target, sr, members[i].benefit, attacks, sides[i]);
        }

    const juce::ScopedLock l (stateLock);
    if (final)
        for (size_t i = 0; i < members.size(); ++i)
            slots[(size_t) members[i].target->slot].results.sides = sides[i];
    for (size_t i = 0; i < members.size(); ++i)
        if (joint[i].valid)
        {
            auto& results = slots[(size_t) members[i].target->slot].results;
            results.jointValid = true;
            std::copy (joint[i].phase, joint[i].phase + kFineBands, results.jointPhase);
            std::copy (joint[i].held, joint[i].held + kFineBands, results.jointHeld);
            results.jointLag = members[i].pick.lag;
            results.jointPolarity = members[i].pick.polarity;
        }
    for (auto& m : members)
    {
        auto& results = slots[(size_t) m.target->slot].results;
        results.best = m.benefit;
        results.numOptions = juce::jmin (MicResults::maxOptions, (int) m.options.size());
        for (int i = 0; i < results.numOptions; ++i) results.options[i] = m.options[(size_t) i];
    }
}

/** Where the left side is to arrive with main L, and the right side with main R.

    A stereo spot is read capsule by capsule, the left against main L and the right against main R;
    a mono one, twice: against each. The delay for both sides together, already found, is where the
    search starts: a side only leaves it for a sum that is the better for it, and no further than
    sound travels between the two main microphones (and between the two capsules). */
void Hub::findSides (const Target& t, double sr, const Benefit& best, const ArrivalResult* attacks, MicResults::Sides& out)
{
    out = {};
    auto& s = slots[(size_t) t.slot];
    const DelayEstimator* judge[2] = { &s.estimator[0], t.pair ? &s.estimatorRight[2] : &s.estimator[2] };
    if (! best.valid || ! best.measured || fft == nullptr || t.refs.slot[0] < 0 || t.refs.slot[2] < 0 || judge[0]->frames() < 3 || judge[1]->frames() < 3)
        return;

    double spacingCm = 0.0, soundCmPerMs = 34.3;
    {
        const juce::ScopedLock l (stateLock);
        int arrayGroup = 0;
        refsForGroup (t.group, &arrayGroup);
        spacingCm = scene.arrays[arrayGroup].spacingCm + (t.pair ? s.state.pairSpacingCm : 0.0);
        soundCmPerMs = 0.1 * speedOfSound (scene.tempC);
    }
    const double reach = juce::jlimit (2.0, 8.0, spacingCm / soundCmPerMs + 0.3) * 0.001 * sr; // the plan may not say how wide the array really is: 2 ms at least

    struct Place { double lag, score; };
    std::vector<Place> places[2];
    for (int side = 0; side < 2; ++side)
    {
        double centre = best.lag, half = reach;
        if (const auto& a = attacks[2 * side]; a.sure() && std::abs (a.found[0].lag - best.lag) <= reach)
        {
            centre = a.found[0].lag; // the notes themselves say when this side hears them
            half = 0.0006 * sr;
        }
        Peak found[8];
        const int count = judge[side]->gainCandidates (*fft, sr, scratch, { centre - half, centre + half }, found, 8, 63.0, 4000.0, t.level);
        places[side].push_back ({ best.lag, judge[side]->quality (sr, best.lag, best.polarity, t.level).score() });
        for (int i = 0; i < count; ++i)
            if ((found[i].value < 0.0f ? -1 : 1) == best.polarity)
                places[side].push_back ({ found[i].lag, judge[side]->quality (sr, found[i].lag, best.polarity, t.level).score() });
    }
    // Two sides that drift apart have to be worth it: a sixth of a decibel for each millisecond.
    const double perSample = 0.15 * 1000.0 / sr;
    double most = -1.0e9;
    for (auto& l : places[0])
        for (auto& r : places[1])
        {
            if (std::abs (l.lag - r.lag) > reach) continue;
            const double worth = l.score + r.score - perSample * (std::abs (l.lag - best.lag) + std::abs (r.lag - best.lag));
            if (worth > most) { most = worth; out.lag[0] = l.lag; out.lag[1] = r.lag; out.gainDb = 0.5 * (l.score + r.score); }
        }
    out.togetherDb = 0.5 * (places[0][0].score + places[1][0].score);
    out.valid = most > -1.0e8;
}

/** Switches between the three sets of alignment settings. The set being left is stored
    as it stands; a set never used before starts as a copy of the current one. */
void Hub::recallSnapshot (int index)
{
    index = juce::jlimit (0, 2, index);
    const juce::ScopedLock l (stateLock);
    const int from = activeSnapshot.load();
    if (index == from)
        return;
    // The session's own doses belong to a snapshot as much as the strips do.
    sceneShots[from] = { true, scene.leadMs, scene.clarity, scene.balance };
    if (const auto& shot = sceneShots[index]; shot.has) { scene.leadMs = shot.leadMs; scene.clarity = shot.clarity; scene.balance = shot.balance; }
    for (auto& s : slots)
    {
        if (! s.active.load()) continue;
        s.shots[from] = s.state;
        s.hasShot[from] = true;
        if (s.hasShot[index]) copyAlignment (s.shots[index], s.state);
    }
    activeSnapshot = index;
    scene.snapshot = index;
    scene.stamp = juce::Time::currentTimeMillis();
    recomputeAll();
    ++changes;
}

/** Reads a microphone's figures again from what the analysis has gathered, after a setting
    that changes them (its level in the mix). */
void Hub::reread()
{
    const juce::ScopedLock al (analysisLock);
    for (int i = 0; i < maxSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (! s.rereadRequested.exchange (false) || ! s.active.load() || fft == nullptr || lastRate <= 0.0)
            continue;
        Target t;
        {
            const juce::ScopedLock l (stateLock);
            if (! isMic (s.state.role) || s.state.measureLocked) continue;
            t = targetFor (i);
        }
        s.readFrames = -1;
        readout (t, lastRate);
        bool listed = false;
        for (auto& known : targets) listed |= known.slot == i;
        if (! listed) targets.push_back (t);
        jointSolve (lastRate, true);
        const juce::ScopedLock l (stateLock);
        recomputeAll();
        ++changes;
    }
}

MicDetail Hub::getDetail() const
{
    const juce::ScopedLock l (stateLock);
    return detailData;
}

/** The correlation curve of the microphone open in the Detail view. */
void Hub::detail()
{
    const juce::ScopedLock al (analysisLock);
    const int slot = detailSlot.load(), ref = juce::jlimit (0, kNumRefs - 1, detailRef.load());
    if (slot < 0 || fft == nullptr || lastRate <= 0.0 || ! slots[(size_t) slot].active.load())
        return;

    auto& s = slots[(size_t) slot];
    const int frames = s.estimatorRef[ref] >= 0 ? s.estimator[ref].frames() : 0;
    if (detailDone[0] == slot && detailDone[1] == ref && detailDone[2] == frames)
        return;
    detailDone[0] = slot; detailDone[1] = ref; detailDone[2] = frames;

    MicDetail d;
    d.slot = slot;
    d.ref = ref;
    if (frames > 0)
    {
        Role role;
        { const juce::ScopedLock l (stateLock); role = s.state.role; }
        d.available = s.estimator[ref].estimate (*fft, lastRate, scratch, rangeFor (role, lastRate), &d.curve).valid;
    }
    const juce::ScopedLock l (stateLock);
    detailData = d;
}

//==============================================================================
CheckData Hub::getCheck() const
{
    const juce::ScopedLock l (stateLock);
    return checkData;
}

void Hub::startRefine (int passes)
{
    refinePassesTotal = passes;
    refinePassesLeft = passes;
    ++changes;
}

void Hub::clearRefine()
{
    refinePassesLeft = 0;
    const juce::ScopedLock al (analysisLock);
    const juce::ScopedLock l (stateLock);
    for (auto& s : slots)
        std::fill (std::begin (s.results.phaseTrim), std::end (s.results.phaseTrim), 0.0f);
    recomputeAll();
    ++changes;
}

/** Adds the microphones up twice on a stereo bus, as they arrive and as they
    leave the plugins, so the user can see whether the corrections make the sum
    fuller or thinner. While refining, it also measures each microphone against
    everything else on the bus. */
bool Hub::readOutput (Slot& s, int channel, juce::int64 start, int length, float* dest)
{
    const juce::ScopedLock l (s.ringLock);
    const int size = s.outSize.load();
    if (size == 0 || ! s.playing.load()) return false;
    const auto end = s.outEnd.load();
    if (s.outRun.load() > start || end < start + length || end - start > size - s.blockSize.load()) return false;
    const auto* from = s.out[channel].get();
    for (int i = 0; i < length; ++i) dest[i] = from[(size_t) ((start + i) & (size - 1))];
    return s.outRun.load() <= start && s.outEnd.load() - start <= size;
}

/** Reads every track's level and place out of the mix, as the instance on the mix bus hears it. */
void Hub::learnMix()
{
    const juce::ScopedLock al (analysisLock);
    int bus = -1, clock = -1;
    std::vector<int> tracks;
    {
        const juce::ScopedLock l (stateLock);
        for (int i = 0; i < maxSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            if (! s.active.load()) continue;
            if (s.state.role == Role::mixBus) { if (bus < 0) bus = i; continue; }
            if (s.numIn.load() > 2 || s.numOut.load() > 2 || ! s.playing.load()) continue;
            if (clock < 0) clock = i;
            tracks.push_back (i);
        }
        busPresent = bus >= 0;
        mixState.present = bus >= 0;
        if (bus < 0)
        {
            mixState.heard = false;
            for (auto& s : slots) s.heardMix = {};
        }
    }
    if (bus < 0) { mixLearner.reset(); mixPos = -1; return; }
    if (clock < 0 || ! slots[(size_t) bus].playing.load() || slots[(size_t) bus].numIn.load() > 2) return;

    const double sr = slots[(size_t) clock].sampleRate.load();
    prepareFrame (sr);
    lastRate = sr;
    const int n = frameSize;
    for (int i : tracks)
        if (auto& s = slots[(size_t) i]; s.outSize.load() != s.ringSize && s.ringSize > 0) // room for what leaves the plugin
        {
            const juce::ScopedLock l (s.ringLock);
            s.outSize = 0;
            for (auto& o : s.out) o.calloc ((size_t) s.ringSize);
            s.outRun = s.outEnd = 0;
            s.outSize = s.ringSize;
        }
    if (mixBusSpectrum[0] == nullptr || (int) mixBusSpectrum[0]->bins().size() != tgtSpectrum->bins().size())
    {
        for (auto& b : mixBusSpectrum) b = std::make_unique<FrameSpectrum> (n);
        outputSpectra.clear();
    }

    auto& ck = slots[(size_t) clock];
    auto& busSlot = slots[(size_t) bus];
    const auto end = juce::jmin (ck.outEnd.load(), busSlot.writeEnd.load()) - (juce::int64) (sr * 0.1);
    const auto start = juce::jmax (ck.outRun.load(), busSlot.runStart.load());
    if (mixPos < start || mixPos > end || end - mixPos > ck.ringSize - 2 * n) mixPos = juce::jmax (start, end - n);
    if (mixPos + n > end || ck.outSize.load() == 0) return;

    std::vector<int> keys;
    std::vector<const FrameSpectrum*> spectra;
    size_t used = 0;
    for (int i : tracks)
        for (int o = 0; o < (slots[(size_t) i].numOut.load() == 1 ? 1 : 2); ++o)
        {
            if (! readOutput (slots[(size_t) i], o, mixPos, n, frame.data())) continue;
            if (outputSpectra.size() <= used) outputSpectra.push_back (std::make_unique<FrameSpectrum> (n));
            outputSpectra[used]->compute (*fft, frame.data());
            keys.push_back (i * 2 + o);
            spectra.push_back (outputSpectra[used++].get());
        }
    bool heard = ! keys.empty();
    for (int b = 0; b < 2 && heard; ++b)
        if ((heard = readFrame (busSlot, b, mixPos, n, frame.data()))) mixBusSpectrum[b]->compute (*fft, frame.data());
    mixPos += n;
    if (! heard || mixBusSpectrum[0]->energy() + mixBusSpectrum[1]->energy() < 1.0e-9) return;
    mixLearner.accumulate (*fft, sr, keys, spectra, *mixBusSpectrum[0], *mixBusSpectrum[1]);
    const auto readings = mixLearner.solve();

    const juce::ScopedLock l (stateLock);
    mixState.explained = mixLearner.explained();
    mixState.offsetMs = 1000.0 * mixLearner.offset() / sr;
    // The main array is the unit: everything is told against it.
    double mainPower = 0.0;
    int mains = 0;
    for (size_t k = 0; k < keys.size(); ++k)
        if (isMain (slots[(size_t) (keys[k] / 2)].state.role) && readings[k].valid)
        {
            mainPower += readings[k].gain[0] * readings[k].gain[0] + readings[k].gain[1] * readings[k].gain[1];
            ++mains;
        }
    mixState.heard = mains > 0 && mainPower > 0.0;
    for (auto& s : slots) s.heardMix = {};
    if (! mixState.heard) return;
    const double unit = 1.0 / std::sqrt (mainPower / mains);
    for (size_t k = 0; k < keys.size(); ++k)
    {
        auto& s = slots[(size_t) (keys[k] / 2)];
        const int o = keys[k] % 2;
        const auto& r = readings[k];
        const double size = std::hypot (r.gain[0], r.gain[1]) * unit, doubt = std::hypot (r.doubt[0], r.doubt[1]) * unit;
        const bool sure = (size > 0.0 || r.valid) && doubt < juce::jmax (0.25 * size, 0.04);
        if (o == 0) s.heardMix.valid = sure; else s.heardMix.valid = s.heardMix.valid && sure;
        // What is lost in the doubt is no gain at all: a pan pot at one end, a fader at the bottom.
        for (int b = 0; b < 2; ++b) s.heardMix.g[o][b] = std::abs (r.gain[b]) * unit > 2.0 * r.doubt[b] * unit && std::abs (r.gain[b]) * unit > 0.01 ? r.gain[b] * unit : 0.0;
    }
    mixState.movedDb = 0.0;
    mixState.inUse = false;
    for (int i = 0; i < maxSlots; ++i)
        if (auto& s = slots[(size_t) i]; s.active.load() && isMic (s.state.role))
        {
            mixState.inUse |= s.mix.valid && s.state.mixFollowsBus;
            if (s.heardMix.valid && s.state.mixFollowsBus)
                mixState.movedDb = juce::jmax (mixState.movedDb, std::abs (juce::jmax (-40.0, levelDbOf (s, s.heardMix)) - juce::jmax (-40.0, levelInUseDb (i))));
        }
}

/** The levels heard now become the ones reckoned with. */
void Hub::takeMixLevels()
{
    for (auto& s : slots)
        if (s.active.load() && s.heardMix.valid)
        {
            s.mix = s.heardMix;
            s.rereadRequested = true; // what there is to gain by a microphone depends on its level
        }
    mixState.movedDb = 0.0;
    mixState.inUse = true;
}

void Hub::useMixLevels()
{
    const juce::ScopedLock l (stateLock);
    if (! mixState.heard) return;
    takeMixLevels();
    recomputeAll();
    ++changes;
}

Hub::MixState Hub::getMix() const
{
    const juce::ScopedLock l (stateLock);
    return mixState;
}

//==============================================================================
bool Hub::hasShot (int index) const
{
    const juce::ScopedLock l (stateLock);
    if (index == activeSnapshot.load()) return true;
    for (auto& s : slots)
        if (s.active.load() && s.hasShot[(size_t) juce::jlimit (0, 2, index)]) return true;
    return false;
}

Hub::Blind Hub::getBlind() const
{
    const juce::ScopedLock l (stateLock);
    return blind;
}

void Hub::dealBlind()
{
    auto& random = juce::Random::getSystemRandom();
    for (int i = 0; i < blind.count; ++i) blind.order[i] = i;
    for (int i = blind.count - 1; i > 0; --i) std::swap (blind.order[i], blind.order[random.nextInt (i + 1)]);
}

/** The sound is drawn down first, changed, then brought back: every change sounds the same, even
    between two ways that are the same, and nothing is given away by a click. */
void Hub::blindApply (int button)
{
    blind.playing = button;
    blindWanted = button;
    blindSince = juce::Time::getMillisecondCounter();
    blindDip = true;
    ++changes;
}

void Hub::startBlind (const std::vector<int>& choices)
{
    if (choices.size() < 2 || choices.size() > 3) return;
    endBlind();
    const juce::ScopedLock l (stateLock);
    blind = {};
    blind.on = true;
    blind.count = (int) choices.size();
    std::copy (choices.begin(), choices.end(), blind.choices);
    blindResumeShot = activeSnapshot.load();
    blindResumeBypass = bypassAll.load();
    blindOn = true;
    dealBlind();
    blindApply (0);
}

void Hub::playBlind (int button)
{
    const juce::ScopedLock l (stateLock);
    if (blind.on && button >= 0 && button < blind.count) blindApply (button);
}

void Hub::voteBlind (int button)
{
    const juce::ScopedLock l (stateLock);
    if (! blind.on || blind.revealed || button < 0 || button >= blind.count) return;
    ++blind.wins[blind.order[button]];
    ++blind.rounds;
    dealBlind();
    blindApply (0);
}

void Hub::revealBlind()
{
    const juce::ScopedLock l (stateLock);
    if (blind.on) { blind.revealed = true; ++changes; }
}

void Hub::endBlind()
{
    bool was = false;
    {
        const juce::ScopedLock l (stateLock);
        was = blind.on;
        blind = {};
        blindWanted = -1;
    }
    if (was)
    {
        recallSnapshot (blindResumeShot);
        setBypassed (blindResumeBypass);
    }
    blindOn = false;
    blindDip = false;
}

void Hub::blindTick()
{
    if (! blindDip.load()) return;
    const auto waited = juce::Time::getMillisecondCounter() - blindSince;
    int choice = -2;
    {
        const juce::ScopedLock l (stateLock);
        if (blindWanted >= 0 && waited >= 80) { choice = blind.choices[blind.order[blindWanted]]; blindWanted = -1; }
        else if (blindWanted < 0 && waited >= 300) { blindDip = false; return; }
    }
    if (choice >= 0) { recallSnapshot (choice); setBypassed (false); }
    else if (choice == -1) setBypassed (true);
    if (choice > -2) blindSince = juce::Time::getMillisecondCounter();
}

//==============================================================================
void Hub::check()
{
    const juce::ScopedLock al (analysisLock);
    const bool refining = refinePassesLeft.load() > 0;
    if (! checkActive.load() && ! refining)
    {
        if (checkPrimed) { checkPrimed = false; const juce::ScopedLock l (stateLock); checkData = {}; }
        return;
    }

    struct Entry
    {
        int slot; bool main, stereo, phase, refine;
        std::vector<SumPath> ways[2]; // each channel's
        float correction[kFineBands];
        bool clear = false;
        Clarity::Section sections[Clarity::numBands];
    };
    std::vector<Entry> entries;
    const int focus = refining ? -1 : checkFocus.load();
    const bool bypass = bypassAll.load();
    bool anyTrim = false;
    int clock = -1;
    {
        const juce::ScopedLock l (stateLock);
        for (int i = 0; i < maxSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            if (! s.active.load() || s.numIn.load() > 2 || s.numOut.load() > 2 || s.state.role == Role::mixBus) continue;
            if (clock < 0 && s.playing.load() && s.sampleRate.load() > 0.0) clock = i;
            for (float t : s.results.phaseTrim) anyTrim |= std::abs (t) > 0.0f;
            const bool main = isMain (s.state.role);
            if (focus >= 0 && ! main && i != focus) continue;
            Entry e;
            e.slot = i; e.main = main;
            e.stereo = s.numIn.load() == 2 && ! s.live.fromMono.load();
            e.phase = s.live.phaseOn.load();
            e.refine = refining && ! main && e.phase && ! s.state.measureLocked;
            for (int ch = 0; ch < (e.stereo ? 2 : 1); ++ch) e.ways[ch] = waysOf (i, ch);
            std::copy (std::begin (s.applied.correction), std::end (s.applied.correction), e.correction);
            for (int c = 0; c < Clarity::numBands; ++c)
            {
                e.sections[c] = Clarity::section (c, s.live.clarityDb[c].load(), s.sampleRate.load());
                e.clear |= std::abs (s.live.clarityDb[c].load()) >= 0.01f;
            }
            entries.push_back (e);
        }
    }
    if (clock < 0 || entries.empty())
        return;

    auto& ck = slots[(size_t) clock];
    const double sr = ck.sampleRate.load();
    prepareFrame (sr);
    lastRate = sr;
    const int n = frameSize, bins = n / 2 + 1;
    const auto pos = ck.writeEnd.load() - (juce::int64) (sr * 0.1) - n;
    if (pos < ck.runStart.load() || (checkPos >= 0 && std::abs (pos - checkPos) < n / 2))
        return;
    checkPos = pos;

    for (int bus = 0; bus < 2; ++bus)
    {
        for (auto* v : { &busBefore[bus], &busAfter[bus], &busMain[bus], &busFocusBefore[bus], &busFocusAfter[bus] })
            v->assign ((size_t) bins, {});
        if (refining) micBus[bus].resize (entries.size());
    }
    if (refining && refine.size() != (size_t) maxSlots)
    {
        refine.assign ((size_t) maxSlots, {});
        refineFrames = 0;
    }

    // Each microphone's own share of each bus, kept up to a few kilohertz: what tells how they add up.
    const int partBins = juce::jmin (bins, (int) (CheckData::addTop * n / sr) + 1);
    for (int bus = 0; bus < 2; ++bus)
    {
        partBefore[bus].resize (entries.size());
        partAfter[bus].resize (entries.size());
        for (size_t i = 0; i < entries.size(); ++i)
        {
            partBefore[bus][i].assign ((size_t) partBins, {});
            partAfter[bus][i].assign ((size_t) partBins, {});
        }
    }

    for (size_t index = 0; index < entries.size(); ++index)
    {
        auto& e = entries[index];
        if (e.refine)
            for (int bus = 0; bus < 2; ++bus) micBus[bus][index].assign ((size_t) bins, {});

        for (int ch = 0; ch < (e.stereo ? 2 : 1); ++ch)
        {
            if (! readFrame (slots[(size_t) e.slot], ch, pos, n, frame.data())) continue;
            tgtSpectrum->compute (*fft, frame.data());
            const auto& x = tgtSpectrum->bins();

            // What this channel sends to the left and right buses, bypassed and corrected, by each of its ways.
            for (const auto& way : e.ways[ch])
            {
            const std::complex<double> step[2] = { std::polar (1.0, -2.0 * kPi * way.delay[0] / n), std::polar (1.0, -2.0 * kPi * way.delay[1] / n) };
            std::complex<double> turn[2] = { { 1.0, 0.0 }, { 1.0, 0.0 } };
            for (int k = 0; k < bins; ++k)
            {
                const std::complex<double> xk (x[(size_t) k]);
                auto shaped = e.phase && ! bypass ? xk * correctionResponse (e.correction, k * sr / n) : xk;
                if (way.stage.active) shaped *= phaseTurnResponse (way.stage, k * sr / n, sr);
                if (e.clear && ! bypass) shaped *= Clarity::response (e.sections, k * sr / n, sr);
                for (int bus = 0; bus < 2; ++bus)
                {
                    const auto before = std::complex<float> (xk * way.before[bus]);
                    const auto after = bypass ? before : std::complex<float> (shaped * way.after[bus] * turn[bus]);
                    busBefore[bus][(size_t) k] += before;
                    busAfter[bus][(size_t) k] += after;
                    if (k < partBins)
                    {
                        partBefore[bus][index][(size_t) k] += before;
                        partAfter[bus][index][(size_t) k] += after;
                    }
                    if (e.main)                 busMain[bus][(size_t) k] += before;
                    else if (e.slot == focus) { busFocusBefore[bus][(size_t) k] += before; busFocusAfter[bus][(size_t) k] += after; }
                    if (e.refine)               micBus[bus][index][(size_t) k] += after;
                    turn[bus] *= step[bus];
                }
            }
            }
        }
    }

    // Refining: how each phase-corrected microphone sits against everything else on each bus.
    if (refining)
    {
        for (size_t index = 0; index < entries.size(); ++index)
        {
            if (! entries[index].refine) continue;
            auto& acc = refine[(size_t) entries[index].slot];
            for (int k = 1; k < bins - 1; ++k)
            {
                const int b = (int) std::lround (bandPosition (k * sr / n));
                if (b < 0 || b >= kFineBands) continue;
                for (int bus = 0; bus < 2; ++bus)
                {
                    const std::complex<double> mine (micBus[bus][index][(size_t) k]);
                    const auto rest = std::complex<double> (busAfter[bus][(size_t) k]) - mine;
                    acc.cross[b] += rest * std::conj (mine);
                    acc.own[b] += std::norm (mine);
                    acc.others[b] += std::norm (rest);
                }
            }
        }
        if (++refineFrames >= 14) // about five seconds of music per pass
        {
            const juce::ScopedLock l (stateLock);
            for (auto& e : entries)
            {
                if (! e.refine) continue;
                auto& acc = refine[(size_t) e.slot];
                auto& trim = slots[(size_t) e.slot].results.phaseTrim;
                for (int b = 0; b < kFineBands; ++b)
                {
                    const double den = std::sqrt (acc.own[b] * acc.others[b]);
                    if (den <= 0.0) continue;
                    const double binsInBand = juce::jmax (1.0, bandFrequency (b) * 0.0578 * n / sr); // a 1/12 octave is 5.78 % wide
                    const double trust = phaseTrust (std::abs (acc.cross[b]) / den, refineFrames * binsInBand / 3.0);
                    // The rest of the bus leads this microphone by arg(cross): turn the microphone that way, gently.
                    trim[b] = (float) wrapPhase (trim[b] - 0.6 * trust * std::arg (acc.cross[b]));
                }
            }
            refine.clear();
            refineFrames = 0;
            --refinePassesLeft;
            anyTrim = true;
            recomputeAll();
            ++changes;
        }
    }

    // Fold into display bands and smooth over a few frames.
    if (checkedFocus != focus || ! checkPrimed)
    {
        for (auto& b : bandBefore) b = 0.0;
        for (auto& b : bandAfter) b = 0.0;
        for (auto& b : ownBefore) b = 0.0;
        for (auto& b : ownAfter) b = 0.0;
        for (auto& c : corrState) c = 0.0;
        for (auto* image : { imageBefore, imageAfter }) std::fill (image, image + CheckData::numBands, ImageSum {});
        pairSums.clear();
        checkedFocus = focus;
    }
    double pb[CheckData::numBands] {}, pa[CheckData::numBands] {}, corr[5] {};
    const double span = std::log (CheckData::high / CheckData::low);
    const auto bandOf = [&] (int k)
    {
        const double f = k * sr / n;
        return f < CheckData::low || f >= CheckData::high ? -1 : juce::jlimit (0, CheckData::numBands - 1, (int) (std::log (f / CheckData::low) / span * CheckData::numBands));
    };

    // The parts one by one, and two by two: where the sum departs from its parts, two of them are
    // adding up or cancelling. With many microphones only the loudest are taken two by two.
    double ob[CheckData::numBands] {}, oa[CheckData::numBands] {};
    static thread_local std::vector<int> binBand;
    binBand.resize ((size_t) partBins);
    for (int k = 0; k < partBins; ++k) binBand[(size_t) k] = k == 0 ? -1 : bandOf (k);
    std::vector<std::pair<double, int>> loudest;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        double power = 0.0;
        for (int k = 1; k < partBins; ++k)
            if (const int b = binBand[(size_t) k]; b >= 0)
                for (int bus = 0; bus < 2; ++bus)
                {
                    const double before = std::norm (partBefore[bus][i][(size_t) k]), after = std::norm (partAfter[bus][i][(size_t) k]);
                    ob[b] += before;
                    oa[b] += after;
                    power += after;
                }
        loudest.push_back ({ -power, (int) i });
    }
    std::sort (loudest.begin(), loudest.end());
    if (loudest.size() > 24) loudest.resize (24);
    for (auto& p : pairSums) p.a = -p.a - 2; // marked stale until seen again
    for (size_t x = 0; x < loudest.size(); ++x)
        for (size_t y = x + 1; y < loudest.size(); ++y)
        {
            const int i = juce::jmin (loudest[x].second, loudest[y].second), j = juce::jmax (loudest[x].second, loudest[y].second);
            const int slotA = entries[(size_t) i].slot, slotB = entries[(size_t) j].slot;
            double before[CheckData::numBands] {}, after[CheckData::numBands] {};
            for (int bus = 0; bus < 2; ++bus)
            {
                const auto* b1 = partBefore[bus][(size_t) i].data(); const auto* b2 = partBefore[bus][(size_t) j].data();
                const auto* a1 = partAfter[bus][(size_t) i].data();  const auto* a2 = partAfter[bus][(size_t) j].data();
                for (int k = 1; k < partBins; ++k)
                    if (const int b = binBand[(size_t) k]; b >= 0)
                    {
                        before[b] += 2.0 * ((double) b1[k].real() * b2[k].real() + (double) b1[k].imag() * b2[k].imag());
                        after[b] += 2.0 * ((double) a1[k].real() * a2[k].real() + (double) a1[k].imag() * a2[k].imag());
                    }
            }
            PairSum* sum = nullptr;
            for (auto& p : pairSums)
                if ((p.a == slotA || p.a == -slotA - 2) && p.b == slotB) { sum = &p; break; }
            if (sum == nullptr) { pairSums.emplace_back(); sum = &pairSums.back(); sum->b = slotB; std::copy (before, before + CheckData::numBands, sum->before); std::copy (after, after + CheckData::numBands, sum->after); }
            else
                for (int b = 0; b < CheckData::numBands; ++b)
                {
                    sum->before[b] += 0.25 * (before[b] - sum->before[b]);
                    sum->after[b] += 0.25 * (after[b] - sum->after[b]);
                }
            sum->a = slotA;
        }
    pairSums.erase (std::remove_if (pairSums.begin(), pairSums.end(), [] (const PairSum& p) { return p.a < 0; }), pairSums.end());
    for (int k = 1; k < bins - 1; ++k)
    {
        const double f = k * sr / n;
        if (f < CheckData::low || f >= CheckData::high) continue;
        const int b = juce::jlimit (0, CheckData::numBands - 1, (int) (std::log (f / CheckData::low) / span * CheckData::numBands));
        for (int bus = 0; bus < 2; ++bus)
        {
            const std::complex<double> mainHere (busMain[bus][(size_t) k]);
            pb[b] += std::norm (busBefore[bus][(size_t) k]);
            pa[b] += std::norm (busAfter[bus][(size_t) k]);
            corr[0] += (mainHere * std::conj (std::complex<double> (busFocusBefore[bus][(size_t) k]))).real();
            corr[1] += (mainHere * std::conj (std::complex<double> (busFocusAfter[bus][(size_t) k]))).real();
            corr[2] += std::norm (mainHere);
            corr[3] += std::norm (busFocusBefore[bus][(size_t) k]);
            corr[4] += std::norm (busFocusAfter[bus][(size_t) k]);
        }
    }
    const double mix = checkPrimed && bandBefore[CheckData::numBands / 2] > 0.0 ? 0.25 : 1.0;
    for (int b = 0; b < CheckData::numBands; ++b)
    {
        bandBefore[b] += mix * (pb[b] - bandBefore[b]);
        bandAfter[b] += mix * (pa[b] - bandAfter[b]);
        ownBefore[b] += mix * (ob[b] - ownBefore[b]);
        ownAfter[b] += mix * (oa[b] - ownAfter[b]);
    }
    for (int i = 0; i < 5; ++i) corrState[i] += mix * (corr[i] - corrState[i]);
    // Left against right: what makes the image.
    for (int state = 0; state < 2; ++state)
    {
        const auto* bus = state == 0 ? busBefore : busAfter;
        auto* image = state == 0 ? imageBefore : imageAfter;
        ImageSum now[CheckData::numBands];
        for (int k = 1; k < bins - 1; ++k)
            if (const int b = bandOf (k); b >= 0)
            {
                const auto l = bus[0][(size_t) k], r = bus[1][(size_t) k];
                now[b].ll += std::norm (l); now[b].rr += std::norm (r);
                now[b].lr += (double) l.real() * r.real() + (double) l.imag() * r.imag();
            }
        for (int b = 0; b < CheckData::numBands; ++b)
        {
            image[b].ll += mix * (now[b].ll - image[b].ll);
            image[b].rr += mix * (now[b].rr - image[b].rr);
            image[b].lr += mix * (now[b].lr - image[b].lr);
        }
    }
    checkPrimed = true;

    CheckData d;
    d.valid = true;
    double tot[2][4] {};
    for (int b = 0; b < CheckData::numBands; ++b)
    {
        const double f = CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands);
        const int zone = f < 250.0 ? 1 : f < 2000.0 ? 2 : 3;
        tot[0][0] += bandBefore[b]; tot[1][0] += bandAfter[b];
        tot[0][zone] += bandBefore[b]; tot[1][zone] += bandAfter[b];
        d.before[b] = (float) (10.0 * std::log10 (bandBefore[b] + 1e-12));
        d.after[b] = (float) (10.0 * std::log10 (bandAfter[b] + 1e-12));
    }
    const auto gain = [&] (int z) { return 10.0 * std::log10 ((tot[1][z] + 1e-12) / (tot[0][z] + 1e-12)); };
    d.gainAll = gain (0); d.gainLow = gain (1); d.gainMid = gain (2); d.gainHigh = gain (3);
    if (focus >= 0 && corrState[2] > 0.0 && corrState[3] > 0.0)
    {
        d.hasCorrelation = true;
        d.correlationBefore = corrState[0] / std::sqrt (corrState[2] * corrState[3]);
        d.correlationAfter = corrState[1] / std::sqrt (corrState[2] * juce::jmax (1e-30, corrState[4]));
    }
    d.refinePasses = refinePassesTotal.load();
    d.refinePass = refinePassesLeft.load() > 0 ? d.refinePasses - refinePassesLeft.load() + 1 : 0;
    d.refined = anyTrim;

    // The image: how alike the two sides are and which one is louder, band by band; then, over the
    // range that places things, the sides against the middle and the right against the left.
    d.hasImage = true;
    for (int state = 0; state < 2; ++state)
    {
        const auto* image = state == 0 ? imageBefore : imageAfter;
        double width = 0.0, lean = 0.0;
        int used = 0;
        for (int b = 0; b < CheckData::numBands; ++b)
        {
            const auto& v = image[b];
            const double hz = CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands);
            const bool any = v.ll > 1.0e-14 && v.rr > 1.0e-14;
            const double like = any ? v.lr / std::sqrt (v.ll * v.rr) : 1.0, right = any ? 10.0 * std::log10 (v.rr / v.ll) : 0.0;
            (state == 0 ? d.likeBefore : d.likeAfter)[b] = (float) like;
            (state == 0 ? d.leanBefore : d.leanAfter)[b] = (float) right;
            if (any && hz >= 200.0 && hz <= 8000.0)
            {
                const double middle = v.ll + v.rr + 2.0 * v.lr, sides = v.ll + v.rr - 2.0 * v.lr;
                width += 10.0 * std::log10 (juce::jmax (1.0e-4, sides / juce::jmax (1.0e-14, middle)));
                lean += right;
                ++used;
            }
        }
        if (used > 0) { width /= used; lean /= used; }
        (state == 0 ? d.widthBefore : d.widthAfter) = width;
        (state == 0 ? d.sideBefore : d.sideAfter) = lean;
    }

    // How the microphones add up: the sum against its parts. Then its bumps and dips: what is left
    // of that curve once its broad trend is taken out, and for the worst of them, which two
    // microphones are behind it.
    {
        const auto centre = [&] (int b) { return CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands); };
        int first = CheckData::numBands, last = -1;
        for (int b = 0; b < CheckData::numBands; ++b)
        {
            const bool read = centre (b) <= CheckData::addTop && ownBefore[b] > 0.0 && ownAfter[b] > 0.0;
            d.addBefore[b] = read ? (float) (10.0 * std::log10 (juce::jmax (1.0e-3, bandBefore[b] / ownBefore[b]))) : 0.0f;
            d.addAfter[b] = read ? (float) (10.0 * std::log10 (juce::jmax (1.0e-3, bandAfter[b] / ownAfter[b]))) : 0.0f;
            if (read && centre (b) >= 80.0) { first = juce::jmin (first, b); last = juce::jmax (last, b); }
        }
        if (last - first >= 12)
        {
            d.hasAdd = true;
            float left[2][CheckData::numBands] {};
            for (int state = 0; state < 2; ++state)
            {
                const float* curve = state == 0 ? d.addBefore : d.addAfter;
                double squares = 0.0;
                for (int b = first; b <= last; ++b)
                {
                    double trend = 0.0;
                    int used = 0;
                    for (int i = juce::jmax (first, b - 5); i <= juce::jmin (last, b + 5); ++i) { trend += curve[i]; ++used; }
                    left[state][b] = curve[b] - (float) (trend / used);
                    squares += (double) left[state][b] * left[state][b];
                }
                (state == 0 ? d.evenBefore : d.evenAfter) = std::sqrt (squares / (last - first + 1));
            }

            const int heard = bypass ? 0 : 1;
            const float* curve = heard == 0 ? d.addBefore : d.addAfter;
            bool taken[CheckData::numBands] {};
            for (int found = 0; found < CheckData::maxIssues; ++found)
            {
                int worst = -1;
                for (int b = first; b <= last; ++b)
                    if (! taken[b] && std::abs (left[heard][b]) >= 1.0f && (worst < 0 || std::abs (left[heard][b]) > std::abs (left[heard][worst])))
                        worst = b;
                if (worst < 0) break;
                for (int b = juce::jmax (first, worst - 3); b <= juce::jmin (last, worst + 3); ++b) taken[b] = true;

                // The two microphones that do most of it there: adding for a bump, cancelling for a dip.
                juce::ignoreUnused (curve);
                CheckData::Issue issue { centre (worst), left[heard][worst], -1, -1 }; // how far it stands out from its surroundings
                double most = 0.0;
                for (auto& p : pairSums)
                {
                    double here = 0.0;
                    for (int b = juce::jmax (first, worst - 1); b <= juce::jmin (last, worst + 1); ++b) here += heard == 0 ? p.before[b] : p.after[b];
                    if (left[heard][worst] < 0.0f) here = -here;
                    if (here > most) { most = here; issue.slotA = p.a; issue.slotB = p.b; }
                }
                d.issues[d.numIssues++] = issue;
            }
        }
    }

    // For an equal-loudness comparison with Bypass all: undo the level the corrections add.
    if (focus < 0 && ! bypass)
        matchGain = (float) juce::jlimit (0.25, 2.0, std::pow (10.0, -d.gainAll / 20.0));

    const juce::ScopedLock l (stateLock);
    checkData = d;
}

//==============================================================================
namespace
{
juce::String pack (const float* v, int n)
{
    juce::StringArray parts;
    for (int i = 0; i < n; ++i) parts.add (juce::String (v[i], 4));
    return parts.joinIntoString (" ");
}

void unpack (const juce::String& text, float* v, int n)
{
    const auto parts = juce::StringArray::fromTokens (text, " ", "");
    for (int i = 0; i < n; ++i) v[i] = i < parts.size() ? parts[i].getFloatValue() : 0.0f;
}

void saveResult (juce::ValueTree& t, const juce::String& k, const DelayResult& v)
{
    t.setProperty ("valid" + k, v.valid, nullptr);         t.setProperty ("delay" + k, v.delaySamples, nullptr);
    t.setProperty ("polarity" + k, v.polarity, nullptr);   t.setProperty ("confidence" + k, v.confidence, nullptr);
    t.setProperty ("frames" + k, v.frames, nullptr);       t.setProperty ("reliable" + k, v.reliable, nullptr);
    t.setProperty ("snr" + k, v.snr, nullptr);              t.setProperty ("coarse" + k, v.coarse, nullptr);
    juce::StringArray peaks;
    for (int p = 0; p < v.numPeaks; ++p) { peaks.add (juce::String (v.peaks[p].lag, 3)); peaks.add (juce::String (v.peaks[p].value, 4)); }
    t.setProperty ("peaks" + k, peaks.joinIntoString (" "), nullptr);
}

DelayResult loadResult (const juce::ValueTree& t, const juce::String& k, bool oldFormat)
{
    DelayResult v;
    v.valid = t.getProperty ("valid" + k, false);
    v.delaySamples = t.getProperty ("delay" + k, 0.0);
    v.polarity = (int) t.getProperty ("polarity" + k, 1) < 0 ? -1 : 1;
    v.confidence = t.getProperty ("confidence" + k, 0.0);
    v.frames = t.getProperty ("frames" + k, 0);
    v.reliable = t.getProperty ("reliable" + k, oldFormat && v.valid);
    v.snr = t.getProperty ("snr" + k, 0.0);
    v.coarse = t.getProperty ("coarse" + k, false);
    const auto peaks = juce::StringArray::fromTokens (t.getProperty ("peaks" + k).toString(), " ", "");
    for (int p = 0; p < kMaxPeaks && p * 2 + 1 < peaks.size(); ++p)
        v.peaks[v.numPeaks++] = { peaks[p * 2].getDoubleValue(), peaks[p * 2 + 1].getFloatValue() };
    if (v.valid && v.numPeaks == 0)
        v.peaks[v.numPeaks++] = { v.delaySamples, (float) v.polarity };
    return v;
}
}

juce::ValueTree Hub::saveInstance (int slot) const
{
    juce::ValueTree t ("ArrayLab");
    if (slot < 0) return t;
    const juce::ScopedLock l (stateLock);
    const auto& s = slots[(size_t) slot];
    const auto& m = s.state;

    juce::ValueTree mic ("Mic");
    mic.setProperty ("name", m.name, nullptr);        mic.setProperty ("hostNamed", m.hostNamed, nullptr);
    mic.setProperty ("role", (int) m.role, nullptr);  mic.setProperty ("group", m.group, nullptr);
    mic.setProperty ("pattern", (int) m.pattern, nullptr);
    mic.setProperty ("x", m.x, nullptr); mic.setProperty ("y", m.y, nullptr); mic.setProperty ("z", m.z, nullptr);
    mic.setProperty ("angle", m.angleDeg, nullptr);   mic.setProperty ("sourceDistance", m.sourceDistance, nullptr);
    mic.setProperty ("manualPosition", m.manualPosition, nullptr);
    mic.setProperty ("alignTo", (int) m.alignTo, nullptr);
    mic.setProperty ("strategy", (int) m.strategy, nullptr);
    mic.setProperty ("decision", 1, nullptr);
    mic.setProperty ("phaseRange", 1, nullptr);
    mic.setProperty ("delayOn", m.delayOn, nullptr);  mic.setProperty ("polarityOn", m.polarityOn, nullptr);
    mic.setProperty ("phaseOn", m.phaseOn, nullptr);  mic.setProperty ("offsetMs", m.offsetMs, nullptr);
    mic.setProperty ("phaseAmount", m.phaseAmount, nullptr); mic.setProperty ("phaseRotation", m.phaseRotationDeg, nullptr);
    mic.setProperty ("phaseLow", m.phaseLowHz, nullptr); mic.setProperty ("phaseHigh", m.phaseHighHz, nullptr);
    for (int r = 0; r < kNumRefs; ++r)
    {
        mic.setProperty ("peakLocked" + juce::String (r), m.peakLocked[r], nullptr);
        mic.setProperty ("peakLag" + juce::String (r), m.peakLag[r], nullptr);
    }
    mic.setProperty ("panOn", m.panOn, nullptr);      mic.setProperty ("panFollowsPlan", m.panFollowsPlan, nullptr);
    mic.setProperty ("pan", m.pan, nullptr);          mic.setProperty ("timeDifference", m.timeDifference, nullptr);
    mic.setProperty ("monoSource", m.monoSource, nullptr);
    mic.setProperty ("pairPanOn", m.pairPanOn, nullptr); mic.setProperty ("pairWidth", m.pairWidth, nullptr);
    mic.setProperty ("measureLocked", m.measureLocked, nullptr);
    mic.setProperty ("pairSpacing", m.pairSpacingCm, nullptr); mic.setProperty ("pairAngle", m.pairAngleDeg, nullptr);
    mic.setProperty ("colour", m.colour, nullptr);
    mic.setProperty ("enabled", m.enabled, nullptr); mic.setProperty ("flip", m.flip, nullptr);
    mic.setProperty ("rotationOn", m.rotationOn, nullptr);
    mic.setProperty ("manualDelay", m.manualDelay, nullptr); mic.setProperty ("manualDelayMs", m.manualDelayMs, nullptr);
    mic.setProperty ("manualDelayRMs", m.manualDelayRMs, nullptr);
    mic.setProperty ("mixFollowsBus", m.mixFollowsBus, nullptr);
    mic.setProperty ("balanceShare", m.balanceShare, nullptr); mic.setProperty ("clarityShare", m.clarityShare, nullptr);
    if (s.mix.valid)
    {
        const float v[4] = { (float) s.mix.g[0][0], (float) s.mix.g[0][1], (float) s.mix.g[1][0], (float) s.mix.g[1][1] };
        mic.setProperty ("mixGain", pack (v, 4), nullptr);
    }
    mic.setProperty ("phasePivot", m.phasePivotHz, nullptr); mic.setProperty ("phaseTrim", m.phaseTrimMs, nullptr);
    mic.setProperty ("mixLevel", m.mixLevelDb, nullptr);
    mic.setProperty ("uid", m.uid, nullptr);       mic.setProperty ("partner", m.partner, nullptr);
    t.addChild (mic, -1, nullptr);

    for (int i = 0; i < 3; ++i) // the settings snapshots A, B, C
        if (s.hasShot[i])
        {
            juce::ValueTree shot ("Shot");
            shot.setProperty ("index", i, nullptr);
            writeAlignment (shot, s.shots[i]);
            t.addChild (shot, -1, nullptr);
        }

    juce::ValueTree res ("Results");
    res.setProperty ("format", 2, nullptr);
    for (int r = 0; r < kNumRefs; ++r)
    {
        const auto k = juce::String (r);
        saveResult (res, k, s.results.vs[r]);
        saveResult (res, "Right" + k, s.results.vsRight[r]);
        const auto& c = s.results.curve[r];
        res.setProperty ("curveValid" + k, c.valid, nullptr);
        if (c.valid)
        {
            res.setProperty ("phase" + k, pack (c.phase, kFineBands), nullptr);
            res.setProperty ("trust" + k, pack (c.trust, kFineBands), nullptr);
        }
    }
    res.setProperty ("trim", pack (s.results.phaseTrim, kFineBands), nullptr);
    {
        const auto& b = s.results.best;
        const float values[25] = { b.valid ? 1.0f : 0.0f, (float) b.lag, (float) b.polarity, (float) b.asRecordedDb, (float) b.gainDb,
                                   (float) b.withRotationDb, (float) b.limitDb, (float) b.rotationDeg,
                                   (float) b.others, (float) b.othersAsRecordedDb, (float) b.othersDb,
                                   b.firstValid ? 1.0f : 0.0f, (float) b.firstLag, (float) b.firstGainDb,
                                   b.measured ? 1.0f : 0.0f, b.coarse ? 1.0f : 0.0f, b.attacksHeard ? 1.0f : 0.0f,
                                   (float) b.attacksLag, (float) b.attacksScore, (float) b.turnDeg, (float) b.turnPivotHz, (float) b.withTurnDb, (float) b.turnShift,
                                   b.onAttacks ? 1.0f : 0.0f, (float) b.flippedDb };
        res.setProperty ("best", pack (values, 25), nullptr);
        const float alts[18] = { (float) b.rippleDb, (float) b.asRecordedRippleDb, b.adviseStay ? 1.0f : 0.0f,
                                 b.stay.valid ? 1.0f : 0.0f, (float) b.stay.polarity, (float) b.stay.fullDb, (float) b.stay.rippleDb,
                                 (float) b.stay.turnDeg, (float) b.stay.turnPivotHz, (float) b.stay.withTurnDb,
                                 b.behind.valid ? 1.0f : 0.0f, (float) b.behind.lag, (float) b.behind.polarity, (float) b.behind.fullDb, (float) b.behind.rippleDb,
                                 (float) b.behind.turnDeg, (float) b.behind.turnPivotHz, (float) b.behind.withTurnDb };
        res.setProperty ("alts", pack (alts, 18), nullptr);
        res.setProperty ("repeats", pack (b.repeats, Clarity::numBands), nullptr);
        if (s.results.jointValid)
        {
            res.setProperty ("jointPhase", pack (s.results.jointPhase, kFineBands), nullptr);
            res.setProperty ("jointHeld", pack (s.results.jointHeld, kFineBands), nullptr);
            res.setProperty ("jointLag", s.results.jointLag, nullptr);
            res.setProperty ("jointPolarity", s.results.jointPolarity, nullptr);
        }
        if (s.results.sumValid)
        {
            res.setProperty ("sumTakeOut", pack (s.results.sumTakeOut, kFineBands), nullptr);
            res.setProperty ("sumLag", s.results.sumLag, nullptr);
            res.setProperty ("sumLagR", s.results.sumLagR, nullptr);
            res.setProperty ("balanceFull", pack (s.results.balanceDb, Clarity::numBands), nullptr);
        }
        if (s.results.sides.valid)
        {
            const float v[4] = { (float) s.results.sides.lag[0], (float) s.results.sides.lag[1], (float) s.results.sides.gainDb, (float) s.results.sides.togetherDb };
            res.setProperty ("sides", pack (v, 4), nullptr);
        }
        res.setProperty ("stabilityWindows", s.results.stabilityWindows, nullptr);
        {
            float v[15];
            for (int r = 0; r < 3; ++r)
            {
                const auto& c = s.results.clap[r];
                v[5 * r] = (float) c.count; v[5 * r + 1] = (float) c.lag; v[5 * r + 2] = (float) c.spread; v[5 * r + 3] = (float) c.polarity; v[5 * r + 4] = (float) c.quality;
            }
            if (s.results.clap[0].valid() || s.results.clap[1].valid() || s.results.clap[2].valid())
                res.setProperty ("claps", pack (v, 15), nullptr);
        }
        res.setProperty ("stabilitySpread", s.results.stabilitySpread, nullptr);
        for (int r = 0; r < kNumRefs; ++r)
        {
            float gains[kMaxPeaks] {};
            for (int p = 0; p < s.results.vs[r].numPeaks; ++p) gains[p] = s.results.vs[r].peaks[p].gainDb;
            res.setProperty ("peakGains" + juce::String (r), pack (gains, kMaxPeaks), nullptr);
        }
    }
    t.addChild (res, -1, nullptr);

    juce::ValueTree sc ("Scene");
    sc.setProperty ("stamp", scene.stamp, nullptr);   sc.setProperty ("numGroups", scene.numGroups, nullptr);
    sc.setProperty ("tempC", scene.tempC, nullptr);   sc.setProperty ("panLaw", scene.panLaw, nullptr);
    sc.setProperty ("precision", scene.precision, nullptr);
    sc.setProperty ("leadMs", scene.leadMs, nullptr); sc.setProperty ("snapshot", scene.snapshot, nullptr);
    sc.setProperty ("clarity", scene.clarity, nullptr);
    sc.setProperty ("balance", scene.balance, nullptr);
    sc.setProperty ("allowAdvance", scene.allowAdvance, nullptr);
    for (int i = 0; i < 3; ++i)
        if (const auto& shot = sceneShots[i]; shot.has)
        {
            const float v[3] = { (float) shot.leadMs, (float) shot.clarity, (float) shot.balance };
            sc.setProperty ("shot" + juce::String (i), pack (v, 3), nullptr);
        }
    for (int g = 0; g < kMaxGroups; ++g)
    {
        const auto& a = scene.arrays[g];
        juce::ValueTree gt ("Group");
        gt.setProperty ("name", scene.groupNames[g], nullptr);
        gt.setProperty ("type", (int) a.type, nullptr);   gt.setProperty ("pattern", (int) a.pattern, nullptr);
        gt.setProperty ("spacing", a.spacingCm, nullptr); gt.setProperty ("angle", a.angleDeg, nullptr);
        gt.setProperty ("forward", a.centreForwardCm, nullptr);
        gt.setProperty ("x", a.x, nullptr); gt.setProperty ("y", a.y, nullptr);
        gt.setProperty ("height", a.height, nullptr);     gt.setProperty ("rotation", a.rotationDeg, nullptr);
        sc.addChild (gt, -1, nullptr);
    }
    t.addChild (sc, -1, nullptr);
    return t;
}

void Hub::restoreInstance (int slot, const juce::ValueTree& t)
{
    if (slot < 0 || ! t.hasType ("ArrayLab")) return;
    const juce::ScopedLock l (stateLock);
    auto& s = slots[(size_t) slot];

    if (auto mic = t.getChildWithName ("Mic"); mic.isValid())
    {
        auto& m = s.state;
        m.name = mic.getProperty ("name", m.name).toString();
        m.hostNamed = mic.getProperty ("hostNamed", false);
        m.role = (Role) juce::jlimit (0, 7, (int) mic.getProperty ("role", 0));
        m.group = juce::jlimit (0, kMaxGroups - 1, (int) mic.getProperty ("group", 0));
        m.pattern = (Pattern) juce::jlimit (0, 5, (int) mic.getProperty ("pattern", 2));
        m.x = mic.getProperty ("x", m.x); m.y = mic.getProperty ("y", m.y); m.z = mic.getProperty ("z", m.z);
        m.angleDeg = mic.getProperty ("angle", m.angleDeg);
        m.sourceDistance = mic.getProperty ("sourceDistance", m.sourceDistance);
        m.manualPosition = mic.getProperty ("manualPosition", false);
        // Sessions saved before the reference could be chosen lined spots up on the L/R average.
        // Sessions saved before the choice was made on the sum itself move to it.
        m.alignTo = mic.hasProperty ("decision") ? (AlignTo) juce::jlimit (0, 7, (int) mic.getProperty ("alignTo", (int) AlignTo::best)) : AlignTo::best;
        // Sessions saved before there was a choice open on Automatic. They sound as they did (their
        // measurements hold no advice to leave a microphone alone) until they are analysed again.
        m.strategy = (Strategy) juce::jlimit (0, 3, (int) mic.getProperty ("strategy", (int) Strategy::automatic));
        m.delayOn = mic.getProperty ("delayOn", true);   m.polarityOn = mic.getProperty ("polarityOn", true);
        m.phaseOn = mic.getProperty ("phaseOn", false);  m.offsetMs = mic.getProperty ("offsetMs", 0.0);
        m.phaseAmount = mic.getProperty ("phaseAmount", 1.0); m.phaseRotationDeg = mic.getProperty ("phaseRotation", 0.0);
        m.phaseLowHz = mic.getProperty ("phaseLow", 20.0); m.phaseHighHz = mic.getProperty ("phaseHigh", 4000.0);
        // Up to 2 kHz was the range of earlier versions, when next to nothing was done above it anyway.
        if (! mic.hasProperty ("phaseRange") && std::abs (m.phaseHighHz - 2000.0) < 0.5) m.phaseHighHz = 4000.0;
        for (int r = 0; r < kNumRefs; ++r)
        {
            m.peakLocked[r] = mic.getProperty ("peakLocked" + juce::String (r), false);
            m.peakLag[r] = mic.getProperty ("peakLag" + juce::String (r), 0.0);
        }
        m.panOn = mic.getProperty ("panOn", true);
        m.panFollowsPlan = mic.getProperty ("panFollowsPlan", true);
        m.pan = mic.getProperty ("pan", 0.0);
        m.timeDifference = mic.getProperty ("timeDifference", (double) mic.getProperty ("timePan", 0.0) > 0.5);
        m.monoSource = mic.getProperty ("monoSource", false);
        m.pairPanOn = mic.getProperty ("pairPanOn", false); m.pairWidth = mic.getProperty ("pairWidth", 1.0);
        m.measureLocked = mic.getProperty ("measureLocked", false);
        m.pairSpacingCm = mic.getProperty ("pairSpacing", 17.0); m.pairAngleDeg = mic.getProperty ("pairAngle", 110.0);
        m.colour = juce::jlimit (-1, 9, (int) mic.getProperty ("colour", -1));
        m.enabled = mic.getProperty ("enabled", true); m.flip = mic.getProperty ("flip", false);
        m.rotationOn = mic.getProperty ("rotationOn", true);
        m.manualDelay = mic.getProperty ("manualDelay", false); m.manualDelayMs = mic.getProperty ("manualDelayMs", 0.0);
        m.manualDelayRMs = mic.getProperty ("manualDelayRMs", m.manualDelayMs);
        m.mixFollowsBus = mic.getProperty ("mixFollowsBus", true);
        m.balanceShare = juce::jlimit (0.0, 1.0, (double) mic.getProperty ("balanceShare", 1.0));
        m.clarityShare = juce::jlimit (0.0, 1.0, (double) mic.getProperty ("clarityShare", 1.0));
        s.mix = {};
        if (mic.hasProperty ("mixGain"))
        {
            float v[4];
            unpack (mic.getProperty ("mixGain").toString(), v, 4);
            s.mix = { true, { { v[0], v[1] }, { v[2], v[3] } } };
        }
        m.phasePivotHz = mic.getProperty ("phasePivot", 250.0); m.phaseTrimMs = mic.getProperty ("phaseTrim", 0.0);
        m.mixLevelDb = mic.getProperty ("mixLevel", 0.0);

        // Identity and link. A duplicated track arrives with a uid already in use: it keeps its
        // fresh one and starts unlinked.
        const juce::int64 savedUid = mic.getProperty ("uid", 0);
        bool taken = savedUid == 0;
        for (int i = 0; i < maxSlots; ++i)
            taken |= i != slot && slots[(size_t) i].active.load() && slots[(size_t) i].state.uid == savedUid;
        if (! taken)
        {
            m.uid = savedUid;
            m.partner = mic.getProperty ("partner", 0);
        }
    }

    for (auto& h : s.hasShot) h = false;
    for (const auto& child : t)
        if (child.hasType ("Shot"))
        {
            const int i = juce::jlimit (0, 2, (int) child.getProperty ("index", 0));
            s.shots[i] = s.state;
            readAlignment (child, s.shots[i]);
            s.hasShot[i] = true;
        }

    if (auto res = t.getChildWithName ("Results"); res.isValid())
    {
        MicResults r;
        const bool old = (int) res.getProperty ("format", 1) < 2;
        for (int i = 0; i < (old ? 3 : kNumRefs); ++i)
        {
            const auto k = juce::String (i);
            r.vs[i] = loadResult (res, k, old);
            if (old)
            {
                r.vsRight[i].valid = r.vsRight[i].reliable = res.getProperty ("validRight" + k, false);
                r.vsRight[i].delaySamples = res.getProperty ("delayRight" + k, 0.0);
                r.vsRight[i].confidence = res.getProperty ("confidenceRight" + k, 0.0);
                continue; // phase curves of earlier versions were coarser: a new analysis brings them back
            }
            r.vsRight[i] = loadResult (res, "Right" + k, false);
            r.curve[i].valid = res.getProperty ("curveValid" + k, false);
            if (r.curve[i].valid)
            {
                unpack (res.getProperty ("phase" + k).toString(), r.curve[i].phase, kFineBands);
                unpack (res.getProperty ("trust" + k).toString(), r.curve[i].trust, kFineBands);
                r.zones[i] = zoneDelays (r.curve[i]);
            }
        }
        if (! old)
            unpack (res.getProperty ("trim").toString(), r.phaseTrim, kFineBands);
        if (res.hasProperty ("sides"))
        {
            float v[4];
            unpack (res.getProperty ("sides").toString(), v, 4);
            r.sides = { true, { v[0], v[1] }, v[2], v[3] };
        }
        r.stabilityWindows = res.getProperty ("stabilityWindows", 0);
        if (res.hasProperty ("claps"))
        {
            float v[15];
            unpack (res.getProperty ("claps").toString(), v, 15);
            for (int c = 0; c < 3; ++c)
                r.clap[c] = { (int) std::lround (v[5 * c]), v[5 * c + 1], v[5 * c + 2], v[5 * c + 3] < 0.0f ? -1 : 1, v[5 * c + 4] };
        }
        r.stabilitySpread = res.getProperty ("stabilitySpread", 0.0);
        if (res.hasProperty ("best"))
        {
            float v[25];
            const auto stored = res.getProperty ("best").toString();
            unpack (stored, v, 25);
            v[20] = v[20] > 0.0f ? v[20] : 250.0f;
            r.best.others = (int) v[8]; r.best.othersAsRecordedDb = v[9]; r.best.othersDb = v[10];
            r.best.firstValid = v[11] > 0.5f; r.best.firstLag = v[12]; r.best.firstGainDb = v[13];
            r.best.valid = v[0] > 0.5f; r.best.lag = v[1]; r.best.polarity = v[2] < 0.0f ? -1 : 1;
            r.best.asRecordedDb = v[3]; r.best.gainDb = v[4]; r.best.withRotationDb = v[5]; r.best.limitDb = v[6]; r.best.rotationDeg = v[7];
            r.best.measured = v[14] > 0.5f; r.best.coarse = v[15] > 0.5f; r.best.attacksHeard = v[16] > 0.5f;
            r.best.attacksLag = v[17]; r.best.attacksScore = v[18];
            r.best.turnDeg = v[19]; r.best.turnPivotHz = v[20]; r.best.withTurnDb = v[21]; r.best.turnShift = v[22];
            r.best.onAttacks = v[23] > 0.5f; r.best.flippedDb = v[24];
            unpack (res.getProperty ("repeats").toString(), r.best.repeats, Clarity::numBands);
            // Sessions of earlier versions had five registers, from 125 Hz up: the lowest stood for the bottom too.
            if (juce::StringArray::fromTokens (res.getProperty ("repeats").toString(), " ", "").size() == Clarity::numBands - 1)
            {
                for (int c = Clarity::numBands - 1; c > 0; --c) r.best.repeats[c] = r.best.repeats[c - 1];
                r.best.repeats[0] = r.best.repeats[1];
            }
            if (res.hasProperty ("jointPhase"))
            {
                r.jointValid = true;
                unpack (res.getProperty ("jointPhase").toString(), r.jointPhase, kFineBands);
                unpack (res.getProperty ("jointHeld").toString(), r.jointHeld, kFineBands);
                r.jointLag = res.getProperty ("jointLag", 0.0);
                r.jointPolarity = (int) res.getProperty ("jointPolarity", 1) < 0 ? -1 : 1;
            }
            if (res.hasProperty ("sumTakeOut"))
            {
                r.sumValid = true;
                unpack (res.getProperty ("sumTakeOut").toString(), r.sumTakeOut, kFineBands);
                r.sumLag = res.getProperty ("sumLag", 0.0);
                r.sumLagR = res.getProperty ("sumLagR", r.sumLag);
                if (res.hasProperty ("balanceFull"))
                    unpack (res.getProperty ("balanceFull").toString(), r.balanceDb, Clarity::numBands);
                else
                {
                    // Version 1.5 and 1.6 kept the cuts as dosed by the session's Balance: brought back to full strength.
                    unpack (res.getProperty ("balance").toString(), r.balanceDb, Clarity::numBands);
                    const double dose = t.getChildWithName ("Scene").getProperty ("balance", 1.0);
                    if (dose > 0.02) for (auto& db : r.balanceDb) db = (float) juce::jmax (-Clarity::mostDb, db / dose);
                }
            }
            if (res.hasProperty ("alts"))
            {
                float w[18];
                unpack (res.getProperty ("alts").toString(), w, 18);
                r.best.rippleDb = w[0]; r.best.asRecordedRippleDb = w[1]; r.best.adviseStay = w[2] > 0.5f;
                r.best.stay = { w[3] > 0.5f, 0.0, w[4] < 0.0f ? -1 : 1, w[5], w[6], w[7], w[8] > 0.0f ? w[8] : 250.0, w[9] };
                r.best.behind = { w[10] > 0.5f, w[11], w[12] < 0.0f ? -1 : 1, w[13], w[14], w[15], w[16] > 0.0f ? w[16] : 250.0, w[17] };
            }
            // Sessions of earlier versions lined a microphone up only when it was worth it and its
            // delay held through the passage: they keep sounding as they did until analysed again.
            if (juce::StringArray::fromTokens (stored, " ", "").size() < 15)
                r.best.measured = r.best.worthwhile() && (r.stabilityWindows < 3 || lastRate <= 0.0
                                                          || 1000.0 * r.stabilitySpread / juce::jmax (1.0, s.sampleRate.load()) <= Benefit::steadyMs);
            for (int i = 0; i < kNumRefs; ++i)
            {
                float gains[kMaxPeaks];
                unpack (res.getProperty ("peakGains" + juce::String (i)).toString(), gains, kMaxPeaks);
                for (int p = 0; p < r.vs[i].numPeaks; ++p) r.vs[i].peaks[p].gainDb = gains[p];
            }
        }
        s.results = r;
    }

    // Every instance carries a copy of the scene; the most recently edited one wins.
    if (auto sc = t.getChildWithName ("Scene"); sc.isValid() && (juce::int64) sc.getProperty ("stamp", 0) > scene.stamp)
    {
        scene.stamp = sc.getProperty ("stamp", 0);
        scene.numGroups = juce::jlimit (1, kMaxGroups, (int) sc.getProperty ("numGroups", 1));
        scene.tempC = sc.getProperty ("tempC", 20.0);
        scene.panLaw = juce::jlimit (0, 2, (int) sc.getProperty ("panLaw", 0));
        scene.precision = juce::jlimit (0, 1, (int) sc.getProperty ("precision", 0));
        precisionMode = scene.precision;
        scene.leadMs = sc.getProperty ("leadMs", 0.0);
        scene.clarity = juce::jlimit (0.0, 1.0, (double) sc.getProperty ("clarity", 0.0));
        scene.balance = juce::jlimit (0.0, 1.0, (double) sc.getProperty ("balance", 1.0));
        scene.allowAdvance = sc.getProperty ("allowAdvance", true);
        for (int i = 0; i < 3; ++i)
            if (const auto k = "shot" + juce::String (i); sc.hasProperty (k))
            {
                float v[3];
                unpack (sc.getProperty (k).toString(), v, 3);
                sceneShots[i] = { true, v[0], juce::jlimit (0.0, 1.0, (double) v[1]), juce::jlimit (0.0, 1.0, (double) v[2]) };
            }
        scene.snapshot = juce::jlimit (0, 2, (int) sc.getProperty ("snapshot", 0));
        activeSnapshot = scene.snapshot;
        for (int g = 0; g < kMaxGroups && g < sc.getNumChildren(); ++g)
        {
            const auto gt = sc.getChild (g);
            auto& a = scene.arrays[g];
            scene.groupNames[g] = gt.getProperty ("name", scene.groupNames[g]).toString();
            a.type = (ArrayType) juce::jlimit (0, 6, (int) gt.getProperty ("type", 1));
            a.pattern = (Pattern) juce::jlimit (0, 5, (int) gt.getProperty ("pattern", 2));
            a.spacingCm = gt.getProperty ("spacing", a.spacingCm); a.angleDeg = gt.getProperty ("angle", a.angleDeg);
            a.centreForwardCm = gt.getProperty ("forward", 0.0);
            a.x = gt.getProperty ("x", 0.0); a.y = gt.getProperty ("y", 0.0);
            a.height = gt.getProperty ("height", 3.0); a.rotationDeg = gt.getProperty ("rotation", 0.0);
        }
    }
    recomputeAll();
    ++changes;
}
}
