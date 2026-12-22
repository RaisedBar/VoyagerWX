#include "TransferQueue.h"

namespace vy {

void TransferQueue::add(TransferJob job) {
    pending_.push_back(std::move(job));
    ++total_;
}

void TransferQueue::resetCounters() {
    if (busy()) return;
    completed_ = failed_ = total_ = 0;
}

bool TransferQueue::matches(const sysex::Message& msg) const {
    if (!active_ || current_.expect == sysex::Kind::Unknown) return false;
    if (msg.kind != current_.expect) return false;
    if (current_.command >= 0 && msg.command != current_.command) return false;
    if (current_.bank >= 0 && msg.bank >= 0 && msg.bank != current_.bank) return false;
    if (current_.program >= 0 && msg.program >= 0 && msg.program != current_.program) return false;
    return true;
}

bool TransferQueue::onMessage(const sysex::Message& msg, int64_t nowMs) {
    if (!matches(msg)) return false;
    finish(&msg, nowMs);
    return true;
}

void TransferQueue::finish(const sysex::Message* reply, int64_t nowMs) {
    TransferJob done = std::move(current_);
    current_ = TransferJob{};
    active_ = false;
    if (reply) ++completed_; else ++failed_;
    holdUntil_ = nowMs + done.gapMs;
    if (done.onDone) done.onDone(reply);
    startNext(nowMs);
}

void TransferQueue::startNext(int64_t nowMs) {
    while (!active_ && !pending_.empty()) {
        if (nowMs < holdUntil_) return;  // pausing after the previous job
        current_ = std::move(pending_.front());
        pending_.pop_front();
        attempts_ = 1;
        if (!send_(current_.message)) {
            TransferJob failedJob = std::move(current_);
            current_ = TransferJob{};
            ++failed_;
            if (failedJob.onDone) failedJob.onDone(nullptr);
            continue;
        }
        if (current_.expect == sysex::Kind::Unknown) {
            TransferJob done = std::move(current_);
            current_ = TransferJob{};
            ++completed_;
            holdUntil_ = nowMs + done.gapMs;
            if (done.onSent) done.onSent();
            if (done.onDone) done.onDone(nullptr);
            continue;
        }
        active_ = true;
        sentAt_ = nowMs;
    }
}

void TransferQueue::tick(int64_t nowMs) {
    if (!active_) {
        startNext(nowMs);
        return;
    }
    if (nowMs - sentAt_ < current_.timeoutMs) return;
    if (attempts_ <= current_.retries) {
        ++attempts_;
        sentAt_ = nowMs;
        if (send_(current_.message)) return;
    }
    finish(nullptr, nowMs);
}

void TransferQueue::cancelAll() {
    holdUntil_ = 0;
    std::deque<TransferJob> dropped;
    dropped.swap(pending_);
    if (active_) {
        dropped.push_front(std::move(current_));
        current_ = TransferJob{};
        active_ = false;
    }
    for (auto& j : dropped) {
        ++failed_;
        if (j.onDone) j.onDone(nullptr);
    }
}

}  // namespace vy
