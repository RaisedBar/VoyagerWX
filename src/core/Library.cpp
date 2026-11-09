#include "Library.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace vy {

namespace {
std::filesystem::path pathFromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
}  // namespace

std::string Library::slotLabel(int index) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%c%03d", bankLetter(bankOf(index)), programOf(index) + 1);
    return buf;
}

void Library::setPreset(int index, const Preset& p, bool modified) {
    Slot& s = slots_.at(static_cast<size_t>(index));
    s.hasData = true;
    s.preset = p;
    s.name = p.name();
    s.modified = modified;
}

void Library::setName(int index, const std::string& name) {
    Slot& s = slots_.at(static_cast<size_t>(index));
    if (!s.hasData) return;
    s.preset.setName(name);
    if (s.preset.name() != s.name) s.modified = true;
    s.name = s.preset.name();
}

void Library::clear(int index) { slots_.at(static_cast<size_t>(index)) = Slot{}; }

void Library::clearAll() {
    for (auto& s : slots_) s = Slot{};
}

int Library::filledCount() const {
    int n = 0;
    for (const auto& s : slots_) n += s.hasData ? 1 : 0;
    return n;
}

int Library::filledCount(int bank) const {
    int n = 0;
    for (int p = 0; p < kPresetsPerBank; ++p) n += slot(slotIndex(bank, p)).hasData ? 1 : 0;
    return n;
}

SyxLoadResult Library::loadSyx(const Bytes& data, int defaultBank) {
    SyxLoadResult r;
    int bank = defaultBank;
    for (const Bytes& m : sysex::split(data)) {
        auto msg = sysex::parse(m);
        if (!msg) {
            ++r.ignored;
            continue;
        }
        switch (msg->kind) {
            case sysex::Kind::LibraryMarker:
                if (msg->bank >= 0 && msg->bank < kNumBanks) bank = msg->bank;
                break;
            case sysex::Kind::PresetDump:
                if (msg->program >= 0 && msg->program < kPresetsPerBank) {
                    setPreset(slotIndex(bank, msg->program), Preset::fromData(msg->data), false);
                    ++r.presets;
                } else {
                    ++r.ignored;
                }
                break;
            case sysex::Kind::BankDump:
                r.bankInfo = msg->bankInfo;
                if (!msg->bankDecoded) {
                    ++r.undecodedBanks;
                    break;
                }
                for (int p = 0; p < kPresetsPerBank; ++p)
                    setPreset(slotIndex(bank, p), Preset::fromData(msg->bankPresets[static_cast<size_t>(p)]), false);
                r.presets += kPresetsPerBank;
                ++r.bankDumps;
                break;
            case sysex::Kind::PanelDump:
                r.panelPresets.push_back(Preset::fromData(msg->data));
                ++r.panels;
                break;
            default: ++r.ignored; break;
        }
    }
    return r;
}

Bytes Library::saveSyx(uint8_t deviceId) const {
    Bytes out;
    for (int b = 0; b < kNumBanks; ++b) {
        if (filledCount(b) == 0) continue;
        Bytes marker = sysex::libraryMarker(b);
        out.insert(out.end(), marker.begin(), marker.end());
        Bytes bank = exportBank(deviceId, b);
        out.insert(out.end(), bank.begin(), bank.end());
    }
    return out;
}

Bytes Library::exportBank(uint8_t deviceId, int bank) const {
    Bytes out;
    for (int p = 0; p < kPresetsPerBank; ++p) {
        const Slot& s = slot(slotIndex(bank, p));
        if (!s.hasData) continue;
        Bytes m = sysex::presetDump(deviceId, p, s.preset.data());
        out.insert(out.end(), m.begin(), m.end());
    }
    return out;
}

bool readFileBytes(const std::string& path, Bytes& out, std::string& error) {
    std::ifstream f(pathFromUtf8(path), std::ios::binary);
    if (!f) {
        error = "Cannot open " + path;
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool writeFileBytes(const std::string& path, const Bytes& data, std::string& error) {
    std::ofstream f(pathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!f) {
        error = "Cannot create " + path;
        return false;
    }
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!f) {
        error = "Write failed for " + path;
        return false;
    }
    return true;
}

bool Library::loadFile(const std::string& path, int defaultBank, SyxLoadResult& result, std::string& error) {
    Bytes data;
    if (!readFileBytes(path, data, error)) return false;
    result = loadSyx(data, defaultBank);
    if (result.presets == 0 && result.panels == 0) {
        error = result.undecodedBanks ? result.bankInfo : "No Voyager preset data found in " + path;
        return false;
    }
    return true;
}

bool Library::saveFile(const std::string& path, uint8_t deviceId, std::string& error) const {
    return writeFileBytes(path, saveSyx(deviceId), error);
}

}  // namespace vy
