#include "Params.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <stdexcept>

namespace vy {

namespace {

// ---- Value lists (Minimoog Voyager User's Manual) ----------------------------------------
const List kOctaves = {"32 foot", "16 foot", "8 foot", "4 foot", "2 foot", "1 foot"};
// Mod bus SOURCE / DESTINATION / SHAPING knobs (CC 68-73). The manual's chart repeats the
// source list for PEDAL DEST.; the panel's destination positions are the same as the wheel's.
const List kBusSources = {"triangle", "square", "oscillator 3", "sample and hold", "on / MOD 2",
                          "noise / programmable"};
const List kBusDests = {"pitch", "oscillator 2", "oscillator 3", "filter", "wave", "LFO rate / programmable"};
const List kBusShaping = {"filter envelope", "velocity", "pressure", "on / programmable"};
const List kLfoSync = {"off", "MIDI", "keyboard", "envelope gate"};
const List kFilterMode = {"dual lowpass", "highpass / lowpass"};
const List kEnvGate = {"keyboard", "on / external"};
const List kPoles = {"1 pole", "2 poles", "3 poles", "4 poles"};
const List kDirection = {"normal", "inverted"};
const List kAmount = {"off", "25%", "50%", "100%"};
const List kKeyboardMode = {"lower key", "higher key", "last key", "first key only"};
const List kTriggerMode = {"single trigger", "multi trigger"};

// Edit Mode 1.4. The manual lists the options in three columns; read down each column.
const List kBendAmounts = {"off", "2 semitones", "minor third", "major third", "fourth", "fifth",
                           "1 octave", "1 octave and fifth", "2 octaves", "2 octaves and fifth",
                           "preset value"};
// Edit Mode 2.1 - 2.4 (two columns, read down).
const List kPgmSources = {"noise", "filter envelope", "amplitude envelope", "smoothed sample and hold",
                          "oscillator 1", "oscillator 2", "touch surface X", "touch surface Y"};
const List kPgmDests = {"LFO rate", "filter resonance", "filter spacing", "panorama",
                        "oscillator 1 level", "oscillator 2 level", "oscillator 3 level", "noise level"};
// Edit Mode 3.1 / 3.2.
const List kShapingSources = {
    "LFO rate", "glide rate", "mod wheel amount", "pedal amount", "osc 1 octave", "osc 1 waveform",
    "osc 2 frequency", "osc 2 octave", "osc 2 waveform", "osc 3 frequency", "osc 3 octave", "fixed value",
    "pitch bend wheel", "modulation wheel", "velocity release", "pressure", "keyboard CV", "touch surface X",
    "touch surface Y", "touch surface A", "MOD 1", "MOD 2", "filter decay", "filter sustain",
    "filter release", "filter envelope amount", "volume attack", "volume decay", "volume sustain",
    "volume release", "master volume", "headphone volume", "osc 3 waveform", "external audio level",
    "osc 1 level", "osc 2 level", "osc 3 level", "noise level", "filter cutoff", "filter spacing",
    "filter resonance", "filter keyboard control amount", "filter attack"};
// Edit Mode 4.3 / 4.4.
const List kGateSources = {"envelope gate input", "touch gate", "sample and hold gate", "MIDI clock",
                           "keyboard gate", "gate on", "gate off"};
// Edit Mode 5.1: X, Y and A destinations.
const List kTsDests = {
    "noise level", "filter cutoff", "filter spacing", "filter resonance", "filter keyboard control",
    "filter attack", "filter decay", "filter sustain", "filter release", "filter envelope amount",
    "volume attack", "volume decay", "volume sustain", "volume release", "master volume", "key pitch",
    "LFO rate", "glide rate", "mod wheel amount", "pedal amount", "osc 1 octave", "osc 1 waveform",
    "osc 2 frequency", "osc 2 octave", "osc 2 waveform", "osc 3 frequency", "osc 3 octave",
    "osc 3 waveform", "external audio level", "osc 1 level", "osc 2 level", "osc 3 level"};
// Edit Mode 5.1: gate controls. The order matches the switch bits in the dump.
const List kTsGateDests = {"external audio switch", "oscillator 1 switch", "oscillator 2 switch",
                           "oscillator 3 switch", "noise switch", "filter mode switch",
                           "envelope gate switch", "no switch", "glide switch", "release switch",
                           "osc 1-2 sync switch", "osc 3-1 FM switch", "osc 3 keyboard control switch",
                           "osc 3 frequency range switch"};
// Moog's firmware 3.5 notes, "Glide Modes" (modes 1 to 8). The dump's 0-7 is taken to be the mode
// minus one.
const List kGlideModes = {"1 normal", "2 legato", "3 legato, not back to first", "4 legato, back to first only",
                          "5 only when not legato", "6 modes 4 and 5 combined", "7 except back to first",
                          "8 legato, two notes on, two off"};
// Edit Mode 5.4: pot mapping sources and destinations.
const List kPotMap = {
    "pitch bend", "modulation wheel", "pressure", "velocity attack", "velocity release", "MOD 1", "MOD 2",
    "key pitch", "LFO rate", "glide rate", "mod wheel amount", "pedal amount", "osc 1 octave",
    "osc 1 wave", "osc 2 frequency", "osc 2 octave", "osc 2 waveform", "osc 3 frequency",
    "osc 3 octave", "osc 3 waveform", "external audio level", "osc 1 level", "osc 2 level",
    "osc 3 level", "noise level", "filter cutoff", "filter spacing", "filter resonance",
    "filter keyboard control amount", "filter attack", "filter decay", "filter sustain",
    "filter release", "filter envelope amount", "volume attack", "volume decay", "volume sustain",
    "volume release", "master volume", "headphone volume"};
// Edit Mode 6.2.
const List kCategories = {"synth", "vox", "bells", "sequence", "percussion", "Model D", "classic",
                          "generic", "res lead", "sync", "brass", "horn", "instruments", "evolution",
                          "motion", "interval", "not assigned", "piano", "organs", "strings", "clav",
                          "pads", "soft lead", "bright lead", "harmonics", "ring", "noise", "soft bass",
                          "bright bass", "res bass", "sub bass", "sound FX"};
List buildTsCc() {
    List l = {"off"};
    for (int i = 1; i <= 31; ++i) l.push_back("CC " + std::to_string(i));
    return l;
}
const List kTsCc = buildTsCc();

constexpr uint16_t bit(int byte, int b) { return static_cast<uint16_t>(byte * 8 + b); }

// Default for a 16-bit knob from the 0-255 value in Appendix C.
int knob(int display) { return knobRaw(display); }
// Default for a bipolar knob from the signed value in Appendix C.
int bipolar(int display) { return display == 0 ? 32768 : knobRaw(display + 128); }

struct Builder {
    std::vector<ParamDef>& out;
    std::string page, group;
    int order = 0;

