# ArrayLab

Time and phase alignment of spot, outrigger and ambience microphones against a
main pair or Decca tree, measured on the music itself. VST3, aimed at Pyramix.

## Status: 1.1

One instance per track, one shared window with four views.

- **Mix**: the working view, one line per microphone like the strips of a
  console: what lining up gains, the delay, polarity, a phase turn in degrees,
  how the delay was found, solo with the main array, lock, and an on/off
  switch. Each function has its own bypass. Above the strips, one setting makes
  the main array lead every lined-up microphone by a few milliseconds. A, B and
  C hold three complete sets of settings to compare.
- **The delay is yours**: drag a delay, type a value, or nudge it one sample at
  a time (buttons, or the left and right arrow keys) and it is set by hand,
  whatever was measured. Auto returns to the analysis.
- **The panel on the right** shows what the view beside it has a use for: a few
  lines beside the strips, position and pan beside the plan, the measurement
  and the finer settings beside the Detail view.
- **Stage**: top view of the session. Main arrays (AB, ORTF, NOS, XY, Blumlein,
  Decca Tree or custom spacing, angle and pattern) and every microphone, with
  its polar pattern, an arrow for where it points, and its own colour.
- **Analyze**: measures on the music itself, only while you ask for it. The
  result is kept, saved with the session, and never redone until you press
  Reset analysis.
- **Where the sound arrives**: first from the note attacks. A room blurs the
  waveform of a distant pair long before it blurs the moment a note starts, so
  the attacks of each microphone are matched with those of the main array;
  an arrival counts when the music confirms it again and again through the
  passage, not on two notes that happen to coincide. Musicians playing
  together is a slow swell and is left out; an acoustic arrival is a sharp
  peak. Without attacks to go by (a sustained sound), a waveform match that
  stands clear does the same job.
- **The delay is when the note arrives**: as a clap would show it, and as the
  ear goes by to tell which microphone it hears first. The delay stays within
  a few tenths of a millisecond of the arrival of the attacks; inside that, the
  waveform picks the one that makes the sum with the main array fullest
  between 63 Hz and 4 kHz, to a fraction of a sample. What two microphones
  share best is often the lows, which do not always arrive when the attacks
  do: a waveform peak a millisecond away is a ripple of the same arrival, to
  be mended with polarity or the phase turn (the plugin says when), not with
  a delay that leaves the attacks apart. The strip shows whether a delay was
  found on the attacks or on the waveform alone.
- **Always lined up**: a microphone whose arrival is measured is delayed. What
  it gains, and how much its delay moves through the passage, are shown as
  information; they no longer stop anything. One that could not be placed says
  so and stays as recorded until analysed longer or set by hand.
- **Its own instrument**: only the moments and frequencies where a spot is
  louder than usual against the main array are analysed, so spill from the
  other players is left out.
- **The group decides**: the microphones of a group are also measured against
  each other, and delays are chosen for the group as a whole. Two microphones
  on the same instrument cannot settle on delays that contradict each other.
- **First arrival**: when a later arrival at the main array is stronger than the
  direct sound, both are shown, and a microphone can be lined up on either.
- **Late microphones**: one that hears the source after the main array is lined
  up by delaying every other track by what it needs. A polarity is only turned
  over on clear evidence.
- **Phase turn**: a phase stage as analogue desks have them, one all-pass
  section and the polarity switch: no latency, nothing rings before a note.
  So many degrees, exact at a pivot frequency; above zero the lows are turned
  and the highs left alone, below zero the reverse. Once the analysis is
  stopped it looks for the stage that adds most together with the touch of
  delay that goes with it (a delay alone has already taken what a delay can),
  and offers it: one click uses it, and its bypass takes both out again.
- **Phase by frequency**: the measured phase per 1/12 octave, corrected with a
  filter, as much of it and over the range you choose. Live (the filter works
  inside the alignment delay, no latency) or Full resolution (every instance
  reports the same latency to the host).
- **Detail**: for the selected microphone, the correlation with its candidate
  delays (click one to use it instead of the automatic choice) and the phase by
  frequency before and after the phase turn and the correction.
- **Check**: while the music plays, the stereo bus as recorded against the bus
  with the corrections, by frequency, with a plain verdict. "Refine phase on
  the sum" nudges each phase-corrected microphone towards everything else;
  "Match level" makes the comparison with Bypass all equally loud.
- **Pan**: an ordinary pan slider for a mono mic on a stereo output, preset from
  the microphone's direction on the plan, with a bypass. On a mono output the
  suggested position is shown for the mixer's own panner.
- **Stereo spots** are pairs with their own spacing and angle, moved as one
  block and given one phase correction; two mono tracks can be linked as a pair
  to the same effect. A pair can be panned (position and width). A measurement
  can be locked. **Groups**: up to eight, each with its own main array as
  reference.

The analysis is checked on simulated sessions (tests/): a piano in a hall up to
9 dB louder than its direct sound at the main pair, close microphones and a
pair three metres back; spill, reflections, a microphone that has nothing to
do with the others. It has not been checked by the author on real takes.

Not yet tried in Pyramix by the author: host behaviour (mono-to-stereo inserts,
timeline reporting, latency changes) still needs confirming there.

## Install (Windows)

Download [`Update-ArrayLab.bat`](https://github.com/oreadesrec-gif/arraylab-tech/releases/download/latest/Update-ArrayLab.bat)
once and keep it. Close Pyramix, double-click it, accept the administrator
prompt: it fetches the newest build and puts `ArrayLab.vst3` in
`C:\Program Files\Common Files\VST3\`. Run it again for each new version.

By hand: download `ArrayLab-VST3-Windows.zip` from the
[latest build](https://github.com/oreadesrec-gif/arraylab-tech/releases/tag/latest),
unzip it into that folder, and rescan plugins in Pyramix.

## Build locally

    cmake -S . -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release

JUCE 8 is fetched automatically.

## Layout

- `src/Fft.*`, `src/DelayEstimator.*` - the engine, plain C++ without JUCE
- `src/Scene.h`, `src/PhaseFir.*`, `src/Fractional.h` - plan geometry, panning, the phase filter and sub-sample delay, also plain C++
- `src/Hub.*` - the link between instances, the analysis thread and what gets applied
- `src/PluginProcessor.*` - capture, phase filter, delays and gains
- `src/PluginEditor.*`, `src/StageView.*`, `src/Inspector.*`, `src/DetailView.*`, `src/CheckView.*` - the window
- `tests/` - engine test on synthetic signals, a headless multi-instance test, and a test of the group decision
