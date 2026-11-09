#include "Connection.h"

#include <algorithm>

namespace vy {

void ConnectionMonitor::portsChanged(bool canCheck) {
    canCheck_ = canCheck;
    inFlight_ = false;
    wasConnected_ = (state_ == State::Connected) || (state_ == State::Checking && wasConnected_);
    if (canCheck) {
        state_ = State::Checking;
        checkRequested_ = true;
    } else {
        state_ = State::NoPorts;
        checkRequested_ = false;
    }
}

void ConnectionMonitor::requestCheck() {
    if (!canCheck_) return;
    wasConnected_ = (state_ == State::Connected) || (state_ == State::Checking && wasConnected_);
    state_ = State::Checking;
    checkRequested_ = true;
}

bool ConnectionMonitor::checkDue(int64_t nowMs, bool queueBusy) const {
    if (!canCheck_ || inFlight_) return false;
    if (checkRequested_) return true;
    if (queueBusy) return false;
    switch (state_) {
        case State::Connected:
            return heartbeatMs > 0 && nowMs - std::max(lastContact_, lastSent_) >= heartbeatMs;
        case State::Lost:
        case State::NotFound: return nowMs - lastSent_ >= retryMs;
        default: return false;
    }
}

void ConnectionMonitor::checkSent(int64_t nowMs) {
    inFlight_ = true;
    lastSent_ = nowMs;
    checkRequested_ = false;
}

ConnectionMonitor::Event ConnectionMonitor::onReply(int64_t nowMs) {
    inFlight_ = false;
    lastContact_ = nowMs;
    State prev = state_;
    if (!canCheck_) return Event::None;  // stale reply after the ports were closed
    state_ = State::Connected;
    everConnected_ = true;
    switch (prev) {
        case State::Connected: return Event::None;
        case State::Lost: return Event::Reconnected;
        default: return Event::Connected;  // Checking, NotFound
    }
}

ConnectionMonitor::Event ConnectionMonitor::onNoReply(int64_t nowMs) {
    (void)nowMs;
    inFlight_ = false;
    switch (state_) {
        case State::Connected:
            state_ = State::Lost;
            return Event::Lost;
        case State::Checking:
            if (wasConnected_) {
                state_ = State::Lost;
                return Event::Lost;
            }
            state_ = State::NotFound;
            return Event::NotFound;
        default: return Event::None;  // still lost / not found: keep quiet
    }
}

void ConnectionMonitor::onTraffic(int64_t nowMs) {
    if (state_ == State::Connected) {
        lastContact_ = nowMs;
    } else if ((state_ == State::Lost || state_ == State::NotFound) && canCheck_ && !inFlight_) {
        checkRequested_ = true;  // the synth is talking again: check now
    }
}

}  // namespace vy
