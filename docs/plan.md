# Nectar build plan

Nectar is an 8-voice polyphonic synth for the Daisy Seed3 Desktop DevKit,
built to be played from an MPE controller, first of all the Expressive E
Osmose. Every note is its own voice with its own pitch bend, pressure and
timbre, so the synth responds to each finger on its own.

The repo follows Pollen's layout: libDaisy and DaisySP as submodules under
`lib/`, firmware in `src/`, host unit tests in `tests/`, docs in `docs/`, and a
GitHub Actions build that runs the tests and builds the firmware. Code that
doesn't touch the hardware (MIDI and MPE handling, voice allocation, presets)
is kept free of libDaisy so it can be tested on a computer.

Each milestone is one pull request, and each one leaves the synth playable.

## Milestone 1: foundation and MPE input

The part everything else rests on, done first and tested hardest.

- Repo, license, build, CI and host tests, as in Pollen.
- **MPE input layer**, independent of libDaisy:
  - Lower zone (manager channel 1) and upper zone (manager channel 16), set
    by the MPE Configuration Message (RPN 6). With no MCM, Nectar assumes a
    lower zone with 15 member channels, which is what the Osmose sends.
  - Pitch bend range by RPN 0, kept separately for member channels (default
    ±48 semitones) and the manager channel (default ±2), as the MPE spec
    says. RPN parsing handles data entry MSB and LSB, and RPN null.
  - Per-channel state for pitch bend, channel pressure and CC74. A note takes
    its channel's state when it starts, so a bend or pressure sent just before
    the note-on is not lost.
  - Notes are matched to voices by channel and note number, so two fingers
    on the same note number on different channels stay separate.
  - Manager channel messages (master bend, sustain, mod wheel) apply to every
    note in the zone.
  - A plain (non-MPE) mode for ordinary keyboards: one channel or omni, with
    one bend and poly aftertouch.
- **Voice allocator** for 8 voices: a free voice first, then the oldest
  released voice, then the oldest held voice. Stealing ramps the old note
  down quickly to avoid a click.
- Host tests that replay Osmose-style message streams: chords with
  independent bends, pressure arriving before the note-on, MCM changes,
  bend range changes, voice stealing, and sustain.
- Firmware: a simple 8-voice saw-and-filter voice that plays from DIN MIDI
  with per-note bend, so MPE can be tried on the kit from day one.

## Milestone 2: the voice and the pots

- The full voice: two oscillators (shape morphs saw to square to narrow
  pulse; the second is detuned, with a sub oscillator), a 4-pole ladder
  filter, an amp envelope and a filter envelope.
- One job per pot. The first proposal:

  | Pot | Job |
  | --- | --- |
  | 1 | Oscillator shape (saw → square → pulse) |
  | 2 | Oscillator 2 detune and sub mix |
  | 3 | Filter cutoff |
  | 4 | Filter resonance |
  | 5 | Filter envelope amount |
  | 6 | Attack |
  | 7 | Decay and release |
  | 8 | Expression depth (how strongly pressure and timbre move the sound) |

- Parameter smoothing, an output limiter, and a CPU load readout over USB
  serial. The target is under 70% peak with all 8 voices sounding.

## Milestone 3: first-class expression

- Each voice smooths its bend, pressure and timbre at audio rate, so slow
  gestures sound continuous and fast ones don't click.
- Expression routing: pressure (Z) to loudness and filter, CC74 (Y) to
  oscillator shape and cutoff, strike velocity to envelope and brightness,
  release velocity to release time.
- An Osmose profile. On the Osmose, channel pressure carries the initial
  touch and is already non-zero at note-on, and CC74 is the extra
  aftertouch that starts at 0. A standard MPE profile treats CC74 as
  centered at 64. The profile can be chosen and is saved with presets.
- Pitch glide stays exact for big bends: pitch is computed from the bend in
  semitones, so a ±48 semitone bend lands on the note.
- Docs for setting up the Osmose's external MIDI output for Nectar.

## Milestone 4: buttons, toggles and LEDs

- **SW17** picks what the buttons do: presets or keyboard.
- **Keyboard mode**, one octave laid out like a piano: the bottom row is
  the white keys C to C, the top row holds the five black keys, and the three
  spare top-row buttons are octave down, octave up and hold.
- **SW18** picks the voice mode: poly (8 voices), mono legato, or unison
  (all 8 voices stacked and detuned on one note).
- LEDs show held notes in keyboard mode, and slots in preset mode.

## Milestone 5: CV and gate

- **CV in 1 + gate in 1:** 1 V/octave pitch and gate, played as one more
  voice from the pool.
- **CV in 2:** expression, treated like pressure for the CV voice.
- **Gate in 2:** sustain, so a sequencer can hold chords.
- **CV out 1 and 2:** pitch and pressure of the latest note, so the Osmose
  can play modular gear through Nectar.
- DIN MIDI out as thru, so Nectar can sit in the middle of a MIDI chain.

## Milestone 6: presets on the SD card

- 16 preset slots on the buttons in preset mode: tap to load, hold to save,
  as in Pollen's pattern slots.
- A preset saves every pot value, the expression profile and the voice mode.
- After a load, a pot only takes over once you turn it, so loading never
  jumps back to where the pots happen to be.

## After v1

- USB host MIDI, so the Osmose can plug straight into the kit over USB.
- MPE out on DIN, so Nectar can pass expression on to other MPE synths.
- An LFO, a chorus and other effects, as the CPU budget allows.

## Things to check on the kit

These come from the libDaisy driver, not from the hardware. Pollen's
bring-up already answered some of them.

- That the 16 buttons are laid out as two rows of eight, for the keyboard.
- The CV out voltage range, for 1 V/octave.
- The CV in voltage range and how it scales to volts.
