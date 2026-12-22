// Counts the results of a group of preset transfers and puts them into words, for the screen
// reader, the status bar and the log.
#pragma once

#include <string>
#include <vector>

namespace vy {

struct TransferReport {
    enum class Kind { None, Fetch, WriteVerified, WriteUnverified, BankDump, Mixed };

    Kind kind = Kind::None;
    int total = 0;  // presets asked for (a bank dump counts as one)
    int done = 0;
    bool cancelled = false;
    // Locations ("A001") of presets that failed.
    std::vector<std::string> noReply, different, notSent;

    // Starts a group, or adds to one still running (then they are reported together).
    void begin(Kind k, int count, bool stillRunning);
    bool active() const { return kind != Kind::None; }
    bool problem() const { return !cancelled && done < total; }
    // The result as one or more sentences, with what to check if something failed.
    std::string text() const;
};

}  // namespace vy
