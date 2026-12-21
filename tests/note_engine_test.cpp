// Host unit tests for nectar::NoteEngine. Run with `make test`.
//
// The message streams copy what an Osmose sends in MPE mode: a lower zone
// with 15 member channels, one channel per note, ±48 semitone bend, the
// note's initial touch on channel pressure before the note-on, and CC74
// starting from 0.
#include <cmath>

#include "../src/note_engine.h"
#include "check.h"

using nectar::InputMode;
using nectar::MidiMessage;
using Engine = nectar::NoteEngine<8>;

namespace
{
bool Near(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) < eps;
}

/** The voice playing (channel, note) with its key down, or -1. */
int Find(const Engine &e, int ch, int note)
{
    for(size_t i = 0; i < Engine::kNumVoices; i++)
    {
        const auto &v = e.GetVoice(i);
        if(v.Gate() && v.channel == ch && v.note == note)
            return static_cast<int>(i);
    }
    return -1;
}

/** Sends RPN (msb, lsb) = value on a channel, as controllers do. */
void SendRpn(Engine &e, uint8_t ch, uint8_t lsb, uint8_t data_msb)
{
    e.Process(MidiMessage::Cc(ch, 101, 0));
    e.Process(MidiMessage::Cc(ch, 100, lsb));
    e.Process(MidiMessage::Cc(ch, 6, data_msb));
    e.Process(MidiMessage::Cc(ch, 101, 127));
    e.Process(MidiMessage::Cc(ch, 100, 127));
}

/** Plays a note the way an MPE controller does: expression first. */
void MpeNoteOn(Engine &e, uint8_t ch, uint8_t note, uint8_t vel, uint8_t z)
{
    e.Process(MidiMessage::Bend(ch, 0));
    e.Process(MidiMessage::Cc(ch, 74, 0));
    e.Process(MidiMessage::Pressure(ch, z));
    e.Process(MidiMessage::NoteOn(ch, note, vel));
}

void TestBendNormalization()
{
    CHECK(Near(Engine::NormalizeBend(0), 0.f));
    CHECK(Near(Engine::NormalizeBend(8191), 1.f, 1e-6f));
    CHECK(Near(Engine::NormalizeBend(-8192), -1.f, 1e-6f));
    CHECK(Near(Engine::NormalizeBend(4096), 0.5f));
}

void TestDefaultZoneAndIndependentBends()
{
    Engine e;
    // A three-note chord, one note per member channel
    MpeNoteOn(e, 1, 60, 100, 40);
    MpeNoteOn(e, 2, 64, 100, 40);
    MpeNoteOn(e, 3, 67, 100, 40);
    CHECK(e.HeldVoices() == 3);
    const int a = Find(e, 1, 60), b = Find(e, 2, 64), c = Find(e, 3, 67);
    CHECK(a >= 0 && b >= 0 && c >= 0);

    // Bend only the middle note up a whole tone: 2/48 of full scale
    const int16_t whole_tone = static_cast<int16_t>(8191.f * 2.f / 48.f + 0.5f);
    e.Process(MidiMessage::Bend(2, whole_tone));
    CHECK(Near(e.Pitch(a), 60.f));
    CHECK(Near(e.Pitch(b), 66.f, 0.01f));
    CHECK(Near(e.Pitch(c), 67.f));

    // Full-scale bends land exactly on ±48 semitones
    e.Process(MidiMessage::Bend(1, 8191));
    e.Process(MidiMessage::Bend(3, -8192));
    CHECK(Near(e.Pitch(a), 108.f));
    CHECK(Near(e.Pitch(c), 19.f));
}

void TestPressureAndTimbrePerNote()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 90, 0);
    MpeNoteOn(e, 2, 62, 90, 0);
    const int a = Find(e, 1, 60), b = Find(e, 2, 62);
    e.Process(MidiMessage::Pressure(1, 127));
    e.Process(MidiMessage::Cc(2, 74, 127));
    CHECK(Near(e.Pressure(a), 1.f));
    CHECK(Near(e.Pressure(b), 0.f));
    CHECK(Near(e.GetVoice(a).timbre, 0.f));
    CHECK(Near(e.GetVoice(b).timbre, 1.f));
    CHECK(Near(e.GetVoice(a).velocity, 90 / 127.f));
}

