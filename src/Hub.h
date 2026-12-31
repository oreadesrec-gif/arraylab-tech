#pragma once
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include "DelayEstimator.h"
#include "Onset.h"
#include "PhaseTurn.h"
#include "Clarity.h"
#include "PhaseSync.h"
#include "SumModel.h"
#include "Clap.h"
#include "MixLearner.h"
#include "Scene.h"
#include <array>
#include <atomic>
#include <functional>
#include <memory>

namespace arraylab
{
/** Everything the user sets for one microphone. */
struct MicState
{
    juce::String name;
    bool hostNamed = false;
    Role role = Role::spot;
    int group = 0;
    Pattern pattern = Pattern::cardioid;
    double x = 0.0, y = 2.0, z = 1.5;   // metres; y is "forward" from the main array
    double angleDeg = 180.0;            // where the mic points, clockwise from forward
    double sourceDistance = 0.5;        // spot: distance from the mic to its instrument
    bool manualPosition = false;        // true once the user has dragged or typed a position

    // Alignment.
    bool enabled = true;                // the strip's own on/off: off, the microphone is left as recorded
    bool flip = false;                  // polarity turned over by hand, on top of what the analysis decides
    double mixLevelDb = 0.0;            // this microphone's level in the mix against the main array, as told by hand
    bool mixFollowsBus = true;          // ...or as an instance on the mix bus hears it, when there is one
    double balanceShare = 1.0, clarityShare = 1.0; // 0..1: this microphone's own dose of the session's Balance and Clarity
    AlignTo alignTo = AlignTo::best;
    Strategy strategy = Strategy::automatic;
    bool delayOn = true, polarityOn = true, phaseOn = false;
    double offsetMs = 0.0;              // added after alignment (sessions of earlier versions; no longer offered)
    bool manualDelay = false;           // the delay is set by hand: the analysis no longer decides it
    double manualDelayMs = 0.0;         // that delay; negative moves the microphone earlier than recorded
    double manualDelayRMs = 0.0;        // the same for the right side, when left and right have each their own
    double phaseAmount = 1.0;           // 0..1: how much of the measured phase is taken out
    double phaseLowHz = 20.0, phaseHighHz = 4000.0; // higher up, phase between distant mics is rarely stable
    double phaseRotationDeg = 0.0;      // phase turn, to the degree, read at phasePivotHz
    double phasePivotHz = 250.0;        // where the turn is exact; it eases off below and grows above, as an analogue phase stage does
    double phaseTrimMs = 0.0;           // the touch of delay the measured turn was found with; goes in and out with it
    bool rotationOn = true;             // its own bypass: off, the value is kept but not applied
    bool peakLocked[kNumRefs] {};       // the user picked a delay by hand for this reference
    double peakLag[kNumRefs] {};

    // Pan: an ordinary panner for a mono source on a stereo output.
    bool panOn = true;
    bool panFollowsPlan = true;         // the pan is where the main pair hears this spot on the plan
    double pan = 0.0;                   // -1 left .. +1 right, used when not following the plan
    bool timeDifference = false;        // left and right each with their own delay: left arrives with main L, right with main R
    bool monoSource = false;            // stereo track carrying a mono mic on its left channel

    // A stereo pair is left untouched unless asked: then `pan` moves it and the width narrows it.
    bool pairPanOn = false;
    double pairWidth = 1.0;             // 1 = left capsule fully left, right capsule fully right

    bool measureLocked = false;         // Analyze and Reset analysis leave this microphone's results alone

    // A spot on a stereo track is a pair: its two capsules sit either side of x/y, aimed around angleDeg.
    double pairSpacingCm = 17.0, pairAngleDeg = 110.0;

    int colour = -1;                    // index in the palette, or -1 to follow the group's colour

    // Two mono tracks that are the two microphones of one pair are linked: they then share
    // one delay, one polarity and one phase correction, so the pair's own image is untouched.
    juce::int64 uid = 0;                // identifies this microphone across sessions
    juce::int64 partner = 0;            // uid of the other microphone of the pair, or 0
};

/** The delay that makes this microphone's sum with the main array fullest, and what it is worth.
    All figures are the predicted gain of that sum, in dB (see DelayEstimator::sumGain). */
struct Benefit
{
    bool valid = false;
    double lag = 0.0;               // delay found best (this mic against the main array, in samples)
    int polarity = 1;
    double asRecordedDb = 0.0;      // untouched
    double gainDb = 0.0;            // delay and polarity
    double withRotationDb = 0.0;    // plus one phase rotation
    double limitDb = 0.0;           // if every band's phase were set perfectly
    double rotationDeg = 0.0;       // that rotation

