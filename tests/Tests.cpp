// Minimal self-contained tests for VoyagerCore (no MIDI hardware needed).
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

#include "Connection.h"
#include "EditHistory.h"
#include "Library.h"
#include "Params.h"
#include "PortMatch.h"
#include "Preset.h"
#include "SoundTools.h"
#include "SysEx.h"
#include "TransferQueue.h"
#include "TransferReport.h"

using namespace vy;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                        \
    } while (0)

static const ParamDef& def(P p) { return ParamTable::instance().get(p); }

static void testParamTable() {
    const auto& t = ParamTable::instance();
    CHECK(static_cast<int>(t.all().size()) == kNumParams);
    std::set<std::string> keys;
    std::set<int> bits;
    for (const auto& d : t.all()) {
        CHECK(d.id == static_cast<int>(&d - t.all().data()));
        CHECK(!d.key.empty() && keys.insert(d.key).second);  // unique keys
        CHECK(d.min <= d.max);
        CHECK(d.defaultValue >= d.min && d.defaultValue <= d.max);
        CHECK(d.lo.width > 0);
        if (d.format == Format::Choice) {
            CHECK(d.choices != nullptr);
            if (d.choices) CHECK(d.max < static_cast<int>(d.choices->size()));
        }
        if (d.isKnob()) CHECK(d.width() == 16 && d.lo.pos % 8 == 0 && d.max == 65535);
        if (d.ccKind == CcKind::Pair) CHECK(d.isKnob() && d.cc >= 1 && d.cc <= 31);
        if (!d.hidden) CHECK(!d.page.empty() && !d.group.empty());
        // No two parameters share a bit, and every field lies inside the 125-byte sound
        // (outside the name).
        for (const BitField& f : {d.lo, d.hi})
            for (int i = 0; i < f.width; ++i) {
                int b = f.pos + i;
                CHECK(bits.insert(b).second);
                CHECK(b < kDataSize * 8);
                CHECK(b < kNameOffset * 8 || b >= (kNameOffset + kNameLength) * 8);
            }
    }
    // A few fields against the dump format tables (byte * 8 + bit).
    CHECK(def(P::LfoRate).lo.pos == 18 * 8);
    CHECK(def(P::FilterCutoff).lo.pos == 48 * 8);
    CHECK(def(P::MasterVolume).lo.pos == 74 * 8);
    CHECK(def(P::Osc3Octave).lo.pos == 79 * 8 && def(P::Osc3Octave).lo.width == 3);
    CHECK(def(P::WheelPgmDest).lo.pos == 81 * 8 + 7 && def(P::WheelPgmDest).lo.width == 3);
    CHECK(def(P::Shaping2FixedHigh).lo.pos == 124 * 8);
    // CC chart.
    CHECK(t.findCc(19) == &def(P::FilterCutoff));
    bool lsb = false;
    CHECK(t.findCc(51, &lsb) == &def(P::FilterCutoff) && lsb);
    CHECK(t.findCc(44, &lsb) == &def(P::Osc3Freq) && lsb);  // the manual misprints this as 45
    CHECK(t.findCc(45, &lsb) == &def(P::Osc3Wave) && lsb);
    CHECK(t.findCc(86) == &def(P::FilterMode) && def(P::FilterMode).ccKind == CcKind::Switch);
    CHECK(t.findCc(68) == &def(P::WheelSource) && def(P::WheelSource).ccKind == CcKind::Selector);
    CHECK(t.findCc(1) == nullptr && t.findCc(2) == nullptr && t.findCc(4) == nullptr);
    CHECK(t.findKey("filter.cutoff") == &def(P::FilterCutoff));
    // Lists from the manual.
    CHECK(lists::soundCategories().size() == 32 && lists::soundCategories()[16] == "not assigned");
    CHECK(lists::potMapTargets().size() == 40);
    CHECK(lists::tsDestinations().size() == 32);
    CHECK(lists::tsGateDestinations().size() == 14 && lists::tsGateDestinations()[7] == "no switch");
    CHECK(lists::shapingSources().size() == 43 && lists::shapingSources()[11] == "fixed value");
    CHECK(lists::gateSources().size() == 7);
    CHECK(lists::bendAmounts().size() == 11 && lists::bendAmounts()[4] == "fourth");
    for (const auto& name : t.pages()) {
        bool used = false;
        for (const auto& d : t.all()) used = used || d.page == name;
        CHECK(used);
    }
}

static void testValues() {
    CHECK(knobDisplay(0) == 0 && knobDisplay(65535) == 255);
    for (int v = 0; v <= 255; ++v) CHECK(knobDisplay(knobRaw(v)) == v);
    CHECK(formatValue(def(P::FilterCutoff), knobRaw(128)) == "128");
    CHECK(formatValue(def(P::Osc2Freq), 32768) == "0");
    CHECK(formatValue(def(P::FilterEnvAmount), knobRaw(192)) == "+64");
    CHECK(formatValue(def(P::FilterSpacing), 0) == "-128");
    CHECK(formatValue(def(P::Osc1Octave), 2) == "8 foot");
    CHECK(formatValue(def(P::GlideOn), 1) == "on");
    CHECK(formatValue(def(P::Shaping1FixedHigh), 5) == "+5");
    CHECK(formatValue(def(P::Shaping1FixedHigh), -5) == "-5");
    CHECK(formatValue(def(P::TsGateCc), 64) == "CC 64");
    // CC <-> value.
    CHECK(knobFromCc14(0) == 0 && knobFromCc14(0x3FFF) == 65535);
    CHECK(knobToCc14(65535) == 0x3FFF);
    for (int v14 : {0, 1, 100, 8192, 16383}) CHECK(knobToCc14(knobFromCc14(v14)) == v14);
    const ParamDef& src = def(P::WheelSource);  // 6 positions
    for (int i = 0; i <= 5; ++i) CHECK(valueFromCc(src, ccFromValue(src, i)) == i);
    CHECK(valueFromCc(src, 0) == 0 && valueFromCc(src, 15) == 0 && valueFromCc(src, 16) == 1);
    CHECK(valueFromCc(src, 79) == 4 && valueFromCc(src, 80) == 5 && valueFromCc(src, 127) == 5);
    const ParamDef& sync = def(P::LfoSync);  // 4 positions, 32 wide
    for (int i = 0; i <= 3; ++i) CHECK(valueFromCc(sync, ccFromValue(sync, i)) == i);
    CHECK(valueFromCc(sync, 31) == 0 && valueFromCc(sync, 32) == 1 && valueFromCc(sync, 127) == 3);
    CHECK(valueFromCc(def(P::GlideOn), 63) == 0 && valueFromCc(def(P::GlideOn), 64) == 1);
    CHECK(ccFromValue(def(P::GlideOn), 1) == 127);
    CHECK(valueFromCc(def(P::FilterMode), 100) == 1);
    // A real Voyager takes 80-95 as the octaves' 6th position and something else above.
    CHECK(ccFromValue(def(P::Osc1Octave), 5) >= 80 && ccFromValue(def(P::Osc1Octave), 5) <= 95);
    CHECK(ccFromValue(def(P::Osc3LoFreq), 1) == 0 && ccFromValue(def(P::Osc3LoFreq), 0) == 127);
    CHECK(valueFromCc(def(P::Osc3LoFreq), 63) == 1 && valueFromCc(def(P::Osc3LoFreq), 64) == 0);
}

