#pragma once

#include <cstdint>

namespace nectar
{
/** A channel voice message, independent of libDaisy so the MPE code can be
 *  tested on a computer. The firmware converts libDaisy's MidiEvent into
 *  this; the tests build these directly.
 */
struct MidiMessage
{
    enum class Type : uint8_t
    {
        kNoteOff,
        kNoteOn,
        kPolyPressure,
        kControlChange,
        kProgramChange,
        kChannelPressure,
        kPitchBend,
    };

    Type    type;
    uint8_t channel; // 0-15
    uint8_t data0;   // note, controller number or pressure
    uint8_t data1;   // velocity or controller value
    int16_t bend;    // kPitchBend only: -8192 to 8191

    static MidiMessage NoteOn(uint8_t ch, uint8_t note, uint8_t vel)
    {
        return {Type::kNoteOn, ch, note, vel, 0};
    }
    static MidiMessage NoteOff(uint8_t ch, uint8_t note, uint8_t vel = 64)
    {
        return {Type::kNoteOff, ch, note, vel, 0};
    }
    static MidiMessage Cc(uint8_t ch, uint8_t cc, uint8_t value)
    {
        return {Type::kControlChange, ch, cc, value, 0};
    }
    static MidiMessage Pressure(uint8_t ch, uint8_t value)
    {
        return {Type::kChannelPressure, ch, value, 0, 0};
    }
    static MidiMessage PolyPressure(uint8_t ch, uint8_t note, uint8_t value)
    {
        return {Type::kPolyPressure, ch, note, value, 0};
    }
    /** @param value -8192 to 8191, 0 is center */
    static MidiMessage Bend(uint8_t ch, int16_t value)
    {
        return {Type::kPitchBend, ch, 0, 0, value};
    }
};

} // namespace nectar
