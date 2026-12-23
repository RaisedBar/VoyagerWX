// SysEx message building / parsing for the Minimoog Voyager.
// Source: "Voyager System Exclusive Panel Dump Format" / "Single Preset Dump Format" (Moog).
//
//   F0 04 01 dd 01 <bank data> F7         All presets dump (the 128 presets of the current bank)
//   F0 04 01 dd 02 <143 bytes> F7         Panel dump (the current sound)
//   F0 04 01 dd 03 nn <143 bytes> F7      Single preset dump, preset nn (0-127) of the current bank
//   F0 04 01 dd 04 F7                     All presets dump request
//   F0 04 01 dd 05 F7                     Panel dump request
//   F0 04 01 dd 06 nn F7                  Single preset dump request
//
// 04 = Moog, 01 = Voyager, dd = SysEx device ID (0-127). The 143 data bytes carry the 125-byte
// sound (Preset.h) as a little-endian bit stream: MIDI byte k holds stream bits 7k to 7k+6 in
// its bits 0-6.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Preset.h"

namespace vy {

namespace sysex {

constexpr uint8_t kStart = 0xF0;
constexpr uint8_t kEnd = 0xF7;
constexpr uint8_t kMoog = 0x04;
constexpr uint8_t kVoyager = 0x01;
constexpr uint8_t kNonCommercial = 0x7D;  // used for this editor's own library file markers
constexpr int kPackedSize = 143;          // MIDI data bytes of one sound

enum Command : uint8_t {
    AllPresetsDump = 0x01,
    PanelDump = 0x02,
    PresetDump = 0x03,
    RequestAllPresets = 0x04,
    RequestPanel = 0x05,
    RequestPreset = 0x06,
};

enum class Kind {
    Unknown,
    PanelDump,
    PresetDump,
    BankDump,       // all presets dump
    Request,        // a dump request (e.g. from another editor)
    OtherVoyager,   // a Voyager message this editor does not decode (e.g. OS update data)
    LibraryMarker,  // "the following presets belong to bank n" (this editor's library files)
    FavouriteMarker,  // "preset n of bank b is a favourite" (this editor's library files)
};

struct Message {
    Kind kind = Kind::Unknown;
    uint8_t deviceId = 0;
    uint8_t command = 0;
    int bank = -1;     // the markers only
    int program = -1;  // PresetDump / preset request: 0-127
    Bytes data;        // PanelDump / PresetDump: the 125-byte sound
    // BankDump: the decoded presets (128 when bankDecoded), and how they were found.
    std::vector<Bytes> bankPresets;
    bool bankDecoded = false;
    std::string bankInfo;
};

// Requests
Bytes requestPanel(uint8_t dev);
Bytes requestPreset(uint8_t dev, int program);
Bytes requestAllPresets(uint8_t dev);

// Data
Bytes panelDump(uint8_t dev, const Bytes& data);
Bytes presetDump(uint8_t dev, int program, const Bytes& data);
// Marks the start of a bank in this editor's library files (ignored by the Voyager).
Bytes libraryMarker(int bank);
// Marks a favourite in this editor's library files (ignored by the Voyager): F0 7D 'V' 'Y' 'F' bank preset F7.
Bytes favouriteMarker(int bank, int program);

// Parse one complete SysEx message (F0 ... F7).
std::optional<Message> parse(const Bytes& msg);

// Split a byte buffer (e.g. a .syx file) into individual F0..F7 messages.
std::vector<Bytes> split(const Bytes& data);

// The Voyager's bit-stream packing: 'data' bytes -> 7-bit MIDI bytes (LSB first) and back.
Bytes packBits(const Bytes& data, size_t packedSize);
Bytes unpackBits(const Bytes& packed, size_t dataSize);

// Finds the 128 presets in an all presets dump. Its layout is not documented; the presets
// are located by trying record sizes and offsets until every record looks like a valid
// sound (switch / selector fields in range, readable names). See SysEx.cpp.
struct BankDecode {
    bool ok = false;
    std::vector<Bytes> presets;  // 128 sounds of 125 bytes
    std::string info;            // what was found, or why it failed
};
BankDecode decodeBank(const Bytes& payload);  // the bytes between the command byte and F7

std::string toHex(const Bytes& b, size_t maxBytes = 48);

// Joins a SysEx message that arrives in pieces. On Windows each full input buffer (4 KB) is
// passed on by itself, so a bank dump comes as a piece starting with F0, then pieces of data
// bytes, the last ending with F7.
class Assembler {
public:
    static constexpr size_t kMaxBytes = 1024 * 1024;  // a longer message is dropped

    // Feeds one message as delivered by the driver. Returns the complete messages it yields.
    // Channel and system messages that arrive in the middle of a SysEx message are passed on
    // at once.
    std::vector<Bytes> feed(Bytes piece);
    bool assembling() const { return active_; }
    size_t pendingBytes() const { return partial_.size(); }
    void reset();

private:
    Bytes partial_;
    bool active_ = false;
};

}  // namespace sysex
}  // namespace vy