static void testPreset() {
    Bytes d(4, 0);
    writeBits(d, 3, 7, 0x55);
    CHECK(readBits(d, 3, 7) == 0x55);
    writeBits(d, 3, 7, 0);
    CHECK(d == Bytes(4, 0));

    Preset init = Preset::makeInit();
    CHECK(init.name() == "Init");
    for (const auto& pd : ParamTable::instance().all()) CHECK(init.get(pd) == pd.defaultValue);
    CHECK(init.get(P::Osc1On) == 1 && init.get(P::Osc2On) == 0);
    CHECK(init.get(P::FilterAPoles) == 3 && init.get(P::FilterBPoles) == 3);
    CHECK(knobDisplay(init.get(P::LfoRate)) == 155);

    Preset p;
    p.set(P::FilterAPoles, 2);  // MSB 1, LSB 0
    CHECK(readBits(p.data(), 83 * 8 + 4, 1) == 1 && readBits(p.data(), 83 * 8 + 5, 1) == 0);
    CHECK(p.get(P::FilterAPoles) == 2);
    p.set(P::Shaping1FixedHigh, -64);
    CHECK(p.get(P::Shaping1FixedHigh) == -64 && p.data()[121] == 0xC0);
    p.set(P::Shaping1FixedHigh, 99);  // clamped
    CHECK(p.get(P::Shaping1FixedHigh) == 64);
    p.set(P::Osc1Octave, 9);  // clamped to 1 foot
    CHECK(p.get(P::Osc1Octave) == 5);
    p.setName("A name that is far too long for the Voyager");
    CHECK(p.name().size() == static_cast<size_t>(kNameLength));
    p.setName("Caf\xC3\xA9");
    CHECK(p.name() == "Caf??");
    p.setName("Bass  ");
    CHECK(p.name() == "Bass");
    // Bit 7 of the last character of a line, as a real Voyager stores it.
    Bytes marked = p.data();
    for (int i = 0; i < kNameLength; ++i) marked[static_cast<size_t>(kNameOffset + i)] = "Wet'n WobblyPopTop      "[i];
    marked[kNameOffset + 11] |= 0x80;
    marked[kNameOffset + 23] |= 0x80;
    p = Preset::fromData(marked);
    CHECK(p.name() == "Wet'n WobblyPopTop");
    p.setName(p.name());
    CHECK(p.data() == marked);
    p.setName("Bass");
    CHECK(p.name() == "Bass" && p.data()[kNameOffset + 11] == 0xA0 && p.data()[kNameOffset + 23] == 0xA0);

    // Fields as a real Voyager stored them after a control change: position -> bits.
    Preset s;
    auto stored = [&](P id, int value) {
        s.set(id, value);
        CHECK(s.get(id) == value);
        const ParamDef& d = def(id);
        return static_cast<int>(readBits(s.data(), d.lo.pos, d.lo.width));
    };
    for (P id : {P::Osc1Octave, P::Osc2Octave, P::Osc3Octave, P::WheelSource, P::WheelDest, P::PedalSource, P::PedalDest})
        CHECK(stored(id, 0) == 7 && stored(id, 1) == 6 && stored(id, 5) == 2);
    for (P id : {P::LfoSync, P::WheelShaping, P::PedalShaping}) CHECK(stored(id, 0) == 3 && stored(id, 3) == 0);
    for (P id : {P::Sync12, P::Fm31, P::GlideOn, P::ExtOn, P::Osc1On, P::Osc2On, P::Osc3On, P::NoiseOn, P::FilterMode,
                 P::ReleaseOn, P::EnvGate, P::Osc3LoFreq})
        CHECK(stored(id, 0) == 1 && stored(id, 1) == 0);
    CHECK(stored(P::Osc3KbCtrl, 0) == 0 && stored(P::Osc3KbCtrl, 1) == 1);
    Preset odd;  // octave bits 0 and 1 are not positions
    CHECK(odd.get(P::Osc1Octave) == 5);
}

