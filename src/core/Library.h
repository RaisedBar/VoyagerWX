// Librarian model: 7 banks (A-G) x 128 presets, the Voyager's memory layout.
//
// Files are standard .syx files made of Single Preset Dump messages (F0 04 01 dd 03 nn ... F7).
// Those carry the preset number but not the bank: the Voyager always writes into its current
// bank. So a library file starts each bank with a small marker message of this editor
// (F0 7D 'V' 'Y' 'B' bank F7, non-commercial ID, ignored by the Voyager). Files from other
// tools have no markers; their presets go into the bank chosen when opening them.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "Preset.h"
#include "SysEx.h"

namespace vy {

struct Slot {
    bool hasData = false;   // full preset data available
    Preset preset;
    std::string name;
    bool modified = false;  // changed locally since last sync with the synth / file
    bool favourite = false; // kept in this editor's library files only
};

struct SyxLoadResult {
    int presets = 0;          // single-preset dumps placed in slots (from bank dumps too)
    int bankDumps = 0;        // all-presets dumps decoded
    int undecodedBanks = 0;   // all-presets dumps whose layout was not recognised
    int panels = 0;           // panel dumps found
    int ignored = 0;          // other messages
    std::vector<Preset> panelPresets;
    std::string bankInfo;     // from the last bank dump
};

class Library {
public:
    Library() = default;

    static int slotIndex(int bank, int program) { return bank * kPresetsPerBank + program; }
    static int bankOf(int index) { return index / kPresetsPerBank; }
    static int programOf(int index) { return index % kPresetsPerBank; }
    static char bankLetter(int bank) { return static_cast<char>('A' + bank); }
    // "A001" - "G128", as the Voyager shows preset locations.
    static std::string slotLabel(int index);

    Slot& slot(int index) { return slots_.at(static_cast<size_t>(index)); }
    const Slot& slot(int index) const { return slots_.at(static_cast<size_t>(index)); }

    // A favourite stays one only if the new preset has the same name (such as when fetched again).
    void setPreset(int index, const Preset& p, bool modified);
    void setName(int index, const std::string& name);
    void clear(int index);
    void clearAll();
    int filledCount() const;
    int filledCount(int bank) const;

    // Parse .syx data. Presets go to the bank of the last marker, or 'defaultBank' before any
    // marker. All-presets dumps fill that whole bank.
    SyxLoadResult loadSyx(const Bytes& data, int defaultBank);
    // Every bank that has data: a marker, then one single-preset dump per filled slot.
    Bytes saveSyx(uint8_t deviceId) const;
    // One bank without a marker, for sending with other SysEx tools (the Voyager stores
    // the presets in its current bank).
    Bytes exportBank(uint8_t deviceId, int bank) const;

    bool loadFile(const std::string& path, int defaultBank, SyxLoadResult& result, std::string& error);
    bool saveFile(const std::string& path, uint8_t deviceId, std::string& error) const;

private:
    std::array<Slot, kNumSlots> slots_{};
};

// The sound category's name ("bass"), or "" for an empty slot.
std::string categoryName(const Slot& slot);

enum class SlotSort { Location, Name, Category };

// The slots the librarian lists: those of 'bank' (0-6, or -1 for all), and while 'query' has
// words, only the presets whose name, category or location ("A001") contain every word (case
// ignored; empty slots are left out). By location, by name (A to Z, case ignored), or by category
// (A to Z) and then name. Presets without a name come after the named ones, empty slots last;
// equals stay in location order.
// "favourite" as a word finds the favourites, and 'favouritesOnly' leaves out all others.
std::vector<int> findSlots(const Library& lib, int bank, const std::string& query, SlotSort sort,
                           bool favouritesOnly = false);

struct MergeResult {
    int added = 0;       // copied in, 'moved' of them to another slot because theirs was taken
    int moved = 0;
    int duplicates = 0;  // the same sound and name was already in the library
    int noRoom = 0;      // no empty slot was left
    int favourites = 0;  // duplicates that became favourites because the other file has them so
};
// Adds the presets of 'from' to 'into' without replacing any: each goes to its own slot if that is
// empty, or else to the first empty slot of its bank, or else of the library. Presets keeping their
// own slot are placed first.
MergeResult mergeLibrary(Library& into, const Library& from);

bool readFileBytes(const std::string& path, Bytes& out, std::string& error);
bool writeFileBytes(const std::string& path, const Bytes& data, std::string& error);

}  // namespace vy