    // The same yardstick against the other microphones of the group: how full this one's sum
    // with each of them is, on average, untouched and with every microphone at its chosen delay.
    int others = 0;
    double othersAsRecordedDb = 0.0, othersDb = 0.0;

    // The earliest arrival at the main array that still counts, when a later one is stronger.
    bool firstValid = false;
    double firstLag = 0.0, firstGainDb = 0.0;

    // Is there an arrival to line up on at all? Told by the note attacks, or by a waveform match
    // that stands clear. A microphone with one is always lined up; what it gains is information.
    bool measured = false;
    bool onAttacks = false;         // the delay is where the note attacks arrive, to within a few tenths of a millisecond
    bool coarse = false;            // ...and exactly there: the waveform shows no peak of its own at that moment
    double flippedDb = 0.0;         // the sum at that delay with the polarity turned over
    float repeats[Clarity::numBands] {}; // how much of this microphone, in each register, is the main array's own sound over again (0..1)
    bool attacksHeard = false;      // the note attacks were found at the main array...
    double attacksLag = 0.0, attacksScore = 0.0; // ...there (samples), this far above chance

    // Fullness is not all: how far the sum swings between piling up and cancelling from one part
    // of the spectrum to the next (see SumQuality). As recorded, and at the delay retained.
    double rippleDb = 0.0, asRecordedRippleDb = 0.0;

    /** The other ways to treat this microphone, kept so that a change of strategy needs no new analysis. */
    struct Alt
    {
        bool valid = false;
        double lag = 0.0;
        int polarity = 1;
        double fullDb = 0.0, rippleDb = 0.0;
        double turnDeg = 0.0, turnPivotHz = 250.0, withTurnDb = 0.0; // the phase stage that would add most there
    };
    Alt stay;       // where it was recorded: no delay, the polarity that suits
    Alt behind;     // a few milliseconds after its arrival at the main array
    bool adviseStay = false; // left to itself the analysis would not delay it: the sum is clearly the poorer for it

    /** Lining up is what the arrival calls for: leaving a microphone where it was recorded has to
        be this much better (full and even together) before the analysis prefers it. */
    static constexpr double stayMarginDb = 0.5;
    /** At a delay that is not in question, a polarity is judged on a smaller difference. */
    static constexpr double fixedPolarityMarginDb = 0.3;

    // The phase stage that would add most, found together with the touch of delay that suits it:
    // so many degrees at such a frequency, the delay moved by so many samples.
    double turnDeg = 0.0, turnPivotHz = 250.0, turnShift = 0.0, withTurnDb = 0.0;

    /** Under this, lining the microphone up is not worth touching it. */
    static constexpr double worthwhileDb = 0.3;
    /** Turning a microphone's polarity over needs clear evidence: this much better than leaving it. */
    static constexpr double polarityMarginDb = 1.0;
    /** A delay that wanders more than this through the passage (ms) is not one delay. */
    static constexpr double steadyMs = 0.5;
    /** What lining up changes in all: with the main array, and with the other microphones. */
    double improvementDb() const noexcept { return gainDb - asRecordedDb + (others > 0 ? othersDb - othersAsRecordedDb : 0.0); }
    bool worthwhile() const noexcept { return valid && improvementDb() >= worthwhileDb; }
};

/** One delay a microphone could be given, and the gain of its sum with the main array there. */
struct Candidate
{
    double lag = 0.0;
    int polarity = 1;
    double gainDb = 0.0;
    bool coarse = false;     // where the attacks arrive, for want of a waveform peak there
    bool pinned = false;     // within reach of an arrival of the attacks
    double bonusDb = 0.0;    // a little in favour of the arrival the evidence points to most, and of a real peak
    double rippleDb = 0.0;   // how uneven that sum is (see SumQuality)
    int kind = 0;            // 0: lined up, 1: where it was recorded, 2: behind the main array, 3: set by hand or switched off
    double score() const noexcept { return gainDb - rippleDb + bonusDb; }
};

/** What the analysis measured for one microphone, against main L, C, R and their sum. */
struct MicResults
{
    Benefit best;
    DelayResult vs[kNumRefs];
    DelayResult vsRight[kNumRefs];      // second channel of a stereo spot
    ArrivalResult attacks[3];           // where the note attacks arrive at main L, C and R
    static constexpr int maxOptions = 8;
    int numOptions = 0;                 // the delays that were weighed, best first (for the report)
    Candidate options[maxOptions];
    PhaseCurve curve[kNumRefs];
    ZoneDelays zones[kNumRefs];
    float phaseTrim[kFineBands] {};     // extra phase found by refining against the whole sum
    // The phase by frequency worked out for the group as a whole: what to turn this microphone by
    // in each band so that all of them together add up fullest (see synchronisePhase), how firmly
    // that is held, and the delay and polarity it stands against.
    bool jointValid = false;
    float jointPhase[kFineBands] {}, jointHeld[kFineBands] {};
    double jointLag = 0.0;
    int jointPolarity = 1;
    // The same question put to the sum as a whole (see SumModel): the phase to take out of this
    // microphone in each band so that everything that reaches the mix adds up fullest while a
    // click stays a click; the delay it was worked out for; and the cuts, register by register,
    // that give the sum back the balance it had as recorded.
    bool sumValid = false;
    float sumTakeOut[kFineBands] {};
    double sumLag = 0.0, sumLagR = 0.0;
    // Phase by frequency as it would be, or is, once switched on: the turn per band, and what it
    // brings to the sum. Known as soon as the analysis is stopped, whether it is in use or not.
    bool phaseKnown = false;
    float phaseTurns[kFineBands] {};
    double phaseGainDb = 0.0;
    float balanceDb[Clarity::numBands] {}; // at full strength: the session's Balance and the microphone's own share come on top

