#include "Library.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <tuple>

namespace vy {

namespace {
std::filesystem::path pathFromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::string lowerText(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::string Library::slotLabel(int index) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%c%03d", bankLetter(bankOf(index)), programOf(index) + 1);
    return buf;
}

void Library::setPreset(int index, const Preset& p, bool modified) {
    Slot& s = slots_.at(static_cast<size_t>(index));
    s.favourite = s.hasData && s.favourite && s.name == p.name();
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
            case sysex::Kind::FavouriteMarker:
                if (msg->bank >= 0 && msg->bank < kNumBanks && msg->program >= 0 && msg->program < kPresetsPerBank) {
                    Slot& s = slot(slotIndex(msg->bank, msg->program));
                    s.favourite = s.hasData;
                }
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
        for (int p = 0; p < kPresetsPerBank; ++p) {
            if (!slot(slotIndex(b, p)).hasData || !slot(slotIndex(b, p)).favourite) continue;
            Bytes f = sysex::favouriteMarker(b, p);
            out.insert(out.end(), f.begin(), f.end());
        }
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

std::string categoryName(const Slot& slot) {
    if (!slot.hasData) return {};
    return formatValue(ParamTable::instance().get(P::SoundCategory), slot.preset.get(P::SoundCategory));
}

std::vector<int> findSlots(const Library& lib, int bank, const std::string& query, SlotSort sort,
                           bool favouritesOnly) {
    std::istringstream in(lowerText(query));
    const std::vector<std::string> words{std::istream_iterator<std::string>(in), {}};
    std::vector<int> slots;
    const int first = bank < 0 ? 0 : Library::slotIndex(bank, 0);
    const int last = bank < 0 ? kNumSlots : first + kPresetsPerBank;
    for (int i = first; i < last; ++i) {
        const Slot& s = lib.slot(i);
        if (favouritesOnly && (!s.hasData || !s.favourite)) continue;
        if (!words.empty()) {
            if (!s.hasData) continue;
            const std::string text = lowerText(s.name + "\n" + categoryName(s) + "\n" + Library::slotLabel(i) +
                                               (s.favourite ? "\nfavourite" : ""));
            if (!std::all_of(words.begin(), words.end(),
                             [&](const std::string& w) { return text.find(w) != std::string::npos; }))
                continue;
        }
        slots.push_back(i);
    }
    if (sort == SlotSort::Location) return slots;
    // Empty slots last, then the category (when sorting by it), then unnamed presets last, then the name.
    using Key = std::tuple<bool, std::string, bool, std::string, int>;
    std::vector<Key> keys;
    keys.reserve(slots.size());
    for (int i : slots) {
        const Slot& s = lib.slot(i);
        keys.emplace_back(!s.hasData, sort == SlotSort::Category ? lowerText(categoryName(s)) : std::string(),
                          s.name.empty(), lowerText(s.name), i);
    }
    std::sort(keys.begin(), keys.end());
    std::transform(keys.begin(), keys.end(), slots.begin(), [](const Key& k) { return std::get<4>(k); });
    return slots;
}

MergeResult mergeLibrary(Library& into, const Library& from) {
    MergeResult r;
    std::map<Bytes, int> known;  // the sounds in 'into' (the name is part of the data)
    for (int i = 0; i < kNumSlots; ++i)
        if (into.slot(i).hasData) known.emplace(into.slot(i).preset.data(), i);
    const auto put = [&](int target, const Slot& s) {
        into.slot(target) = s;
        into.slot(target).modified = true;
        ++r.added;
    };
    std::vector<int> displaced;
    for (int i = 0; i < kNumSlots; ++i) {
        const Slot& s = from.slot(i);
        if (!s.hasData) continue;
        const auto [it, isNew] = known.emplace(s.preset.data(), i);
        if (!isNew) {
            ++r.duplicates;
            // The one it matches may itself still be waiting for a slot: then it is not marked.
            Slot& same = into.slot(it->second);
            if (s.favourite && same.hasData && !same.favourite && same.preset == s.preset) {
                same.favourite = true;
                ++r.favourites;
            }
        } else if (!into.slot(i).hasData) {
            put(i, s);
        } else {
            displaced.push_back(i);
        }
    }
    const auto firstEmpty = [&](int first, int count) {
        for (int i = first; i < first + count; ++i)
            if (!into.slot(i).hasData) return i;
        return -1;
    };
    for (int i : displaced) {
        int target = firstEmpty(Library::slotIndex(Library::bankOf(i), 0), kPresetsPerBank);
        if (target < 0) target = firstEmpty(0, kNumSlots);
        if (target < 0) {
            ++r.noRoom;
            continue;
        }
        put(target, from.slot(i));
        ++r.moved;
    }
    return r;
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