void TestExpressionBeforeNoteOnIsKept()
{
    Engine e;
    // The Osmose sends the initial touch as pressure before the note-on
    e.Process(MidiMessage::Bend(4, -4096));
    e.Process(MidiMessage::Pressure(4, 64));
    e.Process(MidiMessage::Cc(4, 74, 20));
    e.Process(MidiMessage::NoteOn(4, 70, 80));
    const int v = Find(e, 4, 70);
    CHECK(v >= 0);
    CHECK(Near(e.Pitch(v), 70.f - 24.f, 0.01f));
    CHECK(Near(e.Pressure(v), 64 / 127.f));
    CHECK(Near(e.GetVoice(v).timbre, 20 / 127.f));
}

void TestReleasedNoteKeepsItsValues()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 50);
    const int v = Find(e, 1, 60);
    e.Process(MidiMessage::Bend(1, 2000));
    const float pitch = e.Pitch(v);
    e.Process(MidiMessage::NoteOff(1, 60, 30));
    CHECK(!e.GetVoice(v).Gate());
    CHECK(Near(e.GetVoice(v).release_velocity, 30 / 127.f));
    // The controller reuses channel 1 for the next note: the release tail
    // of the first note must not jump.
    e.Process(MidiMessage::Bend(1, 0));
    e.Process(MidiMessage::Pressure(1, 0));
    CHECK(Near(e.Pitch(v), pitch));
}

void TestManagerChannel()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    MpeNoteOn(e, 2, 64, 100, 0);
    const int a = Find(e, 1, 60), b = Find(e, 2, 64);
    // Master bend: ±2 semitones on channel 1, moves every note
    e.Process(MidiMessage::Bend(0, 8191));
    CHECK(Near(e.Pitch(a), 62.f));
    CHECK(Near(e.Pitch(b), 66.f));
    // Combined with a per-note bend
    e.Process(MidiMessage::Bend(2, -8192));
    CHECK(Near(e.Pitch(b), 64.f - 48.f + 2.f));
    // Mod wheel is zone-wide
    e.Process(MidiMessage::Cc(0, 1, 127));
    CHECK(Near(e.Mod(a), 1.f) && Near(e.Mod(b), 1.f));
    // Zone-wide pressure adds to each note's own
    e.Process(MidiMessage::Pressure(2, 64));
    e.Process(MidiMessage::Pressure(0, 32));
    CHECK(Near(e.Pressure(b), 96 / 127.f));
    CHECK(Near(e.Pressure(a), 32 / 127.f));
}

void TestBendRangeRpn()
{
    Engine e;
    // Member bend range set on any member channel applies to the zone
    SendRpn(e, 3, 0, 24);
    // Manager range to 12 semitones
    SendRpn(e, 0, 0, 12);
    MpeNoteOn(e, 1, 60, 100, 0);
    const int v = Find(e, 1, 60);
    e.Process(MidiMessage::Bend(1, 8191));
    CHECK(Near(e.Pitch(v), 84.f));
    e.Process(MidiMessage::Bend(0, -8192));
    CHECK(Near(e.Pitch(v), 72.f));
    // Cents in the data LSB
    e.Process(MidiMessage::Cc(5, 101, 0));
    e.Process(MidiMessage::Cc(5, 100, 0));
    e.Process(MidiMessage::Cc(5, 6, 1));
    e.Process(MidiMessage::Cc(5, 38, 50));
    CHECK(Near(e.GetZone(0).member_range, 1.5f));
    // Data entry with no RPN selected, or with an NRPN, changes nothing
    e.Process(MidiMessage::Cc(5, 101, 127));
    e.Process(MidiMessage::Cc(5, 100, 127));
    e.Process(MidiMessage::Cc(5, 6, 7));
    CHECK(Near(e.GetZone(0).member_range, 1.5f));
    e.Process(MidiMessage::Cc(5, 101, 0));
    e.Process(MidiMessage::Cc(5, 100, 0));
    e.Process(MidiMessage::Cc(5, 99, 1));
    e.Process(MidiMessage::Cc(5, 6, 9));
    CHECK(Near(e.GetZone(0).member_range, 1.5f));
}

