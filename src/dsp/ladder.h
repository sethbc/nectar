#pragma once

#include <cmath>

namespace nectar
{
/** 4-pole (24 dB/octave) low-pass ladder filter.
 *
 *  Four zero-delay-feedback one-pole stages with the resonance feedback
 *  solved exactly each sample, so it stays in tune and stable up to
 *  self-oscillation without oversampling. A soft clipper on the input of
 *  the first stage gives the ladder's warmth and keeps self-oscillation
 *  bounded. It is cheap enough for eight voices, where DaisySP's ladder
 *  (oversampled four times, with tanh on every stage) is not.
 *
 *  The cutoff moves in a straight line across each block (SetCutoff once
 *  a block), so envelopes and expression don't zipper.
 *
 *  Plain C++ with no libDaisy, so it is tested on a computer.
 */
class Ladder
{
  public:
    void Init(float sample_rate)
    {
        sr_ = sample_rate;
        for(auto &s : s_)
            s = 0.f;
        g_ = g_target_ = Prewarp(1000.f);
        g_step_        = 0.f;
    }

    /** Sets the cutoff in Hz to reach by the end of the next block of
     *  `block_size` samples. */
    void SetCutoff(float hz, int block_size)
    {
        g_target_ = Prewarp(hz);
        g_step_   = (g_target_ - g_) / static_cast<float>(block_size);
    }

    /** Jumps straight to a cutoff, with no ramp. */
    void SetCutoffNow(float hz)
    {
        g_ = g_target_ = Prewarp(hz);
        g_step_        = 0.f;
    }

    /** Resonance from 0 to 1. Near 1 the filter self-oscillates. */
    void SetResonance(float r)
    {
        r = r < 0.f ? 0.f : r > 1.f ? 1.f : r;
        k_ = r * 4.1f;
    }

    void Reset()
    {
        for(auto &s : s_)
            s = 0.f;
    }

    float Process(float x)
    {
        g_ += g_step_;
        const float g    = g_;
        const float G    = g / (1.f + g);
        const float beta = 1.f / (1.f + g);
        const float G2   = G * G;
        const float G4   = G2 * G2;

        // Output of the cascade with the feedback loop solved for this
        // sample: y4 = G^4 u + S, with u = x - k y4.
        const float S = beta * (G * G2 * s_[0] + G2 * s_[1] + G * s_[2] + s_[3]);
        // Make up some of the bass that resonance takes away
        const float in = x * (1.f + 0.5f * k_);
        const float y4 = (G4 * in + S) / (1.f + k_ * G4);
        float       u  = SoftClip(in - k_ * y4);

        for(int i = 0; i < 4; i++)
        {
            const float v = (u - s_[i]) * G;
            const float y = v + s_[i];
            s_[i]         = y + v;
            u             = y;
        }
        return u;
    }

    /** Settles the cutoff on its target; call when a block ends early. */
    void FinishRamp()
    {
        g_      = g_target_;
        g_step_ = 0.f;
    }

  private:
    float Prewarp(float hz) const
    {
        const float max_hz = sr_ * 0.45f;
        if(hz < 10.f)
            hz = 10.f;
        if(hz > max_hz)
            hz = max_hz;
        return std::tan(3.14159265f * hz / sr_);
    }

    /** Rational tanh approximation, exact at 0 and limited to ±1 */
    static float SoftClip(float x)
    {
        if(x > 3.f)
            return 1.f;
        if(x < -3.f)
            return -1.f;
        const float x2 = x * x;
        return x * (27.f + x2) / (27.f + 9.f * x2);
    }

    float sr_       = 48000.f;
    float s_[4]     = {0.f, 0.f, 0.f, 0.f};
    float g_        = 0.f;
    float g_target_ = 0.f;
    float g_step_   = 0.f;
    float k_        = 0.f;
};

} // namespace nectar