    /** Left and right each on their own main microphone: where the left side is to arrive with
        main L and the right side with main R, as one decision. A stereo spot sends each capsule
        to its own side; a mono spot goes to both, by two paths. Lags in samples, like a delay's. */
    struct Sides
    {
        bool valid = false;
        double lag[2] {};
        double gainDb = 0.0, togetherDb = 0.0; // the sum with the two main microphones, full and even: each side on its own delay, against one delay for both
    } sides;
    // Hand claps, analysed apart from the music and kept beside it: what they say of this
    // microphone against main L, C and R (a stereo spot as one block, like its delay).
    ClapMeasure clap[3];
    int stabilityWindows = 0;           // the delay re-measured on successive stretches of music...
    double stabilitySpread = 0.0;       // ...and how much it moved between them, in samples

    bool any() const noexcept { for (auto& v : vs) if (v.valid) return true; return false; }
};

/** A measurement as it will be used: the user's own peak if they picked one,
    and a stereo spot moved as one block (mean of its two capsules). */
struct Effective
{
    bool valid = false, reliable = false, locked = false;
    double delaySamples = 0.0;
    int polarity = 1;
    double confidence = 0.0;
    double shift = 0.0;                 // how far a picked peak sits from the automatic one
};

Effective effectiveResult (const MicResults&, const MicState&, int ref, bool stereoPair);

/** The reference a microphone is lined up with (index into L, C, R, sum), or -1. */
int alignmentRef (const Effective* e, AlignTo);

/** What is actually applied to the audio, for display. */
struct MicApplied
{
    bool isReference = false;
    bool linedUp = false;               // a delay or polarity from the analysis is really in use
    bool manual = false;                // the delay in use was set by hand
    Strategy inUse = Strategy::align;   // what is done with it (never "automatic": what the analysis chose instead)
    bool advised = false;               // ...and whether that was the analysis's own choice
    double useDb = 0.0, useRippleDb = 0.0; // the sum with the main array as it is treated: how full, how uneven
    float clarityDb[Clarity::numBands] {}; // what Clarity takes off it, register by register (dB, zero or below)
    bool hasAuto = false;               // the analysis has a delay to offer...
    double autoDelayMs = 0.0;           // ...this one
    bool split = false;                 // left and right have each their own delay...
    double autoSideMs[2] {};            // ...and these are the analysis's
    int ref = -1;                       // reference in use
    double delayLms = 0.0, delayRms = 0.0;
    float gainL = 1.0f, gainR = 1.0f;
    float crossLR = 0.0f, crossRL = 0.0f; // stereo pair: left capsule into the right bus, and the reverse
    bool panActive = false;
    int polarity = 1;
    int phaseTaps = 0;
    double pan = 0.0, suggestedPan = 0.0;
    bool hasSuggestedRotation = false;  // the phase turn that would add most to the sum...
    double suggestedRotationDeg = 0.0, suggestedPivotHz = 250.0; // ...so many degrees at such a frequency...
    double suggestedTrimMs = 0.0;       // ...with the delay moved by this much
    bool turnActive = false;            // the phase stage is in the signal path
    float correction[kFineBands] {};    // phase taken out per band
    juce::String note;
};

struct MicInfo
{
    int index = -1;
    int partnerIndex = -1;              // slot of the linked microphone, if any
    MicState state;
    MicResults results;
    MicApplied applied;
    double sampleRate = 0.0;
    int blockSize = 0, numIn = 0, numOut = 0;
    bool hasPlayhead = false, playing = false;
    // Its level in the mix against the main array: the one reckoned with, whether it came from the
    // mix bus, and what the bus says now.
    double levelDb = 0.0, levelNowDb = 0.0;
    bool levelFromBus = false, levelHeardNow = false;
    double panInMix = 0.0;              // -1 left .. +1 right, from the bus