void TestMcm()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    SendRpn(e, 1, 0, 12);
    // A lower zone of 7 members and an upper zone of 7 members
    SendRpn(e, 0, 6, 7);
    CHECK(e.HeldVoices() == 0); // an MCM stops every note
    CHECK(e.GetZone(0).members == 7);
    CHECK(Near(e.GetZone(0).member_range, 48.f)); // ranges back to default
    SendRpn(e, 15, 6, 7);
    CHECK(e.GetZone(1).members == 7);
    CHECK(e.GetZone(0).members == 7);

    MpeNoteOn(e, 7, 60, 100, 0);  // lower member
    MpeNoteOn(e, 8, 62, 100, 0);  // upper member (8 to 14)
    MpeNoteOn(e, 14, 64, 100, 0); // upper member
    const int lo = Find(e, 7, 60), up = Find(e, 8, 62);
    CHECK(lo >= 0 && up >= 0 && Find(e, 14, 64) >= 0);
    CHECK(e.GetVoice(lo).zone == 0 && e.GetVoice(up).zone == 1);
    // Master bend of the upper zone (channel 16) leaves the lower zone alone
    e.Process(MidiMessage::Bend(15, 8191));
    CHECK(Near(e.Pitch(lo), 60.f));
    CHECK(Near(e.Pitch(up), 64.f));

    // Growing the lower zone to 10 shrinks the upper zone to 4
    SendRpn(e, 0, 6, 10);
    CHECK(e.GetZone(0).members == 10);
    CHECK(e.GetZone(1).members == 4);
    // Lower zone 15 turns the upper zone off
    SendRpn(e, 0, 6, 15);
    CHECK(e.GetZone(1).members == 0);
    // Turning both zones off falls back to a plain keyboard
    SendRpn(e, 0, 6, 0);
    e.Process(MidiMessage::NoteOn(0, 60, 100));
    e.Process(MidiMessage::NoteOn(0, 64, 100));
    const int a = Find(e, 0, 60), b = Find(e, 0, 64);
    CHECK(a >= 0 && b >= 0);
    e.Process(MidiMessage::Bend(0, 8191));
    CHECK(Near(e.Pitch(a), 62.f) && Near(e.Pitch(b), 66.f));
}

void TestChannelsOutsideZonesAreIgnored()
{
    Engine e;
    SendRpn(e, 0, 6, 3); // members on channels 2-4 (indices 1-3)
    e.Process(MidiMessage::NoteOn(9, 60, 100));
    CHECK(e.HeldVoices() == 0);
    e.Process(MidiMessage::NoteOn(3, 60, 100));
    CHECK(e.HeldVoices() == 1);
}

void TestSameNoteOnTwoChannels()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    MpeNoteOn(e, 2, 60, 100, 0);
    CHECK(e.HeldVoices() == 2);
    const int a = Find(e, 1, 60), b = Find(e, 2, 60);
    CHECK(a != b);
    e.Process(MidiMessage::Bend(2, 8191));
    CHECK(Near(e.Pitch(a), 60.f));
    e.Process(MidiMessage::NoteOff(2, 60));
    CHECK(Find(e, 1, 60) == a);
    CHECK(Find(e, 2, 60) < 0);
}

