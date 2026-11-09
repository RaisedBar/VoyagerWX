// Matching a saved MIDI port name against the ports that exist now, and choosing ports to
// try when looking for the Voyager.
//
// RtMidi's Windows (WinMM) backend appends the port index to every name ("UM-ONE 1"), and
// the index can change when USB devices are re-plugged. A saved name is therefore matched
// exactly first, then by its base name (without the trailing index) if that is unambiguous.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace vy {

// "UM-ONE 1" -> "UM-ONE"; names without a trailing " <digits>" are returned unchanged.
std::string portBaseName(const std::string& name);

struct PortMatch {
    std::string name;    // the port to open
    bool exact = false;  // false: matched by base name (the index changed)
};

// Finds 'saved' among 'available'. Returns nothing if 'saved' is empty, not present, or the
// base name matches more than one port (never guess between two devices).
std::optional<PortMatch> findPort(const std::vector<std::string>& available, const std::string& saved);

// True if a port name mentions the Voyager or Moog: contains "voyager" or "moog", compared
// case-insensitively and ignoring spaces.
bool isVoyagerPortName(const std::string& name);

// True for ports that cannot lead to a hardware synth (e.g. "Microsoft GS Wavetable Synth").
bool isSoftwarePortName(const std::string& name);

struct PortPair {
    std::string input, output;
};

// Input/output pairs to try when looking for the Voyager, in order:
//   1. pairs where both names mention the Voyager or Moog (same device first);
//   2. pairs of ports of the same interface (names equal apart from the trailing index,
//      e.g. "UM-ONE 0" / "UM-ONE 1"), because the Voyager connects by 5-pin DIN MIDI
//      through an interface whose name says nothing about the synth.
// Software ports are left out. Within each group, in port enumeration order.
std::vector<PortPair> voyagerPortPairs(const std::vector<std::string>& inputs,
                                       const std::vector<std::string>& outputs);

}  // namespace vy