    ParamDef& add(P id, const std::string& key, BitField lo, Format f, const char* name, int def = 0) {
        ParamDef& d = out.at(static_cast<size_t>(id));
        if (!d.key.empty()) throw std::logic_error("parameter defined twice");
        d.id = static_cast<int>(id);
        d.key = key;
        d.lo = lo;
        d.format = f;
        d.name = name;
        d.page = page;
        d.group = group;
        d.defaultValue = def;
        d.sortKey = order++;
        d.min = 0;
        d.max = (1 << lo.width) - 1;
        if (f == Format::Toggle) d.max = 1;
        return d;
    }
    // A 16-bit front-panel control on a 14-bit CC pair.
    ParamDef& knob16(P id, const std::string& key, int byte, const char* name, int def, int cc, bool bip = false) {
        ParamDef& d = add(id, key, {bit(byte, 0), 16}, bip ? Format::Bipolar : Format::Knob, name, def);
        if (cc >= 0) {
            d.ccKind = CcKind::Pair;
            d.cc = cc;
        }
        return d;
    }
    ParamDef& toggle(P id, const std::string& key, BitField f, const char* name, int def, int switchCc = -1) {
        ParamDef& d = add(id, key, f, Format::Toggle, name, def);
        if (switchCc >= 0) {
            d.ccKind = CcKind::Switch;
            d.cc = switchCc;
        }
        return d;
    }
    ParamDef& choice(P id, const std::string& key, BitField f, const char* name, const List& items, int def,
                     int selectorCc = -1) {
        ParamDef& d = add(id, key, f, Format::Choice, name, def);
        d.choices = &items;
        d.max = std::min(d.max, static_cast<int>(items.size()) - 1);
        if (selectorCc >= 0) {
            d.ccKind = items.size() == 2 ? CcKind::Switch : CcKind::Selector;
            d.cc = selectorCc;
        }
        return d;
    }
    ParamDef& number(P id, const std::string& key, BitField f, const char* name, int min, int max, int def) {
        ParamDef& d = add(id, key, f, Format::Number, name, def);
        d.min = min;
        d.max = max;
        return d;
    }
};

}  // namespace

const ParamTable& ParamTable::instance() {
    static const ParamTable t;
    return t;
}

const ParamDef* ParamTable::findKey(const std::string& key) const {
    for (const auto& d : defs_)
        if (d.key == key) return &d;
    return nullptr;
}

const ParamDef* ParamTable::findCc(int cc, bool* isLsb) const {
    if (isLsb) *isLsb = false;
    for (const auto& d : defs_) {
        if (d.ccKind == CcKind::None) continue;
        if (d.cc == cc) return &d;
        if (d.ccKind == CcKind::Pair && d.cc + 32 == cc) {
            if (isLsb) *isLsb = true;
            return &d;
        }
    }
    return nullptr;
}

ParamTable::ParamTable() {
    defs_.resize(static_cast<size_t>(P::Count));
    Builder b{defs_, {}, {}, 0};

    // ---- Oscillators -------------------------------------------------------------------
    b.page = "Oscillators";
    b.group = "Oscillator 1";
    b.choice(P::Osc1Octave, "osc1.octave", {bit(78, 2), 3}, "Octave", kOctaves, 2, 74);
    b.knob16(P::Osc1Wave, "osc1.wave", 30, "Wave", knob(179), 9);
    b.group = "Oscillator 2";
    b.knob16(P::Osc2Freq, "osc2.freq", 26, "Frequency", bipolar(0), 10, true);
    b.choice(P::Osc2Octave, "osc2.octave", {bit(78, 5), 3}, "Octave", kOctaves, 2, 75);
    b.knob16(P::Osc2Wave, "osc2.wave", 32, "Wave", knob(179), 11);
    b.toggle(P::Sync12, "osc.sync12", {bit(79, 3), 1}, "1-2 sync", 0, 77);
    b.group = "Oscillator 3";
    b.knob16(P::Osc3Freq, "osc3.freq", 28, "Frequency", bipolar(0), 12, true);
    b.choice(P::Osc3Octave, "osc3.octave", {bit(79, 0), 3}, "Octave", kOctaves, 2, 76);
    b.knob16(P::Osc3Wave, "osc3.wave", 34, "Wave", knob(179), 13);
    b.toggle(P::Fm31, "osc.fm31", {bit(79, 4), 1}, "3-1 FM", 0, 78);
    b.toggle(P::Osc3KbCtrl, "osc3.kbctrl", {bit(79, 5), 1}, "3 keyboard control", 1, 79);
    b.toggle(P::Osc3LoFreq, "osc3.lofreq", {bit(79, 6), 1}, "3 frequency low", 0, 80).note =
        "On: low frequency range (LO), off: HI. CC values 0-63 select LO and 64-127 HI.";
    b.group = "Glide";
    b.knob16(P::GlideRate, "glide.rate", 20, "Glide rate", knob(104), 5);
    b.toggle(P::GlideOn, "glide.on", {bit(81, 1), 1}, "Glide", 0, 65);
    b.choice(P::GlideMode, "glide.mode", {bit(10, 5), 3}, "Glide mode", kGlideModes, 0).note =
        "Needs Voyager firmware 3.5 or later. The order of the values is assumed, not confirmed.";
    defs_[static_cast<size_t>(P::GlideMode)].dumps = InPanel;
    b.toggle(P::AGlideMulti, "glide.amulti", {bit(108, 2), 1}, "A-glide multi", 0).note =
        "Only named in the single preset dump format; the manual does not describe it.";
    defs_[static_cast<size_t>(P::AGlideMulti)].dumps = InPreset;
    b.toggle(P::AGlideLegato, "glide.alegato", {bit(108, 3), 1}, "A-glide legato", 0).note =
        "Only named in the single preset dump format; the manual does not describe it.";
    defs_[static_cast<size_t>(P::AGlideLegato)].dumps = InPreset;

    // ---- Mixer ---------------------------------------------------------------------------
    b.page = "Mixer";
    b.group = "External audio";
    b.knob16(P::ExtLevel, "mixer.ext", 38, "Level", knob(128), 14).note =
        "When the external switch is off, the EXTERNAL knob scrolls through presets instead.";
    b.toggle(P::ExtOn, "mixer.ext.on", {bit(80, 0), 1}, "On", 0, 81);
    b.group = "Oscillator 1";
    b.knob16(P::Osc1Level, "mixer.osc1", 40, "Level", knob(128), 15);
    b.toggle(P::Osc1On, "mixer.osc1.on", {bit(80, 1), 1}, "On", 1, 82);
    b.group = "Oscillator 2";
    b.knob16(P::Osc2Level, "mixer.osc2", 42, "Level", knob(128), 16);
    b.toggle(P::Osc2On, "mixer.osc2.on", {bit(80, 2), 1}, "On", 0, 83);
    b.group = "Oscillator 3";
    b.knob16(P::Osc3Level, "mixer.osc3", 44, "Level", knob(128), 17);
    b.toggle(P::Osc3On, "mixer.osc3.on", {bit(80, 3), 1}, "On", 0, 84);
    b.group = "Noise";
    b.knob16(P::NoiseLevel, "mixer.noise", 46, "Level", knob(128), 18);
    b.toggle(P::NoiseOn, "mixer.noise.on", {bit(80, 4), 1}, "On", 0, 85);

    // ---- Filter and envelopes --------------------------------------------------------------
    b.page = "Filter and envelopes";
    b.group = "Filter";
    b.knob16(P::FilterCutoff, "filter.cutoff", 48, "Cutoff", knob(128), 19);
    b.knob16(P::FilterSpacing, "filter.spacing", 36, "Spacing", bipolar(0), 20, true);
    b.knob16(P::FilterResonance, "filter.res", 50, "Resonance", knob(0), 21);
    b.knob16(P::FilterKbAmount, "filter.kbamt", 54, "Keyboard control amount", knob(255), 22);
    b.choice(P::FilterMode, "filter.mode", {bit(80, 5), 1}, "Mode", kFilterMode, 0, 86);
    {
        // Edit Mode 4.1 / 4.2. Each selection is two bits stored in two places.
        ParamDef& a = b.choice(P::FilterAPoles, "filter.apoles", {bit(83, 5), 1}, "Filter A poles", kPoles, 3);
        a.hi = {bit(83, 4), 1};
        a.max = 3;
        a.note = "Filter A is controlled by CUTOFF only.";
        ParamDef& bp = b.choice(P::FilterBPoles, "filter.bpoles", {bit(79, 7), 1}, "Filter B poles", kPoles, 3);
        bp.hi = {bit(83, 6), 1};
        bp.max = 3;
        bp.note = "Filter B is controlled by CUTOFF and SPACING.";
    }
    b.group = "Filter envelope";
    b.knob16(P::FilterAttack, "fenv.attack", 58, "Attack", knob(0), 23);
    b.knob16(P::FilterDecay, "fenv.decay", 60, "Decay", knob(0), 24);
    b.knob16(P::FilterSustain, "fenv.sustain", 62, "Sustain", knob(255), 25);
    b.knob16(P::FilterRelease, "fenv.release", 64, "Release", knob(160), 26);
    b.knob16(P::FilterEnvAmount, "fenv.amount", 52, "Amount to filter", bipolar(64), 27, true);
    b.group = "Volume envelope";
    b.knob16(P::VolumeAttack, "venv.attack", 66, "Attack", knob(0), 28);
    b.knob16(P::VolumeDecay, "venv.decay", 68, "Decay", knob(0), 29);
    b.knob16(P::VolumeSustain, "venv.sustain", 70, "Sustain", knob(255), 30);
    b.knob16(P::VolumeRelease, "venv.release", 72, "Release", knob(160), 31);
    b.group = "Envelope gates";
    b.choice(P::EnvGate, "env.gate", {bit(80, 6), 1}, "Envelope gate", kEnvGate, 0, 87);
    b.toggle(P::ReleaseOn, "env.release.on", {bit(81, 0), 1}, "Release", 0, 88);
    b.choice(P::FilterGateSource, "env.fgate", {bit(118, 0), 3}, "Filter envelope gate source", kGateSources, 0)
        .note = "Used when the envelope gate switch is ON/EXT.";
    b.choice(P::VolumeGateSource, "env.agate", {bit(118, 3), 3}, "Volume envelope gate source", kGateSources, 0)
        .note = "Used when the envelope gate switch is ON/EXT.";

    // ---- Modulation ------------------------------------------------------------------------
    b.page = "Modulation";
    b.group = "LFO";
    b.knob16(P::LfoRate, "lfo.rate", 18, "Rate", knob(155), 3);
    b.choice(P::LfoSync, "lfo.sync", {bit(76, 0), 2}, "Sync", kLfoSync, 0, 67);
    b.number(P::ClockDivider, "lfo.clockdiv", {bit(117, 0), 7}, "MIDI clock divider", 0, 127, 24).note =
        "MIDI clocks per LFO / envelope trigger (48 per beat): 96 half note, 48 quarter, 24 eighth, "
        "12 sixteenth.";
    b.group = "Mod wheel bus";
    b.choice(P::WheelSource, "wheel.source", {bit(76, 2), 3}, "Source", kBusSources, 0, 68);
    b.choice(P::WheelDest, "wheel.dest", {bit(76, 5), 3}, "Destination", kBusDests, 0, 69);
    b.choice(P::WheelShaping, "wheel.shaping", {bit(77, 0), 2}, "Shaping", kBusShaping, 0, 70);
    b.knob16(P::ModWheelAmount, "wheel.amount", 22, "Amount", knob(22), 6);
    b.choice(P::WheelPgmSource, "wheel.pgmsource", {bit(81, 4), 3}, "Programmable source", kPgmSources, 0).note =
        "Used when SOURCE is NOISE/PGM.";
    b.choice(P::WheelPgmDest, "wheel.pgmdest", {bit(81, 7), 3}, "Programmable destination", kPgmDests, 0).note =
        "Used when DESTINATION is LFO RATE/PGM.";
    b.group = "Pedal / on bus";
    b.choice(P::PedalSource, "pedal.source", {bit(77, 2), 3}, "Source", kBusSources, 5, 71);
    b.choice(P::PedalDest, "pedal.dest", {bit(77, 5), 3}, "Destination", kBusDests, 5, 72);
    b.choice(P::PedalShaping, "pedal.shaping", {bit(78, 0), 2}, "Shaping", kBusShaping, 0, 73);
    b.knob16(P::PedalAmount, "pedal.amount", 24, "Amount", knob(0), 8);
    b.choice(P::PedalPgmSource, "pedal.pgmsource", {bit(82, 2), 3}, "Programmable source", kPgmSources, 0).note =
        "Used when SOURCE is NOISE/PGM.";
    b.choice(P::PedalPgmDest, "pedal.pgmdest", {bit(82, 5), 3}, "Programmable destination", kPgmDests, 0).note =
        "Used when DESTINATION is LFO RATE/PGM.";
    for (int s = 0; s < 2; ++s) {
        b.group = s == 0 ? "Programmable shaping 1" : "Programmable shaping 2";
        const int base = s == 0 ? 119 : 122;
        P src = s == 0 ? P::Shaping1Source : P::Shaping2Source;
        P hi = s == 0 ? P::Shaping1FixedHigh : P::Shaping2FixedHigh;
        P lo = s == 0 ? P::Shaping1FixedLow : P::Shaping2FixedLow;
        b.choice(src, s == 0 ? "shaping1.source" : "shaping2.source", {bit(base, 0), 6}, "Source",
                 kShapingSources, 11)
            .note = "Used when a mod bus SHAPING knob is ON/PGM.";
        // The 16-bit fixed value: the manual describes a HIGH (coarse) and LOW (fine) value,
        // each -64 to +64. They are taken to be the high and low bytes of the field.
        ParamDef& h = b.number(hi, s == 0 ? "shaping1.fixedhigh" : "shaping2.fixedhigh", {bit(base + 2, 0), 8},
                               "Fixed value high (coarse)", -64, 64, 0);
        h.isSigned = true;
        ParamDef& l = b.number(lo, s == 0 ? "shaping1.fixedlow" : "shaping2.fixedlow", {bit(base + 1, 0), 8},
                               "Fixed value low (fine)", -64, 64, 0);
        l.isSigned = true;
        h.note = l.note = "The dump format gives one 16-bit fixed value; this editor treats its high and low "
                          "bytes as the HIGH and LOW values.";
    }

    // ---- Performance ------------------------------------------------------------------------
    b.page = "Performance";
    b.group = "Pitch bend";
    b.choice(P::BendUpAmount, "bend.up", {bit(11, 0), 4}, "Bend up amount", kBendAmounts, 4);
    b.knob16(P::BendUpPreAmount, "bend.uppre", 8, "Bend up preset value", 0, -1).note =
        "Used when the bend up amount is 'preset value'.";
    b.choice(P::BendDownAmount, "bend.down", {bit(11, 4), 4}, "Bend down amount", kBendAmounts, 4);
    b.knob16(P::BendDownPreAmount, "bend.downpre", 12, "Bend down preset value", 0, -1).note =
        "Used when the bend down amount is 'preset value'.";
    b.group = "Keyboard";
    b.choice(P::KeyboardMode, "kb.mode", {bit(108, 0), 2}, "Keyboard mode", kKeyboardMode, 0);
    b.choice(P::TriggerMode, "kb.trigger", {bit(108, 4), 1}, "Trigger mode", kTriggerMode, 0);
    b.group = "Output";
    b.knob16(P::MasterVolume, "out.master", 74, "Master volume", knob(192), 7);
    b.knob16(P::HeadphoneVolume, "out.headphone", 56, "Headphone volume", knob(0), -1);
    b.group = "Preset";
    b.choice(P::SoundCategory, "preset.category", {bit(10, 0), 5}, "Sound category", kCategories, 16);

    // ---- Touch surface ----------------------------------------------------------------------
    b.page = "Touch surface";
    struct Axis {
        const char* group;
        const char* prefix;
        P dest, amount, dir, cc, lfo;
        int byte;
        int def;
        int lfoBit;
    };
    const Axis axes[] = {
        {"Touch surface X", "ts.x", P::TsXDest, P::TsXAmount, P::TsXDir, P::TsXCc, P::TsXLfoSh, 109, 1, 0},
        {"Touch surface Y", "ts.y", P::TsYDest, P::TsYAmount, P::TsYDir, P::TsYCc, P::TsYLfoSh, 111, 2, 1},
        {"Touch surface A", "ts.a", P::TsADest, P::TsAAmount, P::TsADir, P::TsACc, P::TsALfoSh, 113, 3, 2},
    };
    for (const Axis& a : axes) {
        b.group = a.group;
        auto key = [&](const char* suffix) { return std::string(a.prefix) + suffix; };
        b.choice(a.dest, key(".dest"), {bit(a.byte, 0), 5}, "Destination", kTsDests, a.def);
        b.choice(a.amount, key(".amount"), {bit(a.byte, 5), 2}, "Amount", kAmount, 2);
        b.choice(a.dir, key(".dir"), {bit(a.byte, 7), 1}, "Direction", kDirection, 0);
        // 7 bits in the panel dump, 5 bits in the single preset dump: CC 1-31 or off.
        b.choice(a.cc, key(".cc"), {bit(a.byte + 1, 0), 5}, "MIDI control number", kTsCc, 0);
        ParamDef& l = b.toggle(a.lfo, key(".lfosh"), {bit(15, a.lfoBit), 1}, "LFO sample and hold", 0);
        l.dumps = InPanel;
        l.note = "Only in the panel dump format.";
    }
    b.group = "Touch surface gate";
    b.choice(P::TsGateDest, "ts.gate.dest", {bit(115, 0), 4}, "Gate control", kTsGateDests, 7);
    b.choice(P::TsGateDir, "ts.gate.dir", {bit(115, 7), 1}, "Polarity", kDirection, 0);
    b.number(P::TsGateCc, "ts.gate.cc", {bit(116, 0), 7}, "MIDI control number", 0, 127, 64).note =
        "The gate sends CC 64-127 (0 = off, 64 = on).";
    b.toggle(P::TsGateCcOff, "ts.gate.ccoff", {bit(116, 7), 1}, "MIDI control off", 1).note =
        "On: the gate sends no MIDI controller.";
    {
        ParamDef& r = b.toggle(P::TsGateLfoRestart, "ts.gate.lforestart", {bit(15, 3), 1}, "LFO restart", 0);
        r.dumps = InPanel;
        r.note = "Only in the panel dump format. Needs LFO SYNC set to MIDI.";
    }
    b.group = "Touch surface memory";
    b.toggle(P::TsMemoryModBus, "ts.mem.modbus", {bit(108, 5), 1}, "Memory for mod busses", 0);
    b.toggle(P::TsMemoryGlobal, "ts.mem.global", {bit(108, 6), 1}, "Memory global", 0);

    // ---- Pot mapping ----------------------------------------------------------------------
    b.page = "Pot mapping";
    struct Map {
        P source, dir, dest, amount;
        const char* key;
        int source0, dest0, dir0;
    };
    // Defaults: Appendix C and Edit Mode 5.4.
    const Map maps[] = {
        {P::PotMap1Source, P::PotMap1Dir, P::PotMap1Dest, P::PotMap1Amount, "potmap1", 3, 38, 0},
        {P::PotMap2Source, P::PotMap2Dir, P::PotMap2Dest, P::PotMap2Amount, "potmap2", 7, 27, 1},
        {P::PotMap3Source, P::PotMap3Dir, P::PotMap3Dest, P::PotMap3Amount, "potmap3", 1, 26, 0},
        {P::PotMap4Source, P::PotMap4Dir, P::PotMap4Dest, P::PotMap4Amount, "potmap4", 5, 25, 0},
    };
    for (int m = 0; m < 4; ++m) {
        const Map& mp = maps[m];
        b.group = "Pot map " + std::to_string(m + 1);
        auto key = [&](const char* suffix) { return std::string(mp.key) + suffix; };
        b.choice(mp.source, key(".source"), {bit(2 * m, 0), 6}, "Source", kPotMap, mp.source0);
        b.choice(mp.dest, key(".dest"), {bit(2 * m + 1, 0), 6}, "Destination", kPotMap, mp.dest0);
        b.choice(mp.dir, key(".dir"), {bit(2 * m, 7), 1}, "Direction", kDirection, mp.dir0);
        b.choice(mp.amount, key(".amount"), {bit(2 * m + 1, 6), 2}, "Amount", kAmount, 0);
    }

    // ---- Front-panel state kept in the panel dump (not part of the sound) ------------------
    b.page = "Panel state";
    b.group = "Panel state";
    struct State {
        P id;
        const char* key;
        BitField field;
        const char* name;
    };
    const State states[] = {
        {P::ProgramCursor, "state.progcursor", {bit(14, 0), 7}, "Program cursor"},
        {P::CursorGlobal, "state.cursorglobal", {bit(14, 7), 1}, "Cursor global"},
        {P::BendAmount1, "state.pbamt1", {bit(83, 0), 4}, "Pitch bend amount 1"},
    };
    for (const State& st : states) {
        ParamDef& d = b.number(st.id, st.key, st.field, st.name, 0, (1 << st.field.width) - 1, 0);
        d.hidden = true;
        d.dumps = InPanel;
        d.note = "Front-panel state in the panel dump format; not described in the manual.";
    }

    // Stored the other way round (see ParamDef::storedFrom), checked with a real Voyager on 2026-12-29 by sending
    // each CC value and reading the panel back.
    for (P p : {P::Osc1Octave, P::Osc2Octave, P::Osc3Octave, P::WheelSource, P::WheelDest, P::PedalSource, P::PedalDest})
        defs_[static_cast<size_t>(p)].storedFrom = 7;
    for (P p : {P::LfoSync, P::WheelShaping, P::PedalShaping}) defs_[static_cast<size_t>(p)].storedFrom = 3;
    for (P p : {P::Sync12, P::Fm31, P::GlideOn, P::ExtOn, P::Osc1On, P::Osc2On, P::Osc3On, P::NoiseOn, P::FilterMode,
                P::ReleaseOn})
        defs_[static_cast<size_t>(p)].storedFrom = 1;
    // These two follow from the synth's own "Default PROG" preset, compared with Appendix C.
    defs_[static_cast<size_t>(P::EnvGate)].storedFrom = 1;
    defs_[static_cast<size_t>(P::Osc3LoFreq)].storedFrom = 1;
    defs_[static_cast<size_t>(P::Osc3LoFreq)].ccReversed = true;

    for (size_t i = 0; i < defs_.size(); ++i)
        if (defs_[i].key.empty()) throw std::logic_error("parameter missing from the table");

    pages_ = {"Oscillators", "Mixer", "Filter and envelopes", "Modulation", "Performance", "Touch surface",
              "Pot mapping"};
}

// ---- Values ------------------------------------------------------------------------------
std::string formatValue(const ParamDef& d, int v) {
    switch (d.format) {
        case Format::Knob: return std::to_string(knobDisplay(v));
        case Format::Bipolar: {
            int s = knobDisplay(v) - 128;
            if (s == 0) return "0";
            return (s > 0 ? "+" : "") + std::to_string(s);
        }
        case Format::Toggle: return v ? "on" : "off";
        case Format::Choice:
            if (d.choices && v >= 0 && v < static_cast<int>(d.choices->size())) return (*d.choices)[static_cast<size_t>(v)];
            return std::to_string(v);
        case Format::Number:
            if (d.isSigned && v > 0) return "+" + std::to_string(v);
            if (d.id == static_cast<int>(P::TsGateCc)) return "CC " + std::to_string(v);
            return std::to_string(v);
    }
    return std::to_string(v);
}

namespace {
// Selector positions: 6 positions are 0-15, 16-31, 32-47, 48-63, 64-79, 80-95; 4 positions are 32 wide.
// The Voyager takes 96-127 as the 6th position for the mod busses, but not for the octaves.
int selectorStep(int count) { return count >= 6 ? 16 : 128 / std::max(1, count); }
}  // namespace

int valueFromCc(const ParamDef& d, int cc) {
    cc = std::clamp(cc, 0, 127);
    switch (d.ccKind) {
        case CcKind::Switch: return (cc >= 64) != d.ccReversed ? 1 : 0;
        case CcKind::Selector: {
            int n = d.max - d.min + 1;
            return std::min(d.max, d.min + cc / selectorStep(n));
        }
        case CcKind::Pair: return knobFromCc14(cc << 7);
        default: return cc;
    }
}

int ccFromValue(const ParamDef& d, int v) {
    switch (d.ccKind) {
        case CcKind::Switch: return (v != 0) != d.ccReversed ? 127 : 0;
        case CcKind::Selector: {
            int n = d.max - d.min + 1, step = selectorStep(n), i = std::clamp(v - d.min, 0, n - 1);
            return i * step + (step - 1) / 2;  // the middle of the position's range
        }
        case CcKind::Pair: return knobToCc14(v) >> 7;
        default: return std::clamp(v, 0, 127);
    }
}

std::string performanceCcName(int cc) {
    switch (cc) {
        case 0: return "Bank select";
        case 1: return "Mod wheel";
        case 2: return "MOD 1";
        case 4: return "MOD 2";
        case 32: return "Bank select LSB";
        case 33: return "Mod wheel LSB";
        case 34: return "MOD 1 LSB";
        case 36: return "MOD 2 LSB";
        case 64: return "Sustain pedal";
        case 120: return "All sound off";
        case 121: return "Reset all controllers";
        case 123: return "All notes off";
        default: return {};
    }
}

namespace lists {
const List& soundCategories() { return kCategories; }
const List& potMapTargets() { return kPotMap; }
const List& tsDestinations() { return kTsDests; }
const List& tsGateDestinations() { return kTsGateDests; }
const List& shapingSources() { return kShapingSources; }
const List& gateSources() { return kGateSources; }
const List& pgmSources() { return kPgmSources; }
const List& pgmDestinations() { return kPgmDests; }
const List& bendAmounts() { return kBendAmounts; }
}  // namespace lists

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::vector<const ParamDef*> searchParams(const std::string& query) {
    std::vector<std::string> words;
    std::string word, whole;  // 'whole': the words with single spaces
    for (char c : lower(query) + " ") {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            word += c;
        } else if (!word.empty()) {
            whole += (whole.empty() ? "" : " ") + word;
            words.push_back(word);
            word.clear();
        }
    }
    if (words.empty()) return {};
    std::vector<const ParamDef*> found, starts, contains, rest;  // found: the exact name
    for (const ParamDef& d : ParamTable::instance().all()) {
        if (d.hidden) continue;
        const std::string name = lower(d.name), text = name + " " + lower(d.group) + " " + lower(d.page);
        if (!std::all_of(words.begin(), words.end(),
                         [&](const std::string& w) { return text.find(w) != std::string::npos; }))
            continue;
        const size_t at = name.find(whole);
        (name == whole ? found : at == 0 ? starts : at != std::string::npos ? contains : rest).push_back(&d);
    }
    for (const auto* more : {&starts, &contains, &rest}) found.insert(found.end(), more->begin(), more->end());
    return found;
}

}  // namespace vy
