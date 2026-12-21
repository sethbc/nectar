#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "daisysp.h"
#include "dsp/blep_osc.h"
#include "dsp/ladder.h"
#include "params.h"

namespace nectar
{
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

/** One synth voice: two morphing oscillators and a sub, into a 4-pole
 *  ladder low-pass, with an amp envelope and a filter envelope.
 *
 *  Pitch and cutoff move in a straight line across each block, so bends
 *  and sweeps are smooth even though they are updated once a block.
 *
 *  When a new note takes a voice that is still sounding, the old note
 *  fades out over one block first, and the new one starts on the next
 *  block from silence. That costs 1 ms on steals only, and avoids clicks.
 */
class SynthVoice
{
  public:
    void Init(float sample_rate, float pan)
    {
        sr_ = sample_rate;
        filt_.Init(sample_rate);
        amp_env_.Init(sample_rate);
        filt_env_.Init(sample_rate);
        amp_env_.SetSustainLevel(1.f);
        amp_env_.SetDecayTime(0.1f);
        filt_env_.SetSustainLevel(0.f);
        sub_.SetShape(0.5f); // the sub is a square
        // Equal-power pan
        const float a = (pan + 1.f) * 0.25f * 3.14159265f;
        gain_l_       = std::cos(a);
        gain_r_       = std::sin(a);
    }

    /** Renders one block, adding into out_l and out_r. */
    void Process(const VoiceInput  &in,
                 const SynthParams &p,
                 float             *out_l,
                 float             *out_r,
                 size_t             size)
    {
        if(in.note_id != note_id_)
        {
            if(note_id_ != 0 && amp_env_.IsRunning())
            {
                // Still sounding: fade the old note out this block at its
                // own pitch, and start the new note on the next block.
                RenderFade(out_l, out_r, size);
                StartNote(in);
                return;
            }
            StartNote(in);
        }

        if(!amp_env_.IsRunning() && !in.gate)
            return; // silent

        SetEnvelopes(p);

        // Expression depth scales how far pressure and timbre move things.
        const float depth    = p.expression;
        const float pressure = in.pressure * depth;
        const float timbre   = in.timbre * depth;

        // Oscillators: timbre pushes the shape towards a narrow pulse.
        const float shape = p.shape + timbre * 0.5f;
        osc1_.SetShape(shape);
        osc2_.SetShape(shape);
        const float detune = p.detune_cents / 1200.f;
        const float down   = Exp2Approx(-detune * 0.5f);
        const float up     = Exp2Approx(detune * 0.5f);
        const float target = PitchToRatio(in.pitch);
        const float step   = (target - ratio_) / size;

        // Filter, in octaves above 20 Hz: the pot, half key tracking, the
        // envelope (as it stood at the end of the last block), pressure and
        // timbre.
        const float octaves = p.cutoff * 10.f + (in.pitch - 60.f) / 24.f
                              + filt_env_level_ * p.env_amount * 7.f
                              + pressure * 2.f + timbre * 3.f;
        filt_.SetCutoff(20.f * std::exp2(octaves), static_cast<int>(size));
        filt_.SetResonance(p.resonance);

        // Level: strike sets it, pressure swells it.
        const float level = 0.2f * (0.35f + 0.65f * in.velocity)
                            * (1.f - 0.5f * depth + 0.5f * pressure);

        for(size_t i = 0; i < size; i++)
        {
            ratio_ += step;
            osc1_.SetFreq(ratio_ * down);
            osc2_.SetFreq(ratio_ * up);
            sub_.SetFreq(ratio_ * 0.5f);

            float x = osc1_.Process();
            x += osc2_.Process() * p.osc2_level;
            x += sub_.Process() * p.sub_level;

            filt_env_level_ = filt_env_.Process(in.gate);
            const float y   = filt_.Process(x * 0.5f);
            const float a   = amp_env_.Process(in.gate) * level;
            out_l[i] += y * a * gain_l_;
            out_r[i] += y * a * gain_r_;
        }
        ratio_ = target;
        last_level_ = level;
        last_osc2_  = p.osc2_level;
        last_sub_   = p.sub_level;
    }

    bool IsRunning() const { return amp_env_.IsRunning(); }

  private:
    void StartNote(const VoiceInput &in)
    {
        note_id_ = in.note_id;
        ratio_   = PitchToRatio(in.pitch);
        amp_env_.Retrigger(true);
        filt_env_.Retrigger(true);
        filt_env_level_ = 0.f;
        // Start the oscillators at fixed, different phases so chords and
        // repeated notes sound the same every time.
        osc1_.Reset(0.f);
        osc2_.Reset(0.33f);
        sub_.Reset(0.f);
        filt_.Reset();
    }

    void SetEnvelopes(const SynthParams &p)
    {
        amp_env_.SetAttackTime(p.attack);
        amp_env_.SetReleaseTime(p.release);
        filt_env_.SetAttackTime(p.attack);
        filt_env_.SetDecayTime(p.release);
        filt_env_.SetReleaseTime(p.release);
    }

    /** Fades the old note to silence across the block, at its pitch. */
    void RenderFade(float *out_l, float *out_r, size_t size)
    {
        for(size_t i = 0; i < size; i++)
        {
            const float fade = 1.f - static_cast<float>(i + 1) / size;
            float       x    = osc1_.Process();
            x += osc2_.Process() * last_osc2_;
            x += sub_.Process() * last_sub_;
            const float y = filt_.Process(x * 0.5f);
            const float a = amp_env_.Process(true) * last_level_ * fade;
            out_l[i] += y * a * gain_l_;
            out_r[i] += y * a * gain_r_;
        }
        filt_.FinishRamp();
    }

    /** Frequency as a fraction of the sample rate for a MIDI pitch */
    float PitchToRatio(float pitch) const
    {
        return 440.f * std::exp2((pitch - 69.f) / 12.f) / sr_;
    }

    /** 2^x for small x (detune), accurate to well under a cent */
    static float Exp2Approx(float x)
    {
        const float l = x * 0.69314718f;
        return 1.f + l * (1.f + l * (0.5f + l * 0.16666667f));
    }

    BlepOsc       osc1_, osc2_, sub_;
    Ladder        filt_;
    daisysp::Adsr amp_env_, filt_env_;
    float         sr_             = 48000.f;
    float         ratio_          = 0.f;
    float         filt_env_level_ = 0.f;
    float         gain_l_         = 0.707f;
    float         gain_r_         = 0.707f;
    uint32_t      note_id_        = 0;
    float         last_level_     = 0.f;
    float         last_osc2_      = 0.f;
    float         last_sub_       = 0.f;
};

} // namespace nectar
