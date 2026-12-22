// Sequential request/response engine. Each job sends one MIDI message and (optionally)
// waits for a matching reply, or a fixed pause, before the next job is sent. Time is supplied by the caller
// so the class is independent of any GUI toolkit and easy to test.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>

#include "SysEx.h"

namespace vy {

struct TransferJob {
    Bytes message;
    sysex::Kind expect = sysex::Kind::Unknown;  // Unknown = fire and forget
    int bank = -1, program = -1;                // match on these when >= 0
    int command = -1;                           // match the reply's SysEx command byte when >= 0
    int timeoutMs = 4000;
    int retries = 1;
    int gapMs = 0;  // wait this long after the job finishes before sending the next one
    std::string description;
    // Called when a job that expects no reply has been sent (not when it is cancelled or fails).
    std::function<void()> onSent;
    // Called with the reply (or nullptr on timeout/cancel, or when no reply is expected).
    std::function<void(const sysex::Message*)> onDone;
};

class TransferQueue {
public:
    using SendFn = std::function<bool(const Bytes&)>;

    explicit TransferQueue(SendFn send) : send_(std::move(send)) {}

    void add(TransferJob job);
    // Feed every incoming SysEx message. Returns true if it completed the current job.
    bool onMessage(const sysex::Message& msg, int64_t nowMs);
    // Call periodically (e.g. every 20-50 ms).
    void tick(int64_t nowMs);
    void cancelAll();
    // Part of a long reply has arrived: the current job's timeout starts again.
    void keepAlive(int64_t nowMs) {
        if (active_) sentAt_ = nowMs;
    }

    bool busy() const { return active_ || !pending_.empty(); }
    int completed() const { return completed_; }
    int failed() const { return failed_; }
    int total() const { return total_; }
    void resetCounters();
    const std::string& currentDescription() const { return current_.description; }

private:
    void startNext(int64_t nowMs);
    bool matches(const sysex::Message& msg) const;
    void finish(const sysex::Message* reply, int64_t nowMs);

    SendFn send_;
    std::deque<TransferJob> pending_;
    TransferJob current_;
    bool active_ = false;
    int64_t sentAt_ = 0;
    int64_t holdUntil_ = 0;  // no new job is started before this time (TransferJob::gapMs)
    int attempts_ = 0;
    int completed_ = 0, failed_ = 0, total_ = 0;
};

}  // namespace vy
