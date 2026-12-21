#pragma once

namespace nectar
{
/** The 8 pots, one job each (0-based). See docs/controls.md. */
enum Pot
{
    kPotShape      = 0, // oscillator shape: saw, square, narrow pulse
    kPotThickness  = 1, // oscillator 2 level and detune, then the sub
    kPotCutoff     = 2, // filter cutoff
    kPotResonance  = 3, // filter resonance
    kPotEnvAmount  = 4, // filter envelope amount
    kPotAttack     = 5, // attack of both envelopes
    kPotRelease    = 6, // filter decay and both releases
    kPotExpression = 7, // how far pressure and timbre move the sound
    kNumPots       = 8,
};

/** Sound settings shared by every voice. */
struct SynthParams
{
    float shape        = 0.f;   // 0 saw, 0.5 square, 1 narrow pulse
    float osc2_level   = 0.f;   // 0 to 1
    float detune_cents = 0.f;   // spread between oscillators 1 and 2
    float sub_level    = 0.f;   // 0 to 1
    float cutoff       = 0.5f;  // 0 to 1, 20 Hz to 20 kHz
    float resonance    = 0.f;   // 0 to 1, self-oscillates near 1
    float env_amount   = 0.f;   // 0 to 1, up to 7 octaves
    float attack       = 0.005f; // seconds
    float release      = 0.3f;   // seconds
    float expression   = 1.f;   // 0 to 1
};

/** Pot value to seconds, on a cubic curve so short times get most of the
 *  travel. */
inline float PotToTime(float v, float min_s, float max_s)
{
    return min_s + (max_s - min_s) * v * v * v;
}

/** Maps the 8 pot values (0 to 1) to the sound. */
inline SynthParams ParamsFromPots(const float pots[kNumPots])
{
    SynthParams p;
    p.shape = pots[kPotShape];

    // Thickness: the first quarter fades oscillator 2 in, the whole turn
    // detunes it up to 30 cents, and the second half brings in the sub.
    const float t  = pots[kPotThickness];
    p.osc2_level   = t * 4.f > 1.f ? 1.f : t * 4.f;
    p.detune_cents = t * 30.f;
    p.sub_level    = t > 0.5f ? (t - 0.5f) * 2.f : 0.f;

    p.cutoff     = pots[kPotCutoff];
    p.resonance  = pots[kPotResonance];
    p.env_amount = pots[kPotEnvAmount];
    p.attack     = PotToTime(pots[kPotAttack], 0.001f, 4.f);
    p.release    = PotToTime(pots[kPotRelease], 0.005f, 8.f);
    p.expression = pots[kPotExpression];
    return p;
}

} // namespace nectar