    /** Left and right can each have a delay: the plugin leaves in stereo, or two linked mono tracks make the pair. */
    bool canSplit() const noexcept      { return isMic (state.role) && (numOut == 2 || partnerIndex >= 0); }
    bool isStereoPair() const noexcept { return numIn == 2 && ! state.monoSource && isMic (state.role); }
    /** Anything that leaves the plugin in stereo can be panned by it. */
    bool canPan() const noexcept       { return numOut == 2 && isMic (state.role); }
    bool panIsOn() const noexcept      { return canPan() && (isStereoPair() ? state.pairPanOn : state.panOn); }
};

/** The claps to set beside what the music gave: against the main microphone the delay in use
    leans on, or failing that the one where the claps showed best. Null when there are none. */
inline const ClapMeasure* clapBeside (const MicInfo& m) noexcept
{
    if (m.applied.ref >= 0 && m.applied.ref < 3 && m.results.clap[m.applied.ref].valid())
        return &m.results.clap[m.applied.ref];
    const ClapMeasure* best = nullptr;
    for (auto& c : m.results.clap)
        if (c.valid() && (best == nullptr || c.quality > best->quality)) best = &c;
    return best;
}

/** How the microphones add up, with and without the corrections. Levels are those
    reaching the plugins (before the mixer's faders). */
struct CheckData
{
    static constexpr int numBands = 64;
    static constexpr double low = 30.0, high = 18000.0;
    bool valid = false;
    float before[numBands] {}, after[numBands] {};   // dB, power of the left and right buses together
    double gainAll = 0.0, gainLow = 0.0, gainMid = 0.0, gainHigh = 0.0; // after minus before, dB
    bool hasCorrelation = false;                     // only when one microphone is in focus
    double correlationBefore = 0.0, correlationAfter = 0.0;
    int refinePass = 0, refinePasses = 0;            // progress of "refine on the sum"
    bool refined = false;                            // some microphone carries a refinement

    // How the microphones add up: the sum against its parts taken one by one, by frequency.
    // 0 dB: they add like strangers. Above: they pile up. Below: they cancel. Up to `addTop`.
    static constexpr double addTop = 8000.0;
    bool hasAdd = false;
    float addBefore[numBands] {}, addAfter[numBands] {};
    double evenBefore = 0.0, evenAfter = 0.0;        // the bumps and dips of those curves, in dB (80 Hz to 8 kHz)
    static constexpr int maxIssues = 4;
    struct Issue { double hz = 0.0, db = 0.0; int slotA = -1, slotB = -1; }; // db: how far it stands out from its surroundings
    // The stereo image: how alike left and right are in each band (1: the same, 0: nothing in
    // common, below: against each other), and which side is louder (dB, above zero: the right).
    bool hasImage = false;
    float likeBefore[numBands] {}, likeAfter[numBands] {}, leanBefore[numBands] {}, leanAfter[numBands] {};
    double widthBefore = 0.0, widthAfter = 0.0;      // sides against middle, dB, 200 Hz to 8 kHz each octave counting the same
    double sideBefore = 0.0, sideAfter = 0.0;        // right against left, dB, likewise
    int numIssues = 0;                               // the worst of them in the sum as it is heard now...
    Issue issues[maxIssues];                         // ...and the two microphones that make each
};

/** The correlation behind one measurement, for the Detail view. */
struct MicDetail
{
    bool available = false;
    int slot = -1, ref = 0;
    CorrelationCurve curve;
};

/** Session-wide settings shared by every instance. */
struct Scene
{
    ArraySettings arrays[kMaxGroups];
    juce::String groupNames[kMaxGroups];
    int numGroups = 1;
    double tempC = 20.0;
    int panLaw = 0;     // 0: -3 dB, 1: -4.5 dB, 2: -6 dB
    int precision = 0;  // 0: live, no latency. 1: full-resolution phase, latency reported to the host
    double leadMs = 0.0; // every lined-up microphone arrives this long after the main array
    double clarity = 0.0; // 0..1: how far each microphone is lightened where it repeats the main array
    double balance = 1.0; // 0..1: lined up, microphones pile up where they are alike; how much of that excess is taken back off
    bool allowAdvance = true; // a mic that arrives after the main array is lined up by delaying every other track
    int snapshot = 0;    // which of the three settings snapshots (A, B, C) is in use
    juce::int64 stamp = 0;
};

/** Process-wide meeting point for every plugin instance.

    Pyramix has no side-chain, so instances cannot exchange audio through the
    mixer. Instead each instance writes its input into a ring buffer addressed
    by the host timeline position. When the user asks for an analysis, a
    background thread compares every microphone against the main microphones
    of its group; the result is kept until it is reset. */
class Hub : private juce::Thread
{
public:
    static constexpr int maxSlots = 128;

