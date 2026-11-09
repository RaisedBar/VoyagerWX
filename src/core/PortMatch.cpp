#include "PortMatch.h"

#include <algorithm>
#include <cctype>

namespace vy {

std::string portBaseName(const std::string& name) {
    size_t end = name.size();
    size_t i = end;
    while (i > 0 && std::isdigit(static_cast<unsigned char>(name[i - 1]))) --i;
    // Need at least one digit preceded by a space, and something before the space.
    if (i == end || i < 2 || name[i - 1] != ' ') return name;
    return name.substr(0, i - 1);
}

std::optional<PortMatch> findPort(const std::vector<std::string>& available, const std::string& saved) {
    if (saved.empty()) return std::nullopt;
    if (std::find(available.begin(), available.end(), saved) != available.end()) return PortMatch{saved, true};

    const std::string base = portBaseName(saved);
    std::optional<PortMatch> found;
    for (const auto& name : available) {
        if (portBaseName(name) != base) continue;
        if (found) return std::nullopt;  // ambiguous: two ports with the same base name
        found = PortMatch{name, false};
    }
    return found;
}

namespace {
// Lower case, all whitespace removed.
std::string normalised(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
        if (!std::isspace(c)) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}
}  // namespace

bool isVoyagerPortName(const std::string& name) {
    const std::string n = normalised(name);
    return n.find("voyager") != std::string::npos || n.find("moog") != std::string::npos;
}

bool isSoftwarePortName(const std::string& name) {
    const std::string n = normalised(name);
    for (const char* s : {"microsoftgswavetable", "microsoftmidimapper", "loopmidi", "virtualmidi", "iacdriver"})
        if (n.find(s) != std::string::npos) return true;
    return false;
}

std::vector<PortPair> voyagerPortPairs(const std::vector<std::string>& inputs,
                                       const std::vector<std::string>& outputs) {
    std::vector<PortPair> named, namedOther, sameInterface;
    for (const auto& in : inputs) {
        if (isSoftwarePortName(in)) continue;
        for (const auto& out : outputs) {
            if (isSoftwarePortName(out)) continue;
            const bool sameDevice = normalised(portBaseName(in)) == normalised(portBaseName(out));
            if (isVoyagerPortName(in) && isVoyagerPortName(out))
                (sameDevice ? named : namedOther).push_back({in, out});
            else if (sameDevice)
                sameInterface.push_back({in, out});
        }
    }
    named.insert(named.end(), namedOther.begin(), namedOther.end());
    named.insert(named.end(), sameInterface.begin(), sameInterface.end());
    return named;
}

}  // namespace vy