// The documented byte / bit positions in the MIDI message, with byte 1 = the manufacturer ID
// (the tables do not count F0), so table byte n = message index n.
static void testDumpLayout() {
    Preset p;
    p.setName("A");
    p.set(P::PotMap1Source, 0x25);
    p.set(P::PotMap1Dir, 1);
    p.set(P::LfoRate, 7);
    p.set(P::FilterCutoff, 0xFFFF);
    p.set(P::KeyboardMode, 3);
    p.set(P::FilterAPoles, 2);
    p.set(P::FilterBPoles, 1);
    Bytes m = sysex::panelDump(0, p.data());
    CHECK(m.size() == 5 + 143 + 1);
    CHECK(m[0] == 0xF0 && m[1] == 0x04 && m[2] == 0x01 && m[3] == 0x00 && m[4] == 0x02 && m.back() == 0xF7);
    for (size_t i = 1; i + 1 < m.size(); ++i) CHECK(m[i] < 0x80);
    CHECK(m[5] == 0x25);              // byte 5: pot map 1 source D0-D5
    CHECK((m[6] & 0x01) == 0x01);     // byte 6, bit 0: pot map 1 dir
    CHECK(m[25] == 0x70);             // byte 25, bits 4-6: LFO rate D0-D2
    CHECK((m[59] & 0x40) && m[60] == 0x7F && m[61] == 0x7F && (m[62] & 0x01));  // filter cutoff
    CHECK(m[101] == 'A');             // byte 101: preset name 1 D0-D6
    CHECK(m[102] == ((' ' << 1) & 0x7F));  // byte 102: name 1 D7 in bit 0, name 2 D0-D5 above
    CHECK((m[128] & 0x18) == 0x18);   // byte 128, bits 3-4: KB mode D0-D1
    CHECK((m[100] & 0x08) && !(m[100] & 0x10));  // byte 100: A pole MSB (bit 3), LSB (bit 4)
    CHECK(m[96] & 0x04);              // byte 96, bit 2: B pole LSB

    // The single preset dump has the preset number in byte 5, so everything moves up a byte.
    Bytes s = sysex::presetDump(0x10, 99, p.data());
    CHECK(s.size() == 5 + 1 + 143 + 1 && s[3] == 0x10 && s[4] == 0x03 && s[5] == 99);
    CHECK(s[6] == 0x25 && s[102] == 'A' && s[26] == 0x70);

    auto parsed = sysex::parse(m);
    CHECK(parsed && parsed->kind == sysex::Kind::PanelDump && parsed->data == p.data());
    auto ps = sysex::parse(s);
    CHECK(ps && ps->kind == sysex::Kind::PresetDump && ps->program == 99 && ps->deviceId == 0x10);
    CHECK(ps && Preset::fromData(ps->data) == p);

    CHECK(sysex::requestPanel(3) == Bytes({0xF0, 0x04, 0x01, 0x03, 0x05, 0xF7}));
    CHECK(sysex::requestPreset(0, 127) == Bytes({0xF0, 0x04, 0x01, 0x00, 0x06, 0x7F, 0xF7}));
    CHECK(sysex::requestAllPresets(0) == Bytes({0xF0, 0x04, 0x01, 0x00, 0x04, 0xF7}));
    auto rq = sysex::parse(sysex::requestPreset(0, 5));
    CHECK(rq && rq->kind == sysex::Kind::Request && rq->program == 5);
    auto mk = sysex::parse(sysex::libraryMarker(4));
    CHECK(mk && mk->kind == sysex::Kind::LibraryMarker && mk->bank == 4);
    CHECK(!sysex::parse(Bytes{0xF0, 0x01}));
    auto other = sysex::parse(Bytes{0xF0, 0x43, 0x10, 0x00, 0xF7});
    CHECK(other && other->kind == sysex::Kind::Unknown);
    // Truncated dump: not taken as a sound.
    Bytes shortDump(m.begin(), m.begin() + 40);
    shortDump.push_back(0xF7);
    auto sd = sysex::parse(shortDump);
    CHECK(sd && sd->kind == sysex::Kind::OtherVoyager);

    // Pack / unpack.
    Bytes data(kDataSize);
    for (int i = 0; i < kDataSize; ++i) data[static_cast<size_t>(i)] = static_cast<uint8_t>(i * 37 + 11);
    Bytes packed = sysex::packBits(data, 143);
    CHECK(packed.size() == 143);
    for (uint8_t b : packed) CHECK(b < 0x80);
    CHECK(sysex::unpackBits(packed, kDataSize) == data);

    auto parts = sysex::split(Bytes{0x00, 0xF0, 0x04, 0xF7, 0x99, 0xF0, 0x01, 0x90, 0xF0, 0x7D, 0xF7});
    CHECK(parts.size() == 2);
}

// A bank dump laid out as a real Voyager sends it: 128 records of 1,024 bits, 24 bits in.
static Bytes makeBankPayload(std::vector<Preset>& presets) {
    const int offsetBits = 24;
    const int stride = 1024;
    const size_t bits = static_cast<size_t>(offsetBits) + stride * 128;
    Bytes stream((bits + 7) / 8, 0);
    presets.clear();
    for (int k = 0; k < 128; ++k) {
        Preset p = Preset::makeInit();
        p.setName("Preset " + std::to_string(k + 1));
        p.set(P::FilterCutoff, k * 500);
        p.set(P::Osc2Octave, k % 6);
        p.set(P::PotMap3Dest, k % 40);
        presets.push_back(p);
        Bytes rec = p.data();
        rec.insert(rec.end(), {0x11, 0x22, 0x33});
        for (size_t i = 0; i < rec.size(); ++i)
            writeBits(stream, static_cast<size_t>(offsetBits) + static_cast<size_t>(stride) * k + i * 8, 8, rec[i]);
    }
    return sysex::packBits(stream, (bits + 6) / 7);
}

static void testBankDecode() {
    std::vector<Preset> presets;
    {
        Bytes payload = makeBankPayload(presets);
        CHECK(payload.size() == 18728);
        auto d = sysex::decodeBank(payload);
        CHECK(d.ok);
        CHECK(d.presets.size() == 128);
        bool same = d.ok && d.presets.size() == 128;
        for (int k = 0; same && k < 128; ++k) same = Preset::fromData(d.presets[static_cast<size_t>(k)]) == presets[static_cast<size_t>(k)];
        CHECK(same);
        Bytes msg = {0xF0, 0x04, 0x01, 0x00, 0x01};
        msg.insert(msg.end(), payload.begin(), payload.end());
        msg.push_back(0xF7);
        auto m = sysex::parse(msg);
        CHECK(m && m->kind == sysex::Kind::BankDump && m->bankDecoded);
    }
    // Random data is not mistaken for a bank.
    std::srand(1);
    Bytes junk(18728);
    for (auto& b : junk) b = static_cast<uint8_t>(std::rand() & 0x7F);
    CHECK(!sysex::decodeBank(junk).ok);
    CHECK(!sysex::decodeBank(Bytes(100, 0)).ok);
}