    /** Read by the audio thread of each instance. */
    struct Live
    {
        std::atomic<float> delayL { 0.0f }, delayR { 0.0f }; // samples, fractional, session latency included
        std::atomic<float> gainL { 1.0f }, gainR { 1.0f };   // polarity included
        std::atomic<float> bypassGainL { 1.0f }, bypassGainR { 1.0f };
        std::atomic<float> crossLR { 0.0f }, crossRL { 0.0f }; // stereo pair being panned: left into right, right into left
        std::atomic<int> bypassDelay { 0 };                  // the session latency alone
        std::atomic<bool> phaseOn { false }, fromMono { false }, isMain { false }, isBus { false };
        std::atomic<float> turnDeg { 0.0f }, turnPivotHz { 250.0f };       // the phase stage: off at 0 degrees
        std::atomic<float> clarityDb[Clarity::numBands] {};                 // Clarity: cuts by register
    };

    using FirSink = std::function<void (const std::vector<float>&)>;

    Hub();
    ~Hub() override;

    int  registerInstance();
    void unregisterInstance (int slot);
    void setFirSink (int slot, FirSink);

    // Not real-time: call from prepareToPlay.
    void prepare (int slot, double sampleRate, int blockSize, int numIn, int numOut);

    // Real-time safe: call from processBlock.
    void push (int slot, const float* ch0, const float* ch1, int numSamples,
               bool hasPlayhead, bool playing, juce::int64 timelinePos) noexcept;
    /** What leaves the plugin, kept only while an instance listens on the mix bus. */
    void pushOutput (int slot, const float* ch0, const float* ch1, int numSamples, juce::int64 timelinePos) noexcept;
    const Live& live (int slot) const noexcept        { return slots[(size_t) slot].live; }
    bool bypassed() const noexcept                    { return bypassAll.load(); }
    float outputTrim() const noexcept                 { return (matchOn.load() || blindOn.load()) && ! bypassAll.load() ? (modelMatch.load() > 0.0f ? modelMatch.load() : matchGain.load()) : 1.0f; }
    /** 1, or 0 for the moment it takes to change what is heard in a blind test. */
    float blindGain() const noexcept                  { return blindDip.load() ? 0.0f : 1.0f; }

    /** Latency every instance reports to the host in a given precision mode. */
    static int latencyFor (int precision, double sampleRate);
    int precision() const noexcept                    { return precisionMode.load(); }
    /** Delay added to every track so that microphones arriving after the main array can be lined up (ms). */
    double sessionShiftMs() const noexcept            { return sessionShift.load(); }

    // Editing (message thread).
    MicState getMic (int slot) const;
    void setMic (int slot, const MicState&);
    void setHostName (int slot, const juce::String&);
    Scene getScene() const;
    void setScene (const Scene&);
    void setBypassed (bool b)                         { bypassAll = b; ++changes; }
    void setMatchLevel (bool b)                       { matchOn = b; ++changes; }
    void setAllLocked (bool locked);

    /** Solo in context: only this microphone and the main arrays are heard (-1: everything). */
    void setSolo (int slot)                           { soloSlot = slot; ++changes; }
    int solo() const noexcept                         { return soloSlot.load(); }

    /** Three complete sets of alignment settings (A, B, C) to compare. */
    void recallSnapshot (int index);
    int activeShot() const noexcept                   { return activeSnapshot.load(); }
    /** Links two microphones as the two halves of a pair; other < 0 unlinks. */
    void linkMics (int slot, int other);
    bool matchLevel() const noexcept                  { return matchOn.load(); }
    juce::Array<MicInfo> snapshot() const;
    int changeCount() const noexcept                  { return changes.load(); }

    // Analysis.
    void startAnalysis();
    void stopAnalysis();
    void resetAnalysis();

    /** Claps, apart from the music: play the part of the take where someone clapped at each
        instrument's place. Each clap heard by the main array is looked for in every microphone;
        what is found is kept beside the analysis of the music, and changes nothing by itself. */
    void startClaps();
    void stopClaps();
    bool isClapping() const noexcept                  { return clapping.load(); }
    int clapsHeard() const noexcept                   { return clapCount.load(); }
    bool isAnalysing() const noexcept                 { return analysing.load(); }
    double analysedSeconds() const noexcept           { return analysedTime.load(); }
    void placeFromAnalysis (int slot);

