#include "SysEx.h"

#include <algorithm>
#include <cstdio>

namespace vy::sysex {

namespace {

Bytes header(uint8_t dev, uint8_t cmd) { return {kStart, kMoog, kVoyager, static_cast<uint8_t>(dev & 0x7F), cmd}; }

uint8_t b7(int v) { return static_cast<uint8_t>(v & 0x7F); }

void appendSound(Bytes& out, const Bytes& data) {
    Bytes d = data;
    d.resize(kDataSize, 0);
    Bytes packed = packBits(d, kPackedSize);
    out.insert(out.end(), packed.begin(), packed.end());
}

// Library marker: F0 7D 'V' 'Y' 'B' bank F7
constexpr uint8_t kMarker[] = {'V', 'Y', 'B'};

}  // namespace

Bytes requestPanel(uint8_t dev) {
    Bytes b = header(dev, RequestPanel);
    b.push_back(kEnd);
    return b;
}

Bytes requestPreset(uint8_t dev, int program) {
    Bytes b = header(dev, RequestPreset);
    b.push_back(b7(program));
    b.push_back(kEnd);
    return b;
}

Bytes requestAllPresets(uint8_t dev) {
    Bytes b = header(dev, RequestAllPresets);
    b.push_back(kEnd);
    return b;
}

Bytes panelDump(uint8_t dev, const Bytes& data) {
    Bytes b = header(dev, PanelDump);
    appendSound(b, data);
    b.push_back(kEnd);
    return b;
}

Bytes presetDump(uint8_t dev, int program, const Bytes& data) {
    Bytes b = header(dev, PresetDump);
    b.push_back(b7(program));
    appendSound(b, data);
    b.push_back(kEnd);
    return b;
}

Bytes libraryMarker(int bank) {
    return {kStart, kNonCommercial, kMarker[0], kMarker[1], kMarker[2], b7(bank), kEnd};
}

Bytes favouriteMarker(int bank, int program) {
    return {kStart, kNonCommercial, kMarker[0], kMarker[1], 'F', b7(bank), b7(program), kEnd};
}

Bytes packBits(const Bytes& data, size_t packedSize) {
    Bytes out(packedSize, 0);
    const size_t bits = data.size() * 8;
    for (size_t i = 0; i < bits && i / 7 < packedSize; ++i)
        if (data[i / 8] & (1u << (i % 8))) out[i / 7] |= static_cast<uint8_t>(1u << (i % 7));
    return out;
}

Bytes unpackBits(const Bytes& packed, size_t dataSize) {
    Bytes out(dataSize, 0);
    const size_t bits = std::min(packed.size() * 7, dataSize * 8);
    for (size_t i = 0; i < bits; ++i)
        if (packed[i / 7] & (1u << (i % 7))) out[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
    return out;
}

// ---- All presets dump ----------------------------------------------------------------------
//
// The dump format document describes single sounds only. Reports from users who decoded bank
// dumps say a bank is one message of 18,732 bytes (without F0 / F7) with presets 146 MIDI
// bytes and 2 bits (1,024 bits = 128 bytes) apart, i.e. 3 more bytes than a single preset.
// Rather than rely on that, the decoder tries each plausible record size and starting bit
// and accepts a layout only if all 128 records pass checks that random data almost never
// passes: the 3 octave selectors (0-5), the 4 mod bus source / destination selectors (0-5),
// the 8 pot map sources / destinations (0-39) and the 2 pitch bend amounts (0-10). The name
// (24 characters) is then looked for at byte 84 (as in a single preset) or at byte 87 (3
// extra bytes before the name). The record is converted to the single-preset layout.
namespace {

bool plausible(const Bytes& rec) {
    auto bits = [&](int byte, int bit, int width) {
        return static_cast<int>(readBits(rec, static_cast<size_t>(byte * 8 + bit), width));
    };
    if (bits(78, 2, 3) > 5 || bits(78, 5, 3) > 5 || bits(79, 0, 3) > 5) return false;  // octaves
    if (bits(76, 2, 3) > 5 || bits(76, 5, 3) > 5 || bits(77, 2, 3) > 5 || bits(77, 5, 3) > 5) return false;
    for (int m = 0; m < 8; ++m)
        if (bits(m, 0, 6) > 39) return false;  // pot map sources / destinations
    if (bits(11, 0, 4) > 10 || bits(11, 4, 4) > 10) return false;  // pitch bend amounts
    return true;
}

int readableNames(const std::vector<Bytes>& recs, int nameAt) {
    int n = 0;
    for (const Bytes& r : recs) {
        bool ok = true;
        for (int i = 0; i < kNameLength && ok; ++i) {
            uint8_t c = r[static_cast<size_t>(nameAt + i)];
            ok = c == 0 || (c >= 32 && c < 127);
        }
        n += ok ? 1 : 0;
    }
    return n;
}

}  // namespace

BankDecode decodeBank(const Bytes& payload) {
    BankDecode result;
    const size_t totalBits = payload.size() * 7;
    const Bytes stream = unpackBits(payload, (totalBits + 7) / 8);
    // Record sizes in bits: 128 bytes (reported), 125 bytes, 143 / 144 / 146 MIDI bytes.
    const int strides[] = {1024, 1000, 1001, 1008, 1022};
    for (int stride : strides) {
        const int recBytes = std::max(kDataSize, stride / 8);
        for (int offset = 0; offset <= 96; ++offset) {
            if (static_cast<size_t>(offset) + static_cast<size_t>(stride) * (kPresetsPerBank - 1) +
                    static_cast<size_t>(recBytes) * 8 > totalBits)
                break;
            std::vector<Bytes> recs;
            recs.reserve(kPresetsPerBank);
            bool ok = true;
            for (int k = 0; k < kPresetsPerBank && ok; ++k) {
                Bytes rec(static_cast<size_t>(recBytes), 0);
                const size_t base = static_cast<size_t>(offset) + static_cast<size_t>(stride) * k;
                for (int i = 0; i < recBytes; ++i)
                    rec[static_cast<size_t>(i)] = static_cast<uint8_t>(readBits(stream, base + i * 8u, 8));
                ok = plausible(rec);
                recs.push_back(std::move(rec));
            }
            if (!ok) continue;
            // Find the names.
            int nameAt = -1, best = 0;
            for (int at : {kNameOffset, kNameOffset + 3}) {
                if (at + kNameLength > recBytes) continue;
                int n = readableNames(recs, at);
                if (n > best) {
                    best = n;
                    nameAt = at;
                }
            }
            if (nameAt < 0 || best < kPresetsPerBank - 8) continue;  // allow a few odd characters
            for (const Bytes& r : recs) {
                Bytes sound(r.begin(), r.begin() + kNameOffset);
                sound.insert(sound.end(), r.begin() + nameAt, r.begin() + nameAt + (kDataSize - kNameOffset));
                result.presets.push_back(std::move(sound));
            }
            result.ok = true;
            char buf[160];
            std::snprintf(buf, sizeof buf, "128 presets found: %d bits apart starting at bit %d, names at byte %d",
                          stride, offset, nameAt);
            result.info = buf;
            return result;
        }
    }
    result.info = "The layout of this bank dump was not recognised (" + std::to_string(payload.size()) +
                  " data bytes). Fetch the presets one at a time instead.";
    return result;
}

// ---------------------------------------------------------------------------------------------
std::optional<Message> parse(const Bytes& m) {
    if (m.size() < 3 || m.front() != kStart || m.back() != kEnd) return std::nullopt;
    Message msg;
    const size_t end = m.size() - 1;  // index of F7

    if (m[1] == kNonCommercial && m.size() == 7 && m[2] == kMarker[0] && m[3] == kMarker[1] && m[4] == kMarker[2]) {
        msg.kind = Kind::LibraryMarker;
        msg.bank = m[5];
        return msg;
    }
    if (m[1] == kNonCommercial && m.size() == 8 && m[2] == kMarker[0] && m[3] == kMarker[1] && m[4] == 'F') {
        msg.kind = Kind::FavouriteMarker;
        msg.bank = m[5];
        msg.program = m[6];
        return msg;
    }
    if (m.size() < 6 || m[1] != kMoog || m[2] != kVoyager) return msg;  // Unknown
    msg.deviceId = m[3];
    msg.command = m[4];
    msg.kind = Kind::OtherVoyager;
    const size_t body = 5;

    switch (m[4]) {
        case PanelDump:
            if (end - body < static_cast<size_t>(kPackedSize) - 1) return msg;
            msg.kind = Kind::PanelDump;
            msg.data = unpackBits(Bytes(m.begin() + body, m.begin() + static_cast<long>(end)), kDataSize);
            break;
        case PresetDump:
            if (end - body < static_cast<size_t>(kPackedSize)) return msg;
            msg.kind = Kind::PresetDump;
            msg.program = m[body];
            msg.data = unpackBits(Bytes(m.begin() + body + 1, m.begin() + static_cast<long>(end)), kDataSize);
            break;
        case AllPresetsDump: {
            msg.kind = Kind::BankDump;
            BankDecode d = decodeBank(Bytes(m.begin() + body, m.begin() + static_cast<long>(end)));
            msg.bankDecoded = d.ok;
            msg.bankPresets = std::move(d.presets);
            msg.bankInfo = d.info;
            break;
        }
        case RequestPanel:
        case RequestAllPresets: msg.kind = Kind::Request; break;
        case RequestPreset:
            msg.kind = Kind::Request;
            if (end > body) msg.program = m[body];
            break;
        default: break;
    }
    return msg;
}

std::vector<Bytes> split(const Bytes& data) {
    std::vector<Bytes> out;
    Bytes cur;
    bool in = false;
    for (uint8_t c : data) {
        if (c == kStart) {
            cur.clear();
            cur.push_back(c);
            in = true;
        } else if (in) {
            cur.push_back(c);
            if (c == kEnd) {
                out.push_back(std::move(cur));
                cur = {};
                in = false;
            } else if (c & 0x80) {
                // Unexpected status byte inside SysEx: drop the partial message.
                in = false;
                cur.clear();
            }
        }
    }
    return out;
}

std::string toHex(const Bytes& b, size_t maxBytes) {
    std::string s;
    char buf[4];
    size_t n = std::min(b.size(), maxBytes);
    for (size_t i = 0; i < n; ++i) {
        std::snprintf(buf, sizeof buf, "%02X", b[i]);
        if (i) s.push_back(' ');
        s += buf;
    }
    if (b.size() > n) s += " ... (" + std::to_string(b.size()) + " bytes)";
    return s;
}

std::vector<Bytes> Assembler::feed(Bytes piece) {
    std::vector<Bytes> out;
    if (piece.empty()) return out;
    const uint8_t first = piece[0];
    if (first == 0xF0) {
        reset();  // a new message: an unfinished one before it is dropped
        if (piece.back() == 0xF7) {
            out.push_back(std::move(piece));
        } else {
            partial_ = std::move(piece);
            active_ = true;
        }
        return out;
    }
    // More of the message being joined (the last piece may be only the F7).
    if (active_ && (first < 0x80 || first == 0xF7)) {
        if (partial_.size() + piece.size() > kMaxBytes) {
            reset();
            return out;
        }
        partial_.insert(partial_.end(), piece.begin(), piece.end());
        if (partial_.back() == 0xF7) {
            out.push_back(std::move(partial_));
            reset();
        }
        return out;
    }
    out.push_back(std::move(piece));
    return out;
}

void Assembler::reset() {
    partial_.clear();
    active_ = false;
}

}  // namespace vy::sysex
