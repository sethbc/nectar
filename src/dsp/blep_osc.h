#pragma once

namespace nectar
{
/** Band-limited oscillator whose shape morphs from saw to square to a
 *  narrow pulse, using PolyBLEP corrections at each step in the waveform.
 *
 *  Shape 0 is a saw, 0.5 a square, and 1 a 10% pulse. Between 0 and 0.5 a
 *  second, half-period-shifted saw is mixed in until the even harmonics
 *  cancel into a square; above 0.5 the pulse narrows.
 *
 *  Plain C++ with no libDaisy, so it is tested on a computer.
 */
class BlepOsc
{
  public:
    /** Sets the frequency as a fraction of the sample rate (f / sr). It is
     *  kept below 0.45 so the corrections stay valid. */
    void SetFreq(float freq_over_sr)
    {
        dt_ = freq_over_sr < 0.f ? 0.f
              : freq_over_sr > 0.45f ? 0.45f
                                     : freq_over_sr;
    }

    void SetShape(float shape)
    {
        shape_ = shape < 0.f ? 0.f : shape > 1.f ? 1.f : shape;
    }

    void Reset(float phase = 0.f) { phase_ = phase; }

    float Phase() const { return phase_; }

    float Process()
    {
        // Built from two saws: saw(t) - m * saw(t + offset). With m = 0 it
        // is a saw; with m = 1 and offset 0.5 it is a square; moving the
        // offset towards 0.9 narrows it into a 10% pulse. Each saw has no
        // DC, so neither does the mix, and the fundamental never drops out
        // part-way through the morph.
        float m, offset;
        if(shape_ < 0.5f)
        {
            m      = shape_ * 2.f;
            offset = 0.5f;
        }
        else
        {
            m      = 1.f;
            offset = 0.5f + (shape_ - 0.5f) * 0.8f; // 0.5 to 0.9
        }

        float out = Saw(phase_);
        if(m > 0.f)
        {
            float t2 = phase_ + offset;
            if(t2 >= 1.f)
                t2 -= 1.f;
            out -= m * Saw(t2);
            // A narrow pulse with no DC peaks at 2 * offset: scale it to 1
            out *= 1.f / (1.f + (offset - 0.5f) * 2.f);
        }

        phase_ += dt_;
        if(phase_ >= 1.f)
            phase_ -= 1.f;
        return out;
    }

  private:
    float Saw(float t) const { return 2.f * t - 1.f - Blep(t, dt_); }

    /** PolyBLEP residual for a step at phase 0, given phase t and step dt */
    static float Blep(float t, float dt)
    {
        if(dt <= 0.f)
            return 0.f;
        if(t < dt)
        {
            t /= dt;
            return t + t - t * t - 1.f;
        }
        if(t > 1.f - dt)
        {
            t = (t - 1.f) / dt;
            return t * t + t + t + 1.f;
        }
        return 0.f;
    }

    float phase_ = 0.f;
    float dt_    = 0.f;
    float shape_ = 0.f;
};

} // namespace nectar
