// A Voyager sound: the 125-byte block carried by panel and single-preset dumps.
//
// The bytes are kept as received, so fields this editor does not know about (and unused
// bits) are sent back unchanged. Parameters are read and written as bit fields
// (see Params.h).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Params.h"

namespace vy {

using Bytes = std::vector<uint8_t>;

// Bit-field access on a little-endian bit stream (bit 0 = bit 0 of byte 0).
uint32_t readBits(const Bytes& data, size_t pos, int width);
void writeBits(Bytes& data, size_t pos, int width, uint32_t value);

class Preset {
public:
    Preset();  // all zero; use makeInit() for a playable sound

    // Appendix C, "Initialization Parameters", named "Init".
    static Preset makeInit();
    // From a dump's data block (padded with zeros / truncated to 125 bytes).
    static Preset fromData(const Bytes& data);

    const Bytes& data() const { return data_; }

    int get(const ParamDef& d) const;
    int get(P p) const { return get(ParamTable::instance().get(p)); }
    // Clamps to the parameter's range.
    void set(const ParamDef& d, int value);
    void set(P p, int value) { set(ParamTable::instance().get(p), value); }

    // Characters outside printable ASCII are shown as '?'. Trailing spaces are removed.
    std::string name() const;
    // Up to 24 characters; other characters become '?'; padded with spaces.
    void setName(const std::string& name);

    bool operator==(const Preset& o) const { return data_ == o.data_; }
    bool operator!=(const Preset& o) const { return !(*this == o); }

private:
    Bytes data_;
};

// The incoming side of 14-bit control changes: the Voyager sends the MSB then the LSB.
// Feed every channel message; returns true when a parameter value is complete.
class CcParser {
public:
    struct Result {
        const ParamDef* def = nullptr;  // nullptr: a controller the Voyager does not store
        int value = 0;                  // the model value (16-bit for knobs)
        int cc = 0;                     // the controller number received
        int ccValue = 0;                // its 7-bit value
    };
    // 'channel' 0-15. Returns false for messages that are not control changes on the channel.
    bool feed(const uint8_t* msg, size_t len, int channel, Result& out);

private:
    int msb_[32] = {};
    bool haveMsb_[32] = {};
};

}  // namespace vy