static void testCcParser() {
    CcParser parser;
    CcParser::Result r;
    const uint8_t msb[] = {0xB0, 19, 0x40}, lsb[] = {0xB0, 51, 0x01};
    CHECK(parser.feed(msb, 3, 0, r) && r.def == &def(P::FilterCutoff) && r.value == knobFromCc14(0x40 << 7));
    CHECK(parser.feed(lsb, 3, 0, r) && r.def == &def(P::FilterCutoff) && r.value == knobFromCc14((0x40 << 7) | 1));
    const uint8_t other[] = {0xB1, 19, 0x40};
    CHECK(!parser.feed(other, 3, 0, r));  // another channel
    const uint8_t lonelyLsb[] = {0xB0, 52, 5};
    CHECK(parser.feed(lonelyLsb, 3, 0, r) && r.def == nullptr);
    const uint8_t sw[] = {0xB0, 82, 127};
    CHECK(parser.feed(sw, 3, 0, r) && r.def == &def(P::Osc1On) && r.value == 1);
    const uint8_t sel[] = {0xB0, 74, 40};
    CHECK(parser.feed(sel, 3, 0, r) && r.def == &def(P::Osc1Octave) && r.value == 2);
    const uint8_t wheel[] = {0xB0, 1, 99};
    CHECK(parser.feed(wheel, 3, 0, r) && r.def == nullptr && r.cc == 1 && r.ccValue == 99);
    const uint8_t note[] = {0x90, 60, 100};
    CHECK(!parser.feed(note, 3, 0, r));
}

static void testLibrary() {
    Library lib;
    Preset a = Preset::makeInit();
    a.setName("Alpha");
    Preset b = Preset::makeInit();
    b.setName("Bravo");
    b.set(P::FilterCutoff, 1234);
    lib.setPreset(Library::slotIndex(0, 0), a, false);
    lib.setPreset(Library::slotIndex(2, 127), b, true);
    CHECK(Library::slotLabel(Library::slotIndex(0, 0)) == "A001");
    CHECK(Library::slotLabel(Library::slotIndex(2, 127)) == "C128");
    CHECK(Library::slotLabel(kNumSlots - 1) == "G128");
    CHECK(lib.filledCount() == 2 && lib.filledCount(2) == 1);
    Bytes file = lib.saveSyx(0);
    Library lib2;
    auto r = lib2.loadSyx(file, 6);
    CHECK(r.presets == 2 && r.ignored == 0);
    CHECK(lib2.slot(Library::slotIndex(0, 0)).name == "Alpha");
    CHECK(lib2.slot(Library::slotIndex(2, 127)).preset == b);
    CHECK(!lib2.slot(Library::slotIndex(2, 127)).modified);
    // A bank exported for other tools has no marker: it goes into the chosen bank.
    Library lib3;
    auto r3 = lib3.loadSyx(lib.exportBank(0, 2), 4);
    CHECK(r3.presets == 1 && lib3.slot(Library::slotIndex(4, 127)).name == "Bravo");
    // Panel dumps are offered to the editor.
    auto r4 = lib3.loadSyx(sysex::panelDump(0, a.data()), 0);
    CHECK(r4.panels == 1 && r4.panelPresets.size() == 1 && r4.panelPresets[0] == a);
    lib.setName(Library::slotIndex(0, 0), "Renamed");
    CHECK(lib.slot(0).name == "Renamed" && lib.slot(0).modified && lib.slot(0).preset.name() == "Renamed");
    lib.clear(0);
    CHECK(!lib.slot(0).hasData && lib.filledCount() == 1);
    // A bank dump in a file fills the bank.
    std::vector<Preset> presets;
    Bytes payload = makeBankPayload(presets);
    Bytes msg = {0xF0, 0x04, 0x01, 0x00, 0x01};
    msg.insert(msg.end(), payload.begin(), payload.end());
    msg.push_back(0xF7);
    Library lib4;
    auto r5 = lib4.loadSyx(msg, 1);
    CHECK(r5.bankDumps == 1 && r5.presets == 128 && lib4.filledCount(1) == 128);
    CHECK(lib4.slot(Library::slotIndex(1, 4)).name == "Preset 5");
}

static void testFindSlots() {
    Library lib;
    const auto& categories = lists::soundCategories();
    auto put = [&](int slot, const char* name, const char* category) {
        Preset p = Preset::makeInit();
        p.setName(name);
        const auto it = std::find(categories.begin(), categories.end(), category);
        CHECK(it != categories.end());
        p.set(P::SoundCategory, static_cast<int>(it - categories.begin()));
        lib.setPreset(slot, p, false);
    };
    put(5, "Fly Bass", "vox");
    put(130, "bass drop", "synth");
    put(2, "Aardvark", "vox");
    put(895, "zing", "bells");
    put(7, "", "bells");
    using V = std::vector<int>;
    const auto loc = SlotSort::Location;
    // No query: every slot, empty ones too.
    auto r = findSlots(lib, 1, "  ", loc);
    CHECK(r.size() == 128 && r.front() == 128 && r.back() == 255);
    CHECK(findSlots(lib, -1, "", loc).size() == static_cast<size_t>(kNumSlots));
    // Every word, case ignored, in the name, category or location; empty slots are left out.
    CHECK(findSlots(lib, -1, "BASS", loc) == V({5, 130}));
    CHECK(findSlots(lib, -1, "bass  fly", loc) == V({5}));
    CHECK(findSlots(lib, 1, "bass", loc) == V({130}));
    CHECK(findSlots(lib, -1, "vox", loc) == V({2, 5}));
    CHECK(findSlots(lib, -1, "vox bass", loc) == V({5}));
    CHECK(findSlots(lib, -1, "g128", loc) == V({895}));
    CHECK(findSlots(lib, -1, "bells", loc) == V({7, 895}));  // a preset without a name is found too
    CHECK(findSlots(lib, -1, "A001", loc).empty());
    // By name: unnamed presets after the named ones, then the empty slots in location order.
    r = findSlots(lib, -1, "", SlotSort::Name);
    CHECK(r.size() == static_cast<size_t>(kNumSlots));
    CHECK(V(r.begin(), r.begin() + 7) == V({2, 130, 5, 895, 7, 0, 1}));
    // By category, then name.
    r = findSlots(lib, -1, "", SlotSort::Category);
    CHECK(V(r.begin(), r.begin() + 7) == V({895, 7, 130, 2, 5, 0, 1}));
    CHECK(findSlots(lib, -1, "bass", SlotSort::Category) == V({130, 5}));
    CHECK(categoryName(lib.slot(5)) == "vox" && categoryName(lib.slot(0)).empty());
}