void TestVoiceStealing()
{
    Engine e;
    for(int i = 0; i < 8; i++)
        MpeNoteOn(e, 1 + i, 60 + i, 100, 0);
    CHECK(e.HeldVoices() == 8);
    // All held: the ninth note takes the oldest (channel 1, note 60)
    const int oldest = Find(e, 1, 60);
    const uint32_t id = e.GetVoice(oldest).note_id;
    MpeNoteOn(e, 9, 80, 100, 0);
    CHECK(Find(e, 1, 60) < 0);
    CHECK(Find(e, 9, 80) == oldest);
    CHECK(e.GetVoice(oldest).note_id != id);

    // A released voice is taken before a held one, oldest release first
    e.Process(MidiMessage::NoteOff(5, 64));
    e.Process(MidiMessage::NoteOff(3, 62));
    const int r1 = static_cast<int>(
        [&] {
            for(size_t i = 0; i < 8; i++)
                if(e.GetVoice(i).channel == 5 && e.GetVoice(i).note == 64)
                    return i;
            return size_t(0);
        }());
    MpeNoteOn(e, 10, 90, 100, 0);
    CHECK(Find(e, 10, 90) == r1);

    // A silent voice is taken before a still-sounding released one
    e.Process(MidiMessage::NoteOff(2, 61));
    const int r2 = static_cast<int>(
        [&] {
            for(size_t i = 0; i < 8; i++)
                if(e.GetVoice(i).channel == 3 && e.GetVoice(i).note == 62)
                    return i;
            return size_t(0);
        }());
    // Voice for (3, 62) is released earlier but still sounding; the one for
    // (2, 61) has gone silent.
    int silent = -1;
    for(size_t i = 0; i < 8; i++)
        if(e.GetVoice(i).channel == 2 && e.GetVoice(i).note == 61)
            silent = static_cast<int>(i);
    for(size_t i = 0; i < 8; i++)
        e.SetSounding(i, static_cast<int>(i) != silent);
    MpeNoteOn(e, 11, 91, 100, 0);
    CHECK(Find(e, 11, 91) == silent);
    CHECK(silent != r2);
}

void TestRetriggerSameKey()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    const int v = Find(e, 1, 60);
    const uint32_t id = e.GetVoice(v).note_id;
    e.Process(MidiMessage::NoteOn(1, 60, 50));
    CHECK(e.HeldVoices() == 1);
    CHECK(Find(e, 1, 60) == v);
    CHECK(e.GetVoice(v).note_id != id);
}

void TestSustain()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    e.Process(MidiMessage::Cc(0, 64, 127)); // pedal on the manager channel
    e.Process(MidiMessage::NoteOff(1, 60));
    CHECK(e.HeldVoices() == 1);
    const int v = Find(e, 1, 60);
    CHECK(v >= 0 && e.GetVoice(v).sustained);
    // A sustained note still follows its channel
    e.Process(MidiMessage::Bend(1, 8191));
    CHECK(Near(e.Pitch(v), 108.f));
    e.Process(MidiMessage::Cc(0, 64, 0));
    CHECK(e.HeldVoices() == 0);
}

void TestNoteOnVelocityZero()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    e.Process(MidiMessage::NoteOn(1, 60, 0));
    CHECK(e.HeldVoices() == 0);
}

void TestAllNotesOff()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    MpeNoteOn(e, 2, 62, 100, 0);
    e.Process(MidiMessage::Cc(1, 123, 0)); // on a member: that channel only
    CHECK(e.HeldVoices() == 1);
    e.Process(MidiMessage::Cc(0, 123, 0)); // on the manager: the zone
    CHECK(e.HeldVoices() == 0);
}

void TestResetAllControllers()
{
    Engine e;
    MpeNoteOn(e, 1, 60, 100, 0);
    const int v = Find(e, 1, 60);
    e.Process(MidiMessage::Bend(1, 8191));
    e.Process(MidiMessage::Pressure(1, 100));
    e.Process(MidiMessage::Cc(1, 121, 0));
    CHECK(Near(e.Pitch(v), 60.f));
    CHECK(Near(e.Pressure(v), 0.f));
}