    /** The mix, as an instance on the mix bus hears it: every track's level and place between left
        and right, against the main array. Read while the music plays; reckoned with from the next
        Stop of the analysis, or when asked for. */
    struct MixState
    {
        bool present = false;       // there is an instance on the mix bus
        bool heard = false;         // the tracks were recognised in it, and the levels can be used
        double explained = 0.0;     // how much of the bus the tracks account for, 0..1
        double offsetMs = 0.0;      // how much later than the tracks the bus runs
        double movedDb = 0.0;       // the furthest a level now stands from the one reckoned with
        bool inUse = false;         // some levels in use came from the bus
    };
    MixState getMix() const;
    void useMixLevels();

    /** A blind test, at equal loudness: two or three ways of hearing the session behind buttons
        1, 2, 3, dealt again after every vote. -1 stands for Bypass, 0..2 for settings A, B, C. */
    struct Blind
    {
        bool on = false, revealed = false;
        int count = 0, choices[3] { -1, -1, -1 }, order[3] {}, playing = 0, rounds = 0, wins[3] {};
    };
    Blind getBlind() const;
    bool canMatchLevels() const noexcept              { return modelMatch.load() > 0.0f; }
    bool hasShot (int index) const;
    void startBlind (const std::vector<int>& choices);
    void playBlind (int button);
    void voteBlind (int button);
    void revealBlind();
    void endBlind();
    /** Message thread, a few times a second: carries out what the blind test asked for. */
    void blindTick();

    // Detail: the correlation of one microphone against one reference.
    void setDetailFocus (int slot, int ref)           { detailSlot = slot; detailRef = ref; }
    MicDetail getDetail() const;

    // Check: compare the sum of the microphones with and without corrections.
    // focusSlot < 0 sums everything; otherwise the main array plus that one microphone.
    void setCheck (bool active, int focusSlot)        { checkActive = active; checkFocus = focusSlot; }
    CheckData getCheck() const;

    /** Keeping the balance: per register (see Clarity), how far the microphones pile up beyond
        what they do at the top of the spectrum, without and with the cuts, in dB. */
    struct Balance { bool valid = false; double before[Clarity::numBands] {}, after[Clarity::numBands] {}, doubt[Clarity::numBands] {}; int stretches = 0; };
    Balance getBalance() const;
    /** Nudges the phase of every phase-corrected microphone towards the whole sum, over a few passes of music. */
    void startRefine (int passes = 3);
    void clearRefine();
    bool isRefining() const noexcept                  { return refinePassesLeft.load() > 0; }

    // Persistence.
    juce::ValueTree saveInstance (int slot) const;
    void restoreInstance (int slot, const juce::ValueTree&);

private:
    struct Slot
    {
        std::atomic<bool> active { false };
        std::atomic<bool> playing { false }, hasPlayhead { false };
        std::atomic<juce::int64> writeEnd { 0 }, runStart { 0 };
        std::atomic<double> sampleRate { 0.0 };
        std::atomic<int> blockSize { 0 }, numIn { 0 }, numOut { 0 };
        juce::int64 expected = -1; // audio thread only
        Live live;

        juce::CriticalSection ringLock; // guards ring reallocation
        juce::HeapBlock<float> ring[2];
        int ringSize = 0;

        // What leaves the plugin, for the mix bus to be read against.
        juce::HeapBlock<float> out[2];
        std::atomic<int> outSize { 0 };
        std::atomic<juce::int64> outEnd { 0 }, outRun { 0 };
        juce::int64 outExpected = -1; // audio thread only
        /** Gain from each output to the left and right of the mix, the main array at one. */
        struct MixGain { bool valid = false; double g[2][2] {}; };
        MixGain mix, heardMix;         // reckoned with; heard now (stateLock)

        // guarded by Hub::stateLock
        MicState state;
        MicResults results;
        MicApplied applied;
        FirSink sink;
        MicState shots[3];
        bool hasShot[3] {};
        int firLength = 0;
        juce::int64 firSignature = 0;
        double alignL = 0.0, alignR = 0.0; // alignment delays alone, in samples, for the sum check
        double advanceMs = 0.0;            // how far this microphone needs moving earlier than the main array