static void testFavouritesAndMerge() {
    const auto named = [](const char* name, int cutoff) {
        Preset p = Preset::makeInit();
        p.setName(name);
        p.set(P::FilterCutoff, cutoff);
        return p;
    };
    // Favourites are saved in the library file, and other tools' files have none.
    Library lib;
    lib.setPreset(0, named("One", 1), false);
    lib.setPreset(130, named("Two", 2), false);
    lib.slot(130).favourite = true;
    Library again;
    auto r = again.loadSyx(lib.saveSyx(0), 0);
    CHECK(r.presets == 2 && r.ignored == 0 && again.slot(130).favourite && !again.slot(0).favourite);
    again.loadSyx(sysex::favouriteMarker(6, 127), 0);
    CHECK(!again.slot(895).favourite);  // an empty slot cannot be one
    CHECK(findSlots(lib, -1, "", SlotSort::Location, true) == std::vector<int>({130}));
    CHECK(findSlots(lib, 0, "", SlotSort::Location, true).empty());
    CHECK(findSlots(lib, -1, "favourite", SlotSort::Location) == std::vector<int>({130}));
    // The same preset fetched again stays a favourite; another one does not become one.
    lib.setPreset(130, named("Two", 99), false);
    CHECK(lib.slot(130).favourite);
    lib.setPreset(130, named("Other", 2), false);
    CHECK(!lib.slot(130).favourite);

    // Merge: own slot, taken slot, duplicate, and a duplicate that is a favourite in the other file.
    Library a, b;
    a.setPreset(0, named("A one", 1), false);
    a.setPreset(1, named("Shared", 5), false);
    b.setPreset(0, named("B one", 1), false);
    b.setPreset(2, named("B three", 3), false);
    b.setPreset(200, named("Shared", 5), false);
    b.slot(200).favourite = true;
    b.slot(2).favourite = true;
    auto m = mergeLibrary(a, b);
    CHECK(m.added == 2 && m.moved == 1 && m.duplicates == 1 && m.noRoom == 0 && m.favourites == 1);
    CHECK(a.slot(0).name == "A one" && a.slot(2).name == "B three" && a.slot(2).favourite && a.slot(2).modified);
    CHECK(a.slot(3).name == "B one" && a.slot(1).favourite && !a.slot(200).hasData && a.filledCount() == 4);
    m = mergeLibrary(a, b);
    CHECK(m.added == 0 && m.duplicates == 3 && a.filledCount() == 4);
    // A full bank spills into another, and a full library takes no more; nothing is replaced.
    Library full, more;
    for (int i = 0; i < kNumSlots - 1; ++i) full.setPreset(i, named("Full", i), false);
    more.setPreset(0, named("New 1", 1), false);
    more.setPreset(1, named("New 2", 1), false);
    m = mergeLibrary(full, more);
    CHECK(m.added == 1 && m.moved == 1 && m.noRoom == 1);
    CHECK(full.slot(kNumSlots - 1).name == "New 1" && full.slot(0).name == "Full");

    // A pot map from another sound, onto the same one here.
    Preset p = Preset::makeInit(), q = Preset::makeInit();
    q.set(P::PotMap2Dest, 25);
    CHECK(copyGroup(p, q, "Pot map 2", "Pot map 2") && p.get(P::PotMap2Dest) == 25);
}

static void testTransferQueue() {
    std::vector<Bytes> sent;
    TransferQueue q([&](const Bytes& b) {
        sent.push_back(b);
        return true;
    });
    int done = 0;
    TransferJob j1;
    j1.message = sysex::requestPreset(0, 3);
    j1.expect = sysex::Kind::PresetDump;
    j1.program = 3;
    j1.timeoutMs = 100;
    j1.retries = 1;
    j1.onDone = [&](const sysex::Message* m) {
        if (m) ++done;
    };
    q.add(j1);
    TransferJob w;  // fire and forget with a pause after it
    w.message = sysex::presetDump(0, 1, Preset().data());
    w.gapMs = 300;
    q.add(w);
    TransferJob last;
    last.message = sysex::requestPanel(0);
    q.add(last);

    q.tick(0);
    CHECK(sent.size() == 1);
    sysex::Message wrong;
    wrong.kind = sysex::Kind::PresetDump;
    wrong.program = 4;
    CHECK(!q.onMessage(wrong, 10));
    sysex::Message right = wrong;
    right.program = 3;
    CHECK(q.onMessage(right, 20));
    CHECK(done == 1);
    CHECK(sent.size() == 2);  // the write went out at once
    q.tick(100);
    CHECK(sent.size() == 2);  // still pausing
    q.tick(321);
    CHECK(sent.size() == 3);
    CHECK(!q.busy());

    // Timeout with one retry.
    sent.clear();
    int failed = 0;
    TransferJob t = j1;
    t.onDone = [&](const sysex::Message* m) {
        if (!m) ++failed;
    };
    q.add(t);
    q.tick(1000);
    q.tick(1101);
    CHECK(sent.size() == 2);
    q.tick(1202);
    CHECK(failed == 1 && !q.busy());
}

