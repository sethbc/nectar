#pragma once

#include <cmath>
#include <cstdint>

#include "daisysp.h"

namespace nectar
{
/** Settings shared by every voice, from the pots. */
struct VoiceParams
{
    float cutoff    = 0.5f; // 0 to 1, mapped exponentially
    float resonance = 0.2f; // 0 to 1
    float attack    = 0.005f; // seconds
    float release   = 0.3f;   // seconds
};

/** What the note engine says one voice should play this block. */
struct VoiceInput
{
    bool     gate;
    uint32_t note_id;
    float    pitch;    // semitones (MIDI note number), bends included
    float    velocity; // 0 to 1
    float    pressure; // 0 to 1
    float    timbre;   // 0 to 1
};

/** Milestone 1's simple voice: a band-limited saw through a state variable
 *  low-pass, with an ADSR on the amplitude. Milestone 2 replaces it with
 *  the full voice.
 *
 *  Pitch moves in a straight line across each block, so per-note bends are
 *  smooth even though the note engine updates once per block.
 */
class SimpleVoice
{
  public:
    void Init(float sample_rate)
    {
        sr_ = sample_rate;
        osc_.Init(sample_rate);
        osc_.SetWaveform(daisysp::Oscillator::WAVE_POLYBLEP_SAW);
        osc_.SetAmp(1.f);
        filt_.Init(sample_rate);
        env_.Init(sample_rate);
        env_.SetSustainLevel(1.f);
        env_.SetDecayTime(0.1f);
    }

    /** Renders one block, adding into out. */
    void Process(const VoiceInput &in,
                 const VoiceParams &p,
                 float             *out,
                 size_t             size)
    {
        // A new note on a voice that is still sounding (a steal, or the
        // same key again): restart the envelope from where it is.
        if(in.note_id != note_id_)
        {
            if(note_id_ != 0 && env_.IsRunning())
                env_.Retrigger(false);
            note_id_ = in.note_id;
            freq_    = MidiToHz(in.pitch); // no glide from the old note
        }

        env_.SetAttackTime(p.attack);
        env_.SetReleaseTime(p.release);

        // Cutoff: the pot sets 20 Hz to 20 kHz; timbre (CC74) and pressure
        // open it further, up to three and two octaves.
        const float octaves = p.cutoff * 10.f + in.timbre * 3.f
                              + in.pressure * 2.f;
        float cutoff = 20.f * std::exp2(octaves);
        if(cutoff > sr_ * 0.45f)
            cutoff = sr_ * 0.45f;
        filt_.SetFreq(cutoff);
        filt_.SetRes(p.resonance * 0.95f);

        // Strike sets the level, pressure swells it.
        const float level = 0.15f * (0.4f + 0.6f * in.velocity)
                            * (0.6f + 0.4f * in.pressure);

        float target = MidiToHz(in.pitch);
        if(target > sr_ * 0.45f) // a big bend up can pass Nyquist
            target = sr_ * 0.45f;
        const float step   = (target - freq_) / size;
        for(size_t i = 0; i < size; i++)
        {
            freq_ += step;
            osc_.SetFreq(freq_);
            filt_.Process(osc_.Process());
            out[i] += filt_.Low() * env_.Process(in.gate) * level;
        }
        freq_ = target;
    }

    bool IsRunning() const { return env_.IsRunning(); }

  private:
    static float MidiToHz(float note)
    {
        return 440.f * std::exp2((note - 69.f) / 12.f);
    }

    daisysp::Oscillator osc_;
    daisysp::Svf        filt_;
    daisysp::Adsr       env_;
    float               sr_      = 48000.f;
    float               freq_    = 440.f;
    uint32_t            note_id_ = 0;
};

} // namespace nectar
