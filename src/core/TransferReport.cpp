#include "TransferReport.h"

#include <algorithm>

namespace vy {

namespace {
constexpr size_t kMaxListed = 5;

std::string presets(int n) { return std::to_string(n) + (n == 1 ? " preset" : " presets"); }

// " No reply for A001, A002 and 3 more."
std::string sentence(const char* what, const std::vector<std::string>& labels) {
    if (labels.empty()) return {};
    std::string s = std::string(" ") + what + " ";
    const size_t n = std::min(labels.size(), kMaxListed);
    for (size_t i = 0; i < n; ++i) s += (i ? ", " : "") + labels[i];
    if (labels.size() > n) s += " and " + std::to_string(labels.size() - n) + " more";
    return s + ".";
}

const char* kCheck =
    " Check both MIDI cables, that RECEIVE PRESETS is enabled on the Voyager and that its SysEx device ID matches "
    "MIDI Settings. Check Connection, Ctrl+K, tests the connection.";
}  // namespace

void TransferReport::begin(Kind k, int count, bool stillRunning) {
    if (active() && stillRunning) {
        if (kind != k) kind = Kind::Mixed;
        total += count;
        return;
    }
    *this = TransferReport{};
    kind = k;
    total = count;
}

std::string TransferReport::text() const {
    const std::string ofTotal = std::to_string(done) + " of " + std::to_string(total);
    if (cancelled) return "Transfers cancelled: " + ofTotal + " done.";
    std::string failures = sentence("Could not send", notSent) + sentence("No reply for", noReply) +
                           sentence("Different when read back:", different);
    if (!noReply.empty()) failures += kCheck;
    const bool ok = done >= total;
    switch (kind) {
        case Kind::None: return {};
        case Kind::Fetch:
            if (ok) return "Transfer complete: fetched " + presets(done) + ".";
            return "Fetched " + ofTotal + " presets." + failures;
        case Kind::WriteVerified:
            if (ok) return "Transfer complete: wrote and verified " + presets(done) + ".";
            return "Verified " + ofTotal + " presets. The others may not have been stored." + failures;
        case Kind::WriteUnverified:
            if (ok) return "Sent " + presets(done) + " to the Voyager, not verified.";
            return "Sent " + ofTotal + " presets, not verified." + failures;
        case Kind::BankDump:
            if (ok) return "Bank dump received.";
            return std::string("No bank dump received; the library is unchanged.") + kCheck;
        case Kind::Mixed: return (ok ? "Transfer complete: " : "Transfers finished: ") + ofTotal + " done." + failures;
    }
    return {};
}

}  // namespace vy