static void testConnection() {
    using S = ConnectionMonitor::State;
    using E = ConnectionMonitor::Event;
    ConnectionMonitor c;
    c.heartbeatMs = 1000;
    c.retryMs = 500;
    CHECK(!c.checkDue(0, false));
    c.portsChanged(true);
    CHECK(c.state() == S::Checking && c.checkDue(0, true));  // port-change checks do not wait
    c.checkSent(0);
    CHECK(!c.checkDue(10, false));
    CHECK(c.onNoReply(100) == E::NotFound && c.state() == S::NotFound);
    CHECK(!c.checkDue(400, false) && c.checkDue(500, false));
    c.checkSent(500);
    CHECK(c.onReply(600) == E::Connected && c.connected() && c.everConnected());
    CHECK(!c.checkDue(1200, false));
    CHECK(!c.checkDue(1700, true));  // heartbeat waits for transfers
    CHECK(c.checkDue(1700, false) && c.isHeartbeat());
    c.onTraffic(1650);
    CHECK(!c.checkDue(1700, false));
    c.checkSent(2700);
    CHECK(c.onNoReply(3000) == E::Lost && c.state() == S::Lost);
    CHECK(c.onNoReply(3600) == E::None);
    c.onTraffic(3700);
    CHECK(c.checkDue(3700, true));
    c.checkSent(3700);
    CHECK(c.onReply(3800) == E::Reconnected);
    c.heartbeatMs = 0;  // heartbeat off
    CHECK(!c.checkDue(100000, false));
    c.portsChanged(false);
    CHECK(c.state() == S::NoPorts && !c.checkDue(200000, false));
}

static void testPorts() {
    CHECK(portBaseName("UM-ONE 1") == "UM-ONE");
    CHECK(portBaseName("UM-ONE") == "UM-ONE");
    CHECK(portBaseName("MIDI 2x2 12") == "MIDI 2x2");
    auto m = findPort({"UM-ONE 3", "Other 0"}, "UM-ONE 1");
    CHECK(m && m->name == "UM-ONE 3" && !m->exact);
    CHECK(!findPort({"UM-ONE 3", "UM-ONE 4"}, "UM-ONE 1"));
    CHECK(findPort({"UM-ONE 1"}, "UM-ONE 1")->exact);
    CHECK(isVoyagerPortName("Moog Voyager") && isVoyagerPortName("MINIMOOG 2") && !isVoyagerPortName("UM-ONE"));
    CHECK(isSoftwarePortName("Microsoft GS Wavetable Synth 0"));
    auto pairs = voyagerPortPairs({"UM-ONE 0", "Voyager In 1", "loopMIDI Port 2"},
                                  {"Microsoft GS Wavetable Synth 0", "UM-ONE 1", "Voyager Out 2"});
    CHECK(pairs.size() == 2);
    CHECK(pairs.size() == 2 && pairs[0].input == "Voyager In 1" && pairs[0].output == "Voyager Out 2");
    CHECK(pairs.size() == 2 && pairs[1].input == "UM-ONE 0" && pairs[1].output == "UM-ONE 1");
}

static void testSentAndKeepAlive() {
    // onSent: only for a job that went out, not one that failed or was cancelled.
    bool portOpen = true;
    TransferQueue q([&](const Bytes&) { return portOpen; });
    int sent = 0, ended = 0;
    TransferJob w;
    w.message = sysex::presetDump(0, 1, Preset().data());
    w.gapMs = 300;
    w.onSent = [&] { ++sent; };
    w.onDone = [&](const sysex::Message*) { ++ended; };
    q.add(w);
    q.add(w);
    q.tick(0);
    CHECK(sent == 1 && ended == 1);
    q.cancelAll();
    CHECK(sent == 1 && ended == 2);
    portOpen = false;
    q.add(w);
    q.tick(1000);
    CHECK(sent == 1 && ended == 3);
    portOpen = true;
    // A piece of a long reply restarts the timeout.
    bool timedOut = false;
    TransferJob j;
    j.message = sysex::requestAllPresets(0);
    j.expect = sysex::Kind::BankDump;
    j.timeoutMs = 1000;
    j.retries = 0;
    j.onDone = [&](const sysex::Message* m) { timedOut = !m; };
    q.add(j);
    q.tick(2000);
    q.keepAlive(2900);
    q.tick(3500);
    CHECK(q.busy() && !timedOut);
    q.tick(3901);
    CHECK(!q.busy() && timedOut);
}

static void testAssembler() {
    sysex::Assembler a;
    auto out = a.feed({0xF0, 1, 2, 0xF7});
    CHECK(out.size() == 1 && out[0] == Bytes({0xF0, 1, 2, 0xF7}) && !a.assembling());
    // A dump in 4 KB pieces, with a controller in the middle passed on at once.
    Bytes whole = {0xF0, 0x04, 0x01, 0x00, 0x01};
    for (int i = 0; i < 18720; ++i) whole.push_back(static_cast<uint8_t>(i % 128));
    whole.push_back(0xF7);
    std::vector<Bytes> got;
    for (size_t at = 0; at < whole.size(); at += 4096) {
        const auto from = whole.begin() + static_cast<std::ptrdiff_t>(at);
        const auto to = whole.begin() + static_cast<std::ptrdiff_t>(std::min(at + 4096, whole.size()));
        for (auto& m : a.feed(Bytes(from, to))) got.push_back(m);
        if (at == 4096) {
            CHECK(a.assembling() && a.pendingBytes() == 8192);
            out = a.feed({0xB0, 1, 64});
            CHECK(out.size() == 1 && out[0] == Bytes({0xB0, 1, 64}));
        }
    }
    CHECK(got.size() == 1 && got[0] == whole);
    CHECK(!a.assembling());
    // The last piece is only the F7.
    CHECK(a.feed({0xF0, 1, 2}).empty());
    out = a.feed({0xF7});
    CHECK(out.size() == 1 && out[0] == Bytes({0xF0, 1, 2, 0xF7}));
    // A new F0 drops an unfinished message.
    a.feed({0xF0, 1, 2});
    out = a.feed({0xF0, 9, 0xF7});
    CHECK(out.size() == 1 && out[0] == Bytes({0xF0, 9, 0xF7}));
}

