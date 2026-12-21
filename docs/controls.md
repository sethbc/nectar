# Playing Nectar (milestone 2)

## Connecting the Osmose

Connect the Osmose's MIDI out to the kit's DIN MIDI in. On the Osmose,
use its external MIDI mode with MPE on. Nectar listens for MPE by default:

- A lower zone with 15 member channels (manager channel 1, notes on
  channels 2-16). This is what the Osmose sends.
- Per-note bend range ±48 semitones and master bend range ±2, unless the
  controller sets other ranges with RPN 0.
- If the controller sends an MPE Configuration Message (RPN 6), Nectar
  uses the zones it describes, upper zone included.

The bend range in Nectar has to match the Osmose's. With both at ±48, the
Osmose's per-note bend sensitivity setting decides how far a finger slide
bends.

An ordinary keyboard also works: send an MCM that turns the lower zone off,
or just play on channel 1, where notes share one bend (the manager bend).
A plain-keyboard mode you can pick on the kit comes in milestone 4.

## The voice

Each of the 8 voices has two oscillators and a sub oscillator, a 4-pole
ladder low-pass filter, an amp envelope and a filter envelope. Voices are
spread a little across the stereo outputs.

## Pots

One job each.

| Pot | Job | Range |
| --- | --- | --- |
| 1 | Oscillator shape | Saw, through square, to a narrow pulse |
| 2 | Thickness | Fades in oscillator 2 over the first quarter, detunes it up to 30 cents, and brings in the sub (a square an octave down) over the second half |
| 3 | Filter cutoff | 20 Hz to 20 kHz. The filter follows the keyboard at half strength |
| 4 | Filter resonance | Self-oscillates at the top |
| 5 | Filter envelope amount | Up to 7 octaves |
| 6 | Attack | 1 ms to 4 s, both envelopes |
| 7 | Decay and release | 5 ms to 8 s: the filter envelope's decay, and both envelopes' release |
| 8 | Expression depth | How far pressure and timbre move the sound. At 0, only strike velocity counts |

The amp envelope sustains at full level, so a held note keeps sounding,
while the filter envelope decays to the cutoff pot's setting. Pots 6 and 7
make plucks at the bottom and slow pads at the top.

The buttons and toggles do nothing yet.

## Expression

- **Pitch bend:** moves that note only. The manager channel's bend moves
  every note.
- **Pressure:** opens the filter by up to two octaves and swells the level.
- **Timbre (CC74):** opens the filter by up to three octaves and pushes
  the oscillator shape towards a narrow pulse.
- **Strike velocity:** sets the note's level.
- **Sustain (CC64)** on the manager channel holds notes.

Pot 8 scales pressure and timbre. These mappings are a first pass.
Milestone 3 adds the Osmose profile and finer routing.

## Serial monitor

Once a second Nectar prints CPU load, the number of held notes and any MIDI
messages dropped, over the kit's USB port (for example
`screen /dev/tty.usbmodem* 115200`). Please send me the peak CPU figure with
all 8 voices held and pot 2 turned fully up, which is the heaviest case.