        // analysis thread only
        DelayEstimator estimator[kNumRefs], estimatorRight[kNumRefs];
        int estimatorRef[kNumRefs] { -1, -1, -1, -1 };
        int readFrames = -1;
        std::vector<Candidate> candidates;           // delays this microphone could take, best first
        Benefit individual;                          // its own best, before the group is considered
        std::unique_ptr<FrameSpectrum> spectrum[2];  // its own spectra, kept while it is compared with its neighbours
        bool heard[2] { false, false };
        DelayEstimator shortTerm; // restarted every few seconds, to see whether the delay holds
        ClapCollector claps[3][2]; // its claps against main L, C and R, for each of its capsules
        int shortTermRef = -1;
        OnsetEstimator onset[3];                     // its note attacks against those of main L, C, R
        int onsetRef[3] { -1, -1, -1 };
        std::unique_ptr<OnsetSpectrum> onsets, onsetsRight;
        struct Window { double lag, reach, evidence; bool fine, clear, pinned; };
        std::vector<Window> windows;                 // where the sound is known to arrive: delays are looked for there only
        std::vector<float> history;
        std::atomic<bool> rereadRequested { false };
        void resetEstimators (int frameSize, int onsetSize)
        {
            for (int r = 0; r < kNumRefs; ++r) { estimator[r].reset (frameSize); estimatorRight[r].reset (frameSize); estimatorRef[r] = -1; }
            readFrames = -1;
            shortTerm.reset (frameSize);
            shortTermRef = -1;
            history.clear();
            candidates.clear();
            windows.clear();
            individual = {};
            for (int r = 0; r < 3; ++r) { onset[r].reset (onsetSize); onsetRef[r] = -1; }
        }
    };

    /** Where each reference comes from. The sum has no channel of its own: it is built from the others. */
    struct RefSet
    {
        int slot[kNumRefs] { -1, -1, -1, -1 };
        int channel[kNumRefs] { 0, 0, 0, 0 };
        int group = 0;
        int key (int r) const { return r == 3 ? 2 * maxSlots + group : slot[r] * 2 + channel[r]; }
    };
    struct Target
    {
        int slot; RefSet refs; bool pair; Role role; double level; int group;
        Strategy strategy = Strategy::automatic;
        bool fixed = false, fixedPolarity = false; // its delay is not the analysis's to choose (set by hand, or switched off)
        double fixedLag = 0.0;
    };
    Target targetFor (int slot) const;                                // stateLock held
    struct TurnFit { double degrees = 0.0, pivotHz = 250.0, shift = 0.0, gainDb = 0.0; };
    TurnFit fitTurn (const Target&, double sampleRate, double lag, int polarity, double gainThere, bool moveDelay) const;

    /** Two microphones of a group measured against each other, to check that their delays agree. */
    struct PairLink { int a = -1, b = -1, channel = 0; DelayEstimator est; };

    void run() override;
    void analyse();
    void analyseClaps();
    void learnMix();
    bool readOutput (Slot&, int channel, juce::int64 start, int length, float* dest);
    void takeMixLevels();                                             // stateLock held
    double levelDbOf (const Slot&, const Slot::MixGain&) const;       // stateLock held
    double levelInUseDb (int slot) const;                             // stateLock held
    void findSides (const Target&, double sampleRate, const Benefit&, const ArrivalResult* attacks, MicResults::Sides&);
    /** One channel's ways into the mix, as recorded and as treated (stateLock held). */
    std::vector<SumPath> waysOf (int slot, int channel) const;
    void readout (const Target&, double sampleRate);
    void findBest (const Target&, double sampleRate, DelayResult* left, DelayResult* right, const ArrivalResult* attacks, Benefit& best);
    std::vector<const DelayEstimator*> judgesFor (const Target&) const;
    void finishBenefit (const Target&, double sampleRate, Benefit&, bool fitTurn) const;
    void buildLinks();
    void jointSolve (double sampleRate, bool final);
    void detail();
    void reread();
    void check();
    bool prepareFrame (double sampleRate);
    bool readFrame (Slot&, int channel, juce::int64 start, int length, float* dest);
    SearchRange rangeFor (Role, double sampleRate) const;
    RefSet refsForGroup (int group, int* arrayGroup = nullptr) const; // stateLock held
    int partnerOf (int slot) const;                                   // stateLock held
    void shareWithPartner (int slot);                                 // stateLock held
    void recompute (int slot);                                        // stateLock held
    void recomputeAll();                                              // stateLock held
    void recomputeOne (int slot);                                     // stateLock held
    bool updateShift();                                               // stateLock held
    bool solveSum();                                                  // stateLock held
    void place (int slot);                                            // stateLock held