static void testTransferReport() {
    using K = TransferReport::Kind;
    auto has = [](const std::string& s, const char* part) { return s.find(part) != std::string::npos; };
    TransferReport r;
    CHECK(!r.active());
    r.begin(K::Fetch, 1, false);
    r.done = 1;
    CHECK(!r.problem() && r.text() == "Transfer complete: fetched 1 preset.");
    r.begin(K::Fetch, 8, false);
    r.done = 1;
    r.noReply = {"A001", "A002", "A003", "A004", "A005", "A006", "A007"};
    CHECK(r.problem());
    CHECK(has(r.text(), "Fetched 1 of 8 presets. No reply for A001, A002, A003, A004, A005 and 2 more."));
    CHECK(has(r.text(), "RECEIVE PRESETS"));
    r.begin(K::WriteVerified, 2, false);
    CHECK(r.noReply.empty() && r.done == 0);
    r.done = 1;
    r.different = {"B010"};
    CHECK(has(r.text(), "Verified 1 of 2 presets.") && has(r.text(), "Different when read back: B010."));
    CHECK(!has(r.text(), "cables"));  // the connection worked
    r.begin(K::WriteUnverified, 3, false);
    r.done = 3;
    CHECK(r.text() == "Sent 3 presets to the Voyager, not verified.");
    r.begin(K::Fetch, 10, false);
    r.done = 4;
    r.cancelled = true;
    CHECK(!r.problem() && r.text() == "Transfers cancelled: 4 of 10 done.");
    // Added to transfers still running: reported together.
    r.begin(K::Fetch, 2, false);
    r.begin(K::WriteVerified, 3, true);
    CHECK(r.kind == K::Mixed && r.total == 5);
    r.done = 5;
    CHECK(r.text() == "Transfer complete: 5 of 5 done.");
}

static void testEditHistory() {
    auto with = [](Preset p, P id, int v) {
        p.set(id, v);
        return p;
    };
    const Preset a = Preset::makeInit();
    const Preset b = with(a, P::FilterAttack, 1000), c = with(b, P::FilterAttack, 2000);
    const Preset d = with(c, P::VolumeDecay, 3000);
    CHECK(differences(a, a).count() == 0);
    CHECK(differences(a, b).count() == 1 && differences(a, b).params[0]->id == static_cast<int>(P::FilterAttack));
    CHECK(differences(a, d).count() == 2);
    Preset named = d;
    named.setName("Other name");
    CHECK(differences(d, named).name && differences(d, named).count() == 1);

    // Separate steps, undone and redone.
    EditHistory h;
    CHECK(!h.nextUndo() && !h.nextRedo());
    h.record(a, b, 1, 0);
    h.record(b, d, 2, 100);
    CHECK(h.nextUndo() && h.nextUndo()->before == b);
    h.undo();
    CHECK(h.nextUndo() && h.nextUndo()->before == a && h.nextRedo() && h.nextRedo()->after == d);
    h.undo();
    h.undo();  // nothing left: no effect
    CHECK(!h.nextUndo() && h.nextRedo() && h.nextRedo()->after == b);
    h.redo();
    CHECK(h.nextUndo() && h.nextUndo()->after == b);
    h.record(b, c, 3, 200);  // recording clears what could be redone
    CHECK(!h.nextRedo());

    // Quick changes with the same key are one step; a pause or an undo starts a new one.
    h.clear();
    h.record(a, b, 7, 0);
    h.record(b, c, 7, 1400);
    h.record(c, d, 7, 2800);
    CHECK(h.nextUndo() && h.nextUndo()->before == a && h.nextUndo()->after == d);
    h.record(d, named, 7, 4300);
    CHECK(h.nextUndo()->before == d);
    h.undo();
    h.record(d, c, 7, 4400);
    CHECK(h.nextUndo()->before == d && h.nextUndo()->after == c);
    // Back to the start: no step left. No change: nothing recorded.
    h.clear();
    h.record(a, b, 4, 0);
    h.record(b, a, 4, 10);
    CHECK(!h.nextUndo());
    h.record(a, a, 4, 20);
    CHECK(!h.nextUndo());
    // The oldest steps are dropped past the limit.
    for (std::size_t i = 0; i < EditHistory::kMaxSteps + 10; ++i) h.record(a, b, static_cast<uint32_t>(i), 0);
    std::size_t n = 0;
    for (; h.nextUndo(); ++n) h.undo();
    CHECK(n == EditHistory::kMaxSteps);
}

