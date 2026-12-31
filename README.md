# ArrayLab

Time and phase alignment of spot, outrigger and ambience microphones against a
main pair or Decca tree, measured on the music itself. VST3, aimed at Pyramix.

## Status: 1.8

One instance per track, one shared window with five views.

- **The real levels, from the mix bus**: one more instance on the mix bus, with
  the role Mix bus, listens to the mix and takes it apart: which gain, given to
  each track's output on each side, adds up to it best. Every fader and pan is
  then known against the main array and reckoned with in all that follows. It is
  read while the music plays, used from the next Stop (or with "Use the levels
  now"), and a fader that moves is pointed out. Reverberation, equalisers and
  tracks without the plugin are left over, not mistaken for a fader. That
  instance changes nothing and has no latency. Without it, a level can be told
  by hand for each microphone.
- **Left and right each with its own delay** (L R on the strip): the left side
  arrives with main L and the right side with main R. A stereo spot sends each
  capsule to its own side; a mono spot on a stereo track goes to both by two
  delays; the two tracks of a linked pair take a side each. Measured, or set by
  hand side by side.
- **Cuts that hold through the piece**: Balance is judged on up to ten stretches
  of the music at once. A deep cut has to earn its depth, and less is taken off
  where what piles up comes and goes; the picture beside the slider shows how
  much. Each microphone has its own dose of Balance and Clarity: at 0 % it is
  spared, and the others are not made to pay for it.
- **Stereo image** (Check): how alike left and right are, and which side is
  louder, by frequency, as recorded and with the corrections.
- **Listen**: a blind test at equal loudness between the recording and settings
  A, B, C, dealt again after each vote, with what chance alone would have done.
  A, B and C now hold the session's doses too.

- **Claps, analysed apart**: press Claps and play the part of the take where
  someone clapped at each instrument's place. Every clap the main array hears
  is looked for in every microphone: the clap as the main microphone heard it
  is slid along the microphone's own signal, and where the two are most alike
  (the first such place: the sound that came straight, not its reflections) is
  where it arrived, to a fraction of a sample, clap by clap. The result is kept
  beside the analysis of the music and changes nothing by itself: each strip
  shows how far the music's delay stands from the claps', the panel on the
  right gives both, and Treat > Claps holds the delay where the claps put it.
  A clap tells the path from where the hands were; an instrument is wider.
- **Delays as time and as distance**: milliseconds and metres side by side, at
  the session's temperature; either can be typed ("3.5 m").

- **The sum, known before it is heard**: the analysis keeps what every two
  channels that reach the mix have in common, frequency by frequency. From
  that the power of their sum is worked out for any delay, polarity, phase and
  gain given to each (to within a hundredth of a decibel of the sum itself, in
  the tests). Two things follow from it.
- **Phase by frequency that leaves a click a click**: each microphone is turned
  towards the main array, which counts double, and everything else in the mix.
  The phase is read a third of an octave at a time, then the whole curve is
  chosen at once: the one that adds most to the sum while moving gently with
  frequency. (1.5 to 1.7 scaled the angle down wherever two microphones were
  not strongly alike, which in a hall is nearly everywhere above 300 Hz: next
  to nothing was turned.) Checked on the first real take by working it out on
  one half and measuring on music it never heard: bumps and dips go from 1.5 to
  0.9 dB, and a click lasts as long as before to within a millisecond
  above 125 Hz. The rotation is drawn on every strip, and written out in Detail,
  before it is switched on; a turn worth less than 0.05 dB is not made.
- **Balance**: lined up and in phase, microphones add up more where they are
  alike, mostly in the lows: the sum gains weight there (3 dB under 250 Hz on
  that take). Coherence comes first; how much of that excess is taken back off
  the microphones that bring it is a slider, 0 to 100 %. At 100 % no register
  adds up more than the top of the spectrum does: on that take the sum is then
  within 0.4 dB of the recording's balance from 63 Hz to 4 kHz, with a third
  fewer bumps and dips. A microphone that shares nothing with the others is
  left alone, and so is the level: balance, not loudness.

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
- **Full, and even**: the yardstick is no longer how full a sum is alone. A sum
  that piles up in one band and cancels in the next is coloured, and that is
  heard long before a fraction of a decibel of level. Every choice is judged on
  both: the gain of the sum, less its bumps and dips (read a quarter of an
  octave at a time: finer teeth of a comb are not heard as colour).
- **Clarity**: when the microphones together make the instrument too thick.
  The main array and the spots all carry the same lows and low mids, so the
  sum holds them several times over. One control for the session, 0 to 100 %:
  each microphone is lightened only where it repeats what the main array
  already gives (five gentle bands from 125 Hz to 2 kHz, minimum phase, no
  latency), by as much as the analysis found it to repeat. What it adds of
  its own, attacks and presence, is left alone.
- **Three ways to treat a microphone**, chosen on its strip (Treat):
  *Align*, delayed to where its sound reaches the main array; *Behind*, 4 to
  12 ms later, so that the main array leads and the two no longer comb in the
  mids and highs (the place in that span is the one that suits the lows best);
  *Phase only*, not delayed at all, only its polarity and its phase turn set.
  *Automatic* lines a microphone up unless the sum is clearly the poorer for
  it; then it is left where it was recorded, and says so with the figures.
  And the delay can always be set by hand.
- **Not worse than untouched**: left to itself the analysis keeps a microphone
  as recorded when lining it up would cost more than it brings, a polarity is
  only turned over on clear evidence, and a phase turn is only offered when it
  adds something.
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
- **In phase together**: phase by frequency is worked out for all the
  microphones of a group at once, band by band (1/12 octave). Every pair has
  its say by what it shares: each microphone with the main array, and the
  microphones between them, which on one instrument often share far more than
  either does with a distant pair. Where a reading can be trusted the phase is
  taken out in full. The Detail view shows the rotation applied, in degrees.
- **Phase by frequency**: the measured phase per 1/12 octave, corrected with a
  filter, as much of it and over the range you choose. Live (the filter works
  inside the alignment delay, no latency) or Full resolution (every instance
  reports the same latency to the host).
- **Detail**: for the selected microphone, the correlation with its candidate
  delays (click one to use it instead of the automatic choice) and the phase by
  frequency before and after the phase turn and the correction.
- **Check**: while the music plays, the stereo bus as recorded against the bus
  with the corrections, by frequency, with a plain verdict on both counts:
  fuller or thinner, more even or less. Below it, how the microphones add up
  (the sum against its parts taken one by one): on the line they add like
  strangers, above they pile up, below they cancel. The worst bumps and dips
  are numbered, with the two microphones behind each. "Refine phase on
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

## Checked on a real take

`take_tool` (`cmake --build build --target take_tool`) plays a multitrack recording through the
plugins as a session would: an analysis, then each treatment rendered so that the sum can be
judged outside the plugin.

    take_tool take.wav outdir mssasa
    take_tool take.wav outdir mssasa 0 60 16 10 none 0,-8,-10,-12,-6,-14   (with an imaginary mixer and its bus)

One letter per stereo pair of the file: `m` main pair, `s` spot, `a` ambience, `o` outrigger.
1.5 was shaped on the first such take (piano in a hall, six pairs, 96 kHz), and 1.4.1 before it
corrected two faults that take showed:

- a spot is no longer moved *ahead* of the main array, with every other track delayed to make
  room, on an arrival of the attacks that the waveform does not show at the same place;
- a microphone whose delay is switched off takes the polarity that suits where it sits, not
  the polarity of an arrival it is not moved to.

## Install (Windows)

The repository is private: downloads need you to be signed in to GitHub.

Get `Update-ArrayLab.bat` once from the
[latest build](https://github.com/oreadesrec-gif/arraylab-tech/releases/tag/latest)
and keep it. Close Pyramix, double-click it, accept the administrator prompt:
it fetches the newest build and puts `ArrayLab.vst3` in
`C:\Program Files\Common Files\VST3\`. Run it again for each new version.

The first time, it offers to install GitHub's own tool (GitHub CLI) and opens
the browser for you to sign in; after that it is a double-click.

Without installing anything: download `ArrayLab-VST3-Windows.zip` from the same
page, leave it in the same folder as `Update-ArrayLab.bat`, and double-click
the `.bat`. It installs that zip, then removes it.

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
- `src/SumModel.h`, `src/MixLearner.h`, `src/Clap.h` - the sum foretold, the levels read from the mix, the claps; plain C++
- `src/PluginEditor.*`, `src/StripView.*`, `src/StageView.*`, `src/DetailView.*`, `src/CheckView.*`, `src/ListenView.*`, `src/Inspector.*` - the window (`src/Theme.h`: how it looks; `ui_shots` draws every view without a host)
- `tests/` - engine test on synthetic signals, a headless multi-instance test, and a test of the group decision
