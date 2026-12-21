#pragma once

#include <cstddef>
#include <cstdint>

#include "midi_message.h"

namespace nectar
{
/** How incoming MIDI is read. */
enum class InputMode : uint8_t
{
    kMpe,   // MPE zones: each note on its own channel
    kPlain, // an ordinary keyboard: one channel (or omni), shared bend
};

/** One MPE zone. The lower zone's manager is channel 1 (index 0) and its
 *  members are the channels just above it; the upper zone's manager is
 *  channel 16 (index 15) and its members are the channels just below it.
 */
struct Zone
{
    int   members       = 0;   // member channels; 0 means the zone is off
    float member_range  = 48.f; // per-note bend range, semitones
    float manager_range = 2.f;  // zone-wide bend range, semitones
    float manager_bend  = 0.f;  // -1 to 1
    float pressure      = 0.f;  // zone-wide channel pressure, 0 to 1
    float mod           = 0.f;  // CC1, 0 to 1
    bool  sustain       = false;
};

/** What one voice is playing. The renderer reads these every block. */
struct Voice
{
    bool     key_down  = false; // the key is held
    bool     sustained = false; // the key was released with sustain down
    uint8_t  channel   = 0;
    uint8_t  note      = 0;
    int8_t   zone      = -1; // 0 lower, 1 upper, -1 not in a zone (plain)
    float    velocity  = 0.f; // strike, 0 to 1
    float    release_velocity = 0.f; // lift, 0 to 1
    float    bend      = 0.f; // this note's own bend, -1 to 1
    float    pressure  = 0.f; // this note's own pressure, 0 to 1
    float    timbre    = 0.f; // this note's CC74, 0 to 1
    uint32_t note_id   = 0;   // changes at every note start, steals included
    uint32_t started   = 0;   // event clock at note-on
    uint32_t released  = 0;   // event clock at note-off

    bool Gate() const { return key_down || sustained; }
};

/** Turns a MIDI stream into the state of N voices, with full MPE support.
 *
 *  - Zones come from the MPE Configuration Message (RPN 6). Until one
 *    arrives, Nectar assumes a lower zone with 15 member channels.
 *  - Bend ranges come from RPN 0: one for the member channels and one for
 *    the manager channel of each zone (defaults ±48 and ±2 semitones).
 *  - Bend, pressure and CC74 are kept per channel, and a note copies its
 *    channel's values when it starts, so values sent just before the
 *    note-on aren't lost. After that, a channel's messages move only the
 *    notes held on that channel. A released note keeps its last values, so
 *    a controller can reuse the channel without disturbing the release.
 *  - Notes are matched by channel and note number.
 *
 *  Process() and the renderer must run in the same context (the firmware
 *  calls both from the audio callback).
 */
template <size_t N>
class NoteEngine
{
  public:
    static constexpr size_t kNumVoices      = N;
    static constexpr float  kDefaultMember  = 48.f;
    static constexpr float  kDefaultManager = 2.f;
    static constexpr float  kDefaultPlain   = 2.f;

    NoteEngine() { Reset(); }

    void Reset()
    {
        for(auto &v : voices_)
            v = Voice{};
        for(auto &s : sounding_)
            s = false;
        for(auto &c : channels_)
            ResetChannel(c);
        zones_[0] = Zone{};
        zones_[1] = Zone{};
        zones_[0].members = 15;
        plain_range_      = kDefaultPlain;
        plain_mod_        = 0.f;
        plain_sustain_    = false;
        clock_            = 0;
        next_id_          = 0;
    }

    // --- Settings ---------------------------------------------------------

    void      SetMode(InputMode mode) { AllNotesOff(); mode_ = mode; }
    InputMode Mode() const { return mode_; }

    /** Plain mode only: the channel to listen to (0-15), or -1 for all. */
    void SetPlainChannel(int ch) { plain_channel_ = ch; }

    /** CC74's value before a channel has sent one, 0 to 1. */
    void SetTimbreDefault(float t) { timbre_default_ = t; }

    // --- Input ------------------------------------------------------------

