// Parameter definitions for the Moog Minimoog Voyager.
//
// Sources:
//   - "Voyager System Exclusive Panel Dump Format" and "... Single Preset Dump Format"
//     (Moog Music): the bit layout of a sound in the panel and single-preset dumps.
//   - Minimoog Voyager User's Manual: the MIDI CC chart, the Edit Mode menus (value lists)
//     and Appendix C, Initialization Parameters (defaults).
//
// A Voyager sound is a 125-byte block. The SysEx dump sends it as a little-endian bit
// stream, 7 bits per MIDI byte (see SysEx.h). Every parameter below is a bit field in that
// block: 'pos' is the position of its lowest bit (byte * 8 + bit), 'width' its size. A few
// fields are split into two pieces (the filter pole selections).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vy {

using List = std::vector<std::string>;

// How a parameter value is presented / edited.
enum class Format : uint8_t {
    Knob,     // 16-bit front-panel control, shown 0-255 like the Voyager's display
    Bipolar,  // 16-bit front-panel control with a centre, shown -128 to +127
    Toggle,   // 0 = off, 1 = on
    Choice,   // index into 'choices'
    Number,   // plain integer (may be signed, e.g. shaping fixed values)
};

// How the parameter is sent and received as a MIDI control change.
enum class CcKind : uint8_t {
    None,      // not on a CC: changed with a panel dump
    Pair,      // 14-bit value: 'cc' = MSB, cc + 32 = LSB
    Switch,    // 0-63 off, 64-127 on
    Selector,  // 'choices' spread evenly over 0-127 (6 positions: 16 per step, the last 80-127)
};

// Which dump formats document the field.
enum Dumps : uint8_t { InPanel = 1, InPreset = 2, InBoth = 3 };

struct BitField {
    uint16_t pos = 0;   // stream bit position of the lowest bit
    uint8_t width = 0;  // 0 = unused
};

struct ParamDef {
    int id = 0;               // index in the table (= the P enum value)
    std::string key;          // stable identifier, e.g. "filter.cutoff"
    BitField lo;              // the low bits of the value
    BitField hi;              // optional high bits, stored elsewhere (width 0 = none)
    Format format = Format::Number;
    int min = 0, max = 0;     // model value range (raw field value; signed fields are sign-extended)
    bool isSigned = false;    // the field is a two's complement number
    // The Voyager stores most switches and selectors the other way round: the field holds this
    // minus the value. -1 = stored as it is.
    int storedFrom = -1;
    bool ccReversed = false;  // a switch that is on at CC 0-63 and off at 64-127
    const List* choices = nullptr;
    std::string page, group, name;
    int defaultValue = 0;
    CcKind ccKind = CcKind::None;
    int cc = -1;
    uint8_t dumps = InBoth;
    bool hidden = false;      // front-panel state kept in the dump (not shown on the editor pages)
    std::string note;         // extra information for the description / tooltip
    int sortKey = 0;          // display order of the groups on a page, and within a group

    int width() const { return lo.width + hi.width; }
    bool isKnob() const { return format == Format::Knob || format == Format::Bipolar; }
};