static void testCopyGroup() {
    Preset p = Preset::makeInit();
    p.set(P::PotMap1Source, 5);
    p.set(P::PotMap1Dest, 25);
    p.set(P::PotMap1Dir, 1);
    p.set(P::PotMap1Amount, 2);
    CHECK(groupSummary(p, "Pot map 1") == "Pot map 1: MOD 1 to filter cutoff, 50%");
    const Preset before = p;
    CHECK(copyGroup(p, "Pot map 1", "Pot map 3"));
    CHECK(p.get(P::PotMap3Source) == 5 && p.get(P::PotMap3Dest) == 25 && p.get(P::PotMap3Dir) == 1 &&
          p.get(P::PotMap3Amount) == 2);
    for (const ParamDef* d : differences(before, p).params) CHECK(d->group == "Pot map 3");
    // Axes, with the settings stored elsewhere in the sound (LFO sample and hold).
    p.set(P::TsXDest, 1);
    p.set(P::TsXAmount, 3);
    p.set(P::TsXDir, 1);
    p.set(P::TsXCc, 7);
    p.set(P::TsXLfoSh, 1);
    CHECK(groupSummary(p, "Touch surface X") == "Touch surface X: filter cutoff, 100%");
    CHECK(copyGroup(p, "Touch surface X", "Touch surface A"));
    CHECK(p.get(P::TsADest) == 1 && p.get(P::TsAAmount) == 3 && p.get(P::TsADir) == 1 && p.get(P::TsACc) == 7 &&
          p.get(P::TsALfoSh) == 1);
    // Different kinds, or groups that cannot be copied: nothing changes.
    const Preset same = p;
    CHECK(!copyGroup(p, "Pot map 1", "Touch surface X") && !copyGroup(p, "Filter", "Filter envelope") && p == same);
    // The groups of one kind have the same settings.
    for (const auto& kind : copyGroups())
        for (const auto& g : kind) {
            std::multiset<std::string> names, first;
            for (const auto& d : ParamTable::instance().all()) {
                if (d.group == g) names.insert(d.name);
                if (d.group == kind.front()) first.insert(d.name);
            }
            CHECK(!names.empty() && names == first);
        }
}

static void testRandomise() {
    std::mt19937 rng(1234);
    const auto& t = ParamTable::instance();
    for (const auto& page : randomPages()) CHECK(std::count(t.pages().begin(), t.pages().end(), page) == 1);
    for (P p : {P::MasterVolume, P::HeadphoneVolume, P::SoundCategory, P::ExtOn, P::EnvGate, P::TsXCc, P::KeyboardMode})
        CHECK(!canRandomise(def(p)));
    Preset init = Preset::makeInit();
    init.setName("Keep me");
    bool varied = false, onlyAllowed = true, audible = true, quietRouting = true, inRange = true;
    Preset last = init;
    int stayed = 0;
    for (int i = 0; i < 300; ++i) {
        Preset p = init;
        randomise(p, randomPages(), 100, rng);
        varied = varied || (i > 0 && p != last);
        last = p;
        onlyAllowed = onlyAllowed && p.name() == "Keep me";
        for (const ParamDef* d : differences(init, p).params) onlyAllowed = onlyAllowed && canRandomise(*d);
        audible = audible && ((p.get(P::Osc1On) && p.get(P::Osc1Level) >= knobRaw(64)) ||
                              (p.get(P::Osc2On) && p.get(P::Osc2Level) >= knobRaw(64)) ||
                              (p.get(P::Osc3On) && p.get(P::Osc3Level) >= knobRaw(64)) ||
                              (p.get(P::NoiseOn) && p.get(P::NoiseLevel) >= knobRaw(64)));
        for (P d : {P::TsXDest, P::TsYDest, P::TsADest, P::PotMap2Dest, P::PotMap3Dest, P::PotMap4Dest})
            quietRouting = quietRouting && formatValue(def(d), p.get(d)).find("master volume") == std::string::npos &&
                           formatValue(def(d), p.get(d)).find("headphone") == std::string::npos;
        // Pot map 1 is pointed at the master volume, turned off: its amount must not be turned up.
        if (formatValue(def(P::PotMap1Dest), p.get(P::PotMap1Dest)) == "master volume") {
            ++stayed;
            quietRouting = quietRouting && p.get(P::PotMap1Amount) == 0 && p.get(P::PotMap1Source) == init.get(P::PotMap1Source);
        }
        Preset slight = init;
        randomise(slight, randomPages(), 25, rng);
        if (slight.get(P::PotMap1Dest) == init.get(P::PotMap1Dest)) {
            ++stayed;
            quietRouting = quietRouting && slight.get(P::PotMap1Amount) == 0;
        }
        inRange = inRange && p.get(P::FilterCutoff) >= knobRaw(48) && p.get(P::VolumeSustain) >= knobRaw(64);
    }
    CHECK(varied);
    CHECK(onlyAllowed);
    CHECK(audible);
    CHECK(quietRouting);
    CHECK(stayed > 100);
    CHECK(inRange);
    // Only the pages asked for, and a small amount moves knobs a little.
    Preset p = init;
    randomise(p, {"Filter and envelopes"}, 10, rng);
    CHECK(p != init);
    for (const ParamDef* d : differences(init, p).params) {
        CHECK(d->page == "Filter and envelopes");
        if (d->isKnob()) CHECK(std::abs(p.get(*d) - init.get(*d)) <= 6554);
    }
    p = init;
    randomise(p, {}, 100, rng);
    CHECK(p == init);
}

static void testSearchParams() {
    auto r = searchParams("CUTOFF");
    CHECK(!r.empty() && r[0]->key == "filter.cutoff");
    // Every word must match, in the name, group or page, in any order.
    r = searchParams("  attack   volume ");
    CHECK(r.size() == 1 && r[0]->id == static_cast<int>(P::VolumeAttack));
    // The exact name comes first, then names that start with the query.
    r = searchParams("glide");
    CHECK(r.size() >= 5 && r[0]->id == static_cast<int>(P::GlideOn) && r[1]->name.rfind("Glide ", 0) == 0);
    for (const auto* d : searchParams("e")) CHECK(!d->hidden);
    CHECK(searchParams("").empty() && searchParams("   ").empty());
    CHECK(searchParams("no such setting xyz").empty());
    // Glide modes have names; the raw values are unchanged.
    const ParamDef& mode = ParamTable::instance().get(P::GlideMode);
    CHECK(mode.min == 0 && mode.max == 7);
    CHECK(formatValue(mode, 0) == "1 normal" && formatValue(mode, 7).rfind("8 ", 0) == 0);
}

int main() {
    testParamTable();
    testValues();
    testPreset();
    testDumpLayout();
    testBankDecode();
    testCcParser();
    testLibrary();
    testFindSlots();
    testFavouritesAndMerge();
    testTransferQueue();
    testSentAndKeepAlive();
    testAssembler();
    testTransferReport();
    testEditHistory();
    testSearchParams();
    testCopyGroup();
    testRandomise();
    testConnection();
    testPorts();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