    void Process(const MidiMessage &m)
    {
        if(m.channel > 15)
            return;
        Route r = RouteOf(m.channel);
        if(r.kind == Route::kIgnore)
        {
            // Channels 1 and 16 must always hear RPNs, so an MCM can turn
            // their zone on even when it is off.
            if(mode_ != InputMode::kMpe || !IsRpnCc(m)
               || (m.channel != 0 && m.channel != 15))
                return;
            r = {Route::kManager, static_cast<int8_t>(m.channel == 0 ? 0 : 1)};
        }

        ChannelState &cs = channels_[m.channel];
        using T          = MidiMessage::Type;
        switch(m.type)
        {
            case T::kNoteOn:
                if(m.data1 == 0)
                    NoteOff(m.channel, m.data0, 64, r);
                else
                    NoteOn(m.channel, m.data0, m.data1, r);
                break;
            case T::kNoteOff: NoteOff(m.channel, m.data0, m.data1, r); break;
            case T::kPitchBend:
            {
                const float b = NormalizeBend(m.bend);
                cs.bend       = b;
                if(r.kind == Route::kManager)
                    zones_[r.zone].manager_bend = b;
                else
                    ForChannelVoices(m.channel, [b](Voice &v) { v.bend = b; });
                break;
            }
            case T::kChannelPressure:
            {
                const float p = m.data0 / 127.f;
                cs.pressure   = p;
                if(r.kind == Route::kManager)
                    zones_[r.zone].pressure = p;
                else
                    ForChannelVoices(m.channel,
                                     [p](Voice &v) { v.pressure = p; });
                break;
            }
            case T::kPolyPressure:
            {
                const float p = m.data1 / 127.f;
                for(auto &v : voices_)
                    if(v.Gate() && v.channel == m.channel
                       && v.note == m.data0)
                        v.pressure = p;
                break;
            }
            case T::kControlChange: ControlChange(m.channel, m.data0, m.data1, r);
                break;
            default: break;
        }
    }

    /** Releases every note at once, as if every key were let go with the
     *  sustain pedal up. */
    void AllNotesOff()
    {
        for(auto &v : voices_)
        {
            if(v.Gate())
                v.released = ++clock_;
            v.key_down  = false;
            v.sustained = false;
        }
    }

    // --- Output -----------------------------------------------------------

    const Voice &GetVoice(size_t i) const { return voices_[i]; }
    const Zone  &GetZone(int z) const { return zones_[z]; }

    /** The renderer reports whether each voice still makes sound (its
     *  envelope is running), so the allocator can reuse silent voices first.
     */
    void SetSounding(size_t i, bool sounding) { sounding_[i] = sounding; }

    /** Pitch of voice i in semitones (MIDI note numbers), bends included. */
    float Pitch(size_t i) const
    {
        const Voice &v = voices_[i];
        if(v.zone < 0)
            return v.note + v.bend * plain_range_;
        const Zone &z = zones_[v.zone];
        return v.note + v.bend * z.member_range
               + z.manager_bend * z.manager_range;
    }

    /** Pressure of voice i, its own plus its zone's, 0 to 1. */
    float Pressure(size_t i) const
    {
        const Voice &v = voices_[i];
        float        p = v.pressure;
        if(v.zone >= 0)
            p += zones_[v.zone].pressure;
        return p > 1.f ? 1.f : p;
    }

    /** Mod wheel for voice i, 0 to 1. */
    float Mod(size_t i) const
    {
        const Voice &v = voices_[i];
        return v.zone >= 0 ? zones_[v.zone].mod : plain_mod_;
    }

    float PlainBendRange() const { return plain_range_; }

    int HeldVoices() const
    {
        int n = 0;
        for(const auto &v : voices_)
            n += v.Gate() ? 1 : 0;
        return n;
    }

    /** Converts a 14-bit bend (-8192 to 8191) to -1 to 1, so that both
     *  extremes reach exactly the full bend range. */
    static float NormalizeBend(int16_t b)
    {
        return b < 0 ? b / 8192.f : b / 8191.f;
    }

  private:
    struct ChannelState
    {
        float   bend     = 0.f;
        float   pressure = 0.f;
        float   timbre   = 0.5f;
        uint8_t rpn_msb  = 127; // 127/127 is the null RPN
        uint8_t rpn_lsb  = 127;
        uint8_t data_msb = 0;
    };

    struct Route
    {
        enum Kind
        {
            kIgnore,
            kManager,
            kMember,
            kPlain,
        } kind;
        int8_t zone; // 0 lower, 1 upper, -1 plain
    };