// Every parameter, in table order. The enum value is the parameter's id.
enum class P : int {
    // Pot mapping (Edit Mode 5.4): source, destination, direction, amount for maps 1-4.
    PotMap1Source, PotMap1Dir, PotMap1Dest, PotMap1Amount,
    PotMap2Source, PotMap2Dir, PotMap2Dest, PotMap2Amount,
    PotMap3Source, PotMap3Dir, PotMap3Dest, PotMap3Amount,
    PotMap4Source, PotMap4Dir, PotMap4Dest, PotMap4Amount,
    BendUpPreAmount, SoundCategory, GlideMode, BendUpAmount, BendDownAmount, BendDownPreAmount,
    ProgramCursor, CursorGlobal,
    TsXLfoSh, TsYLfoSh, TsALfoSh, TsGateLfoRestart,
    // Front-panel controls (16-bit).
    LfoRate, GlideRate, ModWheelAmount, PedalAmount, Osc2Freq, Osc3Freq, Osc1Wave, Osc2Wave,
    Osc3Wave, FilterSpacing, ExtLevel, Osc1Level, Osc2Level, Osc3Level, NoiseLevel, FilterCutoff,
    FilterResonance, FilterEnvAmount, FilterKbAmount, HeadphoneVolume, FilterAttack, FilterDecay,
    FilterSustain, FilterRelease, VolumeAttack, VolumeDecay, VolumeSustain, VolumeRelease, MasterVolume,
    // Switches and selectors.
    LfoSync, WheelSource, WheelDest, WheelShaping, PedalSource, PedalDest, PedalShaping,
    Osc1Octave, Osc2Octave, Osc3Octave, Sync12, Fm31, Osc3KbCtrl, Osc3LoFreq, FilterBPoles,
    ExtOn, Osc1On, Osc2On, Osc3On, NoiseOn, FilterMode, EnvGate, ReleaseOn, GlideOn,
    WheelPgmSource, WheelPgmDest, PedalPgmSource, PedalPgmDest, BendAmount1, FilterAPoles,
    // Edit Mode settings after the name.
    KeyboardMode, AGlideMulti, AGlideLegato, TriggerMode, TsMemoryModBus, TsMemoryGlobal,
    TsXDest, TsXAmount, TsXDir, TsXCc,
    TsYDest, TsYAmount, TsYDir, TsYCc,
    TsADest, TsAAmount, TsADir, TsACc,
    TsGateDest, TsGateDir, TsGateCc, TsGateCcOff,
    ClockDivider, FilterGateSource, VolumeGateSource,
    Shaping1Source, Shaping1FixedLow, Shaping1FixedHigh,
    Shaping2Source, Shaping2FixedLow, Shaping2FixedHigh,
    Count
};

constexpr int kNumParams = static_cast<int>(P::Count);
constexpr int kDataSize = 125;      // bytes in a sound (panel or single preset)
constexpr int kNameOffset = 84;     // first name byte
constexpr int kNameLength = 24;     // two lines of 12 characters
constexpr int kNumBanks = 7;        // A-G
constexpr int kPresetsPerBank = 128;
constexpr int kNumSlots = kNumBanks * kPresetsPerBank;

class ParamTable {
public:
    static const ParamTable& instance();

    const ParamDef& get(P p) const { return defs_[static_cast<size_t>(p)]; }
    const ParamDef* find(int id) const {
        return id >= 0 && id < static_cast<int>(defs_.size()) ? &defs_[static_cast<size_t>(id)] : nullptr;
    }
    const ParamDef* findKey(const std::string& key) const;
    const std::vector<ParamDef>& all() const { return defs_; }
    // Editor pages in display order.
    const std::vector<std::string>& pages() const { return pages_; }

    // The parameter on this CC (the MSB or LSB of a 14-bit pair, a switch or a selector),
    // or nullptr. 'isLsb' is set for the LSB of a pair.
    const ParamDef* findCc(int cc, bool* isLsb = nullptr) const;

private:
    ParamTable();
    std::vector<ParamDef> defs_;
    std::vector<std::string> pages_;
};

// ---- Values ----------------------------------------------------------------------------
// 16-bit control <-> the 0-255 value the Voyager displays. 0 -> 0, 65535 -> 255.
inline int knobDisplay(int raw) { return (raw * 255 + 32767) / 65535; }
inline int knobRaw(int display) { return display * 257; }
// 16-bit control <-> 14-bit MIDI CC pair (MSB, LSB). The CC pair carries the top 14 bits.
inline int knobToCc14(int raw) { return (raw >> 2) & 0x3FFF; }
inline int knobFromCc14(int v14) { return ((v14 & 0x3FFF) << 2) | ((v14 >> 12) & 0x3); }

// The value as the Voyager shows it, e.g. "128", "+64", "on", "8 foot".
std::string formatValue(const ParamDef& def, int value);
// Find Setting: the parameters whose name, group or page contain every word of 'query' (case
// ignored), best first: the exact name, names that start with the query, then names that contain it, then the
// rest; within each, in table order. Hidden parameters are left out. An empty query finds nothing.
std::vector<const ParamDef*> searchParams(const std::string& query);
// The model value for a CC value (switch / selector), and the CC value to send for a model value.
int valueFromCc(const ParamDef& def, int ccValue);
int ccFromValue(const ParamDef& def, int value);

// Standard names of controllers the Voyager sends but does not store (mod wheel, MOD 1, MOD 2).
std::string performanceCcName(int cc);

namespace lists {
const List& soundCategories();
const List& potMapTargets();
const List& tsDestinations();
const List& tsGateDestinations();
const List& shapingSources();
const List& gateSources();
const List& pgmSources();
const List& pgmDestinations();
const List& bendAmounts();
}  // namespace lists

}  // namespace vy
