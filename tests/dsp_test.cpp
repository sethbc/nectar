// Host unit tests for the oscillator, the ladder filter and the pot mapping.
// Run with `make test`.
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "../src/dsp/blep_osc.h"
#include "../src/dsp/ladder.h"
#include "../src/params.h"
#include "check.h"

using nectar::BlepOsc;
using nectar::Ladder;

namespace
{
constexpr float kSr = 48000.f;
constexpr float kPi = 3.14159265f;

struct Stats
{
    float mean      = 0.f;
    float peak      = 0.f;
    int   crossings = 0; // sign changes
};

Stats RunOsc(float shape, float hz, int n)
{
    BlepOsc o;
    o.SetShape(shape);
    o.SetFreq(hz / kSr);
    Stats s;
    float prev = 0.f;
    double sum = 0.0;
    for(int i = 0; i < n; i++)
    {
        const float x = o.Process();
        sum += x;
        if(std::fabs(x) > s.peak)
            s.peak = std::fabs(x);
        if(i > 0 && ((x >= 0.f) != (prev >= 0.f)))
            s.crossings++;
        prev = x;
    }
    s.mean = static_cast<float>(sum / n);
    return s;
}

void TestOscillator()
{
    // One second at 440 Hz: two sign changes per cycle, no DC, bounded,
    // for every shape across the morph.
    for(float shape : {0.f, 0.25f, 0.5f, 0.75f, 1.f})
    {
        const Stats s = RunOsc(shape, 440.f, static_cast<int>(kSr));
        CHECK(std::abs(s.crossings - 880) <= 4);
        CHECK(std::fabs(s.mean) < 0.01f);
        CHECK(s.peak < 1.3f);
        CHECK(s.peak > 0.5f);
    }
    // High notes stay bounded and in tune too
    const Stats hi = RunOsc(0.f, 5000.f, static_cast<int>(kSr));
    CHECK(std::abs(hi.crossings - 10000) <= 10);
    CHECK(hi.peak < 1.5f);
    // Frequency past the limit is clamped, not wrapped
    BlepOsc o;
    o.SetFreq(0.9f);
    for(int i = 0; i < 1000; i++)
        CHECK(std::isfinite(o.Process()));
}

/** Gain of the filter for a sine at hz, measured after it settles */
float LadderGain(float cutoff, float res, float hz)
{
    Ladder f;
    f.Init(kSr);
    f.SetCutoffNow(cutoff);
    f.SetResonance(res);
    const int settle = static_cast<int>(kSr * 0.2f);
    const int n      = static_cast<int>(kSr * 0.2f);
    double    in_e = 0.0, out_e = 0.0;
    for(int i = 0; i < settle + n; i++)
    {
        const float x = 0.05f * std::sin(2.f * kPi * hz * i / kSr);
        const float y = f.Process(x);
        if(i >= settle)
        {
            in_e += x * x;
            out_e += y * y;
        }
    }
    return static_cast<float>(std::sqrt(out_e / in_e));
}

void TestLadder()
{
    // Passband near unity with no resonance
    CHECK(std::fabs(LadderGain(2000.f, 0.f, 100.f) - 1.f) < 0.05f);
    // Close to -12 dB at the cutoff (a 4-pole ladder with no feedback)
    const float at_fc = LadderGain(1000.f, 0.f, 1000.f);
    CHECK(at_fc > 0.2f && at_fc < 0.3f);
    // 24 dB per octave: about 3.3 octaves above cutoff is below -70 dB
    CHECK(LadderGain(500.f, 0.f, 5000.f) < 0.0005f);
    // Resonance makes a peak at the cutoff
    CHECK(LadderGain(1000.f, 0.8f, 1000.f) > 1.5f);

    // At full resonance it self-oscillates at about the cutoff, bounded
    Ladder f;
    f.Init(kSr);
    f.SetCutoffNow(1000.f);
    f.SetResonance(1.f);
    float peak = 0.f, prev = 0.f;
    int   crossings = 0;
    f.Process(0.1f); // a small kick
    for(int i = 0; i < static_cast<int>(kSr); i++)
    {
        const float y = f.Process(0.f);
        CHECK(std::isfinite(y));
        if(i > kSr / 2)
        {
            peak = std::fmax(peak, std::fabs(y));
            if((y >= 0.f) != (prev >= 0.f))
                crossings++;
        }
        prev = y;
    }
    CHECK(peak > 0.05f && peak < 2.f);
    // Half a second at about 1 kHz is about 1000 sign changes
    CHECK(crossings > 850 && crossings < 1100);

    // Loud noise into full resonance with the cutoff sweeping stays finite
    Ladder g;
    g.Init(kSr);
    g.SetResonance(1.f);
    std::srand(1);
    for(int block = 0; block < 1000; block++)
    {
        g.SetCutoff(20.f + (block % 100) * 200.f, 48);
        for(int i = 0; i < 48; i++)
        {
            const float x = 4.f * (std::rand() / (float)RAND_MAX - 0.5f);
            CHECK(std::isfinite(g.Process(x)));
        }
    }
}

void TestPotMapping()
{
    float pots[nectar::kNumPots] = {};
    nectar::SynthParams p = nectar::ParamsFromPots(pots);
    CHECK(p.osc2_level == 0.f && p.sub_level == 0.f);
    CHECK(std::fabs(p.attack - 0.001f) < 1e-6f);

    pots[nectar::kPotThickness] = 0.25f;
    p = nectar::ParamsFromPots(pots);
    CHECK(p.osc2_level == 1.f && p.sub_level == 0.f);
    pots[nectar::kPotThickness] = 1.f;
    pots[nectar::kPotAttack]    = 1.f;
    pots[nectar::kPotRelease]   = 1.f;
    p = nectar::ParamsFromPots(pots);
    CHECK(p.sub_level == 1.f && std::fabs(p.detune_cents - 30.f) < 1e-4f);
    CHECK(std::fabs(p.attack - 4.f) < 1e-4f);
    CHECK(std::fabs(p.release - 8.f) < 1e-4f);
}

} // namespace

int main()
{
    TestOscillator();
    TestLadder();
    TestPotMapping();
    return Report("DSP");
}
