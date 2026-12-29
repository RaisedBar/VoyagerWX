#include "Preset.h"

#include <algorithm>

namespace vy {

uint32_t readBits(const Bytes& data, size_t pos, int width) {
    uint32_t v = 0;
    for (int i = 0; i < width; ++i) {
        size_t p = pos + static_cast<size_t>(i);
        if (p / 8 >= data.size()) break;
        if (data[p / 8] & (1u << (p % 8))) v |= 1u << i;
    }
    return v;
}

void writeBits(Bytes& data, size_t pos, int width, uint32_t value) {
    for (int i = 0; i < width; ++i) {
        size_t p = pos + static_cast<size_t>(i);
        if (p / 8 >= data.size()) break;
        const uint8_t mask = static_cast<uint8_t>(1u << (p % 8));
        if (value & (1u << i))
            data[p / 8] |= mask;
        else
            data[p / 8] &= static_cast<uint8_t>(~mask);
    }
}

Preset::Preset() : data_(kDataSize, 0) {}

Preset Preset::makeInit() {
    Preset p;
    for (const auto& d : ParamTable::instance().all()) p.set(d, d.defaultValue);
    p.setName("Init");
    return p;
}

Preset Preset::fromData(const Bytes& data) {
    Preset p;
    std::copy_n(data.begin(), std::min(data.size(), p.data_.size()), p.data_.begin());
    return p;
}

int Preset::get(const ParamDef& d) const {
    uint32_t v = readBits(data_, d.lo.pos, d.lo.width);
    if (d.hi.width) v |= readBits(data_, d.hi.pos, d.hi.width) << d.lo.width;
    if (d.storedFrom >= 0) return std::clamp(d.storedFrom - static_cast<int>(v), d.min, d.max);
    int w = d.width();
    if (d.isSigned && w > 0 && w < 32 && (v & (1u << (w - 1)))) return static_cast<int>(v) - (1 << w);
    return static_cast<int>(v);
}

void Preset::set(const ParamDef& d, int value) {
    value = std::clamp(value, d.min, d.max);
    if (d.storedFrom >= 0) value = d.storedFrom - value;
    uint32_t v = static_cast<uint32_t>(value);  // two's complement for signed fields
    writeBits(data_, d.lo.pos, d.lo.width, v);
    if (d.hi.width) writeBits(data_, d.hi.pos, d.hi.width, v >> d.lo.width);
}

std::string Preset::name() const {
    std::string s;
    for (int i = 0; i < kNameLength; ++i) {
        uint8_t c = data_[static_cast<size_t>(kNameOffset + i)] & 0x7F;  // bit 7 marks the end of a line
        if (c == 0) c = ' ';
        s.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : '?');
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

void Preset::setName(const std::string& name) {
    for (int i = 0; i < kNameLength; ++i) {
        char c = i < static_cast<int>(name.size()) ? name[static_cast<size_t>(i)] : ' ';
        unsigned char u = static_cast<unsigned char>(c);
        u = (u >= 32 && u < 127) ? u : '?';
        // Bit 7 is set on the last character of each line in presets stored on the Voyager: keep it.
        uint8_t& at = data_[static_cast<size_t>(kNameOffset + i)];
        at = static_cast<uint8_t>((at & 0x80) | u);
    }
}

// ---------------------------------------------------------------------------------------
bool CcParser::feed(const uint8_t* msg, size_t len, int channel, Result& out) {
    if (len < 3 || (msg[0] & 0xF0) != 0xB0 || (msg[0] & 0x0F) != channel) return false;
    const int cc = msg[1] & 0x7F, v = msg[2] & 0x7F;
    out = Result{};
    out.cc = cc;
    out.ccValue = v;
    bool isLsb = false;
    const ParamDef* d = ParamTable::instance().findCc(cc, &isLsb);
    if (d && d->ccKind == CcKind::Pair) {
        const int msbCc = d->cc;
        if (!isLsb) {
            // MSB: a value on its own (the LSB normally follows and refines it).
            msb_[msbCc] = v;
            haveMsb_[msbCc] = true;
            out.def = d;
            out.value = knobFromCc14(v << 7);
            return true;
        }
        if (!haveMsb_[msbCc]) return true;  // LSB without an MSB: nothing to update
        out.def = d;
        out.value = knobFromCc14((msb_[msbCc] << 7) | v);
        return true;
    }
    if (d) {
        out.def = d;
        out.value = valueFromCc(*d, v);
        return true;
    }
    // Performance controllers 1/33, 2/34, 4/36 (mod wheel, MOD 1, MOD 2): not stored.
    return true;
}

}  // namespace vy
