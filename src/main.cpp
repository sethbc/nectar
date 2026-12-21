/** Nectar: 8-voice MPE polysynth for the Daisy Seed3 Desktop DevKit
 *
 *  Milestone 2: the full voice (two morphing oscillators and a sub, a
 *  4-pole ladder filter, amp and filter envelopes) with one job per pot, on
 *  top of milestone 1's MPE note engine. See docs/plan.md and
 *  docs/controls.md.
 *
 *  Execution contexts:
 *  - MIDI receive interrupt (libDaisy): parses bytes into its event queue.
 *  - Main loop: moves MIDI events into Nectar's queue, prints status once a
 *    second over USB serial.
 *  - Audio callback (48 kHz, 48-sample blocks): drains the MIDI queue into
 *    the note engine, reads the pots and renders the voices. The note
 *    engine is only touched here, so it needs no locks.
 */
#include "daisy.h"
#include "daisysp.h"
#include "desktop_devkit.h"
#include "midi_message.h"
#include "note_engine.h"
#include "params.h"
#include "spsc_queue.h"
#include "voice.h"

using namespace daisy;
using namespace daisy::desktop_devkit;

namespace
{
constexpr size_t kNumVoices = 8;
constexpr size_t kBlockSize = 48;

Hardware                    hw;
nectar::NoteEngine<kNumVoices> engine;
nectar::SynthVoice          voices[kNumVoices];
daisysp::Limiter            limiter[2];
CpuLoadMeter                cpu_meter;
nectar::SpscQueue<nectar::MidiMessage, 256> midi_in;
volatile uint32_t           midi_dropped = 0;
volatile int                held_voices  = 0;

/** Converts a libDaisy MIDI event to Nectar's message.
 *  @return false for events Nectar doesn't use. */
bool ToMessage(const MidiEvent &e, nectar::MidiMessage *m)
{
    const auto ch = static_cast<uint8_t>(e.channel);
    switch(e.type)
    {
        case NoteOn:
            *m = nectar::MidiMessage::NoteOn(ch, e.data[0], e.data[1]);
            return true;
        case NoteOff:
            *m = nectar::MidiMessage::NoteOff(ch, e.data[0], e.data[1]);
            return true;
        case PolyphonicKeyPressure:
            *m = nectar::MidiMessage::PolyPressure(ch, e.data[0], e.data[1]);
            return true;
        case ChannelPressure:
            *m = nectar::MidiMessage::Pressure(ch, e.data[0]);
            return true;
        case PitchBend:
        {
            const int16_t v = static_cast<int16_t>(
                ((e.data[1] << 7) | e.data[0]) - 8192);
            *m = nectar::MidiMessage::Bend(ch, v);
            return true;
        }
        // libDaisy reports controllers 120-127 as channel mode messages,
        // and can keep doing so for the running-status controllers that
        // follow. data[0] is still the controller number, so treat every
        // one of them as a control change.
        case ControlChange:
        case ChannelMode:
            *m = nectar::MidiMessage::Cc(ch, e.data[0], e.data[1]);
            return true;
        default: return false;
    }
}

void AudioCallback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                    size)
{
    (void)in;
    cpu_meter.OnBlockStart();
    hw.UpdateAllControls();

    nectar::MidiMessage m;
    while(midi_in.Pop(&m))
        engine.Process(m);

    float pots[nectar::kNumPots];
    for(int p = 0; p < nectar::kNumPots; p++)
        pots[p] = hw.pot[p].Value();
    const nectar::SynthParams params = nectar::ParamsFromPots(pots);

    float left[kBlockSize]  = {};
    float right[kBlockSize] = {};
    for(size_t i = 0; i < kNumVoices; i++)
    {
        const nectar::Voice &v = engine.GetVoice(i);
        nectar::VoiceInput   vin;
        vin.gate     = v.Gate();
        vin.note_id  = v.note_id;
        vin.pitch    = engine.Pitch(i);
        vin.velocity = v.velocity;
        vin.pressure = engine.Pressure(i);
        vin.timbre   = v.timbre;
        voices[i].Process(vin, params, left, right, size);
        engine.SetSounding(i, voices[i].IsRunning());
    }
    limiter[0].ProcessBlock(left, size, 1.f);
    limiter[1].ProcessBlock(right, size, 1.f);
    for(size_t i = 0; i < size; i++)
    {
        out[0][i] = left[i];
        out[1][i] = right[i];
    }
    held_voices = engine.HeldVoices();
    cpu_meter.OnBlockEnd();
}

} // namespace

int main(void)
{
    hw.Init();
    hw.seed.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    hw.seed.SetAudioBlockSize(kBlockSize);
    const float sr = hw.seed.AudioSampleRate();

    // Spread the voices a little across the stereo field
    for(size_t i = 0; i < kNumVoices; i++)
        voices[i].Init(sr, (i % 2 ? 0.3f : -0.3f) * (1.f - i / 16.f));
    limiter[0].Init();
    limiter[1].Init();
    cpu_meter.Init(sr, hw.seed.AudioBlockSize());

    using Log = Logger<LOGGER_EXTERNAL>;
    Log::StartLog(false);
    Log::PrintLine("Nectar milestone 2: full voice");

    hw.ClearLeds();
    hw.UpdateLeds();
    hw.midi.StartReceive();
    hw.seed.StartAudio(AudioCallback);

    uint32_t last_print = System::GetNow();
    while(1)
    {
        hw.midi.Listen();
        while(hw.midi.HasEvents())
        {
            nectar::MidiMessage m;
            if(ToMessage(hw.midi.PopEvent(), &m) && !midi_in.Push(m))
                midi_dropped = midi_dropped + 1;
        }

        const uint32_t now = System::GetNow();
        if(now - last_print >= 1000)
        {
            last_print = now;
            hw.seed.SetLed(held_voices > 0);
            Log::PrintLine("CPU avg " FLT_FMT(1) "%%  max " FLT_FMT(1)
                           "%%  held %d  MIDI dropped %lu",
                           FLT_VAR(1, cpu_meter.GetAvgCpuLoad() * 100.f),
                           FLT_VAR(1, cpu_meter.GetMaxCpuLoad() * 100.f),
                           held_voices,
                           static_cast<unsigned long>(midi_dropped));
        }
    }
}