    Route RouteOf(uint8_t ch) const
    {
        if(mode_ == InputMode::kPlain || !AnyZone())
        {
            if(plain_channel_ >= 0 && ch != plain_channel_)
                return {Route::kIgnore, -1};
            return {Route::kPlain, -1};
        }
        const Zone &lo = zones_[0];
        const Zone &up = zones_[1];
        if(lo.members > 0)
        {
            if(ch == 0)
                return {Route::kManager, 0};
            if(ch <= lo.members)
                return {Route::kMember, 0};
        }
        if(up.members > 0)
        {
            if(ch == 15)
                return {Route::kManager, 1};
            if(ch >= 15 - up.members)
                return {Route::kMember, 1};
        }
        return {Route::kIgnore, -1};
    }

    static bool IsRpnCc(const MidiMessage &m)
    {
        if(m.type != MidiMessage::Type::kControlChange)
            return false;
        switch(m.data0)
        {
            case 6:
            case 38:
            case 98:
            case 99:
            case 100:
            case 101: return true;
            default: return false;
        }
    }

    bool AnyZone() const { return zones_[0].members > 0 || zones_[1].members > 0; }

    void ResetChannel(ChannelState &c)
    {
        c          = ChannelState{};
        c.timbre   = timbre_default_;
    }

    template <typename F>
    void ForChannelVoices(uint8_t ch, F f)
    {
        // In MPE a released note keeps its values; with a plain keyboard the
        // bend and pressure move release tails too, as on any synth.
        const bool plain = mode_ == InputMode::kPlain || !AnyZone();
        for(auto &v : voices_)
            if(v.channel == ch && (plain || v.Gate()))
                f(v);
    }

    void NoteOn(uint8_t ch, uint8_t note, uint8_t vel, Route r)
    {
        // The same key on the same channel again: retrigger its voice.
        int idx = -1;
        for(size_t i = 0; i < N; i++)
            if(voices_[i].Gate() && voices_[i].channel == ch
               && voices_[i].note == note)
                idx = static_cast<int>(i);
        if(idx < 0)
            idx = Allocate();

        const ChannelState &cs = channels_[ch];
        Voice              &v  = voices_[idx];
        v.key_down             = true;
        v.sustained            = false;
        v.channel              = ch;
        v.note                 = note;
        v.zone                 = r.zone;
        v.velocity             = vel / 127.f;
        v.release_velocity     = 0.f;
        // A note on a manager channel has no bend of its own: the manager
        // bend already reaches it through its zone.
        v.bend      = r.kind == Route::kManager ? 0.f : cs.bend;
        v.pressure  = r.kind == Route::kManager ? 0.f : cs.pressure;
        v.timbre    = cs.timbre;
        v.note_id   = ++next_id_;
        v.started   = ++clock_;
        sounding_[idx] = true;
    }

    void NoteOff(uint8_t ch, uint8_t note, uint8_t vel, Route r)
    {
        // If the same key is somehow held twice, release the older one.
        int idx = -1;
        for(size_t i = 0; i < N; i++)
        {
            const Voice &v = voices_[i];
            if(v.key_down && v.channel == ch && v.note == note
               && (idx < 0 || v.started < voices_[idx].started))
                idx = static_cast<int>(i);
        }
        if(idx < 0)
            return;
        Voice &v           = voices_[idx];
        v.key_down         = false;
        v.release_velocity = vel / 127.f;
        v.sustained        = SustainFor(r);
        if(!v.sustained)
            v.released = ++clock_;
    }

    bool SustainFor(Route r) const
    {
        return r.zone >= 0 ? zones_[r.zone].sustain : plain_sustain_;
    }

    /** Picks a voice for a new note: a silent one, then the one released
     *  longest ago, then the one held longest. */
    int Allocate()
    {
        int best = -1;
        // 1. silent
        for(size_t i = 0; i < N; i++)
            if(!voices_[i].Gate() && !sounding_[i]
               && (best < 0 || voices_[i].released < voices_[best].released))
                best = static_cast<int>(i);
        if(best >= 0)
            return best;
        // 2. released, still sounding
        for(size_t i = 0; i < N; i++)
            if(!voices_[i].Gate()
               && (best < 0 || voices_[i].released < voices_[best].released))
                best = static_cast<int>(i);
        if(best >= 0)
            return best;
        // 3. held
        for(size_t i = 0; i < N; i++)
            if(best < 0 || voices_[i].started < voices_[best].started)
                best = static_cast<int>(i);
        return best;
    }

    void SetSustain(Route r, bool on)
    {
        bool &s = r.zone >= 0 ? zones_[r.zone].sustain : plain_sustain_;
        s       = on;
        if(on)
            return;
        for(auto &v : voices_)
            if(v.sustained && v.zone == r.zone)
            {
                v.sustained = false;
                v.released  = ++clock_;
            }
    }

