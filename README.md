# nectar
8-voice MPE polysynth firmware for the Daisy Seed3 Desktop DevKit.

Nectar is an 8-voice polyphonic synth built to be played from an MPE
controller, first of all the Expressive E Osmose. Each note has its own
pitch bend, pressure and timbre (CC74). It also plays from ordinary MIDI
keyboards, from the kit's buttons and from CV and gate. It is built on
[libDaisy](https://github.com/daisyaudio/libDaisy) and
[DaisySP](https://github.com/daisyaudio/DaisySP), which are included as git
submodules under `lib/`.

## Status

Milestone 2 of the [build plan](docs/plan.md): the MPE note engine and the
full voice (two morphing oscillators and a sub, a 4-pole ladder filter, amp
and filter envelopes) with one job per pot, played from DIN MIDI. See
[docs/controls.md](docs/controls.md) to play it.

## Quick start

You need the Daisy toolchain (`arm-none-eabi-gcc`, `make`, `dfu-util`). See the
[toolchain install guides](https://docs.daisy.audio/).

```sh
git clone --recursive https://github.com/sethbc/nectar
cd nectar
make libs && make   # builds build/nectar.bin
make test           # runs the host unit tests
```

Flash `build/nectar.bin` the same way as Pollen: put the kit in DFU mode
(press RESET, then BOOT) and run `make program-dfu`, or upload the file at
[flash.daisy.audio](https://flash.daisy.audio/). Nectar uses the same
external-USB bootloader as Pollen.

## Layout

- `src/` firmware. `note_engine.h` (MPE handling and voice allocation),
  `params.h` (the pots) and `dsp/` (oscillator and filter) don't use
  libDaisy, so they are tested on a computer.
- `tests/` host unit tests, run with `make test`.
- `docs/` the build plan and how to play.

## License

Nectar is licensed under the [MIT + No Claude License (MITNC-1.0)](LICENSE). Third-party code such as libDaisy and DaisySP keeps its own MIT license.
