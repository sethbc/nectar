# Playing Nectar (milestone 1)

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

## What the controls do

| Control | Job |
| --- | --- |
| Pot 3 | Filter cutoff |
| Pot 4 | Filter resonance |
| Pot 6 | Attack (1 ms to 4 s) |
| Pot 7 | Release (5 ms to 8 s) |

The other pots, the buttons and the toggles do nothing yet.

Each note's expression:

- **Pitch bend:** moves that note only. The manager channel's bend moves
  every note.
- **Pressure:** opens the filter by up to two octaves and makes the note
  louder.
- **CC74 (timbre):** opens the filter by up to three octaves.
- **Strike velocity:** sets the note's level.
- **Sustain (CC64)** on the manager channel holds notes.

These mappings are temporary. Milestone 3 adds proper expression routing
and an Osmose profile.

## Serial monitor

Once a second Nectar prints CPU load, the number of held notes and any MIDI
messages dropped, over the kit's USB port (for example
`screen /dev/tty.usbmodem* 115200`). Please send me the peak CPU figure with
all 8 voices held.