    /** Releases the notes that a channel's All Notes Off reaches: its zone
     *  when sent on a manager channel, the channel's own notes otherwise. */
    void ChannelNotesOff(uint8_t ch, Route r)
    {
        for(auto &v : voices_)
        {
            const bool hit = r.kind == Route::kManager ? v.zone == r.zone
                                                       : v.channel == ch;
            if(hit && v.Gate())
            {
                v.key_down  = false;
                v.sustained = false;
                v.released  = ++clock_;
            }
        }
    }

    void ControlChange(uint8_t ch, uint8_t cc, uint8_t value, Route r)
    {
        ChannelState &cs = channels_[ch];
        switch(cc)
        {
            case 1:
                if(r.zone >= 0)
                    zones_[r.zone].mod = value / 127.f;
                else
                    plain_mod_ = value / 127.f;
                break;
            case 64: SetSustain(r, value >= 64); break;
            case 74:
            {
                const float t = value / 127.f;
                cs.timbre     = t;
                if(r.kind != Route::kManager)
                    ForChannelVoices(ch, [t](Voice &v) { v.timbre = t; });
                break;
            }
            case 101: cs.rpn_msb = value; break;
            case 100: cs.rpn_lsb = value; break;
            case 99:
            case 98: // an NRPN deselects the RPN
                cs.rpn_msb = 127;
                cs.rpn_lsb = 127;
                break;
            case 6:
                cs.data_msb = value;
                Rpn(ch, cs.rpn_msb, cs.rpn_lsb, value, 0, false, r);
                break;
            case 38:
                Rpn(ch, cs.rpn_msb, cs.rpn_lsb, cs.data_msb, value, true, r);
                break;
            case 121: // reset all controllers
                cs.bend     = 0.f;
                cs.pressure = 0.f;
                cs.timbre   = timbre_default_;
                if(r.kind == Route::kManager)
                {
                    zones_[r.zone].manager_bend = 0.f;
                    zones_[r.zone].pressure     = 0.f;
                    zones_[r.zone].mod          = 0.f;
                    SetSustain(r, false);
                }
                else
                {
                    if(r.kind == Route::kPlain)
                    {
                        plain_mod_ = 0.f;
                        SetSustain(r, false);
                    }
                    ForChannelVoices(ch, [this](Voice &v) {
                        v.bend     = 0.f;
                        v.pressure = 0.f;
                        v.timbre   = timbre_default_;
                    });
                }
                break;
            case 120: // all sound off
            case 123: // all notes off
                ChannelNotesOff(ch, r);
                break;
            default: break;
        }
    }

    void Rpn(uint8_t  ch,
             uint8_t  msb,
             uint8_t  lsb,
             uint8_t  data_msb,
             uint8_t  data_lsb,
             bool     is_lsb,
             Route    r)
    {
        if(msb != 0)
            return;
        if(lsb == 0) // pitch bend sensitivity: semitones + cents
        {
            const float range = data_msb + data_lsb / 100.f;
            if(r.kind == Route::kManager)
                zones_[r.zone].manager_range = range;
            else if(r.kind == Route::kMember)
                zones_[r.zone].member_range = range; // all members of the zone
            else
                plain_range_ = range;
        }
        else if(lsb == 6 && !is_lsb) // MPE Configuration Message
        {
            if(ch == 0)
                ConfigureZone(0, data_msb);
            else if(ch == 15)
                ConfigureZone(1, data_msb);
        }
    }

    /** Applies an MCM. The other zone shrinks if the two would overlap,
     *  and every note stops, as the MPE spec asks. */
    void ConfigureZone(int z, int members)
    {
        if(members > 15)
            members = 15;
        AllNotesOff();
        Zone &zone        = zones_[z];
        Zone &other       = zones_[1 - z];
        zone              = Zone{};
        zone.members      = members;
        if(other.members > 0 && members + other.members > 14)
            other.members = members >= 14 ? 0 : 14 - members;
        for(auto &c : channels_)
            ResetChannel(c);
    }

    Voice        voices_[N];
    bool         sounding_[N];
    ChannelState channels_[16];
    Zone         zones_[2];
    InputMode    mode_           = InputMode::kMpe;
    int          plain_channel_  = -1;
    float        plain_range_    = kDefaultPlain;
    float        plain_mod_      = 0.f;
    bool         plain_sustain_  = false;
    float        timbre_default_ = 0.5f;
    uint32_t     clock_          = 0;
    uint32_t     next_id_        = 0;
};

} // namespace nectar