    std::array<Slot, maxSlots> slots;
    juce::CriticalSection stateLock, analysisLock, registerLock;
    Scene scene;
    std::atomic<bool> analysing { false }, resetRequested { false }, bypassAll { false }, matchOn { false };
    std::atomic<bool> clapping { false };
    std::atomic<int> clapCount { 0 };
    // claps: analysis thread
    struct HeardClap { int key; juce::int64 at; };
    std::vector<HeardClap> heardClaps;      // claps found in a reference, waiting for what follows them to have been played
    juce::int64 clapPos = -1;
    std::unique_ptr<ClapMatcher> clapMatcher;
    std::vector<float> clapReference, clapTarget;
    std::atomic<float> matchGain { 1.0f }, modelMatch { 0.0f }; // the second from the sum model: known at once, 0 without one
    std::atomic<bool> blindOn { false }, blindDip { false };
    Blind blind;                            // stateLock
    int blindWanted = -1, blindResumeShot = 0;
    bool blindResumeBypass = false;
    juce::uint32 blindSince = 0;
    void blindApply (int button);
    void dealBlind();
    struct SceneShot { bool has = false; double leadMs = 0.0, clarity = 0.0, balance = 1.0; } sceneShots[3];

    // the mix bus: analysis thread, results under stateLock
    MixLearner mixLearner;
    std::unique_ptr<FrameSpectrum> mixBusSpectrum[2];
    std::vector<std::unique_ptr<FrameSpectrum>> outputSpectra;
    juce::int64 mixPos = -1;
    MixState mixState;
    std::atomic<bool> busPresent { false };
    std::atomic<int> precisionMode { 0 }, soloSlot { -1 }, activeSnapshot { 0 };
    std::atomic<double> analysedTime { 0.0 }, sessionShift { 0.0 };
    std::atomic<bool> checkActive { false };
    std::atomic<int> checkFocus { -1 }, detailSlot { -1 }, detailRef { 0 }, refinePassesLeft { 0 }, refinePassesTotal { 0 };
    std::atomic<int> changes { 0 };

    // analysis thread state
    int frameSize = 0;
    double preparedRate = 0.0;
    juce::int64 framePos = -1;
    double lastRate = 0.0;
    std::vector<Target> targets;
    std::vector<std::unique_ptr<PairLink>> links;
    int readCursor = 0;
    std::unique_ptr<Fft> fft, onsetFft;
    std::unique_ptr<FrameSpectrum> tgtSpectrum;
    struct RefSpectrum { int key = -1; bool ok = false; std::unique_ptr<FrameSpectrum> spectrum; std::unique_ptr<OnsetSpectrum> onsets; };
    std::vector<RefSpectrum> refSpectra;
    std::vector<float> frame;
    std::vector<std::complex<float>> scratch;

    // detail state (results under stateLock)
    MicDetail detailData;
    int detailDone[3] { -1, -1, -1 };

    // check state (analysis thread, results under stateLock)
    CheckData checkData;
    // Everything is added up on a stereo bus, index 0 = left, 1 = right.
    std::vector<std::complex<float>> busBefore[2], busAfter[2], busMain[2], busFocusBefore[2], busFocusAfter[2];
    std::vector<std::vector<std::complex<float>>> micBus[2];
    double bandBefore[CheckData::numBands] {}, bandAfter[CheckData::numBands] {};
    double ownBefore[CheckData::numBands] {}, ownAfter[CheckData::numBands] {};   // the parts taken one by one
    std::vector<std::vector<std::complex<float>>> partBefore[2], partAfter[2];    // each microphone on each bus, up to addTop
    struct PairSum { int a = -1, b = -1; double before[CheckData::numBands] {}, after[CheckData::numBands] {}; };
    std::vector<PairSum> pairSums;                                                 // what each two microphones do together

    // The sum as a whole: what every two channels share, gathered by the analysis (modelLock),
    // and read for the treatment in use.
    juce::CriticalSection modelLock;
    SumStretches sumStretches;
    SumModel sumModel;                              // all the stretches together
    SumBands sumBands;
    std::vector<SumBands> stretchBands;             // the same treatment read on each stretch
    SumBalance solvedBalance;
    juce::int64 sumSignature = 0, turnSignature = 0, balanceSignature = 0;
    std::vector<SumTurn> sumTurns, sumOffered;      // phase by frequency as worked out (the second: with every microphone taking part)...
    juce::int64 offeredSignature = 0;
    std::vector<std::complex<double>> sumCarried;   // ...and as each microphone's filter really gives it, per band
    Balance balanceData;
    double corrState[5] {};
    struct ImageSum { double ll = 0.0, rr = 0.0, lr = 0.0; } imageBefore[CheckData::numBands], imageAfter[CheckData::numBands];
    juce::int64 checkPos = -1;
    int checkedFocus = -2;
    bool checkPrimed = false;

    struct Refine { std::complex<double> cross[kFineBands]; double own[kFineBands], others[kFineBands]; };
    std::vector<Refine> refine; // one per slot, while refining
    int refineFrames = 0;
};
}