void TestPlainMode()
{
    Engine e;
    e.SetMode(InputMode::kPlain);
    e.SetPlainChannel(0);
    e.Process(MidiMessage::NoteOn(0, 60, 100));
    e.Process(MidiMessage::NoteOn(0, 67, 100));
    e.Process(MidiMessage::NoteOn(5, 72, 100)); // other channel: ignored
    CHECK(e.HeldVoices() == 2);
    const int a = Find(e, 0, 60), b = Find(e, 0, 67);
    // One bend for every note, ±2 by default
    e.Process(MidiMessage::Bend(0, 8191));
    CHECK(Near(e.Pitch(a), 62.f) && Near(e.Pitch(b), 69.f));
    // RPN 0 sets the plain bend range
    SendRpn(e, 0, 0, 12);
    CHECK(Near(e.Pitch(a), 72.f));
    // Poly aftertouch reaches one note
    e.Process(MidiMessage::PolyPressure(0, 67, 127));
    CHECK(Near(e.Pressure(b), 1.f) && Near(e.Pressure(a), 0.f));
    // Channel pressure reaches all of them
    e.Process(MidiMessage::Pressure(0, 64));
    CHECK(Near(e.Pressure(a), 64 / 127.f) && Near(e.Pressure(b), 64 / 127.f));
    // Bend also moves a released note's tail
    e.Process(MidiMessage::NoteOff(0, 60));
    e.Process(MidiMessage::Bend(0, 0));
    CHECK(Near(e.Pitch(a), 60.f));
    // Sustain on the same channel
    e.Process(MidiMessage::Cc(0, 64, 127));
    e.Process(MidiMessage::NoteOff(0, 67));
    CHECK(e.HeldVoices() == 1);
    e.Process(MidiMessage::Cc(0, 64, 0));
    CHECK(e.HeldVoices() == 0);
    // Omni
    e.SetPlainChannel(-1);
    e.Process(MidiMessage::NoteOn(9, 50, 100));
    CHECK(e.HeldVoices() == 1);
}

void TestOsmoseGlissando()
{
    // A slide from C4 up an octave on one finger, in 49 steps, while two
    // other fingers hold a chord: only the sliding note moves.
    Engine e;
    MpeNoteOn(e, 1, 48, 100, 60);
    MpeNoteOn(e, 2, 55, 100, 60);
    MpeNoteOn(e, 3, 60, 100, 60);
    const int a = Find(e, 1, 48), b = Find(e, 2, 55), c = Find(e, 3, 60);
    for(int i = 0; i <= 48; i++)
    {
        const float   semis = 12.f * i / 48.f;
        const int16_t bend
            = static_cast<int16_t>(std::lround(semis / 48.f * 8191.f));
        e.Process(MidiMessage::Bend(3, bend));
        e.Process(MidiMessage::Pressure(3, 60 + i));
        e.Process(MidiMessage::Cc(3, 74, i * 2));
        CHECK(Near(e.Pitch(c), 60.f + semis, 0.01f));
    }
    CHECK(Near(e.Pitch(a), 48.f) && Near(e.Pitch(b), 55.f));
    CHECK(Near(e.Pressure(a), 60 / 127.f));
    CHECK(Near(e.Pressure(c), 108 / 127.f));
    CHECK(Near(e.GetVoice(c).timbre, 96 / 127.f));
}

} // namespace

int main()
{
    TestBendNormalization();
    TestDefaultZoneAndIndependentBends();
    TestPressureAndTimbrePerNote();
    TestExpressionBeforeNoteOnIsKept();
    TestReleasedNoteKeepsItsValues();
    TestManagerChannel();
    TestBendRangeRpn();
    TestMcm();
    TestChannelsOutsideZonesAreIgnored();
    TestSameNoteOnTwoChannels();
    TestVoiceStealing();
    TestRetriggerSameKey();
    TestSustain();
    TestNoteOnVelocityZero();
    TestAllNotesOff();
    TestResetAllControllers();
    TestPlainMode();
    TestOsmoseGlissando();
    return Report("note engine");
}
